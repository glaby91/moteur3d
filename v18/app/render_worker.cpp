#include "render_worker.h"
#include "../../engine/render/function_profile.h"

#include <exception>
#include <chrono>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace cse::warp::viewer {
namespace {
QJsonObject handoffsJson(const PipelineHandoffs& trace) {
    QJsonArray rows;
    for(size_t i=0;i<handoffCount;++i) {
        const auto& s=trace.stages[i];
        if(s.calls)rows.append(QJsonObject{{"name",QString::fromUtf8(handoffNames[i])},
            {"ms",s.ms},{"calls",double(s.calls)}});
    }
    return {{"stages",rows},{"scene_items",double(trace.sceneItems)},
        {"captured_items",double(trace.capturedItems)},{"base_copied_items",double(trace.baseCopiedItems)},
        {"worker_copied_items",double(trace.workerCopiedItems)},
        {"physics_observed",trace.physicsObserved},{"physics_steps",double(trace.physicsSteps)},
        {"physics_work_ms",trace.physicsWorkMs},{"physics_max_step_ms",trace.physicsMaxStepMs}};
}
}
RenderWorker::RenderWorker(bool software,CseWarpProgressV1 progress)
    : software_(software),progress_(progress),thread_([this]{run();}) {}
RenderWorker::~RenderWorker() {
    { std::lock_guard<std::mutex> lock(mutex_); stopping_=true; }
    ready_.notify_one(); space_.notify_all();
    if (thread_.joinable()) thread_.join();
}
RenderWorker::Job RenderWorker::makeJob(const render::RenderRequest& request,const PipelineHandoffs& trace) {
    Job job;
    job.trace=trace;
    job.trace.enabled=trace.enabled || request.options.functionProfiling;
    {
        HandoffScope capture(&job.trace,Handoff::SceneCapture);
        job.request=request;
        const auto& view=request.scene;
        job.trace.sceneItems=view.itemCount;
        if(view.owner && view.items && view.itemCount) {
            if(!captureBase_ || captureOwner_!=view.owner || captureResources_!=view.resources ||
               captureBase_->size()!=view.itemCount || captureGeneration_!=view.sceneGeneration ||
               view.transformRevision<captureRevision_) {
                captureBase_=std::make_shared<const std::vector<scene::DrawItem>>(view.items,view.items+view.itemCount);
                captureOwner_=view.owner;captureResources_=view.resources;captureRevision_=view.transformRevision;
                captureGeneration_=view.sceneGeneration;
                job.trace.baseCopiedItems=view.itemCount;
            }
            job.base=captureBase_;
            uint64_t baseRevision=captureRevision_;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                baseRevision=captureFromRevision(captureRevision_,view.transformRevision,
                    acknowledgedBase_==captureBase_,acknowledgedRevision_);
            }
            job.indices=view.owner->changedDrawItemsSince(baseRevision);
            job.items.reserve(job.indices.size());
            for(const auto index:job.indices)job.items.push_back(view.items[index]);
            job.trace.capturedItems=job.indices.size();
            job.request.scene.changeBaseRevision=baseRevision;
        }
        job.request.scene.items=nullptr;
        job.request.scene.changedIndices=nullptr;
    }
    job.measureQueue=cse::warp::profile::activitiesEnabled();
    if(job.measureQueue || job.trace.enabled) job.queuedAt=std::chrono::steady_clock::now();
    return job;
}
void RenderWorker::submit(const render::RenderRequest& request, Completion done,const PipelineHandoffs& trace) {
    auto job=std::make_unique<Job>(makeJob(request,trace)); job->done=std::move(done);
    { std::lock_guard<std::mutex> lock(mutex_);
      if (stopping_ || suspended_ || (pending_ && pending_->promise)) return;
      pending_=std::move(job); }
    ready_.notify_one();
}
void RenderWorker::suspend(std::function<void()> ready) {
    std::unique_ptr<Job> discarded;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        suspended_=true;
        releaseRequested_=true;
        suspendedReady_=std::move(ready);
        discarded=std::move(pending_);
    }
    if(discarded && discarded->promise) {
        RenderedFrame frame; frame.id=discarded->request.frameId;
        frame.error="Rendu suspendu pour le benchmark";
        discarded->promise->set_value(std::move(frame));
    }
    ready_.notify_one(); space_.notify_all();
}
void RenderWorker::resume() {
    { std::lock_guard<std::mutex> lock(mutex_); suspended_=false; }
    ready_.notify_one();
}
RenderedFrame RenderWorker::renderSync(const render::RenderRequest& request,const PipelineHandoffs& trace) {
    auto job=std::make_unique<Job>(makeJob(request,trace));
    job->promise=std::make_shared<std::promise<RenderedFrame>>();
    auto future=job->promise->get_future();
    {
        std::unique_lock<std::mutex> lock(mutex_);
        space_.wait(lock,[this]{return stopping_ || suspended_ || !pending_;});
        if(stopping_ || suspended_) {
            RenderedFrame frame; frame.id=request.frameId;
            frame.error=suspended_ ? "Rendu suspendu pour le benchmark" : "Worker de rendu arrêté";
            return frame;
        }
        pending_=std::move(job);
    }
    ready_.notify_one();
    return future.get();
}
void RenderWorker::run() {
    BackendHost host(software_,progress_);
    std::shared_ptr<const std::vector<scene::DrawItem>> base;
    std::vector<scene::DrawItem> draws;
    uint64_t cachedRevision=0;
    for (;;) {
        std::unique_ptr<Job> job;
        std::function<void()> released;
        bool release=false;
        { std::unique_lock<std::mutex> lock(mutex_);
          ready_.wait(lock,[this]{return stopping_ || releaseRequested_ || (!suspended_ && pending_);});
          if (stopping_) break;
          if(releaseRequested_) {
              releaseRequested_=false; release=true;
              released=std::move(suspendedReady_);
          } else job=std::move(pending_); }
        space_.notify_all();
        if(release) {
            // GPU objects must be destroyed on the thread that owns them.
            host.close(); base.reset(); draws.clear(); cachedRevision=0;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                acknowledgedBase_.reset(); acknowledgedRevision_=0;
            }
            if(released)released();
            continue;
        }
        if(job->trace.enabled)
            job->trace.add(Handoff::QueueWait,std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-job->queuedAt).count());
        if(job->measureQueue) cse::warp::profile::recordActivity(cse::warp::profile::ActivityId::WorkerQueue,
            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-job->queuedAt).count());
        RenderedFrame frame; frame.id=job->request.frameId;
        frame.size=QSize(int(job->request.output.extent.width),int(job->request.output.extent.height));
        const auto start=std::chrono::steady_clock::now();
        try {
            {
                HandoffScope timing(&job->trace,Handoff::ApplySnapshot);
                if(base!=job->base || job->request.scene.transformRevision<cachedRevision) {
                    base=job->base;
                    draws=base ? *base : std::vector<scene::DrawItem>{};
                    job->trace.workerCopiedItems=draws.size();
                }
                for(size_t i=0;i<job->indices.size();++i)draws[job->indices[i]]=std::move(job->items[i]);
                cachedRevision=job->request.scene.transformRevision;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    acknowledgedBase_=base; acknowledgedRevision_=cachedRevision;
                }
                job->request.scene.items=draws.data();
                job->request.scene.changedIndices=base ? &job->indices : nullptr;
            }
            if(progress_.report)progress_.report(progress_.user_data,CSE_WARP_PROGRESS_SELECT);
            bool selected=false;
            {
                HandoffScope timing(&job->trace,Handoff::BackendSelect);
                selected=host.select(QString::fromStdString(job->request.backendId),frame.error);
            }
            if(selected)host.render(job->request,frame.image,frame.error,&frame.diagnostics,&job->trace);
            if(job->trace.enabled) {
                auto data=QJsonDocument::fromJson(frame.diagnostics.toUtf8()).object();
                data.insert("pipeline_handoffs",handoffsJson(job->trace));
                frame.diagnostics=QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact));
            }
            frame.backend=host.name();
        } catch (const std::exception& e) { frame.error=QString::fromUtf8(e.what()); }
          catch (...) { frame.error="Erreur de rendu"; }
        frame.milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        if (job->promise) job->promise->set_value(std::move(frame));
        else if (job->done) job->done(std::move(frame));
    }
}
}

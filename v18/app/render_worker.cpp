#include "render_worker.h"
#include "../../engine/render/function_profile.h"

#include <exception>
#include <chrono>

namespace cse::warp::viewer {
RenderWorker::RenderWorker(bool software,CseWarpProgressV1 progress)
    : software_(software),progress_(progress),thread_([this]{run();}) {}
RenderWorker::~RenderWorker() {
    { std::lock_guard<std::mutex> lock(mutex_); stopping_=true; }
    ready_.notify_one();
    if (thread_.joinable()) thread_.join();
}
RenderWorker::Job RenderWorker::makeJob(const render::RenderRequest& request) {
    Job job;
    job.request=request;
    const auto& view=request.scene;
    if(view.owner && view.items && view.itemCount) {
        if(!captureBase_ || captureOwner_!=view.owner || captureResources_!=view.resources ||
           captureBase_->size()!=view.itemCount || captureGeneration_!=view.sceneGeneration ||
           view.transformRevision<captureRevision_) {
            captureBase_=std::make_shared<const std::vector<scene::DrawItem>>(view.items,view.items+view.itemCount);
            captureOwner_=view.owner;captureResources_=view.resources;captureRevision_=view.transformRevision;
            captureGeneration_=view.sceneGeneration;
        }
        job.base=captureBase_;
        job.indices=view.owner->changedDrawItemsSince(captureRevision_);
        job.items.reserve(job.indices.size());
        for(const auto index:job.indices)job.items.push_back(view.items[index]);
        job.request.scene.changeBaseRevision=captureRevision_;
    }
    job.request.scene.items=nullptr;
    job.request.scene.changedIndices=nullptr;
    job.measureQueue=cse::warp::profile::activitiesEnabled();
    if(job.measureQueue) job.queuedAt=std::chrono::steady_clock::now();
    return job;
}
void RenderWorker::submit(const render::RenderRequest& request, Completion done) {
    auto job=std::make_unique<Job>(makeJob(request)); job->done=std::move(done);
    { std::lock_guard<std::mutex> lock(mutex_);
      if (stopping_ || (pending_ && pending_->promise)) return;
      pending_=std::move(job); }
    ready_.notify_one();
}
RenderedFrame RenderWorker::renderSync(const render::RenderRequest& request) {
    auto job=std::make_unique<Job>(makeJob(request));
    job->promise=std::make_shared<std::promise<RenderedFrame>>();
    auto future=job->promise->get_future();
    { std::lock_guard<std::mutex> lock(mutex_); pending_=std::move(job); }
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
        { std::unique_lock<std::mutex> lock(mutex_);
          ready_.wait(lock,[this]{return stopping_ || pending_;});
          if (stopping_ && !pending_) break;
          job=std::move(pending_); }
        if(job->measureQueue) cse::warp::profile::recordActivity(cse::warp::profile::ActivityId::WorkerQueue,
            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-job->queuedAt).count());
        RenderedFrame frame; frame.id=job->request.frameId;
        frame.size=QSize(int(job->request.output.extent.width),int(job->request.output.extent.height));
        const auto start=std::chrono::steady_clock::now();
        try {
            if(base!=job->base || job->request.scene.transformRevision<cachedRevision) {
                base=job->base;
                draws=base ? *base : std::vector<scene::DrawItem>{};
            }
            for(size_t i=0;i<job->indices.size();++i)draws[job->indices[i]]=std::move(job->items[i]);
            cachedRevision=job->request.scene.transformRevision;
            job->request.scene.items=draws.data();
            job->request.scene.changedIndices=base ? &job->indices : nullptr;
            if(progress_.report)progress_.report(progress_.user_data,CSE_WARP_PROGRESS_SELECT);
            if (host.select(QString::fromStdString(job->request.backendId),frame.error))
                host.render(job->request,frame.image,frame.error,&frame.diagnostics);
            frame.backend=host.name();
        } catch (const std::exception& e) { frame.error=QString::fromUtf8(e.what()); }
          catch (...) { frame.error="Erreur de rendu"; }
        frame.milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        if (job->promise) job->promise->set_value(std::move(frame));
        else if (job->done) job->done(std::move(frame));
    }
}
}

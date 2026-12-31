#pragma once
#include "backend_host.h"
#include "pipeline_handoffs.h"
#include <condition_variable>
#include <chrono>
#include <functional>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

namespace cse::warp::viewer {
struct RenderedFrame {
    QImage image;
    QSize size;
    QString error, backend, diagnostics;
    uint64_t id=0;
    double milliseconds=0;
};

// One persistent thread owns all backend handles and GPU contexts. Only the
// newest pending interactive frame is retained.
class RenderWorker final {
public:
    using Completion=std::function<void(RenderedFrame)>;
    explicit RenderWorker(bool software,CseWarpProgressV1 progress={});
    ~RenderWorker();
    void submit(const render::RenderRequest& request, Completion done, const PipelineHandoffs& trace={});
    RenderedFrame renderSync(const render::RenderRequest& request, const PipelineHandoffs& trace={});
    // Drain the current frame and release the backend on its owning thread.
    // The callback runs on that thread once GPU resources have been released.
    void suspend(std::function<void()> ready);
    void resume();
private:
    struct Job {
        render::RenderRequest request;
        std::shared_ptr<const std::vector<scene::DrawItem>> base;
        std::vector<size_t> indices;
        std::vector<scene::DrawItem> items;
        Completion done;
        std::shared_ptr<std::promise<RenderedFrame>> promise;
        std::chrono::steady_clock::time_point queuedAt{};
        bool measureQueue=false;
        PipelineHandoffs trace;
    };
    Job makeJob(const render::RenderRequest& request,const PipelineHandoffs& trace);
    // Capture is performed on the scene owner thread. The worker only reads
    // immutable bases and the copies carried by each job.
    std::shared_ptr<const scene::Runtime> captureOwner_;
    std::shared_ptr<const scene::ResourceCatalog> captureResources_;
    std::shared_ptr<const std::vector<scene::DrawItem>> captureBase_;
    uint64_t captureRevision_=0,captureGeneration_=0;
    // Protected by mutex_. The worker acknowledges only snapshots it applied.
    // Pending interactive jobs may be replaced before they are consumed.
    std::shared_ptr<const std::vector<scene::DrawItem>> acknowledgedBase_;
    uint64_t acknowledgedRevision_=0;
    void run();
    bool software_, stopping_=false, suspended_=false, releaseRequested_=false;
    std::function<void()> suspendedReady_;
    CseWarpProgressV1 progress_{};
    std::mutex mutex_;
    std::condition_variable ready_;
    std::condition_variable space_;
    std::unique_ptr<Job> pending_;
    std::thread thread_;
};
}

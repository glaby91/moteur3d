#pragma once
#include "backend_host.h"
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
    void submit(const render::RenderRequest& request, Completion done);
    RenderedFrame renderSync(const render::RenderRequest& request);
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
    };
    Job makeJob(const render::RenderRequest& request);
    // Capture is performed on the scene owner thread. The worker only reads
    // immutable bases and the copies carried by each job.
    std::shared_ptr<const scene::Runtime> captureOwner_;
    std::shared_ptr<const scene::ResourceCatalog> captureResources_;
    std::shared_ptr<const std::vector<scene::DrawItem>> captureBase_;
    uint64_t captureRevision_=0,captureGeneration_=0;
    void run();
    bool software_, stopping_=false;
    CseWarpProgressV1 progress_{};
    std::mutex mutex_;
    std::condition_variable ready_;
    std::unique_ptr<Job> pending_;
    std::thread thread_;
};
}

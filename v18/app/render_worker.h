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
        std::vector<scene::DrawItem> items;
        Completion done;
        std::shared_ptr<std::promise<RenderedFrame>> promise;
        std::chrono::steady_clock::time_point queuedAt{};
        bool measureQueue=false;
    };
    static Job makeJob(const render::RenderRequest& request);
    void run();
    bool software_, stopping_=false;
    CseWarpProgressV1 progress_{};
    std::mutex mutex_;
    std::condition_variable ready_;
    std::unique_ptr<Job> pending_;
    std::thread thread_;
};
}

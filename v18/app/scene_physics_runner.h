#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <functional>
namespace cse::warp::viewer {
class ScenePhysics;
class ScenePhysicsRunner final {
public:
    explicit ScenePhysicsRunner(ScenePhysics& physics,std::function<void()> changed={},bool resumeFromNow=false);
    ~ScenePhysicsRunner();
    ScenePhysicsRunner(const ScenePhysicsRunner&)=delete;
    ScenePhysicsRunner& operator=(const ScenePhysicsRunner&)=delete;
    bool takeChanged() { return changed_.exchange(false); }
    // Presentation cadence chooses the integration interval, never elapsed time.
    void setPresentationFps(double fps,double renderMilliseconds);
    double targetHz() const { return targetHz_.load(); }
private:
    void run();
    ScenePhysics& physics_;
    std::atomic<bool> changed_{false};
    std::atomic<double> targetHz_{60.0};
    // Updated only on the presentation thread.
    std::chrono::steady_clock::time_point lastRateUpdate_{};
    std::mutex mutex_;
    std::condition_variable wake_;
    std::atomic<bool> stop_{false};
    std::function<void()> notify_;
    bool resumeFromNow_=false;
    std::thread thread_;
};
}

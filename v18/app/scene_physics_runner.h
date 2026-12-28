#pragma once
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
namespace cse::warp::viewer {
class ScenePhysics;
class ScenePhysicsRunner final {
public:
    explicit ScenePhysicsRunner(ScenePhysics& physics);
    ~ScenePhysicsRunner();
    ScenePhysicsRunner(const ScenePhysicsRunner&)=delete;
    ScenePhysicsRunner& operator=(const ScenePhysicsRunner&)=delete;
    bool takeChanged() { return changed_.exchange(false); }
private:
    void run();
    ScenePhysics& physics_;
    std::atomic<bool> changed_{false};
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stop_=false;
    std::thread thread_;
};
}

#include "scene_physics_runner.h"
#include "scene_physics.h"
#include <algorithm>
#include <chrono>
namespace cse::warp::viewer {
ScenePhysicsRunner::ScenePhysicsRunner(ScenePhysics& physics)
    : physics_(physics), thread_([this]{run();}) {}
ScenePhysicsRunner::~ScenePhysicsRunner() {
    { std::lock_guard<std::mutex> lock(mutex_); stop_=true; }
    wake_.notify_one();
    if(thread_.joinable())thread_.join();
}
void ScenePhysicsRunner::run() {
    using Clock=std::chrono::steady_clock;
    auto previous=Clock::now();
    std::unique_lock<std::mutex> lock(mutex_);
    while(!stop_) {
        if(wake_.wait_for(lock,std::chrono::milliseconds(33),[this]{return stop_;}))break;
        const auto now=Clock::now();
        const float dt=std::min(.1f,std::chrono::duration<float>(now-previous).count());
        previous=now;
        lock.unlock();
        if(physics_.moving()) { physics_.step(dt); changed_.store(true); }
        lock.lock();
    }
}
}

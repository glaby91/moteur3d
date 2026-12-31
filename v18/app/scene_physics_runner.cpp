#include "scene_physics_runner.h"
#include "scene_physics.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>
namespace cse::warp::viewer {
ScenePhysicsRunner::ScenePhysicsRunner(ScenePhysics& physics,std::function<void()> changed,bool resumeFromNow)
    : physics_(physics), notify_(std::move(changed)), resumeFromNow_(resumeFromNow), thread_([this]{run();}) {}
ScenePhysicsRunner::~ScenePhysicsRunner() {
    stop_.store(true);
    physics_.wakeRunner();
    wake_.notify_all();
    if(thread_.joinable())thread_.join();
}
void ScenePhysicsRunner::setPresentationFps(double fps,double renderMilliseconds) {
    if(!std::isfinite(fps) || fps<=0)return;
    const auto now=std::chrono::steady_clock::now();
    if(lastRateUpdate_.time_since_epoch().count() &&
       now-lastRateUpdate_<std::chrono::milliseconds(500))return;
    lastRateUpdate_=now;
    const double current=targetHz_.load();
    // Probe upward when the renderer has headroom, so a low initial cadence
    // cannot permanently prevent a faster machine from reaching 200 Hz.
    const bool headroom=std::isfinite(renderMilliseconds) && renderMilliseconds>0 &&
        renderMilliseconds<.8*1000./current && fps>=.9*current;
    const double target=std::clamp(headroom ? current*1.1+1. : fps,35.,200.);
    if(std::abs(target-current)>=1.)targetHz_.store(target);
}
void ScenePhysicsRunner::run() {
    using Clock=std::chrono::steady_clock;
    Clock::time_point previous{}, movementStart{};
    double accumulator=0.;
    while(!stop_.load()) {
        const auto start=physics_.waitForMovement(stop_);
        if(stop_.load())break;
        if(start!=movementStart) {
            movementStart=start;
            // A benchmark suspension must not advance the scene by the time
            // spent running the benchmark.
            previous=resumeFromNow_ ? Clock::now() : start;
            resumeFromNow_=false;
            accumulator=0.;
        }
        const auto now=Clock::now();
        accumulator+=std::chrono::duration<double>(now-previous).count();
        const double dt=1./targetHz_.load();
        // The simulation owns wall time. Rendering never blocks this loop.
        while(accumulator>=dt && !stop_.load()) {
            physics_.step(float(dt),false);
            // Only one presentation notification may be outstanding.
            if(!changed_.exchange(true) && notify_)notify_();
            accumulator-=dt;
            if(!physics_.moving()) { accumulator=0.;break; }
        }
        previous=now;
        std::unique_lock<std::mutex> lock(mutex_);
        wake_.wait_for(lock,std::chrono::milliseconds(2),[this]{return stop_.load();});
    }
}
}

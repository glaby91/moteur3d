#include "function_profile.h"
namespace cse::warp::profile {
Local& local() { thread_local Local value; return value; }
namespace {
std::atomic<bool> enabled{false};
std::mutex mutex;
ActivitySnapshot activities;
}
void setActivitiesEnabled(bool value) { enabled.store(value,std::memory_order_relaxed); }
bool activitiesEnabled() { return enabled.load(std::memory_order_relaxed); }
void recordActivity(ActivityId id,double ms) {
    if(!activitiesEnabled())return;
    std::lock_guard<std::mutex> lock(mutex);
    auto& s=activities.values[static_cast<size_t>(id)];
    s.inclusive+=ms; s.exclusive+=ms; if(ms>s.maximum)s.maximum=ms; ++s.calls;
}
ActivitySnapshot activitySnapshot() {
    std::lock_guard<std::mutex> lock(mutex); return activities;
}
void resetActivities() {
    std::lock_guard<std::mutex> lock(mutex); activities={};
}
}

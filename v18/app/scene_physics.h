#pragma once

#include "../../engine/physics/physics_core.h"
#include "../../engine/scene/object_scene_runtime.h"
#include <QJsonArray>
#include <QString>
#include <QStringList>
#include <functional>
#include <mutex>
#include <vector>

namespace cse::warp::viewer {

// Executes the scene's authored prismatic joints on the physics world.
class ScenePhysics final {
public:
    explicit ScenePhysics(std::shared_ptr<scene::Runtime> runtime);
    bool available() const { return !joints_.empty(); }
    bool moving() const;
    bool enabled() const { std::lock_guard<std::recursive_mutex> lock(mutex_); return enabled_; }
    void setEnabled(bool value) { std::lock_guard<std::recursive_mutex> lock(mutex_); enabled_=value; }
    void toggle();
    void setTarget(int joint, float fraction);
    bool configure(int joint, float speed, float force, float resistance);
    void step(float seconds);
    QJsonArray state() const;
    QStringList describe() const;
    QStringList scriptDescription() const;
    std::function<void(const QString&)> log;
private:
    struct Joint {
        std::string instance, part, body, slider;
        physics::Vec3 axis;
        float minimum=0, maximum=0, last=0;
    };
    mutable std::recursive_mutex mutex_;
    std::shared_ptr<scene::Runtime> runtime_;
    physics::World world_;
    std::vector<Joint> joints_;
    bool enabled_=true, open_=false;
};
} // namespace cse::warp::viewer


#pragma once

#include "../../engine/physics/physics_core.h"
#include "../../engine/scene/object_scene_runtime.h"
#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

namespace cse::warp::viewer {

// Executes the scene's authored prismatic joints on the physics world.
class ScenePhysics final {
public:
    explicit ScenePhysics(std::shared_ptr<scene::Runtime> runtime);
    bool available() const { return !joints_.empty(); }
    bool moving() const;
    bool enabled() const { return enabled_; }
    void setEnabled(bool value) { enabled_=value; }
    void toggle();
    void setTarget(int joint, float fraction);
    void step(float seconds);
    QStringList describe() const;
    QStringList scriptDescription() const;
    std::function<void(const QString&)> log;
private:
    struct Joint {
        std::string instance, part, body, slider;
        physics::Vec3 axis;
        float minimum=0, maximum=0, last=0;
    };
    std::shared_ptr<scene::Runtime> runtime_;
    physics::World world_;
    std::vector<Joint> joints_;
    bool enabled_=true, open_=false;
};
} // namespace cse::warp::viewer

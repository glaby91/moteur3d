#pragma once
#include <utility>
#include "../../engine/physics/collision_world.h"
#include "../../engine/scene/object_scene_runtime.h"
#include <memory>
#include <string>
#include <vector>

namespace cse::warp::viewer {
// Converts published scene instances to shared physics meshes. Transform
// changes refit the instance tree without rebuilding mesh trees.
class SceneCollision final {
public:
    explicit SceneCollision(std::shared_ptr<scene::Runtime> runtime) : runtime_(std::move(runtime)) {}
    bool synchronize(std::string& error);
    const physics::CollisionWorld& world() const { return world_; }
private:
    struct Placement { std::size_t drawIndex; physics::CollisionWorld::InstanceId id; scene::Matrix4 matrix; };
    std::shared_ptr<scene::Runtime> runtime_;
    physics::CollisionWorld world_;
    std::vector<Placement> placements_;
    std::uint64_t revision_=0;
    bool initialized_=false;
};
}

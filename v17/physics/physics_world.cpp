#include "physics_world.h"
#include <algorithm>
#include <cmath>

namespace warp::physics {

void World::addBody(Body body) {
    bodies_.push_back(std::move(body));
}

void World::addSlidingConstraint(SlidingConstraint constraint) {
    constraint.targetOffset = std::clamp(constraint.targetOffset,
                                         constraint.minOffset, constraint.maxOffset);
    sliding_.push_back(std::move(constraint));
}

bool World::setTargetOffset(const std::string& bodyId, float offset) {
    for (auto& constraint : sliding_) {
        if (constraint.bodyId == bodyId) {
            constraint.targetOffset = std::clamp(offset, constraint.minOffset,
                                                constraint.maxOffset);
            return true;
        }
    }
    return false;
}

void World::step(float dt) {
    if (dt <= 0.0f) return;
    dt = std::min(dt, 0.05f);

    for (auto& body : bodies_) {
        if (!body.dynamic) continue;
        body.velocity = body.velocity + gravity_ * dt;
        body.transform.position = body.transform.position + body.velocity * dt;
    }

    for (const auto& constraint : sliding_) {
        auto it = std::find_if(bodies_.begin(), bodies_.end(),
                               [&](const Body& body) { return body.id == constraint.bodyId; });
        if (it == bodies_.end()) continue;

        const float current = it->transform.position.x * constraint.axis.x
                            + it->transform.position.y * constraint.axis.y
                            + it->transform.position.z * constraint.axis.z;
        const float error = constraint.targetOffset - current;
        const float step = std::clamp(error, -constraint.speed * dt, constraint.speed * dt);
        it->transform.position = it->transform.position + constraint.axis * step;
        it->velocity = it->velocity * std::exp(-constraint.damping * dt);
    }
}

const Body* World::findBody(const std::string& id) const {
    const auto it = std::find_if(bodies_.begin(), bodies_.end(),
                                 [&](const Body& body) { return body.id == id; });
    return it == bodies_.end() ? nullptr : &*it;
}

} // namespace warp::physics

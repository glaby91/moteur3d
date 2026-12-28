#include "physics_core.h"
#include <algorithm>
#include <cmath>
#include <algorithm>

namespace cse::warp::physics {

void World::setGravity(Vec3 gravity) { gravity_ = gravity; }
void World::setEventSink(EventSink sink) { sink_ = std::move(sink); }

bool World::addBody(Body body) {
    if (body.id.empty() || findBody(body.id)) return false;
    bodies_.push_back(std::move(body));
    return true;
}

bool World::addSlider(SliderConstraint slider) {
    if (slider.id.empty() || slider.bodyId.empty() || findSlider(slider.id)
        || !findBody(slider.bodyId) || slider.maxOffset < slider.minOffset) return false;
    slider.offset = std::clamp(slider.offset, slider.minOffset, slider.maxOffset);
    slider.target = std::clamp(slider.target, slider.minOffset, slider.maxOffset);
    sliders_.push_back(std::move(slider));
    return true;
}

bool World::enableMotor(const std::string& id, bool enabled) {
    auto* s = findSlider(id);
    if (!s) return false;
    s->motor = enabled ? MotorState::Enabled : MotorState::Disabled;
    dispatch({EventType::MotorChanged, s->bodyId, enabled ? 1.0f : 0.0f});
    return true;
}

bool World::setTarget(const std::string& id, float target) {
    auto* s = findSlider(id);
    if (!s) return false;
    s->target = std::clamp(target, s->minOffset, s->maxOffset);
    return true;
}

bool World::configureSlider(const std::string& id, float speed, float force, float resistance) {
    auto* s = findSlider(id);
    if (!s || !std::isfinite(speed) || !std::isfinite(force) || !std::isfinite(resistance)
        || speed <= 0 || force < 0 || resistance < 0) return false;
    s->maxSpeed = speed; s->motorForce = force; s->resistance = resistance;
    return true;
}

bool World::applyForce(const std::string& id, Vec3 force) {
    auto* b = findBody(id);
    if (!b || b->mode != BodyMode::Dynamic) return false;
    b->accumulatedForce = b->accumulatedForce + force;
    return true;
}

void World::step(float dt) {
    if (dt <= 0) return;
    dt = std::min(dt, 0.05f);

    for (auto& b : bodies_) {
        if (b.mode != BodyMode::Dynamic || b.mass <= 0) continue;
        const Vec3 acceleration = gravity_ + b.accumulatedForce * (1.0f / b.mass);
        b.velocity = b.velocity + acceleration * dt;
        b.transform.position = b.transform.position + b.velocity * dt;
        b.accumulatedForce = {};
    }

    for (auto& s : sliders_) {
        auto* b = findBody(s.bodyId);
        if (!b) continue;

        const float delta = s.target - s.offset;
        const float limit = std::max(0.0f, s.maxSpeed) * dt;
        const float movement = std::clamp(delta, -limit, limit);
        const float requestedForce = std::abs(movement) > 0 ? s.motorForce : 0;

        if (s.motor == MotorState::Enabled && requestedForce < s.resistance
            && std::abs(movement) > 0) {
            s.motor = MotorState::Blocked;
            dispatch({EventType::Blocked, s.bodyId, requestedForce});
            continue;
        }

        if (s.motor != MotorState::Enabled) continue;
        const bool reached = std::abs(delta) <= limit;
        s.offset = reached ? s.target : s.offset + movement;
        b->transform.position = b->transform.position + s.axis * movement;
        dispatch({EventType::TransformChanged, s.bodyId, s.offset});

        const bool atMin = s.offset <= s.minOffset && s.target <= s.minOffset;
        const bool atMax = s.offset >= s.maxOffset && s.target >= s.maxOffset;
        if (atMin || atMax) {
            s.offset = atMin ? s.minOffset : s.maxOffset;
            s.motor = MotorState::AtLimit;
            dispatch({EventType::LimitReached, s.bodyId, s.offset});
        } else if (reached) {
            s.motor = MotorState::Disabled;
            dispatch({EventType::MotorChanged, s.bodyId, 0.f});
        }
    }
}

Body* World::findBody(const std::string& id) {
    for (auto& b : bodies_) if (b.id == id) return &b;
    return nullptr;
}
SliderConstraint* World::findSlider(const std::string& id) {
    for (auto& s : sliders_) if (s.id == id) return &s;
    return nullptr;
}
const Body* World::body(const std::string& id) const {
    for (const auto& b : bodies_) if (b.id == id) return &b;
    return nullptr;
}
const SliderConstraint* World::slider(const std::string& id) const {
    for (const auto& s : sliders_) if (s.id == id) return &s;
    return nullptr;
}
void World::dispatch(Event event) const { if (sink_) sink_(std::move(event)); }

} // namespace cse::warp::physics


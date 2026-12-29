#include "physics_core.h"
#include <algorithm>
#include <cmath>

namespace cse::warp::physics {
namespace {
bool finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
}

void World::setGravity(Vec3 gravity) { if (finite(gravity)) gravity_ = gravity; }
void World::setEventSink(EventSink sink) { sink_ = std::move(sink); }

bool World::addBody(Body body) {
    if (body.id.empty() || !finite(body.transform.position) ||
        !finite(body.transform.rotation) || !finite(body.velocity) || !finite(body.accumulatedForce) ||
        !std::isfinite(body.mass) || body.mass <= 0) return false;
    const std::size_t index=bodies_.size();
    const auto inserted=bodyById_.emplace(body.id,index);
    if(!inserted.second)return false;
    const bool dynamic=body.mode==BodyMode::Dynamic;
    try {
        if(dynamic)dynamicBodies_.push_back(index);
        try {bodies_.push_back(std::move(body));}
        catch(...) {if(dynamic)dynamicBodies_.pop_back();throw;}
    } catch(...) {bodyById_.erase(inserted.first);throw;}
    return true;
}

bool World::addSlider(SliderConstraint slider) {
    if (slider.id.empty() || slider.bodyId.empty() || !finite(slider.axis) ||
        !std::isfinite(slider.minOffset) || !std::isfinite(slider.maxOffset) ||
        !std::isfinite(slider.offset) || !std::isfinite(slider.target) ||
        !std::isfinite(slider.maxSpeed) || slider.maxSpeed <= 0 ||
        !std::isfinite(slider.motorForce) || slider.motorForce < 0 ||
        !std::isfinite(slider.resistance) || slider.resistance < 0 ||
        slider.maxOffset < slider.minOffset) return false;
    const double length = std::hypot(double(slider.axis.x), double(slider.axis.y), double(slider.axis.z));
    if (!(length > 1.e-12)) return false;
    slider.axis = slider.axis * float(1.0 / length);
    slider.offset = std::clamp(slider.offset, slider.minOffset, slider.maxOffset);
    slider.target = std::clamp(slider.target, slider.minOffset, slider.maxOffset);
    const auto body=bodyById_.find(slider.bodyId);
    if(body==bodyById_.end())return false;
    const auto inserted=sliderById_.emplace(slider.id,sliders_.size());
    if(!inserted.second)return false;
    try {
        sliderBodies_.push_back(body->second);
        try {sliders_.push_back(std::move(slider));}
        catch(...) {sliderBodies_.pop_back();throw;}
    } catch(...) {sliderById_.erase(inserted.first);throw;}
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
    if (!s || !std::isfinite(target)) return false;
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
    if (!b || b->mode != BodyMode::Dynamic || !finite(force)) return false;
    const Vec3 total = b->accumulatedForce + force;
    if (!finite(total)) return false;
    b->accumulatedForce = total;
    return true;
}

void World::step(float dt) {
    if (!std::isfinite(dt) || dt <= 0) return;
    dt = std::min(dt, 0.05f);

    for (const auto index:dynamicBodies_) {
        auto& b=bodies_[index];
        if (b.mass <= 0) continue;
        const Vec3 acceleration = gravity_ + b.accumulatedForce * (1.0f / b.mass);
        b.velocity = b.velocity + acceleration * dt;
        b.transform.position = b.transform.position + b.velocity * dt;
        b.accumulatedForce = {};
    }

    for (std::size_t i=0;i<sliders_.size();++i) {
        auto& s=sliders_[i];
        if(s.motor!=MotorState::Enabled)continue;
        auto* b=&bodies_[sliderBodies_[i]];

        const float delta = s.target - s.offset;
        const float limit = std::max(0.0f, s.maxSpeed) * dt;
        const float movement = std::clamp(delta, -limit, limit);
        const float requestedForce = std::abs(movement) > 0 ? s.motorForce : 0;

        if (requestedForce < s.resistance && std::abs(movement) > 0) {
            s.motor = MotorState::Blocked;
            dispatch({EventType::Blocked, s.bodyId, requestedForce});
            continue;
        }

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
    const auto it=bodyById_.find(id);
    return it==bodyById_.end()?nullptr:&bodies_[it->second];
}
SliderConstraint* World::findSlider(const std::string& id) {
    const auto it=sliderById_.find(id);
    return it==sliderById_.end()?nullptr:&sliders_[it->second];
}
const Body* World::body(const std::string& id) const {
    const auto it=bodyById_.find(id);
    return it==bodyById_.end()?nullptr:&bodies_[it->second];
}
const SliderConstraint* World::slider(const std::string& id) const {
    const auto it=sliderById_.find(id);
    return it==sliderById_.end()?nullptr:&sliders_[it->second];
}
void World::dispatch(Event event) const { if (sink_) sink_(std::move(event)); }

} // namespace cse::warp::physics


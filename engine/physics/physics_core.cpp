#include "physics_core.h"
#include <algorithm>
#include <cmath>

namespace cse::warp::physics {
namespace {
bool finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
float dot(Vec3 a,Vec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
Vec3 cross(Vec3 a,Vec3 b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
Quaternion normalized(Quaternion q) {
    const float n=std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
    return n>1.e-8f?Quaternion{q.x/n,q.y/n,q.z/n,q.w/n}:Quaternion{};
}
void rotate(Body& b,float dt) {
    const Vec3 v=b.angularVelocity*(.5f*dt);const auto q=b.orientation;
    b.orientation=normalized({q.x+v.x*q.w+v.y*q.z-v.z*q.y,
        q.y-v.x*q.z+v.y*q.w+v.z*q.x,q.z+v.x*q.y-v.y*q.x+v.z*q.w,
        q.w-v.x*q.x-v.y*q.y-v.z*q.z});
}
}

void World::setGravity(Vec3 gravity) {
    if(!finite(gravity))return;
    if(gravity.x!=gravity_.x || gravity.y!=gravity_.y || gravity.z!=gravity_.z)
        for(const auto index:dynamicBodies_){bodies_[index].sleeping=false;bodies_[index].quietSeconds=0;}
    gravity_=gravity;
}
void World::setEventSink(EventSink sink) { sink_ = std::move(sink); }

bool World::addBody(Body body) {
    if (body.id.empty() || !finite(body.transform.position) ||
        !finite(body.transform.rotation) || !finite(body.velocity) || !finite(body.accumulatedForce) ||
        !std::isfinite(body.mass) || body.mass <= 0 || !finite(body.angularVelocity) ||
        !std::isfinite(body.restitution) || body.restitution<0 || body.restitution>1 ||
        !std::isfinite(body.friction) || body.friction<0 || body.friction>2 ||
        !std::isfinite(body.orientation.x) || !std::isfinite(body.orientation.y) ||
        !std::isfinite(body.orientation.z) || !std::isfinite(body.orientation.w)) return false;
    if(body.shape==Shape::Sphere && (!std::isfinite(body.radius) || body.radius<=0))return false;
    if(body.shape==Shape::Plane) {
        const float n=std::sqrt(dot(body.planeNormal,body.planeNormal));
        if(body.mode!=BodyMode::Static || !finite(body.planeNormal) || !std::isfinite(n) || n<1.e-6f)return false;
        body.planeNormal=body.planeNormal*(1.f/n);
    }
    body.orientation=normalized(body.orientation);
    if(body.mode==BodyMode::Static){body.velocity={};body.angularVelocity={};}
    if(body.shape==Shape::Sphere)spheres_.reserve(spheres_.size()+1);
    if(body.shape==Shape::Plane)planes_.reserve(planes_.size()+1);
    const std::size_t index=bodies_.size();
    const auto inserted=bodyById_.emplace(body.id,index);
    if(!inserted.second)return false;
    const bool dynamic=body.mode==BodyMode::Dynamic;
    try {
        if(dynamic)dynamicBodies_.push_back(index);
        try {bodies_.push_back(std::move(body));}
        catch(...) {if(dynamic)dynamicBodies_.pop_back();throw;}
    } catch(...) {bodyById_.erase(inserted.first);throw;}
    if(bodies_.back().shape==Shape::Sphere)spheres_.push_back(index);
    if(bodies_.back().shape==Shape::Plane)planes_.push_back(index);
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
    b->sleeping=false;b->quietSeconds=0;
    return true;
}

void World::step(float dt) {
    if (!std::isfinite(dt) || dt <= 0) return;
    dt = std::min(dt, 0.05f);

    for (const auto index:dynamicBodies_) {
        auto& b=bodies_[index];
        if (b.mass <= 0 || b.sleeping) continue;
        const Vec3 acceleration = gravity_ + b.accumulatedForce * (1.0f / b.mass);
        b.velocity = b.velocity + acceleration * dt;
        b.transform.position = b.transform.position + b.velocity * dt;
        rotate(b,dt);
        b.accumulatedForce = {};
    }
    solveContacts();
    for(const auto index:dynamicBodies_) {
        auto& b=bodies_[index];
        if(b.sleeping)continue;
        if(dot(b.velocity,b.velocity)<.0004f && dot(b.angularVelocity,b.angularVelocity)<.0004f) {
            b.quietSeconds+=dt;
            if(b.quietSeconds>=.5f) {b.sleeping=true;b.velocity={};b.angularVelocity={};}
        }else b.quietSeconds=0;
    }

    for (std::size_t i=0;i<sliders_.size();++i) {
        auto& s=sliders_[i];
        if(s.motor!=MotorState::Enabled)continue;
        auto* b=&bodies_[sliderBodies_[i]];

        const float delta = s.target - s.offset;
        if(std::abs(delta)<1.e-6f) {
            s.motor=MotorState::Disabled;
            dispatch({EventType::MotorChanged,s.bodyId,0.f});
            continue;
        }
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

// Sweep spheres along X, then resolve sphere/sphere and sphere/plane contacts.
void World::solveContacts() {
    if(spheres_.empty())return;
    sweep_=spheres_;
    std::sort(sweep_.begin(),sweep_.end(),[&](size_t a,size_t b){
        return bodies_[a].transform.position.x-bodies_[a].radius <
               bodies_[b].transform.position.x-bodies_[b].radius;
    });
    const auto contact=[&](Body& a,Body& b,Vec3 normal,float depth) {
        if(dot(a.velocity-b.velocity,normal)<-.1f) {
            if(a.mode==BodyMode::Dynamic && a.sleeping){a.sleeping=false;a.quietSeconds=0;}
            if(b.mode==BodyMode::Dynamic && b.sleeping){b.sleeping=false;b.quietSeconds=0;}
        }
        const float ia=a.mode==BodyMode::Dynamic && !a.sleeping?1.f/a.mass:0.f;
        const float ib=b.mode==BodyMode::Dynamic && !b.sleeping?1.f/b.mass:0.f;
        if(ia+ib==0 || depth<=0)return;
        const float ra=a.shape==Shape::Sphere?a.radius:0.f;
        const float rb=b.shape==Shape::Sphere?b.radius:0.f;
        const float ja=ra>0?2.5f*ia/(ra*ra):0.f, jb=rb>0?2.5f*ib/(rb*rb):0.f;
        const Vec3 armA=normal*(-ra),armB=normal*rb;
        const Vec3 va=a.velocity+cross(a.angularVelocity,armA);
        const Vec3 vb=b.velocity+cross(b.angularVelocity,armB);
        Vec3 relative=va-vb;
        const float vn=dot(relative,normal);
        float impulse=0;
        if(vn<0) {
            const float bounce=vn<-.5f?std::min(a.restitution,b.restitution):0.f;
            impulse=-(1.f+bounce)*vn/(ia+ib);
            const Vec3 j=normal*impulse;
            a.velocity=a.velocity+j*ia;b.velocity=b.velocity-j*ib;
            a.angularVelocity=a.angularVelocity+cross(armA,j)*ja;
            b.angularVelocity=b.angularVelocity-cross(armB,j)*jb;
            relative=(a.velocity+cross(a.angularVelocity,armA))-(b.velocity+cross(b.angularVelocity,armB));
            Vec3 tangent=relative-normal*dot(relative,normal);
            const float length=std::sqrt(dot(tangent,tangent));
            if(length>1.e-6f) {
                tangent=tangent*(1.f/length);
                const Vec3 ta=cross(armA,tangent),tb=cross(armB,tangent);
                const float denom=ia+ib+ja*dot(ta,ta)+jb*dot(tb,tb);
                const float bound=std::sqrt(a.friction*b.friction)*impulse;
                const Vec3 friction=tangent*std::clamp(-length/denom,-bound,bound);
                a.velocity=a.velocity+friction*ia;b.velocity=b.velocity-friction*ib;
                a.angularVelocity=a.angularVelocity+cross(armA,friction)*ja;
                b.angularVelocity=b.angularVelocity-cross(armB,friction)*jb;
            }
        }
        const Vec3 correction=normal*(.8f*std::max(0.f,depth-.001f)/(ia+ib));
        a.transform.position=a.transform.position+correction*ia;
        b.transform.position=b.transform.position-correction*ib;
    };
    for(size_t i=0;i<sweep_.size();++i) {
        auto& a=bodies_[sweep_[i]];
        for(size_t j=i+1;j<sweep_.size();++j) {
            auto& b=bodies_[sweep_[j]];
            if(b.transform.position.x-b.radius>a.transform.position.x+a.radius)break;
            const Vec3 delta=a.transform.position-b.transform.position;
            const float d2=dot(delta,delta),r=a.radius+b.radius;
            if(d2>=r*r)continue;
            const float d=std::sqrt(std::max(0.f,d2));
            contact(a,b,d>1.e-6f?delta*(1.f/d):Vec3{1,0,0},r-d);
        }
        if(a.mode!=BodyMode::Dynamic)continue;
        for(const auto index:planes_) {
            auto& b=bodies_[index];
            const float distance=dot(a.transform.position-b.transform.position,b.planeNormal);
            if(distance<a.radius)contact(a,b,b.planeNormal,a.radius-distance);
        }
    }
}

bool World::hasActiveBodies() const noexcept {
    for(const auto index:dynamicBodies_)if(!bodies_[index].sleeping)return true;
    return false;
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


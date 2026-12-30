#pragma once
#include <cstddef>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace cse::warp::physics {

struct Vec3 {
    float x=0, y=0, z=0;
    Vec3 operator+(const Vec3& v) const { return {x+v.x,y+v.y,z+v.z}; }
    Vec3 operator-(const Vec3& v) const { return {x-v.x,y-v.y,z-v.z}; }
    Vec3 operator*(float s) const { return {x*s,y*s,z*s}; }
};

struct Transform { Vec3 position{}; Vec3 rotation{}; };

enum class BodyMode { Static, Dynamic, Kinematic };
// Optional collision shapes. A plane is infinite, one-sided and static.
enum class Shape { None, Sphere, Plane };
struct Quaternion { float x=0,y=0,z=0,w=1; };
enum class MotorState { Disabled, Enabled, Blocked, AtLimit };

struct Body {
    std::string id;
    Transform transform{};
    Vec3 velocity{};
    Vec3 accumulatedForce{};
    float mass = 1.0f;
    BodyMode mode = BodyMode::Dynamic;
    Shape shape = Shape::None;
    float radius=0, restitution=.1f, friction=.5f;
    Vec3 planeNormal{0,1,0}, angularVelocity{};
    Quaternion orientation{};
    bool sleeping=false;
    float quietSeconds=0;
};

struct SliderConstraint {
    std::string id;
    std::string bodyId;
    Vec3 axis{1,0,0};
    float minOffset = 0;
    float maxOffset = 1;
    float offset = 0;
    float target = 0;
    float maxSpeed = 1;
    float motorForce = 0;
    float resistance = 0;
    float damping = 8;
    MotorState motor = MotorState::Disabled;
};

enum class EventType { TransformChanged, LimitReached, Blocked, MotorChanged };

struct Event {
    EventType type;
    std::string objectId;
    float value = 0;
};

class World {
public:
    using EventSink = std::function<void(const Event&)>;

    void setGravity(Vec3 gravity);
    void setEventSink(EventSink sink);
    bool addBody(Body body);
    bool addSlider(SliderConstraint slider);
    bool enableMotor(const std::string& id, bool enabled);
    bool setTarget(const std::string& id, float target);
    bool configureSlider(const std::string& id, float maxSpeed, float motorForce, float resistance);
    bool applyForce(const std::string& id, Vec3 force);
    void step(float deltaSeconds);

    const Body* body(const std::string& id) const;
    const SliderConstraint* slider(const std::string& id) const;
    bool hasActiveBodies() const noexcept;
    const std::vector<Body>& bodies() const { return bodies_; }
    const std::vector<SliderConstraint>& sliders() const { return sliders_; }

private:
    void dispatch(Event event) const;
    void solveContacts();
    Body* findBody(const std::string& id);
    SliderConstraint* findSlider(const std::string& id);

    Vec3 gravity_{0,-9.81f,0};
    EventSink sink_;
    std::vector<Body> bodies_;
    std::vector<SliderConstraint> sliders_;
    // Bodies and sliders are append-only. Indices survive vector reallocations.
    std::unordered_map<std::string,std::size_t> bodyById_,sliderById_;
    std::vector<std::size_t> dynamicBodies_,sliderBodies_,spheres_,planes_,sweep_;
};

} // namespace cse::warp::physics


#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace warp::physics {

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
};

struct Transform {
    Vec3 position{};
    Vec3 rotation{};
};

struct Body {
    std::string id;
    Transform transform{};
    Vec3 velocity{};
    float mass = 1.0f;
    bool dynamic = true;
};

struct SlidingConstraint {
    std::string bodyId;
    Vec3 axis{1.0f, 0.0f, 0.0f};
    float minOffset = 0.0f;
    float maxOffset = 1.0f;
    float targetOffset = 0.0f;
    float speed = 1.0f;
    float damping = 8.0f;
};

class World {
public:
    void setGravity(const Vec3& gravity) { gravity_ = gravity; }
    void addBody(Body body);
    void addSlidingConstraint(SlidingConstraint constraint);
    bool setTargetOffset(const std::string& bodyId, float offset);
    void step(float deltaSeconds);
    const Body* findBody(const std::string& id) const;
    const std::vector<Body>& bodies() const { return bodies_; }

private:
    Vec3 gravity_{0.0f, -9.81f, 0.0f};
    std::vector<Body> bodies_;
    std::vector<SlidingConstraint> sliding_;
};

} // namespace warp::physics

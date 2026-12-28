#pragma once
#include "collision_world.h"

namespace cse::warp::physics {
struct CharacterSettings {
    float eyeHeight=1.70f, bodyHeight=1.76f, crouchEyeHeight=1.05f, crouchBodyHeight=1.16f;
    float radius=.23f, stepUp=.34f, stepDown=.48f, minFloorNormalY=.64f;
    float gravity=9.81f, maxSubstep=.075f, jumpSpeed=3.4f;
};
struct CharacterState {
    Vec3 feet{}, lastSafeFeet{};
    float verticalVelocity=0;
    bool grounded=false, crouched=false, hasSafeGround=false;
};
// Geometry queries are owned by physics. The camera supplies horizontal
// displacement and reads the resulting eye position.
class CharacterController final {
public:
    explicit CharacterController(CharacterSettings settings={}) : settings_(settings) {}
    void spawn(const CollisionWorld&,Vec3 eye);
    void advance(const CollisionWorld&,Vec3 horizontalDisplacement,float seconds);
    bool jump();
    bool crouch(const CollisionWorld&,bool enabled);
    Vec3 eye() const;
    const CharacterState& state() const { return state_; }
private:
    bool support(const CollisionWorld&,float x,float z,float top,float bottom,float& height) const;
    bool blocked(const CollisionWorld&,Vec3 from,Vec3 to) const;
    bool ceiling(const CollisionWorld&,Vec3 feet,bool crouched) const;
    bool paverSupport(const CollisionWorld&,Vec3 next,float previous,float detected) const;
    CharacterSettings settings_;
    CharacterState state_;
};
}

#include "character_controller.h"
#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace cse::warp::physics {
CharacterController::CharacterController(CharacterSettings settings) : settings_(settings) {
    const CharacterSettings defaults{};
    auto positive=[](float& value,float fallback) {
        if(!std::isfinite(value) || value<=0) value=fallback;
    };
    positive(settings_.eyeHeight,defaults.eyeHeight);
    positive(settings_.bodyHeight,defaults.bodyHeight);
    positive(settings_.crouchEyeHeight,defaults.crouchEyeHeight);
    positive(settings_.crouchBodyHeight,defaults.crouchBodyHeight);
    positive(settings_.radius,defaults.radius);
    positive(settings_.stepUp,defaults.stepUp);
    positive(settings_.stepDown,defaults.stepDown);
    positive(settings_.gravity,defaults.gravity);
    positive(settings_.jumpSpeed,defaults.jumpSpeed);
    positive(settings_.maxSubstep,defaults.maxSubstep);
    settings_.maxSubstep=std::clamp(settings_.maxSubstep,.01f,1.f);
    if(!std::isfinite(settings_.minFloorNormalY) || settings_.minFloorNormalY<0 ||
       settings_.minFloorNormalY>1) settings_.minFloorNormalY=defaults.minFloorNormalY;
}
bool CharacterController::support(const CollisionWorld& w,float x,float z,float top,float bottom,float& y) const {
    for(int n=0;n<16 && top>bottom+.0001f;++n) {
        const auto h=w.raycast({x,top,z},{0,-1,0},top-bottom);
        if(!h.hit)return false;
        const float at=top-h.distance;
        if(h.normal.y>=settings_.minFloorNormalY){y=at;return true;}
        top=at-.003f;
    }
    return false;
}
void CharacterController::spawn(const CollisionWorld& w,Vec3 cameraEye) {
    state_={};
    if(!std::isfinite(cameraEye.x)||!std::isfinite(cameraEye.y)||!std::isfinite(cameraEye.z))return;
    state_.feet=cameraEye-Vec3{0,settings_.eyeHeight,0};
    float floor=0;
    if(support(w,cameraEye.x,cameraEye.z,cameraEye.y-.05f,cameraEye.y-320.f,floor)) {
        state_.feet.y=floor;state_.grounded=state_.hasSafeGround=true;state_.lastSafeFeet=state_.feet;
    }
}
Vec3 CharacterController::eye() const {
    return state_.feet+Vec3{0,state_.crouched?settings_.crouchEyeHeight:settings_.eyeHeight,0};
}
bool CharacterController::jump() {
    if(!state_.grounded)return false;
    state_.verticalVelocity=settings_.jumpSpeed;state_.grounded=false;return true;
}
bool CharacterController::ceiling(const CollisionWorld& w,Vec3 feet,bool crouched) const {
    const float h=crouched?settings_.crouchBodyHeight:settings_.bodyHeight;
    return w.raycast(feet+Vec3{0,settings_.stepUp+.02f,0},{0,1,0},h-settings_.stepUp-.02f).hit;
}
bool CharacterController::crouch(const CollisionWorld& w,bool enabled) {
    if(!enabled && state_.crouched && ceiling(w,state_.feet,false))return false;
    state_.crouched=enabled;return true;
}
bool CharacterController::blocked(const CollisionWorld& w,Vec3 from,Vec3 to) const {
    const Vec3 d{to.x-from.x,0,to.z-from.z};
    const float length=std::sqrt(d.x*d.x+d.z*d.z);
    if(length<1.e-6f)return false;
    const Vec3 dir=d*(1.f/length),side{-dir.z,0,dir.x};
    const float heights[3]={settings_.stepUp+.04f,
        (state_.crouched?settings_.crouchBodyHeight:settings_.bodyHeight)*.56f,
        (state_.crouched?settings_.crouchBodyHeight:settings_.bodyHeight)-.10f};
    for(float h:heights)for(float lateral:{-.8f,0.f,.8f}) {
        const Vec3 start=Vec3{from.x,std::max(from.y,to.y)+h,from.z}+
            dir*(settings_.radius*.90f)+side*(lateral*settings_.radius);
        const auto hit=w.raycast(start,dir,length+.015f);
        if(hit.hit && hit.normal.y<settings_.minFloorNormalY)return true;
    }
    return false;
}
bool CharacterController::paverSupport(const CollisionWorld& w,Vec3 next,float previous,float detected) const {
    const float drop=previous-detected;if(drop<.018f || drop>.18f)return false;
    for(float x:{-.13f,0.f,.13f})for(float z:{-.13f,0.f,.13f}) {
        if(x==0 && z==0)continue;
        float y=0;
        if(support(w,next.x+x,next.z+z,previous+.035f,previous-.035f,y) && std::abs(y-previous)<.022f)return true;
    }
    return false;
}
void CharacterController::advance(const CollisionWorld& w,Vec3 displacement,float dt) {
    if(!std::isfinite(dt) || dt<=0 || !std::isfinite(displacement.x) || !std::isfinite(displacement.z))return;
    dt=std::clamp(dt,0.f,.1f);
    const double distance=std::hypot(double(displacement.x),double(displacement.z));
    // A paused frame or invalid input must not turn a bounded sweep into a teleport.
    if(distance>5.) {
        const float scale=float(5./distance);
        displacement.x*=scale;displacement.z*=scale;
    }
    if(!state_.hasSafeGround) {
        float floor=0;
        if(support(w,state_.feet.x,state_.feet.z,state_.feet.y+settings_.stepUp+.01f,state_.feet.y-320.f,floor)) {
            state_.feet.y=floor;state_.grounded=state_.hasSafeGround=true;state_.lastSafeFeet=state_.feet;
        } else {state_.feet.x+=displacement.x;state_.feet.z+=displacement.z;return;}
    }
    const float length=std::sqrt(displacement.x*displacement.x+displacement.z*displacement.z);
    // Bound work even for a malformed input or a long paused frame.
    const unsigned steps=std::max(1u,unsigned(std::ceil(std::min(length,5.f)/settings_.maxSubstep)));
    const float dx=displacement.x/float(steps),dz=displacement.z/float(steps);
    auto move=[&](float x,float z) {
        if(std::abs(x)+std::abs(z)<1.e-7f)return false;
        const Vec3 from=state_.feet;Vec3 next=from+Vec3{x,0,z};float floor=0;
        const bool floorFound=support(w,next.x,next.z,from.y+settings_.stepUp+.01f,from.y-settings_.stepDown-.01f,floor);
        if(floorFound && state_.grounded) {
            if(floor-from.y>settings_.stepUp+.001f)return false;
            next.y=paverSupport(w,next,from.y,floor)?from.y:floor;
        }
        if(blocked(w,from,next) || ceiling(w,next,state_.crouched))return false;
        state_.feet=next;
        if(!floorFound)state_.grounded=false;
        if(floorFound && state_.grounded) {
            state_.verticalVelocity=0;state_.lastSafeFeet=next;
        }
        return true;
    };
    for(unsigned n=0;n<steps;++n)if(!move(dx,dz)) {move(dx,0);move(0,dz);}
    float floor=0;
    if(state_.grounded && support(w,state_.feet.x,state_.feet.z,state_.feet.y+settings_.stepUp+.01f,
                                  state_.feet.y-settings_.stepDown-.01f,floor)) {
        if(!paverSupport(w,state_.feet,state_.feet.y,floor))state_.feet.y=floor;
        state_.verticalVelocity=0;state_.lastSafeFeet=state_.feet;return;
    }
    state_.grounded=false;
    const float oldY=state_.feet.y;
    state_.verticalVelocity=std::max(-22.f,state_.verticalVelocity-settings_.gravity*dt);
    const float nextY=oldY+state_.verticalVelocity*dt;
    if(nextY>oldY) {
        const float height=state_.crouched?settings_.crouchBodyHeight:settings_.bodyHeight;
        const auto hit=w.raycast(state_.feet+Vec3{0,height-.005f,0},{0,1,0},nextY-oldY+.005f);
        if(hit.hit){state_.feet.y+=std::max(0.f,hit.distance-.005f);state_.verticalVelocity=0;return;}
    }
    if(state_.verticalVelocity<=0 && support(w,state_.feet.x,state_.feet.z,oldY+.02f,nextY-.02f,floor)) {
        state_.feet.y=floor;state_.verticalVelocity=0;state_.grounded=true;state_.lastSafeFeet=state_.feet;
    } else {
        state_.feet.y=nextY;
        if(state_.feet.y<state_.lastSafeFeet.y-320.f) {
            state_.feet=state_.lastSafeFeet;state_.verticalVelocity=0;state_.grounded=true;
        }
    }
}
}

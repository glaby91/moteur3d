#include "../../engine/physics/physics_core.h"
#include <cmath>
#include <string>

int main() {
    using namespace cse::warp::physics;
    World world;
    for(int i=0;i<512;++i) {
        const auto id=std::to_string(i);
        Body body;body.id="body"+id;body.mode=i==0?BodyMode::Dynamic:BodyMode::Kinematic;
        if(!world.addBody(body) || world.addBody(body))return 1;
        if(i==0)continue;
        SliderConstraint slider;slider.id="slider"+id;slider.bodyId=body.id;
        slider.maxSpeed=1;slider.motorForce=10;
        if(!world.addSlider(slider) || world.addSlider(slider))return 2;
    }
    SliderConstraint invalid;invalid.id="missing";invalid.bodyId="unknown";
    if(world.addSlider(invalid) || world.body("unknown") || world.slider("missing"))return 3;
    if(!world.enableMotor("slider511",true) || !world.setTarget("slider511",.5f))return 4;
    world.step(.05f);
    const auto* slider=world.slider("slider511");
    const auto* body=world.body("body511");
    const auto* dynamic=world.body("body0");
    if(!slider || !body || !dynamic || std::abs(slider->offset-.05f)>1.e-6f ||
       std::abs(body->transform.position.x-.05f)>1.e-6f || dynamic->transform.position.y>=0)return 5;
    if(!world.configureSlider("slider511",1,0,1))return 6;
    world.step(.05f);
    if(world.slider("slider511")->motor!=MotorState::Blocked)return 7;
    return 0;
}

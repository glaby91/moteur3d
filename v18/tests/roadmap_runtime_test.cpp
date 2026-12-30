#include "../../engine/physics/physics_core.h"
#include "../../engine/scene/scene_script.h"
#include "../../engine/atmosphere/z_atmosphere.h"
#include <cmath>
#include <cstdio>
#include <limits>

using namespace cse::warp;
int main() {
    int failures=0;
    const auto check=[&](bool ok,const char* name){if(!ok){std::fprintf(stderr,"FAIL %s\n",name);++failures;}};
    check(scene::crossesHour(23.9,.1,0),"midnight forward");
    check(scene::crossesHour(.1,23.9,0),"midnight backward");
    check(scene::crossesHour(17.9,18,18),"hour endpoint");
    check(!scene::crossesHour(18,18.1,18),"no repeat");
    check(!scene::crossesHour(12,12,12),"no change");
    check(!scene::crossesHour(12,25,18),"invalid hour");
    const auto fog=atmosphere::validatedFog({1.f,2000.f,-2.f});
    check(fog.density==.08f && fog.baseHeight==1000 && fog.heightFalloff==0,"fog bounds");
    const auto invalid=atmosphere::validatedFog({std::numeric_limits<float>::quiet_NaN(),0,.04f});
    check(invalid.density==0,"invalid fog disabled");

    physics::World floor;
    physics::Body plane;plane.id="floor";plane.mode=physics::BodyMode::Static;plane.shape=physics::Shape::Plane;
    physics::Body ball;ball.id="ball";ball.shape=physics::Shape::Sphere;ball.radius=.5f;
    ball.transform.position={0,2,0};ball.restitution=0;
    check(floor.addBody(plane) && floor.addBody(ball),"add floor and sphere");
    for(int i=0;i<500;++i)floor.step(.01f);
    const auto* rest=floor.body("ball");
    check(rest && rest->transform.position.y>.495f && rest->transform.position.y<.51f,"floor contact");
    check(rest && rest->sleeping && !floor.hasActiveBodies(),"resting body sleeps");
    check(floor.applyForce("ball",{10,30,0}) && floor.hasActiveBodies(),"force wakes body");

    physics::World impact;impact.setGravity({0,0,0});
    physics::Body a=ball,b=ball;
    a.id="a";b.id="b";a.transform.position={-1,0,0};b.transform.position={1,0,0};
    a.velocity={1,0,0};b.velocity={-1,0,0};a.restitution=b.restitution=1;
    a.friction=b.friction=0;
    check(impact.addBody(a) && impact.addBody(b),"add impact bodies");
    for(int i=0;i<100;++i)impact.step(.01f);
    check(impact.body("a")->velocity.x<-.9f && impact.body("b")->velocity.x>.9f,"elastic impact");

    physics::World rolling;
    plane.friction=1;ball.transform.position={0,.5f,0};ball.velocity={4,0,0};
    ball.friction=1;ball.restitution=0;
    check(rolling.addBody(plane) && rolling.addBody(ball),"add rolling bodies");
    for(int i=0;i<40;++i)rolling.step(.01f);
    const auto* roll=rolling.body("ball");
    check(roll && roll->velocity.x<4 && std::abs(roll->angularVelocity.z)>.1f,"friction transfers spin");
    check(roll && std::abs(roll->orientation.z)>.01f,"orientation integrates");
    return failures?1:0;
}

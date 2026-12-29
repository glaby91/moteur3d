#include "../../engine/physics/character_controller.h"
#include "../../engine/physics/physics_core.h"
#include <cmath>
#include <limits>
#include <cstdio>

using namespace cse::warp::physics;
namespace {
int failures=0;
void check(bool value,const char* label) {
    if(!value){std::fprintf(stderr,"FAIL %s\n",label);++failures;}
}
Affine identity() {return {{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};}
}
int main() {
    CollisionWorld world;
    const auto floor=world.addMesh({{-10,0,-10},{10,0,-10},{10,0,10},{-10,0,10}},{0,1,2,0,2,3});
    check(floor!=CollisionWorld::invalid,"floor mesh");
    check(world.addInstance(floor,identity())!=CollisionWorld::invalid,"floor instance");
    const auto wall=world.addMesh({{0,0,-4},{0,3,-4},{0,3,4},{0,0,4}},{0,1,2,0,2,3});
    auto transform=identity();transform[12]=2;
    const auto wallInstance=world.addInstance(wall,transform);
    check(wallInstance!=CollisionWorld::invalid,"wall instance");
    world.updateBounds();
    auto hit=world.raycast({0,2,0},{0,-1,0},4);
    check(hit.hit && std::abs(hit.distance-2)<.01f && hit.normal.y>.9f,"floor ray");
    CharacterController character;character.spawn(world,{0,1.7f,0});
    check(character.state().grounded,"spawn grounded");
    check(character.jump(),"jump starts");
    character.advance(world,{},.05f);
    check(character.eye().y>1.7f,"jump rises");
    for(int i=0;i<30;++i)character.advance(world,{},.05f);
    check(character.state().grounded,"jump lands");
    for(int i=0;i<40;++i)character.advance(world,{.1f,0,0},.02f);
    check(character.state().feet.x<2 && character.state().feet.x>1.3f,"wall blocks");
    check(character.crouch(world,true) && character.eye().y<1.2f,"crouch");
    check(character.crouch(world,false),"stand");
    transform[12]=5;
    check(world.setTransform(wallInstance,transform),"move instance");
    world.updateBounds();
    hit=world.raycast({0,1,0},{1,0,0},8);
    check(hit.hit && std::abs(hit.distance-5)<.01f,"refit moved wall");
    const float nan=std::numeric_limits<float>::quiet_NaN();
    auto invalid=identity();invalid[12]=std::numeric_limits<double>::quiet_NaN();
    check(!world.setTransform(wallInstance,invalid),"reject invalid transform");
    world.updateBounds();
    hit=world.raycast({0,1,0},{1,0,0},8);
    check(hit.hit && std::abs(hit.distance-5)<.01f,"rejected transform preserves wall");
    check(!world.raycast({nan,0,0},{1,0,0},8).hit,"reject invalid ray");
    World physics;
    check(physics.addBody({"body",{}, {}, {},1,BodyMode::Kinematic}),"add body");
    SliderConstraint slider;slider.id="slider";slider.bodyId="body";slider.axis={2,0,0};
    check(physics.addSlider(slider),"add normalized slider");
    check(!physics.setTarget("slider",nan),"reject invalid target");
    check(physics.setTarget("slider",10) && physics.enableMotor("slider",true),"clamp target");
    physics.step(nan);
    check(physics.slider("slider")->offset==0,"reject invalid timestep");
    physics.step(1);
    check(std::abs(physics.slider("slider")->offset-.05f)<.0001f,"bounded timestep");
    CharacterSettings settings;settings.maxSubstep=0;
    CharacterController guarded(settings);guarded.spawn(world,{0,1.7f,0});
    guarded.advance(world,{100000,0,0},.02f);
    check(guarded.state().feet.x<5,"bounded displacement and substeps");
    return failures?1:0;
}

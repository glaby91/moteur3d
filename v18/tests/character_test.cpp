#include "../../engine/physics/character_controller.h"
#include <cmath>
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
    return failures?1:0;
}

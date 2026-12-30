#include "../../engine/physics/collision_world.h"
#include <cmath>
#include <cstdio>
#include <vector>

using namespace cse::warp::physics;
namespace {
Affine placement(float x,float y,float z,float scale=1.f) {
    return {{scale,0,0,0,0,1,0,0,0,0,scale,0,x,y,z,1}};
}
const std::vector<Vec3> vertices{{-1,0,-1},{1,0,-1},{1,0,1},{-1,0,1}};
const std::vector<std::uint32_t> indices{0,1,2,0,2,3};
bool same(const RayHit& a,const RayHit& b) {
    return a.hit==b.hit && (!a.hit || (std::abs(a.distance-b.distance)<1.e-4f &&
        std::abs(a.normal.y-b.normal.y)<1.e-4f));
}
}
int main() {
    CollisionWorld world;
    const auto mesh=world.addMesh(vertices,indices);
    if(mesh==CollisionWorld::invalid)return 1;
    std::vector<Affine> poses;
    for(int i=0;i<96;++i) {
        poses.push_back(placement(float(i*4),0,0));
        if(world.addInstance(mesh,poses.back())==CollisionWorld::invalid)return 2;
    }
    world.updateBounds();
    // Exercise sparse paths, repeated changes, dense motion, and topology changes.
    for(int round=0;round<4;++round) {
        const int count=round==2?80:3;
        for(int i=0;i<count;++i) {
            const int index=(i*17+round*7)%96;
            poses[index]=placement(float(index*4),float(round+1),float(round*3),1.25f);
            if(!world.setTransform(index,poses[index]) || !world.setTransform(index,poses[index]))return 3;
        }
        world.updateBounds();
        CollisionWorld rebuilt;
        const auto other=rebuilt.addMesh(vertices,indices);
        for(const auto& pose:poses)if(rebuilt.addInstance(other,pose)==CollisionWorld::invalid)return 4;
        rebuilt.updateBounds();
        for(int i=0;i<96;++i) {
            const auto& m=poses[i];
            const Vec3 origin{float(m[12]),10,float(m[14])};
            if(!same(world.raycast(origin,{0,-1,0},20),rebuilt.raycast(origin,{0,-1,0},20))) {
                std::fprintf(stderr,"refit mismatch at %d, round %d\n",i,round);return 5;
            }
        }
        world.updateBounds();
    }
    auto invalid=placement(0,0,0);invalid[0]=0;
    if(world.setTransform(0,invalid))return 6;
    if(world.addInstance(mesh,placement(500,3,0))==CollisionWorld::invalid)return 7;
    world.updateBounds();
    const auto hit=world.raycast({500,10,0},{0,-1,0},20);
    if(!hit.hit || std::abs(hit.distance-7)>1.e-4f)return 8;
    return 0;
}

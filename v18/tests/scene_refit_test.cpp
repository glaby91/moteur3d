#include "../backends/scene_refit.h"
#include <cassert>

int main() {
    m3d::Scene scene;
    scene.obj.resize(2); scene.order={0,1}; scene.node.resize(3); scene.root=0;
    scene.obj[0].mn={0,0,0}; scene.obj[0].mx={1,1,1};
    scene.obj[1].mn={4,0,0}; scene.obj[1].mx={5,1,1};
    scene.node[0].left=1; scene.node[0].right=2;
    scene.node[1].start=0; scene.node[1].count=1;
    scene.node[2].start=1; scene.node[2].count=1;
    scene.node[1].mn=scene.obj[0].mn; scene.node[1].mx=scene.obj[0].mx;
    scene.node[2].mn=scene.obj[1].mn; scene.node[2].mx=scene.obj[1].mx;
    m3d::LumaTraceBvh4 wide; wide.nodes.resize(3); wide.primitiveCount=2;
    wide.nodes[0].childCount=2; wide.nodes[0].child0=1; wide.nodes[0].child1=2;
    wide.nodes[1].firstPrimitive=0; wide.nodes[1].primitiveCount=1;
    wide.nodes[2].firstPrimitive=1; wide.nodes[2].primitiveCount=1;
    wide.nodes[2].minX=4; wide.nodes[2].maxX=5;
    cse::warp::v18backends::SceneRefitIndex index;
    if(!index.initialize(scene,wide))return 1;
    scene.obj[0].mn={-3,0,0}; scene.obj[0].mx={-2,1,1};
    if(index.refit(scene,wide,{{-1,1}}) || index.refit(scene,wide,{{1,2}}))return 3;
    if(!index.refit(scene,wide,{{0,1}}))return 4;
    if(scene.node[0].mn.x!=-3 || scene.node[0].mx.x!=5 ||
       scene.node[2].mn.x!=4 || wide.nodes[0].minX!=-3 ||
       wide.nodes[0].maxX!=5 || wide.nodes[2].minX!=4)return 2;
    return 0;
}

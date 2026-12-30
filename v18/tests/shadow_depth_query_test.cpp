#include "m3d_zshadow_depth.h"
#include <cmath>
#include <cstdio>

int main() {
    m3d::Scene scene;
    scene.mat.resize(2);
    scene.mat[1].transmissionPercent=100;
    m3d::Obj opaque{};
    opaque.kind=m3d::Kind::Box;
    opaque.mn={-1,-1,-1}; opaque.mx={1,1,1}; opaque.mat=0;
    m3d::Obj glass=opaque;
    glass.mn={-1,-1,3}; glass.mx={1,1,4}; glass.mat=1;
    scene.obj={opaque,glass};
    scene.order={0,1};
    m3d::Node leaf{};
    leaf.mn={-1,-1,-1}; leaf.mx={1,1,4}; leaf.start=0; leaf.count=2;
    scene.node={leaf}; scene.root=0;
    const m3d::Ray rays[]={
        {{0,0,6},{0,0,-1}}, {{2,0,6},{0,0,-1}},
        {{0,0,0},{0,0,1}}, {{0,3,0},{0,-1,0}}
    };
    for(const auto& ray:rays) {
        m3d::Stats full{},depth{};
        m3d::Hit hit;
        m3d::closest(scene,ray,hit,&full,false,-1,true);
        const float actual=m3d::closestShadowDepth(scene,ray,&depth);
        if((actual!=hit.t && (!std::isfinite(actual) || !std::isfinite(hit.t) ||
                              std::abs(actual-hit.t)>1e-5f)) || full.tests!=depth.tests ||
           full.aabb!=depth.aabb || full.nodes!=depth.nodes) {
            std::fprintf(stderr,"Shadow depth mismatch: %.9g versus %.9g\n",actual,hit.t);
            return 1;
        }
    }
    scene.root=-1;
    m3d::Stats stats{};
    return m3d::closestShadowDepth(scene,rays[0],&stats)==m3d::INF ? 0 : 1;
}

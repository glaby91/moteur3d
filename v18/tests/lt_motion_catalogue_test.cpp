#ifdef NDEBUG
#undef NDEBUG
#endif
#include "m3d_lumatrace15_plan.h"
#include <cassert>
#include <numeric>

using namespace m3d;

namespace {
Obj triangle(V a,V b,V c) {
    Obj o;o.kind=Kind::Triangle;o.a=a;o.b=b;o.c=c;
    o.n0=o.n1=o.n2={0,1,0};
    o.mn=lumatrace15::lo(lumatrace15::lo(a,b),c);
    o.mx=lumatrace15::hi(lumatrace15::hi(a,b),c);
    return o;
}
void quad(Scene& s,float x) {
    const uint32_t first=uint32_t(s.obj.size());
    s.obj.push_back(triangle({x,0,0},{x,0,1},{x+1,0,0}));
    s.obj.push_back(triangle({x+1,0,0},{x,0,1},{x+1,0,1}));
    SourceObject object;object.firstTriangle=first;object.triangleCount=2;
    object.mn={x,0,0};object.mx={x+1,0,1};s.sourceObjects.push_back(object);
    s.escargotReceiverIds.push_back(uint32_t(s.sourceObjects.size()));
    s.escargotReceiverIds.push_back(uint32_t(s.sourceObjects.size()));
}
void move(Scene& s,size_t index,V delta) {
    auto& object=s.sourceObjects[index];
    if(!object.transformRevision)s.gpuMovedObjectIndices.push_back(uint32_t(index));
    for(uint32_t i=object.firstTriangle;i<object.firstTriangle+object.triangleCount;++i) {
        auto& t=s.obj[i];
        t.a=t.a+delta;t.b=t.b+delta;t.c=t.c+delta;t.mn=t.mn+delta;t.mx=t.mx+delta;
    }
    object.mn=object.mn+delta;object.mx=object.mx+delta;
    object.transformRevision=s.gpuGeometryRevision+1;
    s.markGpuObjectTransformsChanged();
}
void updateBvh(const Scene& s,LumaTraceBvh4& b) {
    auto& n=b.nodes[0];V lo{INF,INF,INF},hi{-INF,-INF,-INF};
    for(const auto& t:s.obj){lo=lumatrace15::lo(lo,t.mn);hi=lumatrace15::hi(hi,t.mx);}
    n.minX=lo.x;n.minY=lo.y;n.minZ=lo.z;n.maxX=hi.x;n.maxY=hi.y;n.maxZ=hi.z;
    n.firstPrimitive=0;n.primitiveCount=uint32_t(s.obj.size());
}
struct Params {
    uint32_t counts[4]{0,0,0,1},geometryLayout[4]{};
    float lights[64][4]{},colors[64][4]{};
};
}

int main() {
    Scene scene;scene.gpuCacheIdentity=1;scene.gpuCacheRevision=1;
    scene.gpuGeometryRevision=scene.gpuMaterialRevision=1;
    quad(scene,0);quad(scene,10);quad(scene,1000);
    LumaTraceCpuScene cpu;cpu.triangleCount=uint32_t(scene.obj.size());
    cpu.objectToTriangle.resize(scene.obj.size());
    std::iota(cpu.objectToTriangle.begin(),cpu.objectToTriangle.end(),0u);
    cpu.sceneIdentity=1;cpu.sceneRevision=1;
    LumaTraceBvh4 bvh;bvh.nodes.resize(1);bvh.primitiveCount=cpu.triangleCount;
    scene.order=cpu.objectToTriangle;updateBvh(scene,bvh);
    lumatrace15::Plan initial;
    assert(initial.build(scene,cpu,128ull*1024*1024));
    assert(initial.map[4] && initial.map[5]);

    move(scene,2,{1,0,0});cpu.sceneRevision=scene.gpuCacheRevision;cpu.refitOnly=true;
    updateBvh(scene,bvh);
    assert(!initial.canRetain(scene,cpu,1));
    lumatrace15::Plan plan;
    assert(plan.build(scene,cpu,128ull*1024*1024));
    assert(plan.map[0] && plan.map[1] && plan.map[2] && plan.map[3]);
    assert(plan.map[4]==0 && plan.map[5]==0);
    Params p;p.lights[0][0]=.5f;p.lights[0][1]=5;p.lights[0][2]=.5f;p.lights[0][3]=20;
    p.colors[0][0]=p.colors[0][1]=p.colors[0][2]=p.colors[0][3]=1;
    assert(plan.schedule(scene,cpu,bvh,p,.5f));
    assert(plan.visibilityGeometryChanged);

    const auto previous=scene.gpuGeometryRevision;
    move(scene,2,{1,0,0});cpu.sceneRevision=scene.gpuCacheRevision;updateBvh(scene,bvh);
    assert(plan.canRetain(scene,cpu,previous));
    assert(plan.schedule(scene,cpu,bvh,p,.5f));
    assert(!plan.visibilityGeometryChanged && plan.proofReuseCount>0);

    move(scene,2,{-1000,2,0});cpu.sceneRevision=scene.gpuCacheRevision;updateBvh(scene,bvh);
    assert(plan.schedule(scene,cpu,bvh,p,.5f));
    assert(plan.visibilityGeometryChanged);

    auto bounds=lumatrace_adaptive::prepare(scene,cpu);
    const auto since=scene.gpuGeometryRevision;
    move(scene,2,{0,10,0});cpu.sceneRevision=scene.gpuCacheRevision;
    assert(lumatrace_adaptive::expandMoved(bounds,scene,cpu,since));
    const auto exact=lumatrace_adaptive::prepare(scene,cpu);
    assert(bounds.size()==exact.size());
    for(size_t i=0;i<bounds.size();++i)for(unsigned k=0;k<3;++k) {
        assert(bounds[i].lo[k]<=exact[i].lo[k]);assert(bounds[i].hi[k]>=exact[i].hi[k]);
    }
    return 0;
}

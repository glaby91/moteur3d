#include "m3d_lumatrace15_plan.h"
#include <iostream>
#include <random>
#include <limits>
#include <cstring>
#include <cstdlib>

using namespace m3d;
using namespace m3d::lumatrace_adaptive;

struct Inputs {uint32_t counts[4]{};float lights[64][4]{},colors[64][4]{},cones[64][4]{};};
template<class T> bool equalBytes(const std::vector<T>& a,const std::vector<T>& b){
    return a.size()==b.size()&&(a.empty()||std::memcmp(a.data(),b.data(),a.size()*sizeof(T))==0);
}
bool equalPlan(const lumatrace15::Plan& a,const lumatrace15::Plan& b){
    return a.visibility==b.visibility&&a.activeAtlasCount==b.activeAtlasCount&&a.rayCap==b.rayCap&&
        equalBytes(a.gpu,b.gpu)&&equalBytes(a.jobs,b.jobs);
}
int main(){
    std::mt19937 rng(17050);
    std::uniform_real_distribution<float> coord(-100.f,100.f),radius(0.f,150.f);
    const float inf=std::numeric_limits<float>::infinity(),nan=std::numeric_limits<float>::quiet_NaN();
    uint64_t checked=0;
    for(unsigned batch=0;batch<100u;++batch){
        std::vector<Bounds> bounds(100);
        for(unsigned g=0;g<bounds.size();++g){
            auto& box=bounds[g];box.add({coord(rng),coord(rng),coord(rng)});box.add({coord(rng),coord(rng),coord(rng)});
            if(g%17u==0)box.valid=false;
            if(g%23u==0)box.lo[0]=inf;
        }
        float lights[64][4]{},colors[64][4]{};
        for(unsigned i=0;i<64u;++i){
            for(unsigned k=0;k<3;++k){lights[i][k]=coord(rng);colors[i][k]=coord(rng);}
            lights[i][3]=radius(rng);colors[i][3]=i%5u?1.f:0.f;
            if(i%11u==0)lights[i][1]=nan;
            if(i%13u==0)lights[i][2]=1.e16f;
            if(i%19u==0)colors[i][1]=inf;
        }
        Mask expected{},actual{};uint32_t zeros=0;std::vector<LightMask> oldIndex(bounds.size()),newIndex;
        const uint32_t count=uint32_t(bounds.size())*groupSize-13u;
        for(uint32_t g=0;g<bounds.size();++g){
            bool active=!bounds[g].valid;
            for(unsigned i=0;i<64u;++i){
                const bool ref=mayContribute(bounds[g],lights[i],colors[i]);
                if(ref!=mayContributePrepared(bounds[g],boundsScale(bounds[g]),prepareLight(lights[i],colors[i])))return 1;
                if(ref){active=true;oldIndex[g][i>>5u]|=1u<<(i&31u);}++checked;
            }
            if(!active){expected[g>>5u]|=1u<<(g&31u);zeros+=std::min(groupSize,count-g*groupSize);}
        }
        if(classify(bounds,count,lights,colors,64,actual,&newIndex)!=zeros||actual!=expected||newIndex!=oldIndex)return 2;
    }
    std::cout<<"PASS exact LT1 group light masks, "<<checked<<" conservative pair classifications\n";
    Scene scene;scene.gpuCacheIdentity=42;scene.gpuCacheRevision=1;
    Obj receiver{};receiver.kind=Kind::Triangle;receiver.a={-.5f,-.5f,0.f};receiver.b={.5f,-.5f,0.f};receiver.c={0.f,.5f,0.f};
    Obj blocker{};blocker.kind=Kind::Triangle;blocker.a={-.4f,-.4f,1.f};blocker.b={.4f,-.4f,1.f};blocker.c={0.f,.4f,1.f};
    scene.obj={receiver,blocker};scene.order={0u,1u};
    LumaTraceCpuScene cpu;cpu.sceneIdentity=42;cpu.sceneRevision=1;cpu.objectToTriangle={0u,1u};cpu.triangleCount=2;
    LumaTraceBvh4 bvh;LumaTraceBvh4Node node{};node.minX=node.minY=-1.f;node.minZ=0.f;node.maxX=node.maxY=1.f;node.maxZ=1.f;node.primitiveCount=2u;bvh.nodes.push_back(node);bvh.primitiveCount=2u;
    lumatrace15::Plan plan;plan.map={1u,0u};lumatrace15::Chart chart;chart.members={0u};chart.planeNormal={0.f,0.f,1.f};
    chart.gpu.u[0]=1.f;chart.gpu.v[1]=1.f;chart.gpu.normal[2]=1.f;
    chart.bounds[0]=chart.bounds[1]=-.5f;chart.bounds[2]=chart.bounds[3]=.5f;plan.charts.push_back(chart);
    auto fresh=plan;
    Inputs in{};in.counts[3]=1u;in.lights[0][2]=2.f;in.lights[0][3]=5.f;for(unsigned i=0;i<4;++i)in.colors[0][i]=1.f;
    if(!plan.schedule(scene,cpu,bvh,in,.5f)||!plan.visibility||!plan.blockerChecks||!plan.budgetChecks||plan.proofReuseCount)return 3;
    in.colors[0][3]=.75f;
    if(!plan.schedule(scene,cpu,bvh,in,.7f)||!fresh.schedule(scene,cpu,bvh,in,.7f)||!equalPlan(plan,fresh))return 4;
    if(!plan.proofReuseCount||plan.blockerChecks||plan.budgetChecks)return 5;
    in.lights[0][0]=.2f;
    if(!plan.schedule(scene,cpu,bvh,in,.7f)||plan.proofReuseCount||!plan.blockerChecks)return 6;
    ++scene.gpuCacheRevision;++cpu.sceneRevision;
    if(!plan.schedule(scene,cpu,bvh,in,.7f)||plan.proofReuseCount||!plan.blockerChecks)return 7;
    std::cout<<"PASS LT2.5 exact chart/job parity, cached geometry proof and light/scene invalidation\n";
    return 0;
}

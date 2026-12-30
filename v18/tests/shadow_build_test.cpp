#include "../backends/shadow_regions.h"
#include <array>
#include <vector>

// Deterministic substitute for scene traversal, independent of the depth grid.
namespace m3d {
void closest(const Scene&,const Ray& ray,Hit& hit,Stats*,bool,int,bool,float) {
    hit.t=3.f+std::abs(ray.o.x)*.125f+std::abs(ray.o.y)*.25f;
}
float closestShadowDepth(const Scene& scene,const Ray& ray,Stats* stats) {
    Hit hit; closest(scene,ray,hit,stats,false,-1,true,INF); return hit.t;
}
}

int main() {
    using namespace m3d;
    const auto neutral=cse::warp::v18backends::unshadowedMap({0,1,0});
    if(neutral.d.size()!=size_t(shadowWidth(neutral))*neutral.size ||
       zshadow005::globalReady(neutral) || shadowEdgeReady(neutral))return 4;
    for(float depth:neutral.d)if(!std::isinf(depth))return 5;
    ShadowMap initial;
    initial.width=48;initial.size=32;initial.span=8.f;initial.dist=16.f;
    initial.base={0,0,0};initial.right=initial.dualRight={1,0,0};
    initial.up=initial.dualUp={0,1,0};initial.projectionDirection={0,0,1};
    const int w=initial.width,h=initial.size,tw=(w+3)/4,th=(h+3)/4;
    initial.d.resize(size_t(w)*h);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)
        initial.d[size_t(y)*w+x]=x<20?2.f:7.f;
    Scene scene;
    scene.mat.emplace_back();
    SourceBox box;box.mn={-2.f,-2.f,0.f};box.mx={-1.95f,2.f,.1f};
    scene.sourceBoxes.push_back(box);
    Stats a{},b{};
    ShadowMap cached=initial,streamed=initial;
    zshadow006::DepthRankCache ranks;
    struct Events { std::array<int,4> count{};bool open=false,invalid=false; } observed;
    const zshadow006::BuildEvents events{&observed,[](void* p,zshadow006::BuildPhase phase) {
        auto& e=*static_cast<Events*>(p);
        if(e.open)e.invalid=true;
        e.open=true;++e.count[static_cast<size_t>(phase)];
    },[](void* p) {
        auto& e=*static_cast<Events*>(p);
        if(!e.open)e.invalid=true;
        e.open=false;
    }};
    zshadow006::build(cached,scene,a,nullptr,&ranks,&events);
    zshadow006::build(streamed,scene,b);
    if(observed.invalid || observed.open || observed.count!=std::array<int,4>{1,1,1,1})return 1;
    if(ranks.ranks.size()!=initial.d.size() || !ranks.thinValid ||
       cached.edgeAtlas!=streamed.edgeAtlas || cached.edgeRefined!=streamed.edgeRefined ||
       cached.edgeRequested!=streamed.edgeRequested || !cached.edgeRefined)return 2;
    std::vector<uint8_t> dirty(size_t(tw)*th,0);
    for(int y=7;y<12;++y)for(int x=17;x<24;++x) {
        cached.d[size_t(y)*w+x]=4.f;
        dirty[size_t(y/4)*tw+x/4]=1;
    }
    streamed.d=cached.d;
    zshadow006::build(cached,scene,a,&dirty,&ranks);
    zshadow006::build(streamed,scene,b);
    if(cached.edgeAtlas!=streamed.edgeAtlas || cached.edgeRefined!=streamed.edgeRefined ||
       cached.edgeRequested!=streamed.edgeRequested)return 3;
    return 0;
}

#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_zshadow006.h"
#include <chrono>
#include <cstdio>
#include <random>
#include <utility>
namespace m3d {
float closestShadowDepth(const Scene&,const Ray& ray,Stats* stats) {
    if(stats)++stats->tests;
    return 3.f+std::abs(ray.o.x)*.125f+std::abs(ray.o.y)*.25f;
}
}
using namespace m3d;
static ShadowMap makeMap(int w,int h,std::mt19937& rng) {
    ShadowMap m;m.width=w;m.size=h;m.span=8.f;m.dist=16.f;
    m.base={0,0,0};m.right=m.dualRight={1,0,0};
    m.up=m.dualUp={0,1,0};m.projectionDirection={0,0,1};
    m.d.resize(size_t(w)*h);
    const int boundary=1+int(rng()%(w-1));
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)
        m.d[size_t(y)*w+x]=x<boundary?2.f:7.f;
    return m;
}
int main(int argc,char**) {
    std::mt19937 rng(18062);
    size_t eligible=0,fallback=0,rayCounts=0;
    const std::pair<int,int> sizes[]={{9,13},{25,21},{48,32},{63,71}};
    for(unsigned pass=0;pass<5000;++pass) {
        const auto dims=sizes[pass%4];
        auto initial=makeMap(dims.first,dims.second,rng);
        const int w=initial.width,h=initial.size,tw=(w+3)/4,th=(h+3)/4;
        Scene scene;
        Stats start{};
        zshadow006::DepthRankCache ranks;
        zshadow006::build(initial,scene,start,nullptr,&ranks);
        ShadowMap optimized=initial,reference=initial;
        auto ranksReference=ranks;
        std::vector<uint8_t> dirty(size_t(tw)*th,0);
        const int tx=int(rng()%tw),ty=int(rng()%th);
        dirty[size_t(ty)*tw+tx]=1;
        // Some updates preserve the masks, others move or remove an edge.
        for(int y=ty*4;y<std::min(h,ty*4+4);++y)
            for(int x=tx*4;x<std::min(w,tx*4+4);++x) {
                float& d=optimized.d[size_t(y)*w+x];
                if(pass%3==0)d+=.001f;
                else if(rng()%3==0)d=(rng()%2)?2.f:7.f;
            }
        reference.d=optimized.d;
        if(pass%31==0)dirty.push_back(1); // invalid shape takes the reference path
        auto probeRanks=ranks;
        zshadow006::updateDepthRanks(optimized,&dirty,probeRanks);
        uint32_t requested=0;for(auto rank:probeRanks.ranks)requested+=rank!=0;
        std::vector<zshadow006::AtlasCell> pending;
        const bool same=zshadow006::stableAtlasPending(optimized,probeRanks.ranks,dirty,requested,pending);
        same?++eligible:++fallback;
        if(same)for(const auto& cell:pending) {
            size_t offset=0;
            if(!zshadow006::edgeOffset(optimized,cell.x,cell.y,offset) || offset!=cell.offset)
                return 2;
        }
        Stats a{},b{};
        zshadow006::build(optimized,scene,a,&dirty,&ranks,nullptr,true);
        zshadow006::build(reference,scene,b,&dirty,&ranksReference,nullptr,false);
        if(optimized.edgeAtlas!=reference.edgeAtlas ||
           optimized.edgeRefined!=reference.edgeRefined ||
           optimized.edgeRequested!=reference.edgeRequested ||
           optimized.edgeAtlasHeight!=reference.edgeAtlasHeight ||
           ranks.ranks!=ranksReference.ranks || a.tests!=b.tests) {
            std::fprintf(stderr,"shadow mismatch at pass %u (%dx%d)\n",pass,w,h);return 1;
        }
        rayCounts+=a.tests;

    }
    // Thin boxes can change independently of depth edges. A changed mask
    // must fall back to repacking, including on partial tiles.
    for(unsigned pass=0;pass<250;++pass) {
        auto initial=makeMap(37,29,rng);
        Scene scene;SourceBox box;
        box.mn={-2.f,-2.f,0.f};box.mx={-1.95f,2.f,.1f};
        scene.sourceBoxes.push_back(box);
        Stats start{};zshadow006::DepthRankCache ranks;
        zshadow006::build(initial,scene,start,nullptr,&ranks);
        ShadowMap optimized=initial,reference=initial;auto ranksReference=ranks;
        std::vector<uint8_t> dirty(size_t((37+3)/4)*((29+3)/4),1);
        scene.sourceBoxes[0].mn.x+=float(pass%7)*.15f;
        scene.sourceBoxes[0].mx.x+=float(pass%7)*.15f;
        Stats a{},b{};
        zshadow006::build(optimized,scene,a,&dirty,&ranks,nullptr,true);
        zshadow006::build(reference,scene,b,&dirty,&ranksReference,nullptr,false);
        if(optimized.edgeAtlas!=reference.edgeAtlas || optimized.edgeRefined!=reference.edgeRefined ||
           a.tests!=b.tests)return 4;
    }
    // Exercise threaded tracing, stable storage, and the atlas capacity limit.
    for(const int side:{128,530}) {
        ShadowMap optimized=makeMap(side,side,rng);
        for(int y=0;y<side;++y)for(int x=0;x<side;++x)
            optimized.d[size_t(y)*side+x]=((x/2+y/2)&1)?2.f:7.f;
        Scene scene;Stats init{};zshadow006::DepthRankCache ranks;
        zshadow006::build(optimized,scene,init,nullptr,&ranks);
        ShadowMap reference=optimized;auto ranksReference=ranks;
        const auto* oldStorage=optimized.edgeAtlas.data();
        const int tw=(side+3)/4,th=(side+3)/4;
        std::vector<uint8_t> dirty(size_t(tw)*th,side==128?0:1);
        if(side==128)for(size_t i=0;i<dirty.size()/16;++i)dirty[i]=1;
        for(int y=0;y<side;++y)for(int x=0;x<side;++x)
            if(dirty[size_t(y/4)*tw+x/4])optimized.d[size_t(y)*side+x]+=.001f;
        reference.d=optimized.d;
        Stats a{},b{};
        zshadow006::build(optimized,scene,a,&dirty,&ranks,nullptr,true);
        zshadow006::build(reference,scene,b,&dirty,&ranksReference,nullptr,false);
        if(optimized.edgeAtlas!=reference.edgeAtlas || optimized.edgeRefined!=reference.edgeRefined ||
           optimized.edgeRequested!=reference.edgeRequested || a.tests!=b.tests)return 5;
        if(side==128 && optimized.edgeAtlas.data()!=oldStorage)return 6;
        if(side==530 && optimized.edgeRequested<=shadowEdgeMaxCells)return 7;
    }
    if(!eligible || !fallback)return 3;
    std::printf("5000 shadow updates: %zu stable / %zu fallback layout checks, %zu traced rays; exact parity OK\n",
                eligible,fallback,rayCounts);
    if(argc>1) {
        auto m=makeMap(1024,1024,rng);
        Scene scene;Stats init{};
        zshadow006::DepthRankCache initialRanks;
        zshadow006::build(m,scene,init,nullptr,&initialRanks);
        std::vector<uint8_t> dirty(256u*256u,0);
        int boundary=1;
        while(boundary<1023 && m.d[size_t(boundary)]==m.d[0])++boundary;
        const int tx=boundary/4,ty=128;
        dirty[size_t(ty)*256+tx]=1;
        std::array<std::vector<double>,2> timings;
        for(unsigned round=0;round<5;++round)for(unsigned order=0;order<2;++order) {
            const bool fast=(round+order)%2!=0;
            auto map=m;auto ranks=initialRanks;Stats stats{};
            const auto begin=std::chrono::steady_clock::now();
            for(unsigned i=0;i<50;++i) {
                map.d[size_t(512)*1024+boundary]+=(i&1u)?-.001f:.001f;
                zshadow006::build(map,scene,stats,&dirty,&ranks,nullptr,fast);
            }
            const double ms=std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-begin).count();
            timings[fast?1:0].push_back(ms/50);
        }
        for(unsigned i=0;i<2;++i) {
            std::sort(timings[i].begin(),timings[i].end());
            std::printf("1024x1024 incremental %s: %.3f ms/update (median of 5 x 50 runs)\n",
                        i?"reuse":"reference",timings[i][2]);
        }
    }
}

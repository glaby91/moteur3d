#include "../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_lt2_experimental004.h"
#include <random>
#include <iostream>
#include <stdexcept>
using namespace m3d::lt2::experimental004;
struct V{double x,y,z;};
struct B{uint32_t first=0,count=0;V mn{},mx{};};
static void require(bool b){if(!b)throw std::runtime_error("LT2 Experimental 004 invariant failed");}
static bool intersects(const B& b){return b.mx.x>=-5&&b.mn.x<=5&&b.mx.y>=-5&&b.mn.y<=5&&b.mx.z>=0&&b.mn.z<=20;}
static void trial(std::mt19937& rng,unsigned flags){
    const size_t n=1+rng()%129;std::vector<B> chunks;std::vector<uint32_t> src,expected,dst;
    for(size_t i=0;i<n;++i){
        double x=int(rng()%61)-30,y=int(rng()%61)-30,z=int(rng()%61)-20;
        const uint32_t count=3u*(1u+rng()%12u);
        chunks.push_back({uint32_t(src.size()),count,{x,y,z},{x+double(rng()%8),y+double(rng()%8),z+double(rng()%8)}});
        for(uint32_t j=0;j<count;++j)src.push_back(rng()%5000u);
    }
    std::vector<uint8_t> visible;
    // An intentionally conservative reference admits everything; exact visible
    // boxes must always survive tight and hierarchical filtering.
    visibility(chunks,visible,flags,[](size_t){return true;},intersects);
    require(visible.size()==chunks.size());
    for(size_t i=0;i<n;++i){
        require(!intersects(chunks[i])||visible[i]);
        if(flags&Tight)require(bool(visible[i])==intersects(chunks[i]));
        if(!(flags&(Tight|Hierarchy)))require(visible[i]==1);
        if(visible[i])expected.insert(expected.end(),src.begin()+chunks[i].first,src.begin()+chunks[i].first+chunks[i].count);
    }
    require(compactIndices(src,chunks,visible,dst,src.size())&&dst==expected);
    if(!expected.empty())require(!compactIndices(src,chunks,visible,dst,expected.size()-1));
    auto broken=chunks;broken[0].first=1;require(!compactIndices(src,broken,visible,dst,src.size()));
    require(triangleBatch(flags,128)==((flags&Fine)?64:128));
    require(boxBatch(flags,16)==((flags&Fine)?8:16));
    require(depthEnabled(flags,true)==!(flags&NoDepth)&&!depthEnabled(flags,false));
    require(reuseCache(flags,true,true,n,n)==bool(flags&Cache));
    require(!reuseCache(flags,true,false,n,n)&&!reuseCache(flags,false,true,n,n)&&!reuseCache(flags,true,true,n,n+1));
}
int main(){
    std::mt19937 rng(40071);
    for(unsigned bit=1;bit<=32;bit<<=1){for(unsigned i=0;i<200;++i)trial(rng,bit);std::cout<<"feature "<<bit<<": 200 cases passed\n";}
    for(unsigned i=0;i<50;++i)trial(rng,63);
    std::cout<<"all enabled: 50 cases passed; total 1250\n";
}

#include "m3d_lt2_experimental004.h"
#include <cassert>
#include <iostream>
#include <random>
struct V{float x,y,z;};
struct B{V mn,mx;};
int main(){
    using namespace m3d::lt2::experimental004;
    std::mt19937 rng(2516);
    std::uniform_real_distribution<float> d(-100.f,100.f),e(.01f,10.f);
    std::vector<B> chunks;
    std::vector<HierarchyGroup<B>> groups;
    std::vector<uint8_t> a,b;
    uint64_t checked=0;
    for(unsigned scene=0;scene<1000;++scene){
        chunks.resize(1+rng()%2048);
        for(auto& c:chunks){c.mn={d(rng),d(rng),d(rng)};c.mx={c.mn.x+e(rng),c.mn.y+e(rng),c.mn.z+e(rng)};}
        if(scene%3==0)chunks[0].mn.x=std::numeric_limits<float>::quiet_NaN();
        if(scene%7==0)chunks.back().mx.y=chunks.back().mn.y-1.f;
        prepareHierarchy(chunks,groups);
        assert(groups.size()==(chunks.size()+15)/16);
        for(unsigned pose=0;pose<8;++pose){
            const float edge=d(rng),nx=d(rng),ny=d(rng),nz=d(rng);
            auto tight=[&](const B& c){return nx*(nx>=0?c.mx.x:c.mn.x)+ny*(ny>=0?c.mx.y:c.mn.y)+nz*(nz>=0?c.mx.z:c.mn.z)>=edge;};
            auto ref=[&](size_t i){return (i+pose)%3!=0;};
            for(unsigned flags: {0u,2u,4u,6u,7u}){
                visibility(chunks,a,flags,ref,tight);
                visibility(chunks,b,flags,ref,tight,&groups);
                assert(a==b);checked+=a.size();
            }
            const std::vector<HierarchyGroup<B>> empty;
            visibility(chunks,b,7u,ref,tight,&empty);
            assert(a==b);
        }
    }
    chunks.resize(800000);
    prepareHierarchy(chunks,groups);
    assert(groups.empty());
    std::cout<<"PASS 1000 rebuilds, "<<checked<<" mask decisions, invalid bounds and capacity fallback\n";
}

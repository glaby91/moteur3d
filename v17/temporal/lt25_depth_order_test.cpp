#include "m3d_lt25_depth_order.h"
#include <cassert>
#include <iostream>
#include <random>
struct Chunk{std::uint32_t first,count;double z;bool shown;};
int main(){
    std::mt19937 rng(14014);
    m3d::lt25::DepthRuns p;
    auto visible=[](const Chunk& c){return c.shown;};
    auto near=[](const Chunk& c){return c.z;};
    std::uint64_t ranges=0,reordered=0;
    for(int t=0;t<5000;++t){
        std::vector<Chunk> chunks;std::vector<std::uint32_t> ref;
        std::uint32_t start=0;
        for(unsigned i=0;i<256;++i){
            auto count=std::uint32_t(3*(1+rng()%8));
            bool shown=(rng()%4)!=0;
            chunks.push_back({start,count,double(rng()%30),shown});
            if(shown)for(auto k=start;k<start+count;++k)ref.push_back(k);
            start+=count;
        }
        assert(p.build(chunks,visible,near)&&p.valid);
        auto expand=[](const auto& rs){std::vector<std::uint32_t> v;for(const auto& r:rs)for(auto k=r.first;k<r.first+r.count;++k)v.push_back(k);return v;};
        assert(expand(p.color)==ref);
        auto d=expand(p.depth);std::sort(d.begin(),d.end());assert(d==ref);
        assert(p.color.size()==p.depth.size());
        for(std::size_t i=1;i<p.depth.size();++i)assert(p.depth[i-1].nearDepth<=p.depth[i].nearDepth);
        ranges+=p.depth.size();reordered+=p.ordered;
    }
    std::vector<Chunk> huge;for(std::uint32_t i=0;i<5000;++i)huge.push_back({i*6,3,double(i),true});
    assert(!p.build(huge,visible,near)&&!p.valid);
    assert(!p.build(std::vector<Chunk>{{0,3,std::numeric_limits<double>::quiet_NaN(),true}},visible,near)&&!p.valid);
    assert(!p.build(std::vector<Chunk>{{0xffffffffu,3,0,true}},visible,near)&&!p.valid);
    assert(p.build(std::vector<Chunk>{},visible,near)&&p.valid&&p.depth.empty());
    std::cout<<"PASS 5000 plans, "<<ranges<<" identical draw ranges, "<<reordered<<" reordered plans; bounded and invalid fallback\n";
}

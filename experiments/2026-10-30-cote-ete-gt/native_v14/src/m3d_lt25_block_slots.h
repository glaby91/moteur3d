#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <utility>
#include <vector>
namespace m3d::escargot_gpu::lt25 {
// Stable fixed-size slots, no hash-only acceptance. Per-frame pinning prevents
// an evicted block from being referenced by another draw in the same frame.
template<class Block,std::size_t N=4096> class BlockSlots {
    static_assert(N>0&&N<=65536,"offset encoding");
    struct Slot {uint32_t first=0,count=0;bool valid=false;};
    std::array<Slot,N> slots_{};
    std::size_t cursor_=0;
public:
    void invalidate(){for(auto& s:slots_)s.valid=false;cursor_=0;}
    struct Work {std::vector<Block> records;uint32_t hits=0,dirty=0;};
    template<class Plan> bool prepare(const Plan& plan,std::size_t draws,Work& out){
        out={};
        if(draws>plan.records.size()||plan.records.size()-draws!=plan.groups||plan.groups>N)return false;
        // Build transactional state. Existing GPU contents remain valid until
        // new dispatch submission. Caller invalidates on any submission failure.
        auto next=slots_;auto cursor=cursor_;std::array<bool,N> pinned{};
        std::vector<uint32_t> remap(60001,0);
        out.records.assign(plan.records.begin(),plan.records.begin()+draws);
        // First pin all exact matches, then allocate misses.
        std::vector<std::size_t> chosen(plan.groups,N);
        auto key=[](uint32_t first,uint32_t count){return (uint64_t(first)<<6)|count;};
        std::vector<std::pair<uint64_t,std::size_t>> index;index.reserve(N);
        for(std::size_t j=0;j<N;++j)if(next[j].valid)index.emplace_back(key(next[j].first,next[j].count),j);
        std::sort(index.begin(),index.end());
        for(std::size_t i=0;i<plan.groups;++i){
            auto block=plan.records[draws+i];uint32_t n=block.count&63u,old=block.count>>6;
            if(!n||n>32||!old||old>60000)return false;
            auto it=std::lower_bound(index.begin(),index.end(),std::make_pair(key(block.first,n),std::size_t(0)));
            if(it!=index.end()&&it->first==key(block.first,n)){chosen[i]=it->second;pinned[it->second]=true;++out.hits;}
        }
        for(std::size_t i=0;i<plan.groups;++i){
            auto block=plan.records[draws+i];uint32_t n=block.count&63u,old=block.count>>6;
            auto j=chosen[i];
            if(j==N){
                std::size_t tries=0;while(tries<N&&pinned[cursor]){cursor=(cursor+1)%N;++tries;}
                if(tries==N)return false;
                j=cursor;cursor=(cursor+1)%N;pinned[j]=true;next[j]={block.first,n,true};
                block.count=n|(uint32_t(j*32+1)<<6);out.records.push_back(block);++out.dirty;
            }
            remap[old]=uint32_t(j*32+1);
        }
        for(std::size_t i=0;i<draws;++i){
            auto& block=out.records[i];uint32_t old=block.count>>6;
            if(old){if(old>60000||!remap[old])return false;block.count=(block.count&63u)|(remap[old]<<6);}
        }
        slots_=next;cursor_=cursor;return true;
    }
};
}

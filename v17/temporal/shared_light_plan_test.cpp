#include "m3d_lt25_shared_light_cache.h"
#include "m3d_ze2_shared_light.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <random>
struct Block{unsigned first,count;};
int main(){using namespace m3d::escargot_gpu;using Clock=std::chrono::steady_clock;
    SharedLightPlan<Block> original,candidate;lt25::LightMemo<Block> memo;
    std::vector<Block> b;for(unsigned i=0;i<1500;++i){b.push_back({i*32,32});b.push_back({i*32,32});}
    std::mt19937 rng(173);int hits=0,misses=0;double baseMs=0,newMs=0;
    for(int i=0;i<1000;++i){if(i%3==0)b[rng()%b.size()].first=unsigned(rng()%10000)*32;
        auto t=Clock::now();bool a=original.build(b);baseMs+=std::chrono::duration<double,std::milli>(Clock::now()-t).count();
        bool reused=false;t=Clock::now();bool c=memo.prepare(candidate,b,reused);newMs+=std::chrono::duration<double,std::milli>(Clock::now()-t).count();
        assert(a==c);assert(original.unique==candidate.unique&&original.saved==candidate.saved&&original.groups==candidate.groups);
        assert(original.records.size()==candidate.records.size());for(std::size_t j=0;j<original.records.size();++j)assert(original.records[j].first==candidate.records[j].first&&original.records[j].count==candidate.records[j].count);
        if(reused)++hits;else ++misses;
    }
    std::cout<<"PASS 1000 real plan builds: hits="<<hits<<" misses="<<misses<<" base_ms="<<baseMs<<" memo_ms="<<newMs<<'\n';
}

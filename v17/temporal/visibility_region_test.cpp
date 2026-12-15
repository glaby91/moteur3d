#include "visibility_region.h"
#include <chrono>
#include <iostream>
#include <random>
#include <vector>
using namespace cse::temporal::region;
int main(){
    std::mt19937 rng(173);
    std::uniform_real_distribution<float> pos(-100,100),delta(-.5f,.5f),rad(.01f,3.f),angle(-3.14f,3.14f);
    std::vector<Sphere> spheres(4096);
    for(auto& s:spheres)s={{pos(rng),pos(rng),pos(rng)},rad(rng)};
    // Force near/far and side-boundary cases.
    spheres[0]={{0,0,.08f},0};spheres[1]={{0,0,10000.f},0};spheres[2]={{10,0,10},0};
    std::uint64_t total=0,stable=0,uncertain=0,errors=0,proofs=0;
    for(int run=0;run<100;++run){
        float t=angle(rng); Camera c{{0,0,0},{std::sin(t),0,std::cos(t)},{std::cos(t),0,-std::sin(t)},{0,1,0},1.f,.5625f};
        if(run==0)c={{0,0,0},{0,0,1},{1,0,0},{0,1,0},1.f,.5625f};
        auto region=Region::around(c,.5f); std::vector<Result> cache;
        for(auto s:spheres){cache.push_back(classify(s,region));++proofs;}
        auto outside=c;outside.eye.x=1; if(region.contains(outside))return 2;
        auto rotated=c;rotated.h=.9f;if(region.contains(rotated))return 3;
        for(int frame=0;frame<32;++frame){
            auto current=c;current.eye={delta(rng),delta(rng),delta(rng)};if(!region.contains(current))return 4;
            for(std::size_t i=0;i<spheres.size();++i){
                const bool ref=visible(spheres[i],current);bool got;
                if(cache[i]==Result::Uncertain){got=visible(spheres[i],current);++uncertain;}
                else{got=cache[i]==Result::Inside;++stable;}
                ++total;errors+=got!=ref;
            }
        }
    }
    std::cout<<"decisions="<<total<<" stable="<<stable<<" fallback="<<uncertain<<" proofs="<<proofs<<" errors="<<errors<<'\n';
    return errors?1:0;
}

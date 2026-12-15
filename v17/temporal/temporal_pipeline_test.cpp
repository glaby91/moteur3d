#include "temporal_pipeline.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <random>
#include <vector>
using namespace cse::temporal;
using namespace cse::temporal::region;
int main(){
    std::mt19937 rng(173);
    std::uniform_real_distribution<float> pos(-100,100),delta(-.5f,.5f),rad(.01f,3.f),angle(-3.14f,3.14f),yaw(-.035f,.035f);
    std::vector<Sphere> spheres(4096);
    for(auto& s:spheres)s={{pos(rng),pos(rng),pos(rng)},rad(rng)};
    spheres[0]={{0,0,.08f},0};spheres[1]={{0,0,10000.f},0};spheres[2]={{10,0,10},0};
    std::uint64_t total=0,stable=0,errors=0,proofs=0;
    double legacyMs=0,cacheMs=0; using Clock=std::chrono::steady_clock;
    auto cam=[](float t,Vec p){return Camera{p,{std::sin(t),0,std::cos(t)},{std::cos(t),0,-std::sin(t)},{0,1,0},1.f,.5625f};};
    std::vector<unsigned char> baseline(spheres.size()),output(spheres.size()),mask(spheres.size());
    for(int run=0;run<100;++run){
        float t=run==0?0:angle(rng);auto region=MotionRegion::around(cam(t,{0,0,0}),.5f,.04f);
        std::vector<Result> cache;cache.reserve(spheres.size());std::vector<std::size_t> uncertain;uncertain.reserve(spheres.size());auto start=Clock::now();
        for(std::size_t i=0;i<spheres.size();++i){auto result=classify(spheres[i],region);cache.push_back(result);mask[i]=result==Result::Inside;if(result==Result::Uncertain)uncertain.push_back(i);++proofs;}
        cacheMs+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        assert(!region.contains(cam(t+.2f,{1,0,0})));auto changed=region.anchor;changed.h=.9f;assert(!region.contains(changed));
        for(int frame=0;frame<32;++frame){
            auto c=cam(t+yaw(rng),{delta(rng),delta(rng),delta(rng)});assert(region.contains(c));
            start=Clock::now();for(std::size_t i=0;i<spheres.size();++i)baseline[i]=visible(spheres[i],c);
            legacyMs+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            start=Clock::now();output=mask;for(auto i:uncertain)output[i]=visible(spheres[i],c);
            cacheMs+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            for(std::size_t i=0;i<spheres.size();++i){++total;stable+=cache[i]!=Result::Uncertain;errors+=output[i]!=baseline[i];}
        }
    }
    assert(errors==0);
    Key k{1,2,3,4,5,6,7,8,9,1920,1080};Entry e{k,10,true};ExactCache<int,8> cache;
    cache.put(e,42);assert(cache.get(k,11,2,Scope::ViewDependent)&&*cache.get(k,11,2,Scope::ViewDependent)==42);
    for(int i=0;i<10000;++i){auto changed=k;switch(rng()%5){case 0:++changed.geometry;break;case 1:++changed.material;break;case 2:++changed.lighting;break;case 3:++changed.session;break;default:++changed.content;}
        assert(!cache.get(changed,11,2,Scope::WorldInvariant));assert(dirty(Tile{e,true,false},changed,11,2));}
    auto moved=k;++moved.pose;auto world=e;world.scope=Scope::WorldInvariant;
    assert(!exactLighting(e,moved,11,2,Surface::Diffuse,true));assert(exactLighting(world,moved,11,2,Surface::Diffuse,true));assert(!exactLighting(e,moved,11,2,Surface::Specular,true));assert(!exactLighting(e,moved,11,2,Surface::Transparent,true));
    assert(!dirty(Tile{e,true,false},k,11,2));assert(dirty(Tile{e,true,true},k,11,2));assert(dirty(Tile{e,false,false},k,11,2));assert(!cache.get(k,13,2,Scope::ViewDependent));
    auto collision=k;collision.object+=8;cache.put(Entry{collision,11,true},99);assert(!cache.get(k,11,2,Scope::ViewDependent));cache.clear();assert(!cache.get(collision,11,2,Scope::ViewDependent));
    assert(optionalBudget(100,70,10)==20);assert(optionalBudget(100,110,1)==0);assert(optionalBudget(100,90,20)==0);Budget b{20,0};assert(b.reserve(15));assert(!b.reserve(6));assert(b.reserve(5));assert(!b.reserve(UINT64_MAX));
    std::cout<<"decisions="<<total<<" stable="<<stable<<" fallback="<<total-stable<<" proofs="<<proofs<<" errors="<<errors<<" legacy_ms="<<legacyMs<<" cache_ms="<<cacheMs<<"\nPASS cache/confidence/dirty/budget\n";
}

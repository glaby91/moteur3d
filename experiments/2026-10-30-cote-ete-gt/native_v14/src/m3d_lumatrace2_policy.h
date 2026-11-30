#pragma once
#include "m3d_lumatrace_cpu.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace m3d::lumatrace2 {
// Compact raster descriptor: offset (26 bits), stored corners (3), currently valid/active corners (3).
constexpr uint32_t offsetMask=(1u<<26)-1u;
constexpr uint32_t budget=4096; // allocation ceiling; configurable work count, not GPU milliseconds
constexpr uint32_t defaultBudget=512;
// Existing raster limit: 12,000,000 vertices / 3.
constexpr uint32_t maxTriangles=4000000u;
static_assert(maxTriangles<=65535u*64u);
static_assert(uint64_t(maxTriangles)*3u*36u<=0xffffffffull);
static_assert(uint64_t(maxTriangles)*3u<=uint64_t(offsetMask)+1u);
static_assert(uint64_t(maxTriangles)*3u*16u<=0xffffffffull);
inline bool finitePosition(V v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
struct Work {uint32_t token,slot;};
// Immutable corner aliases; fourth word optionally encodes a reciprocal rectangle corner.
struct RasterState {std::array<uint32_t,4> slots;};
constexpr uint32_t sampleOwnerBits=22u;
constexpr uint32_t sampleOwnerMask=(1u<<sampleOwnerBits)-1u;
static_assert(maxTriangles<=sampleOwnerMask+1u);
static_assert(sizeof(RasterState)==16);
static_assert(sizeof(Work)==8);
struct Candidate {
    V center{};
    uint32_t id=0,offset=0;
    float lightHint=0.f; // scheduling only; never changes radiance
    float screenRadius=0.f; // conservative world-space sphere; not an occlusion test
    uint8_t stored=0,authored=1,level=1,areaBand=0;
    std::array<uint8_t,3> order{},fade{};
};
inline unsigned pop(uint32_t x){return (x&1u)+((x>>1)&1u)+((x>>2)&1u);}
inline uint32_t descriptor(uint32_t offset,uint32_t stored,uint32_t active){
    return offset|(stored<<26)|(active<<29);
}
inline float distance2(V a,V b){V d=a-b;return d.x*d.x+d.y*d.y+d.z*d.z;}
// Bounded light priority, computed once while building the optional plan.
inline float localLightHint(const Scene& scene,const Obj& o){
    // A conservative triangle AABB tests the whole surface, not just its
    // barycenter. A localized light can otherwise be missed by the scheduler.
    const V lower{std::min({o.a.x,o.b.x,o.c.x}),std::min({o.a.y,o.b.y,o.c.y}),std::min({o.a.z,o.b.z,o.c.z})};
    const V upper{std::max({o.a.x,o.b.x,o.c.x}),std::max({o.a.y,o.b.y,o.c.y}),std::max({o.a.z,o.b.z,o.c.z})};
    float hint=0.f;
    const size_t n=std::min<size_t>(scene.lights.size(),256u);
    for(size_t i=0;i<n;++i){
        const auto& l=scene.lights[i];
        if(!finitePosition(l.p)||!std::isfinite(l.radius)||!std::isfinite(l.intensity)||l.radius<=0.f||l.intensity<=0.f)continue;
        const V nearest{std::clamp(l.p.x,lower.x,upper.x),std::clamp(l.p.y,lower.y,upper.y),std::clamp(l.p.z,lower.z,upper.z)};
        const float r2=l.radius*l.radius,d2=distance2(nearest,l.p);
        if(std::isfinite(r2)&&std::isfinite(d2)&&d2<r2)hint=std::max(hint,1.f-d2/r2);
    }
    return hint;
}
inline float priorityDistance2(const Candidate& c,V eye){
    const float d2=distance2(c.center,eye);
    return std::isfinite(d2)&&d2>=0.f?d2/(1.f+3.f*c.lightHint):1.e30f;
}
inline uint8_t distanceLevel(float d2){
    if(!std::isfinite(d2)||d2<0.f||d2>=10000.f)return 1;
    if(d2>=2500.f)return 2;
    if(d2>=400.f)return 3;
    return 4;
}
inline uint8_t stableLevel(float d2,uint8_t previous){
    if(!std::isfinite(d2)||d2<0.f)return 1;
    if(previous<1||previous>4)return distanceLevel(d2);
    const float threshold[3]={100.f,50.f,20.f};
    while(previous<4){const float x=threshold[previous-1]*.95f;if(d2>=x*x)break;++previous;}
    while(previous>1){const float x=threshold[previous-2]*1.05f;if(d2<x*x)break;--previous;}
    return previous;
}
inline std::array<uint8_t,3> cornerOrder(const std::array<V,3>& v,V center){
    auto lex=[&](int a,int b){if(v[a].x!=v[b].x)return v[a].x<v[b].x;if(v[a].y!=v[b].y)return v[a].y<v[b].y;if(v[a].z!=v[b].z)return v[a].z<v[b].z;return a<b;};
    auto better=[&](float a,int i,float b,int j){return a>b||(a==b&&lex(i,j));};
    int a=0;for(int i=1;i<3;++i)if(better(distance2(v[i],center),i,distance2(v[a],center),a))a=i;
    int b=(a+1)%3,c=(a+2)%3;if(better(distance2(v[a],v[c]),c,distance2(v[a],v[b]),b))std::swap(b,c);
    return {uint8_t(a),uint8_t(b),uint8_t(c)};
}
// P4 native LOD: allocation (three aliasable corners) is independent of
// the requested number of evaluations (center plus at most one corner).
// Area boundaries are inclusive on the lower band; distance in world metres.
inline uint8_t p4AreaBand(const Obj& o){
    const float area=.5f*length(cross(o.b-o.a,o.c-o.a));
    if(!std::isfinite(area)||area<=.25f)return 0;
    if(area<=.5f)return 1;
    if(area<=1.f)return 2;
    return 3;
}
inline uint8_t p4Level(uint8_t band,float d2,uint8_t previous,bool known){
    if(!std::isfinite(d2)||d2<0.f||band==0||band>3)return 1;
    if(band==3)return 2;
    const float cutoff=band==1?15.f:60.f;
    const float threshold=cutoff*(known?(previous==2?1.05f:.95f):1.f);
    return d2<threshold*threshold?2:1;
}
// LT2.009 P6 candidate: keep the MASTER's large surfaces eligible.
 // Finite cutoffs for the densely remeshed 0.25–2 m² range.
inline uint8_t p6AreaBand(const Obj& o){
    const float area=.5f*length(cross(o.b-o.a,o.c-o.a));
    if(!std::isfinite(area)||area<=.25f)return 0;
    if(area<=.5f)return 1;
    if(area<=1.f)return 2;
    if(area<=2.f)return 3;
    return 4;
}
inline uint8_t p6Level(uint8_t band,float d2,uint8_t previous,bool known){
    if(!std::isfinite(d2)||d2<0.f||band==0||band>4)return 1;
    if(band==4)return 2;
    const float cutoff=band==1?10.f:(band==2?30.f:45.f);
    const float threshold=cutoff*(known?(previous==2?1.05f:.95f):1.f);
    return d2<threshold*threshold?2:1;
}
inline bool optIn(const char* key){
    const char* value=std::getenv(key);
    return value&&std::strcmp(value,"1")==0;
}
inline uint8_t authoredLevel(uint8_t n,const Obj& o,bool areaPolicy){
    if(!areaPolicy)return n<=4?n:1; // explicit legacy/manual A/B
    // Authored 1 opts out; authored 0,2,3,4 and default obey native P4.
    // 0 is never a request to remove center illumination.
    return n==1||p4AreaBand(o)==0?1:0;
}
} // namespace m3d::lumatrace2

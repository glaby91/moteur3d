#pragma once
#include "m3d_lumatrace_cpu.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>

namespace m3d::lumatrace2 {
// 003: explicit shared corner indices; UINT32_MAX means not stored.
constexpr uint32_t noSlot=0xffffffffu;
constexpr uint32_t sharedKeyLimit=1000000u;
constexpr uint32_t budget=4096; // allocation ceiling; configurable work count, not GPU milliseconds
constexpr uint32_t defaultBudget=512;
// Existing raster limit: 12,000,000 vertices / 3.
constexpr uint32_t maxTriangles=4000000u;
static_assert(maxTriangles<=65535u*64u);
static_assert(uint64_t(maxTriangles)*3u*36u<=0xffffffffull);
static_assert(uint64_t(maxTriangles)*3u<noSlot);
static_assert(uint64_t(maxTriangles)*3u*16u<=0xffffffffull);
inline bool finitePosition(V v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
struct Work {uint32_t token,slot;};
struct RasterState {std::array<uint32_t,3> slots{noSlot,noSlot,noSlot};uint32_t weights=0;};
static_assert(sizeof(RasterState)==16);
static_assert(uint64_t(maxTriangles)*sizeof(RasterState)<=0xffffffffull);
static_assert(sizeof(Work)==8);
struct Candidate {
    V center{};
    uint32_t id=0;
    float lightHint=0.f;
    uint8_t stored=0,authored=1,level=1;
    std::array<uint8_t,3> order{},fade{};
};
inline unsigned pop(uint32_t x){return (x&1u)+((x>>1)&1u)+((x>>2)&1u);}
inline float distance2(V a,V b){V d=a-b;return d.x*d.x+d.y*d.y+d.z*d.z;}
// Conservative first pass: share only exact axis-aligned flat opaque receivers.
// No welding by spatial tolerance: opposing normals, different materials,
// sloped/curved geometry and authored per-corner normal discontinuities stay private.
struct SharedCornerKey {
    V p{};
    uint32_t surface=0;
    bool operator==(const SharedCornerKey& b)const noexcept {
        return p.x==b.p.x&&p.y==b.p.y&&p.z==b.p.z&&surface==b.surface;
    }
};
struct SharedCornerHash {
    size_t operator()(const SharedCornerKey& k)const noexcept {
        size_t h=std::hash<float>{}(k.p.x);
        auto mix=[&](size_t x){h^=x+size_t(0x9e3779b9u)+(h<<6u)+(h>>2u);};
        mix(std::hash<float>{}(k.p.y));mix(std::hash<float>{}(k.p.z));mix(k.surface);return h;
    }
};
inline uint32_t flatAxis(const Obj& o){
    if(!finitePosition(o.n0)||!finitePosition(o.n1)||!finitePosition(o.n2))return 0;
    const auto eq=[](V a,V b){return a.x==b.x&&a.y==b.y&&a.z==b.z;};
    if(!eq(o.n0,o.n1)||!eq(o.n0,o.n2))return 0;
    const V g=cross(o.b-o.a,o.c-o.a);
    if(!finitePosition(g)||dot(g,o.n0)<=0.f)return 0;
    if(o.n0.y==0.f&&o.n0.z==0.f&&std::abs(o.n0.x)==1.f&&o.a.x==o.b.x&&o.a.x==o.c.x)return o.n0.x>0.f?1u:2u;
    if(o.n0.x==0.f&&o.n0.z==0.f&&std::abs(o.n0.y)==1.f&&o.a.y==o.b.y&&o.a.y==o.c.y)return o.n0.y>0.f?3u:4u;
    if(o.n0.x==0.f&&o.n0.y==0.f&&std::abs(o.n0.z)==1.f&&o.a.z==o.b.z&&o.a.z==o.c.z)return o.n0.z>0.f?5u:6u;
    return 0;
}
inline float localLightHint(const Scene& scene,V p){
    float result=0.f;
    // Bounded initialization cost; this is a priority heuristic, not light culling.
    const size_t n=std::min<size_t>(scene.lights.size(),128u);
    for(size_t i=0;i<n;++i){const auto& l=scene.lights[i];
        if(!finitePosition(l.p)||!std::isfinite(l.radius)||!std::isfinite(l.intensity)||l.radius<=0.f||l.intensity<=0.f)continue;
        const float r2=l.radius*l.radius,d2=distance2(p,l.p);
        if(std::isfinite(r2)&&std::isfinite(d2)&&d2<r2)result=std::max(result,1.f-d2/r2);
    }
    return result;
}
inline unsigned priorityBin(const Candidate& c,V eye){
    const float d2=distance2(c.center,eye);
    if(!std::isfinite(d2)||d2<0.f)return 15;
    const float scaled=std::sqrt(d2/(1.f+3.f*c.lightHint))/6.25f;
    return unsigned(std::min(15.f,scaled));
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
inline uint8_t authoredLevel(uint8_t n,const Obj& o,bool areaPolicy){
    if(n<=4)return n;
    if(!areaPolicy)return 1;
    const V q=cross(o.b-o.a,o.c-o.a);const float area=.5f*length(q);
    return !std::isfinite(area)||area<.01f?1:area>=1.f?4:0;
}
} // namespace m3d::lumatrace2

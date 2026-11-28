#pragma once
#include "m3d_lumatrace_cpu.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace m3d::lumatrace2 {
// Compact raster descriptor: offset (26 bits), stored corners (3), currently valid/active corners (3).
constexpr uint32_t offsetMask=(1u<<26)-1u;
constexpr uint32_t budget=4096; // allocation ceiling; configurable work count, not GPU milliseconds
constexpr uint32_t defaultBudget=512;
struct Work {uint32_t token,slot;};
struct RasterState {uint32_t descriptor,weights;};
static_assert(sizeof(RasterState)==8);
static_assert(sizeof(Work)==8);
struct Candidate {
    V center{};
    uint32_t id=0,offset=0;
    uint8_t stored=0,authored=1,level=1;
    std::array<uint8_t,3> order{},fade{};
};
inline unsigned pop(uint32_t x){return (x&1u)+((x>>1)&1u)+((x>>2)&1u);}
inline uint32_t descriptor(uint32_t offset,uint32_t stored,uint32_t active){
    return offset|(stored<<26)|(active<<29);
}
inline float distance2(V a,V b){V d=a-b;return d.x*d.x+d.y*d.y+d.z*d.z;}
inline uint8_t distanceLevel(float d2){
    if(!std::isfinite(d2)||d2>=10000.f)return 1;
    if(d2>=2500.f)return 2;
    if(d2>=400.f)return 3;
    return 4;
}
inline uint8_t stableLevel(float d2,uint8_t previous){
    if(!std::isfinite(d2))return 1;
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
class Plan {
public:
    std::vector<uint32_t> map; // immutable triangle -> candidate+1 (zero sentinel)
    std::vector<RasterState> states;
    std::vector<Candidate> candidates;
    std::vector<uint8_t> valid;
    std::vector<Work> work;
    bool stateDirty=false;
    bool pending=false;
    uint32_t cursor=0;
    V lastEye{};
    bool eyeKnown=false,hasAuto=false,hasValid=false;
    uint64_t generation=0;
    bool build(const Scene& scene,const LumaTraceCpuScene& cpu,bool areaPolicy){
        *this=Plan{};
        if(cpu.objectToTriangle.size()!=scene.obj.size())return false;
        map.assign(cpu.triangleCount,0);
        uint64_t slots=0;
        for(size_t i=0;i<scene.obj.size();++i){
            const uint32_t id=cpu.objectToTriangle[i];if(id==0xffffffffu)continue;
            if(id>=cpu.triangleCount||id>0x3fffffffu)return false;
            const auto& o=scene.obj[i];
            const uint8_t value=i<scene.lumaTraceSamples.size()?scene.lumaTraceSamples[i]:255;
            const uint8_t authored=authoredLevel(value,o,areaPolicy);if(authored==1)continue;
            Candidate c;c.id=id;c.authored=authored;c.center=(o.a+o.b+o.c)*(1.f/3.f);
            c.order=cornerOrder({o.a,o.b,o.c},c.center);
            const unsigned count=authored==0?3u:unsigned(authored-1);
            for(unsigned k=0;k<count;++k)c.stored|=uint8_t(1u<<c.order[k]);
            if(slots+count>uint64_t(offsetMask)+1u)return false;
            c.offset=uint32_t(slots);slots+=count;map[id]=uint32_t(candidates.size()+1);
            states.push_back({descriptor(c.offset,c.stored,0),0});candidates.push_back(c);hasAuto=hasAuto||authored==0;
        }
        if(candidates.empty()){map.clear();return true;}
        valid.assign(size_t(slots),0);work.reserve(budget);stateDirty=true;pending=true;return true;
    }
    void schedule(V eye,uint64_t lightGeneration,uint32_t workLimit,const uint32_t* zeroMask){
        workLimit=std::clamp(workLimit,64u,budget);
        work.clear();
        const bool changed=generation!=lightGeneration;
        const bool moved=hasAuto&&(!eyeKnown||eye.x!=lastEye.x||eye.y!=lastEye.y||eye.z!=lastEye.z);
        // The current center cache may change every frame during light animation.
        // Withhold stale samples, and only start new extra work after one stable frame.
        // The first epoch can compute immediately. Forced modes remain the target.
        const bool deferEpoch=changed&&generation!=0;
        if(changed){if(hasValid){std::fill(valid.begin(),valid.end(),uint8_t(0));for(auto& c:candidates)c.fade.fill(0);}hasValid=false;generation=lightGeneration;cursor=0;}
        if(!changed&&!moved&&!pending)return;
        if(candidates.empty()){pending=false;return;}
        if(moved)for(auto& c:candidates)if(c.authored==0)c.level=eyeKnown?stableLevel(distance2(c.center,eye),c.level):distanceLevel(distance2(c.center,eye));
        eyeKnown=true;lastEye=eye;pending=deferEpoch;
        uint32_t nextCursor=cursor;bool deferred=false;
        // Round-robin budget; camera moves never reset the radiance cache.
        uint32_t ci=cursor;
        for(size_t j=0;j<candidates.size();++j,ci=(ci+1u==candidates.size()?0u:ci+1u)){
            auto& c=candidates[ci];
            uint32_t active=0,weights=0;
            const uint32_t group=c.id>>8u;
            if(zeroMask&&(zeroMask[group>>5u]&(1u<<(group&31u)))){
                c.fade.fill(0);const RasterState value{descriptor(c.offset,c.stored,0),0};
                if(states[ci].descriptor!=value.descriptor||states[ci].weights!=0){states[ci]=value;stateDirty=true;}
                continue;
            }
            const unsigned count=c.authored==0?3u:unsigned(c.authored-1);
            const unsigned target=unsigned((c.authored==0?c.level:c.authored)-1);
            for(unsigned k=0;k<count;++k){
                const uint32_t corner=c.order[k],bit=1u<<corner;
                const uint32_t slot=c.offset+pop(c.stored&(bit-1u));
                if(k<target&&!valid[slot]&&!deferEpoch){
                    if(work.size()<workLimit){work.push_back({(c.id<<2u)|corner,slot});valid[slot]=1;hasValid=true;}
                    else {pending=true;if(!deferred){nextCursor=ci;deferred=true;}}
                }
                auto& fade=c.fade[corner];
                // Eight submitted frames to fade in/out; invalid light epochs never display stale values.
                if(!valid[slot])fade=0;
                else if(k<target){if(fade<8)++fade;if(fade<8)pending=true;}
                else if(fade){--fade;if(fade)pending=true;}
                if(valid[slot]&&fade){active|=bit;weights|=uint32_t(fade)<<(corner*8u);}
            }
            const RasterState value{descriptor(c.offset,c.stored,active),weights};
            if(states[ci].descriptor!=value.descriptor||states[ci].weights!=value.weights){states[ci]=value;stateDirty=true;}
        }
        cursor=nextCursor;
    }
};
} // namespace m3d::lumatrace2

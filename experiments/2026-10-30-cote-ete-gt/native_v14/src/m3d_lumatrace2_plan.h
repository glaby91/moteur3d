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
    std::vector<uint32_t> jobs,fadeQueue;
    std::vector<uint8_t> fadeQueued;
    size_t jobCursor=0;
    bool queueReady=false;
    uint32_t selectionVisits=0,fadeVisits=0;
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
        valid.assign(size_t(slots),0);work.reserve(budget);fadeQueued.assign(candidates.size(),0);
        jobs.reserve(candidates.size());fadeQueue.reserve(std::min<size_t>(candidates.size(),size_t(budget)*8));
        stateDirty=true;pending=true;return true;
    }
    static unsigned target(const Candidate& c){return unsigned((c.authored==0?c.level:c.authored)-1);}
    static unsigned count(const Candidate& c){return c.authored==0?3u:unsigned(c.authored-1);}
    static uint32_t slot(const Candidate& c,uint32_t corner){return c.offset+pop(c.stored&((1u<<corner)-1u));}
    void publish(uint32_t ci,uint32_t active,uint32_t weights){
        const auto& c=candidates[ci];const RasterState value{descriptor(c.offset,c.stored,active),weights};
        if(states[ci].descriptor!=value.descriptor||states[ci].weights!=weights){states[ci]=value;stateDirty=true;}
    }
    void queueFade(uint32_t ci){if(!fadeQueued[ci]){fadeQueued[ci]=1;fadeQueue.push_back(ci);}}
    void schedule(V eye,uint64_t lightGeneration,uint32_t workLimit,const uint32_t* zeroMask){
        workLimit=std::clamp(workLimit,64u,budget);work.clear();selectionVisits=fadeVisits=0;
        const bool changed=generation!=lightGeneration;
        const bool moved=hasAuto&&(!eyeKnown||eye.x!=lastEye.x||eye.y!=lastEye.y||eye.z!=lastEye.z);
        const bool deferEpoch=changed&&generation!=0;
        if(!changed&&!moved&&!pending&&queueReady)return;
        if(candidates.empty()){pending=false;queueReady=true;return;}
        if(changed){
            if(hasValid){std::fill(valid.begin(),valid.end(),uint8_t(0));for(auto& c:candidates)c.fade.fill(0);}
            hasValid=false;generation=lightGeneration;
        }
        // Rebuild only on actual camera/lighting changes; no scene or Z instance hierarchy.
        if(changed||moved||!queueReady){
            jobs.clear();jobCursor=0;fadeQueue.clear();std::fill(fadeQueued.begin(),fadeQueued.end(),uint8_t(0));
            for(uint32_t ci=0;ci<candidates.size();++ci){
                auto& c=candidates[ci];++selectionVisits;
                if(c.authored==0&&moved)c.level=eyeKnown?stableLevel(distance2(c.center,eye),c.level):distanceLevel(distance2(c.center,eye));
                const uint32_t group=c.id>>8u;
                if(changed)publish(ci,0,0);
                if(zeroMask&&(zeroMask[group>>5u]&(1u<<(group&31u)))){c.fade.fill(0);publish(ci,0,0);continue;}
                bool missing=false,transition=false;
                for(unsigned k=0;k<count(c);++k){
                    const uint32_t corner=c.order[k],si=slot(c,corner);
                    const bool desired=k<target(c);
                    if(desired&&!valid[si])missing=true;
                    const uint8_t goal=desired&&valid[si]?8u:0u;
                    transition=transition||c.fade[corner]!=goal;
                }
                if(missing)jobs.push_back(ci);
                if(transition)queueFade(ci);
            }
            queueReady=true;eyeKnown=true;lastEye=eye;
        }
        // One stable frame after an epoch change before publishing new samples.
        // At a stationary camera, process only the pending jobs and the short fade queue.
        if(!deferEpoch)while(jobCursor<jobs.size()&&work.size()<workLimit){
            const uint32_t ci=jobs[jobCursor];auto& c=candidates[ci];bool complete=true;
            for(unsigned k=0;k<target(c);++k){
                const uint32_t corner=c.order[k],si=slot(c,corner);if(valid[si])continue;
                if(work.size()>=workLimit){complete=false;break;}
                work.push_back({(c.id<<2u)|corner,si});valid[si]=1;hasValid=true;queueFade(ci);
            }
            if(complete)++jobCursor;else break;
        }
        size_t kept=0;
        for(size_t j=0;j<fadeQueue.size();++j){
            const uint32_t ci=fadeQueue[j];auto& c=candidates[ci];++fadeVisits;
            uint32_t active=0,weights=0;bool transition=false;
            for(unsigned k=0;k<count(c);++k){
                const uint32_t corner=c.order[k],si=slot(c,corner);auto& fade=c.fade[corner];
                const uint8_t goal=k<target(c)&&valid[si]?8u:0u;
                if(fade<goal)++fade;else if(fade>goal)--fade;
                transition=transition||fade!=goal;
                if(valid[si]&&fade){active|=1u<<corner;weights|=uint32_t(fade)<<(corner*8u);}
            }
            publish(ci,active,weights);
            if(transition)fadeQueue[kept++]=ci;else fadeQueued[ci]=0;
        }
        fadeQueue.resize(kept);
        pending=jobCursor<jobs.size()||!fadeQueue.empty();
    }
};
} // namespace m3d::lumatrace2

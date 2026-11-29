#pragma once
#include "m3d_lumatrace2_policy.h"
#include "m3d_lumatrace_adaptive.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>
#include <unordered_map>

namespace m3d::lumatrace2 {
static_assert(maxTriangles<=lumatrace_adaptive::maxGroups*lumatrace_adaptive::groupSize);
class Plan {
public:
    std::vector<uint32_t> map; // immutable triangle -> candidate+1 (zero sentinel)
    std::vector<RasterState> states;
    std::vector<Candidate> candidates;
    std::vector<uint8_t> valid;
    std::vector<Work> work;
    bool stateDirty=false;
    uint32_t dirtyFirst=noSlot,dirtyLast=0; // half-open candidate range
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
        if(cpu.objectToTriangle.size()!=scene.obj.size()||cpu.triangleCount>maxTriangles)return false;
        if(scene.lumaTraceSamples.size()>scene.obj.size())return false;
        map.assign(cpu.triangleCount,0);
        uint64_t slots=0;uint32_t expected=0;
        std::unordered_map<SharedCornerKey,uint32_t,SharedCornerHash> shared;
        shared.reserve(std::min<size_t>(cpu.triangleCount,sharedKeyLimit));
        for(size_t i=0;i<scene.obj.size();++i){
            const uint32_t id=cpu.objectToTriangle[i];if(id==0xffffffffu)continue;
            // Existing opaque remap is strictly monotonic; reject duplicates, gaps or corrupt IDs.
            if(id>=cpu.triangleCount||id!=expected++)return false;
            const auto& o=scene.obj[i];
            const uint8_t value=i<scene.lumaTraceSamples.size()?scene.lumaTraceSamples[i]:255;
            if(value>4&&value!=255)return false;
            const uint8_t authored=authoredLevel(value,o,areaPolicy);if(authored==1)continue;
            if(!finitePosition(o.a)||!finitePosition(o.b)||!finitePosition(o.c))return false;
            Candidate c;c.id=id;c.authored=authored;c.center=(o.a+o.b+o.c)*(1.f/3.f);
            if(!finitePosition(c.center))return false;
            c.order=cornerOrder({o.a,o.b,o.c},c.center);
            const unsigned count=authored==0?3u:unsigned(authored-1);
            for(unsigned k=0;k<count;++k)c.stored|=uint8_t(1u<<c.order[k]);
            if(o.mat>=scene.mat.size())return false;
            const auto& material=scene.mat[o.mat];
            const uint32_t axis=material.transmissionPercent==0&&!material.waterSurface?flatAxis(o):0;
            const std::array<V,3> vertices{o.a,o.b,o.c};
            RasterState state;
            for(unsigned k=0;k<count;++k){
                const uint32_t corner=c.order[k];
                const SharedCornerKey key{vertices[corner],uint32_t(o.mat)*8u+axis};
                auto it=axis?shared.find(key):shared.end();
                if(it!=shared.end())state.slots[corner]=it->second;
                else {
                    if(slots>=uint64_t(maxTriangles)*3u)return false;
                    state.slots[corner]=uint32_t(slots++);
                    if(axis&&shared.size()<sharedKeyLimit)shared.emplace(key,state.slots[corner]);
                }
            }
            c.lightHint=localLightHint(scene,c.center);
            map[id]=uint32_t(candidates.size()+1);
            states.push_back(state);candidates.push_back(c);hasAuto=hasAuto||authored==0;
        }
        if(expected!=cpu.triangleCount)return false;
        if(candidates.empty()){map.clear();return true;}
        valid.assign(size_t(slots),0);work.reserve(budget);fadeQueued.assign(candidates.size(),0);
        jobs.reserve(candidates.size());fadeQueue.reserve(std::min<size_t>(candidates.size(),size_t(budget)*8));
        stateDirty=true;dirtyFirst=0;dirtyLast=uint32_t(states.size());pending=true;return true;
    }
    static unsigned target(const Candidate& c){return unsigned((c.authored==0?c.level:c.authored)-1);}
    static unsigned count(const Candidate& c){return c.authored==0?3u:unsigned(c.authored-1);}
    uint32_t slot(uint32_t ci,uint32_t corner)const{return states[ci].slots[corner];}
    void publish(uint32_t ci,uint32_t active,uint32_t weights){
        (void)active; // weights are zero for all inactive corners
        if(states[ci].weights!=weights){
            states[ci].weights=weights;stateDirty=true;
            dirtyFirst=std::min(dirtyFirst,ci);dirtyLast=std::max(dirtyLast,ci+1u);
        }
    }
    void queueFade(uint32_t ci){if(!fadeQueued[ci]){fadeQueued[ci]=1;fadeQueue.push_back(ci);}}
    // Internal phases: call only through schedule(), which owns the ordering.
private:
    void invalidateLighting(uint64_t lightGeneration){
            if(hasValid){std::fill(valid.begin(),valid.end(),uint8_t(0));for(auto& c:candidates)c.fade.fill(0);}
            hasValid=false;generation=lightGeneration;
    }
    void rebuildSelection(V eye,bool changed,bool moved,const lumatrace_adaptive::Mask* zeroMask){
            jobs.clear();jobCursor=0;fadeQueue.clear();std::fill(fadeQueued.begin(),fadeQueued.end(),uint8_t(0));
            std::array<std::vector<uint32_t>,16> priority;
            for(uint32_t ci=0;ci<candidates.size();++ci){
                auto& c=candidates[ci];++selectionVisits;
                if(c.authored==0&&moved)c.level=eyeKnown?stableLevel(distance2(c.center,eye),c.level):distanceLevel(distance2(c.center,eye));
                const uint32_t group=c.id>>8u;
                if(changed)publish(ci,0,0);
                if(zeroMask&&group<lumatrace_adaptive::maxGroups&&((*zeroMask)[group>>5u]&(1u<<(group&31u)))){c.fade.fill(0);publish(ci,0,0);continue;}
                bool missing=false,transition=false;
                for(unsigned k=0;k<count(c);++k){
                    const uint32_t corner=c.order[k],si=slot(ci,corner);
                    const bool desired=k<target(c);
                    if(desired&&!valid[si])missing=true;
                    const uint8_t goal=desired&&valid[si]?8u:0u;
                    transition=transition||c.fade[corner]!=goal;
                }
                if(missing)priority[priorityBin(c,eye)].push_back(ci);
                if(transition)queueFade(ci);
            }
            for(const auto& bin:priority)jobs.insert(jobs.end(),bin.begin(),bin.end());
            queueReady=true;eyeKnown=true;lastEye=eye;
    }
    void collectWork(uint32_t workLimit){
        while(jobCursor<jobs.size()&&work.size()<workLimit){
            const uint32_t ci=jobs[jobCursor];auto& c=candidates[ci];bool complete=true;
            for(unsigned k=0;k<target(c);++k){
                const uint32_t corner=c.order[k],si=slot(ci,corner);if(valid[si]){queueFade(ci);continue;}
                if(work.size()>=workLimit){complete=false;break;}
                work.push_back({(c.id<<2u)|corner,si});valid[si]=1;hasValid=true;queueFade(ci);
            }
            if(complete)++jobCursor;else break;
        }
    }
    void advanceTransitions(){
        size_t kept=0;
        for(size_t j=0;j<fadeQueue.size();++j){
            const uint32_t ci=fadeQueue[j];auto& c=candidates[ci];++fadeVisits;
            uint32_t active=0,weights=0;bool transition=false;
            for(unsigned k=0;k<count(c);++k){
                const uint32_t corner=c.order[k],si=slot(ci,corner);auto& fade=c.fade[corner];
                const uint8_t goal=k<target(c)&&valid[si]?8u:0u;
                if(fade<goal)++fade;else if(fade>goal)--fade;
                transition=transition||fade!=goal;
                if(valid[si]&&fade){active|=1u<<corner;weights|=uint32_t(fade)<<(corner*8u);}
            }
            publish(ci,active,weights);
            if(transition)fadeQueue[kept++]=ci;else fadeQueued[ci]=0;
        }
        fadeQueue.resize(kept);
    }
public:
    void schedule(V eye,uint64_t lightGeneration,uint32_t workLimit,const lumatrace_adaptive::Mask* zeroMask){
        workLimit=std::clamp(workLimit,64u,budget);work.clear();selectionVisits=fadeVisits=0;
        const bool changed=generation!=lightGeneration;
        const bool moved=!eyeKnown||distance2(eye,lastEye)>=.0625f; // 25 cm threshold for selection rebuild
        const bool deferEpoch=changed&&generation!=0;
        if(!changed&&!moved&&!pending&&queueReady)return;
        if(candidates.empty()){pending=false;queueReady=true;return;}
        if(changed)invalidateLighting(lightGeneration);
        // Rebuild only on actual camera/lighting changes; no scene or Z instance hierarchy.
        if(changed||moved||!queueReady)rebuildSelection(eye,changed,moved,zeroMask);
        // One stable frame after an epoch change before publishing new samples.
        // At a stationary camera, process only the pending jobs and the short fade queue.
        if(!deferEpoch)collectWork(workLimit);
        advanceTransitions();
        pending=jobCursor<jobs.size()||!fadeQueue.empty();
    }
};
} // namespace m3d::lumatrace2

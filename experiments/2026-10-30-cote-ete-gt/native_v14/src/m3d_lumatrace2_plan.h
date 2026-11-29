#pragma once
#include "m3d_lumatrace2_shared_edges.h"
#include <algorithm>
#include <numeric>
#include <vector>

namespace m3d::lumatrace2 {
static_assert(maxTriangles<=lumatrace_adaptive::maxGroups*lumatrace_adaptive::groupSize);
class Plan {
public:
    std::vector<uint32_t> map;
    std::vector<RasterState> states; // immutable aliases
    std::vector<Candidate> candidates;
    std::vector<uint32_t> sampleStates,tokens; // owner triangle + fade, canonical work token
    std::vector<uint8_t> valid,desired,fadeQueued;
    std::vector<Work> work;
    bool stateDirty=false,pending=false;
    uint32_t dirtyBegin=missingSlot,dirtyEnd=0;
    std::vector<uint32_t> jobs,fadeQueue;
    size_t jobCursor=0;
    bool queueReady=false,eyeKnown=false,hasAuto=false,hasValid=false;
    uint32_t selectionVisits=0,fadeVisits=0;
    V lastEye{};
    uint64_t generation=0;
    bool build(const Scene& scene,const LumaTraceCpuScene& cpu,bool areaPolicy){
        *this=Plan{};
        if(cpu.objectToTriangle.size()!=scene.obj.size()||cpu.triangleCount>maxTriangles||
           scene.lumaTraceSamples.size()>scene.obj.size())return false;
        map.assign(cpu.triangleCount,0);
        uint64_t slots=0;uint32_t expected=0;
        for(size_t i=0;i<scene.obj.size();++i){
            const uint32_t id=cpu.objectToTriangle[i];if(id==missingSlot)continue;
            if(id>=cpu.triangleCount||id!=expected++)return false;
            const auto& o=scene.obj[i];
            const uint8_t value=i<scene.lumaTraceSamples.size()?scene.lumaTraceSamples[i]:255;
            if(value>4&&value!=255)return false;
            const uint8_t authored=authoredLevel(value,o,areaPolicy);if(authored==1)continue;
            if(!finitePosition(o.a)||!finitePosition(o.b)||!finitePosition(o.c))return false;
            Candidate c;c.id=id;c.authored=authored;c.center=(o.a+o.b+o.c)*(1.f/3.f);
            if(!finitePosition(c.center))return false;
            c.order=cornerOrder({o.a,o.b,o.c},c.center);
            const unsigned n=authored==0?3u:unsigned(authored-1);
            for(unsigned k=0;k<n;++k)c.stored|=uint8_t(1u<<c.order[k]);
            if(slots+n>uint64_t(offsetMask)+1u)return false;
            c.offset=uint32_t(slots);slots+=n;map[id]=uint32_t(candidates.size()+1);
            candidates.push_back(c);hasAuto=hasAuto||authored==0;
        }
        if(expected!=cpu.triangleCount)return false;
        if(candidates.empty()){map.clear();return true;}
        buildSlots(scene,cpu,size_t(slots));
        const size_t n=tokens.size();
        valid.assign(n,0);desired.assign(n,0);fadeQueued.assign(n,0);
        work.reserve(budget);jobs.reserve(n);fadeQueue.reserve(std::min(n,size_t(budget)*8));
        pending=true;return true;
    }
    static unsigned target(const Candidate& c){return unsigned((c.authored==0?c.level:c.authored)-1);}
    uint32_t weight(uint32_t si) const{return sampleStates[si]>>sampleOwnerBits;}
    void clearDirty(){stateDirty=false;dirtyBegin=missingSlot;dirtyEnd=0;}
private:
    void buildSlots(const Scene& scene,const LumaTraceCpuScene& cpu,size_t n){
        std::vector<uint32_t> parents(n),dense(n,missingSlot);
        std::iota(parents.begin(),parents.end(),0u);
        joinSharedEdges(scene,cpu,map,candidates,parents);
        states.reserve(candidates.size());
        for(const auto& c:candidates){
            RasterState state{{missingSlot,missingSlot,missingSlot,0u}};
            for(unsigned k=0;k<3;++k)if(c.stored&(1u<<k)){
                const uint32_t root=rootSlot(parents,originalSlot(c,k));
                uint32_t& si=dense[root];
                if(si==missingSlot){
                    si=uint32_t(tokens.size());tokens.push_back((c.id<<2u)|k);
                    sampleStates.push_back(c.id); // shared fallback, weight zero
                }
                state.slots[k]=si;
            }
            states.push_back(state);
        }
    }
    void setWeight(uint32_t si,uint32_t w){
        const uint32_t next=(sampleStates[si]&sampleOwnerMask)|(w<<sampleOwnerBits);
        if(next!=sampleStates[si]){
            sampleStates[si]=next;stateDirty=true;
            dirtyBegin=std::min(dirtyBegin,si);dirtyEnd=std::max(dirtyEnd,si+1u);
        }
    }
    void queueFade(uint32_t si){if(!fadeQueued[si]){fadeQueued[si]=1;fadeQueue.push_back(si);}}
    void invalidateLighting(uint64_t lightGeneration){
        if(hasValid){std::fill(valid.begin(),valid.end(),uint8_t(0));for(uint32_t i=0;i<valid.size();++i)setWeight(i,0);}
        hasValid=false;generation=lightGeneration;
    }
    void rebuildSelection(V eye,bool moved,const lumatrace_adaptive::Mask* zeroMask){
        jobs.clear();jobCursor=0;fadeQueue.clear();
        std::fill(fadeQueued.begin(),fadeQueued.end(),uint8_t(0));
        std::fill(desired.begin(),desired.end(),uint8_t(0));
        // Union of original per-triangle requests: never more work than LT2.002.
        for(uint32_t ci=0;ci<candidates.size();++ci){
            auto& c=candidates[ci];++selectionVisits;
            if(c.authored==0&&moved)c.level=eyeKnown?stableLevel(distance2(c.center,eye),c.level):distanceLevel(distance2(c.center,eye));
            const uint32_t group=c.id>>8u;
            if(zeroMask&&group<lumatrace_adaptive::maxGroups&&((*zeroMask)[group>>5u]&(1u<<(group&31u))))continue;
            for(unsigned k=0;k<target(c);++k){
                const uint32_t si=states[ci].slots[c.order[k]];
                if(!desired[si]){desired[si]=1;if(!valid[si])jobs.push_back(si);}
            }
        }
        for(uint32_t si=0;si<valid.size();++si)
            if(weight(si)!=(desired[si]&&valid[si]?8u:0u))queueFade(si);
        queueReady=true;eyeKnown=true;lastEye=eye;
    }
    void collectWork(uint32_t workLimit){
        while(jobCursor<jobs.size()&&work.size()<workLimit){
            const uint32_t si=jobs[jobCursor++];
            if(valid[si])continue;
            work.push_back({tokens[si],si});valid[si]=1;hasValid=true;queueFade(si);
        }
    }
    void advanceTransitions(){
        size_t kept=0;
        for(size_t j=0;j<fadeQueue.size();++j){
            const uint32_t si=fadeQueue[j];++fadeVisits;
            const uint32_t goal=desired[si]&&valid[si]?8u:0u;
            uint32_t w=weight(si);if(w<goal)++w;else if(w>goal)--w;
            setWeight(si,w);
            if(w!=goal)fadeQueue[kept++]=si;else fadeQueued[si]=0;
        }
        fadeQueue.resize(kept);
    }
public:
    void schedule(V eye,uint64_t lightGeneration,uint32_t workLimit,const lumatrace_adaptive::Mask* zeroMask){
        workLimit=std::clamp(workLimit,64u,budget);work.clear();selectionVisits=fadeVisits=0;
        const bool changed=generation!=lightGeneration;
        const bool moved=hasAuto&&(!eyeKnown||eye.x!=lastEye.x||eye.y!=lastEye.y||eye.z!=lastEye.z);
        const bool deferEpoch=changed&&generation!=0;
        if(!changed&&!moved&&!pending&&queueReady)return;
        if(candidates.empty()){pending=false;queueReady=true;return;}
        if(changed)invalidateLighting(lightGeneration);
        if(changed||moved||!queueReady)rebuildSelection(eye,moved,zeroMask);
        if(!deferEpoch)collectWork(workLimit);
        advanceTransitions();
        pending=jobCursor<jobs.size()||!fadeQueue.empty();
    }
};
} // namespace m3d::lumatrace2

#pragma once
#include "m3d_lumatrace2_shared_edges.h"
#include "m3d_lumatrace2_limits.h"
#include "m3d_lumatrace2_incident_cache.h"
#include "m3d_lumatrace2_screen.h"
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
    ScreenView lastScreen{};
    bool lastScreenPresent=false,screenEnabled=false,screenActive=false;
    uint32_t appliedScreenBudget=0;
    unsigned lastSkyBand=3u;
    lumatrace_adaptive::Mask lastZeroMask{};
    bool lastMaskPresent=false;
    uint64_t generation=0;
    bool p4Policy=false,p6Policy=false,keepActiveReference=false;
    uint32_t incidentReceivers=0;
    uint32_t cachedSlots=0,activeSlots=0,desiredSlots=0; // unique shared slots, not triangles or rays
    std::array<uint32_t,5> requestedHigher{}; // active triangle requests, not ray counts
    bool build(const Scene& scene,const LumaTraceCpuScene& cpu,bool areaPolicy,uint64_t bvhNodes,uint64_t gpuBudget=maxGpuPlan){
        *this=Plan{};p4Policy=areaPolicy;
        // Reference P4 stays default until native quality comparison.
        p6Policy=areaPolicy&&optIn("M3D_V17_LUMATRACE2_P6");
        keepActiveReference=optIn("M3D_V17_LUMATRACE2_KEEP_ACTIVE_REFERENCE");
        screenEnabled=areaPolicy&&optIn("M3D_V17_LUMATRACE2_SCREEN_010");
        if(cpu.objectToTriangle.size()!=scene.obj.size()||cpu.triangleCount>maxTriangles||
           scene.lumaTraceSamples.size()>scene.obj.size())return false;
        uint64_t slots=0,count=0;uint32_t expected=0;
        if(bvhNodes>cpuPlanLimit)return false;
        // Count and validate before allocating the large extension vectors.
        for(size_t i=0;i<scene.obj.size();++i){
            const uint32_t id=cpu.objectToTriangle[i];if(id==missingSlot)continue;
            if(id>=cpu.triangleCount||id!=expected++)return false;
            const auto& o=scene.obj[i];
            const uint8_t value=i<scene.lumaTraceSamples.size()?scene.lumaTraceSamples[i]:255;
            if(value>4&&value!=255)return false;
            const uint8_t authored=authoredLevel(value,o,areaPolicy);if(authored==1)continue;
            if(o.kind!=Kind::Triangle||!safePosition(o.a)||!safePosition(o.b)||!safePosition(o.c)||
               !safeNormalValue(o.n0)||!safeNormalValue(o.n1)||!safeNormalValue(o.n2))return false;
            slots+=authored==0?3u:unsigned(authored-1);++count;
            if(slots>maxSlots||cpuBytes(cpu.triangleCount,count,slots,bvhNodes)>cpuPlanLimit)return false;
        }
        if(expected!=cpu.triangleCount)return false;
        if(count==0)return true;
        map.assign(cpu.triangleCount,0);candidates.reserve(size_t(count));
        uint32_t offset=0;
        for(size_t i=0;i<scene.obj.size();++i){
            const uint32_t id=cpu.objectToTriangle[i];if(id==missingSlot)continue;
            const auto& o=scene.obj[i];
            const uint8_t value=i<scene.lumaTraceSamples.size()?scene.lumaTraceSamples[i]:255;
            const uint8_t authored=authoredLevel(value,o,areaPolicy);if(authored==1)continue;
            Candidate c;c.id=id;c.authored=authored;c.center=(o.a+o.b+o.c)*(1.f/3.f);
            c.areaBand=areaPolicy?(p6Policy?p6AreaBand(o):p4AreaBand(o)):0;
            c.lightHint=localLightHint(scene,o);
            if(screenEnabled)setScreenBounds(c,o);
            c.order=cornerOrder({o.a,o.b,o.c},c.center);
            const unsigned n=authored==0?3u:unsigned(authored-1);
            for(unsigned k=0;k<n;++k)c.stored|=uint8_t(1u<<c.order[k]);
            c.offset=offset;offset+=n;map[id]=uint32_t(candidates.size()+1);
            candidates.push_back(c);hasAuto=hasAuto||authored==0;
        }
        if(offset!=slots||candidates.size()!=count)return false;
        if(candidates.empty()){map.clear();return true;}
        const uint64_t baseBytes=cpuBytes(cpu.triangleCount,count,slots,bvhNodes);
        const uint64_t globalScratch=uint64_t(cpu.triangleCount)*3u*sizeof(GlobalEdge);
        // Preserve the existing hard CPU limit and fall back to LT2.005
        // topology on low-memory scenes. No GPU allocation grows.
        buildSlots(scene,cpu,size_t(slots),globalScratch<=cpuPlanLimit-baseBytes,!areaPolicy);
        // Attach only one-ring implicit level-1 receivers to existing donor slots.
        // Keep authored opt-outs and all ambiguous seams untouched. Charge the
        // topology scratch, link storage and transient vector reserve to the cap.
        if(areaPolicy&&!optIn("M3D_V17_LUMATRACE2_DISABLE_INCIDENT_CACHE")){
            const uint64_t receiverScratch=uint64_t(maxIncidentReceivers)*
                (3u*sizeof(IncidentLink)+sizeof(IncidentReceiver));
            const uint64_t reservePeak=count*(sizeof(Candidate)+sizeof(RasterState));
            const uint64_t overhead=globalScratch+receiverScratch+reservePeak;
            if(overhead<=cpuPlanLimit-baseBytes){
                const uint64_t free=cpuPlanLimit-baseBytes-overhead;
                const uint64_t per=sizeof(Candidate)+sizeof(RasterState)+sizeof(uint32_t);
                const uint64_t gpuBase=gpuBytes(cpu.triangleCount,count,tokens.size());
                const uint64_t gpuRoom=gpuBudget>gpuBase?(gpuBudget-gpuBase)/sizeof(RasterState):0u;
                const uint32_t limit=uint32_t(std::min({uint64_t(maxIncidentReceivers),free/per,gpuRoom,uint64_t(cpu.triangleCount)-count}));
                const auto receivers=collectIncidentReceivers(scene,cpu,map,states,tokens.size(),limit);
                if(!receivers.empty()){
                    candidates.reserve(candidates.size()+receivers.size());
                    states.reserve(states.size()+receivers.size());
                    for(const auto& r:receivers){
                        Candidate c;c.id=r.id;c.authored=1;c.level=1;
                        for(unsigned k=0;k<3;++k)if(r.state.slots[k]!=missingSlot)c.stored|=uint8_t(1u<<k);
                        map[c.id]=uint32_t(candidates.size()+1);
                        candidates.push_back(c);states.push_back(r.state);++incidentReceivers;
                    }
                }
            }
        }
        // Passive receivers may promote an already requested donor slot, never create work.
        // One bounded scene walk at build time; no extra id map or GPU allocation.
        if(screenEnabled&&incidentReceivers){
            const size_t first=candidates.size()-incidentReceivers;
            for(size_t i=0;i<scene.obj.size();++i){
                const uint32_t id=cpu.objectToTriangle[i];
                if(id==missingSlot||id>=map.size())continue;
                const uint32_t m=map[id];
                if(m>first&&m<=candidates.size())setScreenBounds(candidates[m-1],scene.obj[i]);
            }
        }
        const size_t n=tokens.size();
        valid.assign(n,0);desired.assign(n,0);fadeQueued.assign(n,0);
        work.reserve(budget);jobs.reserve(n);fadeQueue.reserve(n);
        pending=true;return true;
    }
    bool validateLayout() const {
        if(incidentReceivers>candidates.size()||states.size()!=candidates.size()||tokens.size()!=valid.size()||sampleStates.size()!=valid.size()||
           desired.size()!=valid.size()||fadeQueued.size()!=valid.size())return false;
        for(uint32_t i=0;i<map.size();++i){const uint32_t m=map[i];if(m&&(m>candidates.size()||candidates[m-1].id!=i))return false;}
        for(size_t i=0;i<candidates.size();++i){const auto& c=candidates[i];if(c.id>=map.size()||map[c.id]!=i+1)return false;
            for(unsigned k=0;k<3;++k){const uint32_t s=states[i].slots[k];if(c.stored&(1u<<k)){if(s>=valid.size()||(sampleStates[s]&sampleOwnerMask)>=map.size())return false;}else if(s!=missingSlot)return false;}
            if(i>=candidates.size()-incidentReceivers&&
               (c.authored!=1||pop(c.stored)<2u||states[i].slots[3]!=0u))return false;
            const uint32_t q=states[i].slots[3];
            if(q){const uint32_t s=q&quadSlotMask,own=(q>>24u)&3u;
                if((q&0xfc000000u)!=quadFlag||own>=3u||c.stored!=7u||s>=valid.size()||
                   (sampleStates[s]&sampleOwnerMask)>=map.size())return false;
                if(s==states[i].slots[0]||s==states[i].slots[1]||s==states[i].slots[2])return false;
            }
        }
        for(size_t s=0;s<tokens.size();++s){const uint32_t id=tokens[s]>>2u,k=tokens[s]&3u;
            if(id>=map.size()||k>=3u||!map[id]||map[id]>candidates.size()-incidentReceivers||
               states[map[id]-1].slots[k]!=s||sampleStates[s]!=id)return false;}
        return true;
    }
    bool validUpload() const {
        if(work.size()>budget||jobCursor>jobs.size()||jobs.size()>valid.size()||fadeQueue.size()>valid.size()||
           activeSlots>cachedSlots||cachedSlots>valid.size()||desiredSlots>valid.size())return false;
        if(stateDirty&&(dirtyBegin>=dirtyEnd||dirtyEnd>sampleStates.size()||uint64_t(dirtyEnd)*4u>maxResourceBytes))return false;
        for(const auto& w:work)if(w.slot>=tokens.size()||tokens[w.slot]!=w.token||(w.token>>2u)>=map.size()||(w.token&3u)>=3u)return false;
        return true;
    }
    static unsigned target(const Candidate& c){
        const unsigned level=c.authored==0?c.level:c.authored;
        return level>=1u&&level<=4u?level-1u:0u;
    }
    uint32_t weight(uint32_t si) const{return sampleStates[si]>>sampleOwnerBits;}
    void clearDirty(){stateDirty=false;dirtyBegin=missingSlot;dirtyEnd=0;}
private:
    void buildSlots(const Scene& scene,const LumaTraceCpuScene& cpu,size_t n,bool globalSharing,bool useQuad){
        std::vector<uint32_t> parents(n),dense(n,missingSlot);
        std::iota(parents.begin(),parents.end(),0u);
        std::vector<uint32_t> quadLinks(candidates.size(),missingSlot);
        if(globalSharing)joinGlobalSharedEdges(scene,cpu,map,candidates,parents,quadLinks,useQuad);
        else joinSharedEdges(scene,cpu,map,candidates,parents,quadLinks,useQuad);
        states.reserve(candidates.size());tokens.reserve(n);sampleStates.reserve(n);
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
        // P4 uses the existing center-preserving cubic shader, including
        // shared edges. A rectangle with uncomputed corners must not ignore
        // its two evaluated centers. Legacy explicit A/B retains quad links.
        if(!useQuad)return;
        // Resolve both halves after the canonical slot aliases are assigned.
        // Only reciprocal, unique pairs get the fourth sample; no new samples.
        for(uint32_t i=0;i<quadLinks.size();++i){
            const uint32_t link=quadLinks[i];if(link==missingSlot||link==ambiguousQuad)continue;
            const uint32_t other=link&sampleOwnerMask,own=(link>>22u)&3u,opp=(link>>24u)&3u;
            if(other<=i||other>=states.size()||own>=3u||opp>=3u)continue;
            const uint32_t reciprocal=i|(opp<<22u)|(own<<24u);
            if(quadLinks[other]!=reciprocal)continue;
            auto& a=states[i].slots;auto& b=states[other].slots;
            if(a[(own+1)%3]!=b[(opp+2)%3]||a[(own+2)%3]!=b[(opp+1)%3]||
               a[own]>=tokens.size()||b[opp]>=tokens.size()||a[own]==b[opp])continue;
            a[3]=quadFlag|(own<<24u)|b[opp];
            b[3]=quadFlag|(opp<<24u)|a[own];
        }
    }
    uint32_t goalWeight(uint32_t si) const {
        // P4 displays only the union of currently requested shared samples.
        // Retain valid radiance for camera return; legacy mode stays unchanged.
        return valid[si]&&(!p4Policy||keepActiveReference||desired[si])?8u:0u;
    }
    void setWeight(uint32_t si,uint32_t w){
        const uint32_t before=weight(si);
        if(!before&&w)++activeSlots;
        else if(before&&!w)--activeSlots;
        const uint32_t next=(sampleStates[si]&sampleOwnerMask)|(w<<sampleOwnerBits);
        if(next!=sampleStates[si]){
            sampleStates[si]=next;stateDirty=true;
            dirtyBegin=std::min(dirtyBegin,si);dirtyEnd=std::max(dirtyEnd,si+1u);
        }
    }
    void queueFade(uint32_t si){if(!fadeQueued[si]){fadeQueued[si]=1;fadeQueue.push_back(si);}}
    void invalidateLighting(uint64_t lightGeneration){
        if(hasValid){std::fill(valid.begin(),valid.end(),uint8_t(0));for(uint32_t i=0;i<valid.size();++i)setWeight(i,0);}
        hasValid=false;cachedSlots=0;generation=lightGeneration;
    }
    void rebuildSelection(V eye,bool moved,const lumatrace_adaptive::Mask* zeroMask,const ScreenView* screen,unsigned band){
        const ScreenProjection projection=screen?makeScreenProjection(*screen,band):ScreenProjection{};
        jobs.clear();jobCursor=0;requestedHigher.fill(0);desiredSlots=0;
        // LT2 R019: clear only live fade flags when sparse. Invariant:
        // queueFade and advanceTransitions maintain exactly this membership.
        if(fadeQueue.size()<fadeQueued.size()/16u){
            for(uint32_t si:fadeQueue)fadeQueued[si]=0;
        }else std::fill(fadeQueued.begin(),fadeQueued.end(),uint8_t(0));
        fadeQueue.clear();
        std::fill(desired.begin(),desired.end(),uint8_t(0));
        // Union of requests: global aliases avoid duplicate work; light-aware LOD can request additional samples.
        // Receivers appended after donors; they never create work or LOD requests.
        for(uint32_t ci=0;ci<candidates.size()-incidentReceivers;++ci){
            auto& c=candidates[ci];++selectionVisits;
            if(c.authored==0&&moved){
                // Light priority orders pending jobs, never promotes P4 LOD.
                c.level=p4Policy?(p6Policy?p6Level(c.areaBand,distance2(c.center,eye),c.level,eyeKnown)
                    :p4Level(c.areaBand,distance2(c.center,eye),c.level,eyeKnown))
                    :(eyeKnown?stableLevel(priorityDistance2(c,eye),c.level):distanceLevel(priorityDistance2(c,eye)));
            }
            const uint32_t group=c.id>>8u;
            if(zeroMask&&group<lumatrace_adaptive::maxGroups&&((*zeroMask)[group>>5u]&(1u<<(group&31u))))continue;
            const unsigned extra=target(c);
            const uint8_t rank=screen&&extra?screenPriority(c,projection):1u;
            if(extra>0&&extra<=3)++requestedHigher[extra+1];
            for(unsigned k=0;k<extra;++k){
                const uint32_t si=states[ci].slots[c.order[k]];
                // Layout is validated at configuration; never index a missing slot.
                if(si>=desired.size())continue;
                if(!desired[si]){++desiredSlots;if(!valid[si])jobs.push_back(si);}
                desired[si]=std::max(desired[si],rank); // union of alias requests, strongest view priority
            }
        }
        if(screen){
            for(size_t ci=candidates.size()-incidentReceivers;ci<candidates.size();++ci){
                const auto& c=candidates[ci];
                const uint8_t rank=screenPriority(c,projection);
                for(unsigned k=0;k<3;++k){
                    const uint32_t si=states[ci].slots[k];
                    if(si<desired.size()&&desired[si])desired[si]=std::max(desired[si],rank);
                }
            }
        }
        // Rank first, then distance within each rank: std::partition is not stable.
        // The canonical token owner remains the distance tiebreak, as in 009.
        auto withinPriorityBand=[&](uint32_t si,float d2){const auto ci=map[tokens[si]>>2u]-1u;return priorityDistance2(candidates[ci],eye)<d2;};
        auto distanceBuckets=[&](auto begin,auto end){
            auto middle=std::partition(begin,end,[&](uint32_t si){return withinPriorityBand(si,2500.f);});
            std::partition(begin,middle,[&](uint32_t si){return withinPriorityBand(si,400.f);});
            std::partition(middle,end,[&](uint32_t si){return withinPriorityBand(si,10000.f);});
        };
        if(screen){
            auto begin=jobs.begin();
            for(uint8_t rank=5u;rank>1u;--rank){
                auto end=std::partition(begin,jobs.end(),[&](uint32_t si){return desired[si]>=rank;});
                distanceBuckets(begin,end);begin=end;
            }
            distanceBuckets(begin,jobs.end());
        }else distanceBuckets(jobs.begin(),jobs.end());
        for(uint32_t si=0;si<valid.size();++si)
            if(weight(si)!=goalWeight(si))queueFade(si);
        queueReady=true;
        // Screen-only refreshes must not reset the accumulated LOD displacement.
        if(moved||!eyeKnown){eyeKnown=true;lastEye=eye;}
        lastMaskPresent=zeroMask!=nullptr;if(zeroMask)lastZeroMask=*zeroMask;
        lastScreenPresent=screen!=nullptr;if(screen)lastScreen=*screen;
        lastSkyBand=screen?band:3u;
    }
    void collectWork(uint32_t workLimit){
        while(jobCursor<jobs.size()&&work.size()<workLimit){
            const uint32_t si=jobs[jobCursor++];
            if(valid[si])continue;
            work.push_back({tokens[si],si});valid[si]=1;++cachedSlots;hasValid=true;queueFade(si);
        }
    }
    void advanceTransitions(){
        size_t kept=0;
        for(size_t j=0;j<fadeQueue.size();++j){
            const uint32_t si=fadeQueue[j];++fadeVisits;
            // Display weight and cache validity are independent in P4.
            const uint32_t goal=goalWeight(si);
            uint32_t w=weight(si);if(w<goal)++w;else if(w>goal)--w;
            setWeight(si,w);
            if(w!=goal)fadeQueue[kept++]=si;else fadeQueued[si]=0;
        }
        fadeQueue.resize(kept);
    }
public:
    void schedule(V eye,uint64_t lightGeneration,uint32_t workLimit,const lumatrace_adaptive::Mask* zeroMask,const ScreenView* screen=nullptr){
        if(!screenEnabled||!screen||!validScreen(*screen))screen=nullptr;
        workLimit=std::clamp(workLimit,64u,budget);work.clear();selectionVisits=fadeVisits=0;
        screenActive=screen!=nullptr;
        const bool changed=generation!=lightGeneration;
        // Accumulate displacement from the last selection, not the previous frame.
        // Fixed-quality candidates also benefit from priority refresh when moving.
        const bool moved=!eyeKnown||distance2(eye,lastEye)>=.0625f;
        const bool maskChanged=(zeroMask!=nullptr)!=lastMaskPresent||(zeroMask&&*zeroMask!=lastZeroMask);
        const unsigned band=screen?stableSkyBand(screen->sunElevation,lastSkyBand):3u;
        appliedScreenBudget=screen?screenWorkBudget(workLimit,band):workLimit;
        const bool viewChanged=(screen!=nullptr)!=lastScreenPresent||(screen&&(screenChanged(*screen,lastScreen)||band!=lastSkyBand));
        // Reordering cannot affect a drained queue. Avoid scanning the scene on idle rotation.
        const bool rankChanged=viewChanged&&jobCursor<jobs.size();
        const bool deferEpoch=changed&&generation!=0;
        if(!changed&&!moved&&!maskChanged&&!rankChanged&&!pending&&queueReady)return;
        if(candidates.empty()){pending=false;queueReady=true;return;}
        if(changed)invalidateLighting(lightGeneration);
        if(changed||moved||maskChanged||rankChanged||!queueReady)rebuildSelection(eye,moved,zeroMask,screen,band);
        workLimit=appliedScreenBudget;
        if(!deferEpoch)collectWork(workLimit);
        advanceTransitions();
        pending=jobCursor<jobs.size()||!fadeQueue.empty();
    }
};
} // namespace m3d::lumatrace2

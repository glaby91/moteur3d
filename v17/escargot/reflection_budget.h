#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace m3d::escargot::projected {
// A geode is authored as individual planar Z-ORB facets. Keep their existing
// geometry and material; this classification only affects source admission.
inline bool geodeExterior(std::string_view id) {
    constexpr std::array<std::string_view,3> prefixes{
        "v650_zorb_facet_","v652_zorb_facet_","v653_zorb_facet_"};
    bool prefix=false;
    for(auto p:prefixes)if(id.substr(0,p.size())==p){prefix=true;break;}
    if(!prefix)return false;
    constexpr std::string_view right="_out",left="_out_left";
    return (id.size()>=right.size()&&id.substr(id.size()-right.size())==right)||
           (id.size()>=left.size()&&id.substr(id.size()-left.size())==left);
}

// V18 replaces legacy names with stable IDs. Its draw semantics retain the
// authored geode and reflector markers, including on the shared left assembly.
inline bool geodeExterior(std::string_view id,bool geode,bool reflector) {
    return (geode&&reflector)||geodeExterior(id);
}

// A bounded reservation prevents many small facets from consuming the whole
// optical plan. Slots beyond the four primary receivers get a smaller share.
class GeodeReservation {
    uint32_t limit_,used_=0;
    std::vector<uint32_t> slots_;
public:
    GeodeReservation(uint32_t budget,size_t slotCount):limit_((std::min)(budget/3,48000u)),slots_(slotCount,0){}
    bool claim(size_t slot,uint64_t cost){
        if(slot>=slots_.size()||!cost)return false;
        const uint32_t slotLimit=slot<4?8192u:512u;
        if(cost>limit_-used_||cost>slotLimit-slots_[slot])return false;
        used_+=uint32_t(cost);slots_[slot]+=uint32_t(cost);return true;
    }
    uint32_t used()const{return used_;}
};

// Padded resident vertices are counted as triangles by the optical planner.
// The ceiling changes only after sustained pressure and measured headroom.
// The 120k starting limit and the higher tiers are ceilings, never allocations.
class ReflectionBudget {
    static constexpr std::array<uint32_t,4> tiers_{60000,120000,250000,400000};
    struct Plan {uint64_t key=0;uint32_t cap=0,used=0;double cpu=0;bool demand=false;};
    std::array<Plan,64> plans_{};
    size_t cursor_=0;
    unsigned tier_=1,slow_=0,fast_=0,cpuSlow_=0;
    uint64_t lastGpuFrame_=0,lastGpuPlan_=0;
    bool enabled_=true;

    bool step(int direction) {
        const unsigned old=tier_;
        if(direction<0&&tier_>0)--tier_;
        if(direction>0&&tier_+1<tiers_.size())++tier_;
        slow_=fast_=cpuSlow_=0;
        return old!=tier_;
    }
    const Plan* find(uint64_t key)const {
        if(!key)return nullptr;
        for(const auto& p:plans_)if(p.key==key)return &p;
        return nullptr;
    }
    bool canReduce(const Plan& p)const {
        return tier_>0&&p.used>tiers_[tier_-1];
    }
public:
    explicit ReflectionBudget(bool enabled=true):enabled_(enabled){}
    bool enabledForPlanning()const{return enabled_;}
    uint32_t limit()const{return enabled_?tiers_[tier_]:120000u;}
    bool remember(uint64_t key,uint32_t cap,uint32_t used,double cpu,bool demand) {
        if(!enabled_||!key)return false;
        const Plan p{key,cap,used,cpu,demand};
        plans_[cursor_++%plans_.size()]=p;
        // CPU pressure can reduce the ceiling even when GPU timestamps are unavailable.
        if(cap==limit()&&std::isfinite(cpu)&&cpu>4.0&&canReduce(p)){
            if(++cpuSlow_>=3)return step(-1);
        }else cpuSlow_=0;
        return false;
    }
    bool gpu(uint64_t key,uint64_t frame,double totalMs) {
        if(!enabled_||!key||!frame||!std::isfinite(totalMs)||totalMs<=0||
           (key==lastGpuPlan_&&frame==lastGpuFrame_))return false;
        const Plan* p=find(key);
        if(!p||p->cap!=limit())return false;
        lastGpuPlan_=key;lastGpuFrame_=frame;
        // GPU time is for the complete frame. CPU time is for the optical plan.
        // Leave headroom for a 45 fps target and avoid growing without demand.
        if(totalMs>22.2){
            fast_=0;
            if(canReduce(*p)&&++slow_>=3)return step(-1);
            if(!canReduce(*p))slow_=0;
        }else if(totalMs<17.0&&p->cpu<2.5&&p->demand){
            slow_=0;
            if(++fast_>=8)return step(1);
        }else slow_=fast_=0;
        return false;
    }
};
}

#pragma once
#include "m3d_lumatrace2_plan.h"
#include <cstddef>
#include <cstdint>
#include <limits>

namespace m3d::lumatrace2 {

// Read-only, backend-neutral description of one LT2 submission.
// The pointers borrow Plan storage and remain valid until the next Plan mutation.
struct DispatchView {
    const Work* workData=nullptr;
    const uint32_t* sampleStateData=nullptr;
    uint32_t workCount=0;
    uint32_t sampleStateCount=0;
    uint32_t groupCountX=0;
    uint32_t dirtyBegin=0;
    uint32_t dirtyEnd=0;
    bool stateDirty=false;
};

inline bool makeDispatchView(const Plan& plan,DispatchView& view) noexcept {
    view={};
    if(!plan.validUpload()||plan.work.size()>budget||
       plan.work.size()>std::numeric_limits<uint32_t>::max()||
       plan.sampleStates.size()>std::numeric_limits<uint32_t>::max())return false;
    if(plan.stateDirty&&(plan.dirtyBegin>=plan.dirtyEnd||plan.dirtyEnd>plan.sampleStates.size()))return false;
    view.workData=plan.work.data();
    view.sampleStateData=plan.sampleStates.data();
    view.workCount=uint32_t(plan.work.size());
    view.sampleStateCount=uint32_t(plan.sampleStates.size());
    view.groupCountX=(view.workCount+63u)/64u;
    view.dirtyBegin=plan.dirtyBegin;
    view.dirtyEnd=plan.dirtyEnd;
    view.stateDirty=plan.stateDirty;
    return true;
}

} // namespace m3d::lumatrace2

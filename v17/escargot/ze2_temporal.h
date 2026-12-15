#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace m3d::escargot::ze2 {
// Use displacement from the last discovery, never just frame-to-frame
// displacement. Slow walking must eventually refresh the reflected objects.
inline bool holdSources(float travel,float depth,float turn,float tanHalf,
                        int edgeShift,int width,std::size_t id){
    if(!(depth>.25f && tanHalf>0 && width>0))return false;
    // Spread refreshes among panels even when a whole wall moves together.
    const float phase=.75f+float((uint32_t(id)*2654435761u)>>28)/60.f;
    const float limit=phase*std::min(.18f,depth*tanHalf*.019f);
    return travel<=limit && turn<=phase*.013f && edgeShift<=12;
}
// Filled only for the offscreen diagnostic, on the render thread.
struct PanelRecord {
    uint32_t receiver;
    bool held;
    std::vector<uint32_t> blocks;
};
inline thread_local std::vector<PanelRecord>* audit=nullptr;
}

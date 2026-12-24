#include "legacy_lighting_bridge.h"
#include "m3d_engine.h"
#include <algorithm>
void applyWarpV18Lighting(const float* direction, float intensityScale) {
    if (direction) {
        const m3d::V v{direction[0],direction[1],direction[2]};
        if (m3d::dot(v,v)>1.e-10f) m3d::sun=m3d::norm(v);
    }
    m3d::daylight=std::clamp(m3d::daylight*intensityScale,0.f,1.f);
}

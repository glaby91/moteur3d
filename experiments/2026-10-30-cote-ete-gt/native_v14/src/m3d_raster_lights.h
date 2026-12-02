#pragma once
#include "m3d_engine.h"
namespace m3d::raster_lights {
inline constexpr uint32_t maxLights=256;
// Apply the reference cap BEFORE backend-specific culling. Preserve authored
// exterior-first order, scale calculation, and the original float expressions.
template<class Append> inline uint32_t forEachReference(const Scene& scene,Append append) {
    uint32_t referenceCount=0;
    zlight::forEach(scene,[&](const Light& light,float scale){
        if(referenceCount>=maxLights)return;
        ++referenceCount;
        append(light,scale);
    });
    return referenceCount;
}
inline void pack(const Light& l,float scale,float (&position)[4],float (&color)[4],float (&cone)[4]){
    position[0]=l.p.x;position[1]=l.p.y;position[2]=l.p.z;position[3]=l.radius;
    color[0]=l.color.x/255.f;color[1]=l.color.y/255.f;color[2]=l.color.z/255.f;color[3]=l.intensity*scale;
    cone[0]=l.emissionDirection.x;cone[1]=l.emissionDirection.y;cone[2]=l.emissionDirection.z;cone[3]=l.coneCos;
}
} // namespace m3d::raster_lights

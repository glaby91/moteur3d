#pragma once
#include "m3d_engine.h"
#include <cmath>

namespace m3d::surface_cpu {
// API-neutral CPU surface rules. Preserve original arithmetic and legacy defaults.
inline float uvScaleForMaterial(const Scene& scene,uint32_t mat) {
    if(mat<scene.mat.size()){
        const std::string& name=scene.mat[mat].name;
        if(name=="seatSteel")return .95f;
        if(name=="seatFabricClean"||name=="seatTrim"||name=="seatVinylBrown"||name=="seatSupportPaint")return .85f;
        if(name=="seatWood")return .65f;
        if(name=="mural")return .075f;
        // The old 0.16 scale stretched the 1k surface maps over 6.25 m.
        // Fine wear and normal detail then vanished at native output sizes.
        if(name=="concrete")return .34f;
        if(name=="stone"||name=="brick")return .28f;
        if(name=="glass"||name=="raptureGlass"||name=="raptureStone")return .16f;
    }
    return .65f;
}
inline float srgbToLinear(float x) {
    x=clampf(x,0.f,1.f);
    return x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);
}
inline V representativeAlbedo(const Scene& scene,std::size_t materialIndex) {
    if(materialIndex>=scene.mat.size())return {.45f,.45f,.45f};
    const Material& material=scene.mat[materialIndex];
    V color{.55f,.55f,.55f};
    if(!material.colorMip.empty()&&!material.colorMip.back().p.empty()) {
        const std::uint32_t rgb=material.colorMip.back().p.front();
        color={srgbToLinear(float((rgb>>16)&255u)/255.f),
               srgbToLinear(float((rgb>>8)&255u)/255.f),
               srgbToLinear(float(rgb&255u)/255.f)};
    } else if(!material.mip.empty()&&!material.mip.back().p.empty()) {
        const std::uint16_t rgb=material.mip.back().p.front();
        color={srgbToLinear(float((rgb>>11)&31u)/31.f),
               srgbToLinear(float((rgb>>5)&63u)/63.f),
               srgbToLinear(float(rgb&31u)/31.f)};
    }
    return color*(1.f-clampf(material.metallic,0.f,1.f))*.82f;
}
inline V boxUv(V p,V n,float scale) {
        if(std::abs(n.y)>=std::abs(n.x)&&std::abs(n.y)>=std::abs(n.z))return {p.x*scale,p.z*scale,0};
        if(std::abs(n.x)>=std::abs(n.z))return {p.z*scale,p.y*scale,0};
        return {p.x*scale,p.y*scale,0};
    }
// Water classification for ray consumers; raster blending is a different contract.
inline bool rayTransparent(const Material& m) {
    return m.transmissionPercent>0||m.waterSurface||(!m.surfaceAuthored&&m.name=="cse_pool_water");
}
}

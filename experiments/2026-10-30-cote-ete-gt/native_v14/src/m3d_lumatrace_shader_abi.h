#pragma once

#include "m3d_lumatrace_adaptive.h"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace m3d::lumatrace_shader_abi {

// Canonical byte layout consumed by the existing HLSL cbuffer and future
// Vulkan/SPIR-V descriptors. Keep field order and 16-byte vector lanes in sync.
struct alignas(16) Params {
    uint32_t counts[4];
    float lights[lumatrace_adaptive::maxLocalLights][4];
    float colors[lumatrace_adaptive::maxLocalLights][4];
    uint32_t probeDims[4];
    float probeOrigin[4];
    float probeSpan[4];
    float sunDirection[4];
    float sunColor[4];
    uint32_t preservedLayers[64][4];
    uint32_t geometryLayout[4];
    uint32_t adaptiveZero[512];
    uint32_t surfaceControls[4];
    float cones[lumatrace_adaptive::maxLocalLights][4];
};

static_assert(std::is_standard_layout<Params>::value,"LumaTrace shader parameters must have a stable standard layout");
static_assert(alignof(Params)==16&&sizeof(Params)==15488,"LumaTrace HLSL/SPIR-V parameter ABI size/alignment");
static_assert(offsetof(Params,counts)==0);
static_assert(offsetof(Params,lights)==16);
static_assert(offsetof(Params,colors)==4112);
static_assert(offsetof(Params,probeDims)==8208);
static_assert(offsetof(Params,preservedLayers)==8288);
static_assert(offsetof(Params,geometryLayout)==9312);
static_assert(offsetof(Params,adaptiveZero)==9328);
static_assert(offsetof(Params,surfaceControls)==11376);
static_assert(offsetof(Params,cones)==11392);

inline bool validLocalLights(const Params& p) noexcept {
    const uint32_t count=p.counts[3];
    if(count>lumatrace_adaptive::maxLocalLights)return false;
    for(uint32_t i=0;i<count;++i)for(unsigned k=0;k<4;++k)
        if(!std::isfinite(p.lights[i][k])||!std::isfinite(p.colors[i][k])||!std::isfinite(p.cones[i][k]))return false;
    return true;
}

} // namespace m3d::lumatrace_shader_abi

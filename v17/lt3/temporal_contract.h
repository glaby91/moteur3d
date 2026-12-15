#pragma once
#include <cmath>
#include <cstdint>
namespace m3d::lt3 {
enum class Provider { Portable, AMD, NVIDIA };
enum class Api { CPU, D3D11, D3D12, Vulkan };
struct Capabilities {
    Api api=Api::CPU;
    Provider provider=Provider::Portable;
    bool upscale=false, denoise=false, generate=false, radianceCache=false;
};
struct Frame {
    uint32_t width=0,height=0;
    uint64_t sceneRevision=0,frameId=0;
    bool cameraCut=false;
};
inline bool historyValid(const Frame& previous,const Frame& current) {
    return previous.width>0 && previous.height>0 &&
        previous.width==current.width && previous.height==current.height &&
        previous.sceneRevision==current.sceneRevision &&
        current.frameId>previous.frameId && current.frameId-previous.frameId==1 &&
        !current.cameraCut;
}
inline bool acceptHistory(float currentDepth,float oldDepth,uint32_t currentOwner,uint32_t oldOwner,
                          float normalDot,float relativeTolerance=.02f) {
    return std::isfinite(currentDepth)&&std::isfinite(oldDepth)&&
        currentDepth>0&&oldDepth>0&&currentOwner==oldOwner&&
        std::isfinite(normalDot)&&normalDot>=.95f&&
        std::isfinite(relativeTolerance)&&relativeTolerance>=0&&
        std::abs(currentDepth-oldDepth)<=relativeTolerance*currentDepth;
}
// Capabilities must come from actual API/SDK runtime queries, never vendor ID alone.
inline Provider selectProvider(const Capabilities& c) {
    return c.api!=Api::CPU&&(c.upscale||c.denoise||c.generate||c.radianceCache)
        ?c.provider:Provider::Portable;
}
}

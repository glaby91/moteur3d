#pragma once
#include "m3d_engine.h"
namespace m3d::raster_quality {
inline uint64_t packQuality(const RasterQualitySettings& q){
    return uint64_t(q.msaaSamples)|(uint64_t(q.anisotropy)<<8)
        |(uint64_t(q.lodQualityPercent)<<16)
        |(uint64_t(q.frustumCulling?1u:0u)<<32)
        |(uint64_t(q.dynamicLod?1u:0u)<<33);
}
inline RasterQualitySettings unpackQuality(uint64_t bits){
    RasterQualitySettings q;
    q.msaaSamples=uint32_t(bits&255u);
    q.anisotropy=uint32_t((bits>>8)&255u);
    q.lodQualityPercent=uint32_t((bits>>16)&65535u);
    q.frustumCulling=((bits>>32)&1u)!=0;
    q.dynamicLod=((bits>>33)&1u)!=0;
    return q;
}
} // namespace m3d::raster_quality

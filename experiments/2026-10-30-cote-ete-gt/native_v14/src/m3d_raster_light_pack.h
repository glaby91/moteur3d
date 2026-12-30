#pragma once
#include "m3d_raster_lights.h"
#include <cstddef>
#include <cstring>
#include <cstdlib>
#include <atomic>
#include <cstdio>

namespace m3d::raster_lights {
// CPU-side packing only. No GPU resource or descriptor is owned here.
// Tracked scenes must mark light mutations with markGpuLightsChanged().
// The legacy content invalidator changes the layout epoch as well.
struct PackedLights {
    float position[maxLights][4]{},color[maxLights][4]{},cone[maxLights][4]{};
    uint32_t count=0;
};
class PackedCache {
    struct Key {
        uint64_t identity=0,layout=0,materials=0,parameters=0,lights=0;
        const void* data=nullptr;
        std::size_t count=0;
        float day=0,lamp=0;
        bool matches(const Key& b)const noexcept {
            return identity==b.identity && layout==b.layout && materials==b.materials &&
                parameters==b.parameters && lights==b.lights && data==b.data && count==b.count &&
                std::memcmp(&day,&b.day,sizeof(float))==0 && std::memcmp(&lamp,&b.lamp,sizeof(float))==0;
        }
    };
    Key key_{};
    PackedLights packed_{};
    bool valid_=false;
public:
    bool update(const Scene& scene,bool enabled=true) {
        const Key next{scene.gpuCacheIdentity,scene.gpuGeometryLayoutRevision,
            scene.gpuMaterialRevision,scene.gpuParametersRevision,scene.gpuLightsRevision,
            scene.lights.data(),scene.lights.size(),daylight,lampFactor};
        const bool tracked=enabled && scene.gpuCacheIdentity!=0;
        if(tracked && valid_ && key_.matches(next))return true;
        valid_=false;
        // Keep the unused tail zero, including when the list shrinks.
        const uint32_t previous=packed_.count;
        uint32_t cursor=0;
        raster_lights::forEachReference(scene,[&](const Light& light,float scale){
            const auto i=cursor++;
            pack(light,scale,packed_.position[i],packed_.color[i],packed_.cone[i]);
        });
        packed_.count=cursor;
        if(cursor<previous){
            const size_t bytes=size_t(previous-cursor)*sizeof(packed_.position[0]);
            std::memset(packed_.position+cursor,0,bytes);
            std::memset(packed_.color+cursor,0,bytes);
            std::memset(packed_.cone+cursor,0,bytes);
        }
        if(tracked){key_=next;valid_=true;}
        return false;
    }
    const PackedLights& data()const noexcept{return packed_;}
};
inline bool packingEnabled() noexcept {
    const char* v=std::getenv("CSE_WARP_RASTER_LIGHT_PACK_050");
    return !v || std::strcmp(v,"0")!=0;
}
inline void reportHit(bool hit) {
    if(!hit)return;
    const char* v=std::getenv("CSE_WARP_OPT_DIAGNOSTICS");
    static std::atomic<bool> reported{false};
    if(v && std::strcmp(v,"1")==0 && !reported.exchange(true)){
        std::fprintf(stderr,"WARP_050_LIGHT_PACK_HIT=1\n");std::fflush(stderr);
    }
}
} // namespace m3d::raster_lights

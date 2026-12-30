#pragma once
#include "m3d_raster_material.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace m3d::raster_material {
// The scene's explicit revisions are the invalidation contract. Untracked
// scenes are always prepared again. The frame-dependent values are part of
// the key, so day/night transitions cannot reuse stale emission.
class PreparedCache {
public:
    static constexpr std::size_t capacity=256;
    bool update(const Scene& scene,float lampFactor,bool zMaterialOn,bool enabled=true) {
        const std::size_t count=(std::min)(scene.mat.size(),capacity);
        const Key next{scene.gpuCacheIdentity,scene.gpuGeometryLayoutRevision,
            scene.gpuMaterialRevision,scene.gpuParametersRevision,scene.mat.data(),
            count,lampFactor,zMaterialOn};
        const bool tracked=enabled&&scene.gpuCacheIdentity!=0;
        if(tracked&&valid_&&key_.matches(next))return true;
        valid_=false;
        for(std::size_t i=0;i<count;++i) {
            prepared_[i]=prepare(scene.mat[i],lampFactor,zMaterialOn);
            masks_[i]=authoredMask(scene.mat[i]);
        }
        if(tracked){key_=next;valid_=true;}
        return false;
    }
    const Prepared& material(std::size_t i) const noexcept {return prepared_[i];}
    std::uint32_t mask(std::size_t i) const noexcept {return masks_[i];}
private:
    struct Key {
        std::uint64_t identity=0,layout=0,materials=0,parameters=0;
        const void* data=nullptr;
        std::size_t count=0;
        float lamp=0.f;
        bool zMaterial=false;
        bool matches(const Key& other) const noexcept {
            return identity==other.identity&&layout==other.layout&&materials==other.materials&&
                parameters==other.parameters&&data==other.data&&count==other.count&&
                lamp==other.lamp&&zMaterial==other.zMaterial;
        }
    };
    Key key_{};
    bool valid_=false;
    std::array<Prepared,capacity> prepared_{};
    std::array<std::uint32_t,capacity> masks_{};
};
} // namespace m3d::raster_material

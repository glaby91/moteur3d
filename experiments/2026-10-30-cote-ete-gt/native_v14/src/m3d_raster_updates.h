#pragma once
#include "../m3d_engine.h"
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace m3d {
// Maps authored triangles to the streams emitted by a raster mesh builder.
// Instanced, skipped and non-triangle primitives have no entry. A change to
// any such primitive uses the backend's existing rebuild or instance path.
class RasterUpdates {
    static constexpr uint32_t transparentBit=0x80000000u;
    static constexpr uint32_t missing=0xffffffffu;
    std::vector<uint32_t> slots_;
public:
    void reset(const Scene& scene,bool enabled) {
        slots_.clear();
        if(enabled && !scene.sourceObjects.empty() && scene.obj.size()<transparentBit)
            slots_.assign(scene.obj.size(),missing);
    }
    bool active() const { return !slots_.empty(); }
    void record(size_t source,size_t opaqueBefore,size_t transparentBefore,
                size_t opaqueAfter,size_t transparentAfter) {
        if(source>=slots_.size())return;
        if(opaqueBefore<transparentBit && opaqueAfter==opaqueBefore+3 &&
           transparentAfter==transparentBefore)
            slots_[source]=uint32_t(opaqueBefore);
        else if(transparentBefore<transparentBit-1 && transparentAfter==transparentBefore+1 &&
                opaqueAfter==opaqueBefore)
            slots_[source]=transparentBit|uint32_t(transparentBefore);
    }
    static bool transparent(uint32_t slot) { return (slot&transparentBit)!=0; }
    static uint32_t offset(uint32_t slot) { return slot&~transparentBit; }
    uint32_t slot(size_t source) const { return slots_[source]; }

    // Validate every changed range before either CPU or GPU buffers are
    // touched. The adapter keeps each moved object once in this index.
    template<class Covered>
    bool canUpdate(const Scene& scene,uint64_t revision,size_t opaqueVertices,
                   size_t transparentTriangles,const Covered& covered) const {
        if(!active() || slots_.size()!=scene.obj.size() ||
           !scene.gpuObjectTransformsOnly || scene.gpuGeometryRevision<=revision)
            return false;
        bool changed=false;
        for(const auto index:scene.gpuMovedObjectIndices) {
            if(index>=scene.sourceObjects.size())return false;
            const auto& object=scene.sourceObjects[index];
            if(object.transformRevision<=revision)continue;
            if(!object.triangleCount ||
               uint64_t(object.firstTriangle)+object.triangleCount>slots_.size())return false;
            if(covered(object)){changed=true;continue;}
            for(uint32_t j=0;j<object.triangleCount;++j) {
                const size_t source=size_t(object.firstTriangle)+j;
                const uint32_t entry=slots_[source];
                if(entry==missing || scene.obj[source].kind!=Kind::Triangle)return false;
                if(transparent(entry)) {
                    if(offset(entry)>=transparentTriangles)return false;
                } else if(uint64_t(offset(entry))+3u>opaqueVertices)return false;
            }
            changed=true;
        }
        return changed;
    }
    bool canUpdate(const Scene& scene,uint64_t revision,size_t opaqueVertices,
                   size_t transparentTriangles) const {
        return canUpdate(scene,revision,opaqueVertices,transparentTriangles,[](const SourceObject&){return false;});
    }
    template<class Visit>
    void visitChanged(const Scene& scene,uint64_t revision,const Visit& visit) const {
        for(const auto index:scene.gpuMovedObjectIndices) {
            const auto& object=scene.sourceObjects[index];
            if(object.transformRevision>revision)visit(object);
        }
    }
};
} // namespace m3d

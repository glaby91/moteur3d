#pragma once
#include "../m3d_engine.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace m3d {
// Accumulate the bounds while packing the same opaque triangles for upload.
struct LumaTraceMotionBounds {
    uint32_t first=0xffffffffu,last=0;
    V mn{INF,INF,INF},mx{-INF,-INF,-INF};
    void include(const Obj& tri,uint32_t opaque) {
        first=std::min(first,opaque*3u);last=std::max(last,opaque*3u+3u);
        mn={std::min(mn.x,tri.mn.x),std::min(mn.y,tri.mn.y),std::min(mn.z,tri.mn.z)};
        mx={std::max(mx.x,tri.mx.x),std::max(mx.y,tri.mx.y),std::max(mx.z,tri.mx.z)};
    }
};
// A small direct-mapped cache of successful layout checks. Geometry layout
// revisions must change whenever primitive kinds or stream mappings change.
// Transform-only revisions leave those mappings unchanged.
class LumaTraceMotionLayout {
    struct Entry {
        uint32_t object=0xffffffffu,first=0,count=0;
    };
    static constexpr size_t capacity=64;
    std::array<Entry,capacity> entries_{};
    const Obj* objects_=nullptr;
    const uint32_t* mapping_=nullptr;
    const uint32_t* transparent_=nullptr;
    size_t objectCount_=0,mappingCount_=0,transparentMapCount_=0;
    size_t vertices_=0,transparentCount_=0,opticalCount_=0;
    uint64_t revision_=0;
public:
    void reset() {
        entries_.fill(Entry{});
        objects_=nullptr;mapping_=nullptr;transparent_=nullptr;
        objectCount_=mappingCount_=transparentMapCount_=0;
        vertices_=transparentCount_=opticalCount_=0;revision_=0;
    }
    void begin(const Scene& scene,const std::vector<uint32_t>& mapping,
               const std::vector<uint32_t>& transparent,size_t vertices,
               size_t transparentCount,size_t opticalCount) {
        if(objects_!=scene.obj.data() || mapping_!=mapping.data() ||
           transparent_!=transparent.data() || objectCount_!=scene.obj.size() ||
           mappingCount_!=mapping.size() || transparentMapCount_!=transparent.size() ||
           vertices_!=vertices || transparentCount_!=transparentCount ||
           opticalCount_!=opticalCount || revision_!=scene.gpuGeometryLayoutRevision) {
            reset();
            objects_=scene.obj.data();mapping_=mapping.data();transparent_=transparent.data();
            objectCount_=scene.obj.size();mappingCount_=mapping.size();
            transparentMapCount_=transparent.size();vertices_=vertices;
            transparentCount_=transparentCount;opticalCount_=opticalCount;
            revision_=scene.gpuGeometryLayoutRevision;
        }
    }
    bool valid(uint32_t index,const Scene& scene,const std::vector<uint32_t>& mapping,
               const std::vector<uint32_t>& transparent) {
        if(index>=scene.sourceObjects.size())return false;
        const auto& object=scene.sourceObjects[index];
        const uint64_t end=uint64_t(object.firstTriangle)+object.triangleCount;
        if(!object.triangleCount || end>objectCount_ || end>mappingCount_ ||
           end>transparentMapCount_ || end>opticalCount_)return false;
        auto& entry=entries_[index%capacity];
        if(entry.object==index && entry.first==object.firstTriangle && entry.count==object.triangleCount)
            return true;
        for(uint32_t j=0;j<object.triangleCount;++j) {
            const size_t source=size_t(object.firstTriangle)+j;
            if(scene.obj[source].kind!=Kind::Triangle)return false;
            const uint32_t opaque=mapping[source];
            if(opaque==0xffffffffu) {
                if(transparent[source]>=transparentCount_)return false;
            } else if(uint64_t(opaque)*3u+3u>vertices_)return false;
        }
        entry={index,object.firstTriangle,object.triangleCount};
        return true;
    }
};
} // namespace m3d

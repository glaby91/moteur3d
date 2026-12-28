#pragma once
#include "../m3d_engine.h"
#include <cstddef>
#include <limits>
#include <vector>

namespace m3d {
// Records opaque output offsets while a raster backend tessellates the scene.
// Transparent and instanced primitives do not enter that stream. Generated
// ground remains outside the authored spans and is handled by the old path.
struct ObjectDrawSpan {
    std::uint32_t first=0,count=0;
    V mn{},mx{};
};
class ObjectDrawSpans {
    const std::vector<SourceObject>* objects_=nullptr;
    std::vector<std::size_t> offsets_;
    std::size_t next_=0;
public:
    explicit ObjectDrawSpans(const Scene& scene,bool enabled) {
        if(!enabled || scene.sourceObjects.empty())return;
        std::size_t expected=0;
        for(const auto& o:scene.sourceObjects) {
            if(!o.triangleCount || o.firstTriangle!=expected ||
               o.triangleCount>scene.obj.size()-expected)return;
            expected+=o.triangleCount;
        }
        if(expected!=scene.obj.size())return;
        objects_=&scene.sourceObjects;
        offsets_.resize(objects_->size()+1);
    }
    void before(std::size_t primitive,std::size_t opaqueVertices) {
        if(objects_ && next_<objects_->size() && (*objects_)[next_].firstTriangle==primitive)
            offsets_[next_++]=opaqueVertices;
    }
    std::vector<ObjectDrawSpan> finish(std::size_t opaqueVertices) {
        std::vector<ObjectDrawSpan> spans;
        if(!objects_ || next_!=objects_->size() || opaqueVertices>UINT32_MAX)return spans;
        offsets_.back()=opaqueVertices;
        spans.reserve(objects_->size());
        std::uint64_t previousId=0;
        bool havePrevious=false;
        for(std::size_t i=0;i<objects_->size();++i) {
            const auto first=offsets_[i],end=offsets_[i+1];
            if(end<first || end>UINT32_MAX || (end-first)%3)return {};
            if(end==first)continue;
            const auto& o=(*objects_)[i];
            // Adjacent parts of one authored object share one visibility test.
            if(havePrevious && previousId==o.id && !spans.empty() &&
               std::size_t(spans.back().first)+spans.back().count==first) {
                spans.back().count=std::uint32_t(end-spans.back().first);
            } else {
                spans.push_back({std::uint32_t(first),std::uint32_t(end-first),o.visibilityMin,o.visibilityMax});
            }
            previousId=o.id;havePrevious=true;
        }
        return spans;
    }
};
} // namespace m3d

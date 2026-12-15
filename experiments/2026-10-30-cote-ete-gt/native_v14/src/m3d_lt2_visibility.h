#pragma once
#include "m3d_engine.h"
#include <memory>
#include <mutex>
#include <vector>
#include <utility>
#include <functional>

namespace m3d::lt2 {
struct ChunkBounds { V mn{},mx{}; };
// Exact legacy LumaTrace sphere/frustum predicate. Shared by the worker and
// the original render path so no new culling rule or tolerance is introduced.
template<class Bounds> inline bool visibleBounds(const Bounds& chunk,const Camera& camera){
    const V center=(chunk.mn+chunk.mx)*.5f;
    const float radius=length(chunk.mx-chunk.mn)*.5f + .01f;
    const V q=center-camera.eye;
    const float z=dot(q,camera.f);
    if(z+radius<.08f||z-radius>10000.f)return false;
    const float x=dot(q,camera.r),y=dot(q,camera.u);
    const float h=std::max(.001f,camera.tanHalf);
    const float v=h/std::max(.001f,camera.aspect);
    if(std::abs(x)>z*h+radius*std::sqrt(1.f+h*h))return false;
    if(std::abs(y)>z*v+radius*std::sqrt(1.f+v*v))return false;
    return true;
}
struct Catalogue {
    std::vector<ChunkBounds> opaque,boxes;
};
struct OpticalResult { virtual ~OpticalResult()=default; };
struct OpticalProvider {
    std::function<std::shared_ptr<const OpticalResult>(const Camera&,int,int)> prepare;
};
struct PreparedFrame {
    Camera camera{};
    std::shared_ptr<const Catalogue> catalogue;
    std::vector<uint8_t> opaque,boxes;
    std::shared_ptr<const OpticalResult> optical;
    bool lt25MemoHit=false;
};
inline PreparedFrame prepare(const Camera& camera,std::shared_ptr<const Catalogue> catalogue){
    PreparedFrame frame;frame.camera=camera;frame.catalogue=std::move(catalogue);
    if(frame.catalogue){
        const auto fill=[&](const auto& chunks,auto& mask){
            mask.resize(chunks.size());
            for(size_t i=0;i<chunks.size();++i)mask[i]=uint8_t(visibleBounds(chunks[i],camera));
        };
        fill(frame.catalogue->opaque,frame.opaque);fill(frame.catalogue->boxes,frame.boxes);
    }
    return frame;
}
inline bool sameCamera(const Camera& a,const Camera& b)noexcept{
    const auto same=[](V x,V y){return x.x==y.x&&x.y==y.y&&x.z==y.z;};
    return same(a.eye,b.eye)&&same(a.f,b.f)&&same(a.r,b.r)&&same(a.u,b.u)&&
        a.tanHalf==b.tanHalf&&a.aspect==b.aspect;
}
inline bool usable(const PreparedFrame* frame,const std::shared_ptr<const Catalogue>& actual,
                   const Camera& camera,size_t opaque,size_t boxes)noexcept{
    // Pointer identity is a generation token: the renderer creates a new
    // immutable catalogue after any geometry rebuild, even at equal counts.
    return frame&&actual&&frame->catalogue==actual&&sameCamera(frame->camera,camera)&&
        frame->opaque.size()==opaque&&frame->boxes.size()==boxes;
}
class Exchange {
    mutable std::mutex mutex_;
    std::shared_ptr<const Catalogue> catalogue_;
    std::shared_ptr<const OpticalProvider> optical_;
public:
    void publish(std::shared_ptr<const Catalogue> catalogue){
        std::lock_guard<std::mutex> lock(mutex_);
        catalogue_=std::move(catalogue);
    }
    void publishOptical(std::shared_ptr<const OpticalProvider> optical){
        std::lock_guard<std::mutex> lock(mutex_);optical_=std::move(optical);
    }
    std::shared_ptr<const OpticalProvider> opticalSnapshot()const{
        std::lock_guard<std::mutex> lock(mutex_);return optical_;
    }
    std::shared_ptr<const Catalogue> snapshot()const{
        std::lock_guard<std::mutex> lock(mutex_);return catalogue_;
    }
};
struct FrameContext {
    Exchange* exchange=nullptr;
    const PreparedFrame* candidate=nullptr;
};
#if defined(_WIN32)
// Set only by the existing render worker, for the lifetime of a single call.
// No DirectX objects or scene references cross to the preparation thread.
void setFrameContext(const FrameContext*) noexcept;
#endif
}

#pragma once
#include "m3d_engine.h"
#include <memory>
#include <mutex>
#include <vector>
#include <utility>
#include <functional>
#include <array>
#include <atomic>
#include <cstdio>
#include <cmath>
#include "m3d_zmemory006.h"
#include "../../../../v17/research/zmemory006/working_set.h"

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
    bool lt25MemoHit=false,lt25FastVisibility=false,zMemory006WorkingSet=false;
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
// Exact moving-camera culling: precompute immutable sphere data and camera
// coefficients, but rerun the original comparisons for every actual pose.
class MovingVisibility {
    struct Sphere {V center;float radius;};
    std::weak_ptr<const Catalogue> owner_;
    std::vector<Sphere> opaque_,boxes_;
    static constexpr std::size_t maxBytes=4u*1024u*1024u;
    void reset(){owner_.reset();std::vector<Sphere>().swap(opaque_);std::vector<Sphere>().swap(boxes_);}
public:
    PreparedFrame prepare(const Camera& camera,const std::shared_ptr<const Catalogue>& cat){
        if(!cat||cat->opaque.size()>maxBytes/sizeof(Sphere)||cat->boxes.size()>maxBytes/sizeof(Sphere)-cat->opaque.size()){
            reset();return m3d::lt2::prepare(camera,cat);
        }
        try{
            if(owner_.lock()!=cat){
                reset();
                auto build=[](const auto& chunks,auto& dst){
                    dst.reserve(chunks.size());
                    for(const auto& c:chunks)dst.push_back({(c.mn+c.mx)*.5f,length(c.mx-c.mn)*.5f+.01f});
                };
                build(cat->opaque,opaque_);build(cat->boxes,boxes_);owner_=cat;
            }
            PreparedFrame frame;frame.camera=camera;frame.catalogue=cat;
            const float h=std::max(.001f,camera.tanHalf),v=h/std::max(.001f,camera.aspect);
            const float hs=std::sqrt(1.f+h*h),vs=std::sqrt(1.f+v*v);
            // Experimental screen-local CPU path. Pack records from opaque
            // and box catalogues together; publish masks in original order.
            // No culling from the tile assignment: behind-camera/non-finite
            // projections use a catch-all bin, and every record is evaluated.
            if(m3d::zm006::enabled("CSE_WARP_ZMEMORY006_WORKING_SET")){
                struct Record {Sphere sphere;uint32_t index;uint32_t box;};
                constexpr unsigned cols=16,rows=9;
                std::array<std::vector<Record>,cols*rows+1> bins;
                auto add=[&](const auto& src,uint32_t box){
                    for(uint32_t i=0;i<src.size();++i){
                        const auto& sphere=src[i];const V q=sphere.center-camera.eye;
                        const float z=dot(q,camera.f);
                        unsigned cell=cols*rows;
                        if(z>.08f){
                            const float x=dot(q,camera.r)/(z*h),y=dot(q,camera.u)/(z*v);
                            if(std::isfinite(x)&&std::isfinite(y)){
                                const unsigned a=std::min(cols-1,unsigned((std::clamp(x,-1.f,1.f)+1.f)*.5f*cols));
                                const unsigned b=std::min(rows-1,unsigned((std::clamp(y,-1.f,1.f)+1.f)*.5f*rows));
                                cell=a+b*cols;
                            }
                        }
                        bins[cell].push_back({sphere,i,box});
                    }
                };
                add(opaque_,0);add(boxes_,1);
                frame.opaque.resize(opaque_.size());frame.boxes.resize(boxes_.size());
                namespace ws=warp::zm006;
                std::vector<ws::Resource> resources;std::vector<ws::Job> jobs;
                for(unsigned cell=0;cell<bins.size();++cell){
                    const auto& bin=bins[cell];
                    // Limit each job to 128 records; no job spans an unbounded allocation.
                    for(size_t start=0;start<bin.size();start+=128){
                        const auto count=std::min<size_t>(128,bin.size()-start);
                        const auto id=uint32_t(resources.size());
                        resources.push_back({ws::Kind::bvh,reinterpret_cast<const uint8_t*>(bin.data()+start),count*sizeof(Record),false});
                        const int x=int(cell%cols)*120,y=int(cell/cols)*120;
                        jobs.push_back({{x,y,x+120,y+120},{id},{}});
                    }
                }
                ws::Config config;config.budget=128*1024;config.scratch=4096;
                // The caller can compare locality-only scheduling against a
                // packed arena; do not assume copying every frame is beneficial.
                config.pack=m3d::zm006::enabled("CSE_WARP_ZMEMORY006_COPY");
                ws::Stats stats;
                ws::run(resources,jobs,config,[&](uint32_t,const auto& views,const auto&,auto&)->uint64_t{
                    const auto& view=views.front();
                    for(size_t off=0;off<view.bytes;off+=sizeof(Record)){
                        Record record;std::memcpy(&record,view.data+off,sizeof(record));
                        const auto& s=record.sphere;const V q=s.center-camera.eye;
                        const float z=dot(q,camera.f);
                        bool visible=false;
                        if(!(z+s.radius<.08f||z-s.radius>10000.f)){
                            const float x=dot(q,camera.r),y=dot(q,camera.u);
                            visible=!(std::abs(x)>z*h+s.radius*hs||std::abs(y)>z*v+s.radius*vs);
                        }
                        (record.box?frame.boxes:frame.opaque)[record.index]=uint8_t(visible);
                    }
                    return 0;
                },stats);
                frame.zMemory006WorkingSet=true;
                static std::atomic<bool> reported{false};
                if(!reported.exchange(true))std::fprintf(stderr,"[Z MEMORY 006] CPU visibility working set active: jobs=%zu groups=%zu packed=%d copied=%zu fallback=%zu\n",jobs.size(),stats.groups,int(config.pack),stats.copiedBytes,stats.fallback);
                frame.lt25FastVisibility=true;return frame;
            }
            auto fill=[&](const auto& spheres,auto& mask){
                mask.resize(spheres.size());
                for(std::size_t i=0;i<spheres.size();++i){
                    const auto& s=spheres[i];const V q=s.center-camera.eye;
                    const float z=dot(q,camera.f);
                    if(z+s.radius<.08f||z-s.radius>10000.f){mask[i]=0;continue;}
                    const float x=dot(q,camera.r),y=dot(q,camera.u);
                    mask[i]=uint8_t(!(std::abs(x)>z*h+s.radius*hs||std::abs(y)>z*v+s.radius*vs));
                }
            };
            fill(opaque_,frame.opaque);fill(boxes_,frame.boxes);frame.lt25FastVisibility=true;return frame;
        }catch(...){reset();return m3d::lt2::prepare(camera,cat);}
    }
};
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

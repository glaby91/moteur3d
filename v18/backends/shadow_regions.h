#pragma once
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_zshadow005.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_zshadow006.h"
#include "../../engine/render/function_profile.h"
#include <algorithm>
#include <cmath>
#include <future>
#include <optional>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace cse::warp::v18backends {
// The native shadow builder emits sequential phase events. Bind them to the
// current frame profiler without imposing a dependency on legacy renderers.
class ShadowPhaseProfile {
    std::optional<profile::Scope> scope_;
public:
    m3d::zshadow006::BuildEvents events() {
        return {this,[](void* user,m3d::zshadow006::BuildPhase phase) {
            using P=m3d::zshadow006::BuildPhase;
            using S=profile::Stage;
            S stage=S::ShadowAtlas;
            switch(phase) {
                case P::Ranks: stage=S::ShadowRanks;break;
                case P::Thin: stage=S::ShadowThin;break;
                case P::Atlas: stage=S::ShadowAtlas;break;
                case P::Rays: stage=S::ShadowRays;break;
            }
            static_cast<ShadowPhaseProfile*>(user)->scope_.emplace(stage);
        },[](void* user) {static_cast<ShadowPhaseProfile*>(user)->scope_.reset();}};
    }
};

// Build the same maps as the native full builder, retaining the rank and
// thin-box projection caches for the first subsequent moving frame.
inline m3d::ShadowMap buildShadowWithRanks(const m3d::Scene& scene,m3d::Stats& stats,
        m3d::V light,m3d::zshadow006::DepthRankCache& ranks) {
    using namespace m3d;
    ShadowMap map;
    {profile::Scope t(profile::Stage::ShadowFit);zshadow::fit(map,scene,light);}
    const int width=shadowWidth(map);
    map.d.resize(size_t(width)*map.size);
    {profile::Scope t(profile::Stage::ShadowTraceFine);
        zshadow005::traceRows(scene,map,map.d,width,map.size,2*map.span/map.size,0.f,0.f,stats,true);}
    {profile::Scope t(profile::Stage::ShadowTraceGlobal);zshadow005::buildGlobal(map,scene,stats);}
    {profile::Scope t(profile::Stage::ShadowEdges);
        ShadowPhaseProfile phase;const auto events=phase.events();
        zshadow006::build(map,scene,stats,nullptr,&ranks,&events);}
    return map;
}

// A small all-visible map satisfies the backend texture contract. No scene
// rays, edge construction or global atlas are needed while shadows are off.
inline m3d::ShadowMap unshadowedMap(m3d::V light) {
    m3d::ShadowMap map;
    map.size=5;
    const m3d::Scene empty;
    m3d::zshadow::fit(map,empty,light);
    map.d.assign(size_t(map.size)*map.size,m3d::INF);
    return map;
}

// Re-trace only rays crossing old or new world-space bounds. Projection and
// light must remain unchanged; callers perform a full fit when that is unsafe.
inline bool updateShadowRegions(const m3d::Scene& scene,m3d::ShadowMap& target,
    const std::vector<std::pair<m3d::V,m3d::V>>& dirty,m3d::Stats& stats,
    m3d::zshadow006::DepthRankCache& depthRanks) {
    using namespace m3d;
    const int width=shadowWidth(target),height=target.size;
    if(dirty.empty() || width<5 || height<5 || width>4096 || height>4096 ||
       target.d.size()!=size_t(width)*height || !(target.span>0.f) ||
       !zshadow005::globalReady(target) || scene.root<0 ||
       size_t(scene.root)>=scene.node.size())return false;
    const auto& root=scene.node[size_t(scene.root)];
    const V light=zshadow::direction(target);
    for(unsigned i=0;i<8;++i) {
        const V p=V{i&1?root.mx.x:root.mn.x,i&2?root.mx.y:root.mn.y,
                    i&4?root.mx.z:root.mn.z}-target.base;
        const float x=dot(p,target.right),y=dot(p,target.up);
        const float d=target.dist-dot(p,light);
        if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(d) ||
           std::abs(x-target.globalCenterX)>target.globalPitch*(zshadow005::globalSide*.5f-2.f) ||
           std::abs(y-target.globalCenterY)>target.globalPitch*(zshadow005::globalSide*.5f-2.f) ||
           d>target.depthRange)return false;
    }
    try {
        ShadowMap& next=target;
        // Invalid until all updates are complete and the caller stamps it.
        next.immutableSerial=0;
        // The extra margin covers the four subtexel samples and neighbouring
        // depth comparisons used to select edge cells.
        const auto projectBounds=[&](int w,int h,float pitch,float cx,float cy,const auto& emit) {
            if(!(pitch>0.f)||!std::isfinite(pitch))return false;
            for(const auto& bounds:dirty) {
                float lx=INF,ly=INF,hx=-INF,hy=-INF;
                for(unsigned i=0;i<8;++i) {
                    const V p=V{i&1?bounds.second.x:bounds.first.x,
                                i&2?bounds.second.y:bounds.first.y,
                                i&4?bounds.second.z:bounds.first.z}-next.base;
                    const float x=dot(p,next.right),y=dot(p,next.up);
                    if(!std::isfinite(x)||!std::isfinite(y))return false;
                    lx=std::min(lx,x);hx=std::max(hx,x);ly=std::min(ly,y);hy=std::max(hy,y);
                }
                const float x0=(lx-cx)/pitch+w*.5f-2.5f,x1=(hx-cx)/pitch+w*.5f+1.5f;
                const float y0=(ly-cy)/pitch+h*.5f-2.5f,y1=(hy-cy)/pitch+h*.5f+1.5f;
                if(!std::isfinite(x0)||!std::isfinite(x1)||!std::isfinite(y0)||!std::isfinite(y1))return false;
                if(x1<0||y1<0||x0>=w||y0>=h)continue;
                const int ax=int(std::max(0.f,std::min(float(w-1),std::floor(x0))));
                const int bx=int(std::max(0.f,std::min(float(w-1),std::ceil(x1))));
                const int ay=int(std::max(0.f,std::min(float(h-1),std::floor(y0))));
                const int by=int(std::max(0.f,std::min(float(h-1),std::ceil(y1))));
                emit(ax,ay,bx,by);
            }
            return true;
        };
        const auto markTiles=[&](int w,int h,int tile,float pitch,float cx,float cy,
                                 std::vector<uint8_t>& marked) {
            const int nx=(w+tile-1)/tile,ny=(h+tile-1)/tile;
            marked.assign(size_t(nx)*ny,0);
            return projectBounds(w,h,pitch,cx,cy,[&](int ax,int ay,int bx,int by) {
                for(int y=ay/tile;y<=by/tile;++y)for(int x=ax/tile;x<=bx/tile;++x)
                    marked[size_t(y)*nx+x]=1;
            });
        };
        {
            profile::Scope timing(profile::Stage::ShadowDepth);
            const auto retrace=[&](std::vector<float>& data,int w,int h,float pitch,float cx,float cy) {
                if(data.size()!=size_t(w)*h)return false;
                // Merge padded pixel intervals per row. Tracing whole 16x16
                // tiles wastes rays along narrow moving panels.
                using Span=std::pair<int,int>;
                std::vector<std::vector<Span>> rows(size_t(h),std::vector<Span>{});
                if(!projectBounds(w,h,pitch,cx,cy,[&](int x0,int y0,int x1,int y1) {
                    for(int y=y0;y<=y1;++y)rows[size_t(y)].emplace_back(x0,x1);
                }))return false;
                size_t pixels=0;
                std::vector<int> activeRows;
                for(int y=0;y<h;++y) {
                    auto& row=rows[size_t(y)];
                    if(row.empty())continue;
                    activeRows.push_back(y);
                    std::sort(row.begin(),row.end());
                    size_t end=0;
                    for(const auto span:row) {
                        if(end && span.first<=row[end-1].second+1)
                            row[end-1].second=std::max(row[end-1].second,span.second);
                        else row[end++]=span;
                    }
                    row.resize(end);
                    for(const auto span:row)pixels+=size_t(span.second-span.first+1);
                }
                if(!pixels)return true;
                const auto work=[&](int first,int last) {
                    Stats local{};local.avx2=stats.avx2;
                    for(int row=first;row<last;++row) {
                        const int y=activeRows[size_t(row)];
                        for(const auto span:rows[size_t(y)])
                        for(int x=span.first;x<=span.second;++x) {
                            const float vx=cx+(x+.5f-w*.5f)*pitch;
                            const float vy=cy+(y+.5f-h*.5f)*pitch;
                            Hit hit;
                            closest(scene,Ray{next.base+light*next.dist+next.dualRight*vx+next.dualUp*vy,
                                    light*-1.f},hit,&local,false,-1,true);
                            data[size_t(y)*w+x]=hit.t;
                        }
                    }
                    return local;
                };
                const auto merge=[&](const Stats& a) {
                    stats.tests+=a.tests;stats.aabb+=a.aabb;stats.nodes+=a.nodes;
                    stats.simdTrianglePackets+=a.simdTrianglePackets;
                };
                const unsigned hw=std::thread::hardware_concurrency();
                const unsigned workers=std::min(8u,std::max(1u,hw>2?hw-1:hw));
                const int rowCount=int(activeRows.size());
                if(workers==1||rowCount<2||pixels<8192){merge(work(0,rowCount));return true;}
                const unsigned count=std::min(workers,unsigned(rowCount));
                std::vector<std::future<Stats>> pending;
                std::vector<Stats> done;
                try {
                    for(unsigned k=1;k<count;++k)
                        pending.emplace_back(std::async(std::launch::async,work,int(k*rowCount/count),int((k+1)*rowCount/count)));
                    done.push_back(work(0,int(rowCount/count)));
                    for(auto& f:pending)done.push_back(f.get());
                } catch(const std::system_error&) {
                    for(auto& f:pending)if(f.valid())f.wait();
                    merge(work(0,rowCount));return true;
                }
                for(const auto& a:done)merge(a);
                return true;
            };
            {
                profile::Scope timing(profile::Stage::ShadowTraceFine);
                if(!retrace(next.d,width,height,2.f*next.span/height,0.f,0.f))return false;
            }
            {
                profile::Scope timing(profile::Stage::ShadowTraceGlobal);
                if(!retrace(next.globalDepth,zshadow005::globalSide,zshadow005::globalSide,
                            next.globalPitch,next.globalCenterX,next.globalCenterY))return false;
            }
        }
        {
            profile::Scope timing(profile::Stage::ShadowEdges);
            std::vector<uint8_t> edgeTiles;
            if(!markTiles(width,height,4,2.f*next.span/height,0.f,0.f,edgeTiles))return false;
            ShadowPhaseProfile phase;const auto events=phase.events();
            zshadow006::build(next,scene,stats,&edgeTiles,&depthRanks,&events);
        }
        return true;
    } catch(const std::bad_alloc&) { return false; }
}
} // namespace cse::warp::v18backends

#pragma once
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_zshadow005.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_zshadow004.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace cse::warp::v18backends {
// Re-trace only shadow texels whose rays can cross an old or new object
// bound. Unchanged texels remain valid because the projection is unchanged.
// Rebuild the subtexel edge atlas from the resulting depth map.
inline bool updateShadowRegions(const m3d::Scene& scene,m3d::ShadowMap& target,
    const std::vector<std::pair<m3d::V,m3d::V>>& dirty,m3d::Stats& stats) {
    using namespace m3d;
    const int width=shadowWidth(target),height=target.size;
    if(dirty.empty() || width<5 || height<5 ||
       target.d.size()!=size_t(width)*height || !(target.span>0.f) ||
       !zshadow005::globalReady(target) || scene.root<0 ||
       size_t(scene.root)>=scene.node.size())return false;
    const auto& root=scene.node[size_t(scene.root)];
    const V light=zshadow::direction(target);
    // A changed global footprint or depth range needs a complete fit.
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
        const auto retrace=[&](std::vector<float>& data,int w,int h,float pitch,float cx,float cy) {
            if(!(pitch>0.f)||data.size()!=size_t(w)*h)return false;
            constexpr int tile=16;
            const int nx=(w+tile-1)/tile,ny=(h+tile-1)/tile;
            std::vector<unsigned char> marked(size_t(nx)*ny,0);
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
                const float x0=(lx-cx)/pitch+w*.5f-.5f-1.f,x1=(hx-cx)/pitch+w*.5f-.5f+1.f;
                const float y0=(ly-cy)/pitch+h*.5f-.5f-1.f,y1=(hy-cy)/pitch+h*.5f-.5f+1.f;
                if(!std::isfinite(x0)||!std::isfinite(x1)||!std::isfinite(y0)||!std::isfinite(y1))return false;
                if(x1<0||y1<0||x0>=w||y0>=h)continue;
                const int ax=int(std::max(0.f,std::min(float(w-1),std::floor(x0))))/tile;
                const int bx=int(std::max(0.f,std::min(float(w-1),std::ceil(x1))))/tile;
                const int ay=int(std::max(0.f,std::min(float(h-1),std::floor(y0))))/tile;
                const int by=int(std::max(0.f,std::min(float(h-1),std::ceil(y1))))/tile;
                for(int y=ay;y<=by;++y)for(int x=ax;x<=bx;++x)marked[size_t(y)*nx+x]=1;
            }
            for(int ty=0;ty<ny;++ty)for(int tx=0;tx<nx;++tx) {
                if(!marked[size_t(ty)*nx+tx])continue;
                for(int y=ty*tile;y<std::min(h,(ty+1)*tile);++y)
                    for(int x=tx*tile;x<std::min(w,(tx+1)*tile);++x) {
                        const float vx=cx+(x+.5f-w*.5f)*pitch;
                        const float vy=cy+(y+.5f-h*.5f)*pitch;
                        Hit hit;
                        closest(scene,Ray{next.base+light*next.dist+next.dualRight*vx+next.dualUp*vy,
                                light*-1.f},hit,&stats,false,-1,true);
                        data[size_t(y)*w+x]=hit.t;
                    }
            }
            return true;
        };
        if(!retrace(next.d,width,height,2.f*next.span/height,0.f,0.f) ||
           !retrace(next.globalDepth,zshadow005::globalSide,zshadow005::globalSide,
                    next.globalPitch,next.globalCenterX,next.globalCenterY))return false;
        next.edgeAtlas.clear();next.edgeAtlasHeight=next.edgeRefined=next.edgeRequested=0;
        zshadow004::build(next,scene,stats);
        stampImmutableShadow(next);
        return true;
    } catch(const std::bad_alloc&) { return false; }
}
} // namespace cse::warp::v18backends

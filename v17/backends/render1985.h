#pragma once
// 1985 Render: portable software scanline backend for actual WARP geometry.
// DDA prototype is unsuitable for arbitrary overlapping floors/ceilings.
// Perspective-correct UV in blocks; no rays, shadow construction or PBR.
#include "../moteur3d_v17_render.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <vector>
namespace cse::v17render::retro1985 {
struct Vertex {float x,y,z,u,v;};
struct Screen {float x,y,q,u,v;};
inline Vertex mix(Vertex a,Vertex b,float t){return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t,a.u+(b.u-a.u)*t,a.v+(b.v-a.v)*t};}
inline Screen mix(Screen a,Screen b,float t){return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.q+(b.q-a.q)*t,a.u+(b.u-a.u)*t,a.v+(b.v-a.v)*t};}
inline BackendResult render(const Request& req,const m3d::Camera& cam){
    BackendResult out;
    const auto start=std::chrono::steady_clock::now();
    const int w=req.width,h=req.height;
    if(w<=0||h<=0||w>8192||h>8192||!req.scene||!req.serial||
       !std::isfinite(cam.tanHalf)||cam.tanHalf<=0||!std::isfinite(cam.aspect)||cam.aspect<=0){
        out.reason=L"1985 Render: invalid camera or dimensions";return out;
    }
    const auto& scene=req.scene->renderScene;
    const float fx=w*.5f/(cam.tanHalf*cam.aspect),fy=h*.5f/cam.tanHalf;
    if(!std::isfinite(fx)||!std::isfinite(fy)){out.reason=L"1985 Render: invalid projection";return out;}
    const size_t count=size_t(w)*h;
    out.pixels.assign(count,0xff738ba3u);
    static thread_local std::vector<float> depth;
    depth.assign(count,0.f);
    auto vertex=[&](m3d::V p,m3d::V uv){const auto d=p-cam.eye;return Vertex{m3d::dot(d,cam.r),m3d::dot(d,cam.u),m3d::dot(d,cam.f),uv.x,uv.y};};
    auto project=[&](Vertex a){const float q=1.f/a.z;return Screen{w*.5f+fx*a.x*q,h*.5f-fy*a.y*q,q,a.u*q,a.v*q};};
    auto sample=[](const m3d::ColorLevel* tex,float u,float v){
        if(!tex||!std::isfinite(u)||!std::isfinite(v))return 0xff888888u;
        u-=std::floor(u);v-=std::floor(v);
        const auto x=std::min(tex->size-1,uint32_t(u*tex->size));
        const auto y=std::min(tex->size-1,uint32_t(v*tex->size));
        return 0xff000000u|tex->p[size_t(y)*tex->size+x];
    };
    constexpr float nearZ=.05f;
    size_t index=0;
    for(const auto& o:scene.obj){
        if((index++&1023u)==0&&req.serial->load(std::memory_order_relaxed)!=req.generation){out.cancelled=true;return out;}
        if(o.kind!=m3d::Kind::Triangle)continue;
        // Transparent surfaces are omitted in this initial opaque backend.
        const m3d::ColorLevel* tex=nullptr;
        if(size_t(o.mat)<scene.mat.size()){
            const auto& mat=scene.mat[o.mat];
            if(mat.transmissionPercent>=50)continue;
            for(const auto& level:mat.colorMip){
                if(level.size&&level.p.size()==size_t(level.size)*level.size){tex=&level;if(level.size<=256)break;}
            }
        }
        const std::array<Vertex,3> src{{vertex(o.a,o.uv0),vertex(o.b,o.uv1),vertex(o.c,o.uv2)}};
        bool valid=true;for(const auto& a:src)valid=valid&&std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z)&&std::isfinite(a.u)&&std::isfinite(a.v);
        if(!valid)continue;
        std::array<Vertex,4> clipped{};int n=0;
        for(int i=0;i<3;++i){const auto a=src[i],b=src[(i+1)%3];const bool ai=a.z>=nearZ,bi=b.z>=nearZ;
            if(ai)clipped[n++]=a;
            if(ai!=bi){auto p=mix(a,b,(nearZ-a.z)/(b.z-a.z));p.z=nearZ;clipped[n++]=p;}
        }
        if(n<3)continue;
        std::array<Screen,4> p{};for(int i=0;i<n;++i)p[i]=project(clipped[i]);
        float ymin=p[0].y,ymax=p[0].y;valid=true;
        for(int i=0;i<n;++i){valid=valid&&std::isfinite(p[i].x)&&std::isfinite(p[i].y);ymin=std::min(ymin,p[i].y);ymax=std::max(ymax,p[i].y);}
        if(!valid||ymax<=0||ymin>=h)continue;
        const int first=int(std::ceil(std::clamp(ymin-.5f,0.f,float(h)))),last=int(std::ceil(std::clamp(ymax-.5f,0.f,float(h))));
        ++out.stats.tests;
        for(int y=first;y<last;++y){
            if((y&63)==0&&req.serial->load(std::memory_order_relaxed)!=req.generation){out.cancelled=true;return out;}
            const float sy=y+.5f;std::array<Screen,4> hits{};int k=0;
            for(int i=0;i<n;++i){auto a=p[i],b=p[(i+1)%n];if(a.y>b.y)std::swap(a,b);if(sy>=a.y&&sy<b.y)hits[k++]=mix(a,b,(sy-a.y)/(b.y-a.y));}
            if(k<2)continue;
            auto l=hits[0],r=hits[0];for(int i=1;i<k;++i){if(hits[i].x<l.x)l=hits[i];if(hits[i].x>r.x)r=hits[i];}
            if(r.x<=l.x||r.x<=0||l.x>=w)continue;
            const int x0=int(std::ceil(std::clamp(l.x-.5f,0.f,float(w)))),x1=int(std::ceil(std::clamp(r.x-.5f,0.f,float(w))));
            const float inv=1.f/(r.x-l.x),dq=(r.q-l.q)*inv,du=(r.u-l.u)*inv,dv=(r.v-l.v)*inv;
            const size_t row=size_t(y)*w;
            for(int x=x0;x<x1;){
                const int block=std::min(8,x1-x);const float offset=x+.5f-l.x;
                float q=l.q+offset*dq;const float uq=l.u+offset*du,vq=l.v+offset*dv;
                const float endq=q+float(block-1)*dq;
                if(q<=0||endq<=0||!std::isfinite(q)||!std::isfinite(endq)){x+=block;continue;}
                float u=uq/q,v=vq/q;
                const float us=block>1?((uq+(block-1)*du)/endq-u)/(block-1):0.f;
                const float vs=block>1?((vq+(block-1)*dv)/endq-v)/(block-1):0.f;
                for(int j=0;j<block;++j,++x,q+=dq,u+=us,v+=vs){const size_t at=row+x;if(q>depth[at]){depth[at]=q;out.pixels[at]=sample(tex,u,v);++out.stats.texels;}}
            }
        }
    }
    out.stats.ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    out.milliseconds=out.stats.ms;out.ok=true;out.renderer=QStringLiteral("1985 Render 003 — CPU scanline expérimental");return out;
}
}

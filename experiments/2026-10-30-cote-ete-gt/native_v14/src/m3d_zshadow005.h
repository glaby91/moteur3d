#pragma once
#include "m3d_zshadow.h"
#include "m3d_zshadow_depth.h"
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <future>
#include <thread>
namespace m3d::zshadow005 {
inline constexpr int globalSide=512;
// The upper bit in the GPU side field selects the optional global filter.
// The texture size stays unchanged. All readers mask off the flag.
inline constexpr unsigned globalSharpFlag=1024u;
inline bool sharpGlobalEnabled(){
 static const bool enabled=[](){const char* v=std::getenv("CSE_WARP_SHADOW_SHARP_GLOBAL_052");
  return !(v&&std::strcmp(v,"0")==0);}();
 return enabled;
}
inline float shaderGlobalSide(){return float(unsigned(globalSide)|(sharpGlobalEnabled()?globalSharpFlag:0u));}
inline float filterGlobalVisibility(float v,bool sharp){
 v=clampf(v,0.f,1.f);
 if(!sharp)return v;
 const float t=clampf((v-.22f)/.56f,0.f,1.f);
 return t*t*(3.f-2.f*t);
}
inline bool globalReady(const ShadowMap& m){
    return m.globalPitch>0.f && std::isfinite(m.globalPitch) && m.globalDepth.size()==size_t(globalSide)*globalSide;
}
inline int packedHeight(const ShadowMap& m){
    const int w=shadowWidth(m);
    return m.size+(globalReady(m)&&w>0?(globalSide*globalSide+w-1)/w:0);
}
inline bool prefer16(const ShadowMap& m){
    const char* mode=std::getenv("M3D_ZSHADOW_DEPTH_BITS");
    return !(mode&&std::strcmp(mode,"32")==0)&&m.depthRange>0.f&&std::isfinite(m.depthRange)&&m.depthRange<=655.34f;
}
inline uint16_t quantize(float z,float range){
    if(!std::isfinite(z))return UINT16_MAX;
    return uint16_t(std::min(65534.f,std::max(0.f,std::floor(z/range*65535.f+.5f))));
}
struct Upload {
    std::vector<uint16_t> compact;std::vector<float> full;
    const void* data(const ShadowMap& m) const{
        return !compact.empty()?static_cast<const void*>(compact.data()):
            !full.empty()?static_cast<const void*>(full.data()):static_cast<const void*>(m.d.data());
    }
};
inline Upload packDepth(const ShadowMap& m,bool compact){
    Upload out;const size_t count=size_t(shadowWidth(m))*packedHeight(m);
    if(compact){
        out.compact.assign(count,UINT16_MAX);size_t i=0;
        for(float v:m.d)out.compact[i++]=quantize(v,m.depthRange);
        if(globalReady(m))for(float v:m.globalDepth)out.compact[i++]=quantize(v,m.depthRange);
    }else if(globalReady(m)){
        out.full.assign(count,INF);
        std::copy(m.d.begin(),m.d.end(),out.full.begin());
        std::copy(m.globalDepth.begin(),m.globalDepth.end(),out.full.begin()+m.d.size());
    }
    return out;
}
inline void traceRows(const Scene& s,const ShadowMap& m,std::vector<float>& data,
                      int w,int h,float pitch,float centerX,float centerY,Stats& st,bool legacyGrid=false,unsigned workerLimit=0){
    const V L=zshadow::direction(m),origin=m.base+L*m.dist,rayDirection=L*-1.f;
    const bool avx=st.avx2;
    const auto work=[&](int first,int last){
        Stats local{};local.avx2=avx;
        for(int y=first;y<last;++y){
            const float vy=legacyGrid?((y+.5f)/h-.5f)*2*m.span:centerY+(y+.5f-h*.5f)*pitch;
            for(int x=0;x<w;++x){
                const float vx=centerX+(x+.5f-w*.5f)*pitch;
                data[size_t(y)*w+x]=closestShadowDepth(s,
                    Ray{origin+m.dualRight*vx+m.dualUp*vy,rayDirection},&local);
            }
        }
        return local;
    };
    const auto merge=[&](const Stats& a){st.tests+=a.tests;st.aabb+=a.aabb;st.nodes+=a.nodes;st.simdTrianglePackets+=a.simdTrianglePackets;};
    const unsigned hw=std::thread::hardware_concurrency();
    const unsigned workers=std::min<unsigned>(workerLimit?workerLimit:8u,std::max(1u,hw>2?hw-1:hw));
    if(workers==1||h<64){merge(work(0,h));return;}
    std::vector<std::future<Stats>> pending;std::vector<Stats> done;
    try{
        for(unsigned k=1;k<workers;++k)pending.emplace_back(std::async(std::launch::async,work,int(k*h/workers),int((k+1)*h/workers)));
        done.push_back(work(0,int(h/workers)));
        for(auto& f:pending)done.push_back(f.get());
    }catch(const std::system_error&){
        for(auto& f:pending)if(f.valid())f.wait();
        merge(work(0,h));return;
    }
    for(const auto& a:done)merge(a);
}
inline void buildGlobal(ShadowMap& m,const Scene& s,Stats& st,unsigned workerLimit=0){
    // Diagnostic only. With no global map, shadows end at the fine-map border.
    // This isolates the coarse map's contribution in DX11 and Vulkan alike.
    const char* fineOnly=std::getenv("CSE_WARP_SHADOW_FINE_ONLY_052");
    const char* diagnostics=std::getenv("CSE_WARP_SHADOW_DIAGNOSTICS_052");
    const bool report=diagnostics&&std::strcmp(diagnostics,"1")==0;
    if(fineOnly&&std::strcmp(fineOnly,"1")==0){
        m.globalDepth.clear();m.globalPitch=0.f;m.depthRange=0.f;
        if(report)std::fprintf(stderr,"WARP_052_SHADOW_MAP fine_pitch=%.6f global=disabled\n",2.f*m.span/m.size);
        return;
    }
    if(s.root<0||size_t(s.root)>=s.node.size())return;
    const Node& n=s.node[s.root];const V L=zshadow::direction(m);
    float minX=INF,minY=INF,maxX=-INF,maxY=-INF,maxZ=0.f;
    for(unsigned k=0;k<8;++k){
        const V p=V{k&1?n.mx.x:n.mn.x,k&2?n.mx.y:n.mn.y,k&4?n.mx.z:n.mn.z}-m.base;
        const float x=dot(p,m.right),y=dot(p,m.up),d=m.dist-dot(p,L);
        if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(d))return;
        minX=std::min(minX,x);maxX=std::max(maxX,x);minY=std::min(minY,y);maxY=std::max(maxY,y);maxZ=std::max(maxZ,d);
    }
    const float pitch=std::max(2.f*m.span/m.size,std::max(maxX-minX,maxY-minY)/float(globalSide-8));
    if(!std::isfinite(pitch)||!(pitch>0.f))return;
    m.globalCenterX=minX*.5f+maxX*.5f;m.globalCenterY=minY*.5f+maxY*.5f;
    m.globalPitch=pitch;m.depthRange=maxZ+2.f;
    if(report)std::fprintf(stderr,"WARP_052_SHADOW_MAP fine_pitch=%.6f global_pitch=%.6f ratio=%.3f depth_range=%.3f\n",
        2.f*m.span/m.size,pitch,pitch/(2.f*m.span/m.size),m.depthRange);
    m.globalDepth.resize(size_t(globalSide)*globalSide);
    traceRows(s,m,m.globalDepth,globalSide,globalSide,pitch,m.globalCenterX,m.globalCenterY,st,false,workerLimit);
}
inline float fineWeight(const ShadowMap& m,float x,float y){
    const float e=std::min({x,y,float(shadowWidth(m)-1)-x,float(m.size-1)-y});
    return clampf((e-2.f)/8.f,0.f,1.f);
}
inline float globalVisibility(const ShadowMap& m,V q,float receiver,float rx,float ry,float bias,Stats* st){
    if(!globalReady(m))return 1.f;
    const float x=(dot(q,m.right)-m.globalCenterX)/m.globalPitch+globalSide*.5f-.5f;
    const float y=(dot(q,m.up)-m.globalCenterY)/m.globalPitch+globalSide*.5f-.5f;
    if(!std::isfinite(x)||!std::isfinite(y)||x<0||y<0||x>=globalSide-1||y>=globalSide-1)return 1.f;
    const int ix=int(std::floor(x)),iy=int(std::floor(y));const float fx=x-ix,fy=y-iy;
    const float ratio=m.globalPitch/(2.f*m.span/m.size);float visible=0.f;
    for(int j=0;j<2;++j)for(int i=0;i<2;++i){
        const float w=(i?fx:1.f-fx)*(j?fy:1.f-fy);
        if(st)++st->depthReads;
        visible+=w*(receiver+ratio*(rx*(i-fx)+ry*(j-fy))<=m.globalDepth[size_t(iy+j)*globalSide+ix+i]+bias?1.f:0.f);
    }
    return .16f+.84f*filterGlobalVisibility(visible,sharpGlobalEnabled());
}
} // namespace m3d::zshadow005

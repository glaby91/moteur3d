#pragma once
#include "m3d_lumatrace2_policy.h"

namespace m3d::lumatrace2 {
// LT2.010 A: scheduling only; never used as an occlusion verdict.
struct ScreenView {
    V eye{},forward{},right{},up{};
    float tanHalf=0.f,aspect=0.f,sunElevation=0.f;
    int width=0,height=0;
};
inline bool validScreen(const ScreenView& v){
    return finitePosition(v.eye)&&finitePosition(v.forward)&&finitePosition(v.right)&&finitePosition(v.up)&&
        std::isfinite(v.tanHalf)&&v.tanHalf>.001f&&v.tanHalf<100.f&&
        std::isfinite(v.aspect)&&v.aspect>.001f&&v.aspect<100.f&&
        std::isfinite(v.sunElevation)&&v.width>0&&v.height>0&&v.width<=16384&&v.height<=16384&&
        std::abs(dot(v.forward,v.forward)-1.f)<.01f&&std::abs(dot(v.right,v.right)-1.f)<.01f&&
        std::abs(dot(v.up,v.up)-1.f)<.01f&&std::abs(dot(v.forward,v.right))<.01f&&
        std::abs(dot(v.forward,v.up))<.01f&&std::abs(dot(v.right,v.up))<.01f;
}
inline unsigned skyBand(float sun){return sun<-.06f?0u:(sun<.18f?1u:2u);}
inline bool screenChanged(const ScreenView& a,const ScreenView& b){
    return distance2(a.eye,b.eye)>=.0625f||distance2(a.forward,b.forward)>=.0003f||
        distance2(a.right,b.right)>=.0003f||distance2(a.up,b.up)>=.0003f||
        std::abs(a.tanHalf-b.tanHalf)>=.002f||std::abs(a.aspect-b.aspect)>=.002f||
        a.width!=b.width||a.height!=b.height||skyBand(a.sunElevation)!=skyBand(b.sunElevation);
}
// Pixel coverage of a clipped conservative sphere rectangle. Near-plane
// crossings deliberately overestimate; no missed receiver is culled.
inline float projectedPixels(const Candidate& c,const ScreenView& v){
    const V delta=c.center-v.eye;
    const float z=dot(delta,v.forward),x=dot(delta,v.right),y=dot(delta,v.up),r=c.screenRadius;
    if(!std::isfinite(z)||!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(r)||r<0.f)return -1.f;
    if(z+r<.08f)return 0.f;
    if(z-r<=.08f)return float(v.width)*float(v.height);
    const float sx=v.tanHalf*v.aspect,sy=v.tanHalf;
    const float nx=x/z/sx,ny=y/z/sy;
    const float rx=r*(1.f+std::abs(x/z))/(z-r)/sx,ry=r*(1.f+std::abs(y/z))/(z-r)/sy;
    if(!std::isfinite(nx)||!std::isfinite(ny)||!std::isfinite(rx)||!std::isfinite(ry))return -1.f;
    const float w=std::max(0.f,std::min(1.f,nx+rx)-std::max(-1.f,nx-rx));
    const float h=std::max(0.f,std::min(1.f,ny+ry)-std::max(-1.f,ny-ry));
    return w*h*.25f*float(v.width)*float(v.height);
}
inline uint8_t screenPriority(const Candidate& c,const ScreenView& v){
    const float px=projectedPixels(c,v);
    if(px<0.f)return 5u; // conservative on invalid geometry
    if(px==0.f)return 1u; // defer, never delete
    unsigned rank=px<64.f?2u:(px<512.f?3u:(px<4096.f?4u:5u));
    if(skyBand(v.sunElevation)<2u&&c.lightHint>.15f)rank=std::min(5u,rank+1u);
    return uint8_t(rank);
}
inline uint32_t screenWorkBudget(uint32_t limit,const ScreenView& v){
    const unsigned band=skyBand(v.sunElevation);
    // Upper bound on optional corner evaluations only; never a GPU-time claim.
    return std::max(64u,band==2u?limit/2u:(band==1u?(limit*3u)/4u:limit));
}
} // namespace m3d::lumatrace2

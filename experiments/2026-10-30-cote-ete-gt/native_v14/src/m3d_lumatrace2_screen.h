#pragma once
#include "m3d_lumatrace2_limits.h"
#include <limits>

namespace m3d::lumatrace2 {
// LT2.010 A2: screen scheduling only; never a definitive occlusion verdict.
struct ScreenView {
    V eye{},forward{},right{},up{};
    float tanHalf=0.f,aspect=0.f,sunElevation=0.f;
    int width=0,height=0;
};
inline bool validScreen(const ScreenView& v){
    return safePosition(v.eye)&&finitePosition(v.forward)&&finitePosition(v.right)&&finitePosition(v.up)&&
        std::isfinite(v.tanHalf)&&v.tanHalf>.001f&&v.tanHalf<100.f&&
        std::isfinite(v.aspect)&&v.aspect>.001f&&v.aspect<100.f&&
        std::isfinite(v.sunElevation)&&std::abs(v.sunElevation)<=1.001f&&
        v.width>0&&v.height>0&&v.width<=16384&&v.height<=16384&&
        std::abs(dot(v.forward,v.forward)-1.f)<.01f&&std::abs(dot(v.right,v.right)-1.f)<.01f&&
        std::abs(dot(v.up,v.up)-1.f)<.01f&&std::abs(dot(v.forward,v.right))<.01f&&
        std::abs(dot(v.forward,v.up))<.01f&&std::abs(dot(v.right,v.up))<.01f;
}
inline unsigned skyBand(float sun){return sun<-.06f?0u:(sun<.18f?1u:2u);}
inline unsigned stableSkyBand(float sun,unsigned previous){
    if(previous>2u)return skyBand(sun);
    if(previous==0u)return sun>=.20f?2u:(sun>=-.04f?1u:0u);
    if(previous==2u)return sun<-.08f?0u:(sun<.16f?1u:2u);
    return sun<-.08f?0u:(sun>=.20f?2u:1u);
}
inline bool screenChanged(const ScreenView& a,const ScreenView& b){
    return distance2(a.eye,b.eye)>=.0625f||distance2(a.forward,b.forward)>=.0003f||
        distance2(a.right,b.right)>=.0003f||distance2(a.up,b.up)>=.0003f||
        std::abs(a.tanHalf-b.tanHalf)>=.002f||std::abs(a.aspect-b.aspect)>=.002f||
        a.width!=b.width||a.height!=b.height;
}
inline double screenNorm(V v){
    return std::sqrt(double(v.x)*v.x+double(v.y)*v.y+double(v.z)*v.z);
}
inline void setScreenBounds(Candidate& c,const Obj& o){
    c.center=(o.a+o.b+o.c)*(1.f/3.f);
    const auto radius=[&](V p){
        const double x=double(p.x)-c.center.x,y=double(p.y)-c.center.y,z=double(p.z)-c.center.z;
        return std::sqrt(x*x+y*y+z*z);
    };
    // Round outward after double computation; invalid geometry is ranked conservatively.
    c.screenRadius=std::nextafter(float(std::max({radius(o.a),radius(o.b),radius(o.c)})),
        std::numeric_limits<float>::infinity());
}
// Conservative interval projection of a triangle's enclosing sphere.
// The actual camera basis can be slightly non-unit. Its norms bound each
// coordinate independently. Use double before subtraction and dot products.
struct ScreenProjection {
    V eye{},forward{},right{},up{};
    double sx=0.,sy=0.,scaleX=0.,scaleY=0.,scaleZ=0.,pixels=0.;
    unsigned band=3u;
};
inline ScreenProjection makeScreenProjection(const ScreenView& v,unsigned band){
    return {v.eye,v.forward,v.right,v.up,double(v.tanHalf)*v.aspect,double(v.tanHalf),
        screenNorm(v.right),screenNorm(v.up),screenNorm(v.forward),
        double(v.width)*v.height,band};
}
inline double projectedPixels(const Candidate& c,const ScreenProjection& v){
    const double dx=double(c.center.x)-v.eye.x,dy=double(c.center.y)-v.eye.y,dz=double(c.center.z)-v.eye.z;
    const auto project=[&](V a){return dx*a.x+dy*a.y+dz*a.z;};
    const double z=project(v.forward),x=project(v.right),y=project(v.up),r=c.screenRadius;
    if(!std::isfinite(z)||!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(r)||r<0.)return -1.;
    // Small outward allowance covers boundary arithmetic without shrinking the interval.
    const double eps=1.e-9*(1.+std::abs(x)+std::abs(y)+std::abs(z)+r);
    const double rx=r*v.scaleX+eps,ry=r*v.scaleY+eps,rz=r*v.scaleZ+eps;
    const double lo=z-rz,hi=z+rz;
    if(hi<.08)return 0.;
    // Safe side rejection even for near-plane crossings.
    if(std::abs(x)-rx>v.sx*hi||std::abs(y)-ry>v.sy*hi)return 0.;
    if(lo<=.08)return v.pixels;
    const auto extent=[&](double p,double pr,double s){
        const double a=(p-pr)/(p-pr<0.?lo:hi)/s;
        const double b=(p+pr)/(p+pr>0.?lo:hi)/s;
        return std::max(0.,std::min(1.,b)-std::max(-1.,a));
    };
    return std::min(v.pixels,extent(x,rx,v.sx)*extent(y,ry,v.sy)*.25*v.pixels);
}
inline uint8_t screenPriority(const Candidate& c,const ScreenProjection& v){
    const double px=projectedPixels(c,v);
    if(px<0.)return 5u;
    if(px==0.)return 1u;
    unsigned rank=px<64.?2u:(px<512.?3u:(px<4096.?4u:5u));
    if(v.band<2u&&c.lightHint>.15f)rank=std::min(5u,rank+1u);
    return uint8_t(rank);
}
inline uint32_t screenWorkBudget(uint32_t limit,unsigned band){
    limit=std::clamp(limit,64u,budget); // defend before arithmetic, even outside Plan
    return std::max(64u,band==2u?limit/2u:(band==1u?(limit*3u)/4u:limit));
}
} // namespace m3d::lumatrace2

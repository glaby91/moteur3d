#pragma once

#include "../../engine/render/render_request.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace cse::warp::viewer::motion {
using Vec = scene::Vec3;
inline Vec add(Vec a, Vec b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline Vec sub(Vec a, Vec b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
inline Vec scale(Vec a, double s) { return {a.x*s,a.y*s,a.z*s}; }
inline double dot(Vec a, Vec b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline double length(Vec a) { return std::sqrt(dot(a,a)); }
inline Vec unit(Vec a) { const double n=length(a); return n>1.e-9 ? scale(a,1./n) : Vec{}; }
inline Vec cross(Vec a, Vec b) {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
inline Vec mix(Vec a, Vec b, double t) { return add(scale(a,1.-t),scale(b,t)); }
// One smooth outward and return trip. Wall time determines camera position.
inline double phase(double seconds, double duration) {
    const double t=std::clamp(seconds/duration,0.,1.);
    return .5-.5*std::cos(6.2831853071795864769*t);
}
inline render::CameraView horizontal(render::CameraView camera,double aspect) {
    if(camera.fieldOfViewAxis==render::FieldOfViewAxis::Vertical && aspect>0.) {
        constexpr double radians=3.1415926535897932385/180.;
        camera.fieldOfViewDegrees=2.*std::atan(std::tan(camera.fieldOfViewDegrees*radians*.5)*aspect)/radians;
        camera.fieldOfViewAxis=render::FieldOfViewAxis::Horizontal;
    }
    return camera;
}
inline bool valid(const render::CameraView& a, const render::CameraView& b) {
    return a.fieldOfViewAxis==b.fieldOfViewAxis &&
        length(sub(a.target,a.position))>1.e-6 && length(sub(b.target,b.position))>1.e-6 &&
        length(a.up)>1.e-6 && length(b.up)>1.e-6;
}
inline Vec direction(Vec a, Vec b, double t) {
    a=unit(a); b=unit(b);
    const double d=std::clamp(dot(a,b),-1.,1.);
    if(d>.9995) return unit(mix(a,b,t));
    if(d<-.9995) {
        const Vec axis=unit(cross(a,std::abs(a.y)<.9 ? Vec{0,1,0} : Vec{1,0,0}));
        return add(scale(a,std::cos(3.1415926535897932385*t)),scale(axis,std::sin(3.1415926535897932385*t)));
    }
    const double angle=std::acos(d), s=std::sin(angle);
    return add(scale(a,std::sin((1.-t)*angle)/s),scale(b,std::sin(t*angle)/s));
}
inline render::CameraView cameraAt(const render::CameraView& a,const render::CameraView& b,double t) {
    if(t<=0.) return a;
    if(t>=1.) return b;
    auto c=a;
    c.position=mix(a.position,b.position,t);
    const auto av=sub(a.target,a.position), bv=sub(b.target,b.position);
    const auto forward=direction(av,bv,t);
    c.target=add(c.position,scale(forward,length(av)*(1.-t)+length(bv)*t));
    Vec up=mix(a.up,b.up,t);
    up=sub(up,scale(forward,dot(up,forward)));
    if(length(up)<1.e-6) {
        const Vec fallback=std::abs(forward.y)<.9 ? Vec{0,1,0} : Vec{1,0,0};
        up=sub(fallback,scale(forward,dot(fallback,forward)));
    }
    c.up=unit(up);
    c.fieldOfViewDegrees=a.fieldOfViewDegrees*(1.-t)+b.fieldOfViewDegrees*t;
    c.nearPlane=a.nearPlane*(1.-t)+b.nearPlane*t;
    c.farPlane=a.farPlane*(1.-t)+b.farPlane*t;
    return c;
}
inline std::uint64_t tickAt(double seconds) {
    return static_cast<std::uint64_t>(std::max(0.,std::floor(seconds*60.)));
}
struct TickBatch { std::uint64_t first, end, dropped; };
// Up to twenty seconds of fixed-step simulation can be recovered after a
// slow frame. Longer stalls are still bounded and reported as dropped ticks.
inline constexpr std::uint64_t maxCatchupTicks=1200;
inline TickBatch ticks(std::uint64_t previous,std::uint64_t target,std::uint64_t limit=maxCatchupTicks) {
    target=std::max(previous,target);
    const auto count=std::min(target-previous,limit);
    return {target-count,target,target-count-previous};
}
} // namespace cse::warp::viewer::motion

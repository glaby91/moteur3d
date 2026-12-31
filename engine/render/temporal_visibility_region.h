#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
namespace cse::warp::temporal::region {
// Experimental V17 visibility region. IEEE float, round-to-nearest, no fast-math or contraction.
// An adapter must verify numerical conservatism before enabling this in a renderer.
struct Vec { float x,y,z; };
struct Sphere { Vec center; float radius; };
struct Camera { Vec eye,f,r,u; float h,v; };
struct Interval { float lo,hi; };
inline Interval point(float a){return {a,a};}
inline Interval add(Interval a,Interval b){return {a.lo+b.lo,a.hi+b.hi};}
inline Interval sub(Interval a,Interval b){return {a.lo-b.hi,a.hi-b.lo};}
inline Interval mul(Interval a,float b){return b>=0?Interval{a.lo*b,a.hi*b}:Interval{a.hi*b,a.lo*b};}
inline Interval absval(Interval a){return {a.lo<=0&&a.hi>=0?0.f:std::min(std::abs(a.lo),std::abs(a.hi)),std::max(std::abs(a.lo),std::abs(a.hi))};}
inline bool finite(Interval a){return std::isfinite(a.lo)&&std::isfinite(a.hi)&&a.lo<=a.hi;}
inline bool eq(Vec a,Vec b){return a.x==b.x&&a.y==b.y&&a.z==b.z;}
inline float dot(Vec a,Vec b){return (a.x*b.x+a.y*b.y)+a.z*b.z;}
inline Interval dot(const std::array<Interval,3>& a,Vec b){return add(add(mul(a[0],b.x),mul(a[1],b.y)),mul(a[2],b.z));}
inline bool visible(Sphere s,Camera c){
    const Vec q{s.center.x-c.eye.x,s.center.y-c.eye.y,s.center.z-c.eye.z};
    const float z=dot(q,c.f);
    if(z+s.radius<.08f||z-s.radius>10000.f)return false;
    if(std::abs(dot(q,c.r))>z*c.h+s.radius*std::sqrt(1.f+c.h*c.h))return false;
    if(std::abs(dot(q,c.u))>z*c.v+s.radius*std::sqrt(1.f+c.v*c.v))return false;
    return true;
}
struct Region {
    Camera anchor;
    std::array<Interval,3> eye;
    static Region around(Camera c,float span){return {c,{{{c.eye.x-span,c.eye.x+span},{c.eye.y-span,c.eye.y+span},{c.eye.z-span,c.eye.z+span}}}};}
    bool contains(Camera c)const{
        const auto in=[](float x,Interval a){return finite(a)&&x>=a.lo&&x<=a.hi;};
        return eq(c.f,anchor.f)&&eq(c.r,anchor.r)&&eq(c.u,anchor.u)&&c.h==anchor.h&&c.v==anchor.v&&
            in(c.eye.x,eye[0])&&in(c.eye.y,eye[1])&&in(c.eye.z,eye[2]);
    }
};
enum class Result { Outside,Inside,Uncertain };
inline Result classify(Sphere s,const Region& a){
    const auto c=a.anchor;
    if(!a.contains(c)||!std::isfinite(s.radius)||s.radius<0||!std::isfinite(c.h)||!std::isfinite(c.v)||c.h<=0||c.v<=0)return Result::Uncertain;
    const std::array<Interval,3> q{{sub(point(s.center.x),a.eye[0]),sub(point(s.center.y),a.eye[1]),sub(point(s.center.z),a.eye[2])}};
    const auto z=dot(q,c.f),x=absval(dot(q,c.r)),y=absval(dot(q,c.u));
    const auto near=add(z,point(s.radius)),far=sub(z,point(s.radius));
    const auto h=add(mul(z,c.h),point(s.radius*std::sqrt(1.f+c.h*c.h)));
    const auto v=add(mul(z,c.v),point(s.radius*std::sqrt(1.f+c.v*c.v)));
    if(!finite(z)||!finite(x)||!finite(y)||!finite(near)||!finite(far)||!finite(h)||!finite(v))return Result::Uncertain;
    if(near.hi<.08f||far.lo>10000.f||x.lo>h.hi||y.lo>v.hi)return Result::Outside;
    if(near.lo>=.08f&&far.hi<=10000.f&&x.hi<=h.lo&&y.hi<=v.lo)return Result::Inside;
    return Result::Uncertain;
}
}

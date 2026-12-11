#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace m3d::escargot::projected {
// Same arithmetic and guard as the legacy predicate. Cache only the
// camera/rectangle-dependent terms, never approximate an AABB test.
template<class V> struct PreparedFootprint {
    V eye{};
    std::array<V,5> normals{};
    std::array<float,5> thresholds{{.08f,0,0,0,0}};
    std::array<float,5> normalGuard{};
    template<class Camera,class Rect>
    PreparedFootprint(const Camera& c,Rect r,int w,int h,float marginPixels=2.f):eye(c.eye){
        const float pad=std::max(2.f,marginPixels);
        const float left=(2.f*(float(r.x)-pad)/float(w)-1.f)*c.tanHalf,right=(2.f*(float(r.x+r.w)+pad)/float(w)-1.f)*c.tanHalf;
        const float top=(1.f-2.f*(float(r.y)-pad)/float(h))*c.tanHalf/c.aspect,bottom=(1.f-2.f*(float(r.y+r.h)+pad)/float(h))*c.tanHalf/c.aspect;
        normals={c.f,c.r-c.f*left,c.f*right-c.r,c.f*top-c.u,c.u-c.f*bottom};
        for(size_t i=0;i<normals.size();++i){
            const auto n=normals[i];normalGuard[i]=1.f+std::abs(n.x)+std::abs(n.y)+std::abs(n.z);
        }
    }
    template<class Box> bool outside(const Box& b)const{
        const auto finite=[](V v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);};
        if(!finite(b.lo)||!finite(b.hi))return false;
        if(eye.x>=b.lo.x&&eye.x<=b.hi.x&&eye.y>=b.lo.y&&eye.y<=b.hi.y&&eye.z>=b.lo.z&&eye.z<=b.hi.z)return false;
        const V lo=b.lo-eye,hi=b.hi-eye;
        const float scale=1.f+std::max({std::abs(lo.x),std::abs(lo.y),std::abs(lo.z),std::abs(hi.x),std::abs(hi.y),std::abs(hi.z)});
        for(size_t i=0;i<normals.size();++i){
            const V n=normals[i],q{n.x>=0?hi.x:lo.x,n.y>=0?hi.y:lo.y,n.z>=0?hi.z:lo.z};
            const float guard=1e-4f*scale*normalGuard[i];
            if(dot(q,n)<thresholds[i]-guard)return true;
        }
        return false;
    }
};
}

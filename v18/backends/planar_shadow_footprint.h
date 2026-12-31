#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace cse::warp::v18backends::planar_shadow {

// Experimental CPU geometry. Supply vertices of one convex, opaque caster.
// A non-convex caster must be split into convex parts or treated as a bound.
// Unsupported inputs return Uncertain and require the normal shadow path.
struct Vec3 { double x=0,y=0,z=0; };
struct Vec2 { double x=0,y=0; };
inline Vec3 operator+(Vec3 a,Vec3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline Vec3 operator-(Vec3 a,Vec3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline Vec3 operator*(Vec3 a,double k){return {a.x*k,a.y*k,a.z*k};}
inline double dot(Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline Vec3 cross(Vec3 a,Vec3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline bool finite(Vec3 a){return std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z);}
inline bool unit(Vec3 a,Vec3& out) {
    const double n=std::sqrt(dot(a,a));
    if(!std::isfinite(n)||n<1.e-12)return false;
    out=a*(1./n);return finite(out);
}

struct Plane {
    Vec3 origin{},normal{},u{},v{};
    bool valid=false;
    static Plane make(Vec3 origin,Vec3 normal) {
        Plane p;p.origin=origin;
        if(!finite(origin)||!unit(normal,p.normal))return p;
        const Vec3 axis=std::abs(p.normal.x)<.8?Vec3{1,0,0}:Vec3{0,1,0};
        if(!unit(cross(axis,p.normal),p.u))return p;
        p.v=cross(p.normal,p.u);p.valid=finite(p.v);return p;
    }
    Vec2 coordinates(Vec3 p) const {
        const auto d=p-origin;return {dot(d,u),dot(d,v)};
    }
    double height(Vec3 p) const {return dot(p-origin,normal);}
};

enum class Coverage { Outside, Inside, Uncertain };

class Footprint {
    enum class Kind { None, Directional, Point };
    Kind kind_=Kind::None;
    Plane plane_{};
    Vec3 direction_{};
    double minimumHeight_=0.;
    std::vector<Vec2> polygon_;
    static double turn(Vec2 a,Vec2 b,Vec2 c) {
        return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
    }
    static bool finite2(Vec2 p){return std::isfinite(p.x)&&std::isfinite(p.y);}
    static std::vector<Vec2> hull(std::vector<Vec2> p) {
        std::sort(p.begin(),p.end(),[](Vec2 a,Vec2 b){return a.x<b.x||(a.x==b.x&&a.y<b.y);});
        p.erase(std::unique(p.begin(),p.end(),[](Vec2 a,Vec2 b){return a.x==b.x&&a.y==b.y;}),p.end());
        if(p.size()<3)return {};
        std::vector<Vec2> h(2*p.size());std::size_t k=0;
        for(auto v:p) {
            while(k>=2&&turn(h[k-2],h[k-1],v)<=0)--k;
            h[k++]=v;
        }
        for(std::size_t i=p.size()-1,t=k+1;i>0;--i) {
            const auto v=p[i-1];
            while(k>=t&&turn(h[k-2],h[k-1],v)<=0)--k;
            h[k++]=v;
        }
        h.resize(k-1);return h.size()>=3?h:std::vector<Vec2>{};
    }
    template<class Vertices>
    static Footprint build(Plane plane,const Vertices& vertices,Vec3 light,bool point) {
        Footprint f;
        if(!plane.valid||!finite(light))return f;
        Vec3 direction;
        if(!point&&!unit(light,direction))return f;
        const double denominator=point?plane.height(light):dot(direction,plane.normal);
        if(!std::isfinite(denominator)||denominator<=1.e-5)return f;
        double minHeight=std::numeric_limits<double>::infinity();
        std::vector<Vec2> projected;
        for(const auto p:vertices) {
            if(!finite(p))return {};
            const double h=plane.height(p);
            // Crossing the receiver or the light needs another method.
            if(!std::isfinite(h)||h<=1.e-7||(point&&denominator-h<=1.e-5))return {};
            minHeight=std::min(minHeight,h);
            const Vec3 q=point ? light+(p-light)*(denominator/(denominator-h))
                               : p-direction*(h/denominator);
            const auto uv=plane.coordinates(q);
            if(!finite2(uv))return {};
            projected.push_back(uv);
        }
        auto polygon=hull(std::move(projected));
        if(polygon.empty())return {};
        f.kind_=point?Kind::Point:Kind::Directional;
        f.plane_=plane;f.direction_=direction;f.minimumHeight_=minHeight;
        f.polygon_=std::move(polygon);return f;
    }
public:
    bool valid()const noexcept{return kind_!=Kind::None&&!polygon_.empty();}
    template<class Vertices>
    static Footprint directional(Plane plane,const Vertices& vertices,Vec3 towardLight) {
        return build(plane,vertices,towardLight,false);
    }
    template<class Vertices>
    static Footprint point(Plane plane,const Vertices& vertices,Vec3 lightPosition) {
        return build(plane,vertices,lightPosition,true);
    }
    // A translated directional caster retains its footprint shape. Rotation,
    // a changed light or a point light requires rebuilding from the vertices.
    bool translate(Vec3 delta) {
        if(kind_!=Kind::Directional||!finite(delta)){kind_=Kind::None;return false;}
        const double dh=dot(delta,plane_.normal),den=dot(direction_,plane_.normal);
        if(!std::isfinite(dh)||minimumHeight_+dh<=1.e-7||den<=1.e-5) {
            kind_=Kind::None;return false;
        }
        const Vec3 projected=delta-direction_*(dh/den);
        const Vec2 uv{dot(projected,plane_.u),dot(projected,plane_.v)};
        if(!finite2(uv)){kind_=Kind::None;return false;}
        for(auto& p:polygon_){p.x+=uv.x;p.y+=uv.y;if(!finite2(p)){kind_=Kind::None;return false;}}
        minimumHeight_+=dh;return true;
    }
    Coverage classify(Vec3 onPlane)const {
        if(!valid()||!finite(onPlane)||std::abs(plane_.height(onPlane))>1.e-5)
            return Coverage::Uncertain;
        const Vec2 p=plane_.coordinates(onPlane);
        if(!finite2(p))return Coverage::Uncertain;
        bool boundary=false;
        for(std::size_t i=0;i<polygon_.size();++i) {
            const Vec2 a=polygon_[i],b=polygon_[(i+1)%polygon_.size()];
            const double side=turn(a,b,p);
            const double scale=std::max(1.,std::abs((b.x-a.x)*(p.y-a.y))+
                                             std::abs((b.y-a.y)*(p.x-a.x)));
            const double tolerance=1.e-10*scale;
            if(!std::isfinite(side))return Coverage::Uncertain;
            if(side < -tolerance)return Coverage::Outside;
            if(std::abs(side)<=tolerance)boundary=true;
        }
        return boundary?Coverage::Uncertain:Coverage::Inside;
    }
};

} // namespace cse::warp::v18backends::planar_shadow

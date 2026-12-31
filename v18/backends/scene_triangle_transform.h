#pragma once
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/m3d_engine.h"
#include <algorithm>
#include <cmath>

namespace cse::warp::v18backends::triangles {
using namespace m3d;
inline V transformPoint(const float* m, V p) {
    return {m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12],
            m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
            m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]};
}

// Inverse transpose is constant for an instance. Compute it once, then
// apply it to the triangle normals.
struct NormalTransform {
    double m[9]{};
    bool initialize(const float* t) {
        const double a=t[0], b=t[4], c=t[8], d=t[1], e=t[5], f=t[9],
                     g=t[2], h=t[6], i=t[10];
        const double det=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
        if(!std::isfinite(det) || std::abs(det)<1.e-14)return false;
        const double inv=1.0/det;
        const double cof[]={e*i-f*h,f*g-d*i,d*h-e*g,
                            c*h-b*i,a*i-c*g,b*g-a*h,
                            b*f-c*e,c*d-a*f,a*e-b*d};
        for(int k=0;k<9;++k)m[k]=cof[k]*inv;
        return true;
    }
    bool apply(V n,V& result) const {
        result=norm({float(m[0]*n.x+m[1]*n.y+m[2]*n.z),
                     float(m[3]*n.x+m[4]*n.y+m[5]*n.z),
                     float(m[6]*n.x+m[7]*n.y+m[8]*n.z)});
        return std::isfinite(result.x)&&std::isfinite(result.y)&&std::isfinite(result.z);
    }
};

// Translation preserves normals. Recompute the position-dependent triangle
// cache from the rounded world coordinates, so ray intersections stay valid.
inline bool translateTriangle(Obj& result,const Obj& source,V delta) {
    Obj o=source;
    o.a=source.a+delta;o.b=source.b+delta;o.c=source.c+delta;
    const auto finiteV=[](V v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);};
    if(!finiteV(o.a)||!finiteV(o.b)||!finiteV(o.c) ||
       !finiteV(o.n0)||!finiteV(o.n1)||!finiteV(o.n2) ||
       dot(o.n0,o.n0)<1.e-12f||dot(o.n1,o.n1)<1.e-12f||dot(o.n2,o.n2)<1.e-12f)
        return false;
    const V e1=o.b-o.a,e2=o.c-o.a,face=cross(e1,e2);
    const float area2=dot(face,face);
    if(!std::isfinite(area2)||area2<1.e-30f)return false;
    o.mn={std::min({o.a.x,o.b.x,o.c.x}),std::min({o.a.y,o.b.y,o.c.y}),std::min({o.a.z,o.b.z,o.c.z})};
    o.mx={std::max({o.a.x,o.b.x,o.c.x}),std::max({o.a.y,o.b.y,o.c.y}),std::max({o.a.z,o.b.z,o.c.z})};
    o.center=e1;o.core=e2;
    o.uv0.z=dot(e1,e1);o.uv1.z=dot(e1,e2);o.uv2.z=dot(e2,e2);
    const float det=o.uv0.z*o.uv2.z-o.uv1.z*o.uv1.z;
    if(!std::isfinite(det))return false;
    o.len2=std::abs(det)>1.e-20f?1.f/det:0.f;
    result=o;return true;
}

inline bool makeTriangle(Obj& result, V a, V b, V c, V na, V nb, V nc,
                    V uva, V uvb, V uvc, uint8_t material) {
    if(!std::isfinite(a.x)||!std::isfinite(a.y)||!std::isfinite(a.z)||!std::isfinite(b.x)||!std::isfinite(b.y)||!std::isfinite(b.z)||
       !std::isfinite(c.x)||!std::isfinite(c.y)||!std::isfinite(c.z))return false;
    const V edge1 = b - a, edge2 = c - a;
    const V face = norm(cross(edge1, edge2));
    if (!std::isfinite(face.x) || !std::isfinite(face.y) || !std::isfinite(face.z) || length(face) < 1.e-8f) return false;
    Obj o;
    o.kind = Kind::Triangle;
    o.mat = material;
    o.a = a; o.b = b; o.c = c;
    o.n0 = length(na) > 1.e-8f ? norm(na) : face;
    o.n1 = length(nb) > 1.e-8f ? norm(nb) : face;
    o.n2 = length(nc) > 1.e-8f ? norm(nc) : face;
    o.uv0 = uva; o.uv1 = uvb; o.uv2 = uvc;
    o.mn = {std::min({a.x, b.x, c.x}), std::min({a.y, b.y, c.y}), std::min({a.z, b.z, c.z})};
    o.mx = {std::max({a.x, b.x, c.x}), std::max({a.y, b.y, c.y}), std::max({a.z, b.z, c.z})};
    o.center = edge1;
    o.core = edge2;
    o.uv0.z = dot(edge1, edge1);
    o.uv1.z = dot(edge1, edge2);
    o.uv2.z = dot(edge2, edge2);
    const float det = o.uv0.z * o.uv2.z - o.uv1.z * o.uv1.z;
    o.len2 = std::abs(det) > 1.e-20f ? 1.f / det : 0.f;
    result=o;
    return true;
}

}

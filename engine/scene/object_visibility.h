#pragma once
#include "object_scene_model.h"
#include "scene_resource_model.h"
#include <algorithm>
#include <cmath>

namespace cse::warp::scene {
struct Bounds3 {
    Vec3 minimum{}, maximum{};
    bool valid=false, uncertain=false;
    void include(Vec3 p) {
        if(!finite(p)) { uncertain=true; return; }
        if(!valid) { minimum=maximum=p; valid=true; return; }
        minimum={std::min(minimum.x,p.x),std::min(minimum.y,p.y),std::min(minimum.z,p.z)};
        maximum={std::max(maximum.x,p.x),std::max(maximum.y,p.y),std::max(maximum.z,p.z)};
    }
    void include(const Bounds3& b) {
        uncertain=uncertain||b.uncertain;
        if(b.valid) { include(b.minimum); include(b.maximum); }
    }
};

inline Bounds3 meshBounds(const MeshResource& mesh) {
    Bounds3 b;
    for(const auto& v:mesh.vertices) b.include(Vec3{v.position[0],v.position[1],v.position[2]});
    return b;
}

inline Bounds3 transformBounds(const Bounds3& local,const Matrix4& transform) {
    Bounds3 result;
    result.uncertain=local.uncertain;
    if(!local.valid)return result;
    // Eight corners also handle rotation, negative scale and parent shear.
    for(unsigned i=0;i<8;++i) {
        Vec3 p{(i&1)?local.maximum.x:local.minimum.x,
               (i&2)?local.maximum.y:local.minimum.y,
               (i&4)?local.maximum.z:local.minimum.z}, world;
        if(!transformPoint(transform,p,world))result.uncertain=true;
        else result.include(world);
    }
    return result;
}

// Column-major world-to-clip matrix, with depth in [0,w] for DX11/Vulkan.
// Conservative plane tests only. A missing or invalid bound stays visible.
// This test is for the camera color pass; shadow and ray queries use their own bounds.
inline bool cameraMaySee(const Bounds3& b,const Matrix4& clipFromWorld) {
    if(!b.valid || b.uncertain)return true;
    const auto& m=clipFromWorld.values;
    const auto planeOutside=[&](double a,double c,double d,double e) {
        if(!std::isfinite(a)||!std::isfinite(c)||!std::isfinite(d)||!std::isfinite(e))return false;
        const double x=a>=0?b.maximum.x:b.minimum.x;
        const double y=c>=0?b.maximum.y:b.minimum.y;
        const double z=d>=0?b.maximum.z:b.minimum.z;
        const double distance=a*x+c*y+d*z+e;
        const double scale=std::abs(a*x)+std::abs(c*y)+std::abs(d*z)+std::abs(e);
        return std::isfinite(distance) && std::isfinite(scale) && distance < -1.e-6*std::max(1.,scale);
    };
    return !(planeOutside(m[3]+m[0],m[7]+m[4],m[11]+m[8],m[15]+m[12]) ||
             planeOutside(m[3]-m[0],m[7]-m[4],m[11]-m[8],m[15]-m[12]) ||
             planeOutside(m[3]+m[1],m[7]+m[5],m[11]+m[9],m[15]+m[13]) ||
             planeOutside(m[3]-m[1],m[7]-m[5],m[11]-m[9],m[15]-m[13]) ||
             planeOutside(m[2],m[6],m[10],m[14]) ||
             planeOutside(m[3]-m[2],m[7]-m[6],m[11]-m[10],m[15]-m[14]));
}
}

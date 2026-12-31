#pragma once
// LumaTrace adaptive budget 001: exact, conservative group-level 0/1 only.
#include "m3d_lumatrace_cpu.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace m3d::lumatrace_adaptive {
constexpr uint32_t groupSize=256, maskWords=512, maxGroups=maskWords*32;
using Mask=std::array<uint32_t,maskWords>;
constexpr uint32_t maxLocalLights=256,lightMaskWords=maxLocalLights/32;
using LightMask=std::array<uint32_t,lightMaskWords>;
static_assert(sizeof(LightMask)==lightMaskWords*sizeof(uint32_t));
struct Bounds {
    double lo[3]={INFINITY,INFINITY,INFINITY},hi[3]={-INFINITY,-INFINITY,-INFINITY};
    bool valid=true;
    void add(V v){
        const double a[3]={v.x,v.y,v.z};
        for(unsigned k=0;k<3;++k){
            if(!std::isfinite(a[k])||std::abs(a[k])>1.e15){valid=false;continue;}
            lo[k]=std::min(lo[k],a[k]);hi[k]=std::max(hi[k],a[k]);
        }
    }
};
inline bool mayContribute(const Bounds& b,const float* light,const float* color){
    if(!b.valid)return true;
    for(unsigned k=0;k<4;++k)if(!std::isfinite(light[k])||!std::isfinite(color[k]))return true;
    if(color[3]==0.f||(color[0]==0.f&&color[1]==0.f&&color[2]==0.f))return false;
    double d2=0.,scale=1.;
    for(unsigned k=0;k<3;++k){
        if(!std::isfinite(b.lo[k])||!std::isfinite(b.hi[k])||std::abs(light[k])>1.e15)return true;
        const double d=std::max({0.,b.lo[k]-light[k],double(light[k])-b.hi[k]});
        d2+=d*d;scale=std::max({scale,std::abs(b.lo[k]),std::abs(b.hi[k]),std::abs(double(light[k]))});
    }
    // Bounds enclose the three original vertices, hence their centroid.
    // Pad for float32 centroid, subtraction and length rounding on GPU.
    const double radius=std::max(.05,double(light[3]));
    const double padded=radius+1.e-5*(scale+radius)+1.e-6;
    return d2<=padded*padded;
}
inline std::vector<Bounds> prepare(const Scene& scene,const LumaTraceCpuScene& cpu){
    if(!cpu.triangleCount||cpu.triangleCount>maxGroups*groupSize||cpu.objectToTriangle.size()!=scene.obj.size())return {};
    std::vector<Bounds> bounds((cpu.triangleCount+groupSize-1)/groupSize);
    for(size_t i=0;i<scene.obj.size();++i){
        const uint32_t id=cpu.objectToTriangle[i];
        if(id==0xffffffffu)continue;
        if(id>=cpu.triangleCount)return {};
        auto& b=bounds[id/groupSize];const Obj& o=scene.obj[i];
        b.add(o.a);b.add(o.b);b.add(o.c);
    }
    return bounds;
}
// Expand only groups touched by rigid motion. Keeping old bounds is
// conservative and avoids scanning stationary triangles on every frame.
inline bool expandMoved(std::vector<Bounds>& bounds,const Scene& scene,
                        const LumaTraceCpuScene& cpu,uint64_t since){
    if(!since||!scene.gpuObjectTransformsOnly||!cpu.refitOnly||
       cpu.objectToTriangle.size()!=scene.obj.size()||
       bounds.size()!=(cpu.triangleCount+groupSize-1)/groupSize)return false;
    bool found=false;
    for(const auto index:scene.gpuMovedObjectIndices){
        if(index>=scene.sourceObjects.size())return false;
        const auto& object=scene.sourceObjects[index];
        if(object.transformRevision<=since)continue;
        const size_t first=object.firstTriangle,count=object.triangleCount;
        if(first>scene.obj.size()||count>scene.obj.size()-first)return false;
        found=true;
        for(size_t i=first;i<first+count;++i){
            const auto id=cpu.objectToTriangle[i];
            if(id==0xffffffffu)continue;
            if(id>=cpu.triangleCount)return false;
            auto& b=bounds[id/groupSize];const auto& o=scene.obj[i];
            b.add(o.a);b.add(o.b);b.add(o.c);
        }
    }
    return found;
}
// LT1/LT2.5: factor invariants of each light out of the group x light loop.
// Conservative fallback and comparisons match mayContribute exactly.
struct PreparedLight {
    double position[3]{},radius=0.,scale=1.;
    enum State : uint8_t { Active, Off, Uncertain } state=Uncertain;
};
inline PreparedLight prepareLight(const float* light,const float* color){
    PreparedLight p{};
    for(unsigned k=0;k<4;++k)if(!std::isfinite(light[k])||!std::isfinite(color[k]))return p;
    if(color[3]==0.f||(color[0]==0.f&&color[1]==0.f&&color[2]==0.f)){
        p.state=PreparedLight::Off;return p;
    }
    for(unsigned k=0;k<3;++k){
        if(std::abs(light[k])>1.e15)return p;
        p.position[k]=light[k];p.scale=std::max(p.scale,std::abs(p.position[k]));
    }
    p.radius=std::max(.05,double(light[3]));p.state=PreparedLight::Active;
    return p;
}
inline double boundsScale(const Bounds& b){
    if(!b.valid)return std::numeric_limits<double>::infinity();
    double scale=1.;
    for(unsigned k=0;k<3;++k){
        if(!std::isfinite(b.lo[k])||!std::isfinite(b.hi[k]))return std::numeric_limits<double>::infinity();
        scale=std::max({scale,std::abs(b.lo[k]),std::abs(b.hi[k])});
    }
    return scale;
}
inline bool mayContributePrepared(const Bounds& b,double baseScale,const PreparedLight& p){
    if(!b.valid)return true;
    if(p.state==PreparedLight::Off)return false;
    if(p.state==PreparedLight::Uncertain||!std::isfinite(baseScale))return true;
    double d2=0.;
    for(unsigned k=0;k<3;++k){
        const double d=std::max({0.,b.lo[k]-p.position[k],p.position[k]-b.hi[k]});
        d2+=d*d;
    }
    const double scale=std::max(baseScale,p.scale);
    const double padded=p.radius+1.e-5*(scale+p.radius)+1.e-6;
    return d2<=padded*padded;
}
template<size_t N> inline uint32_t classify(const std::vector<Bounds>& bounds,uint32_t count,
                         const float (&lights)[N][4],const float (&colors)[N][4],
                         uint32_t lightCount,Mask& mask,std::vector<LightMask>* index=nullptr){
    mask.fill(0);uint32_t zero=0;
    if(index)index->clear();
    if(bounds.size()!=(count+groupSize-1)/groupSize||bounds.size()>maxGroups||lightCount>N||lightCount>maxLocalLights)return 0;
    if(index)index->resize(bounds.size());
    std::array<PreparedLight,maxLocalLights> prepared{};
    for(uint32_t i=0;i<lightCount;++i)prepared[i]=prepareLight(lights[i],colors[i]);
    for(uint32_t g=0;g<bounds.size();++g){
        const double scale=boundsScale(bounds[g]);
        bool active=!bounds[g].valid;
        for(uint32_t i=0;i<lightCount&&(index||!active);++i){
            if(!mayContributePrepared(bounds[g],scale,prepared[i]))continue;
            active=true;
            if(index)(*index)[g][i>>5u]|=1u<<(i&31u);
        }
        if(!active){mask[g>>5]|=1u<<(g&31);zero+=std::min(groupSize,count-g*groupSize);}
    }
    return zero;
}
} // namespace m3d::lumatrace_adaptive

#pragma once

// Conservative invalidation of LT's per-triangle local-light radiance.
// A moved opaque blocker can affect any receiver inside an intersecting
// light's radius. Unknown or invalid inputs request the full reference pass.
#include "m3d_lumatrace_adaptive.h"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace m3d::lt_light_updates {
using Bounds=lumatrace_adaptive::Bounds;
struct Tracker {
    std::vector<uint32_t> triangleObjects;
    std::vector<Bounds> groups,objects,swept;
    std::vector<uint32_t> changedGroups;
    uint64_t identity=0,revision=0;
    bool valid=false;

    void clear() { *this=Tracker{}; }
    static Bounds objectBounds(const SourceObject& o) {
        Bounds b;b.add(o.mn);b.add(o.mx);return b;
    }
    bool initialize(const Scene& scene,const LumaTraceCpuScene& cpu) {
        clear();
        groups=lumatrace_adaptive::prepare(scene,cpu);
        if(groups.empty())return false;
        triangleObjects.assign(cpu.triangleCount,0xffffffffu);
        for(uint32_t i=0;i<cpu.objectToTriangle.size();++i) {
            uint32_t id=cpu.objectToTriangle[i];
            if(id==0xffffffffu)continue;
            if(id>=triangleObjects.size()||triangleObjects[id]!=0xffffffffu)return false;
            triangleObjects[id]=i;
        }
        for(auto id:triangleObjects)if(id==0xffffffffu)return false;
        objects.reserve(scene.sourceObjects.size());
        for(const auto& o:scene.sourceObjects)objects.push_back(objectBounds(o));
        identity=scene.gpuCacheIdentity;revision=scene.gpuGeometryRevision;
        valid=true;return true;
    }
    bool update(const Scene& scene,const LumaTraceCpuScene& cpu) {
        swept.clear();changedGroups.clear();
        if(!valid||identity!=scene.gpuCacheIdentity||objects.size()!=scene.sourceObjects.size()||
           triangleObjects.size()!=cpu.triangleCount||revision>=scene.gpuGeometryRevision)return false;
        std::vector<uint8_t> touched(groups.size(),0);
        bool found=false;
        for(uint32_t index:scene.gpuMovedObjectIndices) {
            if(index>=objects.size())return false;
            const auto& o=scene.sourceObjects[index];
            if(o.transformRevision<=revision)continue;
            found=true;
            if(uint64_t(o.firstTriangle)+o.triangleCount>cpu.objectToTriangle.size())return false;
            Bounds moved=objects[index];Bounds now=objectBounds(o);
            if(!moved.valid||!now.valid)return false;
            for(unsigned k=0;k<3;++k) {
                moved.lo[k]=std::min(moved.lo[k],now.lo[k])-.04;
                moved.hi[k]=std::max(moved.hi[k],now.hi[k])+.04;
            }
            objects[index]=now;
            bool opaque=false;
            for(uint32_t j=0;j<o.triangleCount;++j) {
                uint32_t id=cpu.objectToTriangle[o.firstTriangle+j];
                if(id==0xffffffffu)continue;
                if(id>=triangleObjects.size())return false;
                touched[id/lumatrace_adaptive::groupSize]=1;opaque=true;
            }
            if(opaque)swept.push_back(moved);
        }
        if(!found)return false;
        for(uint32_t g=0;g<touched.size();++g)if(touched[g]) {
            Bounds b;
            uint32_t begin=g*lumatrace_adaptive::groupSize;
            uint32_t end=std::min<uint32_t>(uint32_t(triangleObjects.size()),begin+lumatrace_adaptive::groupSize);
            for(uint32_t id=begin;id<end;++id) {
                const auto& o=scene.obj[triangleObjects[id]];
                b.add(o.a);b.add(o.b);b.add(o.c);
            }
            groups[g]=b;changedGroups.push_back(g);
        }
        revision=scene.gpuGeometryRevision;
        return true;
    }
    static bool rayMayHit(const Bounds& b,const double o[3],const double d[3]) {
        if(!b.valid)return true;
        double nearT=0,farT=1.e20,scale=1.;
        for(unsigned k=0;k<3;++k) {
            if(!std::isfinite(b.lo[k])||!std::isfinite(b.hi[k])||
               !std::isfinite(o[k])||!std::isfinite(d[k]))return true;
            scale=std::max({scale,std::abs(b.lo[k]-o[k]),std::abs(b.hi[k]-o[k])});
        }
        // Cover CPU/GPU trigonometric and float rounding differences.
        const double pad=.002*(1.+scale);
        for(unsigned k=0;k<3;++k) {
            const double lo=b.lo[k]-pad,hi=b.hi[k]+pad;
            if(std::abs(d[k])<1.e-20) {if(o[k]<lo||o[k]>hi)return false;}
            else {
                const double a=(lo-o[k])/d[k],c=(hi-o[k])/d[k];
                nearT=std::max(nearT,std::min(a,c));farT=std::min(farT,std::max(a,c));
                if(farT<nearT)return false;
            }
        }
        return true;
    }
    // Probe directions are the deterministic six directions in CSBuildProbeVolume.
    // Daylight shadows can change anywhere, so that case uses the full pass.
    bool selectProbes(const float origin[4],const float span[4],
                      const std::vector<uint32_t>& dirtyGroups,std::vector<uint32_t>& out) const {
        out.clear();
        if(!valid||dirtyGroups.size()+swept.size()>24)return false;
        for(uint32_t g:dirtyGroups)if(g>=groups.size())return false;
        constexpr double pi=3.14159265359;
        for(uint32_t id=0;id<12u*5u*12u;++id) {
            const uint32_t cell[3]={id%12u,(id/12u)%5u,id/60u};
            const double o[3]={origin[0]+(cell[0]+.5)*span[0]/12.,
                               origin[1]+(cell[1]+.5)*span[1]/5.,
                               origin[2]+(cell[2]+.5)*span[2]/12.};
            // Match the shader's float conversion and deterministic rotation.
            const float rotation=float(id*747796405u+2891336453u)*2.3283064365386963e-10f;
            bool dirty=false;
            for(uint32_t sample=0;sample<6&&!dirty;++sample) {
                const float y=1.f-2.f*((float(sample)+.5f)/6.f);
                const float r=std::sqrt(std::max(0.f,1.f-y*y));
                const float phase=rotation+float(sample)*.61803398875f;
                const float phi=float(2*pi)*(phase-std::floor(phase));
                const double d[3]={std::cos(phi)*r,y,std::sin(phi)*r};
                for(const auto& b:swept)if(rayMayHit(b,o,d)){dirty=true;break;}
                if(!dirty)for(uint32_t g:dirtyGroups)if(rayMayHit(groups[g],o,d)){dirty=true;break;}
            }
            if(dirty)out.push_back(id);
        }
        return true;
    }
    template<size_t N> bool select(const float (&lights)[N][4],const float (&colors)[N][4],
                                    uint32_t count,std::vector<uint32_t>& out) const {
        out.clear();
        if(!valid||count>N||count>lumatrace_adaptive::maxLocalLights||
           groups.size()>lumatrace_adaptive::maxGroups)return false;
        std::vector<uint8_t> dirty(groups.size(),0);
        for(uint32_t g:changedGroups) {if(g>=dirty.size())return false;dirty[g]=1;}
        for(uint32_t l=0;l<count;++l) {
            auto light=lumatrace_adaptive::prepareLight(lights[l],colors[l]);
            bool affected=false;
            for(const auto& b:swept) {
                if(lumatrace_adaptive::mayContributePrepared(b,lumatrace_adaptive::boundsScale(b),light)){
                    affected=true;break;
                }
            }
            if(!affected)continue;
            for(uint32_t g=0;g<groups.size();++g)
                if(!dirty[g]&&lumatrace_adaptive::mayContributePrepared(
                    groups[g],lumatrace_adaptive::boundsScale(groups[g]),light))dirty[g]=1;
        }
        for(uint32_t g=0;g<dirty.size();++g)if(dirty[g])out.push_back(g);
        return true;
    }
};
} // namespace m3d::lt_light_updates

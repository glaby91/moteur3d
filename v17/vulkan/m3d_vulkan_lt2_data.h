#pragma once

// CPU-side packing shared by the Vulkan LT2 adapter and its contract checks.
// It mirrors the exact 36-byte vertex stream consumed by the canonical HLSL
// kernel; LT2 planner/BVH algorithms remain owned by the shared CPU modules.
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/m3d_engine.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_lumatrace_cpu.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_lumatrace_shader_abi.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_lumatrace2_dispatch.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_surface_continuity.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace m3d::vulkan_lt2 {

struct HlslVertex {
    float position[3];
    uint32_t normalPacked;
    float uv[2];
    uint32_t material;
    uint32_t primitiveId;
    uint32_t padding;
};
static_assert(sizeof(HlslVertex)==36,"LT2 ByteAddressBuffer vertex stride must remain 36 bytes");
static_assert(offsetof(HlslVertex,normalPacked)==12&&offsetof(HlslVertex,uv)==16&&
              offsetof(HlslVertex,material)==24&&offsetof(HlslVertex,primitiveId)==28,
              "LT2 HLSL vertex field offsets changed");

struct Geometry {
    std::vector<HlslVertex> vertices;
    lumatrace_shader_abi::Params params{};
};

inline uint32_t packNormal(V normal) noexcept {
    const V n=norm(normal);
    const auto pack=[](float v) noexcept {
        const float q=(clampf(v,-1.f,1.f)+1.f)*511.5f;
        return uint32_t(clampf(std::floor(q+.5f),0.f,1023.f));
    };
    return pack(n.x)|(pack(n.y)<<10u)|(pack(n.z)<<20u);
}

inline bool finiteVertex(const Obj& o) noexcept {
    const V values[]={o.a,o.b,o.c,o.n0,o.n1,o.n2,o.uv0,o.uv1,o.uv2};
    for(const V v:values)
        if(!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z))return false;
    return true;
}

inline float srgbToLinear(float value) noexcept {
    value=clampf(value/255.f,0.f,1.f);
    return value<=.04045f?value/12.92f:std::pow((value+.055f)/1.055f,2.4f);
}

inline bool updateLightingParams(const Scene& scene,lumatrace_shader_abi::Params& p) {
    std::memset(p.lights,0,sizeof(p.lights));std::memset(p.colors,0,sizeof(p.colors));
    std::memset(p.cones,0,sizeof(p.cones));p.counts[3]=0u;
    surface_continuity::forEachLumaLight(scene,[&](const Light& light,float scale){
        if(p.counts[3]>=lumatrace_adaptive::maxLocalLights)return;
        const uint32_t i=p.counts[3]++;
        p.lights[i][0]=light.p.x;p.lights[i][1]=light.p.y;p.lights[i][2]=light.p.z;p.lights[i][3]=light.radius;
        p.colors[i][0]=srgbToLinear(light.color.x);p.colors[i][1]=srgbToLinear(light.color.y);
        p.colors[i][2]=srgbToLinear(light.color.z);p.colors[i][3]=light.intensity*scale;
        p.cones[i][0]=light.emissionDirection.x;p.cones[i][1]=light.emissionDirection.y;
        p.cones[i][2]=light.emissionDirection.z;p.cones[i][3]=light.coneCos;
    });
    return lumatrace_shader_abi::validLocalLights(p);
}

// Converts only opaque triangle primitives accepted by the LT BVH4 path.
// This deliberately refuses analytics instead of silently shading a different
// geometry than the Vulkan rasterizer. Light order/cap and radiance inputs
// match the established DX11 LT2 adapter.
inline bool buildGeometry(const Scene& scene,const LumaTraceBvh4& bvh,const LumaTraceCpuScene& cpu,
                          Geometry& out,std::wstring& error) {
    out={};
    constexpr uint32_t none=std::numeric_limits<uint32_t>::max();
    if(cpu.objectToTriangle.size()!=scene.obj.size()||!cpu.triangleCount||bvh.nodes.empty()||
       cpu.primitiveOrder.size()>std::numeric_limits<uint32_t>::max()||
       cpu.primitiveOrder.size()!=bvh.primitiveCount||
       bvh.nodes.size()>std::numeric_limits<uint32_t>::max()||
       cpu.triangleCount>lumatrace_adaptive::maxGroups*lumatrace_adaptive::groupSize||
       cpu.triangleCount>std::numeric_limits<size_t>::max()/3u) {
        error=L"LT2 Vulkan: compact triangle map has invalid bounds.";return false;
    }
    out.vertices.resize(size_t(cpu.triangleCount)*3u);
    std::vector<uint8_t> written(cpu.triangleCount,0u);
    for(size_t objectId=0;objectId<scene.obj.size();++objectId) {
        const uint32_t id=cpu.objectToTriangle[objectId];
        if(id==none)continue;
        const Obj& o=scene.obj[objectId];
        if(id>=cpu.triangleCount||written[id]||o.kind!=Kind::Triangle||!finiteVertex(o)) {
            out={};error=L"LT2 Vulkan: non-triangle, duplicate compact ID or invalid vertex.";return false;
        }
        written[id]=1u;
        const V p[3]={o.a,o.b,o.c},n[3]={o.n0,o.n1,o.n2},uv[3]={o.uv0,o.uv1,o.uv2};
        for(uint32_t corner=0;corner<3u;++corner) {
            HlslVertex& v=out.vertices[size_t(id)*3u+corner];
            v.position[0]=p[corner].x;v.position[1]=p[corner].y;v.position[2]=p[corner].z;
            v.normalPacked=packNormal(n[corner]);v.uv[0]=uv[corner].x;v.uv[1]=uv[corner].y;
            v.material=o.mat;v.primitiveId=id;v.padding=0u;
        }
    }
    for(uint8_t present:written)if(!present) {
        out={};error=L"LT2 Vulkan: compact triangle map contains a gap.";return false;
    }
    auto& p=out.params;
    p.counts[0]=cpu.triangleCount;
    p.counts[1]=uint32_t(cpu.primitiveOrder.size());
    p.counts[2]=uint32_t(bvh.nodes.size());
    p.geometryLayout[0]=0u; // V is a contiguous 36-byte vertex stream; no index/shared-ray alias.
    if(!updateLightingParams(scene,p)) {
        out={};error=L"LT2 Vulkan: non-finite local-light ABI data.";return false;
    }
    error.clear();return true;
}

} // namespace m3d::vulkan_lt2

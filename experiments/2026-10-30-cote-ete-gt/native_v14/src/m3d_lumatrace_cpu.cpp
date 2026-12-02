#include "m3d_lumatrace_cpu.h"
#include "m3d_surface_cpu.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace m3d {
namespace {
using surface_cpu::representativeAlbedo;
struct MaterialInput {
    bool transparent=false;
    std::array<float,4> albedo{};
};
MaterialInput prepareMaterialInput(const Scene& scene,std::size_t materialIndex){
    const V albedo=representativeAlbedo(scene,materialIndex);
    MaterialInput result{false,{albedo.x,albedo.y,albedo.z,1.f}};
    if(materialIndex<scene.mat.size()){
        const auto& m=scene.mat[materialIndex];
        result.transparent=surface_cpu::rayTransparent(m);
    }
    return result;
}
}

bool prepareLumaTraceCpuScene(const Scene& scene,const LumaTraceBvh4& bvh,
                              LumaTraceCpuScene& out,std::wstring& error) {
    out={};
    if(bvh.nodes.empty()||bvh.primitiveCount!=scene.order.size()) {
        error=L"LumaTrace CPU : le BVH4 ne correspond pas à la scène.";
        return false;
    }
    if(scene.obj.size()>std::numeric_limits<std::uint32_t>::max()) {
        error=L"LumaTrace CPU : trop de primitives pour les indices 32 bits.";
        return false;
    }

    // Material properties and linear colour are invariant during this build.
    // Avoid three sRGB pow() calls and water-name comparison per triangle.
    std::vector<MaterialInput> materials;
    materials.reserve(scene.mat.size());
    for(std::size_t i=0;i<scene.mat.size();++i)
        materials.push_back(prepareMaterialInput(scene,i));
    const auto fallback=prepareMaterialInput(scene,scene.mat.size());
    constexpr std::uint32_t noTriangle=0xffffffffu;
    out.objectToTriangle.assign(scene.obj.size(),noTriangle);
    out.triangleAlbedo.reserve(scene.obj.size());
    for(std::size_t i=0;i<scene.obj.size();++i) {
        const Obj& object=scene.obj[i];
        if(object.kind!=Kind::Triangle) {
            out={};
            error=L"LumaTrace CPU : les primitives analytiques ne sont pas encore prises en charge.";
            return false;
        }
        const auto& material=object.mat<materials.size()?materials[object.mat]:fallback;
        if(!material.transparent) {
            if(out.triangleCount==noTriangle) {
                out={};
                error=L"LumaTrace CPU : dépassement du nombre de triangles.";
                return false;
            }
            out.objectToTriangle[i]=out.triangleCount++;
            out.triangleAlbedo.push_back(material.albedo);
        }
    }

    out.primitiveOrder.reserve(scene.order.size());
    for(const std::uint32_t objectId:scene.order) {
        if(objectId>=out.objectToTriangle.size()) {
            out={};
            error=L"LumaTrace CPU : indice de primitive hors limites dans l’ordre BVH.";
            return false;
        }
        out.primitiveOrder.push_back(out.objectToTriangle[objectId]);
    }
    out.sceneIdentity=scene.gpuCacheIdentity;
    out.sceneRevision=scene.gpuCacheRevision;
    error.clear();
    return true;
}

} // namespace m3d

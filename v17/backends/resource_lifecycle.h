#pragma once
#include "backend_catalog.h"
namespace cse::v17render {
enum class ResourceFamily { None, Cpu, Compute, DxRaster, Vulkan };
constexpr ResourceFamily resourceFamily(int id) noexcept {
    switch(static_cast<Backend>(id)){
    case Backend::Cpu: case Backend::CpuGi: case Backend::CpuGiExtended:return ResourceFamily::Cpu;
    case Backend::D3D11Compute:return ResourceFamily::Compute;
    case Backend::D3D11Raster: case Backend::LumaTrace:return ResourceFamily::DxRaster;
    case Backend::Vulkan:return ResourceFamily::Vulkan;
    default:return ResourceFamily::None;
    }
}
struct ResourceRelease {bool dx=false,compute=false,vulkan=false;};
constexpr ResourceRelease releaseOnSwitch(ResourceFamily previous,ResourceFamily next) noexcept {
    if(previous==next)return {};
    return {previous==ResourceFamily::DxRaster,previous==ResourceFamily::Compute,previous==ResourceFamily::Vulkan};
}
}

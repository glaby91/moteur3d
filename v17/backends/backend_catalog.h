#pragma once
#include <array>
#include <string_view>

namespace cse::v17render {
// Legacy numbers remain only for old UI rows, telemetry and persisted data.
// Names are stable identities for new requests and module selection.
enum class Backend : int { Invalid=-1, Cpu=0, D3D11Compute=1, CpuGi=2, CpuGiExtended=3,
                           D3D11Raster=4, Vulkan=5, LumaTrace=6 };
struct BackendDescriptor {
    Backend id;
    std::string_view key,module;
    bool gpu,raster,gi;
};
inline constexpr std::array<BackendDescriptor,7> backendCatalog{{
    {Backend::Cpu,"cpu","cpu",false,false,false},
    {Backend::D3D11Compute,"d3d11_compute","d3d11_compute",true,false,false},
    {Backend::CpuGi,"cpu_gi","cpu",false,false,true},
    {Backend::CpuGiExtended,"cpu_gi_extended","cpu",false,false,true},
    {Backend::D3D11Raster,"d3d11_raster","d3d11_raster",true,true,false},
    {Backend::Vulkan,"vulkan","vulkan",true,true,false},
    {Backend::LumaTrace,"lumatrace","lumatrace",true,true,false}
}};
constexpr const BackendDescriptor* backendById(int id) noexcept {
    for(const auto& d:backendCatalog)if(int(d.id)==id)return &d;
    return nullptr;
}
constexpr const BackendDescriptor* backendByName(std::string_view key) noexcept {
    for(const auto& d:backendCatalog)if(d.key==key)return &d;
    return nullptr;
}
constexpr int resolveBackendId(std::string_view key,int legacyId) noexcept {
    const auto* d=key.empty()?backendById(legacyId):backendByName(key);
    return d?int(d->id):int(Backend::Invalid);
}
constexpr std::string_view backendKey(int id) noexcept {
    const auto* d=backendById(id);return d?d->key:std::string_view{};
}
constexpr bool validBackend(int id) noexcept{return backendById(id)!=nullptr;}
constexpr bool isRaster(int id) noexcept{const auto* d=backendById(id);return d&&d->raster;}
constexpr bool isGpu(int id) noexcept{const auto* d=backendById(id);return d&&d->gpu;}
constexpr bool isGi(int id) noexcept{const auto* d=backendById(id);return d&&d->gi;}
constexpr bool isVulkan(int id) noexcept{return id==int(Backend::Vulkan);}
constexpr bool isLumaTrace(int id) noexcept{return id==int(Backend::LumaTrace);}
}

#pragma once
#include <array>
#include <cstddef>
#include <string_view>

namespace cse::v17render {
// Legacy numbers remain only for old UI rows, telemetry and persisted data.
// Names are stable identities for new requests and module selection.
enum class Backend : int { Invalid=-1, Cpu=0, D3D11Compute=1, CpuGi=2, CpuGiExtended=3,
                           D3D11Raster=4, Vulkan=5, LumaTrace=6, Render1985=7 };
struct BackendDescriptor {
    Backend id;
    std::string_view key,module;
    bool gpu,raster,gi;
};
inline constexpr std::array<BackendDescriptor,8> backendCatalog{{
    {Backend::Cpu,"cpu","cpu",false,false,true},
    {Backend::D3D11Compute,"d3d11_compute","d3d11_compute",true,false,false},
    {Backend::CpuGi,"cpu_gi","cpu",false,false,true},
    {Backend::CpuGiExtended,"cpu_gi_extended","cpu",false,false,true},
    {Backend::D3D11Raster,"d3d11_raster","d3d11_raster",true,true,false},
    {Backend::Vulkan,"vulkan","vulkan",true,true,false},
    {Backend::LumaTrace,"lumatrace","lumatrace",true,true,false},
    {Backend::Render1985,"render1985","render1985",false,false,false}
}};
constexpr std::size_t backendSlotById(int id) noexcept {
    for(std::size_t i=0;i<backendCatalog.size();++i)if(int(backendCatalog[i].id)==id)return i;
    return backendCatalog.size();
}
constexpr std::size_t backendSlotByName(std::string_view key) noexcept {
    for(std::size_t i=0;i<backendCatalog.size();++i)if(backendCatalog[i].key==key)return i;
    return backendCatalog.size();
}
constexpr const BackendDescriptor* backendById(int id) noexcept {
    const auto i=backendSlotById(id);return i<backendCatalog.size()?&backendCatalog[i]:nullptr;
}
constexpr const BackendDescriptor* backendByName(std::string_view key) noexcept {
    const auto i=backendSlotByName(key);return i<backendCatalog.size()?&backendCatalog[i]:nullptr;
}
constexpr int resolveBackendId(std::string_view key,int legacyId) noexcept {
    const auto i=key.empty()?backendSlotById(legacyId):backendSlotByName(key);
    return i<backendCatalog.size()?int(backendCatalog[i].id):int(Backend::Invalid);
}
constexpr std::string_view backendKey(int id) noexcept {
    const auto i=backendSlotById(id);return i<backendCatalog.size()?backendCatalog[i].key:std::string_view{};
}
constexpr bool validBackend(int id) noexcept{return backendSlotById(id)<backendCatalog.size();}
constexpr bool isCpu(int id) noexcept{return id==int(Backend::Cpu)||id==int(Backend::CpuGi)||id==int(Backend::CpuGiExtended);}
constexpr bool isRaster(int id) noexcept{const auto i=backendSlotById(id);return i<backendCatalog.size()&&backendCatalog[i].raster;}
constexpr bool isGpu(int id) noexcept{const auto i=backendSlotById(id);return i<backendCatalog.size()&&backendCatalog[i].gpu;}
constexpr bool isGi(int id) noexcept{const auto i=backendSlotById(id);return i<backendCatalog.size()&&backendCatalog[i].gi;}
constexpr bool isVulkan(int id) noexcept{return id==int(Backend::Vulkan);}
constexpr bool isLumaTrace(int id) noexcept{return id==int(Backend::LumaTrace);}
}

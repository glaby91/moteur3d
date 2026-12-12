// Diagnostic executable only: explicit rejection of Vulkan, never a fallback.
#include "../moteur3d_v17_render.h"
namespace cse::v17render {
BackendResult renderVulkanRaster(const Request&,const m3d::Camera&,const m3d::ShadowMap&) {
    BackendResult result;
    result.reason=L"Z Escargot 009 diagnostic is LT2/D3D11 only; Vulkan is not built into this executable.";
    return result;
}
}

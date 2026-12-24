#include "../engine/render/function_profile.h"
#include "moteur3d_v17_render.h"
#ifdef CSE_WARP_SPV_COMPUTE
#include "vulkan/compute/render_spirv.h"
#include <QCoreApplication>
#endif

namespace cse::v17render {

BackendResult renderD3D11Compute(const Request& request,const m3d::Camera& camera){
    cse::warp::profile::Scope functionTiming(cse::warp::profile::Stage::Compute);
    BackendResult result;
    m3d::releaseDirectX11NativeForCurrentThread();
    m3d::releaseVulkanDirectForCurrentThread();
    m3d::releaseVulkanPreviewForCurrentThread();
    const ComputeGiProfileSettings gi=computeGiProfileSettings(request.computeGiProfile);
#ifdef CSE_WARP_SPV_COMPUTE
    if(qEnvironmentVariable("CSE_WARP_COMPUTE_SPIRV")==QStringLiteral("1")){
        m3d::releaseCompute11SceneResources();
        const QString location=QCoreApplication::applicationDirPath()+QStringLiteral("/vulkan");
#ifdef _WIN32
        const std::filesystem::path shaderPath(location.toStdWString());
#else
        const std::filesystem::path shaderPath(location.toStdString());
#endif
        result.ok=m3d::vkcompute::renderSpirv(request.scene->renderScene,camera,
            request.width,request.height,result.pixels,result.stats,result.reason,
            shaderPath,gi.bounces,gi.samples);
        result.renderer=QStringLiteral("V17 Vulkan Compute SPIR-V — %1 rebonds, %2 échantillon(s)")
            .arg(gi.bounces).arg(gi.samples);
        return result;
    }
    m3d::vkcompute::releaseSpirv();
#endif
    result.ok=m3d::renderCompute11Preview(request.scene->renderScene,camera,
        request.width,request.height,result.pixels,result.stats,result.reason,
        gi.bounces,gi.samples,1);
    if(result.ok){
        const QString profile=request.computeGiProfile==ComputeGiProfile::Low
            ?QStringLiteral("Low Profile")
            :(request.computeGiProfile==ComputeGiProfile::HighEnd
                ?QStringLiteral("HighEnd Profile"):QStringLiteral("Premium Profile"));
        result.renderer=QStringLiteral("V17 D3D11 Compute — %1 — %2 rebonds, %3 échantillon(s)")
            .arg(profile).arg(gi.bounces).arg(gi.samples);
    }
    return result;
}

} // namespace cse::v17render


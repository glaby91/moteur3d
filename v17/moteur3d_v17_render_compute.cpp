#include "moteur3d_v17_render.h"

namespace cse::v17render {

BackendResult renderD3D11Compute(const Request& request,const m3d::Camera& camera){
    BackendResult result;
    m3d::releaseDirectX11NativeForCurrentThread();
    m3d::releaseVulkanDirectForCurrentThread();
    m3d::releaseVulkanPreviewForCurrentThread();
    const ComputeGiProfileSettings gi=computeGiProfileSettings(request.computeGiProfile);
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

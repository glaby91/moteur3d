#include "../engine/render/function_profile.h"
#include "moteur3d_v17_render.h"
#include "escargot_mode.h"
#include "escargot/snail_vision.h"
#include "vulkan/escargot_spirv/plan_session.h"

namespace cse::v17render {
namespace {
thread_local m3d::vulkan::escargotSpirv::PlanSession escargotSession;
thread_local std::weak_ptr<scenecompat::Runtime> ownershipScene;
thread_local uint64_t ownershipLayout=0;
BackendResult renderStandardVulkan(const Request& request,const m3d::Camera& camera,const m3d::ShadowMap& shadow){
    BackendResult result;const auto& scene=request.scene->renderScene;
    m3d::releaseDirectX11NativeForCurrentThread();
    if(request.directPresent){
        m3d::releaseVulkanPreviewForCurrentThread();
        result.ok=m3d::renderVulkanDirectPresent(scene,shadow,camera,request.width,request.height,
            reinterpret_cast<void*>(request.nativeHandle),result.stats,result.reason,
            request.sharedVulkanInstance,request.sharedVulkanSurface);
        if(!result.ok){
            const std::wstring nativeReason=result.reason;
            result.nativeFailure=QString::fromStdWString(nativeReason);
            m3d::releaseVulkanDirectForCurrentThread();result.reason.clear();
            result.ok=m3d::renderVulkanPreview(scene,shadow,camera,request.width,request.height,
                result.pixels,result.stats,result.reason);
            result.nativeFallback=result.ok;
            if(!result.ok){
                const std::wstring previewReason=result.reason;
                result.reason=L"Vulkan native presentation failed: "+nativeReason+
                    L"; Vulkan image preview also failed: "+previewReason;
            }
        }
    }else{
        m3d::releaseVulkanDirectForCurrentThread();
        result.ok=m3d::renderVulkanPreview(scene,shadow,camera,request.width,request.height,
            result.pixels,result.stats,result.reason);
    }
    return result;
}
void copyMetrics(const m3d::vulkan::escargotSpirv::PlanSession::Metrics& m,EscargotTelemetry& t){
    t.available=true;t.catalogue=m.catalogue;t.patches=m.patches;t.visible=m.visible;t.water=m.water;
    t.rays=m.rays;t.receivers=m.receivers;t.curved=m.curved;t.deferred=m.deferred;t.sources=m.sources;
    t.triangles=m.triangles;t.submittedTriangles=m.submittedTriangles;t.omitted=m.omitted;t.mini=m.mini;
    t.lightingSamples=m.lightingSamples;t.reused=m.reused;t.totalMs=m.totalMs;t.receiverMs=m.receiverMs;
    t.discoverMs=m.discoverMs;t.rankMs=m.rankMs;t.cullMs=m.cullMs;t.sortMs=m.sortMs;t.emitMs=m.emitMs;
    t.testedObjects=m.testedObjects;t.testedTriangles=m.testedTriangles;t.lockedKept=m.lockedKept;
    t.lockedLost=m.lockedLost;t.indexVisits=m.indexVisits;t.distanceExcluded=m.distanceExcluded;t.budgetCutoffs=m.budgetCutoffs;
    t.residentPlanSignature=m.residentPlanSignature;
    t.triangleLimit=m.triangleLimit;t.geodeCandidates=m.geodeCandidates;
    t.geodeSelected=m.geodeSelected;t.geodeNotSelected=m.geodeNotSelected;
    t.geodeReceivers=m.geodeReceivers;t.geodeSceneFacets=m.geodeSceneFacets;
    t.planKey=m.planKey;t.geodeProtection=m.geodeProtection;
}
BackendResult renderEscargotVulkan(const Request& request,const m3d::Camera& camera,const m3d::ShadowMap& shadow){
    BackendResult optical;
    if(!request.sceneDatabase){optical.reason=L"Z-Escargot-SPIR-V: scène sans base de données.";return optical;}
    auto& runtime=*request.scene;
    auto& scene=runtime.renderScene;
    // Ownership depends on triangle layout, not on rigid world transforms.
    // Validate it once per layout instead of scanning every triangle per frame.
    if(ownershipScene.lock()!=request.scene || ownershipLayout!=scene.gpuGeometryLayoutRevision ||
       scene.escargotReceiverIds.size()!=scene.obj.size()) {
        cse::warp::profile::Scope timing(cse::warp::profile::Stage::OpticalCatalogue);
        std::vector<uint32_t> owners;
        if(!m3d::escargot::objectMap(runtime,owners)) {
            optical.reason=L"Z-Escargot-SPIR-V: plages d’objets invalides.";return optical;
        }
        if(scene.escargotReceiverIds!=owners) {
            scene.escargotReceiverIds=std::move(owners);
            scene.markGpuGeometryChanged();escargotSession.reset();
        }
        ownershipScene=request.scene;ownershipLayout=scene.gpuGeometryLayoutRevision;
    }
    std::string planError;
    const bool ze2=EscargotConfig::read().ze2;
    if(!escargotSession.prepare(runtime,*request.sceneDatabase,planError,ze2)){
        optical.reason=QString::fromStdString(planError).toStdWString();return optical;
    }
    m3d::vulkan::escargotSpirv::PlanSession::Metrics metrics;
    const m3d::EscargotPacketBuild* packet=escargotSession.build(camera,shadow,request.width,request.height,metrics,planError);
    if(!packet){optical.reason=QString::fromStdString(planError).toStdWString();return optical;}
    m3d::releaseDirectX11NativeForCurrentThread();
    if(request.directPresent){
        m3d::releaseVulkanPreviewForCurrentThread();
        optical.ok=m3d::renderVulkanEscargotSpirvDirectPresent(scene,shadow,camera,request.width,request.height,
            reinterpret_cast<void*>(request.nativeHandle),*packet,optical.stats,optical.reason,
            request.sharedVulkanInstance,request.sharedVulkanSurface);
    }else{
        m3d::releaseVulkanDirectForCurrentThread();
        optical.ok=m3d::renderVulkanEscargotSpirvPreview(scene,shadow,camera,request.width,request.height,
            *packet,optical.pixels,optical.stats,optical.reason);
    }
    if(!optical.ok)return optical;
    if(request.snailVision)optical.snailMarkers=snail::collect(request,camera,*packet,metrics.reused);
    copyMetrics(metrics,optical.escargotTelemetry);
    optical.stats.rays=metrics.rays;optical.stats.primarySamples=metrics.rays;
    // This pass selects projected geometry; it does not trace rays. Report the
    // planner's real work counters so rays=0 is not mistaken for a stalled pass.
    optical.renderer=QStringLiteral("V17 Vulkan Raster — Z-Escargot-SPIR-V %1 — %2 récepteurs / %3 sources / %4 triangles / %5 visites / %6 omis / %7 courbes / %8 différés")
        .arg(ze2?QStringLiteral("016 (ZE2)"):QStringLiteral("008C"))
        .arg(packet->projectedRanges.size()).arg(metrics.sources).arg(metrics.triangles)
        .arg(metrics.indexVisits).arg(metrics.omitted).arg(metrics.curved).arg(metrics.deferred);
    return optical;
}
}
BackendResult renderVulkanRaster(const Request& request,const m3d::Camera& camera,const m3d::ShadowMap& shadow){
    cse::warp::profile::Scope functionTiming(cse::warp::profile::Stage::Vulkan);
    if(!request.escargot){escargotSession.reset();return renderStandardVulkan(request,camera,shadow);}
    BackendResult optical=renderEscargotVulkan(request,camera,shadow);
    if(optical.ok)return optical;
    const std::wstring opticalReason=optical.reason;
    m3d::releaseVulkanDirectForCurrentThread();m3d::releaseVulkanPreviewForCurrentThread();
    BackendResult fallback=renderStandardVulkan(request,camera,shadow);
    if(fallback.ok){
        fallback.featureFallback=true;
        fallback.featureFailure=QString::fromStdWString(opticalReason);
    }else{
        const std::wstring fallbackReason=fallback.reason;
        fallback.reason=L"Z-Escargot-SPIR-V Vulkan: "+opticalReason+L"; raster Vulkan standard: "+fallbackReason;
    }
    return fallback;
}
} // namespace cse::v17render

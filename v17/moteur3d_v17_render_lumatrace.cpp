#include "../engine/render/function_profile.h"
#include "moteur3d_v17_render.h"
#include "escargot_mode.h"
#include "escargot/snail_vision.h"
#include "telemetry/escargot_snapshot.h"
#ifdef _WIN32
#include "escargot/gpu_packet.h"
#include "escargot/runtime.h"
#include "escargot/object_projected.h"
#include <chrono>
#include <cstdlib>
#include <cstring>
#endif

namespace cse::v17render {

bool prepareEscargotScene(scenecompat::Runtime& runtime){
#ifdef _WIN32
    std::vector<uint32_t> owners;
    if(!m3d::escargot::objectMap(runtime,owners))return false;
    runtime.renderScene.escargotReceiverIds=std::move(owners);
    runtime.renderScene.markGpuGeometryChanged();
    return true;
#else
    (void)runtime;
    return false;
#endif
}

#ifdef _WIN32
namespace {
namespace e=m3d::escargot;
// Cache immutable catalogue/BVH references only; never reuse an optical image.
// The request owns both inputs for the entire frame. Weak keys prevent holding
// an obsolete large scene in the render worker after a scene switch.
struct ExplorationSession {
    std::weak_ptr<scenecompat::Runtime> runtime;
    std::weak_ptr<const scenecompat::Database> database;
    uint64_t revision=0;
    bool gpuResident=true,adaptive=false,atlas=false,ze2=false;
    int temporalOverride=-1, atomicOverride=-1;
    std::unique_ptr<e::Prepared> prepared;
    std::vector<uint32_t> objectReceivers;
    std::shared_ptr<e::projected::Session> projected;
};
BackendResult renderEscargotF16(const Request& request,const m3d::Camera& camera,
                               const m3d::ShadowMap& shadow,bool rasterBackend=false){
    cse::warp::profile::Scope functionTiming(cse::warp::profile::Stage::OpticalRender);
    BackendResult result;
    const QString backendLabel=rasterBackend?QStringLiteral("V17 D3D11 Raster — HLSL"):QStringLiteral("V17 LumaTrace BVH4 — HLSL");
    const auto start=std::chrono::steady_clock::now();
    const auto& rt=*request.scene;
    const auto& scene=rt.renderScene;
    if(!request.sceneDatabase||scene.escargotReceiverIds.size()!=scene.obj.size()){
        result.reason=L"Escargot: missing exact receiver ownership or authored scene.";
        return result;
    }
    // Identical resident reflection path and packet construction to validated G.
    thread_local ExplorationSession session;
    e::Options opt;
    opt.rayBudget=4096;
    const auto config=EscargotConfig::read();
    const auto& opticalOptions=cse::warp::optical::currentOptions();
    const bool gpuResident=config.gpuResident, adaptive=config.adaptive;
    const bool sameSettings=session.ze2==config.ze2&&session.atlas==config.atlas&&
        session.adaptive==adaptive&&session.gpuResident==gpuResident&&
        session.temporalOverride==opticalOptions.ze2Temporal&&
        session.atomicOverride==opticalOptions.ze2AtomicSources;
    const bool sameScene=session.runtime.lock()==request.scene&&
        session.database.lock()==request.sceneDatabase;
    std::shared_ptr<e::projected::Session> previous;
    if(!sameSettings||!sameScene||session.revision!=scene.gpuCacheRevision){
        if(sameSettings&&sameScene)previous=session.projected;
        session.prepared.reset();session.projected.reset();
        session.runtime=request.scene;session.database=request.sceneDatabase;
        session.revision=scene.gpuCacheRevision;
        session.gpuResident=gpuResident;session.adaptive=adaptive;session.atlas=config.atlas;
        session.ze2=config.ze2;session.objectReceivers.clear();
        session.temporalOverride=opticalOptions.ze2Temporal;
        session.atomicOverride=opticalOptions.ze2AtomicSources;
    }
    QString objectFailure;
    if(!config.objectGpu&&!config.legacy){
        if(!session.projected) {
            cse::warp::profile::Scope timing(cse::warp::profile::Stage::OpticalCatalogue);
            if(previous&&e::projected::Session::canRefresh(*previous,rt)) {
                cse::warp::profile::Scope refreshTiming(cse::warp::profile::Stage::OpticalCatalogueRefresh);
                auto refreshed=std::make_shared<e::projected::Session>(*previous,rt);
                if(refreshed->valid())session.projected=std::move(refreshed);
            }
            if(!session.projected) {
                cse::warp::profile::Scope buildTiming(cse::warp::profile::Stage::OpticalCatalogueBuild);
                session.projected=std::make_shared<e::projected::Session>(rt,*request.sceneDatabase,gpuResident,adaptive,config.atlas,config.ze2,128u,true,true);
            }
        }
        if(!session.projected->valid()){result.reason=L"Object006 invalid catalogue";return result;}
        e::projected::Metrics m;
        const bool async=!rasterBackend&&request.lt2PrepEnabled&&request.directPresent&&adaptive&&request.lt2VisibilityExchange;
        const auto* optical=async&&request.lt2Prepared&&m3d::lt2::sameCamera(request.lt2Prepared->value.camera,camera)
            ?request.lt2Prepared->value.optical.get():nullptr;
        const auto& plan=[&]() -> const auto& {
            cse::warp::profile::Scope timing(cse::warp::profile::Stage::OpticalPlan);
            return session.projected->build(camera,shadow,request.width,request.height,m,async,optical);
        }();
        // Publish only after N's history is committed. The worker reads
        // immutable catalogue vectors and copied locks, not mutable Session state.
        if(async){
            try {request.lt2VisibilityExchange->publishOptical(session.projected->nextRankProvider(session.projected));}
            catch(...) {request.lt2VisibilityExchange->publishOptical({});}
        }
        m3d::EscargotBuildTiming timing;
        if(request.directPresent)
            result.ok=rasterBackend
                ?m3d::renderD3D11EscargotGpuBuiltNative(scene,rt.lumaTraceBvh4,shadow,camera,request.width,request.height,reinterpret_cast<void*>(request.nativeHandle),plan,result.stats,timing,result.reason)
                :m3d::renderLumaTraceEscargotGpuBuiltNative(scene,rt.lumaTraceBvh4,shadow,camera,request.width,request.height,reinterpret_cast<void*>(request.nativeHandle),plan,result.stats,timing,result.reason);
        else
            result.ok=rasterBackend
                ?m3d::renderD3D11EscargotGpuBuiltPreview(scene,rt.lumaTraceBvh4,shadow,camera,request.width,request.height,plan,result.pixels,result.stats,timing,result.reason)
                :m3d::renderLumaTraceEscargotGpuBuiltPreview(scene,rt.lumaTraceBvh4,shadow,camera,request.width,request.height,plan,result.pixels,result.stats,timing,result.reason);
        if(!result.ok)return result; // Never silently switch to per-pixel BVH4.
        session.projected->recordPerformance(plan.projectedKey,m,result.stats.zMemoryGpuTiming);
        if(!request.directPresent&&result.stats.gpuTimingValid)
            session.projected->recordOffscreenGpu(plan.projectedKey,result.stats.gpuTotalMs);
        if(request.snailVision)result.snailMarkers=snail::collect(request,camera,plan,m.reused);
        result.escargotTelemetry=cse::telemetry::projectedMetrics(m);
        result.escargotTelemetry.asyncRankHits=m.asyncRankHits;
        result.stats.rays=m.rays;result.stats.primarySamples=m.rays;
        result.stats.ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        QString mode=config.label();
        if(config.sharedLight){
            const auto& profile=result.stats.escProfile;
            if(profile.cacheHit)mode+=QStringLiteral(" (cache)");
            else if(!profile.ze2LightGroups)mode=QStringLiteral("Z Escargot 2 (ZE2) — éclairage direct sur cette image");
        }
        result.renderer=QStringLiteral("%1 — %2 — %3 — rays %4 / tri %5 / omitted %6 / deferred %7")
            .arg(backendLabel).arg(mode)
            .arg(request.directPresent?QStringLiteral("Direct GPU (swapchain)"):QStringLiteral("Qt (QImage)"))
            .arg(m.rays).arg(m.triangles).arg(m.omitted).arg(m.deferred+m.curved);
        if(!m.receivers)result.renderer+=QStringLiteral(" — catalogue %1 / patches %2 / visible %3").arg(m.catalogue).arg(m.patches).arg(m.visible);
        return result;
    }
    if(config.objectGpu){
        if(session.objectReceivers.empty()){session.objectReceivers.assign(size_t(rt.objects.size())+1,0);for(const auto& c:e::staticCandidates(rt,*request.sceneDatabase,e::Mode::Reflection)){if(size_t(c.object)>=session.objectReceivers.size()){session.objectReceivers.clear();result.reason=L"Escargot: invalid receiver index.";return result;}session.objectReceivers[c.object]=1;}}
        m3d::EscargotPacketBuild plan;plan.rasterDirect=true;plan.rasterReceivers=session.objectReceivers;
        m3d::EscargotBuildTiming timing;
        if(request.directPresent)
            result.ok=rasterBackend
                ?m3d::renderD3D11EscargotGpuBuiltNative(scene,rt.lumaTraceBvh4,shadow,camera,request.width,request.height,reinterpret_cast<void*>(request.nativeHandle),plan,result.stats,timing,result.reason)
                :m3d::renderLumaTraceEscargotGpuBuiltNative(scene,rt.lumaTraceBvh4,shadow,camera,request.width,request.height,reinterpret_cast<void*>(request.nativeHandle),plan,result.stats,timing,result.reason);
        else
            result.ok=rasterBackend
                ?m3d::renderD3D11EscargotGpuBuiltPreview(scene,rt.lumaTraceBvh4,shadow,camera,request.width,request.height,plan,result.pixels,result.stats,timing,result.reason)
                :m3d::renderLumaTraceEscargotGpuBuiltPreview(scene,rt.lumaTraceBvh4,shadow,camera,request.width,request.height,plan,result.pixels,result.stats,timing,result.reason);
        if(result.ok&&!result.stats.zReflectActive&&(request.directPresent?result.stats.readbackBufferCount==0:result.pixels.size()==size_t(request.width)*request.height)){
            result.stats.ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            result.renderer=backendLabel+QStringLiteral(" — Z Escargot Object 004 — %1").arg(request.directPresent?QStringLiteral("Direct GPU (swapchain)"):QStringLiteral("Qt (QImage)"));
            return result;
        }
        objectFailure=QString::fromStdWString(result.reason);
        if(objectFailure.isEmpty())objectFailure=QStringLiteral("Object004 output failed presentation validation");
        result=BackendResult{};
    }
    e::ResidentStats resident;
    if(!session.prepared) {
        cse::warp::profile::Scope timing(cse::warp::profile::Stage::OpticalCatalogue);
        session.prepared=std::make_unique<e::Prepared>(rt,*request.sceneDatabase,opt.mode);
    }
    auto frame=session.prepared->frame(camera,request.width,request.height,opt,false,true,true,nullptr,&resident);
    if(!frame.ok){result.reason=QString::fromStdString(frame.error).toStdWString();return result;}
    auto plan=e::planGpuBuild(frame,scene,rt.objects.size(),16,true);
    if(!plan.ok){result.reason=QString::fromStdString(plan.error).toStdWString();return result;}
    plan.native.capturePacket=false;
    m3d::EscargotBuildTiming timing;
    if(request.directPresent){
        result.ok=rasterBackend
            ?m3d::renderD3D11EscargotGpuBuiltNative(scene,rt.lumaTraceBvh4,shadow,camera,
                request.width,request.height,reinterpret_cast<void*>(request.nativeHandle),plan.native,result.stats,timing,result.reason)
            :m3d::renderLumaTraceEscargotGpuBuiltNative(scene,rt.lumaTraceBvh4,shadow,camera,
                request.width,request.height,reinterpret_cast<void*>(request.nativeHandle),plan.native,result.stats,timing,result.reason);
    }else{
        result.ok=rasterBackend
            ?m3d::renderD3D11EscargotGpuBuiltPreview(scene,rt.lumaTraceBvh4,shadow,camera,
                request.width,request.height,plan.native,result.pixels,result.stats,timing,result.reason)
            :m3d::renderLumaTraceEscargotGpuBuiltPreview(scene,rt.lumaTraceBvh4,shadow,camera,
                request.width,request.height,plan.native,result.pixels,result.stats,timing,result.reason);
    }
    if(result.ok&&(result.stats.zReflectActive||(request.directPresent?
        result.stats.readbackBufferCount!=0:result.pixels.size()!=size_t(request.width)*size_t(request.height)))){
        result.ok=false;
        result.reason=L"Escargot: unexpected secondary camera or incomplete frame.";
    }
    result.stats.ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    if(result.ok)result.renderer=backendLabel+QStringLiteral(" — Z Escargot G F16 — %1")
        .arg(request.directPresent?QStringLiteral("Direct GPU (swapchain)"):QStringLiteral("Qt (QImage)"));
    if(result.ok&&!objectFailure.isEmpty())result.renderer+=QStringLiteral(" — secours Object 004 : ")+objectFailure;
    return result;
}
} // namespace
#endif

BackendResult renderD3D11EscargotRaster(const Request& request,const m3d::Camera& camera,
                                        const m3d::ShadowMap& shadow){
    BackendResult result;
#ifdef _WIN32
    if(!request.scene){result.reason=L"Escargot D3D11: scène absente.";return result;}
    if(!request.scene->lumaTraceBvhError.isEmpty()){result.reason=request.scene->lumaTraceBvhError.toStdWString();return result;}
    if(request.scene->lumaTraceBvh4.nodes.empty()){result.reason=L"Escargot D3D11: BVH4 absent.";return result;}
    m3d::releaseVulkanDirectForCurrentThread();
    m3d::releaseVulkanPreviewForCurrentThread();
    return renderEscargotF16(request,camera,shadow,true);
#else
    (void)request;(void)camera;(void)shadow;
    result.reason=L"Escargot D3D11 disponible uniquement sous Windows.";
    return result;
#endif
}

BackendResult renderLumaTrace(const Request& request,const m3d::Camera& camera,
                              const m3d::ShadowMap& shadow){
    BackendResult result;
    const auto& snapshot=*request.scene;
    const auto& scene=snapshot.renderScene;
#ifdef _WIN32
    // Scoped bridge to the native renderer; only the permanent submission
    // thread sets it. The CPU worker never touches the immediate context.
    struct ProfileScope {
        int previous;
        explicit ProfileScope(int profile):previous(m3d::setLumaTraceProfileForCurrentThread(profile)){}
        ~ProfileScope(){m3d::setLumaTraceProfileForCurrentThread(previous);}
    } profileScope(request.lumaProfile);
    const auto expected=cse::lt2::CameraKey::from(request.cameraPose,request.width,request.height,request.generation,
        request.lt2Prepared?request.lt2Prepared->key.catalogue:nullptr,
        request.lt2Prepared?request.lt2Prepared->key.optical:nullptr,request.lumaProfile);
    const m3d::lt2::FrameContext preparation{
        request.lt2VisibilityExchange.get(),
        request.lt2Prepared&&request.lt2Prepared->key==expected?&request.lt2Prepared->value:nullptr};
    struct PreparationScope {
        explicit PreparationScope(const m3d::lt2::FrameContext* p){m3d::lt2::setFrameContext(p);}
        ~PreparationScope(){m3d::lt2::setFrameContext(nullptr);}
    } preparationScope(request.lt2PrepEnabled&&request.directPresent&&preparation.exchange?&preparation:nullptr);
#endif

    m3d::releaseVulkanDirectForCurrentThread();
    m3d::releaseVulkanPreviewForCurrentThread();
    if(!snapshot.lumaTraceBvhError.isEmpty()){
        result.reason=snapshot.lumaTraceBvhError.toStdWString();
    }else if(snapshot.lumaTraceBvh4.nodes.empty()){
        result.reason=L"Le BVH4 LumaTrace n’a pas été construit pour cette scène.";
    }
#ifdef _WIN32
    else if(request.escargot&&request.lumaProfile!=1){
        if(!request.directPresent)m3d::releaseDirectX11NativeForCurrentThread();
        result=renderEscargotF16(request,camera,shadow);
        if(!result.ok){
            const std::wstring opticalError=result.reason;
            if(request.directPresent){
                // If native Escargot presentation fails, retry the same HLSL
                // renderer through QImage. Never replace an Escargot failure
                // with the Z Reflect renderer.
                m3d::releaseDirectX11NativeForCurrentThread();
                Request preview=request;preview.directPresent=false;
                BackendResult previewResult=renderEscargotF16(preview,camera,shadow);
                previewResult.nativeFailure=QString::fromStdWString(opticalError);
                if(previewResult.ok){
                    previewResult.nativeFallback=true;
                    return previewResult;
                }
                const std::wstring previewError=previewResult.reason;
                previewResult.reason=L"Z Escargot HLSL natif : "+opticalError+
                    L"; aperçu Qt : "+previewError;
                result=std::move(previewResult);
            }else{
                result.reason=L"Z Escargot HLSL LumaTrace : "+opticalError;
            }
        }
    }
#endif
    else if(request.directPresent){
        result.ok=m3d::renderLumaTraceNative(scene,snapshot.lumaTraceBvh4,shadow,camera,
            request.width,request.height,reinterpret_cast<void*>(request.nativeHandle),
            result.stats,result.reason);
        if(!result.ok){
            const std::wstring nativeReason=result.reason;
            result.nativeFailure=QString::fromStdWString(nativeReason);
            m3d::releaseDirectX11NativeForCurrentThread();
            result.reason.clear();
            result.ok=m3d::renderLumaTracePreview(scene,snapshot.lumaTraceBvh4,shadow,camera,
                request.width,request.height,result.pixels,result.stats,result.reason);
            result.nativeFallback=result.ok;
            if(!result.ok){
                const std::wstring previewReason=result.reason;
                result.reason=L"LumaTrace DXGI natif en échec : "+nativeReason+
                    L" ; aperçu LumaTrace également en échec : "+previewReason;
            }
        }
    }else{
        m3d::releaseDirectX11NativeForCurrentThread();
        result.ok=m3d::renderLumaTracePreview(scene,snapshot.lumaTraceBvh4,shadow,camera,
            request.width,request.height,result.pixels,result.stats,result.reason);
    }
    return result;
}

} // namespace cse::v17render

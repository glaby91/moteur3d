#include "moteur3d_v17_render.h"
#ifdef CSE_WARP_SPV_COMPUTE
#include "vulkan/compute/render_spirv.h"
#endif
#include "backends/owned_pixel_image.h"
#include "escargot/snail_vision.h"
#include "weather/solar_cycle.h"
#include "backends/resource_lifecycle.h"
#include "backends/backend_camera_policy.h"

#include <QDateTime>
#include <QFile>
#include <QIODevice>
#include <QThread>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <cmath>
#include <limits>
#include <exception>
#include <new>
#include <thread>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#endif

namespace cse::v17render {
#ifdef CSE_NRU012
Result renderNru012(const Request&,Result);
void releaseNru012();
#endif

std::shared_ptr<const m3d::ShadowMap> getOrBuildShadow(
    const Request& request,double* buildMilliseconds,bool profileRasterBuild,bool* reused,Result* result){
    if(buildMilliseconds)*buildMilliseconds=0.0;
    if(reused)*reused=false;
    if(!request.shadowCache||!request.scene)return {};
    auto& cache=*request.shadowCache;
    std::lock_guard<std::mutex> lock(cache.mutex);
    const auto& renderScene=request.scene->renderScene;
    const auto revision=renderScene.gpuCacheRevision;
    const bool async=request.lt2PrepEnabled&&isLumaTrace(request.backend)&&request.directPresent;
    // Keep at most one alternate immutable map and one in-flight job.
    // Wait only when the exact requested map is already being built.
    if(cache.prefetch.valid()){
        const bool needed=async&&cache.pendingKey.matches(request.scene,request.shadowHour,revision);
        if(needed||cache.prefetch.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            const auto start=std::chrono::steady_clock::now();
            try{
                auto entry=cache.prefetch.get();
                if(entry.shadow&&entry.scene.lock()==request.scene&&entry.revision==revision){
                    cache.alternate=std::move(entry);
                    if(needed&&result){result->shadowPrefetchHit=true;result->shadowPrefetchComputeMs=cache.alternate.computeMs;
                        result->shadowPrefetchWaitMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();}
                }
            }catch(...){ /* exact normal build below */ }
            cache.pendingKey={};
        }
    }
    const auto launchPrefetch=[&]{
        const float h=request.shadowPrefetchHour;
        if(!async||!std::isfinite(h)||h<0.f||h>=24.f||h==request.shadowHour||cache.prefetch.valid()||
           (cache.alternate.shadow&&cache.alternate.matches(request.scene,h,revision)))return;
        const auto scene=request.scene;
        const auto solar=cse::weather::solarMotion(h,scene->solarPolicy);
        cache.pendingKey={scene,{},h,revision,0};
        try{
            cache.prefetch=std::async(std::launch::async,[scene,h,revision,solar]{
#ifdef _WIN32
                SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
#endif
                const auto started=std::chrono::steady_clock::now();
                m3d::Stats st;
                auto map=std::make_shared<m3d::ShadowMap>(m3d::buildShadowLimited(scene->renderScene,st,
                    m3d::V{solar.east,solar.up,solar.north},1));
                m3d::stampImmutableShadow(*map);
                return ShadowEntry{scene,std::move(map),h,revision,std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now()-started).count()};
            });
        }catch(...){cache.pendingKey={};}
    };
    if(cache.scene.lock()==request.scene&&cache.hour==request.shadowHour&&cache.contentRevision==revision&&cache.shadow){
        if(reused)*reused=true;launchPrefetch();return cache.shadow;
    }
    if(async&&cache.alternate.shadow&&cache.alternate.matches(request.scene,request.shadowHour,revision)){
        auto entry=std::move(cache.alternate);
        cache.alternate={cache.scene,cache.shadow,cache.hour,cache.contentRevision,0};
        cache.scene=request.scene;cache.hour=request.shadowHour;cache.contentRevision=revision;cache.shadow=std::move(entry.shadow);
        if(reused)*reused=true;
        if(result){result->shadowPrefetchHit=true;result->shadowPrefetchComputeMs=entry.computeMs;}
        launchPrefetch();return cache.shadow;
    }

    m3d::Stats shadowStats;
    const auto start=std::chrono::steady_clock::now();
    const auto solar=cse::weather::solarMotion(request.shadowHour,request.scene->solarPolicy);
    auto shadow=std::make_shared<m3d::ShadowMap>(
        m3d::buildShadow(renderScene,shadowStats,m3d::V{solar.east,solar.up,solar.north}));
    m3d::stampImmutableShadow(*shadow);
    const double elapsed=std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now()-start).count();
    if(buildMilliseconds)*buildMilliseconds=elapsed;

    if(profileRasterBuild){
        const QByteArray profilePath=qgetenv("CSE_WARP_VK_SHADOW_PROFILE");
        if(!profilePath.isEmpty()){
            QFile log(QString::fromLocal8Bit(profilePath));
            if(log.open(QIODevice::WriteOnly|QIODevice::Append|QIODevice::Text)){
                const QString backend=isVulkan(request.backend)
                    ?QStringLiteral("Vulkan"):QStringLiteral("DX11");
                const QString line=QStringLiteral(
                    "%1,shadow_build_ms=%2,solar_hour=%3,shadow_bin=%4,backend=%5\n")
                    .arg(QDateTime::currentMSecsSinceEpoch())
                    .arg(elapsed,0,'f',3)
                    .arg(request.renderHour,0,'f',5)
                    .arg(request.shadowHour,0,'f',2)
                    .arg(backend);
                log.write(line.toUtf8());
            }
        }
    }
    if(async&&cache.scene.lock()==request.scene&&cache.contentRevision==revision&&cache.shadow)
        cache.alternate={cache.scene,cache.shadow,cache.hour,cache.contentRevision,0};
    cache.scene=request.scene;
    cache.hour=request.shadowHour;
    cache.contentRevision=renderScene.gpuCacheRevision;
    cache.shadow=shadow;
    launchPrefetch();
    return shadow;
}


namespace {

bool currentRequest(const Request& request) noexcept {
    return request.serial&&request.serial->load(std::memory_order_relaxed)==request.generation;
}
void switchResources(int backend){
    // Production renderPool has one permanent worker. DX11 and LumaTrace
    // deliberately share their context; only evict when leaving that family.
    thread_local ResourceFamily previous=ResourceFamily::None;
    const auto next=resourceFamily(backend);
    const auto release=releaseOnSwitch(previous,next);
    if(release.dx)m3d::releaseDirectX11ResourcesForCurrentThread();
    if(release.compute){
        m3d::releaseCompute11SceneResources();
#ifdef CSE_WARP_SPV_COMPUTE
        m3d::vkcompute::releaseSpirv();
#endif
    }
    if(release.vulkan){
        m3d::releaseVulkanDirectForCurrentThread();
        m3d::releaseVulkanPreviewForCurrentThread();
    }
    previous=next;
}

struct RenderWork {
    m3d::Stats stats;
    std::vector<uint32_t> pixels;
    double shadowBuildMs=0.0;
    bool wantGpu=false;
    bool raster=false;
    bool globalIllumination=false;
    bool vulkan=false;
    bool lumaTrace=false;
    bool ok=false;
};

void initializeResult(const Request& request,Result& result){
    result.requestStamp=request.requestStamp;
    result.lt2PrepEnabled=request.lt2PrepEnabled;
    result.lt2PrepCounters=request.lt2PrepCounters;
    result.cameraPose=request.cameraPose;
    result.telemetryWidth=request.width;result.telemetryHeight=request.height;
    result.telemetryHour=request.renderHour;result.telemetryShadowHour=request.shadowHour;
    result.telemetryEscargot=request.escargot;result.telemetryEdgeAA=request.edgeAA;
    result.telemetryProgressive=request.progressive;result.telemetryDenoise=request.denoise||request.denoiseDirect;
    result.telemetrySamples=request.sampleCount;result.telemetryBounces=request.maxBounces;
    result.generation=request.generation;
    result.backendIndex=request.backend;
    result.lumaProfile=request.lumaProfile;
    result.nativeWindowDetails=request.nativeWindowDetails;
    result.skyCompositing=isRaster(request.backend);
    result.renderThread=reinterpret_cast<quintptr>(QThread::currentThreadId());
#if defined(_WIN32)
    if(!result.nativeWindowDetails.isEmpty())
        result.nativeWindowDetails+=QStringLiteral(" renderThreadWin32=%1 renderThreadQt=0x%2")
            .arg(GetCurrentThreadId())
            .arg(QString::number(qulonglong(result.renderThread),16));
#endif
}

bool validateRequest(const Request& request,Result& result){
    const auto finite=[](const m3d::V& v){
        return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);
    };
    const bool dimensions=request.width>0&&request.height>0&&
        uint64_t(request.width)*uint64_t(request.height)<=
            uint64_t(std::numeric_limits<int>::max())/sizeof(uint32_t);
    if(request.scene&&request.serial&&dimensions&&
       validBackend(request.backend)&&request.sampleCount>0&&
       std::isfinite(request.renderHour)&&std::isfinite(request.shadowHour)&&
       std::isfinite(request.cameraPose.fov)&&finite(request.cameraPose.eye)&&
       finite(request.cameraPose.target)&&cse::backends::validCameraDirection(
           request.cameraPose.eye.x,request.cameraPose.eye.y,request.cameraPose.eye.z,
           request.cameraPose.target.x,request.cameraPose.target.y,request.cameraPose.target.z))return true;
    result.error=QStringLiteral("Paramètres de rendu incomplets.");
    return false;
}

void configureRenderWork(const Request& request,RenderWork& work){
    work.wantGpu=isGpu(request.backend);
    work.raster=isRaster(request.backend);
    work.globalIllumination=isGi(request.backend);
    work.vulkan=isVulkan(request.backend);
    work.lumaTrace=isLumaTrace(request.backend);
}

bool dispatchRaster(const Request& request,const m3d::Camera& camera,
                    const m3d::ShadowMap& shadow,BackendResult& backend){
    switch(static_cast<Backend>(request.backend)){
    case Backend::LumaTrace: backend=renderLumaTrace(request,camera,shadow);return true;
    case Backend::Vulkan: backend=renderVulkanRaster(request,camera,shadow);return true;
    case Backend::D3D11Raster: backend=renderD3D11Raster(request,camera,shadow);return true;
    default:return false;
    }
}

QString rasterDescription(const RenderWork& work,bool direct){
    if(work.lumaTrace)return direct
        ?QStringLiteral("V17 LumaTrace BVH4 — Direct GPU (swapchain)")
        :QStringLiteral("V17 LumaTrace BVH4 — affichage Qt (QImage)");
    if(work.vulkan)return direct
        ?QStringLiteral("V17 Vulkan Raster — Direct GPU (swapchain)")
        :QStringLiteral("V17 Vulkan Raster — affichage Qt (QImage)");
    return direct
        ?QStringLiteral("V17 D3D11 Raster — Direct GPU (swapchain)")
        :QStringLiteral("V17 D3D11 Raster — affichage Qt (QImage)");
}

void collectGpuResult(BackendResult& backend,RenderWork& work){
    work.ok=backend.ok;
    work.stats=backend.stats;
    work.pixels=std::move(backend.pixels);
}

void collectRasterPresentation(const Request& request,BackendResult& backend,
                               Result& result,const RenderWork& work){
    if(backend.escargotTelemetry.available)
        result.escargotTelemetry=backend.escargotTelemetry;
    result.snailMarkers=std::move(backend.snailMarkers);
    result.nativeFailure=std::move(backend.nativeFailure);
    result.nativeFallback=backend.nativeFallback;
    result.featureFallback=backend.featureFallback;
    result.featureFailure=std::move(backend.featureFailure);
    result.directPresented=work.ok&&request.directPresent&&!result.nativeFallback;
    if(!work.ok)return;
    result.renderer=backend.renderer.isEmpty()
        ?rasterDescription(work,result.directPresented):std::move(backend.renderer);
    if(!work.vulkan&&!work.lumaTrace&&m3d::rasterHybridLightingEnabled())
        result.renderer+=m3d::rasterGiCacheLoaded()
            ?QStringLiteral(" — GI transport pré-calculée")
            :QStringLiteral(" — sondes approximatives (sans table GI)");
}

void reportGpuFailure(const BackendResult& backend,Result& result,const RenderWork& work){
#ifdef CSE_WARP_SPV_COMPUTE
    if(!work.raster&&qEnvironmentVariable("CSE_WARP_COMPUTE_SPIRV")==QStringLiteral("1")){
        result.error=QStringLiteral("Échec du rendu Vulkan Compute SPIR-V : %1. Aucun basculement automatique.")
            .arg(QString::fromStdWString(backend.reason));
        result.renderer=QStringLiteral("V17 Vulkan Compute SPIR-V — erreur");
        return;
    }
#endif
    result.error=QStringLiteral(
        "Échec du rendu GPU %1 : %2. Aucun basculement automatique vers le CPU.")
        .arg(work.lumaTrace?QStringLiteral("LumaTrace BVH4"):
             (work.vulkan?QStringLiteral("Vulkan"):QStringLiteral("DirectX11")))
        .arg(QString::fromStdWString(backend.reason));
    result.renderer=work.lumaTrace?QStringLiteral("V17 LumaTrace BVH4 — erreur"):
        (work.vulkan?QStringLiteral("V17 Vulkan — erreur")
                   :QStringLiteral("V17 GPU D3D11 — erreur"));
}

bool renderGpuBackend(const Request& request,const m3d::Camera& camera,
                      Result& result,RenderWork& work){
    if(!work.wantGpu)return true;
    if(!currentRequest(request))return false;
    BackendResult backend;
    if(work.raster){
        const auto shadow=getOrBuildShadow(request,&work.shadowBuildMs,true,nullptr,&result);
        if(!shadow){
            result.error=QStringLiteral("Impossible de préparer les ombres de la scène.");
            return false;
        }
        if(!currentRequest(request))return false;
        if(!dispatchRaster(request,camera,*shadow,backend)){
            result.error=QStringLiteral("Backend raster non reconnu.");
            return false;
        }
        collectGpuResult(backend,work);
        collectRasterPresentation(request,backend,result,work);
    }else{
        backend=renderD3D11Compute(request,camera);
        collectGpuResult(backend,work);
        result.renderer=std::move(backend.renderer);
    }
    if(!work.ok){
        result.telemetryStats=work.stats;
        result.telemetryShadowBuildMs=work.shadowBuildMs;
        reportGpuFailure(backend,result,work);
    }
    return work.ok;
}

bool renderCpuBackend(const Request& request,const m3d::Camera& camera,
                       Result& result,RenderWork& work){
    if(work.ok){
        result.gpu=true;
        return true;
    }
    // Never enter the CPU renderer following a GPU failure.
    if(work.wantGpu||!currentRequest(request))return false;
    bool shadowReused=false;
    // Cache lookup and reuse reporting are one transaction, not two locks.
    const auto shadow=getOrBuildShadow(request,&work.shadowBuildMs,false,&shadowReused);
    if(!shadow){
        result.error=QStringLiteral("Impossible de préparer les ombres de la scène.");
        return false;
    }
    if(!currentRequest(request))return false;
    BackendResult cpu=renderCpu(request,camera,*shadow,shadowReused);
    if(cpu.cancelled||request.serial->load()!=request.generation)return false;
    if(!cpu.ok){
        result.error=QString::fromStdWString(cpu.reason);
        if(result.error.isEmpty())result.error=QStringLiteral("Échec du rendu CPU.");
        return false;
    }
    if(work.globalIllumination){
        result.image=std::move(cpu.image);
        result.renderer=std::move(cpu.renderer);
        result.telemetryStats=cpu.stats;
        result.telemetryShadowBuildMs=work.shadowBuildMs;
        result.milliseconds=cpu.milliseconds+work.shadowBuildMs;
        return false; // GI already produced its final QImage.
    }
    work.stats=cpu.stats;
    work.pixels=std::move(cpu.pixels);
    result.renderer=std::move(cpu.renderer);
    return true;
}

Result finalizeResult(const Request& request,Result result,RenderWork& work){
    result.telemetryStats=work.stats;result.telemetryShadowBuildMs=work.shadowBuildMs;
    result.milliseconds=work.stats.ms+work.shadowBuildMs;
    result.lumaTrace2Pending=work.stats.lumaTrace2Pending;
    if(isLumaTrace(request.backend)&&work.stats.gpu){
        if(work.stats.lumaTrace15Enabled)result.renderer+=(request.lumaProfile==25
            ?QStringLiteral(" — LT2.5 / V15 / MEMORY 004 — %1 charts / %2 triangles")
            :QStringLiteral(" — LT2 V15 / MEMORY 004 — %1 charts / %2 triangles"))
                .arg(work.stats.lumaTrace15Charts).arg(work.stats.lumaTrace15Mapped);
        else if(work.stats.lumaTrace2Enabled)result.renderer+=QStringLiteral(" — LT2 legacy");
        else result.renderer+=QStringLiteral(" — LT1");
    }
    result.zReflectActive=work.stats.zReflectActive;
    result.zReflectTotal=work.stats.zReflectTotal;result.zReflectDeferred=work.stats.zReflectDeferred;
    result.zReflectSelectUs=work.stats.zReflectSelectUs;result.zReflectEnabled=work.stats.zReflectEnabled;
    if(request.backend==int(Backend::D3D11Raster)&&qgetenv("CSE_WARP_NRU_DX11")=="1"){
        result.renderer+=work.stats.geometryPreparationEnabled?QStringLiteral(" — NRU013 dictionnaire indexé"):QStringLiteral(" — NRU013 flux original");
    }
    result.renderer+=QStringLiteral(" — %1×%2").arg(request.width).arg(request.height);
    if(result.nativeFallback){
        result.renderer+=work.vulkan
            ?QStringLiteral(" — secours image Vulkan via QImage (WSI indisponible)")
            :QStringLiteral(" — secours QImage (DXGI indisponible)");
        if(!result.nativeFailure.isEmpty())
            result.renderer+=QStringLiteral(" — échec présentation native : %1")
                .arg(result.nativeFailure);
    }
    if(result.featureFallback)
        result.renderer+=QStringLiteral(" — secours raster standard (Z Escargot : %1)")
            .arg(result.featureFailure);
    if(result.directPresented){
        result.renderer+=QStringLiteral(" — écran GPU direct (swapchain)");
        return result;
    }
    if(request.edgeAA&&!work.raster&&
       work.pixels.size()==size_t(request.width)*size_t(request.height))
        work.pixels=m3d::antialiasEdges4(work.pixels,request.width,request.height,4,false);
    if(work.pixels.size()!=size_t(request.width)*size_t(request.height)){
        result.error=QStringLiteral("Image incomplète");
        return result;
    }
    QImage image=takePixelImage(std::move(work.pixels),request.width,request.height);
    if(image.isNull()){
        result.error=QStringLiteral("Allocation de l’image impossible.");
        return result;
    }
    if(request.snailVision&&result.escargotTelemetry.available&&!result.featureFallback)
        snail::paint(image,result.snailMarkers);
    result.image=std::move(image);
    return result;
}

} // namespace

static Result executeImpl(const Request& request){
    Result result;
    initializeResult(request,result);
    if(!validateRequest(request,result)||!currentRequest(request))return result;
    switchResources(request.backend);
#ifdef CSE_NRU012
    if(request.backend==int(Backend::NoRenderUltimate))return renderNru012(request,std::move(result));
    releaseNru012();
#else
    if(request.backend==int(Backend::NoRenderUltimate)){result.error=QStringLiteral("NRU012 not built into this executable");return result;}
#endif
    if(!currentRequest(request))return result;
    m3d::updateLighting(request.renderHour,request.scene->solarPolicy);
    const auto expected=cse::lt2::CameraKey::from(request.cameraPose,request.width,request.height,request.generation,
        request.lt2Prepared?request.lt2Prepared->key.catalogue:nullptr,
        request.lt2Prepared?request.lt2Prepared->key.optical:nullptr,request.lumaProfile);
    const bool prepared=request.lt2PrepEnabled&&isLumaTrace(request.backend)&&request.directPresent&&
        request.lt2Prepared&&request.lt2Prepared->key==expected;
    const auto camera=prepared?request.lt2Prepared->value.camera:
        scenecompat::makeCamera(request.cameraPose,request.width,request.height);
    if(prepared){
        result.lt2PrepHit=true;
        result.lt25VisibilityMemoHit=request.lt2Prepared->value.lt25MemoHit;
        result.lt25FastVisibility=request.lt2Prepared->value.lt25FastVisibility;
        result.lt2PrepMs=request.lt2Prepared->computeMs;
        result.lt2PrepAgeMs=std::chrono::duration<double,std::milli>(
            cse::lt2::CameraPreparation::Clock::now()-request.lt2Prepared->finished).count();
    }
    RenderWork work;
    configureRenderWork(request,work);

    if(!renderGpuBackend(request,camera,result,work))return result;
    if(!renderCpuBackend(request,camera,result,work))return result;
    return finalizeResult(request,std::move(result),work);
}
Result execute(const Request& request){
    const auto start=std::chrono::steady_clock::now();
    Result result;
    try {
        const int id=resolveBackendId(request.backendKey,request.backend);
        if(!validBackend(id)){
            initializeResult(request,result);
            result.error=QStringLiteral("Backend inconnu.");
        }else if(id!=request.backend){
            Request resolved=request;resolved.backend=id;
            result=executeImpl(resolved);
        }else{
            result=executeImpl(request);
        }
    } catch(const std::bad_alloc&) {
        initializeResult(request,result);
        result.error=QStringLiteral("Mémoire insuffisante pour le rendu.");
    } catch(const std::exception& e) {
        initializeResult(request,result);
        result.error=QStringLiteral("Exception de rendu : ")+QString::fromUtf8(e.what());
    }
    // Native presentation already submitted cannot be undone. Never report a
    // superseded request as a valid current result to consumers/telemetry.
    if(request.serial&&!currentRequest(request)&&result.error.isEmpty()){
        result.image=QImage{};
        result.directPresented=false;
        result.error=QStringLiteral("Requête de rendu annulée (génération obsolète).");
    }
    result.telemetryWallMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    return result;
}
} // namespace cse::v17render


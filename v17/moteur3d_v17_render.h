#pragma once

#include "m3d_engine.h"
#include "backends/backend_catalog.h"
#include "lt2/camera_preparation.h"
#include "scene_runtime_compat.h"

#include <QImage>
#include <QString>
#include <atomic>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace cse::v17render {

enum class ComputeGiProfile : uint32_t {
    Low=0,
    Premium=1,
    HighEnd=2
};

struct ComputeGiProfileSettings {
    unsigned bounces=1;
    unsigned samples=1;
};

constexpr ComputeGiProfileSettings computeGiProfileSettings(ComputeGiProfile profile){
    switch(profile){
        case ComputeGiProfile::Premium:return {2,2};
        case ComputeGiProfile::HighEnd:return {3,4};
        case ComputeGiProfile::Low:
        default:return {1,1};
    }
}

struct EscargotTelemetry {
    bool available=false;
    uint32_t catalogue{};
    uint32_t patches{};
    uint32_t visible{};
    uint32_t water{},waterVisible{};
    uint32_t rays{};
    uint32_t receivers{};
    uint32_t curved{};
    uint32_t deferred{};
    uint32_t sources{};
    uint32_t triangles{};
    uint32_t submittedTriangles{};
    uint32_t omitted{};
    uint32_t mini{};
    uint32_t lightingSamples{};
    bool reused{};
    double totalMs{};
    double receiverMs{};
    double discoverMs{};
    double rankMs{};
    double cullMs{};
    double sortMs{};
    double emitMs{};
    uint64_t testedObjects{};
    uint64_t testedTriangles{};
    uint32_t lockedKept{};
    uint32_t lockedLost{};
    uint32_t indexVisits{};
    uint32_t distanceExcluded{};
    uint32_t budgetCutoffs{};
    uint64_t residentPlanSignature{};
    uint32_t asyncRankHits=0;
    uint32_t triangleLimit=120000,geodeCandidates=0,geodeSelected=0,geodeNotSelected=0,geodeReceivers=0,geodeSceneFacets=0;
    uint64_t planKey=0;bool geodeProtection=false;
};
struct SnailMarker {float x=0,y=0;uint32_t object=0,triangles=0;bool cached=false;};
struct Result {
    QImage image;
    std::vector<SnailMarker> snailMarkers;
    scenecompat::CameraPose cameraPose;
    QString renderer;
    QString error;
    double milliseconds=0.0;
    m3d::Stats telemetryStats{};
    EscargotTelemetry escargotTelemetry{};
    double telemetryWallMs=0,telemetryShadowBuildMs=0;
    bool telemetryEscargot=false,telemetryEdgeAA=false,telemetryProgressive=false,telemetryDenoise=false;
    unsigned telemetrySamples=1,telemetryBounces=0;
    int telemetryWidth=0,telemetryHeight=0;
    float telemetryHour=0,telemetryShadowHour=0;
    bool gpu=false;
    bool skyCompositing=false;
    bool directPresented=false;
    uint32_t zReflectActive=0,zReflectTotal=0,zReflectDeferred=0;
    double zReflectSelectUs=0; bool zReflectEnabled=false;
    bool lumaTrace2Pending=false;
    bool lt2PrepEnabled=false,lt2PrepHit=false,lt25VisibilityMemoHit=false,lt25FastVisibility=false;
    bool shadowPrefetchHit=false;
    double shadowPrefetchWaitMs=0,shadowPrefetchComputeMs=0;
    double lt2PrepMs=0,lt2PrepAgeMs=0;
    cse::lt2::CameraPreparation::Counters lt2PrepCounters{};
    bool nativeFallback=false;
    QString nativeFailure;
    bool featureFallback=false;
    QString featureFailure;
    QString nativeWindowDetails;
    QString requestStamp;
    uint64_t generation=0;
    int backendIndex=-1;
    int lumaProfile=0;
    quintptr renderThread=0;
};

struct ShadowEntry {
    std::weak_ptr<scenecompat::Runtime> scene;
    std::shared_ptr<const m3d::ShadowMap> shadow;
    float hour=-1.f;
    uint64_t revision=0;
    double computeMs=0;
    bool matches(const std::shared_ptr<scenecompat::Runtime>& s,float h,uint64_t r)const{
        return scene.lock()==s&&hour==h&&revision==r;
    }
};
struct CpuShadowCache {
    std::mutex mutex;
    std::weak_ptr<scenecompat::Runtime> scene;
    std::shared_ptr<const m3d::ShadowMap> shadow;
    float hour=-1.0f;
    uint64_t contentRevision=0;
    ShadowEntry alternate,pendingKey;
    std::future<ShadowEntry> prefetch;
    // GUI calls after draining render worker, before mutating scene materials.
    void drainPrefetch(){std::lock_guard<std::mutex> lock(mutex);if(prefetch.valid()){prefetch.wait();prefetch={};}alternate={};pendingKey={};}
};

struct Request {
    std::shared_ptr<scenecompat::Runtime> scene;
    std::shared_ptr<const scenecompat::Database> sceneDatabase;
    bool escargot=false;
    bool snailVision=false; // diagnostic overlay only; never enters scene geometry
    std::shared_ptr<CpuShadowCache> shadowCache;
    std::shared_ptr<std::atomic<uint64_t>> serial;
    uint64_t generation=0;
    scenecompat::CameraPose cameraPose;
    int width=0;
    int height=0;
    int backend=0;
    int lumaProfile=0; // 0 keeps environment-controlled benchmark behavior; 1, 2, 25 are UI profiles.
    bool directPresent=false;
    quintptr nativeHandle=0;
    void* sharedVulkanInstance=nullptr;
    uintptr_t sharedVulkanSurface=0;
    bool edgeAA=false;
    bool progressive=false;
    bool denoise=false;
    bool denoiseDirect=false;
    unsigned sampleCount=1;
    unsigned maxBounces=4;
    ComputeGiProfile computeGiProfile=ComputeGiProfile::Premium;
    float renderHour=14.75f;
    float shadowHour=14.75f;
    float shadowPrefetchHour=-1.f;
    QString nativeWindowDetails;
    QString requestStamp;
    std::function<void(QImage,unsigned,unsigned,int,int)> publishProgressiveFrame;
    std::string backendKey; // authoritative when nonempty; numeric ID is legacy compatibility
    bool lt2PrepEnabled=false;
    std::optional<cse::lt2::CameraPreparation::Ready> lt2Prepared;
    std::shared_ptr<m3d::lt2::Exchange> lt2VisibilityExchange;
    cse::lt2::CameraPreparation::Counters lt2PrepCounters{};
};

struct BackendResult {
    QImage image;
    std::vector<SnailMarker> snailMarkers;
    QString renderer;
    double milliseconds=0.0;
    std::vector<uint32_t> pixels;
    m3d::Stats stats;
    EscargotTelemetry escargotTelemetry{};
    std::wstring reason;
    QString nativeFailure;
    QString featureFailure;
    bool ok=false;
    bool nativeFallback=false;
    bool featureFallback=false;
    bool cancelled=false;
};

BackendResult renderD3D11Raster(const Request&,const m3d::Camera&,const m3d::ShadowMap&);
// D3D11 raster rendering with the optional Z Escargot optical overlay.
BackendResult renderD3D11EscargotRaster(const Request&,const m3d::Camera&,const m3d::ShadowMap&);
BackendResult renderVulkanRaster(const Request&,const m3d::Camera&,const m3d::ShadowMap&);
// Install exact receiver IDs once, before publishing the runtime to render workers.
bool prepareEscargotScene(scenecompat::Runtime&);
BackendResult renderLumaTrace(const Request&,const m3d::Camera&,const m3d::ShadowMap&);
BackendResult renderD3D11Compute(const Request&,const m3d::Camera&);
BackendResult renderCpu(const Request&,const m3d::Camera&,const m3d::ShadowMap&,bool shadowReused);

std::shared_ptr<const m3d::ShadowMap> getOrBuildShadow(
    const Request&,double* buildMilliseconds=nullptr,bool profileRasterBuild=false,bool* reused=nullptr,Result* result=nullptr);
Result execute(const Request&);

} // namespace cse::v17render

#include "v18_scene_adapter.h"
#include "shadow_regions.h"
#include "frame_input_cache.h"
#include "legacy_lighting_bridge.h"
#include "../../engine/render/optical_runtime_options.h"
#include "../../engine/render/function_profile.h"
#include "../../engine/atmosphere/z_atmosphere.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

#include "../../v17/moteur3d_v17_render.h"
#include "../../v17/weather/solar_cycle.h"
#include "../../v17/escargot/snail_vision.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <thread>

#ifndef CSE_WARP_V18_BACKEND_ID
#error CSE_WARP_V18_BACKEND_ID is required
#endif
#if !defined(CSE_WARP_V18_CPU) && !defined(CSE_WARP_V18_COMPUTE) && \
    !defined(CSE_WARP_V18_DX11) && !defined(CSE_WARP_V18_VULKAN) && \
    !defined(CSE_WARP_V18_LUMATRACE)
#error Select one V18 backend implementation
#endif

using namespace cse::warp::v18backends;
using namespace cse::v17render;

struct V18BackendInstance { std::thread::id owner = std::this_thread::get_id(); };
struct V18BackendScene {
    V18BackendInstance* owner = nullptr;
    AdaptedScene adapted;
    LightInputCache lightInputs;
    CameraInputCache cameraInputs;
    m3d::Camera preparedCamera{};
    m3d::v16::CameraPreset preparedPreset;
    uint64_t resourceRevision = 0, transformRevision = 0;
    std::shared_ptr<m3d::ShadowMap> shadow;
    m3d::zshadow006::DepthRankCache shadowDepthRanks;
    float shadowHour = -1.f;
    uint64_t shadowRevision = 0;
    bool shadowsEnabled = true;
    std::array<float,3> shadowDirection{};
    std::shared_ptr<std::atomic<uint64_t>> generation = std::make_shared<std::atomic<uint64_t>>(0);
#if defined(CSE_WARP_V18_LUMATRACE) && defined(_WIN32)
    std::shared_ptr<m3d::lt2::Exchange> visibility=std::make_shared<m3d::lt2::Exchange>();
    cse::lt2::CameraPreparation preparation;
#endif
};

namespace {
constexpr uint64_t capabilities = CSE_WARP_CAP_OBJECT_COMPOSITION | CSE_WARP_CAP_TRANSFORMS |
    CSE_WARP_CAP_PIXEL_READBACK
#if defined(CSE_WARP_V18_CPU)
    | CSE_WARP_CAP_REFLECTIONS | CSE_WARP_CAP_LOCAL_LIGHTS
#elif defined(CSE_WARP_V18_COMPUTE)
    | CSE_WARP_CAP_RASTER
#elif defined(CSE_WARP_V18_DX11)
    | CSE_WARP_CAP_RASTER | CSE_WARP_CAP_RASTER_MSAA | CSE_WARP_CAP_NATIVE_PRESENT
#elif defined(CSE_WARP_V18_VULKAN)
    | CSE_WARP_CAP_RASTER | CSE_WARP_CAP_RASTER_MSAA | CSE_WARP_CAP_REFLECTIONS | CSE_WARP_CAP_NATIVE_PRESENT
#else
    | CSE_WARP_CAP_NATIVE_PRESENT | CSE_WARP_CAP_RASTER_MSAA | CSE_WARP_CAP_RAY_TRACING | CSE_WARP_CAP_PROGRESSIVE |
      CSE_WARP_CAP_DENOISE | CSE_WARP_CAP_REFLECTIONS | CSE_WARP_CAP_LOCAL_LIGHTS
#endif
    ;

const char* const supportedExtensions[]={
    CSE_WARP_EXT_Z_ATMOSPHERE,CSE_WARP_EXT_WEATHER,CSE_WARP_EXT_Z_ESCARGOT,CSE_WARP_EXT_RASTER_MSAA,CSE_WARP_EXT_LUMATRACE_PROFILE,
    CSE_WARP_EXT_COMPUTE_GI_PROFILE,CSE_WARP_EXT_SHADOW_FOCUS,CSE_WARP_EXT_OPTICAL_OPTIONS,CSE_WARP_EXT_FUNCTION_PROFILE,CSE_WARP_EXT_RASTER_QUALITY,CSE_WARP_EXT_Z_MEMORY,CSE_WARP_EXT_PROGRESS
};
const CseWarpBackendInfoV1 info = {
    sizeof(CseWarpBackendInfoV1), CSE_WARP_BACKEND_ABI_MAJOR, CSE_WARP_BACKEND_ABI_MINOR,
    0, capabilities, CSE_WARP_V18_BACKEND_ID, CSE_WARP_V18_BACKEND_VERSION,
    uint32_t(sizeof(supportedExtensions)/sizeof(supportedExtensions[0])), 0, supportedExtensions
};

void writeMessage(char* dst, uint32_t cap, const std::string& value) {
    if (!dst || !cap) return;
    const size_t count = std::min<size_t>(cap - 1, value.size());
    std::memcpy(dst, value.data(), count);
    dst[count] = '\0';
}

bool onOwner(const V18BackendInstance* i) { return i && i->owner == std::this_thread::get_id(); }

CseWarpBackendStatus CSE_WARP_BACKEND_CALL create(void** out, char* message, uint32_t cap) {
    if (!out) return CSE_WARP_BACKEND_INVALID_ARGUMENT;
    *out = nullptr;
    try { *out = new V18BackendInstance; return CSE_WARP_BACKEND_OK; }
    catch (...) { writeMessage(message, cap, "backend allocation failed"); return CSE_WARP_BACKEND_OUT_OF_MEMORY; }
}

void CSE_WARP_BACKEND_CALL destroy(void* raw) {
    auto* instance = static_cast<V18BackendInstance*>(raw);
    if (!onOwner(instance)) return;
    // Release native swapchains on the same thread that created them.
#if defined(CSE_WARP_V18_DX11) || defined(CSE_WARP_V18_LUMATRACE)
    m3d::releaseDirectX11NativeForCurrentThread();
#endif
#if defined(CSE_WARP_V18_VULKAN)
    m3d::releaseVulkanDirectForCurrentThread();
    m3d::releaseVulkanPreviewForCurrentThread();
#endif
    delete instance;
}

CseWarpBackendStatus CSE_WARP_BACKEND_CALL createScene(void* raw,
    const CseWarpSceneDescV1* desc, void** out, char* message, uint32_t cap) {
    if (!out) return CSE_WARP_BACKEND_INVALID_ARGUMENT;
    *out = nullptr;
    auto* instance = static_cast<V18BackendInstance*>(raw);
    if (!onOwner(instance) || !desc) return CSE_WARP_BACKEND_INVALID_ARGUMENT;
    try {
        auto scene = std::make_unique<V18BackendScene>();
        scene->owner = instance;
        std::string error;
        if (!adaptScene(*desc, scene->adapted, error)) {
            writeMessage(message, cap, error);
            return CSE_WARP_BACKEND_INVALID_ARGUMENT;
        }
        for (uint32_t i=0;desc->extensions && i<desc->extension_count;++i) {
            const auto& ext=desc->extensions[i];
            if (ext.struct_size<sizeof(CseWarpExtensionV1) || ext.version!=1 || !ext.id ||
                std::strcmp(ext.id,CSE_WARP_EXT_SHADOW_FOCUS)!=0 || !ext.data ||
                ext.data_size<sizeof(CseWarpShadowFocusV1)) continue;
            const auto& focus=*static_cast<const CseWarpShadowFocusV1*>(ext.data);
            if (focus.struct_size<sizeof(focus) || !focus.xyz) continue;
            for (uint32_t n=0;n<std::min(focus.point_count,64u);++n) {
                const auto* p=focus.xyz+n*3;
                if (std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]))
                    scene->adapted.runtime->renderScene.shadowFocusPoints.push_back({p[0],p[1],p[2]});
            }
        }
        scene->resourceRevision = desc->resource_revision;
        scene->transformRevision = desc->transform_revision;
#if defined(CSE_WARP_V18_LUMATRACE) || defined(CSE_WARP_V18_DX11)
        if (!prepareEscargotScene(*scene->adapted.runtime)) {
            writeMessage(message, cap, "LumaTrace scene preparation failed");
            return CSE_WARP_BACKEND_FAILURE;
        }
#endif
        *out = scene.release();
        return CSE_WARP_BACKEND_OK;
    } catch (const std::bad_alloc&) {
        writeMessage(message, cap, "scene allocation failed");
        return CSE_WARP_BACKEND_OUT_OF_MEMORY;
    } catch (...) {
        writeMessage(message, cap, "V18 scene adaptation failed");
        return CSE_WARP_BACKEND_FAILURE;
    }
}

CseWarpBackendStatus CSE_WARP_BACKEND_CALL updateScene(void* raw, void* sceneRaw,
    const CseWarpSceneDeltaV1* delta, char* message, uint32_t cap) {
    auto* instance = static_cast<V18BackendInstance*>(raw);
    auto* scene = static_cast<V18BackendScene*>(sceneRaw);
    if (!onOwner(instance) || !scene || scene->owner != instance || !delta ||
        delta->struct_size < sizeof(CseWarpSceneDeltaV1) ||
        (delta->transform_count && !delta->transforms)) return CSE_WARP_BACKEND_INVALID_ARGUMENT;
    if (delta->resource_revision != scene->resourceRevision || delta->transform_revision <= scene->transformRevision) {
        writeMessage(message, cap, "resource revision changed; recreate the backend scene");
        return CSE_WARP_BACKEND_UNSUPPORTED;
    }
    try {
        std::string error;
        if (!updateTransforms(scene->adapted, *delta, error)) {
            writeMessage(message, cap, error); return CSE_WARP_BACKEND_FAILURE;
        }
        scene->transformRevision = delta->transform_revision;
        // Retain the previous map for a regional update at the next render.
        return CSE_WARP_BACKEND_OK;
    } catch (...) { writeMessage(message, cap, "transform update failed"); return CSE_WARP_BACKEND_FAILURE; }
}

void CSE_WARP_BACKEND_CALL destroyScene(void* raw, void* sceneRaw) {
    auto* instance = static_cast<V18BackendInstance*>(raw);
    auto* scene = static_cast<V18BackendScene*>(sceneRaw);
    if (onOwner(instance) && scene && scene->owner == instance) delete scene;
}

bool hasExtension(const CseWarpExtensionV1* extensions, uint32_t count, const char* id,
                  const void** payload = nullptr, uint32_t* bytes = nullptr) {
    for (uint32_t i = 0; extensions && i < count; ++i) {
        if (extensions[i].struct_size >= sizeof(CseWarpExtensionV1) && extensions[i].id &&
            std::strcmp(extensions[i].id, id) == 0) {
            if (payload) *payload = extensions[i].data;
            if (bytes) *bytes = extensions[i].data_size;
            return true;
        }
    }
    return false;
}

CseWarpBackendStatus CSE_WARP_BACKEND_CALL render(void* raw, void* sceneRaw,
    const CseWarpFrameV1* frame, CseWarpOutputV1* output, CseWarpFrameResultV1* result) {
    auto* instance = static_cast<V18BackendInstance*>(raw);
    auto* scene = static_cast<V18BackendScene*>(sceneRaw);
    if (!onOwner(instance) || !scene || scene->owner != instance || !frame || !output || !result ||
        frame->struct_size < sizeof(CseWarpFrameV1) || output->struct_size < sizeof(CseWarpOutputV1) ||
        result->struct_size < sizeof(CseWarpFrameResultV1) || !output->width || !output->height ||
        output->width > uint32_t(INT_MAX) || output->height > uint32_t(INT_MAX))
        return CSE_WARP_BACKEND_INVALID_ARGUMENT;
    result->frame_id = frame->frame_id;
    result->draw_calls = 0; result->triangles_submitted = 0; result->triangles_skipped = 0;
    result->rays_traced = 0; result->cpu_milliseconds = 0; result->gpu_milliseconds = 0;
    result->gpu_timing_available = 0;
    result->backend_metrics_bytes_written = 0;
    result->status = CSE_WARP_BACKEND_FAILURE;
    if (frame->is_cancelled && frame->is_cancelled(frame->cancellation_user_data, frame->generation))
        return CSE_WARP_BACKEND_CANCELLED;

    try {
        const void* fpPayload=nullptr; uint32_t fpBytes=0;
        const bool profiling=hasExtension(frame->extensions,frame->extension_count,CSE_WARP_EXT_FUNCTION_PROFILE,
            &fpPayload,&fpBytes) && fpPayload && fpBytes>=sizeof(CseWarpFunctionProfileV1) &&
            static_cast<const CseWarpFunctionProfileV1*>(fpPayload)->enabled;
        const void* progressPayload=nullptr; uint32_t progressBytes=0;
        const CseWarpProgressV1* progress=nullptr;
        if(hasExtension(frame->extensions,frame->extension_count,CSE_WARP_EXT_PROGRESS,
                        &progressPayload,&progressBytes) && progressPayload &&
           progressBytes>=sizeof(CseWarpProgressV1)) {
            const auto* p=static_cast<const CseWarpProgressV1*>(progressPayload);
            if(p->struct_size>=sizeof(CseWarpProgressV1) && p->report)progress=p;
        }
        cse::warp::profile::Frame profileFrame(profiling,progress?progress->report:nullptr,
                                               progress?progress->user_data:nullptr);
        cse::warp::atmosphere::Settings atmosphere;
        cse::warp::atmosphere::FogSettings fog;
        bool fogRequested=false;
        const void* atmospherePayload=nullptr; uint32_t atmosphereBytes=0;
        if (hasExtension(frame->extensions,frame->extension_count,CSE_WARP_EXT_Z_ATMOSPHERE,
                         &atmospherePayload,&atmosphereBytes) && atmospherePayload &&
            atmosphereBytes>=sizeof(CseWarpZAtmosphereOptionsV1)) {
            CseWarpZAtmosphereOptionsV1 a{};
            std::memcpy(&a,atmospherePayload,sizeof(a));
            if(a.struct_size>=sizeof(CseWarpZAtmosphereOptionsV1))
                atmosphere=cse::warp::atmosphere::validated(cse::warp::atmosphere::Settings{a.enabled!=0,a.grain_gain});
            if(a.struct_size>=sizeof(CseWarpZAtmosphereOptionsV2) && atmosphereBytes>=sizeof(CseWarpZAtmosphereOptionsV2)) {
                CseWarpZAtmosphereOptionsV2 v2{};
                std::memcpy(&v2,atmospherePayload,sizeof(v2));
                fogRequested=v2.fog_enabled!=0;
                fog=cse::warp::atmosphere::validatedFog(cse::warp::atmosphere::FogSettings{
                    fogRequested?v2.fog_density:0.f,v2.fog_base_height,v2.fog_height_falloff});
            }
        }
        cse::warp::optical::Options optical;
        optical.atmosphereDensity=atmosphere.enabled ? atmosphere.grainGain : 0.f;
        optical.fogDensity=fog.density; optical.fogBaseHeight=fog.baseHeight;
        optical.fogHeightFalloff=fog.heightFalloff;
        const void* weatherPayload=nullptr; uint32_t weatherBytes=0;
        if(hasExtension(frame->extensions,frame->extension_count,CSE_WARP_EXT_WEATHER,
                        &weatherPayload,&weatherBytes) && weatherPayload && weatherBytes>=sizeof(CseWarpWeatherOptionsV1)) {
            const auto& w=*static_cast<const CseWarpWeatherOptionsV1*>(weatherPayload);
            if(w.struct_size>=sizeof(CseWarpWeatherOptionsV1) && std::isfinite(w.rain_strength) && std::isfinite(w.seconds)) {
                optical.rainStrength=std::clamp(w.rain_strength,0.f,1.f);
                optical.weatherSeconds=std::max(0.f,w.seconds);
            }
        }
        const void* opticalPayload=nullptr; uint32_t opticalBytes=0;
        if (hasExtension(frame->extensions,frame->extension_count,CSE_WARP_EXT_OPTICAL_OPTIONS,
                         &opticalPayload,&opticalBytes) && opticalPayload &&
            opticalBytes>=sizeof(CseWarpOpticalOptionsV1)) {
            const auto flags=static_cast<const CseWarpOpticalOptionsV1*>(opticalPayload)->flags;
            constexpr uint32_t dxEffects=CSE_WARP_OPT_SSR|CSE_WARP_OPT_LOCAL_PROBES|CSE_WARP_OPT_HYBRID|
                CSE_WARP_OPT_SSAO|CSE_WARP_OPT_HDR_BLOOM|CSE_WARP_OPT_SSR_TEMPORAL;
            if((flags&dxEffects) && std::strcmp(CSE_WARP_V18_BACKEND_ID,"dx11_raster")!=0 &&
               std::strcmp(CSE_WARP_V18_BACKEND_ID,"lumatrace")!=0) return CSE_WARP_BACKEND_UNSUPPORTED;
            optical.localProbes=bool(flags&CSE_WARP_OPT_LOCAL_PROBES);
            optical.hybrid=bool(flags&CSE_WARP_OPT_HYBRID);
            optical.ssao=bool(flags&CSE_WARP_OPT_SSAO);
            optical.hdrBloom=bool(flags&CSE_WARP_OPT_HDR_BLOOM);
            optical.ssrTemporal=bool(flags&CSE_WARP_OPT_SSR_TEMPORAL);
            optical.effectTiming=bool(flags&CSE_WARP_OPT_EFFECT_TIMING);
            optical.ssr=bool(flags&CSE_WARP_OPT_SSR);
            optical.zReflect=bool(flags&CSE_WARP_OPT_ZREFLECT);
            optical.reflectionCull=bool(flags&CSE_WARP_OPT_REFLECTION_CULL);
            optical.reflectionPrepass=bool(flags&CSE_WARP_OPT_REFLECTION_PREPASS);
            optical.ze2=bool(flags&CSE_WARP_OPT_ZE2);
            optical.ze2Temporal=bool(flags&CSE_WARP_OPT_ZE2_TEMPORAL);
            optical.ze2SharedLight=bool(flags&CSE_WARP_OPT_ZE2_SHARED_LIGHT);
            optical.ze2AtomicSources=bool(flags&CSE_WARP_OPT_ZE2_ATOMIC_SOURCES);
            optical.widthBucket=bool(flags&CSE_WARP_OPT_WIDTH_BUCKET);
        }
        const void* memoryPayload=nullptr; uint32_t memoryBytes=0;
        if(hasExtension(frame->extensions,frame->extension_count,CSE_WARP_EXT_Z_MEMORY,&memoryPayload,&memoryBytes)
            && memoryPayload && memoryBytes>=sizeof(CseWarpMemoryOptionsV1)) {
            const auto& m=*static_cast<const CseWarpMemoryOptionsV1*>(memoryPayload);
            if(m.struct_size>=sizeof(m)) {
                optical.memorySplit=!!(m.flags&CSE_WARP_MEMORY_SPLIT);
                optical.memoryTextures=!!(m.flags&CSE_WARP_MEMORY_TEXTURES);
                optical.memoryGrid=!!(m.flags&CSE_WARP_MEMORY_GRID);
                optical.memoryShared=!!(m.flags&CSE_WARP_MEMORY_SHARED);
                optical.memoryDepth=!!(m.flags&CSE_WARP_MEMORY_DEPTH);
                optical.memoryTiming=!!(m.flags&CSE_WARP_MEMORY_TIMING);
            }
        }
        cse::warp::optical::Scope opticalScope(optical);
        auto& runtime = *scene->adapted.runtime;
        const auto& lighting = frame->lighting;
        bool lightInputsReused=false;
        {
            cse::warp::profile::Scope timing(cse::warp::profile::Stage::Lighting);
            lightInputsReused=scene->lightInputs.matches(lighting);
            if (!lightInputsReused) {
                scene->lightInputs.invalidate();
                runtime.renderScene.lights.clear();
                if (LightInputCache::accepts(lighting)) {
                    for (uint32_t i = 0; i < lighting.light_count; ++i) {
                        const auto& src = lighting.lights[i];
                        if (!src.enabled || src.kind == 0 || src.kind > 2) continue;
                        m3d::Light light;
                        light.p = {src.position_or_direction[0], src.position_or_direction[1], src.position_or_direction[2]};
                        // The retained renderer stores authored light colors as sRGB bytes.
                        const auto srgb=[](float x) {
                            x=std::clamp(x,0.f,1.f);
                            return 255.f*(x<=.0031308f ? 12.92f*x : 1.055f*std::pow(x,1.f/2.4f)-.055f);
                        };
                        light.color = {srgb(src.color[0]),srgb(src.color[1]),srgb(src.color[2])};
                        light.intensity = std::max(0.f, src.intensity);
                        light.radius = std::max(.01f, src.radius);
                        light.exterior = (src.flags & CSE_WARP_LIGHT_EXTERIOR) != 0;
                        light.emissionDirection = m3d::norm({src.emission_direction[0], src.emission_direction[1], src.emission_direction[2]});
                        light.coneCos = src.kind == 2 ? std::clamp(src.cone_cos, -1.f, 1.f) : -1.f;
                        runtime.renderScene.lights.push_back(light);
                    }
                    scene->lightInputs.remember(lighting);
                }
                runtime.renderScene.markGpuLightsChanged();
            }
        }
        runtime.daylightHour = frame->render_hour;
        auto& generation = *scene->generation;
        generation.store(frame->generation, std::memory_order_relaxed);
        Request request;
        request.scene = scene->adapted.runtime;
        request.sceneDatabase = scene->adapted.database;
        request.serial = scene->generation;
        request.generation = frame->generation;
        request.width = int(output->width); request.height = int(output->height);
        request.backendKey = CSE_WARP_V18_BACKEND_ID;
        request.renderHour = frame->render_hour;
        request.shadowHour = frame->shadow_hour;
        request.shadowPrefetchHour = frame->shadow_prefetch_hour;
        request.sampleCount = std::max(1u, frame->sample_count);
        request.maxBounces = std::max(1u, frame->maximum_ray_bounces);
        request.edgeAA = (frame->flags & CSE_WARP_FRAME_EDGE_AA) != 0;
        request.progressive = (frame->flags & CSE_WARP_FRAME_PROGRESSIVE) != 0;
        request.denoise = (frame->flags & CSE_WARP_FRAME_DENOISE) != 0;
        request.denoiseDirect = request.denoise;
        const void* profilePayload=nullptr; uint32_t profileBytes=0;
        if (hasExtension(frame->extensions,frame->extension_count,CSE_WARP_EXT_LUMATRACE_PROFILE,
                         &profilePayload,&profileBytes) && profilePayload && profileBytes>=sizeof(CseWarpLumaTraceOptionsV1)) {
            const auto& profile=*static_cast<const CseWarpLumaTraceOptionsV1*>(profilePayload);
            request.lumaProfile=int(profile.profile_id);
            request.lt2PrepEnabled=(profile.flags & CSE_WARP_LUMATRACE_LT2_PREPARE)!=0;
            request.denoiseDirect=(profile.flags & CSE_WARP_LUMATRACE_DENOISE_DIRECT)!=0;
        }
        if(std::strcmp(CSE_WARP_V18_BACKEND_ID,"lumatrace")==0 && request.lumaProfile==1 &&
           (optical.ssr||optical.localProbes||optical.ssao||optical.hdrBloom))
            return CSE_WARP_BACKEND_UNSUPPORTED;
        profilePayload=nullptr; profileBytes=0;
        if (hasExtension(frame->extensions,frame->extension_count,CSE_WARP_EXT_COMPUTE_GI_PROFILE,
                         &profilePayload,&profileBytes) && profilePayload && profileBytes>=sizeof(CseWarpGiProfileOptionsV1)) {
            const auto profile=static_cast<const CseWarpGiProfileOptionsV1*>(profilePayload)->profile_id;
            request.computeGiProfile=profile==CSE_WARP_GI_PROFILE_LOW ? ComputeGiProfile::Low :
                profile==CSE_WARP_GI_PROFILE_HIGH_END ? ComputeGiProfile::HighEnd : ComputeGiProfile::Premium;
        }
        const void* escPayload = nullptr; uint32_t escBytes = 0;
        if (hasExtension(frame->extensions, frame->extension_count, CSE_WARP_EXT_Z_ESCARGOT, &escPayload, &escBytes) &&
            escPayload && escBytes >= sizeof(CseWarpEscargotOptionsV1)) {
            const auto* esc = static_cast<const CseWarpEscargotOptionsV1*>(escPayload);
            request.escargot = (esc->flags & CSE_WARP_ESCARGOT_ENABLED) != 0;
            request.snailVision = (esc->flags & CSE_WARP_ESCARGOT_SNAIL_VISION) != 0;
        }
#if defined(CSE_WARP_V18_CPU)
        request.backend = int(Backend::CpuGi);
#elif defined(CSE_WARP_V18_COMPUTE)
        request.backend = int(Backend::D3D11Compute);
#elif defined(CSE_WARP_V18_DX11)
        request.backend = int(Backend::D3D11Raster);
        request.directPresent = (output->flags & CSE_WARP_OUTPUT_PRESENT) && !(output->flags & CSE_WARP_OUTPUT_READBACK) && output->native_api == CSE_WARP_NATIVE_D3D11;
#elif defined(CSE_WARP_V18_VULKAN)
        request.backend = int(Backend::Vulkan);
        request.directPresent = (output->flags & CSE_WARP_OUTPUT_PRESENT) && !(output->flags & CSE_WARP_OUTPUT_READBACK) && output->native_api == CSE_WARP_NATIVE_VULKAN;
#else
        request.backend = int(Backend::LumaTrace);
        request.directPresent = (output->flags & CSE_WARP_OUTPUT_PRESENT) && !(output->flags & CSE_WARP_OUTPUT_READBACK) && output->native_api == CSE_WARP_NATIVE_D3D11;
#endif
        request.nativeHandle = quintptr(output->native.window);
        m3d::Camera camera;
        m3d::v16::CameraPreset preset;
        bool cameraInputsReused=false;
        {
            cse::warp::profile::Scope timing(cse::warp::profile::Stage::Camera);
            cameraInputsReused=scene->cameraInputs.matches(frame->camera,output->width,output->height);
            if (cameraInputsReused) {
                camera=scene->preparedCamera;
                preset=scene->preparedPreset;
            } else {
                scene->cameraInputs.invalidate();
                preset.eye = {frame->camera.position[0], frame->camera.position[1], frame->camera.position[2]};
                preset.target = {frame->camera.target[0], frame->camera.target[1], frame->camera.target[2]};
                camera = m3d::v16::makeCamera(preset, request.width, request.height);
                const auto& up = frame->camera.up;
                const m3d::V requestedUp{up[0],up[1],up[2]};
                const auto right=m3d::cross(camera.f,requestedUp);
                if (m3d::dot(right,right) > 1.e-12f) {
                    camera.r=m3d::norm(right); camera.u=m3d::norm(m3d::cross(camera.r,camera.f));
                }
                camera.tanHalf=std::tan(frame->camera.field_of_view_radians*.5f) *
                    (frame->camera.field_of_view_axis == CSE_WARP_FOV_VERTICAL ? camera.aspect : 1.f);
                camera.pixelAngle=2.f*camera.tanHalf/request.width;
                preset.fov=float(2.*std::atan(double(camera.tanHalf))*180./3.14159265358979323846);
                scene->preparedCamera=camera;
                scene->preparedPreset=preset;
                scene->cameraInputs.remember(frame->camera,output->width,output->height);
            }
            request.cameraPose=preset;
        }
#if defined(CSE_WARP_V18_LUMATRACE) && defined(_WIN32)
        request.lt2PrepEnabled=request.lt2PrepEnabled && request.directPresent && request.lumaProfile>1;
        if(request.lt2PrepEnabled) {
            request.lt2VisibilityExchange=scene->visibility;
            const auto key=cse::lt2::CameraKey::from(request.cameraPose,request.width,request.height,
                request.generation,scene->visibility->snapshot(),
                request.escargot ? scene->visibility->opticalSnapshot() : nullptr,request.lumaProfile);
            request.lt2Prepared=scene->preparation.take(key);
        } else {
            scene->preparation.discard(); scene->visibility->publishOptical({});
        }
#endif
#if defined(CSE_WARP_V18_DX11) || defined(CSE_WARP_V18_VULKAN) || defined(CSE_WARP_V18_LUMATRACE)
        const void* qualityPayload=nullptr; uint32_t qualityBytes=0;
        if (hasExtension(frame->extensions,frame->extension_count,CSE_WARP_EXT_RASTER_QUALITY,
                         &qualityPayload,&qualityBytes) && qualityPayload &&
            qualityBytes>=sizeof(CseWarpRasterQualityV1)) {
            const auto& q=*static_cast<const CseWarpRasterQualityV1*>(qualityPayload);
            auto settings=m3d::rasterQualitySettings();
            settings.anisotropy=q.anisotropy; settings.lodQualityPercent=q.lod_percent;
            settings.frustumCulling=(q.flags & CSE_WARP_RASTER_CULL)!=0;
            settings.dynamicLod=(q.flags & CSE_WARP_RASTER_DYNAMIC_LOD)!=0;
            std::wstring reason;
            if (!m3d::setRasterQualitySettings(settings,reason)) {
                writeMessage(result->message,result->message_capacity,"Invalid raster quality settings");
                return CSE_WARP_BACKEND_INVALID_ARGUMENT;
            }
            m3d::setRasterHybridLightingEnabled((q.flags & CSE_WARP_RASTER_HYBRID_LIGHT)!=0);
            m3d::setRasterColorEnergyBalanceEnabled((q.flags & CSE_WARP_RASTER_COLOR_BALANCE)!=0);
            m3d::setRasterFilmicTonemapEnabled((q.flags & CSE_WARP_RASTER_FILMIC)!=0);
            m3d::setRasterCloudsEnabled((q.flags & CSE_WARP_RASTER_CLOUDS)!=0);
        }
        const void* msaaPayload=nullptr; uint32_t msaaBytes=0;
        if (hasExtension(frame->extensions,frame->extension_count,CSE_WARP_EXT_RASTER_MSAA,&msaaPayload,&msaaBytes) &&
            msaaPayload && msaaBytes >= sizeof(CseWarpRasterMsaaV1)) {
            const auto* options=static_cast<const CseWarpRasterMsaaV1*>(msaaPayload);
            auto quality=m3d::rasterQualitySettings(); quality.msaaSamples=options->samples;
            std::wstring reason;
            if (!m3d::setRasterQualitySettings(quality,reason)) {
                writeMessage(result->message,result->message_capacity,"invalid MSAA setting");
                return CSE_WARP_BACKEND_INVALID_ARGUMENT;
            }
        }
#endif
        m3d::updateLighting(request.renderHour, runtime.solarPolicy);
        const float* sunDirection=nullptr;
        float solarScale=1.f;
        if (lighting.struct_size >= sizeof(CseWarpLightingV1) && lighting.lights) {
            for (uint32_t i=0;i<lighting.light_count;++i) {
                const auto& light=lighting.lights[i];
                if (light.kind==0) {
                    if (light.enabled) sunDirection=light.position_or_direction;
                    solarScale=light.enabled ? std::max(0.f,light.intensity)/3.1f : 0.f;
                    break;
                }
            }
        }
        applyWarpV18Lighting(sunDirection,solarScale);
#if defined(CSE_WARP_V18_DX11) || defined(CSE_WARP_V18_VULKAN) || defined(CSE_WARP_V18_LUMATRACE) || defined(CSE_WARP_V18_COMPUTE)
        m3d::setRasterColorExposure(frame->exposure);
#endif
#if defined(CSE_WARP_V18_COMPUTE)
        // Compute renders from its own scene data and never consumes this map.
        const char* shadowUpdateMode="backend_unused";
        scene->adapted.shadowDirtyBounds.clear();
#else
        std::array<float,3> shadowDirection{};
        if (sunDirection && request.shadowHour==request.renderHour) {
            std::copy_n(sunDirection,3,shadowDirection.begin());
        } else {
            const auto solar=cse::weather::solarMotion(request.shadowHour,runtime.solarPolicy);
            shadowDirection={solar.east,solar.up,solar.north};
        }
        const bool shadowsEnabled=(frame->flags & CSE_WARP_FRAME_SHADOWS)!=0;
        const bool shadowReused = scene->shadow && scene->shadowsEnabled==shadowsEnabled &&
            (!shadowsEnabled || (scene->shadowHour==request.shadowHour &&
                scene->shadowRevision==runtime.renderScene.gpuGeometryRevision &&
                scene->shadowDirection==shadowDirection));
        const char* shadowUpdateMode="reused";
        if (!shadowReused) {
            cse::warp::profile::Scope timing(cse::warp::profile::Stage::Shadows);
            m3d::Stats shadowStats{};
            bool partial=false;
            if(scene->shadow && shadowsEnabled && scene->shadowsEnabled &&
               scene->shadowHour==request.shadowHour && scene->shadowDirection==shadowDirection &&
               !scene->adapted.shadowDirtyBounds.empty()) {
                // Backend calls borrow the map for the duration of render().
                // A separately owned snapshot must remain immutable.
                std::shared_ptr<m3d::ShadowMap> next;
                if(scene->shadow.use_count()==1) {
                    next=scene->shadow;
                } else {
                    cse::warp::profile::Scope copy(cse::warp::profile::Stage::ShadowCopy);
                    next=std::make_shared<m3d::ShadowMap>(*scene->shadow);
                }
                std::vector<AdaptedScene::Bounds> dirty;
                dirty.reserve(scene->adapted.shadowDirtyBounds.size()*2);
                for(const auto& entry:scene->adapted.shadowDirtyBounds) {
                    dirty.push_back(entry.second.before);
                    dirty.push_back(entry.second.after);
                }
                partial=updateShadowRegions(runtime.renderScene,*next,dirty,shadowStats,scene->shadowDepthRanks);
                if(partial)scene->shadow=std::move(next);
                else if(next.get()==scene->shadow.get())scene->shadow.reset();
            }
            if(!partial) {
                scene->shadowDepthRanks.clear();
                const m3d::V light{shadowDirection[0],shadowDirection[1],shadowDirection[2]};
                if(shadowsEnabled)
                    scene->shadow=std::make_shared<m3d::ShadowMap>(
                        buildShadowWithRanks(runtime.renderScene,shadowStats,light,scene->shadowDepthRanks));
                else
                    scene->shadow=std::make_shared<m3d::ShadowMap>(unshadowedMap(light));
            }
            m3d::stampImmutableShadow(*scene->shadow);
            scene->shadowsEnabled=shadowsEnabled;
            scene->shadowDirection=shadowDirection;
            scene->shadowHour=request.shadowHour; scene->shadowRevision=runtime.renderScene.gpuGeometryRevision;
            shadowUpdateMode=!shadowsEnabled?"disabled":partial?"regions":"full";
            scene->adapted.shadowDirtyBounds.clear();
        }
        if(!shadowsEnabled)scene->adapted.shadowDirtyBounds.clear();
        const auto& shadow=*scene->shadow;
#endif

        const auto start = std::chrono::steady_clock::now();
        BackendResult rendered;
        {
        cse::warp::profile::Scope dispatch(cse::warp::profile::Stage::BackendDispatch);
#if defined(CSE_WARP_V18_CPU)
        rendered = renderCpu(request, camera, shadow, shadowReused);
#elif defined(CSE_WARP_V18_COMPUTE)
        rendered = renderD3D11Compute(request, camera);
#elif defined(CSE_WARP_V18_DX11)
        rendered = renderD3D11Raster(request, camera, shadow);
#elif defined(CSE_WARP_V18_VULKAN)
        rendered = renderVulkanRaster(request, camera, shadow);
#else
        rendered = renderLumaTrace(request, camera, shadow);
#endif
        }
#if defined(CSE_WARP_V18_LUMATRACE) && defined(_WIN32)
        // Prepare the last exact pose for the next frame. A changed pose or
        // catalogue is rejected by the normal exact-key check.
        if(rendered.ok && request.lt2PrepEnabled) {
            const auto next=cse::lt2::CameraKey::from(request.cameraPose,request.width,request.height,
                request.generation+1,scene->visibility->snapshot(),
                request.escargot ? scene->visibility->opticalSnapshot() : nullptr,request.lumaProfile);
            if(next.valid())scene->preparation.submit(next);
        }
#endif
        result->cpu_milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        if (rendered.cancelled) return CSE_WARP_BACKEND_CANCELLED;
        if (!rendered.ok) {
            const auto text = rendered.reason.empty() ? std::string("renderer failed") :
                QString::fromStdWString(rendered.reason).toStdString();
            writeMessage(result->message, result->message_capacity, text);
            return CSE_WARP_BACKEND_FAILURE;
        }
        if(request.directPresent && optical.rainStrength>0 && !cse::warp::optical::currentOptions().rainApplied) {
            writeMessage(result->message,result->message_capacity,"GPU rain unavailable; retry with readback");
            return CSE_WARP_BACKEND_UNSUPPORTED;
        }
        if (request.directPresent && (rendered.nativeFallback || !rendered.image.isNull() || !rendered.pixels.empty())) {
            writeMessage(result->message,result->message_capacity,
                rendered.nativeFailure.isEmpty() ? "Native presentation unavailable" : rendered.nativeFailure.toStdString());
            return CSE_WARP_BACKEND_UNSUPPORTED;
        }
        if (output->pixel_format != CSE_WARP_PIXEL_BGRA8 && output->pixels) {
            writeMessage(result->message, result->message_capacity,
                "V17 renderer adapter currently writes BGRA8 output");
            return CSE_WARP_BACKEND_UNSUPPORTED;
        }
        {
        cse::warp::profile::Scope timing(cse::warp::profile::Stage::Output);
        const bool paintMarkers=request.snailVision && !rendered.snailMarkers.empty();
        if (rendered.image.isNull() && !rendered.pixels.empty() && paintMarkers) {
            rendered.image = QImage(reinterpret_cast<const uchar*>(rendered.pixels.data()),
                request.width, request.height, request.width * int(sizeof(uint32_t)), QImage::Format_ARGB32).copy();
        }
        if (!rendered.image.isNull() && rendered.image.format()!=QImage::Format_ARGB32)
            rendered.image=rendered.image.convertToFormat(QImage::Format_ARGB32);
        if (paintMarkers && !rendered.image.isNull()) snail::paint(rendered.image,rendered.snailMarkers);
        if (output->pixels && (!rendered.image.isNull() || !rendered.pixels.empty())) {
            const uint64_t rowBytes=uint64_t(output->width)*4;
            const uint64_t stride=output->row_stride_bytes?output->row_stride_bytes:rowBytes;
            if (stride<rowBytes || output->width!=uint32_t(request.width) ||
                output->height!=uint32_t(request.height)) return CSE_WARP_BACKEND_INVALID_ARGUMENT;
            if(rendered.image.isNull() &&
                rendered.pixels.size()<size_t(output->width)*output->height)
                return CSE_WARP_BACKEND_FAILURE;
            if(rendered.image.isNull() && stride==rowBytes) {
                std::memcpy(output->pixels,rendered.pixels.data(),size_t(rowBytes)*output->height);
            } else {
                for (uint32_t y=0;y<output->height;++y) {
                    const void* src=rendered.image.isNull()
                        ? static_cast<const void*>(rendered.pixels.data()+size_t(y)*output->width)
                        : static_cast<const void*>(rendered.image.constScanLine(int(y)));
                    std::memcpy(output->pixels+y*stride,src,size_t(rowBytes));
                }
            }
        }
        }
        profileFrame.finish();
        result->triangles_submitted = runtime.renderScene.obj.size();
        result->draw_calls = runtime.renderScene.obj.empty() ? 0 : 1;
        result->rays_traced = rendered.stats.rays;
        if (result->backend_metrics_json && result->backend_metrics_capacity) {
            QString execution=QStringLiteral(CSE_WARP_V18_BACKEND_ID);
#if defined(CSE_WARP_V18_COMPUTE)
            if(rendered.renderer.startsWith(QStringLiteral("V17 Vulkan Compute SPIR-V")))
                execution=QStringLiteral("vulkan_compute");
#endif
            QJsonObject metrics{
                {"backend",QStringLiteral(CSE_WARP_V18_BACKEND_ID)},
                {"execution_backend",execution},{"native_fallback",rendered.nativeFallback},
                {"version",QStringLiteral(CSE_WARP_V18_BACKEND_VERSION)},
                {"lt_module",QStringLiteral(CSE_WARP_V18_LT_REV)},
                {"escargot_module",QStringLiteral(CSE_WARP_V18_ESC_REV)},
                {"zreflect_module",QStringLiteral(CSE_WARP_V18_REFLECT_REV)},
                {"zmemory_module",QStringLiteral(CSE_WARP_V18_MEMORY_REV)},
                {"renderer",rendered.renderer},
                {"object_visibility_count",int(runtime.renderScene.sourceObjects.size())},
                {"shadow_update",QString::fromLatin1(shadowUpdateMode)},
                {"feature_fallback",rendered.featureFallback},
                {"feature_failure",rendered.featureFailure},
                {"escargot_requested",request.escargot},
                {"escargot_reported",rendered.escargotTelemetry.available},
                {"ssr_active",rendered.stats.ssrActive},
                {"local_probes_active",rendered.stats.probesActive},
                {"local_probe_count",int(rendered.stats.probeCount)},
                {"probe_bake_cpu_ms",rendered.stats.probeBakeMs},{"probe_baked_this_frame",rendered.stats.probeBaked},
                {"hybrid_optics_active",rendered.stats.hybridOpticsActive},
                {"ssao_active",rendered.stats.ssaoActive},{"hdr_bloom_active",rendered.stats.bloomActive},
                {"ssr_temporal_active",rendered.stats.ssrTemporalActive},
                {"optical_pixel_counts_valid",rendered.stats.opticalPixelCountsValid},
                {"optical_eligible_pixels",double(rendered.stats.opticalEligiblePixels)},
                {"optical_screen_hits",double(rendered.stats.opticalScreenHits)},
                {"optical_probe_pixels",double(rendered.stats.opticalProbePixels)},
                {"optical_history_accepted",double(rendered.stats.opticalHistoryAccepted)},
                {"surface_gpu_timing_valid",rendered.stats.surfaceGpuTimingValid},
                {"surface_gpu_timing_frame",double(rendered.stats.surfaceGpuTimingFrame)},
                {"surface_gpu_timing_mask",int(rendered.stats.surfaceGpuTimingMask)},
                {"reflections_gpu_ms",(rendered.stats.surfaceGpuTimingValid&&(rendered.stats.surfaceGpuTimingMask&1u))?QJsonValue(rendered.stats.reflectionsGpuMs):QJsonValue()},
                {"ssao_gpu_ms",(rendered.stats.surfaceGpuTimingValid&&(rendered.stats.surfaceGpuTimingMask&2u))?QJsonValue(rendered.stats.ssaoGpuMs):QJsonValue()},
                {"bloom_gpu_ms",(rendered.stats.surfaceGpuTimingValid&&(rendered.stats.surfaceGpuTimingMask&4u))?QJsonValue(rendered.stats.bloomGpuMs):QJsonValue()},
                {"composite_gpu_ms",(rendered.stats.surfaceGpuTimingValid&&(rendered.stats.surfaceGpuTimingMask&8u))?QJsonValue(rendered.stats.compositeGpuMs):QJsonValue()},
                {"genesis_mode",int(rendered.stats.genesisMode)},
                {"genesis_stage_valid",rendered.stats.genesis010StageTimingValid},
                {"genesis_visibility_ms",rendered.stats.genesis010StageTimingValid?QJsonValue(rendered.stats.genesis010VisibilityMs):QJsonValue()},
                {"genesis_lighting_ms",rendered.stats.genesis010StageTimingValid?QJsonValue(rendered.stats.genesis010LightingMs):QJsonValue()},
                {"genesis_status_valid",rendered.stats.genesis011StatusValid},
                {"genesis_record_overflow",int(rendered.stats.genesis011RecordOverflow)},
                {"genesis_tile_overflow",int(rendered.stats.genesis011TileOverflow)},
                {"zreflect_reported",rendered.stats.zReflectEnabled},
                {"zreflect_active",int(rendered.stats.zReflectActive)},
                {"zreflect_total",int(rendered.stats.zReflectTotal)},
                {"lt15_reported",rendered.stats.lumaTrace15Enabled},
                {"lt2_reported",rendered.stats.lumaTrace2Enabled},
                {"lt2_prepare_requested",request.lt2PrepEnabled},
                {"lt2_candidate_ready",request.lt2Prepared.has_value()},
                {"water_projected_candidates",int(rendered.escargotTelemetry.waterVisible)},
                {"water_receivers",int(rendered.escargotTelemetry.water)},
                {"source_triangles",int(rendered.escargotTelemetry.triangles)},
                {"sources",int(rendered.escargotTelemetry.sources)},
                {"optical_triangle_limit",int(rendered.escargotTelemetry.triangleLimit)},
                {"optical_submitted_triangles",int(rendered.escargotTelemetry.submittedTriangles)},
                {"geode_source_candidates",int(rendered.escargotTelemetry.geodeCandidates)},
                {"geode_source_selected",int(rendered.escargotTelemetry.geodeSelected)},
                {"geode_source_not_selected",int(rendered.escargotTelemetry.geodeNotSelected)},
                {"geode_receivers",int(rendered.escargotTelemetry.geodeReceivers)},
                {"geode_scene_facets",int(rendered.escargotTelemetry.geodeSceneFacets)},
                {"geode_protection",rendered.escargotTelemetry.geodeProtection},
                {"optical_plan",double(rendered.escargotTelemetry.planKey)},
                {"gpu_timing_valid",rendered.stats.gpuTimingValid},
                {"gpu_total_ms",rendered.stats.gpuTimingValid?QJsonValue(rendered.stats.gpuTotalMs):QJsonValue()}
            };
            const auto& tt=scene->adapted.transformTimings;
            metrics.insert("scene_update",QJsonObject{
                {"items",double(tt.items)},{"triangles",double(tt.triangles)},
                {"transforms_ms",tt.transformsMs},{"bvh_refit_ms",tt.refitMs},
                {"cpu_lanes",int(tt.cpuLanes)},{"worker_busy_wall_ms",tt.workerBusyWallMs},
                {"task_wall_ms",tt.taskWallMs},
                {"visibility_ms",tt.visibilityMs},{"optical_catalogue_ms",tt.opticalMs}});
            const auto& stMemory=rendered.stats;
            metrics.insert("z_memory",QJsonObject{
                {"texture_bytes",double(stMemory.zMemoryTextureBytes)},
                {"texture_baseline_bytes",double(stMemory.zMemoryTextureBaselineBytes)},
                {"normal_layers",int(stMemory.zMemoryNormalLayers)},
                {"roughness_layers",int(stMemory.zMemoryRoughnessLayers)},
                {"textures_compact",stMemory.zMemoryTexturesCompact},
                {"grid_bytes",double(stMemory.zMemoryGridBytes)},{"grid_enabled",stMemory.zMemoryGridEnabled},
                {"shared_ray_bytes",double(stMemory.zMemorySharedRayBytes)},{"shared_ray_used",stMemory.zMemorySharedRayUsed},
                {"atlas_active",int(stMemory.zMemoryAtlasActive)},
                {"split_vertices",int(stMemory.zMemorySplitVertices)},
                {"depth_only_indices",int(stMemory.zMemoryDepthOnlyIndices)}});
            const auto& mt=stMemory.zMemoryGpuTiming;
            if(mt.valid) metrics.insert("z_memory_gpu",QJsonObject{
                {"frame",double(mt.frame)},{"age_frames",double(mt.age)},{"optical_plan",double(mt.opticalPlan)},
                {"compute_ms",mt.computeMs},{"optical_ms",mt.opticalMs},{"main_ms",mt.mainMs},
                {"copy_ms",mt.copyMs},{"total_ms",mt.totalMs},
                {"depth_prepass_ms",mt.depthPrepassValid ? QJsonValue(mt.depthPrepassMs) : QJsonValue()}});
            const auto& weather=cse::warp::optical::currentOptions();
            metrics.insert("weather",QJsonObject{{"rain_requested",weather.rainStrength>0},
                {"rain_applied",weather.rainApplied}});
            metrics.insert("z_atmosphere",QJsonObject{{"requested",atmosphere.enabled},
                {"applied",weather.atmosphereApplied},{"gpu_pass_available",cse::warp::atmosphere::gpuPassAvailable},
                {"grain_gain",double(atmosphere.grainGain)},{"revision",cse::warp::atmosphere::revision},
                {"fog_requested",fogRequested},{"fog_applied",weather.fogApplied},
                {"fog_density",double(fog.density)},{"fog_base_height",double(fog.baseHeight)},
                {"fog_height_falloff",double(fog.heightFalloff)}});
            if (profiling) {
                using namespace cse::warp::profile;
                metrics.insert("frame_inputs",QJsonObject{
                    {"camera_reused",cameraInputsReused},{"local_lights_reused",lightInputsReused}});
                QJsonArray rows;
                double accounted=0;
                for(size_t i=0;i<count;++i) {
                    const auto& s=profileFrame.main[i];
                    if(s.calls) {
                        accounted+=s.exclusive;
                        rows.append(QJsonObject{{"name",QString::fromUtf8(names[i])},
                            {"exclusive_ms",s.exclusive},{"inclusive_ms",s.inclusive},
                            {"max_ms",s.maximum},{"calls",double(s.calls)}});
                    }
                }
                QJsonArray workers;
                for(size_t i=0;i<count;++i) {
                    const auto& s=profileFrame.workers[i];
                    if(s.calls) workers.append(QJsonObject{{"name",QString::fromUtf8(names[i])},
                        {"exclusive_ms",s.exclusive},{"inclusive_ms",s.inclusive},
                        {"max_ms",s.maximum},{"calls",double(s.calls)}});
                }
                const auto& st=rendered.stats;
                QJsonArray gpu;
                if(st.escProfile.gpuValid) {
                    const auto& g=st.escProfile;
                    gpu.append(QJsonObject{{"name","Compute"},{"ms",g.computeGpuMs}});
                    gpu.append(QJsonObject{{"name","Optique"},{"ms",g.opticalGpuMs}});
                    gpu.append(QJsonObject{{"name","Rendu principal"},{"ms",g.mainGpuMs}});
                    gpu.append(QJsonObject{{"name","Copie"},{"ms",g.copyGpuMs}});
                } else if(st.gpuTimingValid) {
                    gpu.append(QJsonObject{{"name","Rendu"},{"ms",st.gpuDrawMs}});
                    gpu.append(QJsonObject{{"name","Transfert"},{"ms",st.gpuTransferMs}});
                } else if(st.zMemoryGpuTiming.valid) {
                    const auto& g=st.zMemoryGpuTiming;
                    gpu.append(QJsonObject{{"name","Calcul"},{"ms",g.computeMs}});
                    gpu.append(QJsonObject{{"name","Optique"},{"ms",g.opticalMs}});
                    gpu.append(QJsonObject{{"name","Rendu principal"},{"ms",g.mainMs}});
                    gpu.append(QJsonObject{{"name","Copie"},{"ms",g.copyMs}});
                }
                QJsonObject functionProfile{{"wall_ms",profileFrame.elapsed},
                    {"unscoped_ms",std::max(0.,profileFrame.elapsed-accounted)},
                    {"main",rows},{"workers",workers},{"gpu",gpu}};
                if(st.zMemoryGpuTiming.valid && !st.escProfile.gpuValid && !st.gpuTimingValid) {
                    functionProfile.insert("gpu_sample_age_frames",double(st.zMemoryGpuTiming.age));
                    functionProfile.insert("gpu_sample_frame",double(st.zMemoryGpuTiming.frame));
                }
                metrics.insert("function_profile",functionProfile);
            }
            const QByteArray json=QJsonDocument(metrics).toJson(QJsonDocument::Compact);
            if (uint64_t(json.size())<result->backend_metrics_capacity) {
                std::memcpy(result->backend_metrics_json,json.constData(),size_t(json.size()));
                result->backend_metrics_json[json.size()]='\0';
                result->backend_metrics_bytes_written=uint32_t(json.size());
            }
        }
        scene->adapted.transformTimings={};
        result->status = CSE_WARP_BACKEND_OK;
        return CSE_WARP_BACKEND_OK;
    } catch (...) {
        writeMessage(result->message, result->message_capacity, "backend frame failed");
        return CSE_WARP_BACKEND_FAILURE;
    }
}

const CseWarpBackendApiV1 api = { sizeof(CseWarpBackendApiV1), CSE_WARP_BACKEND_ABI_MAJOR,
    CSE_WARP_BACKEND_ABI_MINOR, 0, []() -> const CseWarpBackendInfoV1* { return &info; },
    create, destroy, createScene, updateScene, destroyScene, render };
}

extern "C" CSE_WARP_BACKEND_EXPORT const CseWarpBackendApiV1* CSE_WARP_BACKEND_CALL
cse_warp_backend_query(uint32_t major, uint32_t minor) {
    return major == CSE_WARP_BACKEND_ABI_MAJOR && minor <= CSE_WARP_BACKEND_ABI_MINOR ? &api : nullptr;
}

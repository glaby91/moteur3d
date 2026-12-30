#pragma once

#include "../scene/object_scene_runtime.h"
#include "image_grade.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace cse::warp::render {

enum class GraphicsApi : std::uint8_t {
    None,
    Direct3D11,
    Vulkan,
    Metal,
    OpenGL,
    Software
};

enum class OutputKind : std::uint8_t {
    CpuPixels,
    NativeTarget
};

enum class PixelFormat : std::uint8_t {
    Rgba8Unorm,
    Bgra8Unorm,
    Rgba16Float,
    Rgba32Float
};

struct Extent {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

enum class FieldOfViewAxis : std::uint8_t {
    Horizontal,
    Vertical
};

struct CameraView {
    scene::Vec3 position{};
    scene::Vec3 target{0.0, 0.0, -1.0};
    scene::Vec3 up{0.0, 1.0, 0.0};
    double fieldOfViewDegrees = 60.0;
    FieldOfViewAxis fieldOfViewAxis = FieldOfViewAxis::Vertical;
    double nearPlane = 0.05;
    double farPlane = 10000.0;
};

// Handles are opaque integer tokens here. Only the matching backend adapter
// may interpret them as HWND/D3D objects, Vulkan handles or a Metal layer.
// The request itself has no dependency on a platform UI or graphics header.
struct NativeTargetHandles {
    std::uint64_t window = 0;
    std::uint64_t display = 0;
    std::uint64_t instance = 0;
    std::uint64_t physicalDevice = 0;
    std::uint64_t device = 0;
    std::uint64_t graphicsQueue = 0;
    std::uint64_t presentQueue = 0;
    std::uint64_t surface = 0;
    std::uint64_t swapchain = 0;
    std::uint64_t renderTarget = 0;
    std::uint64_t commandContext = 0;
    std::uint64_t platformLayer = 0;
};

struct OutputTarget {
    OutputKind kind = OutputKind::CpuPixels;
    Extent extent{};
    PixelFormat format = PixelFormat::Rgba8Unorm;

    // Caller-owned memory, valid until render() returns. Row stride is bytes.
    std::uint8_t* pixels = nullptr;
    std::size_t rowStrideBytes = 0;

    GraphicsApi nativeApi = GraphicsApi::None;
    NativeTargetHandles native{};
};

enum class ColorEncoding : std::uint8_t {
    LinearSrgb,
    SrgbEncoded
};

struct LightColor {
    double red = 1.0;
    double green = 1.0;
    double blue = 1.0;
};

struct DirectionalLight {
    scene::Vec3 direction{0.0, -1.0, 0.0};
    LightColor color{};
    double intensity = 1.0;
    bool enabled = true;
};

struct PointLight {
    std::string id;
    scene::Vec3 position{};
    LightColor color{};
    double intensity = 1.0;
    double radius = 1.0;
    bool enabled = true;
    bool exterior = false;
    bool spot = false;
    scene::Vec3 emissionDirection{};
    double coneCos = -1.0;
};

// Environment state comes from the scene/script layer. Rendering backends
// consume it but do not own day/night, sound or other scene scripts.
struct LightingState {
    ColorEncoding colorEncoding = ColorEncoding::LinearSrgb;
    LightColor ambientColor{0.03, 0.03, 0.03};
    double ambientIntensity = 1.0;
    DirectionalLight sun{};
    bool hasSun = false;
    double hourOfDay = 12.0;
    // Kept distinct for V17 backend parity: the scene render hour and the
    // time used to evaluate/prewarm shadow data can differ.
    double shadowHour = 12.0;
    double shadowPrefetchHour = 12.0;
    std::vector<PointLight> localLights;
};

struct RenderOptions {
    ImageGrade imageGrade{}; // Host-side, after rendering and before overlays.
    double exposure = 1.0;
    bool zAtmosphere = false;
    double zAtmosphereGain = .002;
    bool volumetricFog = false;
    double fogDensity = .003, fogBaseHeight = 0., fogHeightFalloff = .04;
    std::uint32_t rainMode = 0; // 0 off, 1 manual, 2 clouds/night
    double rainIntensity = .35, weatherSeconds = 0;
    std::uint32_t msaaSamples = 1;
    std::uint32_t sampleCount = 1;
    std::uint32_t maximumRayBounces = 1;
    bool shadows = true;
    bool reflections = true;
    bool edgeAntialiasing = true;
    bool denoising = false;
    bool progressive = false;
    bool functionProfiling = false;
    std::uint32_t rasterAnisotropy = 16, rasterLodPercent = 100;
    bool rasterCull = true, rasterDynamicLod = true;
    bool rasterHybridLight = true, rasterColorBalance = true;
    bool rasterFilmic = false, rasterClouds = false;
    bool memorySplit=true, memoryTextures=true, memoryGrid=true, memoryShared=true, memoryDepth=true, memoryTiming=true;
    bool lt2Prepare = true, denoiseDirect = false;
    unsigned lumaProfile = 25; // 1, 2 or 25
    unsigned computeGiProfile = 1; // low, premium, high end
    bool escargot = true;
    bool snailVision = false;
    bool zReflect = false, reflectionCull = true, reflectionPrepass = false;
    bool ssr = false; // Optional screen-space reflections on D3D11/LumaTrace.
    bool localProbes = false, hybridOptics = false;
    bool ssao = false, hdrBloom = false, ssrTemporal = false;
    bool ze2 = true, ze2Temporal = true, ze2SharedLight = true, ze2AtomicSources = false, widthBucket = true;
};

// C++17 read-only span over the published draw list. `owner` keeps the draw
// list and its resources alive; a render caller must not apply transforms to
// it until the request has completed.
struct SceneDrawView {
    std::shared_ptr<const scene::Runtime> owner;
    std::shared_ptr<const scene::ResourceCatalog> resources;
    const scene::DrawItem* items = nullptr;
    std::size_t itemCount = 0;
    std::uint64_t transformRevision = 0;
    std::uint64_t sceneGeneration = 0;
    // Optional indices covering every change since changeBaseRevision.
    const std::vector<size_t>* changedIndices = nullptr;
    std::uint64_t changeBaseRevision = 0;
};

SceneDrawView makeSceneDrawView(std::shared_ptr<const scene::Runtime> runtime);

struct RenderRequest {
    std::uint64_t frameId = 0;
    std::string backendId;
    SceneDrawView scene{};
    CameraView camera{};
    OutputTarget output{};
    LightingState lighting{};
    std::vector<scene::Vec3> shadowFocusPoints;
    RenderOptions options{};
    // Backend-owned settings stay opaque to the neutral request contract.
    std::string backendOptionsJson = "{}";
};

// RenderRequest is the host-side C++ contract used by WARP modules. It is not
// passed across a DLL boundary: a host adapter converts it to the fixed-layout
// C ABI in backend_contract.h, which also snapshots the V18 object draw view.

enum class RenderStatus : std::uint8_t {
    Success,
    InvalidRequest,
    BackendUnavailable,
    DeviceLost,
    Cancelled,
    Failed
};

struct RenderTelemetry {
    double cpuMilliseconds = 0.0;
    double gpuMilliseconds = 0.0;
    bool gpuTimingAvailable = false;
    std::uint64_t drawCalls = 0;
    std::uint64_t trianglesSubmitted = 0;
    std::uint64_t trianglesSkipped = 0;
    std::uint64_t raysTraced = 0;
    std::uint64_t bytesUploaded = 0;
};

struct RenderResult {
    RenderStatus status = RenderStatus::Failed;
    std::uint64_t frameId = 0;
    std::uint64_t sceneRevision = 0;
    std::string backendId;
    std::string message;
    RenderTelemetry telemetry{};
};

bool validateRenderRequest(const RenderRequest& request, std::string& error);

} // namespace cse::warp::render

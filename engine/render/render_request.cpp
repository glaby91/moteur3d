#include "render_request.h"

#include <cmath>
#include <limits>

namespace cse::warp::render {
namespace {

bool finite(const LightColor& color) {
    return std::isfinite(color.red) && std::isfinite(color.green) &&
           std::isfinite(color.blue) && color.red >= 0.0 &&
           color.green >= 0.0 && color.blue >= 0.0;
}

bool nonZero(const scene::Vec3& value) {
    const double length = std::hypot(value.x, value.y, value.z);
    return std::isfinite(length) && length > 1.0e-10;
}

bool independent(const scene::Vec3& a, const scene::Vec3& b) {
    const double al = std::hypot(a.x, a.y, a.z), bl = std::hypot(b.x, b.y, b.z);
    if (!std::isfinite(al) || !std::isfinite(bl) || al <= 1.e-10 || bl <= 1.e-10) return false;
    const double ax=a.x/al, ay=a.y/al, az=a.z/al, bx=b.x/bl, by=b.y/bl, bz=b.z/bl;
    return std::hypot(ay*bz-az*by, az*bx-ax*bz, ax*by-ay*bx) > 1.e-8;
}

std::size_t bytesPerPixel(PixelFormat format) {
    switch (format) {
    case PixelFormat::Rgba8Unorm:
    case PixelFormat::Bgra8Unorm: return 4;
    case PixelFormat::Rgba16Float: return 8;
    case PixelFormat::Rgba32Float: return 16;
    }
    return 0;
}

bool anyNativeHandle(const NativeTargetHandles& handles) {
    return handles.window || handles.display || handles.instance || handles.physicalDevice ||
           handles.device || handles.graphicsQueue || handles.presentQueue || handles.surface ||
           handles.swapchain || handles.renderTarget || handles.commandContext || handles.platformLayer;
}

} // namespace

SceneDrawView makeSceneDrawView(std::shared_ptr<const scene::Runtime> runtime) {
    SceneDrawView view;
    if (!runtime) return view;
    const std::vector<scene::DrawItem>& items = runtime->drawItems();
    view.owner = std::move(runtime);
    view.resources = view.owner->resourceCatalog();
    view.items = items.data();
    view.itemCount = items.size();
    view.transformRevision = view.owner->revision();
    view.sceneGeneration = view.owner->generation();
    return view;
}

bool validateRenderRequest(const RenderRequest& request, std::string& error) {
    error.clear();
    if (request.backendId.empty()) {
        error = "backendId is empty";
        return false;
    }
    if (!request.scene.owner || !request.scene.resources) {
        error = "scene draw view is missing its runtime owner or resources";
        return false;
    }
    if (!request.scene.resources->sealed() ||
        request.scene.resources != request.scene.owner->resourceCatalog()) {
        error = "scene draw view has no published, sealed resource catalog";
        return false;
    }
    const std::vector<scene::DrawItem>& currentItems = request.scene.owner->drawItems();
    if (request.scene.transformRevision != request.scene.owner->revision() ||
        request.scene.items != currentItems.data() || request.scene.itemCount != currentItems.size()) {
        error = "scene draw view is stale; rebuild it after the frame-boundary transform update";
        return false;
    }
    if (request.output.extent.width == 0 || request.output.extent.height == 0) {
        error = "output extent must be non-zero";
        return false;
    }
    if (request.output.extent.width > 32768 || request.output.extent.height > 32768) {
        error = "output extent exceeds the neutral contract limit";
        return false;
    }

    const std::size_t pixelBytes = bytesPerPixel(request.output.format);
    if (pixelBytes == 0 || request.output.extent.width >
        std::numeric_limits<std::size_t>::max() / pixelBytes) {
        error = "output pixel format or row size is invalid";
        return false;
    }
    const std::size_t minimumRowBytes = std::size_t(request.output.extent.width) * pixelBytes;
    if (request.output.kind == OutputKind::CpuPixels) {
        if (!request.output.pixels || request.output.rowStrideBytes < minimumRowBytes ||
            request.output.rowStrideBytes > std::numeric_limits<std::size_t>::max() / request.output.extent.height) {
            error = "CPU output requires a pixel buffer and a row stride large enough for the format";
            return false;
        }
    } else if (request.output.kind == OutputKind::NativeTarget) {
        if (request.output.nativeApi == GraphicsApi::None ||
            request.output.nativeApi == GraphicsApi::Software ||
            !anyNativeHandle(request.output.native)) {
            error = "native output requires a graphics API and at least one target handle";
            return false;
        }
    } else {
        error = "unknown output kind";
        return false;
    }

    const scene::Vec3 view = {
        request.camera.target.x - request.camera.position.x,
        request.camera.target.y - request.camera.position.y,
        request.camera.target.z - request.camera.position.z
    };
    if (!scene::finite(request.camera.position) || !scene::finite(request.camera.target) ||
        !scene::finite(request.camera.up) || !nonZero(view) || !nonZero(request.camera.up) || !independent(view, request.camera.up) ||
        !std::isfinite(request.camera.fieldOfViewDegrees) ||
        request.camera.fieldOfViewDegrees <= 1.0 || request.camera.fieldOfViewDegrees >= 179.0 ||
        (request.camera.fieldOfViewAxis != FieldOfViewAxis::Horizontal &&
         request.camera.fieldOfViewAxis != FieldOfViewAxis::Vertical) ||
        !std::isfinite(request.camera.nearPlane) || request.camera.nearPlane <= 0.0 ||
        !std::isfinite(request.camera.farPlane) || request.camera.farPlane <= request.camera.nearPlane) {
        error = "camera pose or projection is invalid";
        return false;
    }

    const auto& optics=request.options;
    if (optics.reflections &&
        (((optics.ssr || optics.localProbes) && optics.zReflect) ||
         ((optics.ssr || optics.localProbes) && optics.escargot && !optics.hybridOptics) ||
         (optics.ssrTemporal && !optics.ssr))) {
        error = "incompatible reflection options";
        return false;
    }
    if (!validImageGrade(request.options.imageGrade) ||
        !std::isfinite(request.options.exposure) || request.options.exposure < 0.0 ||
        request.options.exposure > 10000.0 ||
        !std::isfinite(request.options.rainIntensity) || request.options.rainIntensity < 0 ||
        request.options.rainIntensity > 1 || request.options.rainMode > 2 ||
        !std::isfinite(request.options.weatherSeconds) || request.options.weatherSeconds < 0 ||
        !std::isfinite(request.options.zAtmosphereGain) || request.options.zAtmosphereGain < 0 ||
        request.options.zAtmosphereGain > .0066 ||
        !std::isfinite(request.options.fogDensity) || request.options.fogDensity < 0 || request.options.fogDensity > .08 ||
        !std::isfinite(request.options.fogBaseHeight) || std::abs(request.options.fogBaseHeight) > 1000 ||
        !std::isfinite(request.options.fogHeightFalloff) || request.options.fogHeightFalloff < 0 ||
        request.options.fogHeightFalloff > .2 || request.options.sampleCount == 0 ||
        request.options.sampleCount > 65536 || request.options.maximumRayBounces > 64 ||
        (request.options.msaaSamples != 1 && request.options.msaaSamples != 2 &&
         request.options.msaaSamples != 4 && request.options.msaaSamples != 8)) {
        error = "render options are outside the neutral contract limits";
        return false;
    }
    if (!std::isfinite(request.lighting.hourOfDay) || request.lighting.hourOfDay < 0.0 ||
        request.lighting.hourOfDay >= 24.0 ||
        !std::isfinite(request.lighting.shadowHour) || request.lighting.shadowHour < 0 || request.lighting.shadowHour >= 24 ||
        !std::isfinite(request.lighting.shadowPrefetchHour) || request.lighting.shadowPrefetchHour < 0 ||
        request.lighting.shadowPrefetchHour >= 24 || !finite(request.lighting.ambientColor) ||
        !std::isfinite(request.lighting.ambientIntensity) || request.lighting.ambientIntensity < 0.0) {
        error = "environment lighting values are invalid";
        return false;
    }
    if (request.lighting.hasSun &&
        (!scene::finite(request.lighting.sun.direction) || !nonZero(request.lighting.sun.direction) ||
         !finite(request.lighting.sun.color) || !std::isfinite(request.lighting.sun.intensity) ||
         request.lighting.sun.intensity < 0.0)) {
        error = "sun light values are invalid";
        return false;
    }
    for (const PointLight& light : request.lighting.localLights) {
        if (light.id.empty() || !scene::finite(light.position) || !finite(light.color) ||
            !std::isfinite(light.intensity) || light.intensity < 0.0 ||
            !std::isfinite(light.radius) || light.radius <= 0.0 ||
            (light.spot && (!scene::finite(light.emissionDirection) || !nonZero(light.emissionDirection) ||
             !std::isfinite(light.coneCos) || light.coneCos < -1 || light.coneCos > 1))) {
            error = "a local light has invalid ID, position, color, intensity or radius";
            return false;
        }
    }
    if (request.backendOptionsJson.empty()) {
        error = "backendOptionsJson must contain an object, normally {}";
        return false;
    }
    return true;
}

} // namespace cse::warp::render

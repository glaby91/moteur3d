#include "../backends/frame_input_cache.h"
#include <iostream>

int main() {
    using namespace cse::warp::v18backends;
    bool ok = true;
    const auto check = [&](bool condition, const char* message) {
        if (!condition) std::cerr << message << '\n';
        ok &= condition;
    };

    CameraInputCache cameraCache;
    CseWarpCameraV1 camera{};
    camera.position[0] = 2.f;
    camera.field_of_view_radians = 1.f;
    check(!cameraCache.matches(camera, 1280, 720), "initial camera");
    cameraCache.remember(camera, 1280, 720);
    check(cameraCache.matches(camera, 1280, 720), "same camera");
    check(!cameraCache.matches(camera, 1920, 1080), "camera extent");
    auto moved = camera;
    moved.up[1] = 1.f;
    check(!cameraCache.matches(moved, 1280, 720), "camera orientation");
    moved = camera;
    moved.field_of_view_axis = CSE_WARP_FOV_VERTICAL;
    check(!cameraCache.matches(moved, 1280, 720), "camera FOV axis");
    moved = camera;
    moved.field_of_view_radians = 1.1f;
    check(!cameraCache.matches(moved, 1280, 720), "camera FOV");
    cameraCache.invalidate();
    check(!cameraCache.matches(camera, 1280, 720), "camera invalidation");

    LightInputCache lightCache;
    CseWarpLightV1 lights[2]{};
    lights[0].kind = 0;
    lights[0].enabled = 1;
    lights[1].kind = 2;
    lights[1].enabled = 1;
    lights[1].color[0] = .5f;
    CseWarpLightingV1 input{};
    input.struct_size = sizeof(input);
    input.light_count = 2;
    input.lights = lights;
    check(!lightCache.matches(input), "initial lights");
    lightCache.remember(input);
    CseWarpLightV1 copy[2] = {lights[0], lights[1]};
    input.lights = copy;
    copy[1].reserved = 42;
    check(lightCache.matches(input), "same lights at a different address");
    copy[0].intensity = 4.f;
    check(lightCache.matches(input), "sun changes independently");
    copy[0].kind = 1;
    check(!lightCache.matches(input), "new local light");
    copy[0] = lights[0];
    copy[1].color[0] = .6f;
    check(!lightCache.matches(input), "changed light color");
    copy[1] = lights[1];
    copy[1].position_or_direction[0] = 1.f;
    check(!lightCache.matches(input), "changed light position");
    copy[1] = lights[1];
    copy[1].flags = CSE_WARP_LIGHT_EXTERIOR;
    check(!lightCache.matches(input), "changed light flags");
    input.lights = nullptr;
    check(!LightInputCache::accepts(input) && !lightCache.matches(input), "missing lights");
    lightCache.remember(input);
    input.light_count = 0;
    lightCache.remember(input);
    check(lightCache.matches(input), "empty lights");
    input.struct_size = 0;
    check(!lightCache.matches(input), "invalid lighting structure");
    return ok ? 0 : 1;
}

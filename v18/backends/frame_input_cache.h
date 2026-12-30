#pragma once

#include "../../engine/render/backend_contract.h"
#include <cstddef>
#include <cstring>
#include <vector>

namespace cse::warp::v18backends {

// The derived camera depends only on these fields and the output dimensions.
// Compare float bits so a stable input can be reused without rounding changes.
class CameraInputCache {
    CseWarpCameraV1 camera_{};
    uint32_t width_ = 0, height_ = 0;
    bool valid_ = false;

public:
    void invalidate() noexcept { valid_ = false; }

    bool matches(const CseWarpCameraV1& camera, uint32_t width, uint32_t height) const noexcept {
        return valid_ && width_ == width && height_ == height &&
            camera_.field_of_view_axis == camera.field_of_view_axis &&
            std::memcmp(camera_.position, camera.position, sizeof(camera.position)) == 0 &&
            std::memcmp(camera_.target, camera.target, sizeof(camera.target)) == 0 &&
            std::memcmp(camera_.up, camera.up, sizeof(camera.up)) == 0 &&
            std::memcmp(&camera_.field_of_view_radians, &camera.field_of_view_radians, sizeof(float)) == 0;
    }

    void remember(const CseWarpCameraV1& camera, uint32_t width, uint32_t height) noexcept {
        camera_ = camera;
        width_ = width;
        height_ = height;
        valid_ = true;
    }
};

// Keep the input used to build the renderer's local-light list. The sun is
// handled separately and can change without rebuilding local lights.
class LightInputCache {
    std::vector<CseWarpLightV1> lights_;
    bool valid_ = false;

    static bool sameFloat(const float& a, const float& b) noexcept {
        return std::memcmp(&a, &b, sizeof(float)) == 0;
    }

    static bool isLocal(const CseWarpLightV1& light) noexcept {
        return light.enabled && (light.kind == 1 || light.kind == 2);
    }

    static bool sameLight(const CseWarpLightV1& a, const CseWarpLightV1& b) noexcept {
        return a.kind == b.kind && a.enabled == b.enabled && a.flags == b.flags &&
            std::memcmp(a.position_or_direction, b.position_or_direction, sizeof(a.position_or_direction)) == 0 &&
            std::memcmp(a.color, b.color, sizeof(a.color)) == 0 &&
            sameFloat(a.intensity, b.intensity) && sameFloat(a.radius, b.radius) &&
            std::memcmp(a.emission_direction, b.emission_direction, sizeof(a.emission_direction)) == 0 &&
            sameFloat(a.cone_cos, b.cone_cos);
    }

public:
    static bool accepts(const CseWarpLightingV1& input) noexcept {
        return input.struct_size >= sizeof(CseWarpLightingV1) &&
            (!input.light_count || input.lights);
    }

    bool matches(const CseWarpLightingV1& input) const noexcept {
        if (!valid_ || !accepts(input)) return false;
        std::size_t index = 0;
        for (uint32_t i = 0; i < input.light_count; ++i) {
            if (!isLocal(input.lights[i])) continue;
            if (index >= lights_.size() || !sameLight(lights_[index], input.lights[i])) return false;
            ++index;
        }
        return index == lights_.size();
    }

    void invalidate() noexcept { valid_ = false; }

    // Call only after the renderer's list has been rebuilt successfully.
    void remember(const CseWarpLightingV1& input) {
        valid_ = false;
        if (!accepts(input)) return;
        lights_.clear();
        for (uint32_t i = 0; i < input.light_count; ++i)
            if (isLocal(input.lights[i])) lights_.push_back(input.lights[i]);
        valid_ = true;
    }
};

} // namespace cse::warp::v18backends

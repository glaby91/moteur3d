#pragma once
#include <algorithm>
#include <cmath>

namespace cse::warp::atmosphere {
// V18 contract for the optional Z-Atmosphere pass. No GPU pass is installed yet.
// V17 used a positive, very low amplitude additive grain, without extinction.
struct Settings {
    bool enabled=false;
    float grainGain=.002f;
};
inline Settings validated(Settings s) noexcept {
    s.grainGain=std::isfinite(s.grainGain)?std::clamp(s.grainGain,0.f,.0066f):.002f;
    return s;
}
inline constexpr bool gpuPassAvailable=false;
inline constexpr const char* revision="001";
}

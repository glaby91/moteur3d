#pragma once
#include <algorithm>
#include <cmath>

namespace cse::warp::atmosphere {
// V18 contract for the optional GPU atmosphere pass.
// V17 used a positive, very low amplitude additive grain, without extinction.
struct Settings {
    bool enabled=false;
    float grainGain=.002f;
};
inline Settings validated(Settings s) noexcept {
    s.grainGain=std::isfinite(s.grainGain)?std::clamp(s.grainGain,0.f,.0066f):.002f;
    return s;
}
// Single-scattering height fog. Density is extinction per metre.
struct FogSettings {
    float density=0.f;
    float baseHeight=0.f;
    float heightFalloff=.04f;
};
inline FogSettings validatedFog(FogSettings s) noexcept {
    s.density=std::isfinite(s.density)?std::clamp(s.density,0.f,.08f):0.f;
    s.baseHeight=std::isfinite(s.baseHeight)?std::clamp(s.baseHeight,-1000.f,1000.f):0.f;
    s.heightFalloff=std::isfinite(s.heightFalloff)?std::clamp(s.heightFalloff,0.f,.2f):.04f;
    return s;
}
inline constexpr float fogMaxDistance=240.f;
inline constexpr bool gpuPassAvailable=true;
inline constexpr const char* revision="004";
}

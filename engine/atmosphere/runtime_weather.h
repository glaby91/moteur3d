#pragma once
#include "z_atmosphere.h"
#include "../../v17/atmosphere/atmosphere.h"
#include "../render/optical_runtime_options.h"

namespace cse::warp::atmosphere {
// A negative override retains the V17 environment-variable behavior.
inline float density() noexcept {
    const float overrideValue=optical::currentOptions().atmosphereDensity;
    if(overrideValue<0)return m3d::atmosphere::density();
    return std::isfinite(overrideValue)?std::clamp(overrideValue,0.f,m3d::atmosphere::maxDensity):0.f;
}
inline float rain() noexcept { return std::clamp(optical::currentOptions().rainStrength,0.f,1.f); }
}

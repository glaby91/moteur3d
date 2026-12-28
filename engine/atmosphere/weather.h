#pragma once
#include <algorithm>
#include <cmath>

namespace cse::warp::atmosphere {
enum class RainMode : unsigned { Off=0, Manual=1, CloudsAndNight=2 };
inline double rainStrength(unsigned mode,double intensity,bool clouds,double hour) noexcept {
    if(!std::isfinite(intensity) || !std::isfinite(hour))return 0;
    intensity=std::clamp(intensity,0.,1.);
    if(mode==unsigned(RainMode::Manual))return intensity;
    if(mode!=unsigned(RainMode::CloudsAndNight) || !clouds)return 0;
    hour=std::fmod(hour,24.);if(hour<0)hour+=24.;
    const double day=std::clamp(std::min(hour-5.,21.-hour)/2.,0.,1.);
    return intensity*(1.-.35*day);
}
}

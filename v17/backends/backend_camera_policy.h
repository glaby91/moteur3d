#pragma once
#include <cmath>
#include <limits>
namespace cse::backends {
inline bool validCameraDirection(float ex,float ey,float ez,float tx,float ty,float tz) noexcept{
    const double dx=double(tx)-double(ex),dy=double(ty)-double(ey),dz=double(tz)-double(ez);
    const double len2=dx*dx+dy*dy+dz*dz;
    return std::isfinite(len2)&&len2>1.e-12&&
        len2<=double(std::numeric_limits<float>::max())*.5;
}
}

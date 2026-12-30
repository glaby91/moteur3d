#include "m3d_raster_material.h"
#include <cmath>

int main() {
    m3d::Material mirror;
    mirror.metallic=.98f;
    mirror.transmissionPercent=2;
    mirror.roughnessScale=.035f;
    mirror.opticalMirror=true;
    const auto p=m3d::raster_material::prepare(mirror,1.f,true);
    if(std::abs(p.zm.metal-.98f)>1.e-5f || std::abs(p.zm.diffuse-.02f)>1.e-5f)return 1;
    mirror.opticalMirror=false;
    const auto glass=m3d::raster_material::prepare(mirror,1.f,true);
    if(glass.zm.metal!=0.f || glass.zm.diffuse!=1.f)return 2;
    mirror.opticalMirror=true;mirror.transmissionPercent=30;
    if(m3d::raster_material::prepare(mirror,1.f,true).zm.metal!=0.f)return 3;
    mirror.transmissionPercent=2;mirror.roughnessScale=.7f;
    if(m3d::raster_material::prepare(mirror,1.f,true).zm.metal!=0.f)return 4;
    return 0;
}

#pragma once
#include <cstdlib>
#include <cstring>
#include <cstdint>
namespace m3d::raster_audit {
// Opt-in shader isolation, NOT quality presets. All default to the full image.
enum : uint32_t { LocalOff=1u, ShadowOff=2u, NormalOff=4u };
inline bool enabled(const char* key){
    const char* v=std::getenv(key);return v&&std::strcmp(v,"1")==0;
}
inline uint32_t mask(){
    const char* v=std::getenv("CSE_WARP_RASTER_DIAG");
    if(!v)return 0;
    if(std::strcmp(v,"lights-off")==0)return LocalOff;
    if(std::strcmp(v,"shadows-off")==0)return ShadowOff;
    if(std::strcmp(v,"normals-off")==0)return NormalOff;
    return 0;
}
}

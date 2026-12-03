#pragma once
#include "backend_abi.h"
#include "backend_camera_policy.h"
#include <cmath>
#include <cstddef>
#include <limits>
#include <string_view>

namespace cse::backends {
inline constexpr std::string_view scenePrefix="CSE_SCENE_PATH_V1\n";
inline constexpr uint64_t maxScenePayload=32768;
inline constexpr uint32_t maxPreviewExtent=4096;
inline constexpr uint64_t maxPixels=uint64_t(std::numeric_limits<int>::max())/sizeof(uint32_t);
inline bool validName(std::string_view name) noexcept {
    if(name.empty()||name.size()>64)return false;
    for(char c:name)if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'))return false;
    return true;
}
inline bool validFrame(const CseBackendFrame& f,const CseBackendOutput& o,uint64_t caps) noexcept {
    if(f.struct_size<sizeof(f)||o.struct_size<sizeof(o)||!o.pixels||
       !f.width||!f.height||f.width>maxPreviewExtent||f.height>maxPreviewExtent||
       !f.samples||f.samples>4096||f.bounces>64||
       !(caps&CSE_BACKEND_CAP_PREVIEW)||(f.flags&~CSE_BACKEND_FRAME_FLAGS))return false;
    const uint64_t count=uint64_t(f.width)*uint64_t(f.height);
    if(count>maxPixels||count>o.pixel_capacity)return false;
    if((f.flags&CSE_BACKEND_FRAME_GI)&&!(caps&CSE_BACKEND_CAP_CPU_GI))return false;
    if((f.flags&CSE_BACKEND_FRAME_EDGE_AA)&&!(caps&CSE_BACKEND_CAP_EDGE_AA))return false;
    if((f.flags&CSE_BACKEND_FRAME_DENOISE)&&!(caps&CSE_BACKEND_CAP_DENOISE))return false;
    if(!std::isfinite(f.fov)||f.fov<=0.f||f.fov>=180.f||
       !std::isfinite(f.render_hour)||!std::isfinite(f.shadow_hour))return false;
    return validCameraDirection(f.eye[0],f.eye[1],f.eye[2],f.target[0],f.target[1],f.target[2]);
}
inline bool validPayload(const uint8_t* bytes,uint64_t size) noexcept {
    if(!bytes||size<=scenePrefix.size()||size>maxScenePayload)return false;
    std::string_view payload(reinterpret_cast<const char*>(bytes),size_t(size));
    return payload.substr(0,scenePrefix.size())==scenePrefix&&
           payload.find('\0')==std::string_view::npos;
}
inline bool validResult(const CseBackendFrame& f,const CseBackendOutput& o,
                        uint32_t* original,uint64_t capacity) noexcept {
    return o.struct_size>=sizeof(o)&&o.pixels==original&&o.pixel_capacity==capacity&&
           o.pixels_written==uint64_t(f.width)*f.height&&
           std::isfinite(o.render_ms)&&o.render_ms>=0;
}
}

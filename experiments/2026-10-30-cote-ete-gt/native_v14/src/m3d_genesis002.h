#pragma once
#include <cstdlib>
#include <cstring>
#include <cstddef>
#include <algorithm>
namespace m3d::genesis002 {
inline bool enabled() noexcept {
    const char* p=std::getenv("CSE_WARP_GENESIS_002");
    return p&&std::strcmp(p,"1")==0;
}
inline size_t batch(size_t base,size_t count) noexcept {
    // Preserve the original order and all triangle IDs; avoid huge catalogues.
    if(!base||count>32u*3u*240000u)return base;
    return std::min(base,size_t(32));
}
}

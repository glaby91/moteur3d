#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace m3d::escargot::policy {
// Shared across UI, the CPU planner and HLSL packet submission.
// 008C remains an explicit comparison profile, never an implicit default.
inline bool equals(const char* name,const char* value) noexcept {
    const char* raw=std::getenv(name);
    return raw&&std::strcmp(raw,value)==0;
}
inline bool enabled(const char* name,bool fallback=true) noexcept {
    const char* raw=std::getenv(name);
    return raw?std::strcmp(raw,"1")==0:fallback;
}
inline bool legacy008C() noexcept {return equals("CSE_WARP_ESCARGOT_MODE","008C");}
inline bool explicitZE2() noexcept {return equals("CSE_WARP_ESCARGOT_MODE","ZE2");}
inline bool atlasEnabled() noexcept {
    return !legacy008C()&&(explicitZE2()||enabled("CSE_WARP_ESCARGOT_ATLAS_010"));
}
inline bool visibilityEnabled() noexcept {
    return atlasEnabled()&&(explicitZE2()||enabled("CSE_WARP_ZE2_VISIBILITY"));
}
inline bool hitsEnabled() noexcept {return visibilityEnabled()&&enabled("CSE_WARP_ZE2_HITS");}
inline bool atomicEnabled() noexcept {return visibilityEnabled()&&enabled("CSE_WARP_ZE2_ATOMIC_SOURCES");}
inline bool sharedLightEnabled() noexcept {return visibilityEnabled()&&enabled("CSE_WARP_ZE2_SHARED_LIGHT");}
// The ordinary ZE2 preset is capped at 120k. Preserve explicit historical
// auto-budget experiments (atomic flag present with no fixed budget).
inline uint32_t fixedTriangleBudget() noexcept {
    if(equals("CSE_WARP_ZE2_MAX_TRIANGLES","400000"))return 400000;
    if(equals("CSE_WARP_ZE2_MAX_TRIANGLES","250000"))return 250000;
    if(equals("CSE_WARP_ZE2_MAX_TRIANGLES","120000"))return 120000;
    return std::getenv("CSE_WARP_ZE2_ATOMIC_SOURCES")?0u:120000u;
}
} // namespace m3d::escargot::policy

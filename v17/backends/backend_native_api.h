#pragma once
// Private same-build C++ interface. Never load a third-party binary here.
// The stable public preview C ABI remains separate.
#include "backend_abi.h"
#include "../moteur3d_v17_render.h"
#include "backend_native_build.h"
namespace cse::backends::native {
inline constexpr uint32_t version=1;
struct Api {
    uint32_t size,revision;
    const char* name;
    const char* build;
    void (CSE_BACKEND_CALL *render)(const v17render::Request*,const m3d::Camera*,
        const m3d::ShadowMap*,bool,v17render::BackendResult*);
    bool (CSE_BACKEND_CALL *prepareEscargot)(v17render::scenecompat::Runtime*);
};
using Query=const Api* (CSE_BACKEND_CALL *)(uint32_t);
}

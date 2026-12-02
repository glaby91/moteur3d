#pragma once
// Private shared-core API. The public module ABI sees only an opaque handle.
// Same-build C++ ABI is required here, not at the exported C module boundary.
#include "backend_abi.h"
#include "../moteur3d_v17_render.h"
#include <thread>

struct CseBackendSharedScene {
    std::thread::id owner=std::this_thread::get_id();
    uint32_t refs=1;
    std::shared_ptr<m3d::v16::Runtime> runtime;
    std::shared_ptr<const m3d::v16::SceneDatabase> database;
    std::shared_ptr<const m3d::ShadowMap> shadow;
    float shadowHour=-1.f;
    uint64_t shadowRevision=0;
};
namespace cse::backends {
CseBackendSharedScene* loadSharedScene(const uint8_t*,uint64_t) noexcept;
bool retainSharedScene(CseBackendSharedScene*) noexcept;
void releaseSharedScene(CseBackendSharedScene*) noexcept;
const m3d::ShadowMap& sharedShadow(CseBackendSharedScene&,float,bool&);
void activateSharedBackend(CseBackendSharedScene&,int backend);
}

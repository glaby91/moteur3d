#pragma once
#include "compute_contract.h"
#include <cmath>
namespace m3d::vkcompute {
// A producer may supply an exact closest hit only for the same ray and scene.
// Coverage alone is not proof of nearest-hit equivalence.
struct VisibilityKey {
 uint64_t sceneIdentity,sceneRevision,cameraRevision;
 uint32_t width,height,samples,primaryQuarter;
 bool operator==(const VisibilityKey& b) const noexcept {
 return sceneIdentity==b.sceneIdentity&&sceneRevision==b.sceneRevision&&cameraRevision==b.cameraRevision&&width==b.width&&height==b.height&&samples==b.samples&&primaryQuarter==b.primaryQuarter;
 }
};
struct alignas(16) PrimaryVisibility { Hit hit; uint32_t exact,rayIndex,pad0,pad1; };
static_assert(sizeof(PrimaryVisibility)==48);
inline bool canReusePrimary(const PrimaryVisibility& v,const VisibilityKey& produced,const VisibilityKey& requested,uint32_t rayIndex,uint32_t triangleCount,float nearT,float limit) noexcept {
 return produced==requested&&v.exact==1u&&v.rayIndex==rayIndex&&v.hit.status==1u&&v.hit.primitive<triangleCount&&std::isfinite(v.hit.t)&&v.hit.t>nearT&&v.hit.t<limit&&std::isfinite(v.hit.u)&&std::isfinite(v.hit.v)&&v.hit.u>=0&&v.hit.v>=0&&v.hit.u+v.hit.v<=1;
}
// All other cases require normal BVH traversal. Never use for secondary/shadow rays.
}

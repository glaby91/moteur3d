#pragma once
#include <cstdint>
namespace m3d::vkcompute {
struct GiKey {
 uint64_t sceneIdentity=0,sceneRevision=0,cameraRevision=0,lightingRevision=0,materialRevision=0;
 uint32_t width=0,height=0,samples=0,bounces=0,profile=0;
 bool operator==(const GiKey& b) const noexcept {
 return sceneIdentity==b.sceneIdentity&&sceneRevision==b.sceneRevision&&cameraRevision==b.cameraRevision&&lightingRevision==b.lightingRevision&&materialRevision==b.materialRevision&&width==b.width&&height==b.height&&samples==b.samples&&bounces==b.bounces&&profile==b.profile;
 }
};
class GiCache {
 GiKey key{}; uint64_t generation=0; bool ready=false,pending=false;
public:
 bool reusable(const GiKey& k) const noexcept {return ready&&!pending&&key==k;}
 uint64_t begin(const GiKey& k) noexcept {key=k;ready=false;pending=true;return ++generation;}
 bool complete(uint64_t ticket) noexcept {if(!pending||ticket!=generation)return false;pending=false;ready=true;return true;}
 void invalidate() noexcept {++generation;ready=false;pending=false;}
};
} // Caller must serialize access and call complete only after GPU completion and visibility barrier.

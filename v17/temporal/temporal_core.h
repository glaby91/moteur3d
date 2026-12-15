#pragma once
#include <cstdint>
namespace cse::temporal {
// Tokens are nonzero, monotonic within a session; reset cache on wrap/restart.
// Adapters must cover all inputs of their calculation, not just camera position.
struct Key {
    std::uint64_t session=0, scene=0, geometry=0, material=0, lighting=0;
    std::uint64_t object=0, content=0, pose=0, projection=0;
    std::uint32_t width=0, height=0;
};
enum class Scope { WorldInvariant, ViewDependent };
enum class Decision { Recompute, ExactReuse, RevalidateCandidate };
struct Entry { Key key{}; std::uint64_t frame=0; bool reference=false; Scope scope=Scope::ViewDependent; };
inline bool valid(const Key& k) noexcept {
    return k.session&&k.scene&&k.geometry&&k.material&&k.lighting&&k.object&&
           k.content&&k.pose&&k.projection&&k.width&&k.height;
}
inline Decision classify(const Entry& e,const Key& k,std::uint64_t frame,
                         std::uint64_t maxAge,Scope scope) noexcept {
    if((scope!=Scope::WorldInvariant&&scope!=Scope::ViewDependent)||
       (e.scope!=Scope::WorldInvariant&&e.scope!=Scope::ViewDependent)||!e.reference||!valid(e.key)||!valid(k)||!frame||!e.frame||
       e.frame>frame||frame-e.frame>maxAge) return Decision::Recompute;
    const auto& a=e.key;
    if(a.session!=k.session||a.scene!=k.scene||a.geometry!=k.geometry||
       a.material!=k.material||a.lighting!=k.lighting||a.object!=k.object||
       a.content!=k.content||a.projection!=k.projection||a.width!=k.width||
       a.height!=k.height) return Decision::Recompute;
    if((scope==Scope::WorldInvariant&&e.scope==Scope::WorldInvariant)||a.pose==k.pose) return Decision::ExactReuse;
    // Candidate is NOT permission to display or reuse output. Adapter must
    // validate visibility/coverage/depth or recompute using the real pose.
    return Decision::RevalidateCandidate;
}
}

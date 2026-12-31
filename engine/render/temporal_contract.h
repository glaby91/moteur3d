#pragma once
#include <cstdint>
#include <cstddef>
#include <memory>
#include <optional>
namespace cse::warp::temporal {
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

// Optional work may consume only the remaining budget. Required rendering
// never depends on a reservation succeeding.
struct Budget {
    std::uint64_t limit=0,used=0;
    bool reserve(std::uint64_t n) noexcept {
        if(used>limit || n>limit-used)return false;
        used+=n;return true;
    }
};
inline std::uint64_t optionalBudget(std::uint64_t target,std::uint64_t mandatory,
                                    std::uint64_t safety) noexcept {
    if(mandatory>=target)return 0;
    const auto remain=target-mandatory;
    return safety>=remain?0:remain-safety;
}

// Single preparation worker. Only immutable geometry visibility is retained.
// Camera comparison is supplied by the renderer and must cover every input
// affecting the mask. Optical results are always rebuilt independently.
template<class Frame,class Catalogue> class VisibilityMemo {
    std::weak_ptr<const Catalogue> owner_;
    std::optional<Frame> cached_;
    static constexpr std::size_t maxMaskBytes=4u*1024u*1024u;
public:
    template<class Camera,class Same,class Build>
    Frame prepare(const Camera& camera,const std::shared_ptr<const Catalogue>& owner,
                  Same same,Build build,bool* hit=nullptr) {
        if(hit)*hit=false;
        if(owner&&cached_&&owner_.lock()==owner&&same(cached_->camera,camera)) {
            try {
                Frame result=*cached_;
                result.catalogue=owner;
                result.camera=camera;
                if(hit)*hit=true;
                return result;
            } catch(...) { cached_.reset();owner_.reset(); }
        }
        Frame result=build(camera,owner);
        cached_.reset();owner_.reset();
        Budget capacity{maxMaskBytes,0};
        if(owner&&result.catalogue==owner&&capacity.reserve(result.opaque.size())&&
           capacity.reserve(result.boxes.size())) {
            try {
                cached_=result;
                cached_->catalogue.reset();cached_->optical.reset();owner_=owner;
            } catch(...) { cached_.reset();owner_.reset(); }
        }
        return result;
    }
};
}

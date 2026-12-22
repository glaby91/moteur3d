#pragma once
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>
namespace cse::temporal {
// Single worker only. Cache only exact, immutable geometry masks; no optical data.
template<class Frame,class Catalogue> class VisibilityMemo {
    std::weak_ptr<const Catalogue> owner_;
    std::optional<Frame> cached_;
    static constexpr std::size_t maxMaskBytes=4u*1024u*1024u;
public:
    template<class Camera,class Same,class Build>
    Frame prepare(const Camera& cam,const std::shared_ptr<const Catalogue>& owner,
                  Same same,Build build,bool* hit=nullptr) {
        if(hit)*hit=false;
        if(owner&&cached_&&owner_.lock()==owner&&same(cached_->camera,cam)) {
            try {
                Frame result=*cached_;
                result.catalogue=owner;
                result.camera=cam; // Refresh non-culling camera metadata for optical work.
                if(hit)*hit=true;
                return result;
            } catch(...) { cached_.reset(); owner_.reset(); }
        }
        Frame result=build(cam,owner);
        cached_.reset(); owner_.reset();
        if(owner&&result.catalogue==owner&&result.opaque.size()<=maxMaskBytes&&
           result.boxes.size()<=maxMaskBytes-result.opaque.size()) {
            try {
                cached_=result;
                cached_->catalogue.reset(); cached_->optical.reset(); owner_=owner;
            } catch(...) { cached_.reset(); owner_.reset(); }
        }
        return result;
    }
};
}

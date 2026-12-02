#pragma once
#include <atomic>
#include <cstdint>
namespace cse::android_wsi {
// Low bit is foreground. Every real transition changes the epoch, so a
// pause/resume during a GPU submission cannot validate the old frame.
class PresentationEpoch {
    std::atomic<uint64_t> state_{1};
public:
    uint64_t snapshot() const noexcept {return state_.load(std::memory_order_acquire);}
    void setForeground(bool active) noexcept {
        auto old=state_.load(std::memory_order_relaxed);
        while(bool(old&1u)!=active){
            const auto next=old+1u;
            if(state_.compare_exchange_weak(old,next,std::memory_order_release,std::memory_order_relaxed))return;
        }
    }
    bool accepts(uint64_t captured) const noexcept {
        return (captured&1u)!=0&&snapshot()==captured;
    }
};
}

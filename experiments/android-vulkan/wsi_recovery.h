#pragma once
#include <string_view>
namespace cse::android_wsi {
// Only known lifecycle failures are retryable. Device loss and all unknown errors remain fatal.
inline bool transient(std::string_view error) noexcept {
    return error=="Android presentation interrupted by lifecycle" ||
           error=="Qt Android Vulkan surface unavailable" ||
           error=="Vulkan swapchain became out of date before presentation" ||
           error=="Acquire native Vulkan display image: -1000001004" ||
           error=="Acquire native Vulkan display image: -1000000000";
}
struct Recovery {
    static constexpr unsigned limit=8;
    unsigned attempts=0;
    void reset() noexcept { attempts=0; }
    bool retry() noexcept { if(attempts>=limit)return false; ++attempts;return true; }
};
}

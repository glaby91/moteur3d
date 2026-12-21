#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <type_traits>
namespace m3d::lt25 {
// Single immediate-context owner; all writes to the resource must pass here.
// invalidate before replacing the resource, even if its address is reused.
inline thread_local int profileOverride=0;
inline bool optionEnabled(const char* name) noexcept {
    if(profileOverride)return profileOverride==25;
    const char* s=std::getenv(name);
    if(!s)s=std::getenv("CSE_WARP_LT25_GLOBAL");
    return s&&s[0]=='1'&&s[1]=='\0';
}
inline bool uploadMemoEnabled() noexcept {
    if(profileOverride)return profileOverride==25;
    static const bool enabled=optionEnabled("CSE_WARP_LT25_UPLOAD_MEMO");
    return enabled;
}
struct UploadCounts { std::uint64_t uploads=0,skips=0,bytesSkipped=0; };
template<class T> class UploadMemo {
    static_assert(std::is_trivially_copyable<T>::value,"byte-exact upload payload");
    std::array<unsigned char,sizeof(T)> bytes_{};
    const void* resource_=nullptr;
    const void* context_=nullptr;
    bool valid_=false;
    UploadCounts counts_{};
public:
    void invalidate() noexcept {valid_=false;resource_=context_=nullptr;}
    void beginFrame() noexcept {counts_={};}
    UploadCounts counts()const noexcept{return counts_;}
    template<class Write> bool submit(const T& value,const void* resource,const void* context,bool enabled,Write&& write){
        if(enabled&&resource&&context&&valid_&&resource_==resource&&context_==context&&
           std::memcmp(bytes_.data(),&value,sizeof(T))==0){++counts_.skips;counts_.bytesSkipped+=sizeof(T);return true;}
        invalidate();
        if(!write(value))return false;
        ++counts_.uploads;
        if(enabled&&resource&&context){std::memcpy(bytes_.data(),&value,sizeof(T));resource_=resource;context_=context;valid_=true;}
        return true;
    }
};
}

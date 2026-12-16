#pragma once
#include <string>
#include <stdexcept>
namespace m3d::dx11::r027 {
// Specialize only the exact values tested on the uploaded FrameConstants
// snapshot. No geometry, material, texture, sample or quality changes.
inline bool eligible(const float* peripheral,const float* hybrid,const float* plane,bool direct) noexcept{
    return !direct && peripheral[0]==0.f && peripheral[3]==1.f &&
        hybrid[0]==1.f && hybrid[3]==2.f && plane[2]==-4.f && plane[3]==0.f;
}
inline std::string specialize(std::string source){
    struct Substitution{const char* from;const char* to;};
    constexpr Substitution substitutions[]={
        {"peripheralControls.x","(0.0)"},{"peripheralControls.w","(1.0)"},
        {"hybridControls.x","(1.0)"},{"hybridControls.w","(2.0)"},
        {"zPlaneIds.z","(-4.0)"},{"zPlaneIds.w","(0.0)"}
    };
    for(const auto& item:substitutions){
        const std::string from(item.from),to(item.to);
        size_t pos=0,count=0;
        while((pos=source.find(from,pos))!=std::string::npos){
            // Do not match the leading part of a longer swizzle.
            size_t end=pos+from.size();
            if(end<source.size()&&((source[end]>='a'&&source[end]<='z')||(source[end]>='A'&&source[end]<='Z')||(source[end]>='0'&&source[end]<='9')||source[end]=='_')){pos=end;continue;}
            source.replace(pos,from.size(),to);pos+=to.size();++count;
        }
        if(!count)throw std::runtime_error("R027 specialization source changed");
    }
    return source;
}
}

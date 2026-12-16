#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace m3d::lt25 {
// Reorder only depth-only draws, never primitives inside a draw or the color pass.
// Keep exactly the same contiguous ranges as the reference path.
struct DepthRun {std::uint32_t first=0,count=0;double nearDepth=0;};
struct DepthRuns {
    static constexpr std::size_t maxRuns=4096;
    std::vector<DepthRun> color,depth;
    bool valid=false,ordered=false;
    template<class Chunks,class Visible,class Near>
    bool build(const Chunks& chunks,Visible visible,Near nearDepth){
        valid=ordered=false;color.clear();depth.clear();
        try {
            bool open=false;
            for(const auto& chunk:chunks){
                if(!visible(chunk)){open=false;continue;}
                const std::uint64_t first=chunk.first,count=chunk.count;
                const double key=nearDepth(chunk);
                if(!count||first+count>std::numeric_limits<std::uint32_t>::max()||!std::isfinite(key))return false;
                if(open&&std::uint64_t(color.back().first)+color.back().count==first){
                    color.back().count+=static_cast<std::uint32_t>(count);
                    color.back().nearDepth=std::min(color.back().nearDepth,key);
                }else{
                    if(color.size()==maxRuns)return false;
                    color.push_back({static_cast<std::uint32_t>(first),static_cast<std::uint32_t>(count),key});
                }
                open=true;
            }
            depth=color;
            std::stable_sort(depth.begin(),depth.end(),[](const auto& a,const auto& b){return a.nearDepth<b.nearDepth;});
            for(std::size_t i=0;i<depth.size();++i)ordered|=depth[i].first!=color[i].first;
            valid=true;return true;
        }catch(...){valid=ordered=false;return false;}
    }
};
}

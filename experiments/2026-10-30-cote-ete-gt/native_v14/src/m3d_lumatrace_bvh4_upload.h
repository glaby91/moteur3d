#pragma once

#include "m3d_lumatrace_bvh4.h"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace m3d::lumatrace_bvh_upload {
struct Range { std::uint32_t first=0,count=0; };

// Revisions are per node, so a renderer may skip any number of simulation
// ticks. Return false whenever a complete upload is safer or cheaper.
inline bool ranges(const LumaTraceBvh4& bvh,std::uint64_t uploaded,
                   std::uint64_t current,std::vector<Range>& out) {
    out.clear();
    const auto n=bvh.nodes.size();
    if(!uploaded || current<=uploaded || bvh.refitNodeRevisions.size()!=n ||
       bvh.refitChangedNodes.empty())return false;
    std::vector<std::uint32_t> dirty;
    for(auto index:bvh.refitChangedNodes) {
        if(index>=n)return false;
        const auto revision=bvh.refitNodeRevisions[index];
        if(!revision || revision>current)return false;
        if(revision>uploaded) {
            dirty.push_back(index);
            if(dirty.size()>n/4)return false;
        }
    }
    if(dirty.empty())return false;
    std::sort(dirty.begin(),dirty.end());
    dirty.erase(std::unique(dirty.begin(),dirty.end()),dirty.end());
    std::uint64_t uploadedNodes=0;
    for(auto index:dirty) {
        const auto end=out.empty()?0:std::uint64_t(out.back().first)+out.back().count;
        // A few unchanged nodes are cheap to include and reduce API calls.
        if(!out.empty() && index>=end && std::uint64_t(index)-end<=8) {
            const auto extra=std::uint64_t(index)+1-end;
            out.back().count+=std::uint32_t(extra);uploadedNodes+=extra;
        } else {
            if(out.size()>=64)return false;
            out.push_back({index,1});++uploadedNodes;
        }
        if(uploadedNodes>n/4)return false;
    }
    return true;
}
} // namespace m3d::lumatrace_bvh_upload

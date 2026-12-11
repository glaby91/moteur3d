#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

// No reordering, welding, LOD change, or material/primitive ID mutation.
namespace m3d::lt2::geometry001 {
inline unsigned mode() noexcept {
    const char* v=std::getenv("CSE_WARP_LT2_GEOMETRY_001");
    if(!v)return 2u; // validated G2 production default
    return std::strcmp(v,"1")==0?1u:std::strcmp(v,"2")==0?2u:0u;
}
inline size_t triangleBatch(unsigned m) noexcept {return m==2?128u:m==1?512u:4096u;}
inline size_t boxBatch(unsigned m) noexcept {return m==2?16u:m==1?32u:128u;}
template<class Chunk,class BoundsAt>
inline void build(std::vector<Chunk>& out,size_t total,size_t batch,BoundsAt at){
    out.clear();
    if(!total||!batch)return;
    out.reserve((total-1)/batch+1);
    for(size_t first=0;first<total;){
        const size_t count=std::min(batch,total-first);
        Chunk c=at(first);
        c.first=static_cast<uint32_t>(first);c.count=static_cast<uint32_t>(count);
        for(size_t i=first+1;i<first+count;++i){
            const auto v=at(i);
            c.mn.x=std::min(c.mn.x,v.mn.x);c.mn.y=std::min(c.mn.y,v.mn.y);c.mn.z=std::min(c.mn.z,v.mn.z);
            c.mx.x=std::max(c.mx.x,v.mx.x);c.mx.y=std::max(c.mx.y,v.mx.y);c.mx.z=std::max(c.mx.z,v.mx.z);
        }
        out.push_back(c);first+=count;
    }
}
}

#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>
#include <limits>
#include <cmath>

namespace m3d::lt2::experimental004 {
enum Feature:unsigned { Fine=1, Tight=2, Hierarchy=4, NoDepth=8, Batch=16, Cache=32 };
inline unsigned mask() noexcept {
    const char* s=std::getenv("CSE_WARP_LT2_EXPERIMENT_004");
    if(!s)return Fine|Tight|Hierarchy; // validated mask 7
    if(!*s)return 0;
    unsigned n=0;for(;*s;++s){if(*s<'0'||*s>'9'||n>63)return 0;n=n*10u+unsigned(*s-'0');}
    return n<=63?n:0;
}
inline size_t triangleBatch(unsigned flags,size_t base) noexcept{return flags&Fine?std::min(base,size_t(64)):base;}
inline size_t boxBatch(unsigned flags,size_t base) noexcept{return flags&Fine?std::min(base,size_t(8)):base;}
inline bool depthEnabled(unsigned flags,bool base) noexcept{return base&&!(flags&NoDepth);}
template<class B> B unite(B a,const B& b) noexcept{
    a.mn.x=std::min(a.mn.x,b.mn.x);a.mn.y=std::min(a.mn.y,b.mn.y);a.mn.z=std::min(a.mn.z,b.mn.z);
    a.mx.x=std::max(a.mx.x,b.mx.x);a.mx.y=std::max(a.mx.y,b.mx.y);a.mx.z=std::max(a.mx.z,b.mx.z);return a;
}
template<class B> bool finiteBounds(const B& b) noexcept {
    return std::isfinite(b.mn.x)&&std::isfinite(b.mn.y)&&std::isfinite(b.mn.z)&&std::isfinite(b.mx.x)&&std::isfinite(b.mx.y)&&std::isfinite(b.mx.z)&&b.mn.x<=b.mx.x&&b.mn.y<=b.mx.y&&b.mn.z<=b.mx.z;
}
// Static group bounds are scene-derived data, not a temporal visibility cache.
// Rebuild at the same time as chunks; no camera or per-frame state.
inline constexpr size_t hierarchyGroupSize=16;
template<class B> struct HierarchyGroup { B bounds; bool valid; };
template<class Chunks>
void prepareHierarchy(const Chunks& chunks,std::vector<HierarchyGroup<typename Chunks::value_type>>& groups){
    using Group=HierarchyGroup<typename Chunks::value_type>;
    groups.clear();
    const size_t count=chunks.size()/hierarchyGroupSize+(chunks.size()%hierarchyGroupSize!=0);
    if(count>(1024u*1024u)/sizeof(Group))return;
    try{
        groups.reserve(count);
        for(size_t start=0;start<chunks.size();start+=hierarchyGroupSize){
            auto bounds=chunks[start];bool valid=finiteBounds(bounds);
            for(size_t i=start+1;i<std::min(chunks.size(),start+hierarchyGroupSize);++i){
                valid=valid&&finiteBounds(chunks[i]);bounds=unite(bounds,chunks[i]);
            }
            groups.push_back({bounds,valid});
        }
    }catch(...){groups.clear();}
}
template<class Chunks,class Predicate,class Frustum>
void visibility(const Chunks& chunks,std::vector<uint8_t>& out,unsigned flags,Predicate reference,Frustum tight,
                const std::vector<HierarchyGroup<typename Chunks::value_type>>* groups=nullptr){
    out.assign(chunks.size(),0);
    constexpr size_t group=hierarchyGroupSize;
    const bool prepared=groups&&groups->size()==chunks.size()/group+(chunks.size()%group!=0);
    for(size_t start=0;start<chunks.size();){
        const size_t end=std::min(chunks.size(),start+((flags&Hierarchy)?group:1));
        if(flags&Hierarchy){
            if(prepared){
                const auto& g=(*groups)[start/group];
                if(g.valid&&!tight(g.bounds)){start=end;continue;}
            }else{
                auto bounds=chunks[start];bool valid=finiteBounds(bounds);
                for(size_t i=start+1;i<end;++i){valid=valid&&finiteBounds(chunks[i]);bounds=unite(bounds,chunks[i]);}
                if(valid&&!tight(bounds)){start=end;continue;}
            }
        }
        for(size_t i=start;i<end;++i)out[i]=uint8_t(reference(i)&&(!(flags&Tight)||!finiteBounds(chunks[i])||tight(chunks[i])));
        start=end;
    }
}
template<class Chunks>
bool compactIndices(const std::vector<uint32_t>& src,const Chunks& chunks,const std::vector<uint8_t>& visible,std::vector<uint32_t>& dst,size_t limit){
    dst.clear();if(chunks.size()!=visible.size())return false;
    size_t total=0,previousEnd=0;
    for(size_t i=0;i<chunks.size();++i){
        const size_t first=chunks[i].first,count=chunks[i].count;
        if(first!=previousEnd||first>src.size()||count>src.size()-first||count%3u)return false;
        previousEnd=first+count;
        if(visible[i]){if(count>limit-total)return false;total+=count;}
    }
    if(previousEnd!=src.size())return false;
    dst.reserve(total);
    for(size_t i=0;i<chunks.size();++i)if(visible[i]){
        const size_t first=chunks[i].first,count=chunks[i].count;
        dst.insert(dst.end(),src.begin()+first,src.begin()+first+count);
    }
    return true;
}
inline bool reuseCache(unsigned flags,bool valid,bool same,size_t oldSize,size_t newSize) noexcept{
    return (flags&Cache)&&valid&&same&&oldSize==newSize;
}
}

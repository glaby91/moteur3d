#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <type_traits>
#include <vector>

namespace m3d::shadow_upload {
// A texture contains the fine map followed by the global map, with padding
// at the end of its final row. Compare exact bytes, including NaNs and signed
// zero. Callers must also check texture identity, format and depth scale.
struct Rows { int first=0,last=0; }; // half-open
enum class Mode { Full, Unchanged, Partial };
struct Plan {
    Mode mode=Mode::Full;
    std::array<Rows,8> rows{};
    std::size_t count=0;
};
inline constexpr std::size_t cacheLimitBytes=8u*1024u*1024u;

template<class T>
inline Plan plan(int width,int height,const std::vector<T>& first,
                 const std::vector<T>& second,const std::vector<T>& previous) {
    static_assert(std::is_trivially_copyable<T>::value,"byte comparison requires trivial values");
    Plan out;
    if(width<=0 || height<=0 || width>4096 || height>8192)return out;
    const auto capacity=std::size_t(width)*std::size_t(height);
    if(first.size()>capacity || second.size()>capacity-first.size() ||
       previous.size()!=first.size()+second.size() || previous.empty())return out;
    const auto same=[&](std::size_t begin,std::size_t end) {
        const auto split=first.size();
        if(begin<split) {
            const auto stop=std::min(end,split);
            if(std::memcmp(first.data()+begin,previous.data()+begin,(stop-begin)*sizeof(T))!=0)
                return false;
            begin=stop;
        }
        return begin>=end || std::memcmp(second.data()+begin-split,previous.data()+begin,
                                          (end-begin)*sizeof(T))==0;
    };
    const auto total=previous.size();
    int dirtyRows=0;
    for(int y=0;y<height;++y) {
        const auto begin=std::size_t(y)*width;
        if(begin>=total || same(begin,std::min(total,begin+std::size_t(width))))continue;
        // Merge a single clean row to limit driver calls.
        if(out.count && y<=out.rows[out.count-1].last+1) {
            dirtyRows+=y-out.rows[out.count-1].last+1;
            out.rows[out.count-1].last=y+1;
        } else {
            if(out.count==out.rows.size())return Plan{};
            out.rows[out.count++]={y,y+1};++dirtyRows;
        }
        // A full upload is cheaper than many small updates for dense changes.
        if(dirtyRows>std::max(1,height/4))return Plan{};
    }
    out.mode=out.count?Mode::Partial:Mode::Unchanged;
    return out;
}

template<class T>
inline void rememberRows(int width,const std::vector<T>& first,const std::vector<T>& second,
                         std::vector<T>& previous,const Plan& plan) {
    if(plan.mode==Mode::Unchanged)return;
    if(plan.mode==Mode::Full) {
        previous=first;
        previous.insert(previous.end(),second.begin(),second.end());
        return;
    }
    for(std::size_t i=0;i<plan.count;++i) {
        auto begin=std::size_t(plan.rows[i].first)*width;
        const auto end=std::min(previous.size(),std::size_t(plan.rows[i].last)*width);
        if(begin<first.size()) {
            const auto stop=std::min(end,first.size());
            std::copy(first.begin()+begin,first.begin()+stop,previous.begin()+begin);
            begin=stop;
        }
        if(begin<end)
            std::copy(second.begin()+(begin-first.size()),second.begin()+(end-first.size()),
                      previous.begin()+begin);
    }
}

// Write a texture row range into tightly packed staging memory. Padding is
// explicit so the partial upload has the same contents as a full upload.
template<class T,class U,class Convert>
inline void writeRows(U* output,int width,Rows rows,const std::vector<T>& first,
                      const std::vector<T>& second,U padding,Convert convert) {
    const auto begin=std::size_t(rows.first)*width;
    const auto end=std::size_t(rows.last)*width;
    const auto split=first.size(),total=split+second.size();
    for(std::size_t i=begin;i<end;++i) {
        *output++=i<split?convert(first[i]):i<total?convert(second[i-split]):padding;
    }
}
template<class T>
inline void copyRows(T* output,int width,Rows rows,const std::vector<T>& first,
                     const std::vector<T>& second,T padding) {
    auto begin=std::size_t(rows.first)*width;
    const auto end=std::size_t(rows.last)*width;
    if(begin<first.size()) {
        const auto stop=std::min(end,first.size());
        output=std::copy(first.begin()+begin,first.begin()+stop,output);
        begin=stop;
    }
    if(begin<end && begin-first.size()<second.size()) {
        const auto stop=std::min(end,first.size()+second.size());
        output=std::copy(second.begin()+(begin-first.size()),second.begin()+(stop-first.size()),output);
        begin=stop;
    }
    std::fill(output,output+(end-begin),padding);
}
}

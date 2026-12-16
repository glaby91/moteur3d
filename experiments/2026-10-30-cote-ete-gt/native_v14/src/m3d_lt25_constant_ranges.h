#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
namespace m3d::lt25 {
// 16-byte aligned, byte-exact change ranges. No graphics API ownership.
struct ByteRange {std::size_t begin,end;};
template<std::size_t N> class ConstantRanges {
    static_assert(N>0&&N%16==0,"constant alignment");
    std::array<unsigned char,N> last_{};
    bool valid_=false;
public:
    void invalidate(){valid_=false;}
    std::vector<ByteRange> plan(const void* ptr)const{
        const auto* p=static_cast<const unsigned char*>(ptr);
        if(!valid_)return {{0,N}};
        std::vector<ByteRange> ranges;
        for(std::size_t i=0;i<N;i+=16){
            if(std::memcmp(p+i,last_.data()+i,16)==0)continue;
            // Merge tiny gaps: fewer driver submissions at bounded byte cost.
            if(!ranges.empty()&&i-ranges.back().end<=64)ranges.back().end=i+16;
            else ranges.push_back({i,i+16});
        }
        std::size_t bytes=0;for(auto r:ranges)bytes+=r.end-r.begin;
        if(ranges.size()>4||bytes>N/2)return {{0,N}};
        return ranges;
    }
    void commit(const void* ptr){std::memcpy(last_.data(),ptr,N);valid_=true;}
};
}

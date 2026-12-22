#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace m3d::lt25 {
// 16-byte aligned, byte-exact change ranges. No graphics API ownership.
struct ByteRange {std::size_t begin,end;};
template<std::size_t N> class ConstantRanges {
    static_assert(N>0&&N%16==0,"constant alignment");
    std::array<unsigned char,N> last_{};
    bool valid_=false;
public:
    void invalidate(){valid_=false;}
    struct Plan {std::array<ByteRange,4> ranges{};std::size_t count=0;};
    Plan plan(const void* ptr)const{
        const auto* p=static_cast<const unsigned char*>(ptr);
        const auto full=[](){Plan p;p.ranges[0]={0,N};p.count=1;return p;};
        if(!valid_)return full();
        Plan result;
        for(std::size_t i=0;i<N;i+=16){
            if(std::memcmp(p+i,last_.data()+i,16)==0)continue;
            // Merge tiny gaps: fewer driver submissions at bounded byte cost.
            if(result.count&&i-result.ranges[result.count-1].end<=64)result.ranges[result.count-1].end=i+16;
            else{if(result.count==result.ranges.size())return full();result.ranges[result.count++]={i,i+16};}
        }
        std::size_t bytes=0;for(std::size_t j=0;j<result.count;++j)bytes+=result.ranges[j].end-result.ranges[j].begin;
        if(bytes>N/2)return full();
        return result;
    }
    void commit(const void* ptr){std::memcpy(last_.data(),ptr,N);valid_=true;}
};
}

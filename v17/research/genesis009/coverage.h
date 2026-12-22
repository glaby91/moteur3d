#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
namespace warp::genesis009 {
// Bounded x/y in 1/256-pixel units, supplied after viewport clipping.
// 64-bit math; inclusive/exclusive edges supplied as bias (0 or -1).
struct Edge {int64_t a,b,c;};
struct Span {int lo,hi;};
inline int64_t floorDiv(int64_t n,int64_t d){return n/d-(n%d<0);}
inline int64_t ceilDiv(int64_t n,int64_t d){return n/d+(n%d>0);}
inline Span row(const std::array<Edge,3>& e,int y,int lo,int hi,int sx,int sy){
    for(auto a:e){
        const int64_t step=a.a*256,k=a.a*sx+a.b*(int64_t(y)*256+sy)+a.c;
        if(step>0)lo=int(std::max<int64_t>(lo,std::min<int64_t>(int64_t(hi)+1,ceilDiv(-k,step))));
        else if(step<0)hi=int(std::min<int64_t>(hi,std::max<int64_t>(int64_t(lo)-1,floorDiv(k,-step))));
        else if(k<0)return {lo,lo-1};
        if(lo>hi)return {lo,hi};
    }return {lo,hi};
}
// Conservative rejection: only reject if all four corners fail one edge.
inline bool reject(const std::array<Edge,3>& e,int x0,int y0,int x1,int y1){
    for(auto a:e)if(a.a*(a.a>=0?x1:x0)+a.b*(a.b>=0?y1:y0)+a.c<0)return true;
    return false;
}
}

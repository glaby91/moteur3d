#pragma once
// Backend-neutral tile scheduling. Fixed atlas coordinates; generations must
// never mix depth projections within a sample. No renderer or Qt dependencies.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
namespace cse::physics {
struct ShadowTile { int x,y,w,h; double priority; };
inline std::vector<ShadowTile> shadowTiles(int width,int height,int edge,double px,double py){
    if(width<=0||height<=0||edge<=0||!std::isfinite(px)||!std::isfinite(py))return {};
    px=std::clamp(px,0.,double(width-1));py=std::clamp(py,0.,double(height-1));
    std::vector<ShadowTile> out;
    for(int y=0;y<height;){
        const int h=std::min(edge,height-y);
        for(int x=0;x<width;){
            const int w=std::min(edge,width-x);
            const double dx=x+w*.5-px,dy=y+h*.5-py;
            out.push_back({x,y,w,h,dx*dx+dy*dy});x+=w;
        }
        y+=h;
    }
    std::stable_sort(out.begin(),out.end(),[](const auto& a,const auto& b){return a.priority<b.priority;});
    return out;
}
}

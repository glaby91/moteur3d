#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>
#include <utility>
namespace m3d::escargot::atlas010 {
// Four full-resolution-compatible layers + one cropped atlas layer.
// Tiles use a 2 pixel border; scale is defined in integer viewport pixels.
constexpr unsigned baseLayers=4,maxExtra=20,maxReceivers=baseLayers+maxExtra,atlasSlice=5;
struct Tile {int x=0,y=0,w=0,h=0,ox=0,oy=0,vw=0,vh=0;unsigned percent=50;};
class Packer {
    int w_,h_,x_=0,y_=0,row_=0;
    bool compact_=false;
    std::vector<Tile> used_;
public:
    Packer(int w,int h,bool compact=false):w_(w),h_(h),compact_(compact){}
    bool add(int x,int y,int w,int h,int fullW,int fullH,unsigned percent,Tile& t){
        if(fullW<=0||fullH<=0||w<=0||h<=0)return false;
        int vw=std::max(1,fullW*int(percent)/100),vh=std::max(1,fullH*int(percent)/100);
        int a=std::max(0,int(int64_t(x)*vw/fullW)-2),b=std::max(0,int(int64_t(y)*vh/fullH)-2);
        int c=std::min(vw,int((int64_t(x+w)*vw+fullW-1)/fullW)+2),d=std::min(vh,int((int64_t(y+h)*vh+fullH-1)/fullH)+2);
        int tw=c-a,th=d-b;
        if(tw<=0||th<=0||tw>w_||th>h_)return false;
        if(compact_){
            // Candidate coordinates are the origin or the right/bottom edge
            // of a previously placed rectangle. No extra atlas memory.
            std::vector<int> xs{0},ys{0};
            for(const auto& u:used_){xs.push_back(u.x+u.w);ys.push_back(u.y+u.h);}
            std::sort(xs.begin(),xs.end());xs.erase(std::unique(xs.begin(),xs.end()),xs.end());
            std::sort(ys.begin(),ys.end());ys.erase(std::unique(ys.begin(),ys.end()),ys.end());
            for(int ny:ys){
                if(ny+th>h_)break;
                // At a fixed Y, merge forbidden X intervals. Preserve the
                // exact original bottom-left candidate order, but do not
                // retest every rectangle for every X coordinate.
                std::vector<std::pair<int,int>> blocked;
                for(const auto& u:used_)
                    if(ny<u.y+u.h&&ny+th>u.y)
                        blocked.emplace_back(u.x-tw+1,u.x+u.w-1);
                std::sort(blocked.begin(),blocked.end());
                size_t interval=0;
                for(int nx:xs){
                    if(nx+tw>w_)break;
                    while(interval<blocked.size()&&blocked[interval].second<nx)++interval;
                    if(interval<blocked.size()&&blocked[interval].first<=nx)continue;
                    t={nx,ny,tw,th,nx-a,ny-b,vw,vh,percent};
                    used_.push_back(t);return true;
                }
            }
            return false;
        }
        int nx=x_,ny=y_,nr=row_;
        if(nx+tw>w_){nx=0;ny+=nr;nr=0;}
        if(ny+th>h_)return false;
        t={nx,ny,tw,th,nx-a,ny-b,vw,vh,percent};
        x_=nx+tw;y_=ny;row_=std::max(nr,th);
        return true;
    }
};
}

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
    std::vector<int> xs_{0},ys_{0};
    std::vector<std::pair<int,int>> blocked_;
    static void insertEdge(std::vector<int>& edges,int value){
        const auto it=std::lower_bound(edges.begin(),edges.end(),value);
        if(it==edges.end()||*it!=value)edges.insert(it,value);
    }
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
            // Edges are maintained in sorted order after each successful placement.
            for(size_t yi=0;yi<ys_.size();++yi){
                const int ny=ys_[yi];
                if(ny+th>h_)break;
                // At a fixed Y, merge forbidden X intervals. Preserve the
                // exact original bottom-left candidate order, but do not
                // retest every rectangle for every X coordinate.
                blocked_.clear();
                for(const auto& u:used_)
                    if(ny<u.y+u.h&&ny+th>u.y)
                        blocked_.emplace_back(u.x-tw+1,u.x+u.w-1);
                std::sort(blocked_.begin(),blocked_.end());
                size_t interval=0;
                for(size_t xi=0;xi<xs_.size();++xi){
                    const int nx=xs_[xi];
                    if(nx+tw>w_)break;
                    while(interval<blocked_.size()&&blocked_[interval].second<nx)++interval;
                    if(interval<blocked_.size()&&blocked_[interval].first<=nx)continue;
                    t={nx,ny,tw,th,nx-a,ny-b,vw,vh,percent};
                    used_.push_back(t);
                    insertEdge(xs_,nx+tw);insertEdge(ys_,ny+th);return true;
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

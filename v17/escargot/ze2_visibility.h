#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace m3d::escargot::ze2 {
// A coarse, receiver-only depth buffer. Its results affect ranking only.
// A near-plane crossing keeps the original conservative footprint.
struct Point { double x,y,z; };
class Visibility {
    struct Sample { double q=0; size_t id=0; };
    int w,h;
    std::vector<Sample> samples;
public:
    Visibility(int width,int height):w(width),h(height),samples(size_t(w)*h){}
    // Camera space x and y scaled by the horizontal/vertical half FOV tangents.
    bool add(size_t id,Point a,Point b,Point c){
        for(auto p:{&a,&b,&c}){
            if(!(p->z>=.08))return false;
            p->z=1./p->z;
            p->x=(.5+.5*p->x*p->z)*w;
            p->y=(.5-.5*p->y*p->z)*h;
            if(!std::isfinite(p->x)||!std::isfinite(p->y))return false;
        }
        const double bx=b.x-a.x,by=b.y-a.y,cx=c.x-a.x,cy=c.y-a.y;
        const double det=bx*cy-by*cx;
        if(!std::isfinite(det)||std::abs(det)<1e-10)return false;
        const int x0=int(std::clamp(std::min({a.x,b.x,c.x}),0.,double(w)));
        const int y0=int(std::clamp(std::min({a.y,b.y,c.y}),0.,double(h)));
        const int x1=int(std::ceil(std::clamp(std::max({a.x,b.x,c.x}),0.,double(w))));
        const int y1=int(std::ceil(std::clamp(std::max({a.y,b.y,c.y}),0.,double(h))));
        const double inv=1./det;
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){
            double dx=x+.5-a.x,dy=y+.5-a.y;
            double u=(dx*cy-dy*cx)*inv,v=(bx*dy-by*dx)*inv;
            if(u<0||v<0||u+v>1)continue;
            double q=a.z+u*(b.z-a.z)+v*(c.z-a.z);
            auto& s=samples[size_t(y)*w+x];
            if(q>s.q)s={q,id};
        }
        return true;
    }
    std::vector<unsigned> counts(size_t n)const{
        std::vector<unsigned> hits(n);
        for(auto s:samples)if(s.q>0)++hits.at(s.id);
        return hits;
    }
};
inline double priority(double area,unsigned hits,double scale,bool locked,double bonus){
    // Leave subpixel and occluded facets eligible, with a low priority.
    return std::sqrt(std::min(area,(hits+.125)*scale))*(locked?bonus:1.);
}
}

#pragma once
#include "../m3d_engine.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace m3d {
// Conservative CPU reference Hi-Z. Only fully covered cells of actual opaque
// triangles receive depth. No projected object box is treated as solid.
class ObjectOcclusion {
    static constexpr int W=96,H=54,Levels=8;
    struct Point { double x,y,z; };
    struct Rect { double x0,y0,x1,y1,z; };
    struct Level { int w=0,h=0;std::vector<float> z; };
    std::array<Level,Levels> levels_;
    Camera camera_{};
    bool ready_=false;
    bool project(V p,Point& out) const {
        const V q=p-camera_.eye;
        const double z=dot(q,camera_.f),h=camera_.tanHalf,aspect=camera_.aspect;
        if(!std::isfinite(z)||z<=.081||!(h>0)||!(aspect>0))return false;
        out={(dot(q,camera_.r)/(z*h)*.5+.5)*W,
             (dot(q,camera_.u)*aspect/(z*h)*.5+.5)*H,z};
        return std::isfinite(out.x)&&std::isfinite(out.y);
    }
    bool rectangle(V lo,V hi,Rect& r) const {
        r={INF,INF,-INF,-INF,INF};
        for(unsigned i=0;i<8;++i){
            Point p;
            if(!project({i&1?hi.x:lo.x,i&2?hi.y:lo.y,i&4?hi.z:lo.z},p))return false;
            r.x0=std::min(r.x0,p.x);r.x1=std::max(r.x1,p.x);
            r.y0=std::min(r.y0,p.y);r.y1=std::max(r.y1,p.y);r.z=std::min(r.z,p.z);
        }
        return true;
    }
    static double edge(const Point& a,const Point& b,double x,double y){
        return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x);
    }
    void raster(const Obj& obj,std::size_t& work) {
        Point a,b,c;
        if(!project(obj.a,a)||!project(obj.b,b)||!project(obj.c,c))return;
        double area=edge(a,b,c.x,c.y);
        if(!std::isfinite(area)||std::abs(area)<1.e-8)return;
        if(area<0){std::swap(b,c);area=-area;}
        const double x0=std::max(0.,std::min({a.x,b.x,c.x}));
        const double y0=std::max(0.,std::min({a.y,b.y,c.y}));
        const double x1=std::min(double(W),std::max({a.x,b.x,c.x}));
        const double y1=std::min(double(H),std::max({a.y,b.y,c.y}));
        if(x0>=x1||y0>=y1)return;
        const float depth=float(std::max({a.z,b.z,c.z}));
        if(!std::isfinite(depth))return;
        const double tolerance=area*1.e-5+1.e-8;
        auto& base=levels_[0];
        for(int y=int(y0);y<int(std::ceil(y1));++y)
            for(int x=int(x0);x<int(std::ceil(x1));++x){
                if(++work>500000)return;
                bool covered=true;
                for(int dy=0;dy<2&&covered;++dy)for(int dx=0;dx<2;++dx){
                    const double px=x+dx,py=y+dy;
                    if(edge(a,b,px,py)<=tolerance || edge(b,c,px,py)<=tolerance ||
                       edge(c,a,px,py)<=tolerance){covered=false;break;}
                }
                if(covered)base.z[std::size_t(y)*W+x]=std::min(base.z[std::size_t(y)*W+x],depth);
            }
    }
public:
    static bool requested(){
        const char* v=std::getenv("CSE_WARP_OBJECT_HIZ");
        return v && std::strcmp(v,"1")==0;
    }
    void clear(){ready_=false;}
    void build(const Scene& scene,const Camera& cam){
        clear();camera_=cam;
        if(scene.sourceObjects.empty())return;
        struct Candidate {std::size_t index;double score;};
        std::vector<Candidate> candidates;candidates.reserve(scene.sourceObjects.size());
        for(std::size_t i=0;i<scene.sourceObjects.size();++i){
            const auto& o=scene.sourceObjects[i];
            if(!o.triangleCount||o.triangleCount>2048 ||
               std::size_t(o.firstTriangle)+o.triangleCount>scene.obj.size())continue;
            const auto& t=scene.obj[o.firstTriangle];
            if(t.kind!=Kind::Triangle||t.mat>=scene.mat.size())continue;
            const auto& m=scene.mat[t.mat];
            if(m.transmissionPercent||m.waterSurface)continue;
            Rect b;if(!rectangle(o.mn,o.mx,b))continue;
            const double w=std::max(0.,std::min(double(W),b.x1)-std::max(0.,b.x0));
            const double h=std::max(0.,std::min(double(H),b.y1)-std::max(0.,b.y0));
            if(w*h>=4.)candidates.push_back({i,w*h});
        }
        const auto count=std::min<std::size_t>(64,candidates.size());
        std::partial_sort(candidates.begin(),candidates.begin()+count,candidates.end(),
            [](const Candidate& a,const Candidate& b){return a.score>b.score;});
        levels_[0].w=W;levels_[0].h=H;levels_[0].z.assign(W*H,INF);
        std::size_t triangles=0,work=0;
        for(std::size_t i=0;i<count && work<=500000;++i){
            const auto& o=scene.sourceObjects[candidates[i].index];
            if(triangles+o.triangleCount>8192)continue;
            // Validate every material before using any part as an occluder.
            bool opaque=true;
            for(uint32_t j=0;j<o.triangleCount;++j){
                const auto& t=scene.obj[o.firstTriangle+j];
                if(t.kind!=Kind::Triangle||t.mat>=scene.mat.size()||
                   scene.mat[t.mat].transmissionPercent||scene.mat[t.mat].waterSurface){opaque=false;break;}
            }
            if(!opaque)continue;
            for(uint32_t j=0;j<o.triangleCount && work<=500000;++j)
                raster(scene.obj[o.firstTriangle+j],work);
            triangles+=o.triangleCount;
        }
        for(int l=1;l<Levels;++l){
            const auto& prev=levels_[l-1];auto& dst=levels_[l];
            dst.w=(prev.w+1)/2;dst.h=(prev.h+1)/2;dst.z.resize(std::size_t(dst.w)*dst.h);
            for(int y=0;y<dst.h;++y)for(int x=0;x<dst.w;++x){
                float z=0.f;
                for(int j=0;j<2;++j)for(int k=0;k<2;++k)
                    z=std::max(z,prev.z[std::size_t(std::min(prev.h-1,2*y+j))*prev.w+std::min(prev.w-1,2*x+k)]);
                dst.z[std::size_t(y)*dst.w+x]=z;
            }
        }
        ready_=true;
    }
    bool hidden(V lo,V hi)const {
        if(!ready_)return false;
        Rect b;if(!rectangle(lo,hi,b)||b.x0<0||b.y0<0||b.x1>=W||b.y1>=H)return false;
        int x0=std::max(0,int(std::floor(b.x0-.001))),y0=std::max(0,int(std::floor(b.y0-.001)));
        int x1=std::min(W-1,int(std::floor(b.x1+.001))),y1=std::min(H-1,int(std::floor(b.y1+.001)));
        int level=0;
        while(level+1<Levels && ((x1>>level)-(x0>>level)>3 || (y1>>level)-(y0>>level)>3))++level;
        const auto& z=levels_[level];
        const double limit=b.z-std::max(.02,b.z*1.e-4);
        for(int y=y0>>level;y<=y1>>level;++y)for(int x=x0>>level;x<=x1>>level;++x)
            if(!(z.z[std::size_t(y)*z.w+x]<limit))return false;
        return true;
    }
};
} // namespace m3d

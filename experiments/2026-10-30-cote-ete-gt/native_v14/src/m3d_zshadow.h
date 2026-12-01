#pragma once
#include "m3d_engine.h"

namespace m3d::zshadow {
// One immutable world-space map; current illumination is intentionally independent.
inline V direction(const ShadowMap& m){return norm(cross(m.up,m.right));}

inline void fit(ShadowMap& m,const Scene& s,V light){
    light=norm(light);
    const V ref=std::abs(light.y)>.99f?V{0,0,1}:V{0,1,0};
    m.right=norm(cross(ref,light));m.up=cross(m.right,light);
    if(s.root<0 || size_t(s.root)>=s.node.size())return;
    const Node& n=s.node[size_t(s.root)];
    if(!std::isfinite(n.mn.x)||!std::isfinite(n.mn.y)||!std::isfinite(n.mn.z)||
       !std::isfinite(n.mx.x)||!std::isfinite(n.mx.y)||!std::isfinite(n.mx.z)||
       n.mn.x>n.mx.x||n.mn.y>n.mx.y||n.mn.z>n.mx.z)return;
    const V center=n.mn*.5f+n.mx*.5f;
    float lx=INF,ly=INF,hx=-INF,hy=-INF,hd=-INF;
    for(int k=0;k<8;++k){
        const V p=V{k&1?n.mx.x:n.mn.x,k&2?n.mx.y:n.mn.y,k&4?n.mx.z:n.mn.z}-center;
        const float x=dot(p,m.right),y=dot(p,m.up),d=dot(p,light);
        lx=std::min(lx,x);hx=std::max(hx,x);ly=std::min(ly,y);hy=std::max(hy,y);hd=std::max(hd,d);
    }
    const float span=std::max(1.f,std::max(hx-lx,hy-ly)*.5f)*1.02f;
    const float dist=std::max(1.f,hd+std::max(1.f,span*.02f));
    if(!std::isfinite(span)||!std::isfinite(dist))return;
    m.base=center+m.right*((lx+hx)*.5f)+m.up*((ly+hy)*.5f);
    m.span=span;m.dist=dist;
}

struct P{double x,y,z;};
struct Poly{std::array<P,10> p{};int n=0;};
inline double coord(const P& p,int axis){return axis?p.y:p.x;}
inline Poly clip(const Poly& in,int axis,double edge,double sign){
    Poly out;
    for(int i=0;i<in.n;++i){
        const P a=in.p[i],b=in.p[(i+1)%in.n];
        const double da=sign*(coord(a,axis)-edge),db=sign*(coord(b,axis)-edge);
        if(da>=0)out.p[out.n++]=a;
        // Strict crossing: a vertex on the clipping plane is emitted once.
        if((da>0&&db<0)||(da<0&&db>0)){
            const double t=da/(da-db);
            out.p[out.n++]={a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t};
        }
    }
    return out;
}
inline int firstCell(double x,int size){return int(std::clamp(std::ceil(x-.5),0.,double(size)));}
inline int lastCell(double x,int size){return int(std::clamp(std::floor(x+.5),-1.,double(size-1)));}
inline double edge2(P a,P b){const double x=b.x-a.x,y=b.y-a.y;return x*x+y*y;}

// Only under-resolved projected triangles are conservatively stamped.
// Clip by scanline then by cell; no bbox-sized work for long diagonal strips.
// The depth is the farthest covered point or the extrapolated center plane,
// whichever is farther: do not introduce a closer fictitious self-occluder.
inline void stamp(ShadowMap& m,P a,P b,P c){
    const double area=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
    const double longest=std::max({edge2(a,b),edge2(b,c),edge2(c,a)});
    if(!std::isfinite(area)||!std::isfinite(longest)||longest<1e-16||
       std::abs(area)<1e-10||area*area>2.25*longest)return;
    const double dx=((b.z-a.z)*(c.y-a.y)-(c.z-a.z)*(b.y-a.y))/area;
    const double dy=((b.x-a.x)*(c.z-a.z)-(c.x-a.x)*(b.z-a.z))/area;
    if(!std::isfinite(dx)||!std::isfinite(dy))return;
    Poly tri;tri.n=3;tri.p[0]=a;tri.p[1]=b;tri.p[2]=c;
    const int ymin=firstCell(std::min({a.y,b.y,c.y}),m.size);
    const int ymax=lastCell(std::max({a.y,b.y,c.y}),m.size);
    for(int y=ymin;y<=ymax;++y){
        const Poly row=clip(clip(tri,1,double(y)-.5,1.),1,double(y)+.5,-1.);
        if(!row.n)continue;
        double lo=row.p[0].x,hi=lo;
        for(int i=1;i<row.n;++i){lo=std::min(lo,row.p[i].x);hi=std::max(hi,row.p[i].x);}
        for(int x=firstCell(lo,m.size);x<=lastCell(hi,m.size);++x){
            const Poly cell=clip(clip(row,0,double(x)-.5,1.),0,double(x)+.5,-1.);
            if(!cell.n)continue;
            double far=a.z+dx*(x-a.x)+dy*(y-a.y);
            for(int i=0;i<cell.n;++i)far=std::max(far,cell.p[i].z);
            if(std::isfinite(far)&&far>=0.&&far<double(std::numeric_limits<float>::max())){
                float& depth=m.d[size_t(y)*m.size+x];
                depth=std::min(depth,float(far));
            }
        }
    }
}
inline void stampThinTriangles(ShadowMap& m,const Scene& s,V light){
    const double scale=double(m.size)/(2.*m.span),center=m.size*.5-.5;
    const auto project=[&](V p){
        const V q=p-m.base;
        return P{dot(q,m.right)*scale+center,dot(q,m.up)*scale+center,double(m.dist)-dot(q,light)};
    };
    for(const Obj& o:s.obj){
        if(o.kind!=Kind::Triangle||size_t(o.mat)>=s.mat.size()||s.mat[o.mat].transmissionPercent)continue;
        const V b=o.len2>0?o.a+o.center:o.b,c=o.len2>0?o.a+o.core:o.c;
        const P a0=project(o.a),b0=project(b),c0=project(c);
        if(!std::isfinite(a0.x)||!std::isfinite(a0.y)||!std::isfinite(a0.z)||
           !std::isfinite(b0.x)||!std::isfinite(b0.y)||!std::isfinite(b0.z)||
           !std::isfinite(c0.x)||!std::isfinite(c0.y)||!std::isfinite(c0.z))continue;
        stamp(m,a0,b0,c0);
    }
}
}

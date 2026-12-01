#pragma once
#include "m3d_engine.h"

namespace m3d::zshadow {
// One immutable world-space map; current illumination is intentionally independent.
inline V direction(const ShadowMap& m){return dot(m.projectionDirection,m.projectionDirection)>.5f?m.projectionDirection:norm(cross(m.up,m.right));}

// Portable C++17 SWAR popcount: no hardware feature assumption.
inline unsigned countBits(uint64_t x){
    x=x-((x>>1)&UINT64_C(0x5555555555555555));
    x=(x&UINT64_C(0x3333333333333333))+((x>>2)&UINT64_C(0x3333333333333333));
    x=(x+(x>>4))&UINT64_C(0x0f0f0f0f0f0f0f0f);
    return unsigned((x*UINT64_C(0x0101010101010101))>>56);
}
inline void fit(ShadowMap& m,const Scene& s,V light){
    light=norm(light);
    const V ref=std::abs(light.y)>.99f?V{0,0,1}:V{0,1,0};
    m.right=norm(cross(ref,light));m.up=cross(m.right,light);
    m.projectionDirection=light;
    // Keep the 60 m footprint: prioritize declared view targets, not the
    // entire BVH (which can include distant terrain and background).
    m.span=30.f;
    const float margin=m.span-4.f*m.span/float(m.size);
    std::vector<float> xs,ys;
    for(const V p:s.shadowFocusPoints){
        const float x=dot(p,m.right),y=dot(p,m.up);
        if(std::isfinite(x)&&std::isfinite(y)&&xs.size()<64){xs.push_back(x);ys.push_back(y);}
    }
    if(!xs.empty()){
        auto mx=xs,my=ys;
        std::sort(mx.begin(),mx.end());std::sort(my.begin(),my.end());
        const float medX=(mx[(mx.size()-1)/2]+mx[mx.size()/2])*.5f;
        const float medY=(my[(my.size()-1)/2]+my[my.size()/2])*.5f;
        std::vector<float> cx{medX,dot(m.base,m.right)},cy{medY,dot(m.base,m.up)};
        for(float x:xs){cx.push_back(x-margin);cx.push_back(x+margin);cx.push_back(x);}
        for(float y:ys){cy.push_back(y-margin);cy.push_back(y+margin);cy.push_back(y);}
        int best=-1;double bestDist=std::numeric_limits<double>::infinity();
        float bx=medX,by=medY;
        // One bit per immutable focus point. Same candidates, inclusion
        // predicates and tie-break, with no point loop inside the pair loop.
        const auto masks=[&](const std::vector<float>& candidates,const std::vector<float>& points){
            std::vector<uint64_t> out(candidates.size(),0);
            for(size_t k=0;k<candidates.size();++k)
                for(size_t i=0;i<points.size();++i)
                    if(std::abs(points[i]-candidates[k])<=margin+1e-4f)
                        out[k]|=uint64_t(1)<<i;
            return out;
        };
        const auto xm=masks(cx,xs),ym=masks(cy,ys);
        for(size_t ix=0;ix<cx.size();++ix)for(size_t iy=0;iy<cy.size();++iy){
            const float x=cx[ix],y=cy[iy];
            const int count=int(countBits(xm[ix]&ym[iy]));
            const double dx=double(x)-medX,dy=double(y)-medY,d=dx*dx+dy*dy;
            if(count>best||(count==best&&d<bestDist)){best=count;bestDist=d;bx=x;by=y;}
        }
        m.base=m.base+m.right*(bx-dot(m.base,m.right))+m.up*(by-dot(m.base,m.up));
    }
    // Root bounds affect ray origin distance only, never lateral precision.
    if(s.root>=0&&size_t(s.root)<s.node.size()){
        const Node& n=s.node[size_t(s.root)];
        float hi=-INF;
        for(int k=0;k<8;++k){
            const V p=V{k&1?n.mx.x:n.mn.x,k&2?n.mx.y:n.mn.y,k&4?n.mx.z:n.mn.z}-m.base;
            hi=std::max(hi,dot(p,light));
        }
        if(std::isfinite(hi))m.dist=std::max(1.f,hi+1.f);
    }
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
    if(std::max({a.x,b.x,c.x})<-.5||std::min({a.x,b.x,c.x})>m.size-.5||
       std::max({a.y,b.y,c.y})<-.5||std::min({a.y,b.y,c.y})>m.size-.5)return;
    const double area=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
    const double longest=std::max({edge2(a,b),edge2(b,c),edge2(c,a)});
    if(!std::isfinite(area)||!std::isfinite(longest)||longest<1e-16||
       std::abs(area)<1e-10||area*area>2.25*longest)return;
    const double dx=((b.z-a.z)*(c.y-a.y)-(c.z-a.z)*(b.y-a.y))/area;
    const double dy=((b.x-a.x)*(c.z-a.z)-(c.x-a.x)*(b.z-a.z))/area;
    if(!std::isfinite(dx)||!std::isfinite(dy))return;
    const double nearest=std::min({a.z,b.z,c.z});
    Poly tri;tri.n=3;tri.p[0]=a;tri.p[1]=b;tri.p[2]=c;
    const int ymin=firstCell(std::min({a.y,b.y,c.y}),m.size);
    const int ymax=lastCell(std::max({a.y,b.y,c.y}),m.size);
    for(int y=ymin;y<=ymax;++y){
        const Poly row=clip(clip(tri,1,double(y)-.5,1.),1,double(y)+.5,-1.);
        if(!row.n)continue;
        double lo=row.p[0].x,hi=lo;
        for(int i=1;i<row.n;++i){lo=std::min(lo,row.p[i].x);hi=std::max(hi,row.p[i].x);}
        for(int x=firstCell(lo,m.size);x<=lastCell(hi,m.size);++x){
            float& depth=m.d[size_t(y)*m.size+x];
            // Existing nearer coverage cannot be improved by this triangle.
            if(double(depth)<=nearest)continue;
            const Poly cell=clip(clip(row,0,double(x)-.5,1.),0,double(x)+.5,-1.);
            if(!cell.n)continue;
            double far=a.z+dx*(x-a.x)+dy*(y-a.y);
            for(int i=0;i<cell.n;++i)far=std::max(far,cell.p[i].z);
            if(std::isfinite(far)&&far>=0.&&far<double(std::numeric_limits<float>::max())){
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
    const auto stampObject=[&](const Obj& o){
        if(o.kind!=Kind::Triangle||size_t(o.mat)>=s.mat.size()||s.mat[o.mat].transmissionPercent)return;
        const V b=o.len2>0?o.a+o.center:o.b,c=o.len2>0?o.a+o.core:o.c;
        const P a0=project(o.a),b0=project(b),c0=project(c);
        if(!std::isfinite(a0.x)||!std::isfinite(a0.y)||!std::isfinite(a0.z)||
           !std::isfinite(b0.x)||!std::isfinite(b0.y)||!std::isfinite(b0.z)||
           !std::isfinite(c0.x)||!std::isfinite(c0.y)||!std::isfinite(c0.z))return;
        stamp(m,a0,b0,c0);
    };
    // A conservative world-space projection test at BVH node granularity.
    // The full ray trace remains unchanged; only the additional thin overlay
    // skips nodes that cannot intersect any cell of this map.
    const V absRight{std::abs(m.right.x),std::abs(m.right.y),std::abs(m.right.z)};
    const V absUp{std::abs(m.up.x),std::abs(m.up.y),std::abs(m.up.z)};
    const float guard=m.span+2.f*m.span/float(m.size);
    const auto outside=[&](const Node& n){
        const V c=n.mn*.5f+n.mx*.5f-m.base,e=n.mx*.5f-n.mn*.5f;
        const float x=std::abs(dot(c,m.right)),y=std::abs(dot(c,m.up));
        const float rx=dot(e,absRight),ry=dot(e,absUp);
        return (std::isfinite(x)&&std::isfinite(rx)&&rx>=0.f&&x>guard+rx)||
               (std::isfinite(y)&&std::isfinite(ry)&&ry>=0.f&&y>guard+ry);
    };
    if(s.root>=0&&size_t(s.root)<s.node.size()&&s.order.size()==s.obj.size()){
        std::vector<int32_t> todo;todo.reserve(64);todo.push_back(s.root);
        size_t visits=0;bool valid=true;
        while(!todo.empty()){
            const int32_t id=todo.back();todo.pop_back();
            if(id<0||size_t(id)>=s.node.size()||++visits>s.node.size()){valid=false;break;}
            const Node& n=s.node[size_t(id)];
            if(outside(n))continue;
            if(n.count>0){
                if(n.start<0||size_t(n.start)>s.order.size()||
                   size_t(n.count)>s.order.size()-size_t(n.start)){valid=false;break;}
                for(int32_t i=0;i<n.count;++i){
                    const uint32_t oi=s.order[size_t(n.start)+size_t(i)];
                    if(size_t(oi)>=s.obj.size()){valid=false;break;}
                    stampObject(s.obj[oi]);
                }
                if(!valid)break;
            }else{
                todo.push_back(n.right);todo.push_back(n.left);
            }
        }
        if(valid)return;
    }
    // Legacy/no-BVH fallback; min-depth stamping is idempotent.
    for(const Obj& o:s.obj)stampObject(o);
}
}

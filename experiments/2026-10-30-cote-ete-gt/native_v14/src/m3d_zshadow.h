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
    // Ground-plane affine coordinates: every world-axis-aligned horizontal
    // edge keeps its orientation in the depth grid, independent of solar azimuth.
    // Avoid ill-conditioned shear near the horizon: use orthogonal coordinates.
    if(light.y>=.25f){
        m.right={1.f,-light.x/light.y,0.f};
        m.up={0.f,-light.z/light.y,1.f};
    }
    const V r=cross(light,m.up),u=cross(m.right,light);
    const float dr=dot(m.right,r),du=dot(m.up,u);
    m.dualRight=r/dr;m.dualUp=u/du;
    // The dual basis lies in the plane perpendicular to the ray direction,
    // preserving the existing depth metric even for non-orthogonal coordinates.
    // Keep the 60 m footprint: prioritize declared view targets, not the
    // entire BVH (which can include distant terrain and background).
    m.span=30.f;
    const float marginY=m.span-4.f*m.span/float(m.size);
    std::vector<float> xs,ys;
    for(const V p:s.shadowFocusPoints){
        const float x=dot(p,m.right),y=dot(p,m.up);
        if(std::isfinite(x)&&std::isfinite(y)&&xs.size()<64){xs.push_back(x);ys.push_back(y);}
    }
    if(!xs.empty()){
        auto mx=xs,my=ys;
        std::sort(mx.begin(),mx.end());std::sort(my.begin(),my.end());
        // Bounded rectangular map only for scenes whose declared targets need it.
        if(mx.back()-mx.front()>2.f*marginY)m.width=m.size*2;
        const float marginX=m.span*float(shadowWidth(m))/float(m.size)-4.f*m.span/float(m.size);
        const float medX=(mx[(mx.size()-1)/2]+mx[mx.size()/2])*.5f;
        const float medY=(my[(my.size()-1)/2]+my[my.size()/2])*.5f;
        std::vector<float> cx{medX,dot(m.base,m.right)},cy{medY,dot(m.base,m.up)};
        for(float x:xs){cx.push_back(x-marginX);cx.push_back(x+marginX);cx.push_back(x);}
        for(float y:ys){cy.push_back(y-marginY);cy.push_back(y+marginY);cy.push_back(y);}
        int best=-1;double bestDist=std::numeric_limits<double>::infinity();
        float bx=medX,by=medY;
        // One bit per immutable focus point. Same candidates, inclusion
        // predicates and tie-break, with no point loop inside the pair loop.
        const auto masks=[&](const std::vector<float>& candidates,const std::vector<float>& points,float margin){
            std::vector<uint64_t> out(candidates.size(),0);
            for(size_t k=0;k<candidates.size();++k)
                for(size_t i=0;i<points.size();++i)
                    if(std::abs(points[i]-candidates[k])<=margin+1e-4f)
                        out[k]|=uint64_t(1)<<i;
            return out;
        };
        const auto xm=masks(cx,xs,marginX),ym=masks(cy,ys,marginY);
        for(size_t ix=0;ix<cx.size();++ix)for(size_t iy=0;iy<cy.size();++iy){
            const float x=cx[ix],y=cy[iy];
            const int count=int(countBits(xm[ix]&ym[iy]));
            const double dx=double(x)-medX,dy=double(y)-medY,d=dx*dx+dy*dy;
            if(count>best||(count==best&&d<bestDist)){best=count;bestDist=d;bx=x;by=y;}
        }
        m.base=m.base+m.dualRight*(bx-dot(m.base,m.right))+m.dualUp*(by-dot(m.base,m.up));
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

} // namespace m3d::zshadow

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
    if(light.y>=.12f){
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
    const float marginY=m.span-8.f*m.span/float(m.size);
    std::vector<float> xs,ys;
    // Prioritize endpoints of the three longest thin horizontal source
    // boxes, irrespective of object ID. Avoid a camera-target majority
    // selecting a rectangle which clips a continuous architectural shadow.
    struct Thin {float length=0.f;V a{},b{};};
    std::array<Thin,3> thin{};
    for(const auto& box:s.sourceBoxes){
        const V ext=box.mx-box.mn,center=box.mn*.5f+box.mx*.5f;
        const bool alongX=ext.x>=ext.z;
        const float len=alongX?ext.x:ext.z,w=alongX?ext.z:ext.x;
        if(!std::isfinite(len)||len<10.f||w<=0.f||w>.15f||ext.y<=0.f||ext.y>.15f)continue;
        V e=alongX?V{len*.5f,0,0}:V{0,0,len*.5f};
        if(!std::isfinite(center.x)||!std::isfinite(center.y)||!std::isfinite(center.z))continue;
        Thin candidate{len,center-e,center+e};
        for(auto& slot:thin)if(candidate.length>slot.length)std::swap(candidate,slot);
    }
    const size_t reserved=2*size_t(std::count_if(thin.begin(),thin.end(),[](const Thin& t){return t.length>0.f;}));
    const auto append=[&](V p){
        const float x=dot(p,m.right),y=dot(p,m.up);
        if(!std::isfinite(x)||!std::isfinite(y)||xs.size()>=64)return false;
        xs.push_back(x);ys.push_back(y);return true;
    };
    for(const V p:s.shadowFocusPoints){
        if(xs.size()>=64-reserved)break;
        append(p);
    }
    uint64_t priorityMask=0;
    for(const Thin& t:thin)if(t.length>0.f){
        for(V p:{t.a,t.b}){
            const size_t i=xs.size();
            if(append(p))priorityMask|=uint64_t(1)<<i;
        }
    }
    if(!xs.empty()){
        auto mx=xs,my=ys;
        std::sort(mx.begin(),mx.end());std::sort(my.begin(),my.end());
        // Bounded rectangular map only for scenes whose declared targets need it.
        if(mx.back()-mx.front()>2.f*marginY)m.width=m.size*2;
        const float marginX=m.span*float(shadowWidth(m))/float(m.size)-8.f*m.span/float(m.size);
        const float medX=(mx[(mx.size()-1)/2]+mx[mx.size()/2])*.5f;
        const float medY=(my[(my.size()-1)/2]+my[my.size()/2])*.5f;
        std::vector<float> cx{medX,dot(m.base,m.right)},cy{medY,dot(m.base,m.up)};
        for(float x:xs){cx.push_back(x-marginX);cx.push_back(x+marginX);cx.push_back(x);}
        for(float y:ys){cy.push_back(y-marginY);cy.push_back(y+marginY);cy.push_back(y);}
        int best=-1,bestPriority=-1;double bestDist=std::numeric_limits<double>::infinity();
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
            const uint64_t covered=xm[ix]&ym[iy];
            const int count=int(countBits(covered)),priority=int(countBits(covered&priorityMask));
            const double dx=double(x)-medX,dy=double(y)-medY,d=dx*dx+dy*dy;
            if(priority>bestPriority||(priority==bestPriority&&(count>best||(count==best&&d<bestDist)))){
                bestPriority=priority;best=count;bestDist=d;bx=x;by=y;
            }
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

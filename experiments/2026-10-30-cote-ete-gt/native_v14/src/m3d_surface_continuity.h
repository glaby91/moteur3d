#pragma once
// Shared source conventions, independent of D3D11/Vulkan device objects.
#include "m3d_engine.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <numeric>
#include <utility>
#include <vector>
namespace m3d::surface_continuity {
inline constexpr uint32_t lumaVertexStride=36;
inline constexpr uint32_t lumaLightingStride=40; // float4 center + 3 uint2 visibility masks
inline V linearLightColor(V rgb){
    auto linear=[](float v){v=clampf(v/255.f,0.f,1.f);return v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);};
    return {linear(rgb.x),linear(rgb.y),linear(rgb.z)};
}
template<class Append> void forEachLumaLight(const Scene& scene,Append append){
    for(const Light& l:pointLights)append(l,1.f);
    for(const Light& l:scene.lights)if(l.exterior)append(l,lampFactor);
    for(const Light& l:scene.lights)if(!l.exterior)append(l,.42f+.58f*(1.f-daylight));
}
// Group only connected, same-material, same-facing coplanar triangles.
// A shared edge is exact in authored world coordinates; never weld nearby panes.
class TransparentSort {
    struct Plane{V n,p;uint32_t material=0;bool valid=false;};
    struct Group{V center{};size_t first=0;std::vector<size_t> members;double depth=0;};
    std::vector<Group> groups_;
    std::vector<size_t> groupOrder_,order_;
    static V pos(const float* p){return {p[0],p[1],p[2]};}
    static std::array<float,3> key(V p){return {p.x,p.y,p.z};}
    static bool compatible(const Plane& a,const Plane& b){
        return a.valid&&b.valid&&a.material==b.material&&dot(a.n,b.n)>.999999f&&
            std::abs(dot(a.n,b.p-a.p))<1e-4f&&std::abs(dot(b.n,a.p-b.p))<1e-4f;
    }
public:
    template<class Triangle> void build(const std::vector<Triangle>& triangles){
        groups_.clear();groupOrder_.clear();order_.clear();
        const size_t count=triangles.size();std::vector<size_t> parent(count),groupOf(count,count);
        std::iota(parent.begin(),parent.end(),size_t(0));
        std::vector<Plane> planes(count);
        auto root=[&](size_t i){while(parent[i]!=i){parent[i]=parent[parent[i]];i=parent[i];}return i;};
        using Edge=std::array<float,6>;
        std::map<Edge,std::vector<size_t>> edges;
        for(size_t i=0;i<count;++i){
            const auto& t=triangles[i];V a=pos(t.v[0].p),b=pos(t.v[1].p),c=pos(t.v[2].p);
            V n=cross(b-a,c-a);float len=length(n);
            planes[i]={len>1e-10f?n/len:V{},a,t.v[0].material,std::isfinite(len)&&len>1e-10f};
            if(!planes[i].valid)continue;
            V v[]={a,b,c};
            for(int e=0;e<3;++e){
                auto x=key(v[e]),y=key(v[(e+1)%3]);if(y<x)std::swap(x,y);
                Edge edge{x[0],x[1],x[2],y[0],y[1],y[2]};auto& prior=edges[edge];
                for(size_t j:prior){size_t ri=root(i),rj=root(j);if(ri!=rj&&compatible(planes[ri],planes[rj]))parent[std::max(ri,rj)]=std::min(ri,rj);}
                prior.push_back(i);
            }
        }
        for(size_t i=0;i<count;++i){size_t r=root(i);if(groupOf[r]==count){groupOf[r]=groups_.size();Group g;g.first=i;groups_.push_back(std::move(g));}
            auto& g=groups_[groupOf[r]];g.members.push_back(i);g.center=g.center+triangles[i].center;}
        for(auto& g:groups_)g.center=g.center/float(g.members.size());
        groupOrder_.resize(groups_.size());std::iota(groupOrder_.begin(),groupOrder_.end(),size_t(0));order_.reserve(count);
    }
    const std::vector<size_t>& sort(V forward){
        for(auto& g:groups_)g.depth=double(g.center.x)*forward.x+double(g.center.y)*forward.y+double(g.center.z)*forward.z;
        std::sort(groupOrder_.begin(),groupOrder_.end(),[&](size_t a,size_t b){
            const auto& x=groups_[a];const auto& y=groups_[b];return x.depth!=y.depth?x.depth>y.depth:x.first<y.first;});
        order_.clear();for(size_t g:groupOrder_)order_.insert(order_.end(),groups_[g].members.begin(),groups_[g].members.end());return order_;
    }
};
}

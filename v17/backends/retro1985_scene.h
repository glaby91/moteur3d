#pragma once
// 1985-specific scene derived from the immutable master. A face is either
// an original triangle, an exact planar quad, or a distant textured card.
#include "../moteur3d_v17_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>
namespace cse::v17render::retro1985::scene25d {
using m3d::V;
struct Face {std::uint32_t first;bool quad;};
struct Card {std::vector<std::uint32_t> pixels;unsigned side=0;bool usable=false;};
struct Group {
    V lo{},hi{};
    std::size_t first=0,count=0,sourceFirst=0,sourceCount=0;
    bool cardEligible=false;
    std::array<Card,4> cards;
};
struct Prepared {
    std::weak_ptr<scenecompat::Runtime> owner;
    std::uint64_t revision=0;
    std::vector<Face> faces;
    std::vector<Group> groups;
    std::size_t quads=0,cardGroups=0,cachedCardBytes=0;
    bool valid=false;
};
inline bool equal(V a,V b,float e=1.e-5f){
    return std::abs(a.x-b.x)<=e&&std::abs(a.y-b.y)<=e&&std::abs(a.z-b.z)<=e;
}
inline bool equalUV(V a,V b,float e=1.e-5f){
    // WARP stores edge dot products in uv*.z, not texture coordinates.
    return std::abs(a.x-b.x)<=e&&std::abs(a.y-b.y)<=e;
}
inline bool mergePair(const m3d::Obj& a,const m3d::Obj& b){
    // Exact canonical parallelogram with a single affine texture mapping.
    // Never bridge openings or incompatible texture coordinates.
    return a.kind==m3d::Kind::Triangle&&b.kind==m3d::Kind::Triangle&&a.mat==b.mat&&
        equal(a.a,b.a)&&equal(a.c,b.b)&&equalUV(a.uv0,b.uv0)&&equalUV(a.uv2,b.uv1)&&
        equal(a.a+(a.c-a.b),b.c)&&equalUV(a.uv0+(a.uv2-a.uv1),b.uv2)&&
        m3d::length(m3d::cross(a.b-a.a,a.c-a.a))>1.e-9f;
}
inline Prepared build(const Request& req){
    Prepared out;out.owner=req.scene;out.revision=req.scene->renderScene.gpuCacheRevision;
    const auto& scene=req.scene->renderScene;
    const auto& objects=req.scene->objects;
    if(scene.obj.size()>std::numeric_limits<std::uint32_t>::max())return out;
    // The bridge emits contiguous object ranges in insertion order. Reject
    // invalid metadata instead of silently losing geometry.
    std::size_t cursor=0;
    for(const auto& object:objects){
        if(object.firstTriangle<0||object.triangleCount<0)return out;
        const auto first=std::size_t(object.firstTriangle),count=std::size_t(object.triangleCount);
        if(first!=cursor||first>scene.obj.size()||count>scene.obj.size()-first)return out;
        cursor+=count;
    }
    if(cursor!=scene.obj.size()||objects.isEmpty())return out;
    out.groups.reserve(std::size_t(objects.size()));
    for(const auto& object:objects){
        if(req.serial->load(std::memory_order_relaxed)!=req.generation)return Prepared{};
        const auto begin=std::size_t(object.firstTriangle),end=begin+std::size_t(object.triangleCount);
        if(begin==end)continue;
        Group g;g.first=out.faces.size();g.sourceFirst=begin;g.sourceCount=end-begin;
        g.lo=scene.obj[begin].mn;g.hi=scene.obj[begin].mx;
        bool opaque=true;
        for(std::size_t i=begin;i<end;++i){
            const auto& o=scene.obj[i];
            g.lo={std::min(g.lo.x,o.mn.x),std::min(g.lo.y,o.mn.y),std::min(g.lo.z,o.mn.z)};
            g.hi={std::max(g.hi.x,o.mx.x),std::max(g.hi.y,o.mx.y),std::max(g.hi.z,o.mx.z)};
            opaque=opaque&&o.kind==m3d::Kind::Triangle&&o.mat<scene.mat.size()&&scene.mat[o.mat].transmissionPercent<50;
        }
        for(std::size_t i=begin;i<end;){
            const bool quad=i+1<end&&mergePair(scene.obj[i],scene.obj[i+1]);
            out.faces.push_back({std::uint32_t(i),quad});
            if(quad)++out.quads;
            i+=quad?2u:1u;
        }
        g.count=out.faces.size()-g.first;
        const auto extent=g.hi-g.lo;
        // Only complex, opaque, spatially nondegenerate objects. Buildings
        // made of authored boxes remain real planes, never solid proxies.
        const QString label=(object.parent+"/"+object.id).toLower();
        const bool structure=label.contains("escalier")||label.contains("fresque")||
            label.contains("mosaique")||label.contains(QStringLiteral("mosaïque"))||
            label.contains("garde-corps")||label.contains("seuil")||
            label.contains("fond du bassin")||label.contains("verriere")||
            label.contains(QStringLiteral("verrière"));
        const bool organic=label.contains("vegetation")||label.contains(QStringLiteral("végétation"))||
            label.contains("arbres")||label.contains("feuillage")||label.contains("fleurs")||
            label.contains("nature")||label.contains("massif");
        g.cardEligible=!structure&&opaque&&(organic?g.sourceCount>=24:
            (g.sourceCount>=128&&g.count*3>g.sourceCount*2))&&
            extent.y>1.e-4f&&std::min(extent.x,extent.z)>1.e-4f;
        if(g.cardEligible)++out.cardGroups;
        out.groups.push_back(std::move(g));
    }
    out.valid=true;return out;
}
inline Prepared& acquire(const Request& req){
    static thread_local Prepared prepared;
    if(!prepared.valid||prepared.owner.lock()!=req.scene||
       prepared.revision!=req.scene->renderScene.gpuCacheRevision||
       req.scene->renderScene.gpuCacheIdentity==0)
        prepared=build(req);
    return prepared;
}
struct View {V r,f;};
inline View view(unsigned n){
    switch(n&3u){case 0:return {{1,0,0},{0,0,1}};
        case 1:return {{0,0,-1},{1,0,0}};
        case 2:return {{-1,0,0},{0,0,-1}};
        default:return {{0,0,1},{-1,0,0}};}
}
inline unsigned direction(V from){
    return std::abs(from.x)>std::abs(from.z)?(from.x>0?1u:3u):(from.z>0?0u:2u);
}
constexpr unsigned cardSide=64;
inline unsigned cardResolution(float projected){
    if(projected<=16.f)return 16u;
    if(projected<=32.f)return 32u;
    if(projected<=64.f)return 64u;
    return 128u;
}
inline const m3d::ColorLevel* albedoLevel(const m3d::Material& mat,unsigned side){
    const m3d::ColorLevel* tex=nullptr;
    for(const auto& l:mat.colorMip){
        if(l.size&&l.p.size()==std::size_t(l.size)*l.size){tex=&l;if(l.size<=side*2u)break;}
    }
    return tex;
}
inline std::uint32_t albedo(const m3d::ColorLevel* tex,float u,float v){
    if(!tex||!std::isfinite(u)||!std::isfinite(v))return 0xff888888u;
    u-=std::floor(u);v-=std::floor(v);
    const auto x=std::min(tex->size-1,std::uint32_t(u*tex->size));
    const auto y=std::min(tex->size-1,std::uint32_t(v*tex->size));
    return 0xff000000u|tex->p[std::size_t(y)*tex->size+x];
}
// Orthographic bake: capture the real silhouette and source texture, using
// a tiny depth buffer. Transparent pixels remain zero; no cubes or fake hulls.
inline const Card& bake(Group& g,const m3d::Scene& scene,unsigned dir,unsigned requested=cardSide){
    const unsigned side=cardResolution(float(requested));
    Card& card=g.cards[dir&3u];if(!card.pixels.empty()&&card.side>=side)return card;
    card.side=side;card.usable=false;
    const auto basis=view(dir);
    const auto center=(g.lo+g.hi)*.5f,half=(g.hi-g.lo)*.5f;
    const float rx=std::abs(basis.r.x)*half.x+std::abs(basis.r.z)*half.z;
    card.pixels.assign(side*side,0);
    static thread_local std::vector<float> depth;
    depth.assign(side*side,-std::numeric_limits<float>::infinity());
    struct P{float x,y,z,u,v;};
    const auto project=[&](V p,V uv){
        const auto d=p-center;
        return P{(m3d::dot(d,basis.r)/rx*.5f+.5f)*side,
                 (.5f-d.y/(2.f*half.y))*side,m3d::dot(d,basis.f),uv.x,uv.y};
    };
    for(std::size_t i=g.sourceFirst;i<g.sourceFirst+g.sourceCount;++i){
        const auto& o=scene.obj[i];
        if(o.kind!=m3d::Kind::Triangle||o.mat>=scene.mat.size())continue;
        const auto a=project(o.a,o.uv0),b=project(o.b,o.uv1),c=project(o.c,o.uv2);
        const float det=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
        if(!std::isfinite(det)||std::abs(det)<1.e-8f)continue;
        const int x0=int(std::floor(std::clamp(std::min({a.x,b.x,c.x}),0.f,float(side))));
        const int x1=int(std::ceil(std::clamp(std::max({a.x,b.x,c.x}),0.f,float(side))));
        const int y0=int(std::floor(std::clamp(std::min({a.y,b.y,c.y}),0.f,float(side))));
        const int y1=int(std::ceil(std::clamp(std::max({a.y,b.y,c.y}),0.f,float(side))));
        const float inv=1.f/det;
        const auto* texture=albedoLevel(scene.mat[o.mat],side);
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){
            const float dx=x+.5f-a.x,dy=y+.5f-a.y;
            const float wb=(dx*(c.y-a.y)-dy*(c.x-a.x))*inv;
            const float wc=((b.x-a.x)*dy-(b.y-a.y)*dx)*inv;
            if(wb<0||wc<0||wb+wc>1)continue;
            const float z=a.z+wb*(b.z-a.z)+wc*(c.z-a.z);
            const auto pos=std::size_t(y)*side+x;
            if(z>depth[pos]){
                depth[pos]=z;
                card.pixels[pos]=albedo(texture,a.u+wb*(b.u-a.u)+wc*(c.u-a.u),a.v+wb*(b.v-a.v)+wc*(c.v-a.v));
            }
        }
    }
    card.usable=std::any_of(card.pixels.begin(),card.pixels.end(),[](auto p){return p!=0;});
    return card;
}
}

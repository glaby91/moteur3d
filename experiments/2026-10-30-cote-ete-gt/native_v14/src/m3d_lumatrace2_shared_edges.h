#pragma once
// Exact topology only, no geometry welding or modification of the BVH.
#include "m3d_lumatrace2_policy.h"
#include "m3d_lumatrace_adaptive.h"
#include <cstring>
#include <numeric>
#include <vector>
namespace m3d::lumatrace2 {
constexpr uint32_t missingSlot=0xffffffffu;
inline V cornerPosition(const Obj& o,unsigned k){return k==0?o.a:k==1?o.b:o.c;}
inline V cornerNormal(const Obj& o,unsigned k){return k==0?o.n0:k==1?o.n1:o.n2;}
inline bool equalV(V a,V b){return a.x==b.x&&a.y==b.y&&a.z==b.z;}
inline bool lessV(V a,V b){return a.x!=b.x?a.x<b.x:a.y!=b.y?a.y<b.y:a.z<b.z;}
inline uint32_t floatKey(float x){uint32_t b=0;if(x!=0.f)std::memcpy(&b,&x,sizeof(b));return b;}
inline uint64_t edgeHash(V a,V b){
    if(lessV(b,a))std::swap(a,b);
    uint64_t h=14695981039346656037ull;
    for(float x:{a.x,a.y,a.z,b.x,b.y,b.z}){h^=floatKey(x);h*=1099511628211ull;}
    return h;
}
inline bool compatibleEdge(const Obj& a,unsigned i,const Obj& b,unsigned j){
    const unsigned i1=(i+1)%3,j1=(j+1)%3;
    if(a.mat!=b.mat||!equalV(cornerPosition(a,i),cornerPosition(b,j1))||
       !equalV(cornerPosition(a,i1),cornerPosition(b,j)))return false;
    const V na=cornerNormal(a,i),nb=cornerNormal(a,i1);
    if(!finitePosition(na)||!finitePosition(nb)||length(na)<1.e-8f||length(nb)<1.e-8f||
       !equalV(na,cornerNormal(b,j1))||!equalV(nb,cornerNormal(b,j)))return false;
    const V fa=cross(a.b-a.a,a.c-a.a),fb=cross(b.b-b.a,b.c-b.a);
    const float la=length(fa),lb=length(fb);
    if(!std::isfinite(la)||!std::isfinite(lb)||la<=1.e-10f||lb<=1.e-10f)return false;
    const V pa=fa/la,pb=fb/lb;
    return dot(pa,pb)>.999999f&&std::abs(dot(pa,b.a-a.a))<1.e-5f&&std::abs(dot(pb,a.a-b.a))<1.e-5f;
}
inline uint32_t rootSlot(std::vector<uint32_t>& parents,uint32_t i){
    while(parents[i]!=i){parents[i]=parents[parents[i]];i=parents[i];}return i;
}
inline void uniteSlots(std::vector<uint32_t>& parents,uint32_t i,uint32_t j){
    i=rootSlot(parents,i);j=rootSlot(parents,j);if(i!=j)parents[std::max(i,j)]=std::min(i,j);
}
inline uint32_t originalSlot(const Candidate& c,unsigned k){
    return c.offset+pop(c.stored&((1u<<k)-1u));
}
// Pair only exact shared-edge, flat-normal rectangles. Ambiguous pairs stay
// on LT2.003. Candidate links are transient; packed raster slot is 24-bit.
constexpr uint32_t quadFlag=0x80000000u,quadSlotMask=0x00ffffffu;
constexpr uint32_t ambiguousQuad=0xfffffffeu;
static_assert(uint64_t(maxTriangles)*3u<=uint64_t(quadSlotMask)+1u);
inline bool rectangularPair(const Obj& a,unsigned i,const Obj& b,unsigned j){
    const V A=cornerPosition(a,(i+2)%3),B=cornerPosition(a,i),C=cornerPosition(a,(i+1)%3);
    const V D=cornerPosition(b,(j+2)%3),n=cornerNormal(a,i);
    for(unsigned k=0;k<3;++k)
        if(!equalV(cornerNormal(a,k),n)||!equalV(cornerNormal(b,k),n))return false;
    const V u=B-A,v=C-A,delta=(D-B)-(C-A);
    const float lu=length(u),lv=length(v),scale=std::max(lu,lv);
    if(!std::isfinite(scale)||lu<=1.e-4f||lv<=1.e-4f)return false;
    return length(delta)<=scale*1.e-4f&&std::abs(dot(u,v))<=1.e-4f*lu*lv;
}
inline void recordQuad(std::vector<uint32_t>& links,uint32_t a,uint32_t b,unsigned oa,unsigned ob){
    const uint32_t packed=b|(oa<<22u)|(ob<<24u);
    links[a]=links[a]==missingSlot?packed:ambiguousQuad;
}
struct SharedEdge {uint64_t hash;uint32_t local;uint8_t corner;};
// Keep each shared sample inside one conservative adaptive-light group.
// All opaque edges in that group count for the two-face manifold check,
// even when a face has opted out of LT2. No cross-group or partial-policy joins.
inline void joinSharedEdges(const Scene& scene,const LumaTraceCpuScene& cpu,
                            const std::vector<uint32_t>& map,const std::vector<Candidate>& candidates,
                            std::vector<uint32_t>& parents,std::vector<uint32_t>& quadLinks,bool useQuad=true){
    std::vector<const Obj*> group;group.reserve(lumatrace_adaptive::groupSize);
    std::vector<SharedEdge> edges;edges.reserve(lumatrace_adaptive::groupSize*3u);
    uint32_t first=0;
    auto process=[&](){
        bool eligible=false;
        for(uint32_t i=0;i<group.size();++i){const uint32_t m=map[first+i];if(m&&candidates[m-1].stored==7u){eligible=true;break;}}
        if(!eligible)return;
        edges.clear();
        for(uint32_t i=0;i<group.size();++i){
            const Obj& o=*group[i];
            if(o.kind!=Kind::Triangle||!finitePosition(o.a)||!finitePosition(o.b)||!finitePosition(o.c))continue;
            for(unsigned k=0;k<3;++k){
                const V a=cornerPosition(o,k),b=cornerPosition(o,(k+1)%3);
                if(!equalV(a,b))edges.push_back({edgeHash(a,b),i,uint8_t(k)});
            }
        }
        std::sort(edges.begin(),edges.end(),[](const SharedEdge& a,const SharedEdge& b){return a.hash<b.hash;});
        for(size_t i=0;i<edges.size();){
            size_t j=i+1;while(j<edges.size()&&edges[j].hash==edges[i].hash)++j;
            if(j-i==2){
                const auto& a=edges[i];const auto& b=edges[i+1];
                const uint32_t ma=map[first+a.local],mb=map[first+b.local];
                if(a.local!=b.local&&ma&&mb&&candidates[ma-1].stored==7u&&candidates[mb-1].stored==7u&&
                   compatibleEdge(*group[a.local],a.corner,*group[b.local],b.corner)){
                    uniteSlots(parents,originalSlot(candidates[ma-1],a.corner),originalSlot(candidates[mb-1],(b.corner+1)%3));
                    uniteSlots(parents,originalSlot(candidates[ma-1],(a.corner+1)%3),originalSlot(candidates[mb-1],b.corner));
                    if(useQuad&&rectangularPair(*group[a.local],a.corner,*group[b.local],b.corner)){
                        recordQuad(quadLinks,ma-1,mb-1,(a.corner+2)%3,(b.corner+2)%3);
                        recordQuad(quadLinks,mb-1,ma-1,(b.corner+2)%3,(a.corner+2)%3);
                    }
                }
            }
            i=j;
        }
    };
    for(size_t i=0;i<scene.obj.size();++i){
        const uint32_t id=cpu.objectToTriangle[i];if(id==missingSlot)continue;
        if(!group.empty()&&id-first>=lumatrace_adaptive::groupSize){process();group.clear();}
        if(group.empty())first=id;
        group.push_back(&scene.obj[i]);
    }
    if(!group.empty())process();
}
// Exact cross-group topology; all opaque edges participate in manifold
// classification, including authored opt-outs. The optional global pass is
// bounded by the caller; the legacy group-local pass remains a low-memory fallback.
struct GlobalEdge {uint64_t hash;size_t objectIndex;uint8_t corner;};
inline void joinGlobalSharedEdges(const Scene& scene,const LumaTraceCpuScene& cpu,
                                 const std::vector<uint32_t>& map,const std::vector<Candidate>& candidates,
                                 std::vector<uint32_t>& parents,std::vector<uint32_t>& quadLinks,bool useQuad=true){
    std::vector<GlobalEdge> edges;
    edges.reserve(size_t(cpu.triangleCount)*3u);
    for(size_t i=0;i<scene.obj.size();++i){
        if(cpu.objectToTriangle[i]==missingSlot)continue;
        const Obj& o=scene.obj[i];
        if(o.kind!=Kind::Triangle||!finitePosition(o.a)||!finitePosition(o.b)||!finitePosition(o.c))continue;
        for(unsigned k=0;k<3;++k){
            const V a=cornerPosition(o,k),b=cornerPosition(o,(k+1)%3);
            if(!equalV(a,b))edges.push_back({edgeHash(a,b),i,uint8_t(k)});
        }
    }
    std::sort(edges.begin(),edges.end(),[](const GlobalEdge& a,const GlobalEdge& b){
        if(a.hash!=b.hash)return a.hash<b.hash;
        if(a.objectIndex!=b.objectIndex)return a.objectIndex<b.objectIndex;
        return a.corner<b.corner;
    });
    for(size_t i=0;i<edges.size();){
        size_t j=i+1;
        while(j<edges.size()&&edges[j].hash==edges[i].hash)++j;
        // Hash collisions, duplicated geometry and nonmanifold edges are
        // deliberately conservative: never join an ambiguous bucket.
        if(j-i==2){
            const auto& a=edges[i];const auto& b=edges[i+1];
            const uint32_t ma=map[cpu.objectToTriangle[a.objectIndex]],mb=map[cpu.objectToTriangle[b.objectIndex]];
            const Obj& oa=scene.obj[a.objectIndex];const Obj& ob=scene.obj[b.objectIndex];
            if(a.objectIndex!=b.objectIndex&&ma&&mb&&candidates[ma-1].stored==7u&&candidates[mb-1].stored==7u&&
               compatibleEdge(oa,a.corner,ob,b.corner)){
                uniteSlots(parents,originalSlot(candidates[ma-1],a.corner),originalSlot(candidates[mb-1],(b.corner+1)%3));
                uniteSlots(parents,originalSlot(candidates[ma-1],(a.corner+1)%3),originalSlot(candidates[mb-1],b.corner));
                if(useQuad&&rectangularPair(oa,a.corner,ob,b.corner)){
                    recordQuad(quadLinks,ma-1,mb-1,(a.corner+2)%3,(b.corner+2)%3);
                    recordQuad(quadLinks,mb-1,ma-1,(b.corner+2)%3,(a.corner+2)%3);
                }
            }
        }
        i=j;
    }
}
} // namespace m3d::lumatrace2

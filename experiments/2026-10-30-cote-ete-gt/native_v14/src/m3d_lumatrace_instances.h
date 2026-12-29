#pragma once

// CPU construction for the optional two-level LumaTrace ray traversal.
// The world stream remains available to raster shading, shadows and Z-Escargot.
#include "m3d_lumatrace_cpu.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <functional>
#include <unordered_map>
#include <vector>

namespace m3d::lt_instances {

using RayNode = LumaTraceBvh4Node;
struct StaticPrimitive { uint32_t id,slot; };
struct Triangle { V a,b,c; uint32_t id; };
struct Instance {
    float inverse[3][4]{};
    uint32_t primitiveBase=0,root=0;
    float determinant=0;
    uint32_t padding=0;
};
static_assert(sizeof(StaticPrimitive)==8 && sizeof(Triangle)==40 &&
              sizeof(Instance)==64 && sizeof(RayNode)==56,"LT instance GPU layout");

struct Bounds {
    static constexpr float inf=std::numeric_limits<float>::infinity();
    V lo{inf,inf,inf},hi{-inf,-inf,-inf};
    bool valid() const noexcept {
        return std::isfinite(lo.x)&&std::isfinite(lo.y)&&std::isfinite(lo.z)&&
               std::isfinite(hi.x)&&std::isfinite(hi.y)&&std::isfinite(hi.z)&&
               lo.x<=hi.x&&lo.y<=hi.y&&lo.z<=hi.z;
    }
    void add(V p) noexcept {
        lo={std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};
        hi={std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
    }
    void add(const Bounds& b) noexcept {if(b.valid()){add(b.lo);add(b.hi);}}
    Bounds padded() const noexcept {
        if(!valid())return *this;
        const float m=std::max({1.f,std::abs(lo.x),std::abs(lo.y),std::abs(lo.z),
                                std::abs(hi.x),std::abs(hi.y),std::abs(hi.z)});
        const V e{m*2.e-6f,m*2.e-6f,m*2.e-6f};
        return {lo-e,hi+e};
    }
    float center(unsigned axis) const noexcept {
        return axis==0?(lo.x+hi.x)*.5f:axis==1?(lo.y+hi.y)*.5f:(lo.z+hi.z)*.5f;
    }
};
inline Bounds nodeBounds(const RayNode& n) noexcept {
    return {{n.minX,n.minY,n.minZ},{n.maxX,n.maxY,n.maxZ}};
}
inline void setBounds(RayNode& n,const Bounds& b) noexcept {
    n.minX=b.lo.x;n.minY=b.lo.y;n.minZ=b.lo.z;
    n.maxX=b.hi.x;n.maxY=b.hi.y;n.maxZ=b.hi.z;
}
inline Bounds triangleBounds(const Obj& t) noexcept {
    Bounds b;b.add(t.a);b.add(t.b);b.add(t.c);return b.padded();
}
inline unsigned longestAxis(const Bounds& b) noexcept {
    const V d=b.hi-b.lo;
    return d.x>=d.y&&d.x>=d.z?0u:d.y>=d.z?1u:2u;
}

// Invert the affine prototype-to-world transform. Directions are not
// normalized in the shader, so the ray parameter stays in world units.
inline bool inverse(const InstanceTransform& t,Instance& out) noexcept {
    const auto& m=t.world;
    const double a=m[0][0],b=m[0][1],c=m[0][2],d=m[1][0],e=m[1][1],f=m[1][2],
                 g=m[2][0],h=m[2][1],i=m[2][2];
    const double det=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
    const double scale=std::max({std::abs(a),std::abs(b),std::abs(c),std::abs(d),
                                 std::abs(e),std::abs(f),std::abs(g),std::abs(h),std::abs(i)});
    if(!std::isfinite(det)||!std::isfinite(scale)||scale<=0||
       std::abs(det)<=1.e-10*scale*scale*scale)return false;
    const double inv[3][3]={{(e*i-f*h)/det,(c*h-b*i)/det,(b*f-c*e)/det},
                            {(f*g-d*i)/det,(a*i-c*g)/det,(c*d-a*f)/det},
                            {(d*h-e*g)/det,(b*g-a*h)/det,(a*e-b*d)/det}};
    for(unsigned r=0;r<3;++r) {
        double translation=0;
        for(unsigned k=0;k<3;++k) {
            out.inverse[r][k]=float(inv[r][k]);
            translation-=inv[r][k]*m[k][3];
        }
        out.inverse[r][3]=float(translation);
        for(float v:out.inverse[r])if(!std::isfinite(v))return false;
    }
    out.determinant=float(std::abs(det));
    return std::isfinite(out.determinant)&&out.determinant>0;
}

struct Slot { size_t batch=0,index=0; Bounds bounds; };
struct Acceleration {
    std::vector<RayNode> staticNodes,tlas,blas;
    std::vector<StaticPrimitive> staticOrder;
    std::vector<Triangle> triangles;
    std::vector<Instance> instances;
    std::vector<Slot> slots;
    std::vector<uint32_t> parents,leafForSlot,nodeVisits;
    uint32_t visitEpoch=0;
    std::unordered_map<uint32_t,uint32_t> slotByFirst;
    uint64_t identity=0,layoutRevision=0,geometryRevision=0;
    size_t batchCount=0;

    void clear() { *this=Acceleration{}; }

    bool build(const Scene& scene,const LumaTraceCpuScene& cpu,const LumaTraceBvh4& world) {
        clear();
        constexpr uint32_t invalid=0xffffffffu;
        if(!cpu.triangleCount||cpu.objectToTriangle.size()!=scene.obj.size()||
           cpu.primitiveOrder.size()!=scene.order.size()||world.nodes.empty())return false;
        std::vector<uint8_t> instanced(cpu.triangleCount,0);
        std::vector<Instance> candidates;
        std::vector<Slot> candidateSlots;
        for(size_t bi=0;bi<scene.sourceMeshBatches.size();++bi) {
            const auto& batch=scene.sourceMeshBatches[bi];
            if(batch.prototype.empty()||batch.instances.empty())continue;
            bool valid=batch.prototype.size()<=cpu.triangleCount;
            for(const auto& src:batch.instances) {
                if(!valid||src.triangleCount!=batch.prototype.size()||
                   uint64_t(src.firstTriangle)+src.triangleCount>scene.obj.size()||
                   !Bounds{src.mn,src.mx}.valid()) {valid=false;break;}
                const uint32_t base=cpu.objectToTriangle[src.firstTriangle];
                Instance test{};
                if(base==invalid||uint64_t(base)+src.triangleCount>cpu.triangleCount||
                   !inverse(src.transform,test)){valid=false;break;}
                for(uint32_t j=0;j<src.triangleCount;++j) {
                    const auto k=src.firstTriangle+j;
                    if(cpu.objectToTriangle[k]!=base+j||instanced[base+j]||
                       scene.obj[k].kind!=Kind::Triangle||scene.obj[k].mat!=batch.prototype[j].mat) {
                        valid=false;break;
                    }
                }
                if(!valid)break;
            }
            if(!valid)continue;
            if(blas.size()>=invalid||triangles.size()+batch.prototype.size()>=invalid)return false;
            const uint32_t root=uint32_t(blas.size());
            std::vector<uint32_t> order(batch.prototype.size());
            for(uint32_t j=0;j<order.size();++j)order[j]=j;
            auto emit=[&](auto&& self,size_t begin,size_t end,unsigned depth)->uint32_t {
                if(depth>=56||blas.size()>=invalid)return invalid;
                const uint32_t dst=uint32_t(blas.size());blas.emplace_back();
                Bounds bounds,centers;
                for(size_t j=begin;j<end;++j) {
                    const Bounds b=triangleBounds(batch.prototype[order[j]]);
                    if(!b.valid())return invalid;
                    bounds.add(b);centers.add(V{b.center(0),b.center(1),b.center(2)});
                }
                RayNode n{};setBounds(n,bounds);
                if(end-begin<=4) {
                    n.firstPrimitive=uint32_t(triangles.size());
                    n.primitiveCount=uint32_t(end-begin);
                    for(size_t j=begin;j<end;++j) {
                        const uint32_t id=order[j];const Obj& t=batch.prototype[id];
                        triangles.push_back({t.a,t.b,t.c,id});
                    }
                } else {
                    const unsigned axis=longestAxis(centers);const size_t mid=begin+(end-begin)/2;
                    std::nth_element(order.begin()+begin,order.begin()+mid,order.begin()+end,
                        [&](uint32_t a,uint32_t b) {
                            const float x=triangleBounds(batch.prototype[a]).center(axis);
                            const float y=triangleBounds(batch.prototype[b]).center(axis);
                            return x==y?a<b:x<y;
                        });
                    n.child0=self(self,begin,mid,depth+1);
                    n.child1=self(self,mid,end,depth+1);
                    if(n.child0==invalid||n.child1==invalid)return invalid;
                    n.childCount=2;
                }
                blas[dst]=n;return dst;
            };
            if(emit(emit,0,order.size(),0)!=root)return false;
            for(size_t j=0;j<batch.instances.size();++j) {
                const auto& src=batch.instances[j];Instance entry{};
                if(!inverse(src.transform,entry))return false;
                entry.primitiveBase=cpu.objectToTriangle[src.firstTriangle];entry.root=root;
                for(uint32_t k=0;k<src.triangleCount;++k)instanced[entry.primitiveBase+k]=1;
                candidates.push_back(entry);
                candidateSlots.push_back({bi,j,Bounds{src.mn,src.mx}.padded()});
            }
        }
        if(candidates.empty()||candidates.size()>=invalid)return false;

        // Prune instance triangles from the world BVH. Static leaves retain
        // the original order slot for the optional shared-ray vertex stream.
        auto prune=[&](auto&& self,uint32_t src,unsigned depth)->uint32_t {
            if(src>=world.nodes.size()||depth>=56||staticNodes.size()>=invalid)return invalid;
            const RayNode& in=world.nodes[src];
            const uint32_t dst=uint32_t(staticNodes.size());staticNodes.emplace_back();
            RayNode n{};Bounds bounds;
            if(in.primitiveCount) {
                if(uint64_t(in.firstPrimitive)+in.primitiveCount>cpu.primitiveOrder.size())return invalid;
                n.firstPrimitive=uint32_t(staticOrder.size());
                for(uint32_t j=0;j<in.primitiveCount;++j) {
                    const uint32_t slot=in.firstPrimitive+j,id=cpu.primitiveOrder[slot];
                    if(id==invalid)continue;
                    if(id>=instanced.size()||slot>=scene.order.size()||scene.order[slot]>=scene.obj.size())return invalid;
                    if(instanced[id])continue;
                    const Bounds b=triangleBounds(scene.obj[scene.order[slot]]);
                    if(!b.valid())return invalid;
                    bounds.add(b);staticOrder.push_back({id,slot});++n.primitiveCount;
                }
            } else {
                if(in.childCount<1||in.childCount>4)return invalid;
                const uint32_t child[4]={in.child0,in.child1,in.child2,in.child3};
                uint32_t kept[4]{};
                for(uint32_t j=0;j<in.childCount;++j) {
                    const uint32_t k=self(self,child[j],depth+1);
                    if(k==invalid)return invalid;
                    const RayNode& c=staticNodes[k];
                    if(!c.primitiveCount&&!c.childCount)continue;
                    kept[n.childCount++]=k;bounds.add(nodeBounds(c));
                }
                n.child0=kept[0];n.child1=kept[1];n.child2=kept[2];n.child3=kept[3];
            }
            if(bounds.valid())setBounds(n,bounds);
            staticNodes[dst]=n;return dst;
        };
        if(prune(prune,0,0)!=0)return false;
        // Remove the nodes whose subtrees consisted entirely of instances.
        std::vector<RayNode> compact;
        auto copyStatic=[&](auto&& self,uint32_t src)->uint32_t {
            if(src>=staticNodes.size()||compact.size()>=invalid)return invalid;
            RayNode n=staticNodes[src];
            const uint32_t dst=uint32_t(compact.size());compact.push_back(n);
            if(n.childCount) {
                const uint32_t child[4]={n.child0,n.child1,n.child2,n.child3};
                uint32_t out[4]{};
                for(uint32_t j=0;j<n.childCount;++j) {
                    out[j]=self(self,child[j]);if(out[j]==invalid)return invalid;
                }
                n.child0=out[0];n.child1=out[1];n.child2=out[2];n.child3=out[3];
                compact[dst]=n;
            }
            return dst;
        };
        if(copyStatic(copyStatic,0)!=0)return false;
        staticNodes.swap(compact);

        std::vector<uint32_t> order(candidates.size());
        for(uint32_t j=0;j<order.size();++j)order[j]=j;
        auto emitTop=[&](auto&& self,size_t begin,size_t end,uint32_t parent,unsigned depth)->uint32_t {
            if(depth>=56||tlas.size()>=invalid)return invalid;
            const uint32_t dst=uint32_t(tlas.size());tlas.emplace_back();parents.push_back(parent);
            Bounds bounds,centers;
            for(size_t j=begin;j<end;++j) {
                const Bounds& b=candidateSlots[order[j]].bounds;
                bounds.add(b);centers.add(V{b.center(0),b.center(1),b.center(2)});
            }
            RayNode n{};setBounds(n,bounds);
            if(end-begin<=4) {
                n.firstPrimitive=uint32_t(instances.size());n.primitiveCount=uint32_t(end-begin);
                for(size_t j=begin;j<end;++j) {
                    const uint32_t k=order[j],slot=uint32_t(instances.size());
                    const Slot& s=candidateSlots[k];
                    const uint32_t first=scene.sourceMeshBatches[s.batch].instances[s.index].firstTriangle;
                    if(!slotByFirst.emplace(first,slot).second)return invalid;
                    instances.push_back(candidates[k]);slots.push_back(s);leafForSlot.push_back(dst);
                }
            } else {
                const unsigned axis=longestAxis(centers);const size_t mid=begin+(end-begin)/2;
                std::nth_element(order.begin()+begin,order.begin()+mid,order.begin()+end,
                    [&](uint32_t a,uint32_t b) {
                        const float x=candidateSlots[a].bounds.center(axis),y=candidateSlots[b].bounds.center(axis);
                        return x==y?a<b:x<y;
                    });
                n.child0=self(self,begin,mid,dst,depth+1);
                n.child1=self(self,mid,end,dst,depth+1);
                if(n.child0==invalid||n.child1==invalid)return invalid;
                n.childCount=2;
            }
            tlas[dst]=n;return dst;
        };
        if(emitTop(emitTop,0,order.size(),invalid,0)!=0)return false;
        identity=scene.gpuCacheIdentity;layoutRevision=scene.gpuGeometryLayoutRevision;
        nodeVisits.assign(tlas.size(),0);visitEpoch=0;
        geometryRevision=scene.gpuGeometryRevision;batchCount=scene.sourceMeshBatches.size();
        return true;
    }

    // Only transformed instances and their ancestors are touched. A changed
    // non-instanced opaque object requires rebuilding the static tree.
    bool refit(const Scene& scene,const LumaTraceCpuScene& cpu,
               std::vector<uint32_t>& changedSlots,std::vector<uint32_t>& changedNodes) {
        changedSlots.clear();changedNodes.clear();
        if(identity!=scene.gpuCacheIdentity||layoutRevision!=scene.gpuGeometryLayoutRevision||
           batchCount!=scene.sourceMeshBatches.size()||tlas.empty()||
           geometryRevision>=scene.gpuGeometryRevision||nodeVisits.size()!=tlas.size()||
           parents.size()!=tlas.size())return false;
        // A generation stamp prevents repeatedly appending shared ancestors
        // for every moved instance. Clear only when the counter wraps.
        if(++visitEpoch==0){std::fill(nodeVisits.begin(),nodeVisits.end(),0u);visitEpoch=1;}
        for(uint32_t index:scene.gpuMovedObjectIndices) {
            if(index>=scene.sourceObjects.size())return false;
            const auto& obj=scene.sourceObjects[index];
            if(obj.transformRevision<=geometryRevision)continue;
            const auto found=slotByFirst.find(obj.firstTriangle);
            if(found==slotByFirst.end()) {
                if(uint64_t(obj.firstTriangle)+obj.triangleCount>cpu.objectToTriangle.size())return false;
                for(uint32_t j=0;j<obj.triangleCount;++j)
                    if(cpu.objectToTriangle[obj.firstTriangle+j]!=0xffffffffu)return false;
                continue;
            }
            const uint32_t slot=found->second;
            if(slot>=slots.size()||slot>=instances.size()||slot>=leafForSlot.size())return false;
            auto& meta=slots[slot];
            if(meta.batch>=scene.sourceMeshBatches.size()||
               meta.index>=scene.sourceMeshBatches[meta.batch].instances.size())return false;
            const auto& src=scene.sourceMeshBatches[meta.batch].instances[meta.index];
            Instance update=instances[slot];
            if(!inverse(src.transform,update)||!Bounds{src.mn,src.mx}.valid())return false;
            instances[slot]=update;meta.bounds=Bounds{src.mn,src.mx}.padded();
            changedSlots.push_back(slot);
            for(uint32_t node=leafForSlot[slot];node!=0xffffffffu;node=parents[node]) {
                if(node>=nodeVisits.size())return false;
                if(nodeVisits[node]==visitEpoch)break;
                nodeVisits[node]=visitEpoch;changedNodes.push_back(node);
            }
        }
        std::sort(changedNodes.begin(),changedNodes.end(),std::greater<uint32_t>());
        changedNodes.erase(std::unique(changedNodes.begin(),changedNodes.end()),changedNodes.end());
        for(uint32_t id:changedNodes) {
            RayNode& n=tlas[id];Bounds b;
            if(n.primitiveCount) {
                for(uint32_t j=0;j<n.primitiveCount;++j)b.add(slots[n.firstPrimitive+j].bounds);
            } else {b.add(nodeBounds(tlas[n.child0]));b.add(nodeBounds(tlas[n.child1]));}
            if(!b.valid())return false;
            setBounds(n,b);
        }
        geometryRevision=scene.gpuGeometryRevision;return true;
    }
};

} // namespace m3d::lt_instances

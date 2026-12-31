#pragma once
// LT2 V15 native planar chart planner. CPU topology and conservative ray cap;
// the GPU evaluates visibility and RGB irradiance. Curved/ambiguous surfaces
// stay on LT1. Never split one eligible connected component across atlases.
#include "m3d_lumatrace2_shared_edges.h"
#include "m3d_lumatrace2_limits.h"
#include <tuple>
#include <limits>
#include <array>
#include <cstring>
#include <cstdlib>
#include <new>
#include <stdexcept>
#include "m3d_lumatrace_adaptive.h"
namespace m3d::lumatrace15 {
constexpr uint32_t side=33, maxCharts=1024, maxJobs=16384, maxVisibility=1048576;
constexpr uint32_t none=0xffffffffu;
static_assert(maxCharts<=std::numeric_limits<uint16_t>::max());
// CPU map is 16-bit; GPU stores two lossless chart IDs per uint32.
inline std::vector<uint32_t> packChartMap(const std::vector<uint16_t>& map){
    std::vector<uint32_t> packed((map.size()+1u)/2u,0u);
    for(size_t i=0;i<map.size();++i)
        packed[i/2u]|=uint32_t(map[i])<<((i&1u)*16u);
    return packed;
}
struct ChartGPU {
    float originK[4]{},u[4]{},v[4]{},normal[4]{},crop[4]{};
    uint32_t range[4]{};
};
struct JobGPU {float crop[4]{};uint32_t info[4]{};}; // light, chart, j, offset
static_assert(sizeof(ChartGPU)==96 && sizeof(JobGPU)==32);
inline V vec(const float* a){return {a[0],a[1],a[2]};}
inline void put(float* a,V b){a[0]=b.x;a[1]=b.y;a[2]=b.z;}
inline V lo(V a,V b){return {std::min(a.x,b.x),std::min(a.y,b.y),std::min(a.z,b.z)};}
inline V hi(V a,V b){return {std::max(a.x,b.x),std::max(a.y,b.y),std::max(a.z,b.z)};}
inline bool overlap(V a,V b,V c,V d){return a.x<=d.x&&b.x>=c.x&&a.y<=d.y&&b.y>=c.y&&a.z<=d.z&&b.z>=c.z;}
inline V point(const ChartGPU& c,float x,float y){return vec(c.originK)+vec(c.u)*x+vec(c.v)*y;}
inline V unpackNormal(V n){
    auto q=[](float x){return float(std::lround((std::clamp(x,-1.f,1.f)*.5f+.5f)*1023.f))*(2.f/1023.f)-1.f;};
    return norm(V{q(n.x),q(n.y),q(n.z)});
}
inline bool flat(const Obj& o){
    using namespace lumatrace2;
    if(o.kind!=Kind::Triangle||!safePosition(o.a)||!safePosition(o.b)||!safePosition(o.c)||
       !safeNormalValue(o.n0)||!equalV(o.n0,o.n1)||!equalV(o.n0,o.n2))return false;
    const V f=cross(o.b-o.a,o.c-o.a);float len=length(f);
    return std::isfinite(len)&&len>1.e-8f&&dot(f/len,norm(o.n0))>.9999f;
}
struct Chart {ChartGPU gpu;std::vector<uint32_t> members;float bounds[4]{};V planeNormal{};};
struct Plan {
    std::vector<uint16_t> map; // zero=LT1; otherwise chart+1
    lumatrace_adaptive::Mask mappedGroups{};
    std::vector<Chart> charts;
    std::vector<ChartGPU> gpu;
    std::vector<JobGPU> jobs;
    uint32_t visibility=0,mapped=0,activeAtlasCount=0;
    uint64_t rayCap=0,budgetChecks=0,blockerChecks=0;
    // R020: one proof per immutable chart and light position/radius. This
    // stores only geometry work, never lighting energy or final resolution.
    static constexpr uint64_t proofMissing=std::numeric_limits<uint64_t>::max();
    static constexpr uint64_t proofClear=proofMissing-1u;
    static constexpr size_t proofStride=64;
    std::vector<uint64_t> geometryProofs;
    std::array<std::array<float,4>,proofStride> proofLights{};
    std::array<uint8_t,proofStride> proofLightValid{};
    const Scene* proofScene=nullptr;
    const LumaTraceCpuScene* proofCpu=nullptr;
    const LumaTraceBvh4* proofBvh=nullptr;
    uint64_t proofIdentity=0,proofRevision=0,proofGeometry=0,proofMaterial=0;
    uint32_t proofReuseCount=0;
    struct ObjectBounds {V lo{},hi{};};
    std::vector<ObjectBounds> proofBounds,dirtyBounds;
    bool visibilityGeometryChanged=true;
    // Chart origins and planes are world-space. Keep the catalogue only when
    // every moved opaque triangle is outside all mapped charts. Occluder
    // proofs are still invalidated by prepareProofs on the new revision.
    bool canRetain(const Scene& scene,const LumaTraceCpuScene& cpu,uint64_t since) const noexcept {
        if(!since || !scene.gpuObjectTransformsOnly || !cpu.refitOnly ||
           map.size()!=cpu.triangleCount || cpu.objectToTriangle.size()!=scene.obj.size())return false;
        bool found=false;
        for(uint32_t index:scene.gpuMovedObjectIndices) {
            if(index>=scene.sourceObjects.size())return false;
            const auto& object=scene.sourceObjects[index];
            if(object.transformRevision<=since)continue;
            found=true;
            const uint64_t end=uint64_t(object.firstTriangle)+object.triangleCount;
            if(end>cpu.objectToTriangle.size())return false;
            for(uint64_t i=object.firstTriangle;i<end;++i) {
                const uint32_t slot=cpu.objectToTriangle[size_t(i)];
                if(slot!=none && (slot>=map.size() || map[slot]!=0))return false;
            }
        }
        return found;
    }
    template<class P> bool prepareProofs(const Scene& scene,const LumaTraceCpuScene& cpu,
                                         const LumaTraceBvh4& bvh,const P& p){
        static const bool enabled=[](){
            const char* v=std::getenv("CSE_WARP_LT25_OPT_SURFACE_REUSE");
            if(v)return std::strcmp(v,"0")!=0;
            const char* global=std::getenv("CSE_WARP_LT25_GLOBAL");
            return !global||std::strcmp(global,"0")!=0;
        }();
        dirtyBounds.clear();
        visibilityGeometryChanged=false;
        if(!enabled||!scene.gpuCacheIdentity||!scene.gpuCacheRevision||
           cpu.sceneIdentity!=scene.gpuCacheIdentity||cpu.sceneRevision!=scene.gpuCacheRevision||
           charts.size()>maxCharts){visibilityGeometryChanged=true;return false;}
        const size_t count=charts.size()*proofStride;
        const bool same=proofScene==&scene&&proofCpu==&cpu&&proofBvh==&bvh&&
            proofIdentity==scene.gpuCacheIdentity&&proofMaterial==scene.gpuMaterialRevision&&
            geometryProofs.size()==count&&proofBounds.size()==scene.sourceObjects.size();
        bool retain=same;
        if(retain && proofGeometry!=scene.gpuGeometryRevision) {
            retain=cpu.refitOnly&&scene.gpuObjectTransformsOnly&&
                scene.gpuGeometryRevision>proofGeometry;
            bool found=false;
            const auto valid=[](const ObjectBounds& b){
                return std::isfinite(b.lo.x)&&std::isfinite(b.lo.y)&&std::isfinite(b.lo.z)&&
                    std::isfinite(b.hi.x)&&std::isfinite(b.hi.y)&&std::isfinite(b.hi.z)&&
                    b.lo.x<=b.hi.x&&b.lo.y<=b.hi.y&&b.lo.z<=b.hi.z;
            };
            if(retain)for(const auto index:scene.gpuMovedObjectIndices) {
                if(index>=scene.sourceObjects.size()){retain=false;break;}
                const auto& object=scene.sourceObjects[index];
                if(object.transformRevision<=proofGeometry)continue;
                found=true;
                const ObjectBounds old=proofBounds[index],now{object.mn,object.mx};
                if(!valid(old)||!valid(now)){retain=false;break;}
                dirtyBounds.push_back({lo(old.lo,now.lo),hi(old.hi,now.hi)});
                proofBounds[index]=now;
            }
            retain=retain&&found;
        }else if(retain && proofRevision!=scene.gpuCacheRevision) {
            // Changes without a tracked geometry refit are conservative.
            retain=false;
        }
        if(!retain){
            try{
                geometryProofs.assign(count,proofMissing);
                proofBounds.clear();proofBounds.reserve(scene.sourceObjects.size());
                for(const auto& object:scene.sourceObjects)proofBounds.push_back({object.mn,object.mx});
            }
            catch(const std::bad_alloc&){geometryProofs.clear();return false;}
            catch(const std::length_error&){geometryProofs.clear();return false;}
            dirtyBounds.clear();visibilityGeometryChanged=true;
            proofLightValid.fill(0);
        }
        proofScene=&scene;proofCpu=&cpu;proofBvh=&bvh;
        proofIdentity=scene.gpuCacheIdentity;proofRevision=scene.gpuCacheRevision;
        proofGeometry=scene.gpuGeometryRevision;proofMaterial=scene.gpuMaterialRevision;
        for(uint32_t l=0;l<p.counts[3];++l){
            if(proofLightValid[l]&&std::memcmp(proofLights[l].data(),p.lights[l],sizeof(p.lights[l]))==0)continue;
            std::memcpy(proofLights[l].data(),p.lights[l],sizeof(p.lights[l]));
            proofLightValid[l]=1;
            for(size_t ci=0;ci<charts.size();++ci)geometryProofs[ci*proofStride+l]=proofMissing;
        }
        return true;
    }
    bool build(const Scene& scene,const LumaTraceCpuScene& cpu,uint64_t memory){
        *this=Plan{};
        if(!cpu.triangleCount||cpu.triangleCount>lumatrace2::maxTriangles||cpu.objectToTriangle.size()!=scene.obj.size())return false;
        const uint64_t fixed=uint64_t(cpu.triangleCount)*4+uint64_t(maxJobs)*sizeof(JobGPU)+uint64_t(maxVisibility)*4;
        const uint64_t per=side*side*16ull+sizeof(ChartGPU);
        if(memory<=fixed+per)return false;
        const uint32_t limit=uint32_t(std::min<uint64_t>(maxCharts,(memory-fixed)/per));
        // Bound topology scratch separately from GPU allocations.
        if(uint64_t(scene.obj.size())*80ull>lumatrace2::cpuPlanLimit)return false;
        map.assign(cpu.triangleCount,0);
        // A moved item must use the per-triangle path. Its world-space chart
        // cannot be retained across arbitrary rigid transforms. The first
        // movement can rebuild the catalogue once; later ones retain it.
        std::vector<uint8_t> moving(scene.obj.size(),0);
        for(const auto& object:scene.sourceObjects)if(object.transformRevision) {
            const size_t first=object.firstTriangle,count=object.triangleCount;
            if(first>moving.size()||count>moving.size()-first)return false;
            std::fill(moving.begin()+first,moving.begin()+first+count,uint8_t(1));
        }
        std::vector<uint32_t> parents(cpu.triangleCount);
        std::iota(parents.begin(),parents.end(),0u);
        std::vector<lumatrace2::GlobalEdge> edges;
        edges.reserve(size_t(cpu.triangleCount)*3);
        for(size_t i=0;i<scene.obj.size();++i){
            uint32_t id=cpu.objectToTriangle[i];if(id==none)continue;
            if(id>=cpu.triangleCount)return false;
            const auto& o=scene.obj[i];
            if(o.kind!=Kind::Triangle||!lumatrace2::safePosition(o.a)||!lumatrace2::safePosition(o.b)||!lumatrace2::safePosition(o.c))continue;
            // Include even non-flat faces to reject nonmanifold edges.
            for(unsigned k=0;k<3;++k){V a=lumatrace2::cornerPosition(o,k),b=lumatrace2::cornerPosition(o,(k+1)%3);
                if(!lumatrace2::equalV(a,b))edges.push_back({lumatrace2::edgeHash(a,b),i,uint8_t(k)});}
        }
        std::sort(edges.begin(),edges.end(),[](auto a,auto b){return a.hash<b.hash;});
        auto objectId=[&](size_t i){return i<scene.escargotReceiverIds.size()?scene.escargotReceiverIds[i]:0u;};
        auto allowed=[&](size_t i){return !moving[i]&&!(i<scene.lumaTraceSamples.size()&&scene.lumaTraceSamples[i]==1)&&flat(scene.obj[i]);};
        for(size_t i=0;i<edges.size();){size_t j=i+1;while(j<edges.size()&&edges[j].hash==edges[i].hash)++j;
            if(j-i==2){const auto& a=edges[i];const auto& b=edges[i+1];
                if(a.objectIndex!=b.objectIndex&&objectId(a.objectIndex)==objectId(b.objectIndex)&&allowed(a.objectIndex)&&allowed(b.objectIndex)&&
                   lumatrace2::compatibleEdge(scene.obj[a.objectIndex],a.corner,scene.obj[b.objectIndex],b.corner))
                    lumatrace2::uniteSlots(parents,cpu.objectToTriangle[a.objectIndex],cpu.objectToTriangle[b.objectIndex]);
            }i=j;
        }
        std::vector<lumatrace2::GlobalEdge>().swap(edges);
        std::vector<std::pair<uint32_t,uint32_t>> order;
        order.reserve(cpu.triangleCount);
        for(size_t i=0;i<scene.obj.size();++i){uint32_t id=cpu.objectToTriangle[i];if(id!=none&&allowed(i))order.emplace_back(lumatrace2::rootSlot(parents,id),uint32_t(i));}
        std::sort(order.begin(),order.end());
        struct Group{size_t a,b;};
        std::vector<Group> groups;
        for(size_t i=0;i<order.size();){size_t j=i+1;while(j<order.size()&&order[j].first==order[i].first)++j;if(j-i>=2)groups.push_back({i,j});i=j;}
        std::sort(groups.begin(),groups.end(),[](auto a,auto b){return a.b-a.a!=b.b-b.a?a.b-a.a>b.b-b.a:a.a<b.a;});
        for(auto g:groups){
            if(charts.size()>=limit)break;
            const auto& first=scene.obj[order[g.a].second];Chart c;
            V n=norm(cross(first.b-first.a,first.c-first.a));
            V axis=std::abs(n.x)<.8f?V{1,0,0}:V{0,1,0};
            V u=norm(axis-n*dot(axis,n)),v=norm(cross(n,u));
            c.planeNormal=n;put(c.gpu.originK,first.a);put(c.gpu.u,u);put(c.gpu.v,v);put(c.gpu.normal,unpackNormal(first.n0));
            float x0=0,y0=0,x1=0,y1=0;bool valid=true;
            for(size_t i=g.a;i<g.b&&valid;++i){auto id=order[i].second;const auto& o=scene.obj[id];
                for(V p:{o.a,o.b,o.c}){V q=p-first.a;float x=dot(q,u),y=dot(q,v);
                    if(std::abs(dot(q,n))>1.e-4f||!std::isfinite(x)||!std::isfinite(y)){valid=false;break;}
                    x0=std::min(x0,x);y0=std::min(y0,y);x1=std::max(x1,x);y1=std::max(y1,y);}
            }
            if(!valid||x1-x0<=1.e-4f||y1-y0<=1.e-4f)continue;
            c.bounds[0]=x0;c.bounds[1]=y0;c.bounds[2]=x1;c.bounds[3]=y1;
            c.members.reserve(g.b-g.a);
            for(size_t i=g.a;i<g.b;++i){uint32_t oi=order[i].second;c.members.push_back(oi);const uint32_t slot=cpu.objectToTriangle[oi];map[slot]=uint16_t(charts.size()+1);
                const uint32_t group=slot/lumatrace_adaptive::groupSize;
                mappedGroups[group>>5u]|=1u<<(group&31u);}
            mapped+=uint32_t(c.members.size());charts.push_back(std::move(c));
        }
        return !charts.empty();
    }
    // AABB proof of no opaque blocker. A traversal budget or uncertainty
    // returns "possibly blocked", never an unproved visible result.
    bool possibleBlocker(const Scene& scene,const LumaTraceCpuScene& cpu,const LumaTraceBvh4& bvh,
                         uint32_t chart,V low,V high){
        std::array<uint32_t,64> stack{};size_t top=1;uint32_t visits=0;
        while(top){
            if(++visits>4096)return true;
            uint32_t id=stack[--top];if(id>=bvh.nodes.size())return true;
            auto& n=bvh.nodes[id];++blockerChecks;
            if(!overlap(low,high,{n.minX,n.minY,n.minZ},{n.maxX,n.maxY,n.maxZ}))continue;
            if(n.primitiveCount){
                if(uint64_t(n.firstPrimitive)+n.primitiveCount>scene.order.size())return true;
                for(uint32_t j=0;j<n.primitiveCount;++j){
                    uint32_t oi=scene.order[n.firstPrimitive+j];if(oi>=scene.obj.size())return true;
                    uint32_t t=cpu.objectToTriangle[oi];if(t==none)continue;if(t>=map.size())return true;
                    if(map[t]==chart+1)continue;
                    const auto& o=scene.obj[oi];
                    V a=lo(lo(o.a,o.b),o.c),b=hi(hi(o.a,o.b),o.c);++blockerChecks;
                    if(overlap(low,high,a,b))return true;
                }
            }else{
                uint32_t children[]={n.child0,n.child1,n.child2,n.child3};
                if(n.childCount>4||n.childCount<2||top+n.childCount>stack.size())return true;
                for(uint32_t j=0;j<n.childCount;++j)stack[top++]=children[j];
            }
        }
        return false;
    }
    template<class P> bool schedule(const Scene& scene,const LumaTraceCpuScene& cpu,const LumaTraceBvh4& bvh,const P& p,float ambient){
        gpu.clear();jobs.clear();visibility=activeAtlasCount=0;rayCap=budgetChecks=blockerChecks=0;
        proofReuseCount=0;
        if(!std::isfinite(ambient)||p.counts[3]>64)return false;
        const bool cacheProofs=prepareProofs(scene,cpu,bvh,p);
        ambient=std::clamp(ambient,0.f,1.f);gpu.reserve(charts.size());
        for(uint32_t ci=0;ci<charts.size();++ci){
            const auto& c=charts[ci];ChartGPU g=c.gpu;
            g.range[0]=uint32_t(jobs.size());
            float x0=1.e30f,y0=1.e30f,x1=-1.e30f,y1=-1.e30f,minHeight=1.e30f;
            for(uint32_t l=0;l<p.counts[3];++l){
                const V pos=vec(p.lights[l]);const float rawRadius=p.lights[l][3];
                if(!std::isfinite(rawRadius))return false;
                const float r=std::max(.05f,rawRadius);
                if(!lumatrace2::safePosition(pos)||!std::isfinite(r)||r>1.e6f)return false;
                for(float a:p.colors[l])if(!std::isfinite(a)||std::abs(a)>1.e6f)return false;
                if(p.colors[l][3]<=0||(p.colors[l][0]==0&&p.colors[l][1]==0&&p.colors[l][2]==0))continue;
                V q=pos-vec(g.originK);float h=dot(q,c.planeNormal),x=dot(q,vec(g.u)),y=dot(q,vec(g.v));
                if(h<=1.e-5f||h>=r)continue;
                float rr=std::sqrt(std::max(0.f,(r-h)*(r+h)));
                JobGPU j{};j.crop[0]=std::max(c.bounds[0],x-rr);j.crop[1]=std::max(c.bounds[1],y-rr);
                j.crop[2]=std::min(c.bounds[2],x+rr);j.crop[3]=std::min(c.bounds[3],y+rr);
                if(j.crop[2]-j.crop[0]<=1.e-5f||j.crop[3]-j.crop[1]<=1.e-5f)continue;
                V low=pos,high=pos;
                for(float a:{j.crop[0],j.crop[2]})for(float b:{j.crop[1],j.crop[3]}){V z=point(g,a,b);low=lo(low,z);high=hi(high,z);}
                // Include ray origin offset, endpoint error and geometry epsilon.
                const V pad{.05f,.05f,.05f};low=low-pad;high=high+pad;
                bool changed=false;
                for(const auto& bounds:dirtyBounds)
                    if(overlap(low,high,bounds.lo,bounds.hi)){changed=true;break;}
                if(changed)visibilityGeometryChanged=true;
                uint32_t n=0;
                const size_t proofIndex=size_t(ci)*proofStride+l;
                uint64_t proof=cacheProofs?geometryProofs[proofIndex]:proofMissing;
                if(changed)proof=proofMissing;
                if(proof==proofMissing){
                    proof=proofClear;
                    if(possibleBlocker(scene,cpu,bvh,ci,low,high)){
                        uint64_t cap=0;
                        for(uint32_t oi:c.members){const auto& o=scene.obj[oi];V delta=pos-(o.a+o.b+o.c)/3.f;
                            float d2=dot(delta,delta);++budgetChecks;
                            // Strict margin: count only certain LT1 ray candidates.
                            if(d2>1.e-7f&&d2<r*r*(1.f-1.e-5f)&&dot(delta,vec(g.normal))>1.e-4f)++cap;}
                        proof=cap;
                    }
                    if(cacheProofs)geometryProofs[proofIndex]=proof;
                }else ++proofReuseCount;
                if(proof!=proofClear){
                    const uint64_t cap=proof;
                    if(!cap)continue;
                    rayCap+=cap;
                    float peak=.27f*p.colors[l][3]*std::max({p.colors[l][0],p.colors[l][1],p.colors[l][2]})*std::pow(1-h/r,2.f);
                    float factor=.75f-.20f*ambient*std::clamp(1-peak/std::max(.01f,ambient)*.5f,0.f,1.f);
                    uint32_t limit=std::max(1u,uint32_t(double(cap)*factor));
                    n=std::min(side,std::max(1u,uint32_t(std::sqrt(double(limit)))));
                    // Bounded total budget; lower resolution rather than overflow.
                    while(n&&uint64_t(visibility)+uint64_t(n)*n>maxVisibility)--n;
                    if(!n)return false;
                }
                if(jobs.size()>=maxJobs)return false;
                j.info[0]=l;j.info[1]=ci;j.info[2]=n;j.info[3]=visibility;
                visibility+=n*n;jobs.push_back(j);
                x0=std::min(x0,j.crop[0]);y0=std::min(y0,j.crop[1]);x1=std::max(x1,j.crop[2]);y1=std::max(y1,j.crop[3]);minHeight=std::min(minHeight,h);
            }
            g.range[1]=uint32_t(jobs.size())-g.range[0];
            if(g.range[1]){
                // One stable world-space chart; crop includes all active lights.
                float extent=std::max(x1-x0,y1-y0);
                uint32_t density=uint32_t(std::min(32.,std::ceil(std::sqrt(double(c.members.size())*.5))))+1;
                uint32_t near=uint32_t(std::min(16.f,std::ceil(extent/std::max(.25f,1.5f*minHeight))))+1;
                g.originK[3]=float(std::min(side,std::max({5u,density,near})));
                g.crop[0]=x0;g.crop[1]=y0;g.crop[2]=x1;g.crop[3]=y1;
            }
            gpu.push_back(g);
        }
        // range[2] is a dense active-slice list; range[0..1] keep their meaning.
        for(uint32_t i=0;i<gpu.size();++i)if(gpu[i].range[1])gpu[activeAtlasCount++].range[2]=i;
        return visibility<=rayCap&&gpu.size()==charts.size();
    }
};
}

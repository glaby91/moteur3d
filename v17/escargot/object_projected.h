#pragma once
#include "sampling.h"
#include "../../engine/render/optical_runtime_options.h"
#include "prepared_footprint.h"
#include "atlas010.h"
#include "ze2_visibility.h"
#include "ze2_temporal.h"
#include "reflection_budget.h"
#include <cstdlib>
#include <cstring>
#include "src/m3d_lt2_visibility.h"
#include <array>
#include <atomic>
#include <memory>
#include <iterator>
#include <set>
#include <chrono>
#include <deque>
#include <algorithm>
namespace m3d::escargot::projected {
constexpr uint32_t maxReceivers=4,rayBudget=768,triangleBudget=120000,maxSources=160;
struct Metrics {uint32_t catalogue=0,patches=0,visible=0,water=0,waterVisible=0,rays=0,receivers=0,curved=0,deferred=0,sources=0,triangles=0,submittedTriangles=0,omitted=0,mini=0,lightingSamples=0;bool reused=false;double totalMs=0,receiverMs=0,discoverMs=0,rankMs=0,cullMs=0,sortMs=0,emitMs=0;uint64_t testedObjects=0,testedTriangles=0;uint32_t lockedKept=0,lockedLost=0,indexVisits=0,distanceExcluded=0,budgetCutoffs=0;uint64_t residentPlanSignature=0;uint32_t asyncRankHits=0,triangleLimit=120000,geodeCandidates=0,geodeSelected=0,geodeNotSelected=0,geodeReceivers=0,geodeSceneFacets=0;uint64_t planKey=0;bool geodeProtection=false;};
struct Plane {V p,n;bool valid=false;int side=0;};
struct ReceiverPatch {Candidate candidate;Plane plane;double area=0;size_t index=0;};
inline V mirror(V p,Plane plane){return p-plane.n*(2.f*dot(p-plane.p,plane.n));}
inline Plane planeFor(const Scene& s,const v16::ObjectInfo& o){
    Plane p;float best=0;
    for(int j=0;j<o.triangleCount;++j){const auto& t=s.obj[size_t(o.firstTriangle)+j];V n=cross(t.b-t.a,t.c-t.a);float a=dot(n,n);
        if(a>best){best=a;p={t.a,norm(n),true};}}
    if(!p.valid||best<1e-12f)return {};
    for(int j=0;j<o.triangleCount;++j){const auto& t=s.obj[size_t(o.firstTriangle)+j];
        for(V q:{t.a,t.b,t.c})if(std::abs(dot(q-p.p,p.n))>.015f)return {};}
    return p;
}
inline Rect intersection(Rect a,Rect b){int x=std::max(a.x,b.x),y=std::max(a.y,b.y);
    return {x,y,std::max(0,std::min(a.x+a.w,b.x+b.w)-x),std::max(0,std::min(a.y+a.h,b.y+b.h)-y)};}
struct Box {V lo,hi;};
// Lower bound on optical path length, measured from reflected eye to source AABB.
// Reflection is an isometry, so this avoids favoring distant large projected boxes.
inline double opticalDistanceSquared(V eye,Box b){
    const double x=std::max({0.,double(b.lo.x)-eye.x,double(eye.x)-b.hi.x});
    const double y=std::max({0.,double(b.lo.y)-eye.y,double(eye.y)-b.hi.y});
    const double z=std::max({0.,double(b.lo.z)-eye.z,double(eye.z)-b.hi.z});
    return x*x+y*y+z*z;
}
inline bool opticalDistanceLess(double a,size_t ap,uint32_t ai,double b,size_t bp,uint32_t bi){
    if(a!=b)return a<b;
    return ap==bp?ai<bi:ap<bp;
}
inline Box mirroredBox(V lo,V hi,Plane p){
    V a{INF,INF,INF},b{-INF,-INF,-INF};
    for(int i=0;i<8;++i){V q=mirror({(i&1)?hi.x:lo.x,(i&2)?hi.y:lo.y,(i&4)?hi.z:lo.z},p);
        a={std::min(a.x,q.x),std::min(a.y,q.y),std::min(a.z,q.z)};
        b={std::max(b.x,q.x),std::max(b.y,q.y),std::max(b.z,q.z)};}
    return {a,b};
}
inline Rect mirroredBounds(V lo,V hi,Plane p,const Camera& c,int w,int h){
    const auto b=mirroredBox(lo,hi,p);return projectBounds(b.lo,b.hi,c,w,h);
}
// Same projection for fully in-front boxes; near-plane intersections retain the exact old implementation.
inline Rect fastBounds(Box b,const Camera& c,int w,int h){
    if(!finite(b.lo)||!finite(b.hi)||b.lo.x>b.hi.x||b.lo.y>b.hi.y||b.lo.z>b.hi.z)return {};
    float minx=INF,miny=INF,maxx=-INF,maxy=-INF;
    for(int i=0;i<8;++i){const V q=V{(i&1)?b.hi.x:b.lo.x,(i&2)?b.hi.y:b.lo.y,(i&4)?b.hi.z:b.lo.z}-c.eye;
        const float z=dot(q,c.f);if(z<.08f)return projectBounds(b.lo,b.hi,c,w,h);
        const float x=(.5f+.5f*dot(q,c.r)/(z*c.tanHalf))*w,y=(.5f-.5f*dot(q,c.u)*c.aspect/(z*c.tanHalf))*h;
        minx=std::min(minx,x);maxx=std::max(maxx,x);miny=std::min(miny,y);maxy=std::max(maxy,y);
    }
    if(!std::isfinite(minx)||!std::isfinite(miny)||maxx<=0||maxy<=0||minx>=w||miny>=h)return {};
    const int x0=int(std::floor(clampf(minx,0.f,float(w)))),y0=int(std::floor(clampf(miny,0.f,float(h))));
    const int x1=int(std::ceil(clampf(maxx,0.f,float(w)))),y1=int(std::ceil(clampf(maxy,0.f,float(h))));
    return {x0,y0,x1-x0,y1-y0};
}
// Conservative hierarchy: reject only if all points of a union box are outside a padded footprint plane.
// This also works for near-plane crossings; the final per-triangle test remains authoritative.
inline bool outsideFootprint(Box b,const Camera& c,Rect r,int w,int h,float marginPixels=2.f){
    if(!finite(b.lo)||!finite(b.hi))return false;
    // Legacy projectBounds returns the full viewport for a camera inside any child box.
    // A containing union must never be rejected, even if it lies before the near plane.
    if(c.eye.x>=b.lo.x&&c.eye.x<=b.hi.x&&c.eye.y>=b.lo.y&&c.eye.y<=b.hi.y&&c.eye.z>=b.lo.z&&c.eye.z<=b.hi.z)return false;
    const V lo=b.lo-c.eye,hi=b.hi-c.eye;
    const float scale=1.f+std::max({std::abs(lo.x),std::abs(lo.y),std::abs(lo.z),std::abs(hi.x),std::abs(hi.y),std::abs(hi.z)});
    auto outside=[&](V n,float threshold){
        const V q{n.x>=0?hi.x:lo.x,n.y>=0?hi.y:lo.y,n.z>=0?hi.z:lo.z};
        const float guard=1e-4f*scale*(1.f+std::abs(n.x)+std::abs(n.y)+std::abs(n.z));
        return dot(q,n)<threshold-guard;
    };
    const float pad=std::max(2.f,marginPixels);
    const float left=(2.f*(float(r.x)-pad)/float(w)-1.f)*c.tanHalf,right=(2.f*(float(r.x+r.w)+pad)/float(w)-1.f)*c.tanHalf;
    const float top=(1.f-2.f*(float(r.y)-pad)/float(h))*c.tanHalf/c.aspect,bottom=(1.f-2.f*(float(r.y+r.h)+pad)/float(h))*c.tanHalf/c.aspect;
    return outside(c.f,.08f)||outside(c.r-c.f*left,0)||outside(c.f*right-c.r,0)||outside(c.f*top-c.u,0)||outside(c.u-c.f*bottom,0);
}
inline void extendBox(Box& b,Box a){
    b.lo={std::min(b.lo.x,a.lo.x),std::min(b.lo.y,a.lo.y),std::min(b.lo.z,a.lo.z)};
    b.hi={std::max(b.hi.x,a.hi.x),std::max(b.hi.y,a.hi.y),std::max(b.hi.z,a.hi.z)};
}
constexpr size_t blockSize=32,cacheBytesPerReceiver=16u*1024u*1024u;
struct CachedBounds {Box box;float low,high;};
struct SourceBounds {std::vector<CachedBounds> triangles;std::vector<Box> blocks;};
struct ReceiverBounds {size_t patch=std::numeric_limits<size_t>::max(),bytes=0;std::map<uint32_t,SourceBounds> sources;};
struct Source{uint32_t id=0;V lo{},hi{};};
inline uint32_t opticalPercent(float rough){return rough<=.12f?75u:rough<=.30f?50u:rough<=.55f?35u:25u;}
inline int opticalDimension(int size,uint32_t percent){return int(std::max<int64_t>(1,int64_t(size)*percent/100));}
inline Rect guardRect(Rect r,int w,int h){const int pad=12;const int x=std::max(0,r.x-pad),y=std::max(0,r.y-pad);return {x,y,std::min(w,r.x+r.w+pad)-x,std::min(h,r.y+r.h+pad)-y};}
struct SourceNode{Box box;size_t begin=0,end=0,left=0,right=0;bool leaf=true;};
struct ResidentSourceBlock{EscargotResidentBlock draw;Box bounds;bool alpha=false;};

struct Seen{uint32_t last=0,hits=0;};
struct TriangleRef{uint32_t id;float depth;};
// R015: stable counting sort by padded resident width. Preserve the exact
// order of equal-width blocks (the GPU's instance order is observable).
inline void stableResidentWidthSort(std::vector<EscargotResidentBlock>& blocks,
                                    std::vector<EscargotResidentBlock>& scratch){
    const int overrideValue=cse::warp::optical::currentOptions().widthBucket;
    const char* widthOpt=std::getenv("CSE_WARP_ESCARGOT_OPT_WIDTH_BUCKET");
    const bool enabled=overrideValue>=0 ? overrideValue!=0 : (!widthOpt||std::strcmp(widthOpt,"0")!=0);
    const auto compare=[](const EscargotResidentBlock& x,const EscargotResidentBlock& y){
        return escargotResidentWidth(x.count)<escargotResidentWidth(y.count);
    };
    if(!enabled||blocks.size()<64){std::stable_sort(blocks.begin(),blocks.end(),compare);return;}
    std::array<size_t,33> cursor{};
    for(const auto& block:blocks){
        const auto width=escargotResidentWidth(block.count);
        if(width>=cursor.size()){std::stable_sort(blocks.begin(),blocks.end(),compare);return;}
        ++cursor[width];
    }
    size_t offset=0;
    for(auto& c:cursor){const auto n=c;c=offset;offset+=n;}
    scratch.resize(blocks.size());
    for(const auto& block:blocks)scratch[cursor[escargotResidentWidth(block.count)]++]=block;
    blocks.swap(scratch);
}
class Session {
    std::vector<EscargotResidentBlock> solidSortScratch_;
    const v16::Runtime& rt_;std::vector<uint32_t> owners_;std::unique_ptr<Traversal> trace_;
    std::vector<Candidate> catalogue_;std::vector<ReceiverPatch> patches_;
    uint32_t curvedCount_=0;
    std::vector<Source> sources_;std::map<uint32_t,std::map<uint32_t,Seen>> seen_;
    bool gpuResident_=false,adaptive_=false,atlas_=false,ze2_=false;
    // Backend capacity may be lower than the ZE2 atlas capacity.
    uint32_t receiverCapacity_=128u;

    // A polished receiver is already associated with a verified optical plane.
    bool polishedMirror(const ReceiverPatch& patch)const{
        const auto& a=patch.candidate;
        const auto& mat=rt_.renderScene.mat[a.material];
        return patch.plane.valid&&!waterMaterial(mat)&&transmission(mat)<.10f&&
            a.polished&&a.opticalRoughness<=.15f;
    }
    // Project the vertices of small panels and planar multi-triangle mirrors.
    // Near-plane crossings retain the conservative clipped bounds.
    bool panel(const ReceiverPatch& patch,const Camera& c,int w,int h,Rect& box,
               ze2::Visibility* mask=nullptr,size_t id=0)const{
        const auto& a=patch.candidate;
        const auto& o=rt_.objects[int(a.object)-1];
        const auto& mat=rt_.renderScene.mat[a.material];
        constexpr int maxPanelTriangles=64;
        if(o.triangleCount<1||o.triangleCount>maxPanelTriangles||waterMaterial(mat)||transmission(mat)>=.10f)return false;
        if(o.triangleCount>2){
            if(!polishedMirror(patch))return false;
            for(int i=0;i<o.triangleCount;++i){
                const auto& t=rt_.renderScene.obj[o.firstTriangle+i];
                for(V point:{t.a,t.b,t.c})
                    if(std::abs(dot(point-patch.plane.p,patch.plane.n))>.003f)return false;
            }
        }
        int left=w,top=h,right=0,bottom=0;
        ze2::Point vertices[3*maxPanelTriangles];
        int n=0;bool crossing=false;
        for(int i=0;i<o.triangleCount;++i){
            const auto& t=rt_.renderScene.obj[o.firstTriangle+i];
            for(V point:{t.a,t.b,t.c}){
                const V d=point-c.eye;
                const ze2::Point q{dot(d,c.r)/c.tanHalf,dot(d,c.u)*c.aspect/c.tanHalf,dot(d,c.f)};
                if(!std::isfinite(q.x)||!std::isfinite(q.y)||!std::isfinite(q.z))return false;
                vertices[n++]=q;
                if(q.z<.08){if(!atomicSources_)return false;crossing=true;continue;}
                const double x=std::clamp((.5+.5*q.x/q.z)*w,0.,double(w));
                const double y=std::clamp((.5-.5*q.y/q.z)*h,0.,double(h));
                left=std::min(left,int(x));right=std::max(right,int(std::ceil(x)));
                top=std::min(top,int(y));bottom=std::max(bottom,int(std::ceil(y)));
            }
        }
        if(mask)for(int j=0;j<n;j+=3)mask->add(id,vertices[j],vertices[j+1],vertices[j+2]);
        if(!crossing)box={left,top,std::max(0,right-left),std::max(0,bottom-top)};
        return true;
    }
    std::vector<atlas010::Tile> atlasTiles_;
    std::vector<SourceNode> sourceIndex_,geodeIndex_;
    std::vector<size_t> sourceOrder_,geodeOrder_;
    std::vector<unsigned char> geodeSource_;
    ReflectionBudget budget_;
    bool geodeProtection_=true;
    uint64_t offscreenGpuFrame_=0;
    using LockedBlocks=std::map<uint32_t,std::vector<uint32_t>>;
    using LockedSources=std::map<uint32_t,std::vector<uint32_t>>;
    using PoseKey=std::array<float,16>;
    // Cache the exact selected block IDs per receiver and source. Source-only
    // snapshots let block membership be re-decided on every return to a pose.
    using PoseLocks=std::map<size_t,LockedSources>;
    std::map<size_t,LockedSources> locked_;
    bool temporal_=false;
    bool atomicSources_=false;
    uint32_t ze2MaxBudget_=400000;
    bool ze2AutoBudget_=true;
    bool compactAtlas_=false;
    bool fullMirrorResolution_=false,allowFullMirrorResolution_=false;
    // A small spatial history per active panel, independent of atlas slot.
    // Store identifiers only. No colour, depth or camera-dependent shading.
    struct Anchor {
        V eye,front,up;
        Rect bounds;
        std::vector<std::pair<uint32_t,uint32_t>> blocks;
    };
    using History=std::deque<Anchor>;
    std::map<size_t,History> anchors_;
    const Anchor* stableAnchor(const ReceiverPatch& patch,const Camera& c,int w)const{
        auto it=anchors_.find(patch.index);
        if(it==anchors_.end())return nullptr;
        const auto& b=patch.candidate.bounds;
        const auto& p=patch.plane;
        const V center=(patch.candidate.lo+patch.candidate.hi)*.5f;
        const float depth=dot(center-c.eye,c.f);
        // Preserve the oldest still-valid discovery. Choosing the nearest
        // changes the boundary retroactively when another anchor is added,
        // so reversing the same walk can otherwise swap reflected objects.
        for(const auto& a:it->second){
            if(dot(c.eye-p.p,p.n)*dot(a.eye-p.p,p.n)<=0)continue;
            const auto& r=a.bounds;
            const int shift=std::max({std::abs(b.x-r.x),std::abs(b.y-r.y),
                std::abs(b.x+b.w-r.x-r.w),std::abs(b.y+b.h-r.y-r.h)});
            const float travel=length(c.eye-a.eye);
            const float turn=std::max(length(c.f-a.front),length(c.u-a.up));
            if(!ze2::holdSources(travel,depth,turn,c.tanHalf,shift,w,patch.index))continue;
            return &a;
        }
        return nullptr;
    }
    // Cache incoming lock state per view so replaying a pose rebuilds the same plan,
    // independent of lock changes made later along the route.
    std::map<PoseKey,PoseLocks> poseLockCache_;
    std::deque<PoseKey> poseLockOrder_;
    static constexpr size_t poseLockCacheCapacity=64;
    void rememberPoseLocks(const PoseKey& key){
        auto found=poseLockCache_.find(key);
        if(found==poseLockCache_.end()){
            if(poseLockOrder_.size()>=poseLockCacheCapacity){
                poseLockCache_.erase(poseLockOrder_.front());poseLockOrder_.pop_front();
            }
            poseLockOrder_.push_back(key);
        }else{
            auto old=std::find(poseLockOrder_.begin(),poseLockOrder_.end(),key);
            if(old!=poseLockOrder_.end())poseLockOrder_.erase(old);
            poseLockOrder_.push_back(key);
        }
        // Preserve the exact incoming lock state used to build this camera pose.
        if(found==poseLockCache_.end())poseLockCache_.emplace(key,locked_); // avoid copying existing snapshots
    }
    size_t indexBuild(std::vector<SourceNode>& nodes,std::vector<size_t>& order,size_t begin,size_t end){
        Box box{sources_[order[begin]].lo,sources_[order[begin]].hi};
        for(size_t i=begin+1;i<end;++i){const auto& s=sources_[order[i]];extendBox(box,{s.lo,s.hi});}
        const size_t id=nodes.size();nodes.push_back({box,begin,end,0,0,true});
        if(end-begin<=8)return id;
        V span=box.hi-box.lo;const int axis=span.x>=span.y&&span.x>=span.z?0:span.y>=span.z?1:2;
        auto center=[&](size_t i){const auto& s=sources_[i];return axis==0?s.lo.x*.5f+s.hi.x*.5f:axis==1?s.lo.y*.5f+s.hi.y*.5f:s.lo.z*.5f+s.hi.z*.5f;};
        const size_t mid=begin+(end-begin)/2;
        std::nth_element(order.begin()+begin,order.begin()+mid,order.begin()+end,[&](size_t a,size_t b){float x=center(a),y=center(b);return x==y?a<b:x<y;});
        const size_t left=indexBuild(nodes,order,begin,mid),right=indexBuild(nodes,order,mid,end);
        nodes[id].leaf=false;nodes[id].left=left;nodes[id].right=right;return id;
    }
    void queryGeodes(size_t id,const PreparedFootprint<V>& footprint,std::vector<size_t>& out,Metrics& m)const{
        const auto& node=geodeIndex_[id];++m.indexVisits;
        if(footprint.outside(node.box))return;
        if(node.leaf){for(size_t i=node.begin;i<node.end;++i)out.push_back(geodeOrder_[i]);return;}
        queryGeodes(node.left,footprint,out,m);queryGeodes(node.right,footprint,out,m);
    }
    void queryPreparedIndex(size_t id,const PreparedFootprint<V>& footprint,std::vector<size_t>& out,Metrics& m)const{
        const auto& n=sourceIndex_[id];++m.indexVisits;
        if(footprint.outside(n.box))return;
        if(n.leaf){for(size_t i=n.begin;i<n.end;++i)out.push_back(sourceOrder_[i]);return;}
        queryPreparedIndex(n.left,footprint,out,m);queryPreparedIndex(n.right,footprint,out,m);
    }
    void queryIndex(size_t id,const Camera& reflected,Rect r,int w,int h,std::vector<size_t>& out,Metrics& m,float marginPixels=2.f)const{
        const auto& n=sourceIndex_[id];++m.indexVisits;
        if(outsideFootprint(n.box,reflected,r,w,h,marginPixels))return;
        if(n.leaf){for(size_t i=n.begin;i<n.end;++i)out.push_back(sourceOrder_[i]);return;}
        queryIndex(n.left,reflected,r,w,h,out,m,marginPixels);queryIndex(n.right,reflected,r,w,h,out,m,marginPixels);
    }
    friend struct SessionTestAccess;
    using BlockList=std::vector<ResidentSourceBlock>;
    // Immutable per-object blocks can be shared by successive scene snapshots.
    // A moved object gets a new list; asynchronous readers retain the old list.
    std::vector<std::shared_ptr<const BlockList>> sourceBlocks_;
    std::vector<size_t> sourceById_;
    uint64_t layoutRevision_=0,materialRevision_=0,geometryRevision_=0,parameterRevision_=0;
    bool mappedSources_=false,ready_=false;
    // These are the material values used by eligibility and resident blocks.
    struct MaterialPolicy {float metallic,transmission;bool water;};
    std::vector<MaterialPolicy> materialPolicy_;
    static MaterialPolicy policyFor(const Material& m) {
        return {m.metallic,transmission(m),waterMaterial(m)};
    }
    const BlockList& blocksFor(uint32_t id)const {
        static const BlockList empty;
        return id<sourceBlocks_.size() && sourceBlocks_[id] ? *sourceBlocks_[id] : empty;
    }
    void buildSourceBlocks(uint32_t id) {
        const auto& obj=rt_.objects[int(id)-1];
        const auto& scene=rt_.renderScene;
        auto out=std::make_shared<BlockList>();
        for(int j=0;j<obj.triangleCount;++j) {
            const uint32_t index=uint32_t(obj.firstTriangle+j);
            const auto& t=scene.obj[index];
            const auto& mat=scene.mat[t.mat];
            const float a=opacity(mat);
            if(waterMaterial(mat)||a<.001f)continue;
            const bool alpha=a<.999f;const Box box{t.mn,t.mx};
            if(!alpha&&!out->empty()&&!out->back().alpha&&out->back().draw.count<blockSize&&
               out->back().draw.first+out->back().draw.count==index) {
                ++out->back().draw.count;extendBox(out->back().bounds,box);
            } else out->push_back({{index,1},box,alpha});
        }
        sourceBlocks_[id]=std::move(out);
    }
    void refitSourceIndex(std::vector<SourceNode>& nodes,const std::vector<size_t>& order) {
        for(size_t i=nodes.size();i>0;--i) {
            auto& node=nodes[i-1];
            if(node.leaf) {
                const auto& first=sources_[order[node.begin]];
                node.box={first.lo,first.hi};
                for(size_t j=node.begin+1;j<node.end;++j) {
                    const auto& source=sources_[order[j]];
                    extendBox(node.box,{source.lo,source.hi});
                }
            } else {
                node.box=nodes[node.left].box;
                extendBox(node.box,nodes[node.right].box);
            }
        }
    }
    void buildPatches(const v16::Runtime& rt) {
        patches_.clear();
        // The production optical index already recognizes thin slabs and the top water face.
        // Split merged planes by exact triangle ownership to preserve author permissions.
        std::map<uint32_t,Candidate> allowed;for(const auto& c:catalogue_)allowed.emplace(c.object,c);
        std::set<uint32_t> indexed;
        for(const auto& p:rt.renderScene.opticalPlanes){
            std::map<uint32_t,zreflect::Bounds> bounds;
            std::map<uint32_t,double> area;
            for(uint32_t id:p.triangles){
                if(id>=owners_.size()||!allowed.count(owners_[id]))continue;
                uint32_t owner=owners_[id];const auto& t=rt.renderScene.obj[id];
                auto& b=bounds[owner];b.add(t.a);b.add(t.b);b.add(t.c);
                area[owner]+=.5*length(cross(t.b-t.a,t.c-t.a));
            }
            for(const auto& kv:bounds){
                auto c=allowed.at(kv.first);c.lo=kv.second.lo;c.hi=kv.second.hi;
                if(kv.second.uncertain||area[kv.first]<=0||!finite(p.normal))continue;
                patches_.push_back({c,{p.normal*float(p.offset),p.normal,true,p.side},area[kv.first]});
                indexed.insert(kv.first);
            }
        }
        // Non-indexed authored flat receivers are still supported. Do not
        // accept arbitrary curved objects or bypass the existing permission.
        for(const auto& c:catalogue_)if(!indexed.count(c.object)){
            const auto& o=rt.objects[int(c.object)-1];
            const auto& mat=rt.renderScene.mat[c.material];
            auto slabs=zreflect::extractSlab(rt.renderScene,o.firstTriangle,o.triangleCount,waterMaterial(mat),true);
            for(const auto& p:slabs){
                auto a=c;a.lo=p.bounds.lo;a.hi=p.bounds.hi;
                patches_.push_back({a,{p.normal*float(p.offset),p.normal,true,p.side},p.area});
            }
            if(slabs.empty()){
                auto p=planeFor(rt.renderScene,o);
                if(p.valid)patches_.push_back({c,p,1.});
            }
        }
        {std::set<uint32_t> objects;for(size_t i=0;i<patches_.size();++i){patches_[i].index=i;objects.insert(patches_[i].candidate.object);}curvedCount_=uint32_t(catalogue_.size()-objects.size());}
    }
    std::array<ReceiverBounds,maxReceivers> boundsCache_;
    struct EmitCache {size_t patch=std::numeric_limits<size_t>::max();uint32_t epoch=0;float sign=0;std::vector<uint32_t> ids;std::vector<float> vertices;};
    std::array<EmitCache,maxReceivers> emitCache_;
    // Receiver slots are bounded; a different patch invalidates the slot.
    const SourceBounds* cachedBounds(size_t slot,size_t patch,uint32_t source,Plane p){
        auto& cache=boundsCache_[slot];if(cache.patch!=patch){cache=ReceiverBounds{};cache.patch=patch;}
        auto found=cache.sources.find(source);if(found!=cache.sources.end())return &found->second;
        const auto& o=rt_.objects[int(source)-1];const size_t n=size_t(o.triangleCount),blocks=(n+blockSize-1)/blockSize;
        if(n>cacheBytesPerReceiver/sizeof(CachedBounds))return nullptr;
        const size_t bytes=n*sizeof(CachedBounds)+blocks*sizeof(Box);
        if(bytes>cacheBytesPerReceiver-cache.bytes)return nullptr;
        SourceBounds data;data.triangles.reserve(n);data.blocks.reserve(blocks);
        const auto& scene=rt_.renderScene;
        for(size_t j=0;j<n;++j){const auto& tri=scene.obj[size_t(o.firstTriangle)+j];const Box b=mirroredBox(tri.mn,tri.mx,p);
            const float a=dot(tri.a-p.p,p.n),d=dot(tri.b-p.p,p.n),e=dot(tri.c-p.p,p.n);
            data.triangles.push_back({b,std::min({a,d,e}),std::max({a,d,e})});
            if(j%blockSize==0)data.blocks.push_back(b);else extendBox(data.blocks.back(),b);
        }
        cache.bytes+=bytes;return &cache.sources.emplace(source,std::move(data)).first->second;
    }
    std::vector<std::array<float,3>> light_;std::vector<uint32_t> lightStamp_;
    // Immutable inputs to rankOne are built once by the Session constructor.
    // History stays on the render thread; the worker gets a copied snapshot.
    struct RankedSource {uint32_t id;double distance2;std::vector<size_t> blocks;};
    struct RankedReceiver {
        size_t patch=0;std::vector<RankedSource> sources;
        uint64_t visits=0,objects=0;
    };
    struct RankPreparation final:lt2::OpticalResult {
        std::shared_ptr<const Session> owner;
        std::shared_ptr<const PoseLocks> locks;
        Camera camera{};int w=0,h=0;
        std::vector<RankedReceiver> receivers;
    };
    std::vector<size_t> lastAdmitted_,providerPatches_;
    bool lastAtomicPanelField_=false;
    std::shared_ptr<const PoseLocks> providerLocks_;
    std::weak_ptr<const lt2::OpticalProvider> providerCache_;
    uint32_t epoch_=1,frame_=0;float day_=-1;V sun_{};
    uint64_t shadowSerial_=0;const float* shadowData_=nullptr;
    std::array<float,16> key_{};bool cacheValid_=false;EscargotPacketBuild cached_;Metrics cachedMetrics_;
    float shade(V p,V n,const ShadowMap& sh)const{
        V q=p-sh.base;float shadow=1;
        const int width=shadowWidth(sh);
        if(day_>0.f&&sh.size>0&&width>0&&sh.span>0&&sh.d.size()==size_t(width)*sh.size){
            float scale=float(sh.size)/(2*sh.span);
            const float sx=dot(q,sh.right)*scale+width*.5f,sy=dot(q,sh.up)*scale+sh.size*.5f;
            if(std::isfinite(sx)&&std::isfinite(sy)&&sx>=0&&sy>=0&&sx<width&&sy<sh.size){
                const V projection=dot(sh.projectionDirection,sh.projectionDirection)>.5f?sh.projectionDirection:norm(cross(sh.up,sh.right));
                const int x=int(std::floor(sx)),y=int(std::floor(sy));
                shadow=sh.dist-dot(q,projection)<=sh.d[size_t(y)*width+x]+.045f?1.f:.22f;
            }
        }
        return .16f+.34f*day_+.50f*day_*sat(dot(norm(n),sun_))*shadow;
    }
    uint32_t probe(const Candidate& r,Plane plane,const Camera& cam,int x,int y,int w,int h,uint32_t limit,Metrics& m){
        const auto& s=rt_.renderScene;Ray ray=screenRay(cam,x,y,w,h);
        HitSample hit;float low=.08f/std::max(1e-6f,dot(ray.d,cam.f));uint32_t previous=0xffffffffu;
        bool reached=false;
        for(int k=0;k<4&&m.rays<limit;++k){++m.rays;if(!trace_->closest(ray,low,hit,previous))return 0;
            if(hit.object==r.object&&std::abs(dot(hit.p-plane.p,plane.n))<.003f){reached=true;break;}
            if(transmission(s.mat[s.obj[hit.primitive].mat])<.01f)return 0;
            low=hit.depth;previous=hit.primitive;}
        if(!reached)return 0;
        ray={hit.p,reflect(ray.d,plane.n)};
        low=std::max(1e-5f,8.f*std::numeric_limits<float>::epsilon()*std::max(1.f,length(hit.p)));previous=0xffffffffu;
        uint32_t first=0;
        for(int k=0;k<8&&m.rays<limit;++k){++m.rays;if(!trace_->closest(ray,low,hit,previous))break;
            if(hit.object!=r.object){auto& a=seen_[r.object][hit.object];a.last=frame_;a.hits=std::min(a.hits+1,1024u);if(!first)first=hit.object;}
            if(transmission(s.mat[s.obj[hit.primitive].mat])<.001f)break;
            low=hit.depth;previous=hit.primitive;}
        return first;
    }
    void discover(const Candidate& r,Plane plane,const Camera& cam,int w,int h,uint32_t limit,Metrics& m){
        // Stratified discovery; unused budget is spent on mixed or zero cells.
        uint32_t seedLimit=m.rays+(limit-m.rays)*2/3;
        uint32_t v[5][5]{};
        const Rect b=r.bounds;
        auto x=[&](float i){return b.x+std::clamp(int(i*b.w/5.f),0,b.w-1);};
        auto y=[&](float i){return b.y+std::clamp(int(i*b.h/5.f),0,b.h-1);};
        float phase=gpuResident_?.5f:float(frame_%5)*.12f+.20f;
        for(int j=0;j<5&&m.rays<seedLimit;++j)for(int i=0;i<5&&m.rays<seedLimit;++i)
            v[j][i]=probe(r,plane,cam,x(i+phase),y(j+phase),w,h,seedLimit,m);
        for(int pass=0;pass<2;++pass)for(int j=0;j<4&&m.rays<limit;++j)for(int i=0;i<4&&m.rays<limit;++i){
            bool mixed=v[j][i]!=v[j][i+1]||v[j][i]!=v[j+1][i]||v[j][i]!=v[j+1][i+1];
            bool zero=!v[j][i]&&!v[j][i+1]&&!v[j+1][i]&&!v[j+1][i+1];
            if((pass==0&&mixed)||(pass==1&&zero)){++m.mini;probe(r,plane,cam,x(i+phase+.5f),y(j+phase+.5f),w,h,limit,m);}
        }
        if(!gpuResident_){auto& a=seen_[r.object];for(auto it=a.begin();it!=a.end();)if(frame_-it->second.last>64)it=a.erase(it);else ++it;}
    }
    void appendProjectedTriangle(EscargotPacketBuild& plan,const TriangleRef& ref,Plane p,const Camera& c,const ShadowMap& sh,Metrics& m){
        const auto& t=rt_.renderScene.obj[ref.id];const auto& mat=rt_.renderScene.mat[t.mat];
        V pos[]={t.a,t.b,t.c},uv[]={t.uv0,t.uv1,t.uv2},n[]={t.n0,t.n1,t.n2};
        if(lightStamp_[ref.id]!=epoch_){
            for(int k=0;k<3;++k)light_[ref.id][k]=shade(pos[k],n[k],sh);
            lightStamp_[ref.id]=epoch_;m.lightingSamples+=3;
        }
        const float sign=dot(c.eye-p.p,p.n)>=0?1.f:-1.f;
        for(int k=0;k<3;++k){
            // Camera-independent mirrored world position; VS performs the exact clip transform.
            const V q=mirror(pos[k],p);
            const float data[]={q.x,q.y,q.z,1.f,
                uv[k].x,uv[k].y,light_[ref.id][k],float(t.mat),opacity(mat),sign*dot(pos[k]-p.p,p.n)-.0001f};
            plan.projectedVertices.insert(plan.projectedVertices.end(),std::begin(data),std::end(data));
        }
    }
    // ZE2: traverse each source node once for up to eight atlas tiles.
    // Keys remain per reflected eye. No image, side test or history is shared.
    struct TileKey {
        double distance2;
        size_t index;
        uint32_t id;
        bool prior;
        bool operator<(const TileKey& other)const{
            if(prior!=other.prior)return !prior;
            return distance2==other.distance2?id>other.id:distance2>other.distance2;
        }
    };
    struct TileQueue {
        std::vector<TileKey> keys;
        uint32_t visits=0;
        size_t take(){
            std::pop_heap(keys.begin(),keys.end());
            auto index=keys.back().index;
            keys.pop_back();
            return index;
        }
    };
    static constexpr size_t tileBatch=8;
    using TileQueues=std::array<TileQueue,tileBatch>;
    static Camera reflectedCamera(Camera c,Plane p){
        c.eye=mirror(c.eye,p);
        auto reflectBasis=[&](V v){return v-p.n*(2.f*dot(v,p.n));};
        c.f=reflectBasis(c.f);c.r=reflectBasis(c.r);c.u=reflectBasis(c.u);
        return c;
    }
    void prepareTiles(const Camera& c,int w,int h,const std::vector<ReceiverPatch>& admitted,
                      size_t first,TileQueues& queues,const std::vector<unsigned char>& held)const{
        using Lanes=std::array<unsigned,tileBatch>;
        Lanes lanes{};size_t activeCount=0;
        std::array<const LockedSources*,tileBatch> history{};
        std::vector<PreparedFootprint<V>> wide;
        wide.reserve(tileBatch);
        const size_t count=std::min(tileBatch,admitted.size()-first);
        const float margin=float(std::clamp(std::min(w,h)/48,8,24));
        for(size_t i=0;i<count;++i){
            const auto& patch=admitted[first+i];
            const auto found=locked_.find(patch.index);
            if(found!=locked_.end())history[i]=&found->second;
            wide.emplace_back(reflectedCamera(c,patch.plane),guardRect(patch.candidate.bounds,w,h),w,h,margin);
            if(!held[first+i])lanes[activeCount++]=unsigned(i);
            queues[i].keys.clear();queues[i].visits=0;
        }
        const auto visit=[&](auto&& recurse,size_t node,const Lanes& active,size_t n)->void{
            const auto& b=sourceIndex_[node];
            Lanes visible{};
            size_t used=0;
            for(size_t j=0;j<n;++j){
                unsigned lane=active[j];++queues[lane].visits;
                if(!wide[lane].outside(b.box))visible[used++]=lane;
            }
            if(!used)return;
            if(!b.leaf){
                recurse(recurse,b.left,visible,used);
                recurse(recurse,b.right,visible,used);
                return;
            }
            for(size_t j=b.begin;j<b.end;++j){
                const auto index=sourceOrder_[j];
                const auto& source=sources_[index];
                for(size_t k=0;k<used;++k){
                    unsigned lane=visible[k];
                    double d=opticalDistanceSquared(wide[lane].eye,{source.lo,source.hi});
                    if(!std::isfinite(d))d=std::numeric_limits<double>::infinity();
                    const bool prior=history[lane]&&history[lane]->count(source.id);
                    queues[lane].keys.push_back({d,index,source.id,prior});
                }
            }
        };
        if(activeCount&&!sourceIndex_.empty())visit(visit,0,lanes,activeCount);
        for(size_t i=0;i<count;++i)std::make_heap(queues[i].keys.begin(),queues[i].keys.end());
    }
    // Rank geometry using only immutable catalogue data and explicit history.
    // The original per-block visibility and lock margin are unchanged.
    // Packet traversal for complete atomic sources: no heap and no distance
    // evaluation at leaves. Each lane preserves scalar DFS leaf order.
    using IndexPacket=std::array<std::vector<size_t>,tileBatch>;
    void prepareCompleteIndices(const Camera& c,int w,int h,const std::vector<ReceiverPatch>& admitted,
                                size_t first,const std::vector<unsigned char>& complete,
                                IndexPacket& lists,std::array<uint32_t,tileBatch>& visits)const{
        using Lanes=std::array<unsigned,tileBatch>;
        Lanes lanes{};size_t active=0;
        std::vector<PreparedFootprint<V>> wide;wide.reserve(tileBatch);
        const size_t count=std::min(tileBatch,admitted.size()-first);
        const float margin=float(std::clamp(std::min(w,h)/48,8,24));
        for(size_t i=0;i<count;++i){
            const auto& patch=admitted[first+i];
            wide.emplace_back(reflectedCamera(c,patch.plane),guardRect(patch.candidate.bounds,w,h),w,h,margin);
            lists[i].clear();visits[i]=0;
            if(complete[first+i])lanes[active++]=unsigned(i);
        }
        const auto visit=[&](auto&& recurse,size_t id,const Lanes& incoming,size_t n)->void{
            const auto& node=sourceIndex_[id];Lanes visible{};size_t used=0;
            for(size_t i=0;i<n;++i){const unsigned lane=incoming[i];++visits[lane];
                if(!wide[lane].outside(node.box))visible[used++]=lane;}
            if(!used)return;
            if(node.leaf){
                for(size_t i=0;i<used;++i){auto& dst=lists[visible[i]];
                    dst.insert(dst.end(),sourceOrder_.begin()+node.begin,sourceOrder_.begin()+node.end);}
            }else{recurse(recurse,node.left,visible,used);recurse(recurse,node.right,visible,used);}
        };
        if(active&&!sourceIndex_.empty())visit(visit,0,lanes,active);
    }
    RankedReceiver rankOne(const Camera& c,int w,int h,const ReceiverPatch& patch,
                           const LockedSources& locks,bool optimized,uint32_t smallQuota=0,TileQueue* tile=nullptr,bool complete=false,
                           const std::vector<size_t>* packet=nullptr,uint32_t packetVisits=0)const{
        RankedReceiver result;result.patch=patch.index;
        const auto& a=patch.candidate;const auto p=patch.plane;
        const Rect footprint=guardRect(a.bounds,w,h);
        const Camera reflected=reflectedCamera(c,p);
        const V sideNormal=p.n*(dot(c.eye-p.p,p.n)>=0?1.f:-1.f);
        const float margin=float(std::clamp(std::min(w,h)/48,8,24));
        const PreparedFootprint<V> narrow(reflected,footprint,w,h,2.f),wide(reflected,footprint,w,h,margin);
        const auto outside=[&](const Box& box,bool locked){
            return optimized?(locked?wide:narrow).outside(box):
                outsideFootprint(box,reflected,footprint,w,h,locked?margin:2.f);
        };
        const auto onSide=[&](Box box){
            const V support{sideNormal.x>=0?box.hi.x:box.lo.x,sideNormal.y>=0?box.hi.y:box.lo.y,sideNormal.z>=0?box.hi.z:box.lo.z};
            return dot(support-p.p,sideNormal)>=-.001f;
        };
        Metrics m;std::vector<size_t> indices;
        if(packet)m.indexVisits=packetVisits;
        else if(tile)m.indexVisits=tile->visits;
        else if(!sourceIndex_.empty()){
            if(optimized)queryPreparedIndex(0,wide,indices,m);
            else queryIndex(0,reflected,footprint,w,h,indices,m,margin);
        }
        // For cropped small receivers, rank nearest sources first and stop
        // inspecting new distant blocks when their per-tile quota is covered.
        // Old locked sources always get inspected, preserving the history policy.
        if(smallQuota&&!tile&&!complete){
            std::vector<TileKey> keys;keys.reserve(indices.size());
            for(size_t i:indices){
                const auto& source=sources_[i];
                double d=opticalDistanceSquared(reflected.eye,{source.lo,source.hi});
                if(!std::isfinite(d))d=std::numeric_limits<double>::infinity();
                keys.push_back({d,i,source.id,locks.count(source.id)!=0});
            }
            std::sort(keys.begin(),keys.end(),[](const TileKey& a,const TileKey& b){return b<a;});
            for(size_t i=0;i<keys.size();++i)indices[i]=keys[i].index;
        }
        uint32_t availableCost=0;
        const auto& candidateIndices=packet?*packet:indices;
        const size_t candidates=tile?tile->keys.size():candidateIndices.size();
        for(size_t j=0;j<candidates;++j){
            const double cachedDistance=tile?tile->keys.front().distance2:0.;
            const size_t index=tile?tile->take():candidateIndices[j];
            const auto& source=sources_[index];if(source.id==a.object)continue;++m.testedObjects;
            const auto found=locks.find(source.id);
            const auto* previous=found==locks.end()?nullptr:&found->second;
            if(!complete&&smallQuota&&!previous&&availableCost>=smallQuota+32u)break;
            const Box box{source.lo,source.hi};
            if(!onSide(box)||outside(box,previous!=nullptr))continue;
            const double distance2=tile?cachedDistance:opticalDistanceSquared(reflected.eye,box);
            if(!std::isfinite(distance2))continue;
            std::vector<size_t> visibleBlocks;
            const auto& blocks=blocksFor(source.id);
            auto lockIt=previous?previous->begin():std::vector<uint32_t>::const_iterator{};
            for(size_t i=0;i<blocks.size();++i){
                const auto& block=blocks[i];
                if(previous)while(lockIt!=previous->end()&&*lockIt<block.draw.first)++lockIt;
                const bool wasLocked=previous&&lockIt!=previous->end()&&*lockIt==block.draw.first;
                if(onSide(block.bounds)&&!outside(block.bounds,wasLocked)){
                    visibleBlocks.push_back(i);
                    if(smallQuota&&!complete){availableCost=std::min(smallQuota+32u,availableCost+escargotResidentWidth(block.draw.count));
                        if(!complete&&!previous&&availableCost>=smallQuota+32u)break;}
                }
            }
            if(!visibleBlocks.empty())result.sources.push_back({source.id,distance2,std::move(visibleBlocks)});
        }
        // The small geode index is queried independently of distance cutoffs
        // and tile queues. The same side and footprint tests still apply.
        if(ze2_&&geodeProtection_&&!geodeIndex_.empty()){
            std::vector<size_t> indices;queryGeodes(0,wide,indices,m);
            std::set<uint32_t> present;
            for(const auto& item:result.sources)if(geodeSource_[item.id])present.insert(item.id);
            for(size_t index:indices){
                const auto& source=sources_[index];
                if(source.id==a.object||present.count(source.id))continue;
                ++m.testedObjects;
                const auto previous=locks.find(source.id);
                const bool locked=previous!=locks.end();
                const Box box{source.lo,source.hi};
                if(!onSide(box)||outside(box,locked))continue;
                const double distance2=opticalDistanceSquared(reflected.eye,box);
                if(!std::isfinite(distance2))continue;
                std::vector<size_t> blocks;
                for(size_t i=0;i<blocksFor(source.id).size();++i){
                    const auto& block=blocksFor(source.id)[i];
                    const bool wasLocked=locked&&std::binary_search(previous->second.begin(),previous->second.end(),block.draw.first);
                    if(onSide(block.bounds)&&!outside(block.bounds,wasLocked))blocks.push_back(i);
                }
                if(!blocks.empty()){result.sources.push_back({source.id,distance2,std::move(blocks)});present.insert(source.id);}
            }
        }
        result.visits=m.indexVisits;result.objects=m.testedObjects;return result;
    }
    // 008C: keep already selected source blocks stable under the same hard budget.
    // The 120000 limit counts padded GPU triangles, not rays.
    void buildAdaptive(const Camera& c,int w,int h,const std::vector<ReceiverPatch>& admitted,
                       EscargotPacketBuild& plan,Metrics& m,bool optimized,const RankPreparation* prepared){
        using Clock=std::chrono::steady_clock;
        auto stage=Clock::now();
        auto ms=[](Clock::time_point a){return std::chrono::duration<double,std::milli>(Clock::now()-a).count();};
        const auto& s=rt_.renderScene;
        struct AlphaBlock{EscargotResidentBlock block;float depth;};
        struct ReceiverWork{
            Camera reflected;Rect footprint;V sideNormal;
            std::vector<EscargotResidentBlock> solid;
            std::vector<AlphaBlock> alpha;
            LockedBlocks next;
            uint32_t count=0,cost=0,opaqueCount=0,alphaCount=0;
        };
        struct Work{
            size_t slot;uint32_t id;double distance2;
            std::vector<size_t> visibleBlocks;
            bool priorBlocksVisible=false,priorBlockRetained=false,priorBlockCutoff=false,prior=false;
            const std::vector<uint32_t>* priorBlocks=nullptr;
            uint32_t spiralHits=0;
        };
        std::vector<ReceiverWork> work(admitted.size());
        std::vector<Work> ranked;
        const auto previousSourceBlocks=[&](size_t slot,uint32_t sourceId)->const std::vector<uint32_t>*{
            const auto receiver=locked_.find(admitted[slot].index);
            if(receiver==locked_.end())return nullptr;
            const auto source=receiver->second.find(sourceId);
            return source==receiver->second.end()?nullptr:&source->second;
        };
        static const LockedSources emptyLocks;
        const bool compatible=prepared&&prepared->owner.get()==this&&prepared->w==w&&prepared->h==h&&
            lt2::sameCamera(prepared->camera,c);
        // In a dense field of mirrors the first four layers are storage
        // slots, not a reason to exchange almost the entire source set.
        const auto mirrorPanel=[&](const ReceiverPatch& patch){
            const auto& a=patch.candidate;
            const auto& mat=s.mat[a.material];
            const auto n=rt_.objects[int(a.object)-1].triangleCount;
            return n>=1&&n<=2&&!waterMaterial(mat)&&transmission(mat)<.10f&&a.polished;
        };
        const bool panelField=ze2_&&trace_&&admitted.size()>maxReceivers&&
            std::count_if(admitted.begin(),admitted.end(),mirrorPanel)>=8;
        lastAtomicPanelField_=panelField&&atomicSources_;
        // A pool in a primary layer must not toggle the entire field back
        // to the old 75/25 split. Reserve at least 23232 for other primaries.
        constexpr uint32_t panelLimit=1536;
        static_assert(panelLimit*64u<=triangleBudget,"panel budget");
        std::array<uint32_t,maxReceivers> primaryLimits{};
        if(panelField&&!atomicSources_){
            uint32_t other=0;
            for(size_t k=0;k<maxReceivers;++k){
                if(mirrorPanel(admitted[k]))primaryLimits[k]=panelLimit;
                else ++other;
            }
            if(other){
                const uint32_t reserved=panelLimit*(uint32_t(admitted.size())-other);
                for(auto& limit:primaryLimits)if(!limit)limit=(triangleBudget-reserved)/other;
            }
        }
        // Keep the legacy plan unchanged unless atomic ZE2 is explicitly enabled.
        // Redistribute the existing padded budget by projected receiver area.
        const bool measuredBudget=ze2_&&budget_.enabledForPlanning();
        uint32_t activeBudget=measuredBudget?std::min(budget_.limit(),ze2MaxBudget_):triangleBudget;
        if(panelField&&atomicSources_&&!measuredBudget){
            // Start at the economical tier; allow escalation only when groups cannot fit.
            activeBudget=ze2AutoBudget_?std::min(triangleBudget,ze2MaxBudget_):ze2MaxBudget_;
        }
        std::vector<uint32_t> adaptiveLimits(admitted.size());
        if(panelField&&atomicSources_){
            // The cap is opt-in. Actual allocation remains bounded by demand.
            uint32_t remaining=activeBudget;
            double sum=0.;
            std::vector<double> weights(admitted.size());
            for(size_t k=0;k<admitted.size();++k){
                const bool mirror=mirrorPanel(admitted[k]);
                adaptiveLimits[k]=std::min(remaining,mirror?512u:4096u);
                remaining-=adaptiveLimits[k];
                const auto& b=admitted[k].candidate.bounds;
                weights[k]=std::sqrt(std::max(1.,double(b.w)*b.h));
                sum+=weights[k];
            }
            const uint32_t available=remaining;
            for(size_t k=0;k<admitted.size();++k){
                const uint32_t share=std::min(remaining,uint32_t(double(available)*weights[k]/sum));
                adaptiveLimits[k]+=share;remaining-=share;
            }
            for(size_t k=0;remaining&&k<adaptiveLimits.size();++k,--remaining)++adaptiveLimits[k];
        }
        const auto slotLimit=[&](size_t k){
            if(panelField&&atomicSources_)return adaptiveLimits[k];
            return k<maxReceivers?primaryLimits[k]:panelLimit;
        };
        const auto atomicSlot=[&](size_t k){return atomicSources_&&panelField&&mirrorPanel(admitted[k]);};
        std::vector<std::map<uint32_t,uint32_t>> discovered(admitted.size());
        std::vector<unsigned char> held(admitted.size());
        std::vector<const Anchor*> selectedAnchors(admitted.size());
        if(!temporal_)anchors_.clear();
        else{
            for(auto it=anchors_.begin();it!=anchors_.end();){
                if(!locked_.count(it->first))it=anchors_.erase(it);
                else ++it;
            }
            for(size_t k=0;k<admitted.size();++k)if(mirrorPanel(admitted[k])||polishedMirror(admitted[k])){
                if(atomicSlot(k))continue;
                selectedAnchors[k]=stableAnchor(admitted[k],c,w);
                held[k]=selectedAnchors[k]!=nullptr;
            }
        }
        lastAdmitted_.clear();lastAdmitted_.reserve(admitted.size());
        TileQueues queues;
        IndexPacket completeIndices;
        std::array<uint32_t,tileBatch> completeVisits{};
        std::vector<unsigned char> completeLanes(admitted.size());
        for(size_t k=0;k<admitted.size();++k)completeLanes[k]=atomicSlot(k)&&!held[k];
        for(size_t k=0;k<admitted.size();++k){
            if(optimized&&lastAtomicPanelField_&&k%tileBatch==0)
                prepareCompleteIndices(c,w,h,admitted,k,completeLanes,completeIndices,completeVisits);
            const auto& patch=admitted[k];const auto& a=patch.candidate;const auto p=patch.plane;auto& rw=work[k];
            lastAdmitted_.push_back(patch.index);
            rw.footprint=guardRect(a.bounds,w,h);rw.reflected=c;rw.reflected.eye=mirror(c.eye,p);
            auto reflectBasis=[&](V v){return v-p.n*(2.f*dot(v,p.n));};
            rw.reflected.f=reflectBasis(c.f);rw.reflected.r=reflectBasis(c.r);rw.reflected.u=reflectBasis(c.u);
            rw.sideNormal=p.n*(dot(c.eye-p.p,p.n)>=0?1.f:-1.f);
            if(ze2_&&optimized&&!atomicSources_&&k>=maxReceivers&&(k-maxReceivers)%tileBatch==0)
                prepareTiles(c,w,h,admitted,k,queues,held);
            if(held[k])continue;
            const auto found=locked_.find(patch.index);
            const auto& locks=found==locked_.end()?emptyLocks:found->second;
            const RankedReceiver* ready=nullptr;
            if(!(panelField&&atomicSources_)&&!atomicSlot(k)&&(!panelField||slotLimit(k)!=panelLimit)&&compatible&&prepared->locks&&(!atlas_||k<maxReceivers)){
                const auto old=prepared->locks->find(patch.index);
                const auto& preparedLocks=old==prepared->locks->end()?emptyLocks:old->second;
                if(preparedLocks==locks)for(const auto& item:prepared->receivers)
                    if(item.patch==patch.index){ready=&item;break;}
            }
            RankedReceiver fallback;
            if(!ready){const uint32_t quota=panelField?slotLimit(k):atlas_&&k>=maxReceivers?(activeBudget/4)/uint32_t(admitted.size()-maxReceivers):0;
                TileQueue* tile=nullptr;
                if(ze2_&&optimized&&!atomicSources_&&quota&&k>=maxReceivers){
                    const size_t lane=(k-maxReceivers)%tileBatch;
                    tile=&queues[lane];
                }
                const bool packet=optimized&&completeLanes[k];
                fallback=rankOne(c,w,h,patch,locks,optimized,quota,tile,atomicSlot(k),
                    packet?&completeIndices[k%tileBatch]:nullptr,packet?completeVisits[k%tileBatch]:0);ready=&fallback;}
            else ++m.asyncRankHits;
            m.indexVisits+=ready->visits;m.testedObjects+=ready->objects;
            if(ready==&fallback){
                for(auto& item:fallback.sources)ranked.push_back({k,item.id,item.distance2,std::move(item.blocks),false,false,false});
            }else{
                for(const auto& item:ready->sources)ranked.push_back({k,item.id,item.distance2,item.blocks,false,false,false});
            }
        }
        const auto previousBlocks=[&](const Work& item)->const std::vector<uint32_t>*{
            return item.priorBlocks;
        };
        const auto wasSelectedLastFrame=[&](const Work& item){return previousBlocks(item)!=nullptr;};
        for(auto& item:ranked){item.priorBlocks=previousSourceBlocks(item.slot,item.id);item.prior=item.priorBlocks!=nullptr;}
        std::stable_sort(ranked.begin(),ranked.end(),[&](const Work& a,const Work& b){
            const bool aLocked=a.prior,bLocked=b.prior;
            if(aLocked!=bLocked)return aLocked;
            return opticalDistanceLess(a.distance2,admitted[a.slot].index,a.id,
                                       b.distance2,admitted[b.slot].index,b.id);
        });
        m.rankMs+=ms(stage);stage=Clock::now();

        uint32_t globalCost=0,baseCost=0;
        const bool extra=atlas_&&admitted.size()>maxReceivers;
        // Reserve one quarter of the total padded work for the small receivers.
        const uint32_t baseLimit=extra?activeBudget*3/4:activeBudget;
        const uint32_t extraLimit=extra?(activeBudget-baseLimit)/uint32_t(admitted.size()-maxReceivers):0;
        const auto fits=[&](size_t slot,uint32_t padded){
            const uint32_t cap=activeBudget;
            if(globalCost>cap||padded>cap-globalCost)return false;
            if(panelField)return work[slot].cost<=slotLimit(slot)&&padded<=slotLimit(slot)-work[slot].cost;
            if(!extra)return true;
            return slot<maxReceivers?(baseCost<=baseLimit&&padded<=baseLimit-baseCost):
                (work[slot].cost<=extraLimit&&padded<=extraLimit-work[slot].cost);
        };
        const auto appendBlock=[&](ReceiverWork& rw,uint32_t sourceId,const ResidentSourceBlock& sourceBlock){
            const uint32_t padded=escargotResidentWidth(sourceBlock.draw.count);
            if(sourceBlock.alpha){
                const auto& triangle=s.obj[sourceBlock.draw.first];
                rw.alpha.push_back({sourceBlock.draw,
                    dot((triangle.a+triangle.b+triangle.c)/3.f-rw.reflected.eye,rw.reflected.f)});
                rw.alphaCount+=sourceBlock.draw.count;
            }else{
                rw.solid.push_back(sourceBlock.draw);
                rw.opaqueCount+=sourceBlock.draw.count;
            }
            rw.count+=sourceBlock.draw.count;
            rw.cost+=padded;
            globalCost+=padded;
            if(size_t(&rw-work.data())<maxReceivers)baseCost+=padded;
            rw.next[sourceId].push_back(sourceBlock.draw.first);
        };

        // Reproject the same immutable geometry using the current reflected
        // camera. Depth sorting and atlas placement still run every frame.
        for(size_t k=0;k<held.size();++k)if(held[k]){
            for(const auto& ref:selectedAnchors[k]->blocks){
                const auto& blocks=blocksFor(ref.first);
                const auto& block=blocks[ref.second];
                if(fits(k,escargotResidentWidth(block.draw.count)))
                    appendBlock(work[k],ref.first,block);
            }
            m.lockedKept+=uint32_t(work[k].next.size());
        }

        // Optional ZE2 experiment. A nearby bounding box can fill an atlas
        // quota without contributing a single pixel. Reserve actual ray hits
        // first, then reuse the existing locks and distance ranking.
        if(ze2_&&trace_){
            const auto begin=Clock::now();
            // Reserve samples only for actual eligible mirror panels. Allocate
            // by screen area, in complete rounds across the panel triangles.
            std::vector<int> samplePoints(admitted.size(),0),sampleStep(admitted.size(),0);
            std::vector<double> sampleWeight(admitted.size(),0.);
            if(atomicSources_){
                unsigned spare=rayBudget;
                for(size_t k=0;k<admitted.size();++k){
                    if(held[k]||!mirrorPanel(admitted[k]))continue;
                    const auto& a=admitted[k].candidate;
                    const int n=rt_.objects[int(a.object)-1].triangleCount;
                    sampleStep[k]=n;
                    sampleWeight[k]=std::sqrt(std::max(1.,double(a.bounds.w)*a.bounds.h));
                    const unsigned base=unsigned(n)*2u;
                    if(spare>=base){samplePoints[k]=2;spare-=base;}
                }
                while(spare){
                    size_t best=admitted.size();double score=-1.;
                    for(size_t k=0;k<admitted.size();++k){
                        const int n=sampleStep[k];
                        if(!n||unsigned(n)>spare||(samplePoints[k]+1)*n>12)continue;
                        const double q=sampleWeight[k]/double(samplePoints[k]+1);
                        if(q>score){best=k;score=q;}
                    }
                    if(best==admitted.size())break;
                    ++samplePoints[best];spare-=unsigned(sampleStep[best]);
                }
            }
            // The spiral coefficients depend only on sample count, never on
            // receiver geometry. Compute once per count and reuse across panels.
            struct SpiralPoint{float x,y,z,scale;};
            std::array<std::array<SpiralPoint,12>,13> spiralPoints{};
            std::array<bool,13> spiralReady{};
            const auto coefficients=[&](int count)->const std::array<SpiralPoint,12>&{
                auto& row=spiralPoints[size_t(count)];
                if(!spiralReady[size_t(count)]){
                    for(int j=0;j<count;++j){
                        const float angle=2.39996323f*j;
                        const float x=std::cos(angle),y=std::cos(angle+2.0943951f),z=-x-y;
                        const float radius=.9f*std::sqrt(float(j)/float(std::max(1,count-1)));
                        const float scale=radius/(-3.f*std::min({x,y,z}));
                        row[size_t(j)]={x,y,z,scale};
                    }
                    spiralReady[size_t(count)]=true;
                }
                return row;
            };
            for(size_t k=0;k<admitted.size()&&m.rays<rayBudget;++k){
                if(held[k])continue;
                const auto& patch=admitted[k];
                const auto& a=patch.candidate;
                const auto& object=rt_.objects[int(a.object)-1];
                const auto& material=s.mat[a.material];
                if(object.triangleCount<1||object.triangleCount>2||waterMaterial(material)||
                   transmission(material)>=.10f||material.metallic<.8f)continue;
                auto& rw=work[k];
                const int points=atomicSources_?samplePoints[k]:12/object.triangleCount;
                for(int sample=0;sample<points*object.triangleCount&&m.rays<rayBudget;++sample){
                    const uint32_t primitive=uint32_t(object.firstTriangle+sample%object.triangleCount);
                    const auto& t=s.obj[primitive];
                    // Stable centre-out spiral in barycentric coordinates.
                    // Stretch each spoke to the corresponding triangle edge.
                    const int j=sample/object.triangleCount;
                    const auto& q=coefficients(points)[size_t(j)];
                    const float x=q.x,y=q.y,z=q.z,scale=q.scale;
                    const V pos=t.a*(1.f/3+x*scale)+t.b*(1.f/3+y*scale)+t.c*(1.f/3+z*scale);
                    if(std::abs(dot(pos-patch.plane.p,patch.plane.n))>.003f)continue;
                    const V delta=pos-c.eye;
                    const float depth=dot(delta,c.f);
                    if(depth<.08f)continue;
                    if(atomicSlot(k)&&(std::abs(dot(delta,c.r))>depth*c.tanHalf||
                       std::abs(dot(delta,c.u))*c.aspect>depth*c.tanHalf))continue;
                    const Ray ray{pos,reflect(norm(delta),patch.plane.n)};
                    HitSample hit;
                    ++m.rays;
                    if(!trace_->closest(ray,.0005f,hit,primitive)||!hit.object||hit.object==a.object)continue;
                    if(atomicSlot(k)){++discovered[k][hit.object];continue;}
                    const auto& blocks=blocksFor(hit.object);
                    auto it=std::upper_bound(blocks.begin(),blocks.end(),hit.primitive,
                        [](uint32_t id,const ResidentSourceBlock& b){return id<b.draw.first;});
                    if(it==blocks.begin())continue;
                    --it;
                    if(hit.primitive-it->draw.first>=it->draw.count||!fits(k,escargotResidentWidth(it->draw.count)))continue;
                    auto& ids=rw.next[hit.object];
                    if(std::find(ids.begin(),ids.end(),it->draw.first)!=ids.end())continue;
                    appendBlock(rw,hit.object,*it);
                }
            }
            m.discoverMs+=ms(begin);
            stage=Clock::now();
        }

        if(atomicSources_){
            const auto hits=[&](const Work& item)->uint32_t{
                if(!atomicSlot(item.slot))return 0;
                const auto& d=discovered[item.slot];const auto it=d.find(item.id);
                return it==d.end()?0:it->second;
            };
            // Cache immutable hit counts once rather than searching maps per comparison.
            for(auto& item:ranked)item.spiralHits=hits(item);
            // Prefer still-visible sources from the previous frame. Small spiral samples can
            // change hit counts with sub-pixel camera motion; replacing whole source
            // groups on every count change makes mirror reflections flicker.
            // New sources remain ranked by spiral hits, then deterministic optical distance.
            std::stable_sort(ranked.begin(),ranked.end(),[&](const Work& a,const Work& b){
                if(a.prior!=b.prior)return a.prior;
                if(a.spiralHits!=b.spiralHits)return a.spiralHits>b.spiralHits;
                return opticalDistanceLess(a.distance2,admitted[a.slot].index,a.id,
                                           b.distance2,admitted[b.slot].index,b.id);
            });
        }
        // Protect a bounded share for the exterior facets of the two geodes.
        // These are the authored low-detail planes, not a second sphere mesh.
        // Only already visibility-tested blocks are admitted.
        if(ze2_&&geodeProtection_&&!geodeIndex_.empty()){
            std::vector<const Work*> protectedSources;
            for(const auto& item:ranked)if(geodeSource_[item.id])protectedSources.push_back(&item);
            std::stable_sort(protectedSources.begin(),protectedSources.end(),[&](const Work* a,const Work* b){
                if((a->slot<maxReceivers)!=(b->slot<maxReceivers))return a->slot<maxReceivers;
                if(a->prior!=b->prior)return a->prior;
                return opticalDistanceLess(a->distance2,admitted[a->slot].index,a->id,
                                           b->distance2,admitted[b->slot].index,b->id);
            });
            GeodeReservation reservation(activeBudget,work.size());
            for(const auto* item:protectedSources){
                auto& rw=work[item->slot];if(rw.next.count(item->id))continue;
                const auto& blocks=blocksFor(item->id);uint64_t cost=0;
                for(size_t i:item->visibleBlocks)cost+=escargotResidentWidth(blocks[i].draw.count);
                if(cost>activeBudget||!fits(item->slot,uint32_t(cost))||!reservation.claim(item->slot,cost))continue;
                for(size_t i:item->visibleBlocks)appendBlock(rw,item->id,blocks[i]);
            }
        }
        // Reserve every still-visible block from the previous frame before
        // spending the remaining budget on newly visible geometry.
        for(auto& item:ranked){
            if(atomicSlot(item.slot))continue;
            const auto* lockedBlocks=previousBlocks(item);
            if(!lockedBlocks||lockedBlocks->empty())continue;
            const auto& blocks=blocksFor(item.id);
            const auto& seeded=work[item.slot].next;
            const auto seed=seeded.find(item.id);
            const size_t seedCount=seed==seeded.end()?0:seed->second.size();
            for(uint32_t first:*lockedBlocks){
                const auto found=std::lower_bound(blocks.begin(),blocks.end(),first,
                    [](const ResidentSourceBlock& block,uint32_t triangle){return block.draw.first<triangle;});
                if(found==blocks.end()||found->draw.first!=first)continue;
                const size_t blockIndex=size_t(found-blocks.begin());
                if(!std::binary_search(item.visibleBlocks.begin(),item.visibleBlocks.end(),blockIndex))continue;
                item.priorBlocksVisible=true;
                if(seedCount&&std::find(seed->second.begin(),seed->second.begin()+seedCount,first)!=seed->second.begin()+seedCount){
                    item.priorBlockRetained=true;
                    continue;
                }
                const uint32_t padded=escargotResidentWidth(found->draw.count);
                if(!fits(item.slot,padded)){
                    item.priorBlockCutoff=true;continue;
                }
                appendBlock(work[item.slot],item.id,*found);
                item.priorBlockRetained=true;
            }
        }
        for(const auto& item:ranked){
            if(item.priorBlockRetained)++m.sources;
            if(item.priorBlockCutoff){++m.budgetCutoffs;++m.distanceExcluded;++m.omitted;}
        }

        // Fill remaining capacity by deterministic optical distance. A locked
        // object keeps its old visible blocks if its newly exposed blocks do
        // not fit; an unlocked object remains atomic and is skipped as a whole.
        struct DeferredAtomic {const Work* item;uint32_t cost;};
        std::vector<DeferredAtomic> deferredAtomic;
        for(const auto& item:ranked){
            auto& receiverWork=work[item.slot];
            const bool locked=wasSelectedLastFrame(item);
            if(atomicSlot(item.slot)){
                if(receiverWork.next.count(item.id))continue;
                const auto& blocks=blocksFor(item.id);
                uint64_t cost=0;
                for(size_t i:item.visibleBlocks)cost+=escargotResidentWidth(blocks[i].draw.count);
                if(cost>ze2MaxBudget_){++m.budgetCutoffs;++m.omitted;continue;}
                if(!fits(item.slot,uint32_t(cost))){deferredAtomic.push_back({&item,uint32_t(cost)});continue;}
                for(size_t i:item.visibleBlocks)appendBlock(receiverWork,item.id,blocks[i]);
                continue;
            }
            const size_t oldSolid=receiverWork.solid.size(),oldAlpha=receiverWork.alpha.size();
            const uint32_t oldCount=receiverWork.count,oldCost=receiverWork.cost;
            const uint32_t oldOpaque=receiverWork.opaqueCount,oldTransparent=receiverWork.alphaCount;
            const uint32_t oldGlobal=globalCost,oldBase=baseCost;
            bool overflow=false;
            const auto& blocks=blocksFor(item.id);
            auto& selected=receiverWork.next[item.id];
            std::sort(selected.begin(),selected.end());
            // Prior blocks are in sorted order; new visible block
            // indices are unique. Search only the immutable retained prefix.
            const size_t retained=selected.size();
            for(size_t blockIndex:item.visibleBlocks){
                const auto& block=blocks[blockIndex];
                if(std::binary_search(selected.begin(),selected.begin()+retained,block.draw.first))continue;
                const uint32_t padded=escargotResidentWidth(block.draw.count);
                if(!fits(item.slot,padded)){
                    overflow=true;
                    if(panelField||locked||(extra&&item.slot>=maxReceivers))continue;
                    break;
                }
                appendBlock(receiverWork,item.id,block);
            }
            if(overflow){
                ++m.budgetCutoffs;++m.distanceExcluded;++m.omitted;
                if(!panelField&&!locked&&!(extra&&item.slot>=maxReceivers)){
                    receiverWork.solid.resize(oldSolid);receiverWork.alpha.resize(oldAlpha);
                    receiverWork.count=oldCount;receiverWork.cost=oldCost;
                    receiverWork.opaqueCount=oldOpaque;receiverWork.alphaCount=oldTransparent;
                    globalCost=oldGlobal;baseCost=oldBase;
                    if(retained)selected.resize(retained);
                    else receiverWork.next.erase(item.id);
                }
            }
            const auto selectedAfter=receiverWork.next.find(item.id);
            const bool hasSelection=selectedAfter!=receiverWork.next.end()&&!selectedAfter->second.empty();
            if(selectedAfter!=receiverWork.next.end()&&!hasSelection)receiverWork.next.erase(selectedAfter);
            if(hasSelection&&!item.priorBlockRetained)++m.sources;
            if(locked){
                if(hasSelection)++m.lockedKept;
                else if(item.priorBlocksVisible)++m.lockedLost;
            }
        }
        // Spend unused quotas only on complete groups, never on fragments.
        // First pass protects every receiver's share. The second pass is global.
        if(panelField&&atomicSources_){
            for(const auto& deferred:deferredAtomic){
                const auto& item=*deferred.item;
                if(!measuredBudget&&ze2AutoBudget_&&globalCost<=activeBudget&&deferred.cost>activeBudget-globalCost){
                    const uint64_t need=uint64_t(globalCost)+deferred.cost;
                    if(need<=ze2MaxBudget_)activeBudget=std::min(ze2MaxBudget_,need<=250000?250000u:400000u);
                }
                if(globalCost>activeBudget||deferred.cost>activeBudget-globalCost){
                    ++m.budgetCutoffs;++m.omitted;continue;
                }
                const auto& blocks=blocksFor(item.id);
                for(size_t i:item.visibleBlocks)appendBlock(work[item.slot],item.id,blocks[i]);
            }
        }
        m.triangleLimit=activeBudget;plan.opticalTriangleLimit=activeBudget;
        if(ze2_&&!geodeIndex_.empty()){
            for(const auto& item:ranked)if(geodeSource_[item.id]){
                ++m.geodeCandidates;
                const auto found=work[item.slot].next.find(item.id);
                if(found!=work[item.slot].next.end()&&!found->second.empty())++m.geodeSelected;
                else ++m.geodeNotSelected;
            }
        }
        if(ze2_&&trace_){
            m.sources=0;
            for(const auto& receiver:work)m.sources+=uint32_t(receiver.next.size());
        }
        m.cullMs+=ms(stage);stage=Clock::now();

        for(size_t k=0;k<admitted.size();++k){
            auto& rw=work[k];
            stableResidentWidthSort(rw.solid,solidSortScratch_);
            std::sort(rw.alpha.begin(),rw.alpha.end(),[](const AlphaBlock& x,const AlphaBlock& y){return x.depth==y.depth?x.block.first<y.block.first:x.depth>y.depth;});
        }
        m.sortMs+=ms(stage);stage=Clock::now();
        // Allocate full-size targets only after a large polished mirror is visible.
        // Keep the choice for the session to avoid reallocating while moving.
        if(ze2_&&allowFullMirrorResolution_&&!fullMirrorResolution_)
            for(size_t k=0;k<std::min<size_t>(maxReceivers,admitted.size());++k){
                const auto& b=admitted[k].candidate.bounds;
                if((polishedMirror(admitted[k])||waterMaterial(rt_.renderScene.mat[admitted[k].candidate.material]))&&
                   uint64_t(b.w)*b.h>=4096u)
                    fullMirrorResolution_=true;
            }
        plan.data[3]=fullMirrorResolution_?1.f:0.f;
        const uint32_t targetPercent=fullMirrorResolution_?100u:75u;
        for(size_t k=0;k<admitted.size();++k){
            const auto& a=admitted[k].candidate;const auto p=admitted[k].plane;auto& rw=work[k];
            LockedSources next;
            for(auto& source:rw.next){
                std::sort(source.second.begin(),source.second.end());
                next.emplace(source.first,std::move(source.second));
            }
            if(temporal_&&!atomicSlot(k)&&!held[k]&&!next.empty()&&
               (mirrorPanel(admitted[k])||polishedMirror(admitted[k]))){
                auto& history=anchors_[admitted[k].index];
                if(history.size()>=8)history.pop_front();
                history.push_back({c.eye,c.f,c.u,a.bounds,{}});
                auto& ids=history.back().blocks;
                ids.reserve(rw.solid.size()+rw.alpha.size());
                for(const auto& source:next){
                    const auto& blocks=blocksFor(source.first);
                    for(uint32_t first:source.second){
                        auto it=std::lower_bound(blocks.begin(),blocks.end(),first,
                            [](const ResidentSourceBlock& b,uint32_t id){return b.draw.first<id;});
                        if(it!=blocks.end()&&it->draw.first==first)
                            ids.emplace_back(source.first,uint32_t(it-blocks.begin()));
                    }
                }
            }
            if(ze2::audit&&mirrorPanel(admitted[k])){
                ze2::PanelRecord record{a.object,held[k]!=0,{}};
                for(const auto& entry:next)
                    record.blocks.insert(record.blocks.end(),entry.second.begin(),entry.second.end());
                ze2::audit->push_back(std::move(record));
            }
            locked_[admitted[k].index]=std::move(next);
            EscargotProjectedRange r;r.receiver=a.object;r.first=m.triangles*3;
            r.opaque=rw.opaqueCount*3;r.transparent=rw.alphaCount*3;
            r.resolutionPercent=((panelField&&mirrorPanel(admitted[k]))||(extra&&k>=maxReceivers))?(compactAtlas_?35u:50u):opticalPercent(a.opticalRoughness);
            if(atomicSources_&&panelField&&mirrorPanel(admitted[k])&&k<maxReceivers)r.resolutionPercent=75u;
            if(fullMirrorResolution_&&k<maxReceivers&&
               (polishedMirror(admitted[k])||waterMaterial(s.mat[a.material])))r.resolutionPercent=100u;
            if(atomicSources_&&extra&&k>=maxReceivers)r.resolutionPercent=atlasTiles_[k-maxReceivers].percent;
            r.blockFirst=uint32_t(plan.resident.blocks.size());
            r.blockOpaque=uint32_t(rw.solid.size());r.blockTransparent=uint32_t(rw.alpha.size());
            r.x=std::max(0,a.bounds.x-1);r.y=std::max(0,a.bounds.y-1);
            r.w=std::min(w,a.bounds.x+a.bounds.w+1)-r.x;
            r.h=std::min(h,a.bounds.y+a.bounds.h+1)-r.y;
            plan.resident.blocks.insert(plan.resident.blocks.end(),rw.solid.begin(),rw.solid.end());
            for(const auto& block:rw.alpha)plan.resident.blocks.push_back(block.block);
            const size_t at=4*(size_t(a.object)+1);
            plan.data[at]=float(plan.projectedRanges.size()+1);
            plan.data[at+1]=p.n.x;plan.data[at+2]=p.n.y;plan.data[at+3]=p.n.z;
            const size_t meta=4*(size_t(rt_.objects.size())+1+size_t(a.object));
            plan.data[meta]=dot(p.p,p.n);
            plan.data[meta+1]=float(opticalDimension(w,r.resolutionPercent))/opticalDimension(w,targetPercent);
            plan.data[meta+2]=float(opticalDimension(h,r.resolutionPercent))/opticalDimension(h,targetPercent);
            if(extra&&k>=maxReceivers){
                const auto& t=atlasTiles_[k-maxReceivers];
                plan.data[at]=float(atlas010::atlasSlice);
                plan.data[meta+3]=1.f;
                const size_t dst=4*(2*size_t(rt_.objects.size())+2+2*size_t(a.object));
                plan.data[dst]=float(t.ox);plan.data[dst+1]=float(t.oy);
                plan.data[dst+2]=float(t.x);plan.data[dst+3]=float(t.y);
                plan.data[dst+4]=float(t.w);plan.data[dst+5]=float(t.h);
                plan.data[dst+6]=float(t.vw);plan.data[dst+7]=float(t.vh);
            }
            plan.projectedRanges.push_back(r);m.triangles+=rw.count;m.submittedTriangles+=rw.cost;++m.receivers;
            if(waterMaterial(s.mat[a.material]))++m.water;
        }
        m.emitMs+=ms(stage);
    }
public:
    Session(const v16::Runtime& rt,const v16::SceneDatabase& db,bool gpuResident=false,bool adaptive=false,bool atlas=false,bool enableZE2=false,uint32_t receiverCapacity=128u,bool measuredBudget=false,bool fullMirrorResolution=false):rt_(rt),budget_(measuredBudget),gpuResident_(gpuResident),adaptive_(gpuResident&&adaptive),atlas_(gpuResident&&adaptive&&atlas),ze2_(atlas_&&enableZE2),receiverCapacity_(std::clamp(receiverCapacity,1u,128u)){
        allowFullMirrorResolution_=fullMirrorResolution;
        if(!objectMap(rt,owners_))return;
        const char* temporal=std::getenv("CSE_WARP_ZE2_TEMPORAL");
        const auto& options=cse::warp::optical::currentOptions();
        temporal_=ze2_&&(options.ze2Temporal>=0 ? options.ze2Temporal!=0 : (!temporal||std::strcmp(temporal,"0")!=0));
        const char* atomic=std::getenv("CSE_WARP_ZE2_ATOMIC_SOURCES");
        atomicSources_=ze2_&&(options.ze2AtomicSources>=0 ? options.ze2AtomicSources!=0 : (atomic&&std::strcmp(atomic,"1")==0));
        if(atomicSources_){
            const char* cap=std::getenv("CSE_WARP_ZE2_MAX_TRIANGLES");
            if(cap&&std::strcmp(cap,"400000")==0){ze2MaxBudget_=400000;ze2AutoBudget_=false;}
            else if(cap&&std::strcmp(cap,"250000")==0){ze2MaxBudget_=250000;ze2AutoBudget_=false;}
            else if(cap&&std::strcmp(cap,"120000")==0){ze2MaxBudget_=120000;ze2AutoBudget_=false;}
        }
        const char* fixedBudget=std::getenv("CSE_WARP_ZE2_FIXED_BUDGET");
        if(!ze2AutoBudget_||(fixedBudget&&std::strcmp(fixedBudget,"1")==0))budget_=ReflectionBudget(false);
        const char* geodes=std::getenv("CSE_WARP_ZE2_GEODES");
        geodeProtection_=!geodes||std::strcmp(geodes,"0")!=0;
        const char* hits=std::getenv("CSE_WARP_ZE2_HITS");
        if(!adaptive_||(ze2_&&hits&&std::strcmp(hits,"1")==0)){
            trace_=std::make_unique<Traversal>(rt.renderScene,rt.lumaTraceBvh4,owners_);
            if(!trace_->valid()){trace_.reset();if(!adaptive_)return;}
        }
        catalogue_=staticCandidates(rt,db,Mode::Reflection);
        buildPatches(rt);
        for(int i=0;i<rt.objects.size();++i){const auto& o=rt.objects[i];if(o.triangleCount<=0)continue;V lo{INF,INF,INF},hi{-INF,-INF,-INF};
            for(int j=0;j<o.triangleCount;++j){const auto& t=rt.renderScene.obj[size_t(o.firstTriangle)+j];
                lo={std::min(lo.x,t.mn.x),std::min(lo.y,t.mn.y),std::min(lo.z,t.mn.z)};
                hi={std::max(hi.x,t.mx.x),std::max(hi.y,t.mx.y),std::max(hi.z,t.mx.z)};}
            sources_.push_back({uint32_t(i)+1,lo,hi});}
        if(adaptive_&&!sources_.empty()){
            sourceOrder_.resize(sources_.size());geodeSource_.assign(size_t(rt.objects.size())+1,0);
            const auto authoredInstances=zreflect::authored(db,"instances");
            for(size_t i=0;i<sources_.size();++i){
                sourceOrder_[i]=i;const uint32_t id=sources_[i].id;
                const auto& object=rt.objects[int(id)-1];
                const auto semantics=authoredInstances.value(object.id).value(QStringLiteral("semantic")).toArray();
                const bool geode=semantics.contains(QJsonValue(QStringLiteral("geode")));
                const bool reflector=semantics.contains(QJsonValue(QStringLiteral("reflector")));
                if(ze2_&&geodeExterior(object.id.toStdString(),geode,reflector)){
                    geodeSource_[id]=1;geodeOrder_.push_back(i);
                }
            }
            indexBuild(sourceIndex_,sourceOrder_,0,sourceOrder_.size());
            if(!geodeOrder_.empty())indexBuild(geodeIndex_,geodeOrder_,0,geodeOrder_.size());
        }
        if(gpuResident_){
            sourceBlocks_.resize(size_t(rt.objects.size())+1);
            for(const auto& source:sources_)buildSourceBlocks(source.id);
        } else {light_.resize(rt.renderScene.obj.size());lightStamp_.resize(light_.size(),0);}
        layoutRevision_=rt.renderScene.gpuGeometryLayoutRevision;
        materialRevision_=rt.renderScene.gpuMaterialRevision;
        geometryRevision_=rt.renderScene.gpuGeometryRevision;
        parameterRevision_=rt.renderScene.gpuParametersRevision;
        for(const auto& mat:rt.renderScene.mat)materialPolicy_.push_back(policyFor(mat));
        sourceById_.assign(size_t(rt.objects.size())+1,size_t(-1));
        for(size_t i=0;i<sources_.size();++i)sourceById_[sources_[i].id]=i;
        mappedSources_=rt.renderScene.sourceObjects.size()==size_t(rt.objects.size());
        if(mappedSources_)for(size_t i=0;i<size_t(rt.objects.size());++i) {
            const auto& a=rt.objects[int(i)];const auto& b=rt.renderScene.sourceObjects[i];
            if(a.firstTriangle<0||a.triangleCount<0||uint32_t(a.firstTriangle)!=b.firstTriangle||
               uint32_t(a.triangleCount)!=b.triangleCount) {mappedSources_=false;break;}
        }
        ready_=true;
    }
    // Refresh only a proven rigid-transform successor of this exact runtime.
    // Untracked changes, material/layout changes and traversal modes fall back
    // to the full constructor. Old snapshots remain valid for rank workers.
    static bool canRefresh(const Session& old,const v16::Runtime& rt) {
        const auto& scene=rt.renderScene;
        if(!old.ready_||!old.mappedSources_||!old.gpuResident_||!old.adaptive_||old.trace_||
           &old.rt_!=&rt||!scene.gpuObjectTransformsOnly||
           scene.gpuGeometryLayoutRevision!=old.layoutRevision_||
           scene.gpuMaterialRevision!=old.materialRevision_||
           scene.gpuGeometryRevision<=old.geometryRevision_||
           scene.sourceObjects.size()!=size_t(rt.objects.size())||
           old.owners_.size()!=scene.obj.size())return false;
        if(scene.gpuParametersRevision!=old.parameterRevision_) {
            if(scene.mat.size()!=old.materialPolicy_.size())return false;
            for(size_t i=0;i<scene.mat.size();++i) {
                const auto p=policyFor(scene.mat[i]),q=old.materialPolicy_[i];
                if(p.metallic!=q.metallic||p.transmission!=q.transmission||p.water!=q.water)return false;
            }
        }
        bool found=false;
        for(uint32_t i:scene.gpuMovedObjectIndices) {
            if(i>=scene.sourceObjects.size())return false;
            const auto& obj=scene.sourceObjects[i];
            if(obj.transformRevision<=old.geometryRevision_)continue;
            const size_t id=size_t(i)+1;
            if(id>=old.sourceById_.size()||old.sourceById_[id]==size_t(-1)||
               old.sourceById_[id]>=old.sources_.size())return false;
            if(!finite(obj.mn)||!finite(obj.mx)||obj.mn.x>obj.mx.x||
               obj.mn.y>obj.mx.y||obj.mn.z>obj.mx.z)return false;
            found=true;
        }
        return found;
    }
    // Call only after canRefresh. Copy compact indices and share immutable
    // blocks; rebuild bounds and blocks solely for moved objects. A fresh
    // frame plan is still generated, including all reflection selection.
    Session(const Session& old,const v16::Runtime& rt)
        :rt_(rt),owners_(old.owners_),catalogue_(old.catalogue_),patches_(old.patches_),
         curvedCount_(old.curvedCount_),sources_(old.sources_),gpuResident_(old.gpuResident_),
         adaptive_(old.adaptive_),atlas_(old.atlas_),ze2_(old.ze2_),
         receiverCapacity_(old.receiverCapacity_),sourceIndex_(old.sourceIndex_),
         geodeIndex_(old.geodeIndex_),sourceOrder_(old.sourceOrder_),geodeOrder_(old.geodeOrder_),
         geodeSource_(old.geodeSource_),budget_(old.budget_),
         geodeProtection_(old.geodeProtection_),sourceBlocks_(old.sourceBlocks_),
         sourceById_(old.sourceById_),mappedSources_(old.mappedSources_),materialPolicy_(old.materialPolicy_),
         temporal_(old.temporal_),atomicSources_(old.atomicSources_),
         ze2MaxBudget_(old.ze2MaxBudget_),ze2AutoBudget_(old.ze2AutoBudget_),
         allowFullMirrorResolution_(old.allowFullMirrorResolution_) {
        if(!canRefresh(old,rt))return;
        const auto& scene=rt.renderScene;
        std::vector<unsigned char> moved(size_t(rt.objects.size())+1,0);
        for(uint32_t i:scene.gpuMovedObjectIndices) {
            const auto& obj=scene.sourceObjects[i];
            if(obj.transformRevision<=old.geometryRevision_)continue;
            const uint32_t id=i+1;
            moved[id]=1;
            auto& source=sources_[sourceById_[id]];
            source.lo=obj.mn;source.hi=obj.mx;
            buildSourceBlocks(id);
        }
        bool opticalMoved=scene.gpuParametersRevision!=old.parameterRevision_;
        for(auto& candidate:catalogue_)if(moved[candidate.object]) {
            const auto& obj=scene.sourceObjects[candidate.object-1];
            candidate.lo=obj.mn;candidate.hi=obj.mx;opticalMoved=true;
        }
        if(opticalMoved)buildPatches(rt);
        refitSourceIndex(sourceIndex_,sourceOrder_);
        refitSourceIndex(geodeIndex_,geodeOrder_);
        layoutRevision_=scene.gpuGeometryLayoutRevision;
        materialRevision_=scene.gpuMaterialRevision;
        geometryRevision_=scene.gpuGeometryRevision;
        parameterRevision_=scene.gpuParametersRevision;
        ready_=true;
    }
    void recordPerformance(uint64_t key,const Metrics& m,const ZMemoryGpuTiming& gpu){
        bool changed=false;
        if(!m.reused){
            const bool demand=m.submittedTriangles>=m.triangleLimit*9u/10u||
                (m.budgetCutoffs&&m.submittedTriangles>=m.triangleLimit*3u/4u);
            changed=budget_.remember(key,m.triangleLimit,m.submittedTriangles,m.totalMs,demand);
        }
        if(!changed&&gpu.valid)changed=budget_.gpu(gpu.opticalPlan,gpu.frame,gpu.totalMs);
        if(changed)cacheValid_=false;
    }
    void recordOffscreenGpu(uint64_t key,double gpuMs){
        if(budget_.gpu(key,++offscreenGpuFrame_,gpuMs))cacheValid_=false;
    }
    bool valid()const{return ready_&&(adaptive_?!sourceIndex_.empty():bool(trace_));}
    std::shared_ptr<const lt2::OpticalProvider> nextRankProvider(std::shared_ptr<const Session> self,bool force=false){
        // Small pool/interior plans cost less than scheduling a second worker.
        if(!adaptive_||lastAdmitted_.empty()||lastAtomicPanelField_||(!force&&cachedMetrics_.testedObjects<256))return {};
        if(providerPatches_==lastAdmitted_&&providerLocks_&&*providerLocks_==locked_)
            if(auto existing=providerCache_.lock())return existing;
        auto patches=lastAdmitted_;
        if(atlas_&&patches.size()>maxReceivers)patches.resize(maxReceivers);
        auto locks=std::make_shared<const PoseLocks>(locked_); // exact history after N
        providerPatches_=patches;providerLocks_=locks;
        auto provider=std::make_shared<lt2::OpticalProvider>();
        provider->prepare=[self=std::move(self),patches,locks](const Camera& c,int w,int h)->std::shared_ptr<const lt2::OpticalResult>{
            auto result=std::make_shared<RankPreparation>();
            result->owner=self;result->locks=locks;result->camera=c;result->w=w;result->h=h;
            for(size_t id:patches){
                if(id>=self->patches_.size())continue;
                auto patch=self->patches_[id];
                if(patch.plane.side&&patch.plane.side*dot(c.eye-patch.plane.p,patch.plane.n)<-.001f)continue;
                patch.candidate.bounds=projectBounds(patch.candidate.lo,patch.candidate.hi,c,w,h);
                if(self->ze2_)self->panel(patch,c,w,h,patch.candidate.bounds);
                if(!patch.candidate.bounds.valid()||uint64_t(patch.candidate.bounds.w)*patch.candidate.bounds.h<(self->ze2_&&self->trace_?4u:16u))continue;
                const auto found=locks->find(id);static const LockedSources empty;
                auto item=self->rankOne(c,w,h,patch,found==locks->end()?empty:found->second,true);
                result->receivers.push_back(std::move(item));
            }
            return result;
        };
        providerCache_=provider;
        return provider;
    }
    const EscargotPacketBuild& build(const Camera& c,const ShadowMap& sh,int w,int h,Metrics& m,bool optimized=false,const lt2::OpticalResult* optical=nullptr){
        using Clock=std::chrono::steady_clock;const auto start=Clock::now();auto stage=start;
        auto ms=[](Clock::time_point a){return std::chrono::duration<double,std::milli>(Clock::now()-a).count();};
        m=Metrics{};++frame_;float day;V sun;escargotLightingSnapshot(day,sun);
        std::array<float,16> key={c.eye.x,c.eye.y,c.eye.z,c.f.x,c.f.y,c.f.z,c.r.x,c.r.y,c.r.z,c.u.x,c.u.y,c.u.z,c.tanHalf,c.aspect,float(w),float(h)};
        const bool lightChanged=day_!=day||length(sun-sun_)>1e-5f||shadowSerial_!=sh.immutableSerial||shadowData_!=sh.d.data();
        shadowSerial_=sh.immutableSerial;shadowData_=sh.d.data();
        if(lightChanged){day_=day;sun_=sun;++epoch_;}
        if(cacheValid_&&key==key_&&(gpuResident_||(!lightChanged&&frame_%8!=0))){m=cachedMetrics_;m.rays=m.mini=m.lightingSamples=0;m.receiverMs=m.discoverMs=m.rankMs=m.cullMs=m.sortMs=m.emitMs=0;m.testedObjects=m.testedTriangles=0;m.lockedKept=m.lockedLost=m.indexVisits=m.distanceExcluded=m.budgetCutoffs=0;m.totalMs=ms(start);m.asyncRankHits=0;m.reused=true;return cached_;}
        cached_.projectedVertices.clear();cached_.projectedRanges.clear();cached_.resident.blocks.clear();auto& plan=cached_;plan.rasterProjected=true;plan.resident.enabled=gpuResident_;
        if(!gpuResident_)plan.projectedVertices.reserve(size_t(triangleBudget)*30);
        else if(!adaptive_)seen_.clear(); // legacy 007 deterministic discovery
        static std::atomic<uint64_t> nextKey{1};plan.projectedKey=nextKey.fetch_add(1,std::memory_order_relaxed);
        m.planKey=plan.projectedKey;m.geodeProtection=ze2_&&geodeProtection_;
        m.geodeSceneFacets=uint32_t(geodeOrder_.size());
        plan.data.assign((2+2*size_t(rt_.objects.size()))*4,0);plan.data[0]=float(rt_.objects.size());
        m.catalogue=uint32_t(catalogue_.size());m.patches=uint32_t(patches_.size());
        const bool spiral=ze2_&&bool(trace_);
        // Sliding history must follow the actual previous frame, even when
        // returning to a pose visited before a camera movement.
        if(temporal_&&spiral&&cacheValid_){
            const V oldEye{key_[0],key_[1],key_[2]},oldFront{key_[3],key_[4],key_[5]};
            if(!std::equal(key.begin()+12,key.end(),key_.begin()+12)||
               length(c.eye-oldEye)>1.f||dot(c.f,oldFront)<.94f){
                anchors_.clear();
                compactAtlas_=false;
                locked_.clear();
            }
        }
        if(adaptive_&&!spiral){
            // Replay the incoming lock state that produced this exact view. On first
            // visit, snapshot the current state before candidate and receiver ranking.
            const auto poseLocks=poseLockCache_.find(key);
            if(poseLocks!=poseLockCache_.end())locked_=poseLocks->second;
            rememberPoseLocks(key);
        }
        std::vector<ReceiverPatch> candidates;candidates.reserve(patches_.size());
        for(auto r:patches_){
            if(r.plane.side&&r.plane.side*dot(c.eye-r.plane.p,r.plane.n)<-.001f)continue;
            r.candidate.bounds=projectBounds(r.candidate.lo,r.candidate.hi,c,w,h);
            if(ze2_)panel(r,c,w,h,r.candidate.bounds);
            if(!r.candidate.bounds.valid()||uint64_t(r.candidate.bounds.w)*r.candidate.bounds.h<(spiral?4u:16u))continue;
            r.candidate.priority*=std::sqrt(double(r.candidate.bounds.w)*r.candidate.bounds.h);
            if(waterMaterial(rt_.renderScene.mat[r.candidate.material]))++m.waterVisible;
            candidates.push_back(r);
        }
        m.visible=uint32_t(candidates.size());m.curved=curvedCount_;
        const bool dense=ze2_&&candidates.size()>atlas010::maxReceivers;
        std::vector<unsigned char> frontMirror;
        unsigned mirrorPixels=0;
        if(dense){
            // Visibility is already available here even when optional ray probes
            // are disabled. Keep visible polished mirrors in the primary set.
            frontMirror.resize(patches_.size());
            const int scale=spiral?3:1;
            ze2::Visibility mask(160*scale,90*scale);
            std::vector<bool> simple(candidates.size());
            for(size_t i=0;i<candidates.size();++i){
                auto& p=candidates[i];
                simple[i]=panel(p,c,w,h,p.candidate.bounds,&mask,i);
            }
            const auto hits=mask.counts(candidates.size());
            for(size_t i=0;i<candidates.size();++i){
                auto& p=candidates[i];
                if(simple[i]&&hits[i]){
                    if(p.candidate.polished){
                        frontMirror[p.index]=1;
                        mirrorPixels+=hits[i];
                    }
                }
                const bool prior=locked_.count(p.index)!=0;
                const double area=double(p.candidate.bounds.w)*p.candidate.bounds.h;
                if(simple[i])p.candidate.priority*=ze2::priority(area,hits[i],double(w)*h/(14400.*scale*scale),prior,spiral?2.:1.35)/std::sqrt(area);
                else if(prior)p.candidate.priority*=1.35;
            }
        }
        std::stable_sort(candidates.begin(),candidates.end(),[&](const ReceiverPatch& a,const ReceiverPatch& b){
            const bool aw=waterMaterial(rt_.renderScene.mat[a.candidate.material]),bw=waterMaterial(rt_.renderScene.mat[b.candidate.material]);
            // Keep water ahead of optional mirrors in every backend mode.
            if(aw!=bw)return aw;
            // Prefer polished mirrors and smooth metals before generic glass.
            if(a.candidate.polished!=b.candidate.polished)return a.candidate.polished;
            if(adaptive_&&!dense){
                const bool aLocked=locked_.count(a.index)!=0,bLocked=locked_.count(b.index)!=0;
                if(aLocked!=bLocked)return aLocked;
            }
            if(a.candidate.priority!=b.candidate.priority)return a.candidate.priority>b.candidate.priority;
            if(a.area!=b.area)return a.area>b.area;
            return a.index<b.index;});
        // Large glass bounds must not evict an entire group of visible
        // small mirrors. Protect water and the four primary objects first.
        // Grow the reservation by aggregate coverage, not by panel size.
        if(mirrorPixels>=192){
            const unsigned target=std::min(atomicSources_?124u:48u,mirrorPixels/24u);
            unsigned selected=0;
            std::set<uint32_t> distinct;
            std::vector<unsigned char> early(patches_.size());
            for(const auto& p:candidates){
                if(!distinct.insert(p.candidate.object).second)continue;
                const bool mirror=frontMirror[p.index]!=0;
                if(distinct.size()<=maxReceivers||waterMaterial(rt_.renderScene.mat[p.candidate.material])||
                   (mirror&&selected<target)){
                    early[p.index]=1;
                    if(mirror)++selected;
                }
                if(selected>=target)break;
            }
            std::stable_partition(candidates.begin(),candidates.end(),
                [&](const ReceiverPatch& p){return early[p.index]!=0;});
        }
        // Preserve the main receivers and reserve a few atlas slots for
        // visible authored geode facets. Permission was already checked when
        // patches_ was built. The normal admission and packing limits remain.
        if(ze2_&&geodeProtection_&&atlas_&&dense&&!geodeIndex_.empty()){
            std::vector<unsigned char> chosen(candidates.size(),0);
            std::set<uint32_t> primary;
            for(size_t i=0;i<candidates.size();++i){
                const auto& p=candidates[i];
                if(waterMaterial(rt_.renderScene.mat[p.candidate.material])||
                   (primary.size()<maxReceivers&&primary.insert(p.candidate.object).second)){
                    chosen[i]=1;primary.insert(p.candidate.object);
                }
            }
            unsigned reserved=0;
            const unsigned cap=std::min(12u,receiverCapacity_/4);
            for(size_t i=0;i<candidates.size()&&reserved<cap;++i){
                const uint32_t object=candidates[i].candidate.object;
                if(!chosen[i]&&geodeSource_[object]&&primary.insert(object).second){
                    chosen[i]=2;++reserved;
                }
            }
            if(reserved){
                std::vector<ReceiverPatch> reordered;reordered.reserve(candidates.size());
                for(unsigned group:{1u,2u,0u})for(size_t i=0;i<candidates.size();++i)
                    if(chosen[i]==group)reordered.push_back(candidates[i]);
                candidates.swap(reordered);
            }
        }
        std::vector<ReceiverPatch> admitted;std::vector<unsigned char> used(size_t(rt_.objects.size())+1,0);
        // Avoid losing whole facets when the close-up fills the atlas.
        // Hysteresis prevents zoom jitter at the density boundary.
        compactAtlas_=spiral&&temporal_&&mirrorPixels>(compactAtlas_?66096u:77760u);
        atlasTiles_.clear();
        // Dense atomic mode admits up to 128 distinct visible receivers;
        // the actual count is bounded by the existing atlas and candidates.
        const size_t receiverLimit=std::min(dense?(atomicSources_?128u:64u):atlas010::maxReceivers,receiverCapacity_);
        atlas010::Packer pack(opticalDimension(w,75),opticalDimension(h,75),atomicSources_&&dense);
        for(const auto& a:candidates){
            if(used[a.candidate.object])continue;
            if(admitted.size()>=receiverLimit){++m.deferred;continue;}
            if(admitted.size()>=maxReceivers){
                atlas010::Tile tile;
                const auto& b=a.candidate.bounds;
                if(!atlas_||admitted.size()>=receiverLimit){++m.deferred;continue;}
                const unsigned preferred=atomicSources_&&dense?(uint64_t(b.w)*b.h>=4000?75u:50u):(compactAtlas_?35u:50u);
                auto place=[&](unsigned percent){return pack.add(std::max(0,b.x-1),std::max(0,b.y-1),
                      std::min(w,b.x+b.w+1)-std::max(0,b.x-1),
                      std::min(h,b.y+b.h+1)-std::max(0,b.y-1),w,h,percent,tile);};
                if(!place(preferred)&&!(atomicSources_&&dense&&((preferred>50&&place(50))||place(35)))){
                    ++m.deferred;continue;
                }
                atlasTiles_.push_back(tile);
            }
            used[a.candidate.object]=1;admitted.push_back(a);
        }
        if(ze2_&&!geodeIndex_.empty())
            for(const auto& p:admitted)if(geodeSource_[p.candidate.object])++m.geodeReceivers;
        if(atlas_){
            plan.data[1]=1.f; // D3D11 experimental metadata and metal composite flag
            plan.data[2]=atomicSources_?1.f:0.f; // directional background, premultiplied optical atlas
            if(!atlasTiles_.empty())plan.data.resize((4*size_t(rt_.objects.size())+4)*4,0.f);
        }
        if(adaptive_){
            std::set<size_t> active;for(const auto& r:admitted)active.insert(r.index);for(auto i=locked_.begin();i!=locked_.end();)if(!active.count(i->first))i=locked_.erase(i);else ++i;
        }
        m.receiverMs=ms(stage);const auto& s=rt_.renderScene;
        if(adaptive_){
            buildAdaptive(c,w,h,admitted,plan,m,optimized||atlas_,dynamic_cast<const RankPreparation*>(optical));
            m.residentPlanSignature=escargotResidentPlanSignature(plan);
            m.totalMs=ms(start);key_=key;cacheValid_=true;cachedMetrics_=m;return cached_;
        }
        for(size_t k=0;k<admitted.size();++k){
            const auto& a=admitted[k].candidate;auto p=admitted[k].plane;uint32_t quota=m.rays+(rayBudget-m.rays)/uint32_t(admitted.size()-k);
            stage=Clock::now();discover(a,p,c,w,h,quota,m);m.discoverMs+=ms(stage);stage=Clock::now();
            struct Ranked{uint32_t id;double score;bool seen;};
            std::vector<Ranked> ranked;auto& history=seen_[a.object];
            for(const auto& b:sources_){if(b.id==a.object)continue;++m.testedObjects;
                Rect r=intersection(a.bounds,mirroredBounds(b.lo,b.hi,p,c,w,h));if(!r.valid())continue;
                const auto it=history.find(b.id);bool observed=it!=history.end();
                // Geometry admits unobserved objects, so sparse misses are not holes.
                const V center=(b.lo+b.hi)*.5f;float depth=std::max(.5f,length(center-c.eye));
                ranked.push_back({b.id,double(r.w)*r.h/(1.+.04*depth),observed});}
            std::sort(ranked.begin(),ranked.end(),[](const Ranked& x,const Ranked& y){
                if(x.seen!=y.seen)return x.seen>y.seen;return x.score==y.score?x.id<y.id:x.score>y.score;});
            m.rankMs+=ms(stage);stage=Clock::now();std::vector<TriangleRef> opaque,transparent;
            const uint32_t limit=(triangleBudget-(gpuResident_?m.submittedTriangles:m.triangles))/uint32_t(admitted.size()-k);
            uint32_t count=0,usedSources=0;
            const float sign=dot(c.eye-p.p,p.n)>=0?1.f:-1.f;
            if(gpuResident_){
                struct AlphaBlock{EscargotResidentBlock block;float depth;};
                std::vector<EscargotResidentBlock> solid;
                std::vector<AlphaBlock> alpha;
                uint32_t opaqueCount=0,alphaCount=0,cost=0;
                for(const auto& b:ranked){
                    if(usedSources>=maxSources||count>=limit){++m.omitted;continue;}
                    const auto oldSolid=solid.size(),oldAlpha=alpha.size();const uint32_t oldO=opaqueCount,oldA=alphaCount,oldCount=count,oldCost=cost;
                    bool overflow=false;
                    for(const auto& block:blocksFor(b.id)){
                        // Coarse conservative box only; all individual plane/frustum clipping is GPU-side.
                        const auto reflected=mirroredBox(block.bounds.lo,block.bounds.hi,p);
                        if(outsideFootprint(reflected,c,a.bounds,w,h))continue;
                        const V n=p.n*sign;
                        const V support{n.x>=0?block.bounds.hi.x:block.bounds.lo.x,n.y>=0?block.bounds.hi.y:block.bounds.lo.y,n.z>=0?block.bounds.hi.z:block.bounds.lo.z};
                        if(dot(support-p.p,n)<-.001f)continue;
                        const uint32_t work=escargotResidentWidth(block.draw.count);
                        if(work>limit-cost){overflow=true;break;}
                        if(block.alpha){
                            const auto& t=s.obj[block.draw.first];
                            alpha.push_back({block.draw,dot(mirror((t.a+t.b+t.c)/3.f,p)-c.eye,c.f)});alphaCount+=block.draw.count;
                        }else {solid.push_back(block.draw);opaqueCount+=block.draw.count;}
                        count+=block.draw.count;cost+=work;
                    }
                    if(overflow){solid.resize(oldSolid);alpha.resize(oldAlpha);opaqueCount=oldO;alphaCount=oldA;count=oldCount;cost=oldCost;++m.omitted;continue;}
                    if(count>oldCount){++usedSources;++m.sources;}
                }
                m.cullMs+=ms(stage);stage=Clock::now();
                stableResidentWidthSort(solid,solidSortScratch_);
                std::sort(alpha.begin(),alpha.end(),[](const AlphaBlock& x,const AlphaBlock& y){return x.depth==y.depth?x.block.first<y.block.first:x.depth>y.depth;});
                m.sortMs+=ms(stage);stage=Clock::now();
                EscargotProjectedRange r;r.receiver=a.object;r.first=m.triangles*3;r.opaque=opaqueCount*3;r.transparent=alphaCount*3;
                r.blockFirst=uint32_t(plan.resident.blocks.size());r.blockOpaque=uint32_t(solid.size());r.blockTransparent=uint32_t(alpha.size());
                r.x=std::max(0,a.bounds.x-1);r.y=std::max(0,a.bounds.y-1);
                r.w=std::min(w,a.bounds.x+a.bounds.w+1)-r.x;r.h=std::min(h,a.bounds.y+a.bounds.h+1)-r.y;
                plan.resident.blocks.insert(plan.resident.blocks.end(),solid.begin(),solid.end());
                for(const auto& b:alpha)plan.resident.blocks.push_back(b.block);
                const size_t at=4*(size_t(a.object)+1);
                plan.data[at]=float(plan.projectedRanges.size()+1);plan.data[at+1]=p.n.x;plan.data[at+2]=p.n.y;plan.data[at+3]=p.n.z;
                plan.data[4*(size_t(rt_.objects.size())+1+size_t(a.object))]=dot(p.p,p.n);
                plan.projectedRanges.push_back(r);m.triangles+=count;m.submittedTriangles+=cost;++m.receivers;
                if(waterMaterial(s.mat[a.material]))++m.water;m.emitMs+=ms(stage);
                continue;
            }
            for(const auto& b:ranked){const auto& o=rt_.objects[int(b.id)-1];
                if(usedSources>=maxSources||count>=limit){++m.omitted;continue;}
                uint32_t before=count;const auto opaqueBefore=opaque.size(),transparentBefore=transparent.size();
                bool overflow=false;
                const SourceBounds* resident=cachedBounds(k,admitted[k].index,b.id,p);
                for(int j=0;j<o.triangleCount;){
                    const size_t local=size_t(j);
                    if(resident&&local%blockSize==0&&outsideFootprint(resident->blocks[local/blockSize],c,a.bounds,w,h)){
                        j+=int(std::min(blockSize,size_t(o.triangleCount-j)));continue;
                    }
                    ++m.testedTriangles;const uint32_t id=uint32_t(o.firstTriangle+j++);const auto& t=s.obj[id];const auto& mat=s.mat[t.mat];
                    if(waterMaterial(mat)||opacity(mat)<.001f)continue;
                    if(resident){const auto& q=resident->triangles[local];if((sign>0?q.high:-q.low)<=.0001f)continue;}
                    else if(std::max({sign*dot(t.a-p.p,p.n),sign*dot(t.b-p.p,p.n),sign*dot(t.c-p.p,p.n)})<=.0001f)continue;
                    // Preserve the exact per-triangle footprint and source ordering.
                    const Rect bounds=intersection(a.bounds,resident?fastBounds(resident->triangles[local].box,c,w,h):mirroredBounds(t.mn,t.mx,p,c,w,h));if(!bounds.valid())continue;
                    if(count==limit){overflow=true;break;}
                    if(opacity(mat)>=.999f)opaque.push_back({id,0.f});
                    else transparent.push_back({id,dot(mirror((t.a+t.b+t.c)/3.f,p)-c.eye,c.f)});
                    ++count;
                }
                if(overflow){opaque.resize(opaqueBefore);transparent.resize(transparentBefore);count=before;++m.omitted;continue;}
                if(count>before){++usedSources;++m.sources;}
            }
            m.cullMs+=ms(stage);stage=Clock::now();std::sort(transparent.begin(),transparent.end(),[](const TriangleRef& x,const TriangleRef& y){return x.depth==y.depth?x.id<y.id:x.depth>y.depth;});
            m.sortMs+=ms(stage);stage=Clock::now();EscargotProjectedRange range;range.receiver=a.object;range.first=uint32_t(plan.projectedVertices.size()/10);
            range.opaque=uint32_t(opaque.size()*3);range.transparent=uint32_t(transparent.size()*3);
            range.x=std::max(0,a.bounds.x-1);range.y=std::max(0,a.bounds.y-1);
            range.w=std::min(w,a.bounds.x+a.bounds.w+1)-range.x;range.h=std::min(h,a.bounds.y+a.bounds.h+1)-range.y;
            auto& ec=emitCache_[k];
            bool same=ec.patch==admitted[k].index&&ec.epoch==epoch_&&ec.sign==sign&&ec.ids.size()==opaque.size()+transparent.size();
            if(same){size_t j=0;for(const auto& t:opaque)if(ec.ids[j++]!=t.id){same=false;break;}
                if(same)for(const auto& t:transparent)if(ec.ids[j++]!=t.id){same=false;break;}}
            if(same)plan.projectedVertices.insert(plan.projectedVertices.end(),ec.vertices.begin(),ec.vertices.end());
            else {
                const size_t first=plan.projectedVertices.size();
                for(const auto& t:opaque)appendProjectedTriangle(plan,t,p,c,sh,m);
                for(const auto& t:transparent)appendProjectedTriangle(plan,t,p,c,sh,m);
                ec.patch=admitted[k].index;ec.epoch=epoch_;ec.sign=sign;ec.ids.clear();ec.ids.reserve(count);
                for(const auto& t:opaque)ec.ids.push_back(t.id);for(const auto& t:transparent)ec.ids.push_back(t.id);
                ec.vertices.assign(plan.projectedVertices.begin()+first,plan.projectedVertices.end());
            }
            const size_t at=4*(size_t(a.object)+1);
            plan.data[at]=float(plan.projectedRanges.size()+1);plan.data[at+1]=p.n.x;plan.data[at+2]=p.n.y;plan.data[at+3]=p.n.z;
            plan.data[4*(size_t(rt_.objects.size())+1+size_t(a.object))]=dot(p.p,p.n);
            plan.projectedRanges.push_back(range);m.triangles+=count;++m.receivers;
            if(waterMaterial(s.mat[a.material]))++m.water;m.emitMs+=ms(stage);
        }
        m.residentPlanSignature=escargotResidentPlanSignature(plan);m.totalMs=ms(start);key_=key;cacheValid_=true;cachedMetrics_=m;return cached_;
    }
};
}


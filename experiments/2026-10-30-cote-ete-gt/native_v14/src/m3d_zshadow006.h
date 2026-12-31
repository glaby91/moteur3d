#pragma once
#include "m3d_zshadow.h"
#include "m3d_zshadow_depth.h"
#include <atomic>
#include <cstdlib>
#include <future>
#include <system_error>
#include <thread>
#include <new>
#include <utility>
namespace m3d::zshadow006 {
// Optional phase notifications allow hosts to time work without coupling the
// native renderer to a particular profiler. Notifications are synchronous.
enum class BuildPhase { Ranks, Thin, Atlas, Rays };
struct BuildEvents {
    void* user=nullptr;
    void (*begin)(void*,BuildPhase)=nullptr;
    void (*end)(void*)=nullptr;
};
class PhaseScope {
public:
    PhaseScope(const BuildEvents* events,BuildPhase phase):events_(events) {
        if(events_ && events_->begin && events_->end) events_->begin(events_->user,phase);
        else events_=nullptr;
    }
    ~PhaseScope(){if(events_)events_->end(events_->user);}
    PhaseScope(const PhaseScope&)=delete;
    PhaseScope& operator=(const PhaseScope&)=delete;
private:
    const BuildEvents* events_;
};
// Sparse true 2x2 depth samples. Original center depth map stays immutable,
// including optional Escargot/atmosphere users. One RGBA32F texture packs
// two tile headers per texel (base index, 16-bit mask), then four depths
// per marked cell. Float header integers are exact (<2^24). No new GPU rays.
inline uint32_t headerRows(int w,int h){
    const uint32_t tiles=uint32_t((w+3)/4)*uint32_t((h+3)/4);
    return (tiles+2u*shadowEdgeAtlasWidth-1u)/(2u*shadowEdgeAtlasWidth);
}
inline float depthJump(float a,float b){
    const bool fa=std::isfinite(a),fb=std::isfinite(b);
    return fa&&fb?std::abs(a-b):(fa!=fb?1.e9f:0.f);
}
inline unsigned bits(uint32_t x){return zshadow::countBits(x);}
inline bool edgeOffset(const ShadowMap& m,int x,int y,size_t& offset){
    if(!shadowEdgeReady(m)||x<0||y<0||x>=shadowWidth(m)||y>=m.size)return false;
    const uint32_t tw=uint32_t((shadowWidth(m)+3)/4);
    const uint32_t tile=uint32_t(y/4)*tw+uint32_t(x/4),component=(tile&1u)*2u;
    const size_t header=tile>>1u;
    if(header>=m.edgeAtlas.size())return false;
    const auto& meta=m.edgeAtlas[header];
    const uint32_t mask=uint32_t(meta[component+1u]),bit=1u<<uint32_t((y&3)*4+(x&3));
    if(!(mask&bit))return false;
    offset=size_t(headerRows(shadowWidth(m),m.size))*shadowEdgeAtlasWidth+
        uint32_t(meta[component])+bits(mask&(bit-1u));
    return offset<m.edgeAtlas.size();
}
inline float cell(const ShadowMap& m,int x,int y,float receiver,float rx,float ry,float bias,Stats* st){
    size_t off=0;
    if(st)++st->depthReads; // packed tile header
    if(edgeOffset(m,x,y,off)){
        if(st)++st->depthReads;
        const auto& v=m.edgeAtlas[off];
        const float ax=.25f*rx,ay=.25f*ry;
        return .25f*(float(receiver-ax-ay<=v[0]+bias)+float(receiver+ax-ay<=v[1]+bias)+
            float(receiver-ax+ay<=v[2]+bias)+float(receiver+ax+ay<=v[3]+bias));
    }
    if(st)++st->depthReads;
    return receiver<=m.d[size_t(y)*shadowWidth(m)+x]+bias?1.f:0.f;
}
// Per-map cache of depth-derived ranks only. Thin-box ranks are deliberately
// rebuilt from the current scene before atlas selection.
using ThinBounds=std::array<float,6>;
struct ThinSample {uint32_t index;float depth;};
struct DepthRankCache {
    int width=0,height=0;
    float span=0.f;
    std::vector<uint8_t> ranks;
    // Projection depends on the map and thin boxes, while visibility still
    // depends on the current depth map. Cache only the projected samples.
    int thinWidth=0,thinHeight=0;
    std::array<float,14> thinProjection{};
    std::vector<ThinBounds> thinBoxes;
    std::vector<ThinSample> thinSamples;
    std::vector<size_t> thinOffsets;
    bool thinValid=false,thinComplete=false;
    void clear(){width=height=thinWidth=thinHeight=0;span=0.f;ranks.clear();
        thinBoxes.clear();thinSamples.clear();thinOffsets.clear();thinValid=thinComplete=false;}
};
inline void updateDepthRanks(const ShadowMap& m,const std::vector<uint8_t>* dirtyTiles,
                             DepthRankCache& cache){
    const int w=shadowWidth(m),h=m.size,tw=(w+3)/4,th=(h+3)/4;
    const size_t n=size_t(w)*h;
    const float threshold=std::max(.10f,4.f*(2.f*m.span/h));
    const auto at=[&](int x,int y){return m.d[size_t(y)*w+x];};
    const auto edge=[&](float a,float b,float before,float after){
        const float jump=depthJump(a,b);
        return jump>threshold&&(jump>1.e8f||
            jump>2.f*std::min(depthJump(a,before),depthJump(b,after))+.025f);
    };
    const auto horizontal=[&](int x,int y){
        return x+1<w&&edge(at(x,y),at(x+1,y),at(std::max(0,x-1),y),at(std::min(w-1,x+2),y));
    };
    const auto vertical=[&](int x,int y){
        return y+1<h&&edge(at(x,y),at(x,y+1),at(x,std::max(0,y-1)),at(x,std::min(h-1,y+2)));
    };
    const auto near=[&](int x,int y,int x0,int y0,int x1,int y1){
        for(int j=std::max(y0,y-1);j<std::min(y1,y+2);++j)
            for(int i=std::max(x0,x-1);i<std::min(x1,x+2);++i)
                cache.ranks[size_t(j)*w+i]=2;
    };
    bool partial=dirtyTiles && dirtyTiles->size()==size_t(tw)*th &&
        cache.width==w && cache.height==h && cache.span==m.span && cache.ranks.size()==n;
    if(partial){
        // Depth comparisons reach two texels away, and rank dilation one
        // more. One 4x4 tile of padding covers that dependency.
        std::vector<uint8_t> affected(size_t(tw)*th,0);
        size_t count=0;
        for(int ty=0;ty<th;++ty)for(int tx=0;tx<tw;++tx){
            if(!(*dirtyTiles)[size_t(ty)*tw+tx])continue;
            for(int y=std::max(0,ty-1);y<std::min(th,ty+2);++y)
                for(int x=std::max(0,tx-1);x<std::min(tw,tx+2);++x){
                    auto& a=affected[size_t(y)*tw+x];if(!a){a=1;++count;}
                }
        }
        // Large updates are cheaper to scan in raster order.
        if(count>size_t(tw)*th/4)partial=false;
        if(partial){
            for(int ty=0;ty<th;++ty)for(int tx=0;tx<tw;++tx){
                if(!affected[size_t(ty)*tw+tx])continue;
                const int x0=tx*4,y0=ty*4,x1=std::min(w,x0+4),y1=std::min(h,y0+4);
                for(int y=y0;y<y1;++y)
                    std::fill(cache.ranks.begin()+size_t(y)*w+x0,cache.ranks.begin()+size_t(y)*w+x1,uint8_t(0));
                // Include edges whose endpoints can dilate into this tile.
                for(int y=std::max(0,y0-2);y<std::min(h,y1+2);++y)
                    for(int x=std::max(0,x0-2);x<std::min(w,x1+2);++x){
                        if(horizontal(x,y)){near(x,y,x0,y0,x1,y1);near(x+1,y,x0,y0,x1,y1);}
                        if(vertical(x,y)){near(x,y,x0,y0,x1,y1);near(x,y+1,x0,y0,x1,y1);}
                    }
            }
        }
    }
    if(!partial){
        cache.ranks.assign(n,0);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            if(horizontal(x,y)){near(x,y,0,0,w,h);near(x+1,y,0,0,w,h);}
            if(vertical(x,y)){near(x,y,0,0,w,h);near(x,y+1,0,0,w,h);}
        }
    }
    cache.width=w;cache.height=h;cache.span=m.span;
}
// Visit exactly the samples used by the thin-box edge projection. Returning
// false from the visitor stops the walk, allowing the bounded cache to fall
// back to the original streaming path.
template<class Emit>
inline bool visitThinEdges(const ShadowMap& m,const std::vector<ThinBounds>& boxes,const Emit& emit,
                           size_t first=0,size_t last=size_t(-1)) {
    const int w=shadowWidth(m),h=m.size;
    const float pitch=2.f*m.span/h;
    const V L=zshadow::direction(m);
    const auto project=[&](V p){
        const V q=p-m.base;
        return V{dot(q,m.right)/pitch+w*.5f-.5f,dot(q,m.up)/pitch+h*.5f-.5f,m.dist-dot(q,L)};
    };
    for(size_t boxIndex=first;boxIndex<std::min(last,boxes.size());++boxIndex) {
        const auto& box=boxes[boxIndex];
        const V mn{box[0],box[1],box[2]},mx{box[3],box[4],box[5]};
        std::array<V,8> p{};
        bool finite=true;
        for(unsigned k=0;k<8;++k){
            p[k]=project({k&1u?mx.x:mn.x,k&2u?mx.y:mn.y,k&4u?mx.z:mn.z});
            finite=finite&&std::isfinite(p[k].x)&&std::isfinite(p[k].y)&&std::isfinite(p[k].z);
        }
        if(!finite)continue;
        for(unsigned k=0;k<8;++k)for(unsigned bit:{1u,2u,4u}){
            const unsigned j=k^bit;if(j<=k)continue;
            const V a=p[k],d=p[j]-a;
            float lo=0.f,hi=1.f;
            const auto clip=[&](float v,float dv,float maxv){
                if(std::abs(dv)<1.e-10f)return v>=-.5f&&v<=maxv;
                const float t0=(-.5f-v)/dv,t1=(maxv-v)/dv;
                lo=std::max(lo,std::min(t0,t1));hi=std::min(hi,std::max(t0,t1));return lo<=hi;
            };
            if(!clip(a.x,d.x,w-.5f)||!clip(a.y,d.y,h-.5f))continue;
            const float extent=std::max(std::abs(d.x),std::abs(d.y))*(hi-lo)*2.f;
            const int steps=std::max(1,int(std::ceil(std::min(float(2*std::max(w,h)+2),extent))));
            for(int i=0;i<=steps;++i){
                const V v=a+d*(lo+(hi-lo)*float(i)/steps);
                if(!std::isfinite(v.x)||!std::isfinite(v.y)||v.x<-.5f||v.y<-.5f||v.x>=w-.5f||v.y>=h-.5f)continue;
                const int x=int(std::floor(v.x+.5f)),y=int(std::floor(v.y+.5f));
                if(!emit(x,y,v.z))return false;
            }
        }
    }
    return true;
}
inline std::vector<ThinBounds> thinBounds(const Scene& s,float pitch) {
    std::vector<ThinBounds> boxes;
    for(const auto& box:s.sourceBoxes) {
        if(box.material>=s.mat.size()||s.mat[box.material].transmissionPercent)continue;
        const V e=box.mx-box.mn;
        if(std::min({e.x,e.y,e.z})<=0.f||std::min({e.x,e.y,e.z})>1.5f*pitch||
            std::max({e.x,e.y,e.z})<2.f*pitch)continue;
        if(!std::isfinite(box.mn.x)||!std::isfinite(box.mn.y)||!std::isfinite(box.mn.z)||
           !std::isfinite(box.mx.x)||!std::isfinite(box.mx.y)||!std::isfinite(box.mx.z))continue;
        boxes.push_back({box.mn.x,box.mn.y,box.mn.z,box.mx.x,box.mx.y,box.mx.z});
    }
    return boxes;
}
// Reproject only changed boxes when the projection is unchanged. The flat
// sample order remains identical to the streaming walk, including duplicates.
inline void updateThinSamples(const ShadowMap& m,std::vector<ThinBounds> boxes,DepthRankCache& cache) {
    const int w=shadowWidth(m),h=m.size;
    const V L=zshadow::direction(m);
    const std::array<float,14> projection{m.base.x,m.base.y,m.base.z,m.right.x,m.right.y,m.right.z,
        m.up.x,m.up.y,m.up.z,L.x,L.y,L.z,m.dist,m.span};
    const bool sameProjection=cache.thinValid && cache.thinWidth==w &&
        cache.thinHeight==h && cache.thinProjection==projection;
    if(sameProjection && cache.thinBoxes==boxes)return;
    const bool reuse=sameProjection && cache.thinComplete &&
        cache.thinOffsets.size()==cache.thinBoxes.size()+1;
    constexpr size_t sampleLimit=1u<<20u;
    std::vector<ThinSample> samples;
    std::vector<size_t> offsets;
    offsets.reserve(boxes.size()+1);
    if(reuse)samples.reserve(cache.thinSamples.size());
    bool complete=true;
    for(size_t i=0;i<boxes.size();++i) {
        offsets.push_back(samples.size());
        if(reuse && i<cache.thinBoxes.size() && cache.thinBoxes[i]==boxes[i]) {
            const size_t first=cache.thinOffsets[i],last=cache.thinOffsets[i+1];
            if(last<first || last>cache.thinSamples.size() || last-first>sampleLimit-samples.size()) {
                complete=false;break;
            }
            samples.insert(samples.end(),cache.thinSamples.begin()+first,cache.thinSamples.begin()+last);
        } else {
            complete=visitThinEdges(m,boxes,[&](int x,int y,float z) {
                if(samples.size()>=sampleLimit)return false;
                samples.push_back({uint32_t(y*w+x),z});return true;
            },i,i+1);
            if(!complete)break;
        }
    }
    offsets.push_back(samples.size());
    if(!complete){samples.clear();offsets.clear();}
    cache.thinBoxes=std::move(boxes);cache.thinSamples=std::move(samples);
    cache.thinOffsets=std::move(offsets);cache.thinProjection=projection;
    cache.thinWidth=w;cache.thinHeight=h;cache.thinComplete=complete;cache.thinValid=true;
}
struct AtlasCell { int x,y;size_t offset; };

// Reuse the published atlas storage only if every header has exactly the same
// layout. Until all headers have been checked, no sample is modified.
inline bool stableAtlasPending(const ShadowMap& m,const std::vector<uint8_t>& mark,
                               const std::vector<uint8_t>& dirty,uint32_t requested,
                               std::vector<AtlasCell>& pending) {
    const int w=shadowWidth(m),h=m.size,tw=(w+3)/4,th=(h+3)/4;
    if(!shadowEdgeReady(m) || requested!=m.edgeRequested || requested!=m.edgeRefined ||
       requested>shadowEdgeMaxCells || mark.size()!=size_t(w)*h ||
       dirty.size()!=size_t(tw)*th)return false;
    // Dense updates use the existing sequential repacking path.
    size_t dirtyCount=0;
    for(const auto tile:dirty)if(tile && ++dirtyCount>dirty.size()/8u)return false;
    const size_t dataStart=size_t(headerRows(w,h))*shadowEdgeAtlasWidth;
    uint32_t written=0;
    for(int ty=0;ty<th;++ty)for(int tx=0;tx<tw;++tx) {
        const uint32_t tile=uint32_t(ty*tw+tx),comp=(tile&1u)*2u;
        uint32_t mask=0;
        for(int ly=0;ly<4&&ty*4+ly<h;++ly)
            for(int lx=0;lx<4&&tx*4+lx<w;++lx)
                if(mark[size_t(ty*4+ly)*w+tx*4+lx])mask|=1u<<uint32_t(ly*4+lx);
        const auto& meta=m.edgeAtlas[tile>>1u];
        if(meta[comp]!=float(written) || meta[comp+1u]!=float(mask) ||
           bits(mask)>requested-written) {
            pending.clear();return false;
        }
        if(dirty[tile]) {
            for(unsigned bit=0;bit<16;++bit)if(mask&(1u<<bit)) {
                const size_t offset=dataStart+written+bits(mask&((1u<<bit)-1u));
                pending.push_back({tx*4+int(bit%4),ty*4+int(bit/4),offset});
            }
        }
        written+=bits(mask);
    }
    if(written!=requested){pending.clear();return false;}
    return true;
}
inline void build(ShadowMap& m,const Scene& s,Stats& st,
                  const std::vector<uint8_t>* dirtyTiles=nullptr,
                  DepthRankCache* depthRanks=nullptr,const BuildEvents* events=nullptr,
                  bool reuseStableAtlas=true){
    const int w=shadowWidth(m),h=m.size;
    if(w<5||h<5||w>4096||h>4096||m.d.size()!=size_t(w)*h||!(m.span>0.f))return;
    const float pitch=2.f*m.span/h;
    const V L=zshadow::direction(m);
    try {
        DepthRankCache temporary;
        auto& cache=depthRanks?*depthRanks:temporary;
        {
            PhaseScope timing(events,BuildPhase::Ranks);
            updateDepthRanks(m,dirtyTiles,cache);
        }
        // Thin source boxes can change independently of depth edges. Reapply
        // their ranks from the current scene on every build.
        std::vector<uint8_t> mark;
        auto at=[&](int x,int y){return m.d[size_t(y)*w+x];};
        auto near=[&](int x,int y,uint8_t rank){
            if(x<0||y<0||x>=w||y>=h)return;
            for(int j=std::max(0,y-1);j<=std::min(h-1,y+1);++j)
                for(int i=std::max(0,x-1);i<=std::min(w-1,x+1);++i){
                    auto& q=mark[size_t(j)*w+i];q=std::max(q,rank);
                }
        };
        // Re-evaluate visibility against current depths, even when projected
        // samples can be reused. Thin boxes may be absent from center samples.
        const auto applyThin=[&](int x,int y,float z) {
            float far=0.f;
            for(int yy=std::max(0,y-1);yy<=std::min(h-1,y+1);++yy)
                for(int xx=std::max(0,x-1);xx<=std::min(w-1,x+1);++xx)far=std::max(far,at(xx,yy));
            if(z<=far+.25f)near(x,y,3);
            return true;
        };
        {
            PhaseScope timing(events,BuildPhase::Thin);
            mark=cache.ranks;
            auto boxes=thinBounds(s,pitch);
            if(depthRanks) {
                updateThinSamples(m,std::move(boxes),cache);
                if(cache.thinComplete) {
                    for(const auto& sample:cache.thinSamples)
                        applyThin(int(sample.index%uint32_t(w)),int(sample.index/uint32_t(w)),sample.depth);
                } else visitThinEdges(m,cache.thinBoxes,applyThin);
            } else visitThinEdges(m,boxes,applyThin);
        }
        std::vector<AtlasCell> pending;
        std::vector<std::array<float,4>> atlas;
        uint32_t requested=0,kept=0,atlasRows=0;
        bool inPlace=false;
        {
            PhaseScope timing(events,BuildPhase::Atlas);
            for(auto rank:mark)requested+=rank!=0;
            const auto clearAtlas=[&](){m.edgeAtlas.clear();m.edgeAtlasHeight=m.edgeRefined=0;m.edgeRequested=requested;};
            if(!requested){clearAtlas();return;}
            inPlace=reuseStableAtlas && dirtyTiles && depthRanks &&
                stableAtlasPending(m,mark,*dirtyTiles,requested,pending);
            if(inPlace) {
                kept=requested;atlasRows=m.edgeAtlasHeight;
            } else {
                // Preserve raster order and thin-box priority when the atlas is full.
                // The common case needs no additional full-map selection passes.
                kept=requested;
                if(requested>shadowEdgeMaxCells) {
                    kept=0;
                    for(int rank=3;rank>=2;--rank)for(auto& cell:mark)if(cell==rank) {
                        if(kept<shadowEdgeMaxCells)++kept;else cell=0;
                    }
                }
                if(!kept){clearAtlas();return;}
                atlasRows=headerRows(w,h)+(kept+shadowEdgeAtlasWidth-1u)/shadowEdgeAtlasWidth;
                atlas.resize(size_t(atlasRows)*shadowEdgeAtlasWidth);
                if(!dirtyTiles)pending.reserve(kept);
                const size_t dataStart=size_t(headerRows(w,h))*shadowEdgeAtlasWidth;
                uint32_t written=0;
                const int tw=(w+3)/4,th=(h+3)/4;
                for(int ty=0;ty<th;++ty)for(int tx=0;tx<tw;++tx){
                    const uint32_t tile=uint32_t(ty*tw+tx),comp=(tile&1u)*2u;
                    auto& meta=atlas[tile>>1u];meta[comp]=float(written);
                    uint32_t mask=0;
                    for(int ly=0;ly<4;++ly)for(int lx=0;lx<4;++lx){
                        const int x=tx*4+lx,y=ty*4+ly;
                        if(x>=w||y>=h||!mark[size_t(y)*w+x])continue;
                        mask|=1u<<uint32_t(ly*4+lx);
                        const size_t offset=dataStart+written++;
                        auto& samples=atlas[offset];
                        // The old atlas remains immutable until publication. Reuse its
                        // subtexel samples only outside every changed projected bound.
                        size_t oldOffset=0;
                        if(dirtyTiles && dirtyTiles->size()==size_t(tw)*th &&
                           !(*dirtyTiles)[size_t(ty)*tw+tx] && edgeOffset(m,x,y,oldOffset)) {
                            samples=m.edgeAtlas[oldOffset];continue;
                        }
                        pending.push_back({x,y,offset});
                    }
                    meta[comp+1u]=float(mask);
                }
                if(written!=kept){clearAtlas();return;}
            }
        }
        {
            PhaseScope timing(events,BuildPhase::Rays);
            // Each pending cell owns a distinct atlas entry. Workers read the
            // immutable scene and accumulate their counters independently.
            auto& output=inPlace?m.edgeAtlas:atlas;
            const V origin=m.base+L*m.dist,rayDirection=L*-1.f;
            const bool avx=st.avx2;
            std::atomic<size_t> nextCell{0};
            const auto trace=[&](size_t first,size_t last,Stats& local) {
                for(size_t k=first;k<last;++k) {
                    const auto& cell=pending[k];
                    const float vx=(cell.x+.5f-w*.5f)*pitch,vy=(cell.y+.5f-h*.5f)*pitch;
                    auto& samples=output[cell.offset];
                    for(int j=0;j<2;++j)for(int i=0;i<2;++i) {
                        const Ray ray{origin+m.dualRight*(vx+(i?.25f:-.25f)*pitch)+
                            m.dualUp*(vy+(j?.25f:-.25f)*pitch),rayDirection};
                        samples[j*2+i]=closestShadowDepth(s,ray,&local);
                    }
                }
            };
            const auto worker=[&] {
                Stats local{};local.avx2=avx;
                constexpr size_t batch=64;
                for(;;) {
                    const size_t first=nextCell.fetch_add(batch,std::memory_order_relaxed);
                    if(first>=pending.size())break;
                    trace(first,std::min(first+batch,pending.size()),local);
                }
                return local;
            };
            const auto merge=[&](const Stats& a) {
                st.tests+=a.tests;st.aabb+=a.aabb;st.nodes+=a.nodes;
                st.simdTrianglePackets+=a.simdTrianglePackets;
            };
            const unsigned hw=std::thread::hardware_concurrency();
            unsigned workers=std::min(8u,std::max(1u,hw>2?hw-1:hw));
            // Set to 1 for a serial reference run, or 2..8 to limit workers.
            if(const char* limit=std::getenv("CSE_WARP_ZSHADOW_CONTOUR_WORKERS")) {
                char* end=nullptr;const long n=std::strtol(limit,&end,10);
                if(end!=limit&&*end=='\0'&&n>=1&&n<=8)workers=std::min(workers,unsigned(n));
            }
            if(workers==1||pending.size()<512) {
                Stats local{};local.avx2=avx;trace(0,pending.size(),local);merge(local);
            } else {
                workers=std::min(workers,unsigned((pending.size()+63)/64));
                std::vector<std::future<Stats>> futures;
                futures.reserve(workers-1);
                try {
                    for(unsigned i=1;i<workers;++i)
                        futures.emplace_back(std::async(std::launch::async,worker));
                } catch(const std::system_error&) {
                    // Already launched workers and this thread finish the
                    // remaining batches when the system has fewer threads.
                }
                const Stats local=worker();
                for(auto& f:futures)merge(f.get());
                merge(local);
            }
        }
        if(!inPlace)m.edgeAtlas=std::move(atlas);
        m.edgeAtlasHeight=atlasRows;
        m.edgeRefined=kept;m.edgeRequested=requested;
    } catch(const std::bad_alloc&){
        // No partially published atlas or rank cache.
        if(depthRanks)depthRanks->clear();
        m.edgeAtlas.clear();m.edgeAtlasHeight=0;m.edgeRefined=0;
    }
}
} // namespace m3d::zshadow006

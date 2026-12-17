#pragma once
// Z MEMORY 006: CPU-only prototype. Work is scheduled only after its predecessors commit.
// Resource IDs refer to immutable bytes for the duration of a run; results are separate.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace warp::zm006 {
enum class Kind { bvh, triangle, attributes, material, texture, light, reflection, collision };
struct Resource { Kind kind; const uint8_t* data; size_t bytes; bool shared=false; };
struct Rect { int x0,y0,x1,y1; }; // half-open; footprint supplied by caller
struct Job { Rect rect; std::vector<uint32_t> reads, after; };
struct Config { size_t budget=128*1024, scratch=16*1024; unsigned maxDepth=8; int minTile=16; bool pack=true; };
struct View { const uint8_t* data; size_t bytes; };
struct Stats {
    size_t groups=0, executed=0, waves=0, fallback=0, peakCharged=0;
    size_t copiedBytes=0, reusedBytes=0, sharedBytes=0;
};
inline size_t add(size_t a,size_t b) {
    if(b>std::numeric_limits<size_t>::max()-a)throw std::overflow_error("size");
    return a+b;
}
inline size_t align(size_t n,size_t a=64) { return add(n,a-1)&~(a-1); }
inline void validate(const std::vector<Resource>& r,const std::vector<Job>& j,const Config& c) {
    if(c.budget<64||c.budget>64*1024*1024||c.scratch>=c.budget||c.minTile<1||c.maxDepth>16||
       r.size()>4000000||j.size()>4000000)throw std::invalid_argument("limits");
    for(const auto& v:r)if(v.bytes&&!v.data)throw std::invalid_argument("null resource");
    for(size_t i=0;i<j.size();++i){
        auto x=j[i].rect;
        if(x.x0>=x.x1||x.y0>=x.y1)throw std::invalid_argument("rect");
        for(auto id:j[i].reads)if(id>=r.size())throw std::invalid_argument("resource id");
        std::unordered_set<uint32_t> seen;
        for(auto id:j[i].after)if(id>=j.size()||id==i||!seen.insert(id).second)
            throw std::invalid_argument("dependency id");
    }
}
struct Graph {
    std::vector<std::vector<uint32_t>> next;
    std::vector<uint32_t> pending;
    explicit Graph(const std::vector<Job>& j):next(j.size()),pending(j.size()){
        for(uint32_t i=0;i<j.size();++i){
            pending[i]=static_cast<uint32_t>(j[i].after.size());
            for(auto p:j[i].after)next[p].push_back(i);
        }
        // Reject cycles before executing any callback (transactional graph validation).
        auto counts=pending;std::deque<uint32_t> ready;
        for(uint32_t i=0;i<j.size();++i)if(!counts[i])ready.push_back(i);
        size_t n=0;
        while(!ready.empty()){
            auto id=ready.front();ready.pop_front();++n;
            for(auto v:next[id])if(--counts[v]==0)ready.push_back(v);
        }
        if(n!=j.size())throw std::invalid_argument("dependency cycle");
    }
};
class Groups {
    const std::vector<Resource>& r_;
    const std::vector<Job>& j_;
    const Config& c_;
    size_t count_=0;
    std::vector<uint32_t> group_;
    void leaf(const std::vector<uint32_t>& ids){
        for(auto id:ids)group_[id]=static_cast<uint32_t>(count_);
        ++count_;
    }
    void split(const std::vector<uint32_t>& ids,unsigned depth){
        if(ids.empty())return;
        size_t bytes=c_.scratch;std::unordered_set<uint32_t> seen;
        bool over=false;
        for(auto i:ids){
            bytes=add(bytes,align(add(j_[i].reads.size()*sizeof(View),j_[i].after.size()*sizeof(uint64_t))));
            for(auto v:j_[i].reads)if(seen.insert(v).second)
                bytes=add(bytes,add(align(r_[v].bytes),64)); // metadata allowance
            if(bytes>c_.budget){over=true;break;}
        }
        if(!over||ids.size()==1||depth==c_.maxDepth){leaf(ids);return;}
        // Partition by screen-centroid, not by visibility. A job stays whole and
        // is never dropped/duplicated even when its footprint crosses a split.
        auto center=[&](uint32_t i,bool x)->int64_t{
            auto b=j_[i].rect;return x?int64_t(b.x0)+b.x1:int64_t(b.y0)+b.y1;
        };
        int64_t lo[2]={center(ids[0],true),center(ids[0],false)},hi[2]={lo[0],lo[1]};
        for(auto i:ids)for(int a=0;a<2;++a){auto v=center(i,a==0);lo[a]=std::min(lo[a],v);hi[a]=std::max(hi[a],v);}
        const int axis=(hi[1]-lo[1]>hi[0]-lo[0])?1:0;
        if(hi[axis]-lo[axis]<2ll*c_.minTile){leaf(ids);return;}
        const auto mid=lo[axis]+(hi[axis]-lo[axis])/2;
        std::vector<uint32_t> l,r;l.reserve(ids.size());r.reserve(ids.size());
        for(auto i:ids)(center(i,axis==0)<=mid?l:r).push_back(i);
        if(l.empty()||r.empty()){leaf(ids);return;}
        split(l,depth+1);split(r,depth+1);
    }
public:
    Groups(const std::vector<Resource>& r,const std::vector<Job>& j,const Config& c):r_(r),j_(j),c_(c),group_(j.size()){
        std::vector<uint32_t> ids(j.size());for(uint32_t i=0;i<j.size();++i)ids[i]=i;
        split(ids,0);
    }
    size_t count()const{return count_;}
    uint32_t operator[](uint32_t i)const{return group_[i];}
};
struct AlignedDelete { void operator()(uint8_t* p)const noexcept { ::operator delete(p,std::align_val_t(64)); } };
class Arena {
    const std::vector<Resource>& r_;
    Config c_;
    std::unique_ptr<uint8_t,AlignedDelete> data_;
    std::unordered_map<uint32_t,size_t> offsets_;
    size_t cursor_=0,shared_=0;
    size_t charge(const Job& j,bool fresh) const {
        size_t cur=fresh?0:cursor_,shared=fresh?0:shared_,n=fresh?0:offsets_.size();
        std::unordered_set<uint32_t> seen;
        for(auto id:j.reads)if((fresh||!offsets_.count(id))&&seen.insert(id).second){
            const auto& v=r_[id];
            if(v.shared||!c_.pack)shared=add(shared,align(v.bytes));
            else cur=add(align(cur),align(v.bytes));
            ++n;
        }
        // Conservative logical estimate; unordered_map allocator overhead and
        // global DAG/result storage are separate, not a hardware cache guarantee.
        return add(add(add(cur,shared),add(n*64,c_.scratch)),
                   align(add(j.reads.size()*sizeof(View),j.after.size()*sizeof(uint64_t))));
    }
public:
    Arena(const std::vector<Resource>& r,Config c):r_(r),c_(c),
        data_(static_cast<uint8_t*>(::operator new(c.budget,std::align_val_t(64)))){}
    void reset(){offsets_.clear();cursor_=shared_=0;}
    bool fits(const Job& j)const{return charge(j,false)<=c_.budget;}
    bool fitsEmpty(const Job& j)const{return charge(j,true)<=c_.budget;}
    std::vector<View> bind(const Job& j,Stats& s,bool fallback){
        std::vector<View> views;views.reserve(j.reads.size());
        if(fallback){for(auto id:j.reads)views.push_back({r_[id].data,r_[id].bytes});return views;}
        const auto cost=charge(j,false);if(cost>c_.budget)throw std::logic_error("budget");
        s.peakCharged=std::max(s.peakCharged,cost);
        // First-use ordering interleaves kinds as requested by the consumer.
        // Copy only once per wave and only after all job dependencies are ready.
        for(auto id:j.reads){
            const auto& v=r_[id];auto f=offsets_.find(id);const bool canonical=v.shared||!c_.pack;
            if(f==offsets_.end()){
                const size_t off=canonical?0:align(cursor_);
                f=offsets_.emplace(id,off).first;
                if(canonical){shared_=add(shared_,align(v.bytes));s.sharedBytes=add(s.sharedBytes,v.bytes);}
                else{
                    if(v.bytes)std::memcpy(data_.get()+off,v.data,v.bytes);
                    cursor_=add(off,align(v.bytes));s.copiedBytes=add(s.copiedBytes,v.bytes);
                }
            }else{s.reusedBytes=add(s.reusedBytes,v.bytes);}
            views.push_back({canonical?v.data:data_.get()+f->second,v.bytes});
        }
        return views;
    }
};
// Callback gets committed predecessor results, immutable inputs, and a distinct
// scratch buffer. Only synchronous completion commits the result. A throwing
// callback aborts execution; no successor is released. Async GPU work is NOT
// considered complete by this API: it needs a separate fence completion adapter.
template<class Callback>
std::vector<uint64_t> run(const std::vector<Resource>& r,const std::vector<Job>& j,
                          const Config& c,Callback&& execute,Stats& s){
    validate(r,j,c);Graph graph(j);Groups groups(r,j,c);
    Arena arena(r,c);s={};s.groups=groups.count();
    std::vector<uint8_t> scratch(c.scratch);
    std::vector<uint64_t> result(j.size());
    std::vector<uint8_t> committed(j.size(),0);
    std::map<uint32_t,std::deque<uint32_t>> ready;
    for(uint32_t i=0;i<j.size();++i)if(!graph.pending[i])ready[groups[i]].push_back(i);
    uint32_t active=std::numeric_limits<uint32_t>::max();
    while(!ready.empty()){
        auto it=ready.find(active);
        if(it==ready.end()){
            it=ready.begin();active=it->first;arena.reset();++s.waves;
        }
        // Bounded lookahead favors ready jobs reusing this group's working set.
        auto& q=it->second;auto pick=q.begin();size_t k=0;
        for(auto x=q.begin();x!=q.end()&&k<16;++x,++k)
            if(arena.fits(j[*x])){pick=x;break;}
        const uint32_t id=*pick;q.erase(pick);if(q.empty())ready.erase(it);
        const auto& job=j[id];
        std::vector<uint64_t> deps;deps.reserve(job.after.size());
        for(auto p:job.after){
            if(!committed[p])throw std::logic_error("uncommitted dependency");
            deps.push_back(result[p]);
        }
        bool fallback=!arena.fitsEmpty(job);
        if(!fallback&&!arena.fits(job)){arena.reset();++s.waves;}
        if(fallback){arena.reset();++s.fallback;}
        auto views=arena.bind(job,s,fallback);
        result[id]=execute(id,views,deps,scratch); // commit point: callback returned
        committed[id]=1;++s.executed;
        for(auto n:graph.next[id])if(--graph.pending[n]==0)ready[groups[n]].push_back(n);
    }
    if(s.executed!=j.size())throw std::logic_error("incomplete execution");
    return result;
}
} // namespace warp::zm006

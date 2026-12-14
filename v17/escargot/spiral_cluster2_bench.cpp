// Independent planning experiment: not the actual ZE010 renderer or a GPU benchmark.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>
namespace ze2 {
constexpr double pi=3.141592653589793;
struct V{double x,y,z;V operator+(V b)const{return{x+b.x,y+b.y,z+b.z};}V operator-(V b)const{return{x-b.x,y-b.y,z-b.z};}V operator*(double s)const{return{x*s,y*s,z*s};}};
double dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
double norm(V a){return std::sqrt(dot(a,a));}
V unit(V a){double n=norm(a);return n>1e-12?a*(1/n):V{0,1,0};}
V mirror(V p,V center,V n){return p-n*(2*dot(p-center,n));}
struct Source {V p;double radius;unsigned triangles;};
struct Receiver{V p,n;double area;};
struct Pair{unsigned receiver,source,cost;double pixels,dist;};
struct Sample {float x,y,z;uint32_t color;};
struct Result{uint64_t used=0,selected=0,receivers=0,unique=0,acquired=0,cacheBytes=0,checksum=0;double weight=0,weightedDetail=0,ms=0;};
using Clock=std::chrono::steady_clock;
void check(bool v,const char* why){if(!v)throw std::runtime_error(why);}
unsigned padded(unsigned n){return ((n+31)/32)*32;}
std::vector<std::array<int,2>> spiral(int n){
    std::vector<std::array<int,2>> out;int x=(n-1)/2,y=x;
    auto add=[&](){if(x>=0&&x<n&&y>=0&&y<n)out.push_back({x,y});};
    add();const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
    for(int len=1,dir=0;out.size()<size_t(n*n);++len)for(int twice=0;twice<2;++twice,++dir)for(int k=0;k<len;++k){x+=dx[dir%4];y+=dy[dir%4];add();}
    return out;
}
struct Cache{
    static constexpr unsigned side=8;
    static constexpr size_t limit=32u*1024u*1024u;
    std::vector<std::vector<Sample>> data;
    std::vector<std::array<int,2>> order=spiral(side);
    size_t bytes=0;
    explicit Cache(size_t n):data(n){}
    bool acquire(unsigned id,const Source& s){
        auto& a=data.at(id);if(!a.empty())return false;
        size_t need=6*side*side*sizeof(Sample);if(bytes+need>limit)return false;
        // Six synthetic canonical box charts; genuine centre-out spiral, each texel once.
        // This is an acquisition model, not WARP mesh/texture capture.
        a.reserve(6*side*side);
        for(int face=0;face<6;++face)for(auto xy:order){
            float u=float((xy[0]+.5)/side*2-1),v=float((xy[1]+.5)/side*2-1),sign=face%2?1.f:-1.f;
            Sample p{};if(face/2==0)p={sign,u,v,0};else if(face/2==1)p={u,sign,v,0};else p={u,v,sign,0};
            p.color=0xff000000u|((id*2654435761u+unsigned(face)*977u)&0xffffffu);
            p.x*=float(s.radius);p.y*=float(s.radius);p.z*=float(s.radius);a.push_back(p);
        }bytes+=a.capacity()*sizeof(Sample);check(bytes<=limit,"cache budget");return true;
    }
};
std::vector<Source> sources(){
    std::vector<Source> s;unsigned state=1907;
    auto rand=[&](){state=1664525u*state+1013904223u;return double(state>>8)/16777216.;};
    for(unsigned i=0;i<1100;++i){
        double a=rand()*2*pi,r=8+75*rand(),y=.5+9*rand(),rad=.25+2.5*rand();
        unsigned n=12+unsigned(std::pow(rand(),3)*45000);
        s.push_back({{r*std::cos(a),y,r*std::sin(a)},rad,n});
    }return s;
}
std::vector<Receiver> receivers(unsigned n){
    std::vector<Receiver> r;
    if(n==1){r.push_back({{0,2,0},{0,0,1},6});return r;}
    if(n==4){for(unsigned i=0;i<n;++i)r.push_back({{double(i)*2-3,.05,0},{0,1,0},18});return r;}
    // Faceted sphere: evenly distributed outward normals. No hardcoded object names.
    for(unsigned i=0;i<n;++i){double y=1-2*(i+.5)/n,a=i*pi*(3-std::sqrt(5.)),q=std::sqrt(1-y*y);V normal{q*std::cos(a),y,q*std::sin(a)};
        r.push_back({normal*6+V{0,6,0},normal,4*pi*36/n});
    }return r;
}
struct Frame{std::vector<std::vector<Pair>> pairs;std::vector<double> area;double weight=0;uint64_t count=0;};
Frame candidates(const std::vector<Source>& s,const std::vector<Receiver>& r,V eye){
    Frame f;f.pairs.resize(r.size());f.area.resize(r.size());
    for(unsigned j=0;j<r.size();++j){const auto& m=r[j];V to=eye-m.p;double d=norm(to),facing=dot(unit(to),m.n);
        if(facing<=.015)continue;
        // Screen footprint at 720p, approximate circular bound and reflection cone.
        double area=std::min(1280.*720.,m.area*480.*480.*facing/(d*d));if(area<4)continue;f.area[j]=area;
        V incoming=unit(m.p-eye),refl=incoming-m.n*(2*dot(incoming,m.n));
        double aperture=std::min(.75,.10+std::sqrt(m.area/pi)/std::max(1.,d));
        for(unsigned k=0;k<s.size();++k){const auto& o=s[k];V delta=o.p-m.p;double dist=norm(delta);
            if(dot(delta,m.n)<-o.radius||dist<1e-8)continue;
            double cosine=dot(unit(delta),refl),cone=std::min(1.5,aperture+std::asin(std::min(1.,o.radius/dist)));
            if(cosine<std::cos(cone))continue;
            double pixels=std::min(area,pi*std::pow(480*o.radius/(d+dist),2));
            if(pixels<.25)continue;
            f.pairs[j].push_back({j,k,padded(o.triangles),pixels,dist+d});f.weight+=pixels;++f.count;
        }
    }return f;
}
using Previous=std::vector<std::vector<unsigned char>>;
Previous history(size_t n,size_t s){return Previous(n,std::vector<unsigned char>(s));}
void record(Result& out,const Pair& p,unsigned cost,std::vector<unsigned char>& seen,std::vector<unsigned char>& active,Previous& next){
    check(cost>=32&&cost%32==0,"padded allocation alignment");
    check(!next[p.receiver][p.source],"duplicate pair allocation");
    out.used+=cost;++out.selected;out.weight+=p.pixels;
    // Detail proxy only: budget fraction, not image quality.
    out.weightedDetail+=p.pixels*std::min(1.,double(cost)/p.cost);
    if(!seen[p.source]){seen[p.source]=1;++out.unique;}
    if(!active[p.receiver]){active[p.receiver]=1;++out.receivers;}
    next[p.receiver][p.source]=1;
}
Result legacy(const Frame& f,unsigned nSource,unsigned cap,Previous& prev){
    auto start=Clock::now();Result out;auto next=history(f.pairs.size(),nSource);
    std::vector<unsigned char> seen(nSource),active(f.pairs.size());
    std::vector<unsigned> order(f.pairs.size());std::iota(order.begin(),order.end(),0);
    std::stable_sort(order.begin(),order.end(),[&](unsigned a,unsigned b){return f.area[a]>f.area[b];});
    order.erase(std::remove_if(order.begin(),order.end(),[&](unsigned a){return f.area[a]==0;}),order.end());
    if(order.size()>24)order.resize(24);
    unsigned base=order.size()>4?cap*3/4:cap,extra=order.size()>4?(cap-base)/unsigned(order.size()-4):0,baseUsed=0;
    // Model of resident ZE010: four principal surfaces, 20 extra, locks then nearest,
    // atomic full-object admission. Does not emulate BVH, atlas packing or every source block.
    std::vector<Pair> main;
    for(size_t j=0;j<std::min<size_t>(4,order.size());++j)main.insert(main.end(),f.pairs[order[j]].begin(),f.pairs[order[j]].end());
    auto cmp=[&](const Pair& a,const Pair& b){bool x=prev[a.receiver][a.source]!=0,y=prev[b.receiver][b.source]!=0;if(x!=y)return x;return a.dist!=b.dist?a.dist<b.dist:(a.receiver!=b.receiver?a.receiver<b.receiver:a.source<b.source);};
    std::stable_sort(main.begin(),main.end(),cmp);
    for(auto p:main)if(p.cost<=base-baseUsed&&p.cost<=cap-out.used){record(out,p,p.cost,seen,active,next);baseUsed+=p.cost;}
    for(size_t j=4;j<order.size();++j){auto list=f.pairs[order[j]];std::stable_sort(list.begin(),list.end(),cmp);unsigned used=0;for(auto p:list)if(p.cost<=extra-used&&p.cost<=cap-out.used){record(out,p,p.cost,seen,active,next);used+=p.cost;}}
    prev.swap(next);out.ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();return out;
}
unsigned proxy(const Pair& p){
    // Full geometry for small native objects; screen-area-adaptive proxy for others.
    unsigned n=p.pixels<16?32:p.pixels<64?64:p.pixels<256?128:p.pixels<1024?512:p.pixels<4096?1024:2048;
    return std::min(p.cost,n);
}
Result clustered(const Frame& f,const std::vector<Source>& s,const std::vector<Receiver>& r,V eye,unsigned cap,Previous& prev,Cache& cache,bool lod){
    auto start=Clock::now();Result out;auto next=history(f.pairs.size(),s.size());
    std::vector<unsigned char> seen(s.size()),active(f.pairs.size());
    std::vector<Pair> all;for(auto& list:f.pairs)all.insert(all.end(),list.begin(),list.end());
    auto target=[&](const Pair& p){return lod?proxy(p):p.cost;};
    std::vector<unsigned> costs(f.pairs.size()*s.size());
    auto index=[&](const Pair& p){return size_t(p.receiver)*s.size()+p.source;};
    auto score=[&](const Pair& p){return p.pixels/std::sqrt(double(target(p)))*(prev[p.receiver][p.source]?1.12:1.);};
    std::stable_sort(all.begin(),all.end(),[&](const Pair& a,const Pair& b){double x=score(a),y=score(b);return x!=y?x>y:(a.receiver!=b.receiver?a.receiver<b.receiver:a.source<b.source);});
    auto add=[&](const Pair& p,unsigned cost){
        if(cost>cap-out.used||next[p.receiver][p.source])return;
        if(!seen[p.source])out.acquired+=cache.acquire(p.source,s[p.source]);
        if(cache.data[p.source].empty())return;
        record(out,p,cost,seen,active,next);costs[index(p)]=cost;
        // Verify each mirror's own transform using one acquired sample; the bank is shared.
        const auto& q=cache.data[p.source].front();V point=s[p.source].p+V{q.x,q.y,q.z};
        V reflected=mirror(point,r[p.receiver].p,r[p.receiver].n);
        double z=norm(reflected-eye);out.checksum+=uint64_t(z*1000.);
    };
    // First pass: reserve at least one coarse source per eligible reflector when affordable.
    for(const auto& p:all)if(!active[p.receiver])add(p,lod?std::min(p.cost,32u):p.cost);
    // Second pass: cover other sources at an area-dependent cost, degrading before dropping.
    for(const auto& p:all)if(!next[p.receiver][p.source]){unsigned cost=target(p);while(lod&&cost>cap-out.used&&cost>32)cost=std::max(32u,(cost/64u)*32u);add(p,cost);}
    // Third pass: upgrade admitted proxy levels without re-acquisition.
    if(lod)for(const auto& p:all){auto& old=costs[index(p)];if(!old)continue;
        unsigned wanted=target(p);if(wanted<=old)continue;
        unsigned extra=std::min(wanted-old,unsigned((cap-out.used)/32)*32u);
        out.used+=extra;old+=extra;out.weightedDetail+=p.pixels*double(extra)/p.cost;
    }
    prev.swap(next);out.cacheBytes=cache.bytes;
    out.ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();return out;
}
// Sparse frame history: memory scales with admitted pairs, not receivers*sources.
// Rank keys and target costs are evaluated once, rather than in every sort comparison.
struct SparseHistory{std::vector<uint64_t> selected;};
struct RankedPair{const Pair* p;uint64_t key;double score;unsigned target,allocated=0;};
Result clusteredFast(const Frame& f,const std::vector<Source>& s,const std::vector<Receiver>& r,V eye,unsigned cap,SparseHistory& prev,Cache& cache,bool lod){
    auto start=Clock::now();Result out;
    std::vector<unsigned char> seen(s.size()),active(f.pairs.size());
    std::vector<RankedPair> ranked;ranked.reserve(size_t(f.count));
    for(auto& list:f.pairs)for(const auto& p:list){
        uint64_t key=uint64_t(p.receiver)*s.size()+p.source;
        unsigned target=lod?proxy(p):p.cost;
        bool retained=std::binary_search(prev.selected.begin(),prev.selected.end(),key);
        ranked.push_back({&p,key,p.pixels/std::sqrt(double(target))*(retained?1.12:1.),target,0});
    }
    std::sort(ranked.begin(),ranked.end(),[](const RankedPair& a,const RankedPair& b){return a.score!=b.score?a.score>b.score:a.key<b.key;});
    std::vector<uint64_t> next;next.reserve(std::min<size_t>(ranked.size(),cap/32));
    auto add=[&](RankedPair& item,unsigned cost){
        if(cost>cap-out.used||item.allocated)return;
        const auto& p=*item.p;
        if(!seen[p.source])out.acquired+=cache.acquire(p.source,s[p.source]);
        if(cache.data[p.source].empty())return;
        check(cost>=32&&cost%32==0,"fast padded allocation");
        item.allocated=cost;next.push_back(item.key);
        out.used+=cost;++out.selected;out.weight+=p.pixels;
        out.weightedDetail+=p.pixels*std::min(1.,double(cost)/p.cost);
        if(!seen[p.source]){seen[p.source]=1;++out.unique;}
        if(!active[p.receiver]){active[p.receiver]=1;++out.receivers;}
        const auto& q=cache.data[p.source].front();V point=s[p.source].p+V{q.x,q.y,q.z};
        V reflected=mirror(point,r[p.receiver].p,r[p.receiver].n);
        out.checksum+=uint64_t(norm(reflected-eye)*1000.);
    };
    for(auto& item:ranked)if(!active[item.p->receiver])add(item,lod?std::min(item.p->cost,32u):item.p->cost);
    for(auto& item:ranked)if(!item.allocated){
        unsigned cost=item.target;
        while(lod&&cost>cap-out.used&&cost>32)cost=std::max(32u,(cost/64u)*32u);
        add(item,cost);
    }
    if(lod)for(auto& item:ranked)if(item.allocated&&item.target>item.allocated){
        unsigned extra=std::min(item.target-item.allocated,unsigned((cap-out.used)/32)*32u);
        out.used+=extra;item.allocated+=extra;out.weightedDetail+=item.p->pixels*double(extra)/item.p->cost;
    }
    std::sort(next.begin(),next.end());
    check(std::adjacent_find(next.begin(),next.end())==next.end(),"fast duplicate pair");
    prev.selected.swap(next);
    out.cacheBytes=cache.bytes;
    out.ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    return out;
}
void parity(const Result& a,const Result& b,const Previous& dense,const SparseHistory& sparse,unsigned n){
    check(a.used==b.used&&a.selected==b.selected&&a.receivers==b.receivers&&a.unique==b.unique&&a.acquired==b.acquired&&a.cacheBytes==b.cacheBytes&&a.checksum==b.checksum,"fast integer parity");
    check(a.weight==b.weight&&a.weightedDetail==b.weightedDetail,"fast score parity");
    std::vector<uint64_t> keys;
    for(size_t j=0;j<dense.size();++j)for(unsigned k=0;k<n;++k)if(dense[j][k])keys.push_back(uint64_t(j)*n+k);
    check(keys==sparse.selected,"fast exact history parity");
}
struct Sum{double ms=0,coverage=0,detail=0,receivers=0,pairs=0,unique=0,used=0,acquired=0;uint64_t memory=0;unsigned frames=0;};
void append(Sum& a,const Result& r,const Frame& f){
    a.ms+=r.ms;a.coverage+=f.weight?r.weight/f.weight:1;a.detail+=f.weight?r.weightedDetail/f.weight:1;
    unsigned n=0;for(auto& p:f.pairs)if(!p.empty())++n;
    a.receivers+=n?double(r.receivers)/n:1;a.pairs+=r.selected;a.unique+=r.unique;a.used+=r.used;a.acquired+=r.acquired;a.memory=std::max(a.memory,r.cacheBytes);++a.frames;
}
}
int main(int argc,char** argv){
    using namespace ze2;
    try{
        for(int n:{1,2,3,8,16}){auto q=spiral(n);std::vector<int> seen(n*n);for(auto p:q)++seen[p[1]*n+p[0]];check(q.size()==size_t(n*n)&&std::all_of(seen.begin(),seen.end(),[](int x){return x==1;}),"spiral coverage");}
        V p{1,2,3},c{2,0,1},n=unit({1,1,2});check(norm(mirror(mirror(p,c,n),c,n)-p)<1e-10,"reflection involution");
        auto s=sources();std::ofstream csv(argc>1?argv[1]:"ze2.csv");
        check(bool(csv),"csv output");
        csv<<"mirrors,cap,algorithm,frames,mean_plan_ms,weighted_coverage,detail_proxy,receiver_coverage,mean_pairs,mean_unique_sources,mean_padded_triangles,unique_acquisitions,peak_atlas_bytes\n";
        for(unsigned count:{1u,4u,24u,64u,620u}){
            auto r=receivers(count);std::vector<Frame> frames;std::vector<V> eyes;
            for(unsigned k=0;k<48;++k){double a=(k+.5)*2*pi/48;V eye{15*std::cos(a),7+std::sin(a*2),15*std::sin(a)};eyes.push_back(eye);frames.push_back(candidates(s,r,eye));}
            for(unsigned cap:{120000u,250000u,300000u,400000u}){
                for(int mode:{0,1,2,3,4}){
                    auto prev=history(r.size(),s.size());Cache cache(s.size());SparseHistory sparse;Cache referenceCache(s.size());Sum sum;
                    for(size_t k=0;k<frames.size();++k){
                        Result res;
                        if(mode>=3){res=clusteredFast(frames[k],s,r,eyes[k],cap,sparse,cache,mode==4);auto ref=clustered(frames[k],s,r,eyes[k],cap,prev,referenceCache,mode==4);parity(ref,res,prev,sparse,unsigned(s.size()));}
                        else res=mode?clustered(frames[k],s,r,eyes[k],cap,prev,cache,mode==2):legacy(frames[k],unsigned(s.size()),cap,prev);
                        check(res.used<=cap,"triangle ceiling");check(res.weight<=frames[k].weight+1e-6,"duplicate pair");
                        append(sum,res,frames[k]);
                    }
                    double f=sum.frames;
                    auto row=[&](std::ostream& o){o<<std::fixed<<std::setprecision(5)<<count<<','<<cap<<','<<(mode==0?"legacy_model":mode==1?"cluster_full":mode==2?"cluster_lod":mode==3?"fast_full":"fast_lod")<<','<<sum.frames<<','<<sum.ms/f<<','<<sum.coverage/f<<','<<sum.detail/f<<','<<sum.receivers/f<<','<<sum.pairs/f<<','<<sum.unique/f<<','<<sum.used/f<<','<<sum.acquired<<','<<sum.memory<<'\n';};
                    row(csv);row(std::cout);
                }
            }
        }
        check(bool(csv),"csv write");return 0;
    }catch(const std::exception& e){std::cerr<<"ZE2 FAIL "<<e.what()<<'\n';return 1;}
}

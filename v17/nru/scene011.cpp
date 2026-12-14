// NRU 010: shared learned row vocabulary, sparse motif composition, authored RGB patches.
// Far-field learned patterns, exact planar/near-field fallback, bounded tile cache.
#include "runtime003_core.h"
#include "tile_codec006.h"
#include "row_codec010.h"
#include <cmath>
#include <cstring>
#include <filesystem>
#include <list>
#include <unordered_map>
#include <memory>
#include <iomanip>
#include <sstream>
#include <unordered_set>
#include <numeric>
namespace n4 {
namespace fs=std::filesystem;
using nru003::require;
constexpr double Pi=3.14159265358979323846,Near=.05;
struct V{
    double x=0,y=0,z=0;
    V operator+(V b)const{return {x+b.x,y+b.y,z+b.z};}
    V operator-(V b)const{return {x-b.x,y-b.y,z-b.z};}
    V operator*(double s)const{return {x*s,y*s,z*s};}
};
double dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
double len(V v){return std::sqrt(dot(v,v));}
V unit(V v){double l=len(v);require(l>1.e-10&&std::isfinite(l),"invalid basis");return v*(1/l);}
V rot(V v,double c,double s){return {v.x*c+v.z*s,v.y,-v.x*s+v.z*c};}
struct Read{
    std::ifstream in;
    explicit Read(const fs::path& p):in(p,std::ios::binary){require(bool(in),"cannot open file");}
    unsigned u8(){return nru003::byte(in);}
    uint16_t u16(){auto a=u8(),b=u8();return uint16_t(a|(b<<8));}
    uint32_t u32(){uint32_t x=0;for(int i=0;i<4;++i)x|=uint32_t(u8())<<(i*8);return x;}
    uint64_t u64(){uint64_t x=0;for(int i=0;i<8;++i)x|=uint64_t(u8())<<(i*8);return x;}
    int i16(){int x=u16();return x<32768?x:x-65536;}
    float f32(){auto u=u32();float f;static_assert(sizeof(f)==4,"float32 required");
        std::memcpy(&f,&u,4);require(std::isfinite(f),"invalid float");return f;}
    V vec(){return {f32(),f32(),f32()};}
    std::string str(size_t n){std::string s;for(size_t i=0;i<n;++i)s+=char(u8());return s;}
    void magic(const char* x){require(str(4)==x,"invalid magic");}
    void seek(uint64_t n){require(n<=uint64_t(std::numeric_limits<std::streamoff>::max()),"invalid offset");
        in.seekg(std::streamoff(n));require(bool(in),"seek failed");}
};
struct Family{uint32_t mode=0,model=0;V ratio,center;double radius=0;};
struct Obj{uint32_t family=0;V pos,center;double scale=1,c=1,s=0,radius=1;uint32_t rgb=0;unsigned opacity=255;};
struct Cam{std::string name;V pos,target;double fov=70;};
std::string fileid(uint32_t n,const char* ext){std::ostringstream s;s<<std::setw(5)<<std::setfill('0')<<n<<ext;return s.str();}
struct Scene{
    fs::path root;std::vector<Family> fam;std::vector<Obj> objs;std::vector<Cam> cams;
    explicit Scene(fs::path p):root(std::move(p)){
        Read r(root/"scene.nru");r.magic("NRS4");
        auto nf=r.u32(),no=r.u32(),nc=r.u32();
        require(nf>0&&nf<=100000&&no>0&&no<=1000000&&nc<=10000,"invalid scene counts");
        for(uint32_t i=0;i<nf;++i){
            require(r.u32()==i,"family ID mismatch");Family f;
            f.mode=r.u32();f.model=r.u32();f.ratio=r.vec();f.center=r.vec();f.radius=r.f32();
            require(f.mode<=3&&f.radius>0&&f.ratio.x>0&&f.ratio.y>0&&f.ratio.z>0,"invalid family");
            require(f.mode!=2||f.model<100000,"invalid model ID");fam.push_back(f);
        }
        for(uint32_t i=0;i<no;++i){
            Obj o;o.family=r.u32();o.pos=r.vec();o.scale=r.f32();double a=r.f32()*Pi/180;
            o.rgb=r.u32();o.opacity=r.u8();require(o.family<nf&&o.scale>0,"invalid object");
            o.c=std::cos(a);o.s=std::sin(a);const auto& f=fam[o.family];
            o.center=o.pos+rot(f.center*o.scale,o.c,o.s);o.radius=f.radius*o.scale;objs.push_back(o);
        }
        for(uint32_t i=0;i<nc;++i){
            Cam c;c.name=r.str(r.u8());c.pos=r.vec();c.target=r.vec();c.fov=r.f32();
            require(c.fov>1&&c.fov<179,"invalid FOV");cams.push_back(c);
        }
        require(r.in.peek()==EOF,"trailing scene bytes");
    }
};
struct Block{V lo,hi;uint32_t begin=0,end=0;};
struct Mesh{std::vector<V> v;std::vector<std::array<uint32_t,3>> f;std::vector<Block> blocks;std::vector<std::vector<Block>> levels;std::unordered_map<uint32_t,std::array<uint32_t,4>> quads;};
void buildBlocks(Mesh& m){
    // Consecutive groups preserve submission order, even for transparent meshes.
    // Bounds are conservative, not a simplification of the mesh.
    constexpr uint32_t Group=32;
    for(uint32_t begin=0;begin<m.f.size();begin+=Group){
        Block b;b.begin=begin;b.end=std::min(uint32_t(m.f.size()),begin+Group);
        b.lo=b.hi=m.v[m.f[begin][0]];
        for(uint32_t i=begin;i<b.end;++i)for(auto k:m.f[i]){
            V a=m.v[k];
            b.lo={std::min(b.lo.x,a.x),std::min(b.lo.y,a.y),std::min(b.lo.z,a.z)};
            b.hi={std::max(b.hi.x,a.x),std::max(b.hi.y,a.y),std::max(b.hi.z,a.z)};
        }
        m.blocks.push_back(b);
    }
}
void loadLevels(Mesh& m,fs::path path){
    path.replace_extension(".nrb");Read r(path);r.magic("NRB8");
    require(r.u32()==m.v.size()&&r.u32()==m.f.size(),"hierarchy/source count mismatch");
    auto n=r.u32();require(n>0&&n<=16,"hierarchy levels");
    for(uint32_t level=0;level<n;++level){
        uint32_t group=16u<<level,nodes=r.u32(),expected=(uint32_t(m.f.size())+group-1)/group;
        require(nodes==expected,"hierarchy nodes");
        std::vector<Block> blocks;blocks.reserve(nodes);
        for(uint32_t i=0;i<nodes;++i){
            Block b;b.lo=r.vec();b.hi=r.vec();b.begin=i*group;b.end=std::min(uint32_t(m.f.size()),(i+1)*group);
            require(b.lo.x<=b.hi.x&&b.lo.y<=b.hi.y&&b.lo.z<=b.hi.z,"hierarchy bounds");
            blocks.push_back(b);
        }
        m.levels.push_back(std::move(blocks));
    }
    require(m.levels.back().size()==1&&r.in.peek()==EOF,"hierarchy root or length");
}
void loadPrimitives(Mesh& m,fs::path path){
    path.replace_extension(".nrp9");Read r(path);r.magic("NRP9");
    require(r.u32()==m.v.size()&&r.u32()==m.f.size(),"primitive/source count mismatch");
    uint32_t n=r.u32();require(n<=m.f.size()/2,"primitive count");
    uint32_t prev=0;
    for(uint32_t i=0;i<n;++i){
        uint32_t id=r.u32();std::array<uint32_t,4> q={r.u32(),r.u32(),r.u32(),r.u32()};
        require(id+1<m.f.size()&&id/32==(id+1)/32&&(!i||id>prev+1),"invalid pair order");
        for(auto k:q)require(k<m.v.size(),"invalid primitive vertex");
        // Verify the exact coordinate set and diagonal against both original triangles.
        auto eq=[](V a,V b){return a.x==b.x&&a.y==b.y&&a.z==b.z;};
        auto contains=[&](const std::array<uint32_t,3>& f,uint32_t k){
            for(auto j:f)if(eq(m.v[j],m.v[k]))return true;
            return false;
        };
        require(contains(m.f[id],q[0])&&contains(m.f[id],q[1])&&contains(m.f[id],q[2])
             &&contains(m.f[id+1],q[0])&&contains(m.f[id+1],q[2])&&contains(m.f[id+1],q[3]),"invalid primitive topology");
        V a=m.v[q[0]],b=m.v[q[1]],c=m.v[q[2]],d=m.v[q[3]];
        double scale=std::max({len(b-a),len(d-a),1.e-12});
        require(len(c-(b+d-a))<=scale*2.00001e-7&&len(cross(b-a,d-a))>scale*scale*1.e-8,"invalid affine primitive");
        m.quads.emplace(id,q);prev=id;
    }
    require(r.in.peek()==EOF,"trailing primitive bytes");
}
Mesh loadMesh(const fs::path& path,bool tree=false,bool primitives=false){
    Read r(path);r.magic("NRG4");auto nv=r.u32(),nf=r.u32();
    require(nv>0&&nv<=200000&&nf>0&&nf<=80000,"mesh count limit");
    Mesh m;m.v.reserve(nv);m.f.reserve(nf);
    for(uint32_t i=0;i<nv;++i)m.v.push_back(r.vec());
    for(uint32_t i=0;i<nf;++i){std::array<uint32_t,3> a={r.u32(),r.u32(),r.u32()};
        require(a[0]<nv&&a[1]<nv&&a[2]<nv,"mesh index");m.f.push_back(a);}
    if(tree)loadLevels(m,path);else buildBlocks(m);
    if(primitives)loadPrimitives(m,path);
    return m;
}
struct Tile{
    std::array<uint8_t,4096>a{};std::array<uint16_t,4096>d{};
    std::array<uint16_t,65> rowOffsets{};std::vector<uint16_t> runs{};
    void prepareRuns(){
        runs.clear();
        for(unsigned y=0;y<64;++y){
            rowOffsets[y]=uint16_t(runs.size());unsigned x=0;
            while(x<64){while(x<64&&(!a[y*64+x]||!d[y*64+x]))++x;
                unsigned begin=x;while(x<64&&a[y*64+x]&&d[y*64+x])++x;
                if(begin<x)runs.push_back(uint16_t(begin|(x<<7)));
            }
        }
        rowOffsets[64]=uint16_t(runs.size());
    }
};
Tile atlas(const fs::path& path,int yaw,int elev){
    Read r(path);r.magic("NRA4");auto ny=r.u16(),ne=r.u16();require(ny>1&&ny<=360&&ne>1&&ne<=181,"atlas count");
    int bi=0,bj=0,bd=1000;
    for(int i=0;i<ny;++i){int a=r.i16();require(a>=0&&a<360,"atlas yaw");
        int d=std::abs(a-yaw);d=std::min(d,360-d);if(d<bd){bd=d;bi=i;}}
    bd=1000;for(int j=0;j<ne;++j){int a=r.i16();require(a>=-90&&a<=90,"atlas elevation");
        int d=std::abs(a-elev);if(d<bd){bd=d;bj=j;}}
    uint64_t start=uint64_t(r.in.tellg());r.seek(start+8*(uint64_t(bj)*ny+bi));r.seek(r.u64());
    Tile t;auto n=r.u16();require(n<=4096,"atlas runs");
    for(int i=0;i<n;++i){unsigned y=r.u8(),x=r.u8(),l=r.u8();
        require(y<64&&x<64&&l>0&&x+l<=64,"atlas span");
        for(unsigned j=0;j<l;++j){auto k=y*64+x+j;t.a[k]=uint8_t(r.u8());t.d[k]=r.u16();}}
    return t;
}
// Read-only baked cache attached to the immutable scene package.
// Records are explicit little-endian, keyed by model/family and quantized pose.
// Runtime never writes the cache. Bake to a temporary file and publish on success.
constexpr uint64_t TileBytes=4096*3;
struct Baked{
    std::unique_ptr<Read> reader;
    struct Record{uint64_t offset;uint32_t bytes;};
    std::unordered_map<uint64_t,Record> offsets;
    bool compact=false;
    explicit Baked(const fs::path& path){
        if(!fs::exists(path))return;
        reader=std::make_unique<Read>(path);auto& r=*reader;
        auto magic=r.str(4);require(magic=="NRT5"||magic=="NRT6","invalid bank magic");compact=magic=="NRT6";
        auto n=r.u32();require(n<=200000,"baked cache count");
        auto end=fs::file_size(path);
        if(!compact)require(end==8+uint64_t(n)*(8+TileBytes),"baked cache size");
        for(uint32_t i=0;i<n;++i){
            auto key=r.u64();uint32_t bytes=compact?r.u32():uint32_t(TileBytes);auto pos=uint64_t(r.in.tellg());
            require(bytes>0&&bytes<=TileBytes+1&&pos<=end&&bytes<=end-pos,"invalid bank record");
            require(offsets.emplace(key,Record{pos,bytes}).second,"duplicate baked tile");
            r.seek(pos+bytes);
        }
        require(uint64_t(r.in.tellg())==end,"trailing bank data");
    }
    bool get(uint64_t key,Tile& t){
        auto it=offsets.find(key);if(it==offsets.end())return false;
        reader->seek(it->second.offset);
        nru6::Raw p{};
        if(compact){std::vector<uint8_t> v(it->second.bytes);
            reader->in.read(reinterpret_cast<char*>(v.data()),std::streamsize(v.size()));
            require(bool(reader->in),"truncated compact tile");p=nru6::decode(v);
        }else{
            reader->in.read(reinterpret_cast<char*>(p.data()),std::streamsize(p.size()));
            require(bool(reader->in),"truncated baked tile");
        }
        for(size_t i=0;i<t.a.size();++i){t.a[i]=p[3*i];t.d[i]=uint16_t(p[3*i+1]|(unsigned(p[3*i+2])<<8));}
        return true;
    }
};
#include "motif_bank010.h"
#include "image_bank010.h"
#include "color_motif011.h"
// Offline conversion of all original records; every record is decoded and compared
// before publication. No original data are deleted by this tool.
void compressBank(const fs::path& source,const fs::path& dest){
    nru6::selftest();Read r(source);r.magic("NRT5");uint32_t count=r.u32();
    require(count<=200000&&fs::file_size(source)==8+uint64_t(count)*(8+TileBytes),"source bank size");
    fs::path tmp=dest.string()+".tmp";
    std::ofstream out(tmp,std::ios::binary);require(bool(out),"cannot create compact bank");
    auto le=[&](uint64_t x,unsigned n){for(unsigned i=0;i<n;++i)out.put(char((x>>(8*i))&255));};
    out.write("NRT6",4);le(count,4);
    uint64_t rawCount=0;std::unordered_set<uint64_t> seen;
    for(uint32_t i=0;i<count;++i){
        auto key=r.u64();require(seen.insert(key).second,"duplicate source key");
        nru6::Raw p{};r.in.read(reinterpret_cast<char*>(p.data()),std::streamsize(p.size()));require(bool(r.in),"source truncated");
        auto v=nru6::encode(p);require(nru6::decode(v)==p,"tile roundtrip");
        rawCount+=v[0]==0;le(key,8);le(v.size(),4);
        out.write(reinterpret_cast<const char*>(v.data()),std::streamsize(v.size()));
    }
    out.close();require(bool(out),"compact bank write");
    require(!fs::exists(dest),"destination exists");fs::rename(tmp,dest);
    // Verify complete bank reader, including indexing and all stored data.
    Baked b(dest);require(b.offsets.size()==count,"compact count");
    r.seek(8);
    for(uint32_t i=0;i<count;++i){
        auto key=r.u64();nru6::Raw p{};r.in.read(reinterpret_cast<char*>(p.data()),std::streamsize(p.size()));
        require(bool(r.in),"source truncated");Tile t;require(b.get(key,t),"missing key");
        for(size_t j=0;j<t.a.size();++j)
            require(t.a[j]==p[3*j]&&t.d[j]==uint16_t(p[3*j+1]|(unsigned(p[3*j+2])<<8)),"bank mismatch");
    }
    std::cout<<"NRU006 bank verified; tiles="<<count<<" raw fallback="<<rawCount
             <<" original bytes="<<fs::file_size(source)<<" compact bytes="<<fs::file_size(dest)<<'\n';
}
struct BakeWriter{
    fs::path path,tmp;std::ofstream out;std::unordered_set<uint64_t> keys;bool committed=false;
    explicit BakeWriter(fs::path p):path(std::move(p)),tmp(path.string()+".tmp"),out(tmp,std::ios::binary){
        require(bool(out),"cannot create bake");out.write("NRT5",4);le(0,4);
    }
    void le(uint64_t n,unsigned count){for(unsigned i=0;i<count;++i)out.put(char((n>>(8*i))&255));}
    void add(uint64_t key,const Tile& t){
        if(!keys.insert(key).second)return;
        require(keys.size()<=200000,"bake budget exceeded");le(key,8);
        std::array<unsigned char,TileBytes> p{};
        for(size_t i=0;i<t.a.size();++i){p[3*i]=t.a[i];p[3*i+1]=uint8_t(t.d[i]);p[3*i+2]=uint8_t(t.d[i]>>8);}
        out.write(reinterpret_cast<const char*>(p.data()),std::streamsize(p.size()));
        require(bool(out),"bake write failed");
    }
    void finish(){out.seekp(4);le(keys.size(),4);out.close();require(bool(out),"bake close failed");
        if(fs::exists(path))fs::remove(path);
        fs::rename(tmp,path);committed=true;}
    ~BakeWriter(){if(!committed){out.close();std::error_code ec;fs::remove(tmp,ec);}}
};
template<class T> struct Cache{
    using Entry=std::pair<uint64_t,T>;
    size_t max;std::list<Entry> rows;std::unordered_map<uint64_t,typename std::list<Entry>::iterator> map;
    explicit Cache(size_t n):max(n){}
    template<class F> const T& get(uint64_t k,F make,bool& hit){
        auto i=map.find(k);hit=i!=map.end();
        if(hit){rows.splice(rows.begin(),rows,i->second);return i->second->second;}
        if(rows.size()>=max){map.erase(rows.back().first);rows.pop_back();}
        rows.emplace_front(k,make());map[k]=rows.begin();return rows.front().second;
    }
};
struct Stats{uint64_t visible=0,culled=0,boxes=0,tiles=0,exact=0,hit=0,miss=0,stamps=0,tri=0,pixels=0,reused=0,baked=0,hidden=0,emptyTri=0,hiddenTri=0,projected=0,blocks=0,skippedBlocks=0,skippedFaces=0,transforms=0,objectsHidden=0,nodes=0,treeSkipped=0,depthCells=0,depthHits=0,quads=0,quadFallback=0,spanRows=0,interpolated=0,colorTiles=0,colorFallback=0,texturedTriangles=0;};
struct View{
    V pos,right,up,forward;double f;int w,h;
    View(const Cam& c,int W,int H):pos(c.pos),forward(unit(c.target-c.pos)),w(W),h(H){
        V axis=std::abs(forward.y)>.999?V{0,0,1}:V{0,1,0};
        right=unit(cross(forward,axis));up=cross(right,forward);
        f=(H*.5)/std::tan(c.fov*Pi/360);
    }
    V local(V p)const{auto q=p-pos;return {dot(q,right),dot(q,up),dot(q,forward)};}
    V screen(V p)const{return {w*.5+p.x*f/p.z,h*.5-p.y*f/p.z,1/p.z};}
    bool visible(V p,double r)const{
        if(p.z+r<Near)return false;
        double tx=w*.5/f,ty=h*.5/f;
        return std::abs(p.x)<=p.z*tx+r*std::sqrt(1+tx*tx)&&
               std::abs(p.y)<=p.z*ty+r*std::sqrt(1+ty*ty);
    }
};
uint32_t shade(uint32_t rgb,double k){
    auto c=[&](int s){return uint32_t(std::clamp(std::lround(((rgb>>s)&255)*k),0l,255l));};
    return c(16)<<16|c(8)<<8|c(0);
}
struct Frame{
    int w,h;std::vector<uint32_t> rgb;std::vector<float> z;mutable Stats st;bool fast=false;bool hierarchical=false;
    // Optional ownership confidence for independent frame interpolation.
    bool trackSamples=false;std::vector<uint8_t> solid;
    static constexpr int Cell=8;
    int cw;bool coarse=false;mutable std::vector<float> low;mutable std::vector<uint8_t> dirty;
    Frame(int W,int H):w(W),h(H),rgb(size_t(W)*H),z(rgb.size()),cw((W+Cell-1)/Cell),low(size_t(cw)*((H+Cell-1)/Cell)),dirty(low.size()){}
    void clear(){std::fill(rgb.begin(),rgb.end(),0x64798b);std::fill(z.begin(),z.end(),0.f);st={};
        if(coarse){std::fill(low.begin(),low.end(),0.f);std::fill(dirty.begin(),dirty.end(),0);}
        if(trackSamples)solid.assign(rgb.size(),0);}
    void changed(int x,int y){if(coarse)dirty[size_t(y/Cell)*cw+x/Cell]=1;}
    void pixel(int x,int y,double iz,uint32_t col,unsigned a,bool transparent){
        if(a==0||iz<=0)return;
        size_t k=size_t(y)*w+x;float q=float(iz);if(q<=z[k])return;
        if(a==255)rgb[k]=col;
        else {uint32_t v=rgb[k],c=0;for(unsigned s:{0u,8u,16u})c|=((((v>>s)&255)*(255-a)+((col>>s)&255)*a+127)/255)<<s;rgb[k]=c;}
        if(trackSamples)solid[k]=uint8_t(!transparent&&a==255);
        if(!transparent){z[k]=q;changed(x,y);}
        ++st.pixels;
    }
    // Conservative against already submitted depth. Preserve original draw order,
    // partial alpha and transparency semantics. Strict bound on float inverse depth.
    bool hidden(int x0,int y0,int x1,int y1,double nearest)const{
        if(x0>=x1||y0>=y1)return true;
        if(!std::isfinite(nearest)||nearest<=0)return false;
        float limit=std::nextafter(float(nearest),std::numeric_limits<float>::infinity());
        if(z[size_t(y0)*w+x0]<limit||z[size_t(y1-1)*w+x1-1]<limit)return false;
        if(!coarse||(x1-x0)*(y1-y0)<128){
            for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)if(z[size_t(y)*w+x]<limit)return false;
            return true;
        }
        // Depth only increases. Old minima are safe lower bounds even when dirty.
        // Recompute only queried full cells that cannot already prove occlusion.
        for(int by=y0/Cell;by<=(y1-1)/Cell;++by)for(int bx=x0/Cell;bx<=(x1-1)/Cell;++bx){
            int l=bx*Cell,t=by*Cell,r=std::min(w,l+Cell),b=std::min(h,t+Cell);
            size_t k=size_t(by)*cw+bx;
            if(low[k]>=limit){++st.depthHits;continue;}
            if(l>=x0&&t>=y0&&r<=x1&&b<=y1){
                if(dirty[k]){
                    float v=std::numeric_limits<float>::infinity();
                    for(int y=t;y<b;++y)for(int x=l;x<r;++x)v=std::min(v,z[size_t(y)*w+x]);
                    low[k]=v;dirty[k]=0;++st.depthCells;
                }
                if(low[k]<limit)return false;
            }else{
                for(int y=std::max(t,y0);y<std::min(b,y1);++y)
                    for(int x=std::max(l,x0);x<std::min(r,x1);++x)if(z[size_t(y)*w+x]<limit)return false;
            }
        }
        return true;
    }
    // Projected bounds from a convex box enclose every point when z>near.
    // Return false for a near-plane crossing (exact clipping must handle it).
    bool rejectedBounds(const std::array<V,8>& corners,const View& view)const{
        double minz=corners[0].z,maxz=minz;
        for(auto p:corners){minz=std::min(minz,p.z);maxz=std::max(maxz,p.z);}
        if(maxz<Near-1.e-9)return true;
        if(minz<=Near+1.e-9)return false;
        double l=1.e300,t=l,r=-l,b=-l;
        for(auto p:corners){V a=view.screen(p);l=std::min(l,a.x);r=std::max(r,a.x);t=std::min(t,a.y);b=std::max(b,a.y);}
        // Pad by 1/100 pixel to avoid numerical boundary errors.
        int x0=int(std::clamp(std::ceil(l-.51),0.,double(w)));
        int x1=int(std::clamp(std::floor(r-.49)+1,0.,double(w)));
        int y0=int(std::clamp(std::ceil(t-.51),0.,double(h)));
        int y1=int(std::clamp(std::floor(b-.49)+1,0.,double(h)));
        if(x0>=x1||y0>=y1)return true;
        return hidden(x0,y0,x1,y1,1/minz*(1+1.e-8));
    }
    // A conservative camera-space axis-aligned interval is wider than the
    // rotated box, but costs no eight-corner projection or per-corner division.
    bool rejectedInterval(V lo,V hi,const View& view)const{
        if(hi.z<Near-1.e-9)return true;
        if(lo.z<=Near+1.e-9)return false;
        double iz0=view.f/lo.z,iz1=view.f/hi.z;
        double l=w*.5+lo.x*(lo.x<0?iz0:iz1);
        double r=w*.5+hi.x*(hi.x>0?iz0:iz1);
        double t=h*.5-hi.y*(hi.y>0?iz0:iz1);
        double b=h*.5-lo.y*(lo.y<0?iz0:iz1);
        int x0=int(std::clamp(std::ceil(l-.51),0.,double(w)));
        int x1=int(std::clamp(std::floor(r-.49)+1,0.,double(w)));
        int y0=int(std::clamp(std::ceil(t-.51),0.,double(h)));
        int y1=int(std::clamp(std::floor(b-.49)+1,0.,double(h)));
        if(x0>=x1||y0>=y1)return true;
        return hidden(x0,y0,x1,y1,1/lo.z*(1+1.e-8));
    }
    bool micro=false,spans=false;

    // Intersect a convex projected polygon with one horizontal sample line.
    // The returned range is a conservative candidate span; no temporal history.
    template<size_t N> bool rowSpan(const std::array<V,N>& p,double y,int& l,int& r)const{
        double lo=1.e300,hi=-lo;
        for(size_t i=0;i<N;++i){
            V a=p[i],b=p[(i+1)%N];
            if(y<std::min(a.y,b.y)-1.e-8||y>std::max(a.y,b.y)+1.e-8)continue;
            if(std::abs(b.y-a.y)<1.e-12){lo=std::min({lo,a.x,b.x});hi=std::max({hi,a.x,b.x});}
            else{double t=std::clamp((y-a.y)/(b.y-a.y),0.,1.);double x=a.x+(b.x-a.x)*t;lo=std::min(lo,x);hi=std::max(hi,x);}
        }
        if(lo>hi)return false;
        l=std::max(l,int(std::clamp(std::ceil(lo-.50001),0.,double(w))));
        r=std::min(r,int(std::clamp(std::floor(hi-.49999),-1.,double(w-1))));
        return l<=r;
    }
    // A unit-square primitive warped to its four projected vertices. Opaque only.
    // Reject nonconvex, near-plane and nonplanar cases instead of approximating them.
    bool screenQuad(const std::array<V,4>& p,uint32_t col){
        auto edge=[](V a,V b,V c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);};
        double sign=edge(p[0],p[1],p[2]);
        if(std::abs(sign)<1.e-9)return false;
        for(size_t i=0;i<4;++i)if(edge(p[i],p[(i+1)%4],p[(i+2)%4])*sign<=1.e-16)return false;
        V a=p[0],b=p[1],d=p[3];
        double den=edge(a,b,d);if(std::abs(den)<1.e-9)return false;
        double gx=((b.z-a.z)*(d.y-a.y)-(d.z-a.z)*(b.y-a.y))/den;
        double gy=((b.x-a.x)*(d.z-a.z)-(d.x-a.x)*(b.z-a.z))/den;
        double predicted=a.z+gx*(p[2].x-a.x)+gy*(p[2].y-a.y);
        if(std::abs(predicted-p[2].z)>1.e-8*std::max({1.,a.z,p[2].z}))return false;
        double minx=a.x,maxx=a.x,miny=a.y,maxy=a.y,near=a.z;
        for(auto v:p){minx=std::min(minx,v.x);maxx=std::max(maxx,v.x);miny=std::min(miny,v.y);maxy=std::max(maxy,v.y);near=std::max(near,v.z);}
        int x0=int(std::clamp(std::ceil(minx-.500001),0.,double(w)));
        int x1=int(std::clamp(std::floor(maxx-.499999),-1.,double(w-1)));
        int y0=int(std::clamp(std::ceil(miny-.500001),0.,double(h)));
        int y1=int(std::clamp(std::floor(maxy-.499999),-1.,double(h-1)));
        ++st.quads;
        if(x0>x1||y0>y1||hidden(x0,y0,x1+1,y1+1,near*(1+1.e-8)))return true;
        for(int y=y0;y<=y1;++y){
            int l=x0,r=x1;if(!rowSpan(p,y+.5,l,r))continue;++st.spanRows;
            for(int x=l;x<=r;++x){
                V sample{x+.5,y+.5,0};bool inside=true;
                for(size_t i=0;i<4;++i)if(edge(p[i],p[(i+1)%4],sample)*sign<0){inside=false;break;}
                if(inside)pixel(x,y,a.z+gx*(x+.5-a.x)+gy*(y+.5-a.y),col,255,false);
            }
        }
        return true;
    }
    void screenTri(V p,V q,V r,uint32_t col,unsigned op){
        auto edge=[](V u,V v,double x,double y){return (v.x-u.x)*(y-u.y)-(v.y-u.y)*(x-u.x);};
        double d=edge(p,q,r.x,r.y);if(std::abs(d)<1.e-9)return;
        double minx=std::min({p.x,q.x,r.x}),maxx=std::max({p.x,q.x,r.x});
        double miny=std::min({p.y,q.y,r.y}),maxy=std::max({p.y,q.y,r.y});
        // Only test actual pixel centers. Expand by a small conservative margin.
        double left=fast?std::ceil(minx-.500001):std::floor(minx);
        double right=fast?std::floor(maxx-.499999):std::ceil(maxx);
        double top=fast?std::ceil(miny-.500001):std::floor(miny);
        double bottom=fast?std::floor(maxy-.499999):std::ceil(maxy);
        int x0=int(std::max(0.,std::min(double(w),left)));
        int x1=int(std::max(-1.,std::min(double(w-1),right)));
        int y0=int(std::max(0.,std::min(double(h),top)));
        int y1=int(std::max(-1.,std::min(double(h-1),bottom)));
        ++st.tri;
        if(x0>x1||y0>y1){++st.emptyTri;return;}
        // No reordering, so preserve the original transparency and depth behavior.
        if(fast&&hidden(x0,y0,x1+1,y1+1,std::max({p.z,q.z,r.z})*(1+1.e-10))){++st.hiddenTri;return;}
        if(spans&&x1-x0>=8&&y1-y0>=2){
            const std::array<V,3> shape={p,q,r};
            for(int y=y0;y<=y1;++y){int l=x0,rr=x1;if(!rowSpan(shape,y+.5,l,rr))continue;++st.spanRows;
                for(int x=l;x<=rr;++x){double u=edge(q,r,x+.5,y+.5)/d,v=edge(r,p,x+.5,y+.5)/d,t=1-u-v;
                    if(u>=0&&v>=0&&t>=0)pixel(x,y,u*p.z+v*q.z+t*r.z,col,op,op<255);}}
            return;
        }
        // Opaque micro-triangles: skip the generic blend path but retain precisely
        // the reference barycentric and float depth conversion operations.
        if(micro&&op==255){
            for(int y=y0;y<=y1;++y){size_t k=size_t(y)*w+x0;
                for(int x=x0;x<=x1;++x,++k){
                    double u=edge(q,r,x+.5,y+.5)/d,v=edge(r,p,x+.5,y+.5)/d,t=1-u-v;
                    if(u>=0&&v>=0&&t>=0){double iz=u*p.z+v*q.z+t*r.z;
                        if(iz>0){float depth=float(iz);if(depth>z[k]){rgb[k]=col;z[k]=depth;changed(x,y);if(trackSamples)solid[k]=1;++st.pixels;}}}
                }}
        }else for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
            double u=edge(q,r,x+.5,y+.5)/d,v=edge(r,p,x+.5,y+.5)/d,t=1-u-v;
            if(u>=0&&v>=0&&t>=0)pixel(x,y,u*p.z+v*q.z+t*r.z,col,op,op<255);
        }
    }
    void triangle(V a,V b,V c,uint32_t col,unsigned op,const View& view){
        // Clip at the near plane before perspective division.
        V in[3]={a,b,c},out[4];int n=0;
        for(int i=0;i<3;++i){V p=in[i],q=in[(i+1)%3];bool ip=p.z>=Near,iq=q.z>=Near;
            if(ip)out[n++]=p;
            if(ip!=iq)out[n++]=p+(q-p)*((Near-p.z)/(q.z-p.z));}
        for(int k=1;k+1<n;++k){
            V p=view.screen(out[0]),q=view.screen(out[k]),r=view.screen(out[k+1]);
            screenTri(p,q,r,col,op);
        }
    }
    // Authored image preview: use the same planar primitive but sample a
    // learned shared RGB pattern. Near clipping keeps UVs on the original edge.
    void imageTriangle(V a,V b,V c,const std::array<V,3>& uv,unsigned op,const View& view,
                       const ImageBank010& bank,uint32_t image,bool repeat=false){
        struct Vertex{V p,t;};
        std::array<Vertex,3> in={Vertex{a,uv[0]},Vertex{b,uv[1]},Vertex{c,uv[2]}};
        std::array<Vertex,4> clipped{};size_t count=0;
        for(size_t i=0;i<3;++i){
            auto p=in[i],q=in[(i+1)%3];bool ip=p.p.z>=Near,iq=q.p.z>=Near;
            if(ip)clipped[count++]=p;
            if(ip!=iq){double t=(Near-p.p.z)/(q.p.z-p.p.z);auto pos=p.p+(q.p-p.p)*t;pos.z=Near;
                clipped[count++]={pos,p.t+(q.t-p.t)*t};}
        }
        if(count<3)return;
        auto edge=[](V u,V v,double x,double y){return (v.x-u.x)*(y-u.y)-(v.y-u.y)*(x-u.x);};
        for(size_t i=1;i+1<count;++i){
            auto av=clipped[0],bv=clipped[i],cv=clipped[i+1];
            V p=view.screen(av.p),q=view.screen(bv.p),r=view.screen(cv.p);
            double den=edge(p,q,r.x,r.y);if(std::abs(den)<1.e-9)continue;
            double minx=std::min({p.x,q.x,r.x}),maxx=std::max({p.x,q.x,r.x});
            double miny=std::min({p.y,q.y,r.y}),maxy=std::max({p.y,q.y,r.y});
            int x0=int(std::clamp(std::ceil(minx-.500001),0.,double(w))),x1=int(std::clamp(std::floor(maxx-.499999),-1.,double(w-1)));
            int y0=int(std::clamp(std::ceil(miny-.500001),0.,double(h))),y1=int(std::clamp(std::floor(maxy-.499999),-1.,double(h-1)));
            ++st.tri;
            if(x0>x1||y0>y1){++st.emptyTri;continue;}
            if(hidden(x0,y0,x1+1,y1+1,std::max({p.z,q.z,r.z})*(1+1.e-10))){++st.hiddenTri;continue;}
            double extent=std::max(maxx-minx,maxy-miny);unsigned mip=extent>=256?0:extent>=128?1:extent>=64?2:3;
            std::array<V,3> shape={p,q,r};
            for(int y=y0;y<=y1;++y){int l=x0,rr=x1;if(!rowSpan(shape,y+.5,l,rr))continue;++st.spanRows;
                for(int x=l;x<=rr;++x){
                    double u=edge(q,r,x+.5,y+.5)/den,v=edge(r,p,x+.5,y+.5)/den,t=1-u-v;
                    if(u<0||v<0||t<0)continue;
                    double z=u*p.z+v*q.z+t*r.z;if(z<=0)continue;
                    double tu=(u*p.z*av.t.x+v*q.z*bv.t.x+t*r.z*cv.t.x)/z;
                    double tv=(u*p.z*av.t.y+v*q.z*bv.t.y+t*r.z*cv.t.y)/z;
                    if(!std::isfinite(tu)||!std::isfinite(tv))continue;
                    pixel(x,y,z,sample011(bank,image,mip,tu,tv,repeat),op,op<255);
                }
            }
        }
    }
    void save(const fs::path& path)const{
        std::ofstream out(path,std::ios::binary);out<<"P6\n"<<w<<" "<<h<<"\n255\n";
        for(auto c:rgb){char a[]={char(c>>16),char(c>>8),char(c)};out.write(a,3);}require(bool(out),"image write");
    }
    uint64_t hash()const{uint64_t v=14695981039346656037ull;for(auto c:rgb){v^=c;v*=1099511628211ull;}return v;}
};
struct Engine{
    Scene scene;Frame frame;Cache<Tile> tiles{8192};Cache<Mesh> meshes{512};Cache<nru003::Model> points{512};
    Baked baked;BakeWriter* writer=nullptr;bool conservative=true;
    bool motifSpans=false;std::unique_ptr<RowBank010> dictionary;
    std::unique_ptr<ImageBank010> images;
    std::vector<uint8_t> imageFlags;
    Cache<std::vector<V>> uvCache{256};
    Cache<ColorTile011> colorCache{256};
    std::unique_ptr<ColorBank011> colors;
    std::array<nru003::PhaseTable,4> disks;
    bool lastValid=false,lastExact=false;V lastPos,lastTarget;double lastFov=0;
    Engine(fs::path path,int w,int h,bool useBaked=true,bool compact=false):scene(std::move(path)),frame(w,h),baked(useBaked?scene.root/(compact?"precomputed.nrt6":"precomputed.nrt"):scene.root/"__disabled_cache__.nrt"){
        for(int i=0;i<4;++i)disks[i]=nru003::buildTable(i);
    }
    const Tile& tile(uint32_t id,const Family& f,int yaw,int elev){
        // Cache keys are model + quantized direction; exact family ID for atlases.
        uint64_t key=(uint64_t(f.mode==2?f.model:id)<<20)|(uint64_t(f.mode)<<18)|(uint64_t(yaw)<<8)|uint64_t(elev+90);
        bool hit=false;
        const Tile& t=tiles.get(key,[&](){
            auto finish=[&](Tile t){if(motifSpans)t.prepareRuns();return t;};
            Tile saved;if((dictionary&&dictionary->get(key,saved))||baked.get(key,saved)){++frame.st.baked;return finish(std::move(saved));}
            if(f.mode==1)return finish(atlas(scene.root/"families"/fileid(id,".atlas"),yaw,elev));
            bool mh=false;const auto& m=points.get(f.model,[&](){
                std::ifstream in(scene.root/"families"/fileid(f.model,".nrp"),std::ios::binary);return nru003::load(in);},mh);
            double a=yaw*Pi/180,b=elev*Pi/180;
            V r{std::cos(a),0,-std::sin(a)},fw{std::sin(a)*std::cos(b),std::sin(b),std::cos(a)*std::cos(b)},down=cross(r,fw);
            auto q=[](V v){return std::array<int32_t,3>{int32_t(std::lround(v.x*16384)),int32_t(std::lround(v.y*16384)),int32_t(std::lround(v.z*16384))};};
            nru003::Frame p;p.render(m,nru003::prepare({q(r),q(down),q(fw)},m.grid),disks[m.radius]);
            frame.st.stamps+=p.stamps;Tile t;t.a=p.alpha;t.d=p.depth;return finish(std::move(t));
        },hit);if(hit)++frame.st.hit;else ++frame.st.miss;
        if(writer)writer->add(key,t);
        return t;
    }
    std::pair<int,int> angles(const Obj& o,const View& v)const{
        V to=rot(v.forward*(-1),o.c,-o.s);
        int yaw=(int(std::lround(std::atan2(to.x,to.z)*180/Pi/5))*5+360)%360;
        int elev=std::clamp(int(std::lround(std::asin(std::clamp(to.y,-1.,1.))*180/Pi/5))*5,-90,90);
        return {yaw,elev};
    }
    bool useTile(const Obj& o,const Family& f,V c,const View& v,bool forceExact)const{
        double rad=c.z>0?v.f*o.radius/c.z:1e10;
        bool far=c.z>o.radius*8&&rad<=48&&std::abs(c.x)<c.z*.55&&std::abs(c.y)<c.z*.55;
        return !forceExact&&far&&(f.mode==1||f.mode==2)&&std::abs(v.forward.y)<.98;
    }
#include "engine_color011.h"
    void bake(const fs::path& path){
        BakeWriter output(path);writer=&output;
        for(const auto& cam:scene.cams){View v(cam,frame.w,frame.h);
            for(const auto& o:scene.objs){const auto& f=scene.fam[o.family];V c=v.local(o.center);
                if(!v.visible(c,o.radius)||!useTile(o,f,c,v,false))continue;
                auto [yaw,elev]=angles(o,v);tile(o.family,f,yaw,elev);}}
        writer=nullptr;output.finish();
        std::cout<<"NRU005 baked "<<output.keys.size()<<" unique tiles; point stamps="<<frame.st.stamps<<"; bytes="<<fs::file_size(path)<<'\n';
    }
    void drawTile(const Obj& o,const Family& f,V c,const View& v){
        auto p=v.screen(c);
        double rad=v.f*o.radius/c.z*32/31;
        double l=p.x-rad,top=p.y-rad,side=2*rad;
        if(side<=0)return;
        int x0=int(std::clamp(std::floor(l),0.,double(v.w))),x1=int(std::clamp(std::ceil(l+side),0.,double(v.w)));
        int y0=int(std::clamp(std::floor(top),0.,double(v.h))),y1=int(std::clamp(std::ceil(top+side),0.,double(v.h)));
        // For all possible tile depths the nearest plane is center minus radius.
        if(conservative&&frame.hidden(x0,y0,x1,y1,1/(c.z-o.radius))){++frame.st.hidden;return;}
        auto [yaw,elev]=angles(o,v);const auto& t=tile(o.family,f,yaw,elev);
        const Tile* other=nullptr;double weight=0;
        if(interpolateAngles){
            V to=rot(v.forward*(-1),o.c,-o.s);double exactYaw=std::atan2(to.x,to.z)*180/Pi;
            if(exactYaw<0)exactYaw+=360;
            double delta=exactYaw-yaw;if(delta>180)delta-=360;if(delta< -180)delta+=360;
            if(std::abs(delta)>1.e-6){other=&tile(o.family,f,(yaw+(delta>0?5:355))%360,elev);weight=std::min(.5,std::abs(delta)/5);}
        }
        ++frame.st.tiles;
        std::array<int,104> txmap{};require(x1-x0<=int(txmap.size()),"tile width bound");
        for(int x=x0;x<x1;++x)txmap[size_t(x-x0)]=int((x+.5-l)*64/side);
        // Compose only supported runs of the learned mask. Keep the exact
        // nearest sample, alpha and inverse-depth math of 009.
        if(motifSpans&&!other&&x1-x0>=12&&y1-y0>=6){
            std::array<int,65> xpos{};int x=x0;
            for(int k=0;k<=64;++k){while(x<x1&&txmap[size_t(x-x0)]<k)++x;xpos[size_t(k)]=x;}
            for(int y=y0;y<y1;++y){
                int ty=int((y+.5-top)*64/side);if(ty<0||ty>=64)continue;
                for(unsigned j=t.rowOffsets[size_t(ty)];j<t.rowOffsets[size_t(ty)+1];++j){
                    auto run=t.runs[j];int first=run&127,last=run>>7;
                    for(int sx=xpos[size_t(first)];sx<xpos[size_t(last)];++sx){
                        unsigned k=unsigned(ty*64+txmap[size_t(sx-x0)]);
                        double depth=t.d[k];unsigned alpha=t.a[k];
                        double z=c.z-(depth-32768)/32767*o.radius;
                        if(z<Near)continue;
                        frame.pixel(sx,y,1/z,o.rgb,(alpha*o.opacity+127)/255,o.opacity<255);
                    }
                }
            }
            return;
        }
        for(int y=y0;y<y1;++y){int ty=int((y+.5-top)*64/side);
        for(int x=x0;x<x1;++x){int tx=txmap[size_t(x-x0)];
            if(tx<0||tx>=64||ty<0||ty>=64)continue;
            unsigned k=unsigned(ty*64+tx);if(!t.a[k]||!t.d[k])continue;
            double depth=t.d[k];unsigned alpha=t.a[k];
            // Blend only mutually supported samples with compatible local depth.
            // Do not cross-fade disoccluded silhouettes or different surfaces.
            if(other&&other->a[k]&&other->d[k]&&std::abs(int(other->d[k])-int(t.d[k]))<=1024&&std::abs(int(other->a[k])-int(t.a[k]))<=64){
                depth+=(double(other->d[k])-depth)*weight;
                alpha=unsigned(std::lround(alpha+(double(other->a[k])-alpha)*weight));++frame.st.interpolated;}
            double z=c.z-(depth-32768)/32767*o.radius;
            if(z<Near)continue;
            frame.pixel(x,y,1/z,o.rgb,(alpha*o.opacity+127)/255,o.opacity<255);
        }}
    }
    std::array<V,8> bounds(V lo,V hi,const Obj& o,const View& view)const{
        std::array<V,8> p{};
        for(int i=0;i<8;++i){V a{(i&4)?hi.x:lo.x,(i&2)?hi.y:lo.y,(i&1)?hi.z:lo.z};
            p[i]=view.local(o.center+rot(a*o.radius,o.c,o.s));}
        return p;
    }
    bool treeEnabled=false,adaptive=false,treeFlat=false,primitives=false,interpolateAngles=false;
    unsigned leaf=1;
    struct Basis{
        V center,x,y,z,ax,ay,az;double pad;
        static V abs(V v){return {std::abs(v.x),std::abs(v.y),std::abs(v.z)};}
        Basis(const Obj& o,const View& v){
            center=v.local(o.center);
            auto vec=[&](V a){return V{dot(a,v.right),dot(a,v.up),dot(a,v.forward)};};
            x=vec(rot({o.radius,0,0},o.c,o.s));
            y=vec({0,o.radius,0});
            z=vec(rot({0,0,o.radius},o.c,o.s));
            ax=abs(x);ay=abs(y);az=abs(z);
            pad=1.e-8*(1+len(o.center)+len(v.pos)+o.radius);
        }
        std::pair<V,V> interval(const Block& b)const{
            V c=(b.lo+b.hi)*.5,h=(b.hi-b.lo)*.5;
            V p=center+x*c.x+y*c.y+z*c.z;
            V e=ax*h.x+ay*h.y+az*h.z+V{pad,pad,pad};
            return {p-e,p+e};
        }
    };
    void drawTree(const Mesh& m,const Obj& o,const View& view){
        scratch.resize(m.v.size());screenScratch.resize(m.v.size());ready.assign(m.v.size(),0);
        const Basis basis(o,view);
        auto get=[&](uint32_t k){
            if(!ready[k]){
                // Keep reference arithmetic for all visible vertices.
                V p=view.local(o.center+rot(m.v[k]*o.radius,o.c,o.s));
                scratch[k]=p;ready[k]=1;++frame.st.transforms;
                if(p.z>=Near){screenScratch[k]=view.screen(p);++frame.st.projected;ready[k]=2;}
            }
        };
        auto faces=[&](const Block& b){
            for(uint32_t i=b.begin;i<b.end;++i){
                auto t=m.f[i];get(t[0]);get(t[1]);get(t[2]);
                bool a=ready[t[0]]==2,b=ready[t[1]]==2,c=ready[t[2]]==2;
                if(a&&b&&c)frame.screenTri(screenScratch[t[0]],screenScratch[t[1]],screenScratch[t[2]],o.rgb,o.opacity);
                else if(a||b||c)frame.triangle(scratch[t[0]],scratch[t[1]],scratch[t[2]],o.rgb,o.opacity,view);
            }
        };
        unsigned stop=leaf;
        if(adaptive){
            // Small distant meshes use fine groups to reject subpixel blocks;
            // large near meshes use coarse leaves to reduce bounding-test overhead.
            V c=view.local(o.center);
            double radius=c.z>Near?view.f*o.radius/c.z:1.e9;
            stop=radius<8?0u:radius<32?1u:radius<128?2u:3u;
        }
        unsigned top=unsigned(m.levels.size()-1);stop=std::min(top,stop);
        auto visit=[&](auto&& self,unsigned level,size_t i)->void{
            const auto& b=m.levels[level][i];++frame.st.nodes;
            auto [lo,hi]=basis.interval(b);
            if(frame.rejectedInterval(lo,hi,view)){++frame.st.treeSkipped;frame.st.skippedFaces+=b.end-b.begin;return;}
            if(level<=stop){faces(b);return;}
            const auto& children=m.levels[level-1];
            self(self,level-1,i*2);if(i*2+1<children.size())self(self,level-1,i*2+1);
        };
        if(treeFlat){for(size_t i=0;i<m.levels[stop].size();++i)visit(visit,stop,i);}
        else visit(visit,top,0);
    }
    // Lazy transforms: only vertices of surviving consecutive blocks are touched.
    void drawHierarchical(const Mesh& m,const Obj& o,const View& view){
        scratch.resize(m.v.size());screenScratch.resize(m.v.size());ready.assign(m.v.size(),0);
        const WorldMesh* world=nullptr;
        if(worldEnabled){bool hit=false;world=&worldCache.get(objectId,[&](){
            WorldMesh w;w.vertices.reserve(m.v.size());w.blocks.reserve(m.blocks.size());
            for(auto a:m.v)w.vertices.push_back(o.center+rot(a*o.radius,o.c,o.s));
            for(const auto& block:m.blocks){std::array<V,8> p{};for(int i=0;i<8;++i){V a{(i&4)?block.hi.x:block.lo.x,(i&2)?block.hi.y:block.lo.y,(i&1)?block.hi.z:block.lo.z};p[i]=o.center+rot(a*o.radius,o.c,o.s);}w.blocks.push_back(p);}
            return w;},hit);}
        auto get=[&](uint32_t k){
            if(!ready[k]){
                V p=view.local(world?world->vertices[k]:o.center+rot(m.v[k]*o.radius,o.c,o.s));
                scratch[k]=p;ready[k]=1;++frame.st.transforms;
                if(p.z>=Near){screenScratch[k]=view.screen(p);++frame.st.projected;ready[k]=2;}
            }
        };
        for(size_t bi=0;bi<m.blocks.size();++bi){const auto& block=m.blocks[bi];
            ++frame.st.blocks;
            if(m.f.size()>=64){auto box=world?world->blocks[bi]:bounds(block.lo,block.hi,o,view);
                if(world)for(auto& p:box)p=view.local(p);
                if(frame.rejectedBounds(box,view)){
                ++frame.st.skippedBlocks;frame.st.skippedFaces+=block.end-block.begin;continue;
            }}
            for(uint32_t i=block.begin;i<block.end;++i){
                if(primitives&&o.opacity==255&&!m.quads.empty()){
                    auto it=m.quads.find(i);
                    if(it!=m.quads.end()&&i+1<block.end){
                        std::array<V,4> p{};bool ok=true;
                        for(size_t j=0;j<4;++j){auto k=it->second[j];get(k);if(ready[k]!=2)ok=false;else p[j]=screenScratch[k];}
                        if(ok&&frame.screenQuad(p,o.rgb)){++i;continue;}
                        ++frame.st.quadFallback;
                    }
                }
                auto t=m.f[i];get(t[0]);get(t[1]);get(t[2]);
                bool a=ready[t[0]]==2,b=ready[t[1]]==2,c=ready[t[2]]==2;
                if(a&&b&&c)frame.screenTri(screenScratch[t[0]],screenScratch[t[1]],screenScratch[t[2]],o.rgb,o.opacity);
                else if(a||b||c)frame.triangle(scratch[t[0]],scratch[t[1]],scratch[t[2]],o.rgb,o.opacity,view);
            }
        }
    }
    std::vector<V> scratch,screenScratch;std::vector<uint8_t> ready;
    struct WorldMesh{std::vector<V> vertices;std::vector<std::array<V,8>> blocks;};
    Cache<WorldMesh> worldCache{256};
    bool worldEnabled=false;
    size_t objectId=0;
    void exact(const Obj& o,const Family& f,const View& view){
        // Broad object bounds include all normalized vertices. Strict depth guard.
        if(frame.hierarchical&&f.mode!=0&&frame.rejectedBounds(bounds({-1.00001,-1.00001,-1.00001},{1.00001,1.00001,1.00001},o,view),view)){
            ++frame.st.objectsHidden;return;
        }
        if(f.mode==0){
            ++frame.st.boxes;V p[8];for(int i=0;i<8;++i){
                V a{((i&4)? .5:-.5)*f.ratio.x,((i&2)? .5:-.5)*f.ratio.y,((i&1)? .5:-.5)*f.ratio.z};
                p[i]=view.local(o.pos+rot(a*o.scale,o.c,o.s));
            }
            if(images&&images->object[objectId]){
                // Face orientation taken from the native box bridge; authored
                // image files are mapped once per face in this preview.
                constexpr int faces[6][4]={{1,5,7,3},{4,0,2,6},{5,4,6,7},{0,1,3,2},{3,7,6,2},{0,4,5,1}};
                const uint32_t image=images->object[objectId];
                for(int face=0;face<6;++face){const auto& q=faces[face];
                    bool unique=(imageFlags[objectId]&2)!=0,repeat=(imageFlags[objectId]&1)!=0;
                    double u=unique?1.:(face<2?f.ratio.x:face<4?f.ratio.z:f.ratio.x)*o.scale*.5;
                    double v=unique?1.:(face<4?f.ratio.y:f.ratio.z)*o.scale*.5;
                    frame.imageTriangle(p[q[0]],p[q[1]],p[q[2]],{V{0,0,0},V{u,0,0},V{u,v,0}},o.opacity,view,*images,image,repeat);
                    frame.imageTriangle(p[q[0]],p[q[2]],p[q[3]],{V{0,0,0},V{u,v,0},V{0,v,0}},o.opacity,view,*images,image,repeat);
                }
                return;
            }
            constexpr int quads[6][4]={{0,1,3,2},{4,6,7,5},{0,4,5,1},{2,3,7,6},{0,2,6,4},{1,5,7,3}};
            for(int i=0;i<6;++i){auto q=quads[i];uint32_t col=shade(o.rgb,i==3?1.:i==2?.55:.78);
                if(primitives&&o.opacity==255&&p[q[0]].z>=Near&&p[q[1]].z>=Near&&p[q[2]].z>=Near&&p[q[3]].z>=Near){
                    if(frame.screenQuad({view.screen(p[q[0]]),view.screen(p[q[1]]),view.screen(p[q[2]]),view.screen(p[q[3]])},col))continue;
                    ++frame.st.quadFallback;
                }
                frame.triangle(p[q[0]],p[q[1]],p[q[2]],col,o.opacity,view);
                frame.triangle(p[q[0]],p[q[2]],p[q[3]],col,o.opacity,view);}
        }else{
            ++frame.st.exact;bool hit=false;const auto& m=meshes.get(o.family,[&](){return loadMesh(scene.root/"families"/fileid(o.family,".geo"),treeEnabled,primitives);},hit);
            if(images&&images->object[objectId]){
                const auto& uv=uv011(o.family,m.v.size());
                scratch.resize(m.v.size());ready.assign(m.v.size(),0);
                auto get=[&](uint32_t i){if(!ready[i]){scratch[i]=view.local(o.center+rot(m.v[i]*o.radius,o.c,o.s));ready[i]=1;++frame.st.transforms;}return scratch[i];};
                uint32_t image=images->object[objectId];bool repeat=(imageFlags[objectId]&1)!=0;
                for(const auto& block:m.blocks){
                    if(m.f.size()>=64&&frame.rejectedBounds(bounds(block.lo,block.hi,o,view),view)){++frame.st.skippedBlocks;continue;}
                    for(uint32_t i=block.begin;i<block.end;++i){auto t=m.f[i];
                        V a=get(t[0]),b=get(t[1]),c=get(t[2]);
                        if(a.z<Near&&b.z<Near&&c.z<Near)continue;
                        ++frame.st.texturedTriangles;
                        frame.imageTriangle(a,b,c,{uv[t[0]],uv[t[1]],uv[t[2]]},o.opacity,view,*images,image,repeat);
                    }
                }return;
            }
            if(treeEnabled){drawTree(m,o,view);return;}
            if(frame.hierarchical){drawHierarchical(m,o,view);return;}
            std::vector<V> p;p.reserve(m.v.size());
            for(auto a:m.v)p.push_back(view.local(o.center+rot(a*o.radius,o.c,o.s)));
            if(!frame.fast){for(auto t:m.f)frame.triangle(p[t[0]],p[t[1]],p[t[2]],o.rgb,o.opacity,view);}
            else{
                // Shared vertices projected exactly once. Near-plane straddlers retain
                // original clipping; entirely behind triangles are rejected.
                std::vector<V> projected(p.size());
                for(size_t i=0;i<p.size();++i)if(p[i].z>=Near){projected[i]=view.screen(p[i]);++frame.st.projected;}
                for(auto t:m.f){
                    bool a=p[t[0]].z>=Near,b=p[t[1]].z>=Near,c=p[t[2]].z>=Near;
                    if(a&&b&&c)frame.screenTri(projected[t[0]],projected[t[1]],projected[t[2]],o.rgb,o.opacity);
                    else if(a||b||c)frame.triangle(p[t[0]],p[t[1]],p[t[2]],o.rgb,o.opacity,view);
                }
            }
        }
    }
    const Frame& render(const Cam& cam,bool forceExact=false,bool allowReuse=true){
        auto eq=[](V a,V b){return a.x==b.x&&a.y==b.y&&a.z==b.z;};
        if(allowReuse&&lastValid&&lastExact==forceExact&&eq(cam.pos,lastPos)&&eq(cam.target,lastTarget)&&cam.fov==lastFov){frame.st={};frame.st.reused=1;return frame;}
        frame.clear();View v(cam,frame.w,frame.h);
        struct Item{size_t i;V c;};std::vector<Item> opaque,trans;
        for(size_t i=0;i<scene.objs.size();++i){const auto& o=scene.objs[i];V c=v.local(o.center);
            if(!v.visible(c,o.radius)){++frame.st.culled;continue;}
            ++frame.st.visible;(o.opacity==255?opaque:trans).push_back({i,c});}
        auto less=[](Item a,Item b){return a.c.z>b.c.z||(a.c.z==b.c.z&&a.i<b.i);};
        std::sort(opaque.begin(),opaque.end(),less);std::sort(trans.begin(),trans.end(),less);
        auto draw=[&](Item i){objectId=i.i;const auto& o=scene.objs[i.i];const auto& f=scene.fam[o.family];
            if(images&&images->object[i.i]){if(!drawColor011(o,f,i.c,v,forceExact)){++frame.st.colorFallback;exact(o,f,v);}}
            else if(useTile(o,f,i.c,v,forceExact))drawTile(o,f,i.c,v);
            else exact(o,f,v);};
        for(auto i:opaque)draw(i);
        for(auto i:trans)draw(i);
        lastPos=cam.pos;lastTarget=cam.target;lastFov=cam.fov;lastExact=forceExact;lastValid=true;return frame;
    }
};
}
// Check the conservative interval and lazy depth cache on independent synthetic data.
void test008(){
    using namespace n4;
    uint32_t rng=12345;
    auto rand=[&](){rng=rng*1664525u+1013904223u;return double(rng>>8)/16777216.;};
    Cam cam;cam.pos={2,3,-4};cam.target={0,0,3};cam.fov=75;
    View view(cam,640,360);
    for(int k=0;k<20000;++k){
        Obj o;o.center={rand()*100-50,rand()*100-50,rand()*100-50};
        o.radius=.001+rand()*15;double angle=rand()*2*Pi;o.c=std::cos(angle);o.s=std::sin(angle);
        Block b;b.lo={-rand(),-rand(),-rand()};b.hi={rand(),rand(),rand()};
        Engine::Basis basis(o,view);auto [lo,hi]=basis.interval(b);
        for(int i=0;i<8;++i){V a{(i&4)?b.hi.x:b.lo.x,(i&2)?b.hi.y:b.lo.y,(i&1)?b.hi.z:b.lo.z};
            V p=view.local(o.center+rot(a*o.radius,o.c,o.s));
            require(p.x>=lo.x&&p.x<=hi.x&&p.y>=lo.y&&p.y<=hi.y&&p.z>=lo.z&&p.z<=hi.z,"interval not conservative");
        }
    }
    Frame ref(67,51),fast(67,51);fast.coarse=true;ref.clear();fast.clear();
    // Test incomplete cells, exact edges, monotone writes, clears and varied rectangles.
    for(int phase=0;phase<5;++phase){
        for(int i=0;i<10000;++i){
            int x=int(rand()*67),y=int(rand()*51);double z=rand()*10;
            ref.pixel(x,y,z,0x123456,255,false);fast.pixel(x,y,z,0x123456,255,false);
            if(i%11==0){
                int x0=int(rand()*67),x1=int(rand()*67)+1,y0=int(rand()*51),y1=int(rand()*51)+1;
                if(x0>x1)std::swap(x0,x1);
                if(y0>y1)std::swap(y0,y1);
                double limit=rand()*5;
                require(ref.hidden(x0,y0,x1,y1,limit)==fast.hidden(x0,y0,x1,y1,limit),"coarse depth mismatch");
            }
        }
        require(ref.z==fast.z&&ref.rgb==fast.rgb,"depth write mismatch");
        ref.clear();fast.clear();
    }
    std::cout<<"NRU008 independent interval and depth-cache tests passed\n";
}
void test009(){
    using namespace n4;
    Frame ref(80,60),quad(80,60),span(80,60);
    ref.fast=quad.fast=span.fast=true;span.spans=true;
    ref.clear();quad.clear();span.clear();
    std::array<V,4> p={V{8,9,.25},V{68,12,.25},V{72,51,.25},V{12,48,.25}};
    ref.screenTri(p[0],p[1],p[2],0x123456,255);ref.screenTri(p[0],p[2],p[3],0x123456,255);
    require(quad.screenQuad(p,0x123456),"affine quad rejected");
    require(ref.rgb==quad.rgb,"quad fixture coverage");
    span.screenTri(p[0],p[1],p[2],0x123456,255);span.screenTri(p[0],p[2],p[3],0x123456,255);
    require(ref.rgb==span.rgb&&ref.z==span.z,"span fixture");
    p[2].z=.5;require(!quad.screenQuad(p,0x123456),"nonplanar quad accepted");
    p[2]={2,2,.25};require(!quad.screenQuad(p,0x123456),"nonconvex quad accepted");
    std::cout<<"NRU009 primitive and span fixture checks passed\n";
}
int main(int argc,char** argv){
    using namespace n4;
    try{
        if(argc==2&&std::string(argv[1])=="selftest"){test008();test009();nru10row::selftest();return 0;}
        if(argc==3&&std::string(argv[1])=="learncolors"){Engine e(argv[2],640,360,true,true);e.loadImages011();e.learnColors011();return 0;}
        if(argc==4&&std::string(argv[1])=="learnrows"){compileMotifs010(argv[2],argv[3]);return 0;}
        if(argc==4&&std::string(argv[1])=="compress"){compressBank(argv[2],argv[3]);return 0;}
        require(argc==3||argc==5||argc==6,"usage: nru_scene011 compiled-dir output-dir [width height [raw|compact|fast|motion-raw|motion-fast]]");
        int w=argc>=5?std::stoi(argv[3]):640,h=argc>=5?std::stoi(argv[4]):360;
        std::string option=argc==6?argv[5]:"";
        std::string variant=option.rfind("path-",0)==0?option.substr(5):option;
        bool tree=variant=="g16"||variant=="g32"||variant=="g64"||variant=="g128"||variant=="g256"||variant=="tree32"||variant=="adaptive"||variant=="hiz";
        bool learned=variant=="motifs"||variant=="dictionary"||variant=="motifdict"||variant=="texture"||variant=="color";
        bool primitive=learned||variant=="quad"||variant=="spans"||variant=="compose"||variant=="interp";
        require(option=="path-exact"||primitive||tree||option.empty()||option=="raw"||option=="compact"||option=="fast"||option=="motion-raw"||option=="motion-fast"||option=="blocks"||option=="world"||option=="motion-blocks"||option=="motion-world"||option=="micro"||option=="all"||option=="motion-all"||option=="path-fast"||option=="path-blocks"||option=="path-world"||option=="path-micro"||option=="path-all","invalid option");
        require(w>=64&&w<=1920&&h>=64&&h<=1080,"resolution");
        bool compact=option!="raw"&&option!="motion-raw";
        fs::path out=argv[2];fs::create_directories(out);Engine e(argv[1],w,h,true,compact);
        e.frame.fast=option.empty()||option=="fast"||option=="motion-fast"||option=="micro"||option.rfind("path-",0)==0;
        e.frame.hierarchical=option=="path-exact"||option.empty()||option=="blocks"||option=="world"||option=="motion-blocks"||option=="motion-world"||option=="all"||option=="motion-all"||option=="path-blocks"||option=="path-world"||option=="path-all";
        e.frame.fast=e.frame.fast||e.frame.hierarchical;
        e.worldEnabled=option=="world"||option=="motion-world"||option=="all"||option=="motion-all"||option=="path-world"||option=="path-all";
        e.frame.micro=option=="micro"||option=="all"||option=="motion-all"||option=="path-micro"||option=="path-all";
        if(tree){e.treeEnabled=true;e.frame.fast=true;e.frame.hierarchical=true;e.worldEnabled=false;
            e.treeFlat=variant[0]=='g';
            e.leaf=variant=="g16"?0:variant=="g64"?2:variant=="g128"?3:variant=="g256"?4:1;
            e.adaptive=variant=="adaptive"||variant=="hiz";e.frame.coarse=variant=="hiz";}
        if(primitive){e.frame.fast=true;e.frame.hierarchical=true;e.primitives=variant=="quad"||variant=="compose";e.frame.spans=learned||variant=="spans"||variant=="compose";e.interpolateAngles=variant=="interp";}
        e.motifSpans=variant=="motifs"||variant=="motifdict";
        if(variant=="dictionary"||variant=="motifdict")e.dictionary=std::make_unique<RowBank010>(e.scene.root/"precomputed.nr10");
        if(variant=="texture"||variant=="color")e.loadImages011();
        if(variant=="color")e.colors=std::make_unique<ColorBank011>(e.scene.root/"color011.nrc");
        require(!e.scene.cams.empty(),"no cameras");
        const bool path=option.rfind("path-",0)==0;
        const bool motion=option=="motion-raw"||option=="motion-fast"||option=="motion-blocks"||option=="motion-world"||option=="motion-all";
        std::ofstream log(out/"bench.csv");log<<"camera,mode,ms,visible,culled,boxes,tiles,exact,cache_hit,cache_miss,stamps,triangles,pixels,hash,baked_hits,occluded_tiles,empty_triangles,hidden_triangles,shared_vertices,blocks,skipped_blocks,skipped_faces,transformed_vertices,rejected_objects,tree_nodes,tree_rejected,depth_cells,depth_hits,quads,quad_fallback,span_rows,interpolated_pixels,color_tiles,color_fallback,textured_triangles\n";
        uint64_t allTiles=0;
        if(path){
            const std::array<size_t,5> seeds={0,4,6,7,15};
            for(size_t seed:seeds){require(seed<e.scene.cams.size(),"path seed");const auto& origin=e.scene.cams[seed];View v(origin,w,h);
                for(int step=0;step<24;++step){double t=step/23.;Cam c=origin;
                    c.pos=c.pos+v.right*(.7*t)+v.forward*(.45*t);c.target=c.target+v.right*(1.15*t)+v.forward*(.45*t);
                    auto start=std::chrono::steady_clock::now();const auto& f=e.render(c,option=="path-exact",false);
                    double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();auto a=f.st;
                    log<<seed*24+size_t(step)<<",path,"<<ms<<','<<a.visible<<','<<a.culled<<','<<a.boxes<<','<<a.tiles<<','<<a.exact<<','<<a.hit<<','<<a.miss<<','<<a.stamps<<','<<a.tri<<','<<a.pixels<<','<<f.hash()<<','<<a.baked<<','<<a.hidden<<','<<a.emptyTri<<','<<a.hiddenTri<<','<<a.projected<<','<<a.blocks<<','<<a.skippedBlocks<<','<<a.skippedFaces<<','<<a.transforms<<','<<a.objectsHidden<<','<<a.nodes<<','<<a.treeSkipped<<','<<a.depthCells<<','<<a.depthHits<<','<<a.quads<<','<<a.quadFallback<<','<<a.spanRows<<','<<a.interpolated<<','<<a.colorTiles<<','<<a.colorFallback<<','<<a.texturedTriangles<<'\n';
                    if(step==0||step==23||option=="path-exact"||option=="path-interp"||option=="path-blocks"||option=="path-texture"||option=="path-color")f.save(out/fileid(uint32_t(seed*24+size_t(step)),"_path.ppm"));
                }}
            std::cout<<"NRU011 continuous path: 120 moving frames\n";return 0;
        }
        for(size_t i=0;i<e.scene.cams.size();++i){Cam cam=e.scene.cams[i];
            if(motion){View v(cam,w,h);cam.pos=cam.pos+v.right*.25;cam.target=cam.target+v.right*.85;}
            uint64_t firstHash=0;
            for(int pass=0;pass<4;++pass){
                bool exact=pass==3;auto t=std::chrono::steady_clock::now();
                const auto& f=e.render(cam,exact,pass==2);
                auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
                auto s=f.st;auto hash=f.hash();const char* mode=pass==0?"cold":pass==1?"warm":pass==2?"unchanged":"exact";
                if(pass==0){firstHash=hash;f.save(out/fileid(uint32_t(i),"_nru.ppm"));allTiles+=s.tiles;}
                if(pass==1||pass==2)require(hash==firstHash,"cache changed image");
                if(pass==2)require(s.reused==1&&s.stamps==0&&s.tri==0&&s.pixels==0,"unchanged recomputed");
                if(pass==3)f.save(out/fileid(uint32_t(i),"_exact.ppm"));
                log<<i<<','<<mode<<','<<ms<<','<<s.visible<<','<<s.culled<<','<<s.boxes<<','<<s.tiles<<','<<s.exact<<','<<s.hit<<','<<s.miss<<','<<s.stamps<<','<<s.tri<<','<<s.pixels<<','<<hash<<','<<s.baked<<','<<s.hidden<<','<<s.emptyTri<<','<<s.hiddenTri<<','<<s.projected<<','<<s.blocks<<','<<s.skippedBlocks<<','<<s.skippedFaces<<','<<s.transforms<<','<<s.objectsHidden<<','<<s.nodes<<','<<s.treeSkipped<<','<<s.depthCells<<','<<s.depthHits<<','<<s.quads<<','<<s.quadFallback<<','<<s.spanRows<<','<<s.interpolated<<','<<s.colorTiles<<','<<s.colorFallback<<','<<s.texturedTriangles<<'\n';
                std::cout<<cam.name<<' '<<mode<<" "<<ms<<" ms tiles="<<s.tiles<<" hits="<<s.hit<<" stamps="<<s.stamps<<" baked="<<s.baked<<" hidden="<<s.hidden<<" triangles="<<s.tri<<'\n';
            }
        }
        require(allTiles>0,"no learned patterns exercised");
        std::cout<<"NRU011 all cameras verified; objects="<<e.scene.objs.size()<<"; learned tiles="<<allTiles<<"\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}

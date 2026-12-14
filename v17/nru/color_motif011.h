// NRU011: offline RGB+depth motifs, immutable 64x64 local-space patterns.
// Included in n4 after Mesh, Read and ImageBank010.
struct ColorTile011{
    std::array<uint16_t,4096> depth{};
    std::array<uint32_t,4096> rgb{};
};
inline uint64_t colorKey011(uint32_t family,uint32_t image,bool repeat,int yaw,int elev){
    require(family<100000&&image>0&&image<=256&&yaw>=0&&yaw<360&&elev>=-90&&elev<=90,"011 motif key");
    return (uint64_t(family)<<32)|(uint64_t(repeat)<<31)|(uint64_t(image)<<20)|(uint64_t(yaw)<<8)|uint64_t(elev+90);
}
inline std::vector<V> loadUV011(const fs::path& path,size_t vertices){
    Read r(path);r.magic("NU11");auto n=r.u32();require(n==vertices&&fs::file_size(path)==8ull+8ull*n,"011 UV count");
    std::vector<V> uv;uv.reserve(n);
    for(uint32_t i=0;i<n;++i){double u=r.f32(),v=r.f32();require(std::abs(u)<=100000&&std::abs(v)<=100000,"011 UV range");uv.push_back({u,v,0});}
    return uv;
}
inline std::vector<uint8_t> loadFlags011(const fs::path& path,size_t objects){
    Read r(path);r.magic("NM11");require(r.u32()==objects&&fs::file_size(path)==8+objects,"011 flags count");
    std::vector<uint8_t> out;out.reserve(objects);
    for(size_t i=0;i<objects;++i){unsigned f=r.u8();require(f<=3,"011 flags");out.push_back(uint8_t(f));}return out;
}
inline uint32_t sample011(const ImageBank010& bank,uint32_t image,unsigned mip,double u,double v,bool repeat){
    if(repeat){u-=std::floor(u);v-=std::floor(v);}
    return bank.sample(image,mip,u,v);
}
inline ColorTile011 capture011(const Mesh& mesh,const std::vector<V>& uv,const ImageBank010& bank,
                               uint32_t image,bool repeat,int yaw,int elev){
    require(mesh.v.size()==uv.size(),"011 capture UV");
    double a=yaw*Pi/180,b=elev*Pi/180;
    V right{std::cos(a),0,-std::sin(a)},fw{std::sin(a)*std::cos(b),std::sin(b),std::cos(a)*std::cos(b)},down=cross(right,fw);
    std::vector<V> p;p.reserve(mesh.v.size());
    for(V v:mesh.v)p.push_back({32+31*dot(v,right),32+31*dot(v,down),dot(v,fw)});
    ColorTile011 tile;
    std::array<double,4096> nearest;nearest.fill(-2.);
    auto edge=[](V u,V v,double x,double y){return (v.x-u.x)*(y-u.y)-(v.y-u.y)*(x-u.x);};
    for(auto f:mesh.f){
        V x=p[f[0]],y=p[f[1]],z=p[f[2]];double den=edge(x,y,z.x,z.y);if(std::abs(den)<1.e-10)continue;
        int x0=int(std::clamp(std::ceil(std::min({x.x,y.x,z.x})-.5),0.,64.));
        int x1=int(std::clamp(std::floor(std::max({x.x,y.x,z.x})-.5),-1.,63.));
        int y0=int(std::clamp(std::ceil(std::min({x.y,y.y,z.y})-.5),0.,64.));
        int y1=int(std::clamp(std::floor(std::max({x.y,y.y,z.y})-.5),-1.,63.));
        for(int j=y0;j<=y1;++j)for(int i=x0;i<=x1;++i){
            double u=edge(y,z,i+.5,j+.5)/den,v=edge(z,x,i+.5,j+.5)/den,w=1-u-v;
            if(u<0||v<0||w<0)continue;
            double depth=u*x.z+v*y.z+w*z.z;size_t k=size_t(j)*64+i;
            if(depth<=nearest[k])continue;
            nearest[k]=depth;tile.depth[k]=uint16_t(std::clamp(std::lround(32768+32767*depth),1l,65535l));
            V t=uv[f[0]]*u+uv[f[1]]*v+uv[f[2]]*w;
            tile.rgb[k]=sample011(bank,image,3,t.x,t.y,repeat);
        }
    }
    return tile;
}
struct ColorBank011{
    struct Record{uint64_t at;uint32_t count;};
    Read reader;std::unordered_map<uint64_t,Record> records;
    explicit ColorBank011(const fs::path& path):reader(path){
        reader.magic("NC11");auto n=reader.u32();auto size=fs::file_size(path);
        require(n<=2048&&size<=64ull*1024*1024,"011 motif bank bounds");
        for(uint32_t i=0;i<n;++i){auto key=reader.u64();auto count=reader.u32();auto at=uint64_t(reader.in.tellg());
            require(count>0&&count<=4096&&at+7ull*count<=size&&records.emplace(key,Record{at,count}).second,"011 motif record");
            reader.seek(at+7ull*count);
        }
        require(reader.in.peek()==EOF,"011 trailing bank bytes");
    }
    ColorTile011 get(uint64_t key){
        auto it=records.find(key);require(it!=records.end(),"011 missing motif");
        reader.seek(it->second.at);ColorTile011 t;int previous=-1;
        for(uint32_t i=0;i<it->second.count;++i){
            int k=reader.u16();auto d=reader.u16();uint32_t rgb=reader.u8();rgb|=reader.u8()<<8;rgb|=reader.u8()<<16;
            require(k>previous&&k<4096&&d>0,"011 invalid motif sample");previous=k;
            t.depth[size_t(k)]=d;t.rgb[size_t(k)]=rgb;
        }return t;
    }
};

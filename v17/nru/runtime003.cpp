// NRU 003 integer stamp runtime: standalone research kernel, not WARP integration.
// A model is an int8 XYZ pattern. Matrix preparation is outside the inner loop.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace nru003 {
constexpr int N=128,Side=64,Phase=16,Fixed=65536;
constexpr int16_t Empty=std::numeric_limits<int16_t>::min();
struct Point {int8_t x,y,z;};
static_assert(sizeof(Point)==3,"packed point ABI");
struct Model {int grid=48, radius=0;std::vector<Point> q;};
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
unsigned byte(std::istream& in){
    int c=in.get();require(c!=EOF,"truncated model");return unsigned(c);
}
Model load(std::istream& in){
    const std::string magic="NRP3";
    for(char c:magic)require(byte(in)==unsigned(c),"invalid magic");
    Model m;m.grid=int(byte(in));m.radius=int(byte(in));
    require((m.grid==48||m.grid==96)&&m.radius>=0&&m.radius<4,"invalid model parameters");
    uint32_t n=0;
    for(unsigned i=0;i<4;++i)n|=uint32_t(byte(in))<<(8*i);
    require(n<=2000000,"point count limit");
    m.q.reserve(n);
    auto coord=[&](){int u=int(byte(in));int x=u<128?u:u-256;
        require(x>=-m.grid&&x<=m.grid,"point outside grid");return int8_t(x);};
    for(uint32_t i=0;i<n;++i){auto x=coord(),y=coord(),z=coord();m.q.push_back({x,y,z});}
    require(in.peek()==EOF,"trailing model bytes");return m;
}
int roundDiv(int64_t v,int64_t d){
    return int(v<0?-((-v+d/2)/d):(v+d/2)/d);
}
int roundFixed(int64_t v){return roundDiv(v,Fixed);}
int floor16(int v){return v>=0?v/Phase:-((-v+Phase-1)/Phase);}
struct Matrix {std::array<std::array<int32_t,3>,3> m{};};
// Camera basis in Q14; rows are screen right, screen down, and toward camera.
// Runtime coefficients: screen Q4 subpixels and signed depth Q15 per lattice unit.
Matrix prepare(const std::array<std::array<int32_t,3>,3>& camera,int grid){
    Matrix out;
    require(grid==48||grid==96,"invalid grid");
    for(int r=0;r<3;++r)for(int c=0;c<3;++c){
        require(camera[r][c]>=-16384&&camera[r][c]<=16384,"invalid camera coefficient");
        const int scale=r<2?(N/2-2)*Phase:32767;
        out.m[r][c]=roundDiv(int64_t(camera[r][c])*scale*Fixed,int64_t(grid)*16384);
    }
    return out;
}
struct Projection{int x,y,z;};
Projection project(Point p,const Matrix& m){
    auto dot=[&](int row){
        return roundFixed(int64_t(p.x)*m.m[row][0]+int64_t(p.y)*m.m[row][1]+int64_t(p.z)*m.m[row][2]);
    };
    return {N/2*Phase+dot(0),N/2*Phase+dot(1),std::clamp(dot(2),-32767,32767)};
}
struct Offset{int8_t x,y;};
using Disk=std::vector<Offset>;
using PhaseTable=std::array<Disk,Phase*Phase>;
constexpr std::array<int,4> Radii={14,21,30,40}; // 0.45,0.65,0.95,1.25 output px, rounded at 1/16 sample px.
PhaseTable buildTable(int radius){
    PhaseTable t;const int rr=Radii.at(size_t(radius));
    for(int y=0;y<Phase;++y)for(int x=0;x<Phase;++x)
        for(int dy=-3;dy<=3;++dy)for(int dx=-3;dx<=3;++dx){
            const int a=dx*Phase+Phase/2-x,b=dy*Phase+Phase/2-y;
            if(a*a+b*b<=rr*rr)t[y*Phase+x].push_back({int8_t(dx),int8_t(dy)});
        }
    return t;
}
struct Frame{
    std::array<int16_t,N*N> z{};
    std::array<uint8_t,Side*Side> alpha{};
    std::array<uint16_t,Side*Side> depth{};
    uint64_t stamps=0,writes=0;
    void clear(){z.fill(Empty);stamps=writes=0;}
    void resolve(){
        constexpr uint8_t A[5]={0,64,128,191,255};
        for(int y=0;y<Side;++y)for(int x=0;x<Side;++x){
            int count=0,sum=0;
            for(int j=0;j<2;++j)for(int i=0;i<2;++i){
                const int v=z[(y*2+j)*N+x*2+i];
                if(v!=Empty){++count;sum+=v;}
            }
            const auto idx=size_t(y)*Side+x;
            alpha[idx]=A[count];
            depth[idx]=count?uint16_t(std::clamp(32768+roundDiv(sum,count),1,65535)):0;
        }
    }
    void render(const Model& model,const Matrix& m,const PhaseTable& t){
        clear();
        for(const auto p:model.q){
            const auto v=project(p,m);
            const int x=floor16(v.x),y=floor16(v.y);
            const auto& disk=t[(v.y-y*Phase)*Phase+v.x-x*Phase];
            ++stamps;
            for(const auto off:disk){
                int xx=x+off.x,yy=y+off.y;
                if(unsigned(xx)>=N||unsigned(yy)>=N)continue;
                auto& d=z[yy*N+xx];
                if(v.z>d){d=int16_t(v.z);++writes;}
            }
        }
        resolve();
    }
    uint64_t checksum()const{
        uint64_t h=14695981039346656037ull;
        for(size_t i=0;i<alpha.size();++i){h^=alpha[i];h*=1099511628211ull;h^=depth[i];h*=1099511628211ull;}
        return h;
    }
};
void verifyDisk(const PhaseTable& table,int radius){
    const int rr=Radii.at(size_t(radius));
    for(int y=0;y<Phase;++y)for(int x=0;x<Phase;++x){
        const auto& d=table[y*Phase+x];
        for(int j=-4;j<=4;++j)for(int i=-4;i<=4;++i){
            const int a=i*Phase+Phase/2-x,b=j*Phase+Phase/2-y;
            const bool actual=std::any_of(d.begin(),d.end(),[&](Offset v){return v.x==i&&v.y==j;});
            require(actual==(a*a+b*b<=rr*rr),"disk table mismatch");
        }
    }
}
Model synthetic(){
    Model m;m.grid=48;m.radius=1;
    // Six faces of a unit cube, sampled at regular lattice positions.
    for(int x=-24;x<=24;x+=2)for(int y=-24;y<=24;y+=2)for(int z=-24;z<=24;z+=2)
        if(x==-24||x==24||y==-24||y==24||z==-24||z==24)m.q.push_back({int8_t(x),int8_t(y),int8_t(z)});
    return m;
}
void save(const Frame& f,const std::string& path){
    std::ofstream out(path,std::ios::binary);
    out<<"P5\n"<<Side<<" "<<Side<<"\n255\n";
    for(auto a:f.alpha)out.put(char(a));
    require(bool(out),"preview write failed");
}
}
int main(int argc,char** argv){
    using namespace nru003;
    try{
        require(argc==1||argc==3,"usage: nru_runtime003 [model.nrp preview.pgm]");
        Model model=synthetic();
        if(argc==3){std::ifstream in(argv[1],std::ios::binary);model=load(in);}
        for(int i=0;i<4;++i)verifyDisk(buildTable(i),i);
        const auto table=buildTable(model.radius);
        const auto identity=prepare({{{16384,0,0},{0,16384,0},{0,0,16384}}},model.grid);
        const auto turned=prepare({{{11585,0,-11585},{0,16384,0},{11585,0,11585}}},model.grid);
        Frame f;f.render(model,identity,table);
        const auto ref=f.checksum();f.render(model,identity,table);
        require(ref==f.checksum(),"non-deterministic output");
        Model reversed=model;std::reverse(reversed.q.begin(),reversed.q.end());
        f.render(reversed,identity,table);require(ref==f.checksum(),"order-dependent visibility");
        if(argc==1){
            require(f.alpha[(Side/2)*Side+Side/2]==255,"cube center uncovered");
            require(f.depth[(Side/2)*Side+Side/2]>32768,"nearest depth incorrect");
            require(f.alpha[0]==0&&f.depth[0]==0,"background invalid");
        }
        if(argc==3)save(f,argv[2]);
        // Hash every output frame, preventing dead-code elimination; timing includes the hash.
        constexpr int Iterations=400;
        uint64_t guard=0,stamps=0,writes=0;
        auto t=std::chrono::steady_clock::now();
        for(int i=0;i<Iterations;++i){f.render(model,(i&1)?identity:turned,table);
            guard=(guard<<1)^f.checksum();stamps+=f.stamps;writes+=f.writes;}
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count()/Iterations;
        std::cout<<"NRU003 fixed-point kernel OK; points="<<model.q.size()
                 <<"; bytes="<<model.q.size()*sizeof(Point)
                 <<"; ms/frame including checksum="<<ms
                 <<"; stamps/frame="<<stamps/Iterations<<"; depth writes/frame="<<writes/Iterations
                 <<"; checksum="<<ref<<"; benchmark guard="<<guard<<"\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}

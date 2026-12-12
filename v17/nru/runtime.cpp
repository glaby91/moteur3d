// NRU 001 independent CPU demonstrator. No triangle rasterizer or GPU API.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace nru {
constexpr int Side=32,Q=256;
struct Span {int l=0,r=0;};
using Mask=std::array<Span,Side>;
struct State {int angle=0;Mask mask{};};
struct Pattern {int id=0,elevation=0;std::vector<State> states;};
std::vector<Pattern> load(std::istream& in){
    std::string magic;int side=0,count=0;
    if(!(in>>magic>>side>>count)||magic!="NRU1"||side!=Side||count<1||count>384)
        throw std::runtime_error("invalid dictionary header");
    std::vector<Pattern> patterns;
    for(int k=0;k<count;++k){
        Pattern p;int n=0;
        if(!(in>>p.id>>p.elevation>>n)||p.id<0||p.id>127||
            n<2||n>91||(p.elevation!=0&&p.elevation!=30&&p.elevation!=60))
            throw std::runtime_error("invalid pattern");
        if(std::any_of(patterns.begin(),patterns.end(),[&](const Pattern& q){
            return q.id==p.id&&q.elevation==p.elevation;}))
            throw std::runtime_error("duplicate pattern");
        for(int i=0;i<n;++i){
            State s;
            if(!(in>>s.angle)||s.angle<0||s.angle>900||
               (i&&s.angle<=p.states.back().angle))throw std::runtime_error("invalid angle");
            for(auto& row:s.mask){
                if(!(in>>row.l>>row.r)||row.l<0||row.r<row.l||row.r>Side*Q)
                    throw std::runtime_error("invalid span");
            }
            p.states.push_back(s);
        }
        if(p.states.front().angle!=0||p.states.back().angle!=900)
            throw std::runtime_error("incomplete angular range");
        patterns.push_back(std::move(p));
    }
    std::string extra;if(in>>extra)throw std::runtime_error("trailing data");
    return patterns;
}
// Integer interpolation of the shape, not alpha blending two pictures.
// Angles in tenths of a degree. Box symmetry is valid for masks only.
Mask reconstruct(const Pattern& p,int angle){
    angle%=1800;if(angle<0)angle+=1800;
    bool mirror=angle>900;if(mirror)angle=1800-angle;
    const auto hi=std::lower_bound(p.states.begin(),p.states.end(),angle,
                                   [](const State& s,int a){return s.angle<a;});
    Mask m{};
    if(hi->angle==angle)m=hi->mask;
    else{
        const auto& a=*(hi-1);const auto& b=*hi;
        const int n=b.angle-a.angle,i=angle-a.angle;
        const auto lerp=[=](int x,int y){return (x*(n-i)+y*i+n/2)/n;};
        for(int y=0;y<Side;++y)m[y]={lerp(a.mask[y].l,b.mask[y].l),
                                      lerp(a.mask[y].r,b.mask[y].r)};
    }
    if(mirror)for(auto& row:m)row={Side*Q-row.r,Side*Q-row.l};
    return m;
}
using Pixel=std::uint32_t;
Pixel blend(Pixel bg,Pixel fg,unsigned coverage){
    const unsigned inv=256u-coverage;
    const auto rb=(((bg&0xff00ffu)*inv+(fg&0xff00ffu)*coverage+0x800080u)>>8)&0xff00ffu;
    const auto g=(((bg&0xff00u)*inv+(fg&0xff00u)*coverage+0x8000u)>>8)&0xff00u;
    return rb|g;
}
struct Frame{
    int w,h;std::vector<Pixel> pixels;
    Frame(int w_,int h_):w(w_),h(h_){
        if(w<1||h<1||w>4096||h>4096)throw std::runtime_error("invalid frame size");
        pixels.resize(std::size_t(w)*h);
    }
    void clear(Pixel color){std::fill(pixels.begin(),pixels.end(),color&0xffffffu);}
    // Demonstrator: opaque flat-color masks in externally determined painter order.
    // No per-pixel depth; only horizontally fractional coverage, no full 2D AA.
    void draw(const Mask& m,int x,int y,int width,int height,Pixel rgb){
        if(width<1||height<1||width>4096||height>4096||
           x<-4096||x>8192||y<-4096||y>8192)return;
        rgb&=0xffffffu;
        const int y0=std::max(0,-y),y1=std::min(height,h-y);
        for(int j=y0;j<y1;++j){
            const auto s=m[(j*Side)/height];
            if(s.l==s.r)continue;
            const int l=std::clamp(x*Q+s.l*width/Side,0,w*Q);
            const int r=std::clamp(x*Q+s.r*width/Side,0,w*Q);
            if(l>=r)continue;
            auto* p=pixels.data()+std::size_t(y+j)*w;
            const int first=l/Q,last=(r-1)/Q;
            if(first==last){p[first]=blend(p[first],rgb,unsigned(r-l));continue;}
            if(l%Q)p[first]=blend(p[first],rgb,unsigned(Q-l%Q));
            const int start=(l+Q-1)/Q,end=r/Q;
            if(end>start)std::fill(p+start,p+end,rgb);
            if(r%Q)p[last]=blend(p[last],rgb,unsigned(r%Q));
        }
    }
    std::uint64_t checksum()const{
        std::uint64_t hash=14695981039346656037ull;
        for(auto p:pixels){hash^=p;hash*=1099511628211ull;}
        return hash;
    }
    void save(const std::string& path)const{
        std::ofstream out(path,std::ios::binary);
        out<<"P6\n"<<w<<" "<<h<<"\n255\n";
        for(auto p:pixels){const char rgb[]={char((p>>16)&255),char((p>>8)&255),char(p&255)};
            out.write(rgb,3);}
        if(!out)throw std::runtime_error("failed to write image");
    }
};
void require(bool b,const char* why){if(!b)throw std::runtime_error(why);}
void verify(const std::vector<Pattern>& patterns){
    require(blend(0x123456,0xfedcba,0)==0x123456,"blend zero");
    require(blend(0x123456,0xfedcba,256)==0xfedcba,"blend full");
    require(blend(0,0xffffff,128)==0x808080,"blend half");
    for(const auto& p:patterns){
        for(const auto& s:p.states){
            auto a=reconstruct(p,s.angle);
            for(int y=0;y<Side;++y)require(a[y].l==s.mask[y].l&&a[y].r==s.mask[y].r,"keyframe mismatch");
        }
        for(int angle=0;angle<=900;angle+=5){
            auto a=reconstruct(p,angle),b=reconstruct(p,angle+1800);
            auto c=reconstruct(p,-angle);
            for(int y=0;y<Side;++y){
                require(a[y].l>=0&&a[y].r>=a[y].l&&a[y].r<=Side*Q,"bad interpolated span");
                require(a[y].l==b[y].l&&a[y].r==b[y].r,"periodicity failure");
                if(angle>0&&angle<900)
                    require(a[y].l==Side*Q-c[y].r&&a[y].r==Side*Q-c[y].l,"mirror failure");
            }
        }
    }
    Frame f(2,2);Mask m{};
    m[0]={Q/2,3*Q/2};
    f.clear(0);f.draw(m,0,0,Side,Side,0xffffff);
    require(f.pixels[0]==0x808080&&f.pixels[1]==0x808080,"fractional coverage");
    f.clear(0);f.draw(m,-1,0,Side,Side,0xffffff);
    require(f.pixels[0]==0x808080&&f.pixels[1]==0,"left clipping");
}
}
int main(int argc,char** argv){
    try{
        if(argc!=3)throw std::runtime_error("usage: nru_demo dictionary.nru preview.ppm");
        std::ifstream in(argv[1]);auto patterns=nru::load(in);nru::verify(patterns);
        nru::Frame frame(640,360);
        // Synthetic placement grid, NOT a reconstruction of the master scene.
        auto render=[&](int angle){
            frame.clear(0x263345);
            for(int j=0;j<6;++j)for(int i=0;i<12;++i){
                const auto& p=patterns[std::size_t(j*12+i)%patterns.size()];
                const auto m=nru::reconstruct(p,angle+i*43+j*71);
                frame.draw(m,12+i*51,12+j*56,48,48,0xb7b09au+std::uint32_t((i%3)*0x100900));
            }
        };
        render(237);const auto ref=frame.checksum();render(237);
        nru::require(ref==frame.checksum(),"non-deterministic frame");
        frame.save(argv[2]);
        constexpr int N=200;
        std::uint64_t check=0;
        auto t=std::chrono::steady_clock::now();
        for(int i=0;i<N;++i){render(i*11);check^=frame.pixels[std::size_t(i)%frame.pixels.size()];}
        auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count()/N;
        std::cout<<"NRU 001 tests OK; patterns="<<patterns.size()
                 <<"; 640x360 synthetic 72 flat masks; ms/frame="<<ms
                 <<"; checksum="<<ref<<"; bench_guard="<<check<<"\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}

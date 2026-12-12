// Independent bidirectional frame-generation experiment, transferable to LT3.
// Both endpoints are rendered. No recursive prediction and no history in NRU core.
#define main nru009_compositor_main
#include "scene009.cpp"
#undef main
namespace nru9temporal {
using namespace n4;
struct Snapshot{
    Cam cam;int w,h;std::vector<uint32_t> rgb;std::vector<float> z;std::vector<uint8_t> solid;
    Snapshot(const Cam& c,const Frame& f):cam(c),w(f.w),h(f.h),rgb(f.rgb),z(f.z),solid(f.solid){
        require(solid.size()==rgb.size(),"missing solid mask");
    }
};
Cam interpolate(const Cam& a,const Cam& b,double t){
    Cam c=a;c.pos=a.pos+(b.pos-a.pos)*t;c.target=a.target+(b.target-a.target)*t;c.fov=a.fov+(b.fov-a.fov)*t;return c;
}
struct Sample{float depth=0,dist=100;uint32_t color=0;};
void project(const Snapshot& src,const View& target,std::vector<Sample>& out){
    View from(src.cam,src.w,src.h);
    auto direction=[&](V v){return V{dot(v,target.right),dot(v,target.up),dot(v,target.forward)};};
    V origin=target.local(from.pos),forward=direction(from.forward),right=direction(from.right)*(1/from.f),up=direction(from.up)*(1/from.f);
    for(int y=0;y<src.h;++y){
        V row=forward+up*(src.h*.5-y-.5);
        for(int x=0;x<src.w;++x){
            size_t k=size_t(y)*src.w+x;
            if(!src.solid[k]||!(src.z[k]>0))continue;
            V p=origin+(row+right*(x+.5-src.w*.5))*(1/double(src.z[k]));
            if(p.z<=Near)continue;
            V q=target.screen(p);
            if(q.x<0||q.y<0||q.x>=target.w||q.y>=target.h)continue;
            int xx=int(q.x),yy=int(q.y);
            float d=float(q.z),dist=float(std::abs(q.x-xx-.5)+std::abs(q.y-yy-.5));
            auto& dst=out[size_t(yy)*target.w+xx];
            if(d>dst.depth||(d==dst.depth&&dist<dst.dist))dst={d,dist,src.rgb[k]};
        }
    }
}
struct Result{std::vector<uint32_t> rgb;uint64_t both=0,one=0,holes=0,conflict=0;};
Result generate(const Snapshot& a,const Snapshot& b,double t){
    require(a.w==b.w&&a.h==b.h&&t>0&&t<1,"frame generation inputs");
    View target(interpolate(a.cam,b.cam,t),a.w,a.h);
    std::vector<Sample> x(a.rgb.size()),y(a.rgb.size());
    project(a,target,x);project(b,target,y);
    Result r;r.rgb.resize(x.size());
    const auto& nearest=t<.5?a:b;
    for(size_t k=0;k<x.size();++k){
        auto p=x[k],q=y[k];
        if(p.depth>0&&q.depth>0){
            ++r.both;
            if(std::abs(p.depth-q.depth)>.02f*std::max(p.depth,q.depth)){
                ++r.conflict;r.rgb[k]=p.depth>q.depth?p.color:q.color;
            }else{
                // No color crossfade: select a supported source. Avoid ghosting.
                r.rgb[k]=p.dist+float(t)*.5f<=q.dist+float(1-t)*.5f?p.color:q.color;
            }
        }else if(p.depth>0||q.depth>0){++r.one;r.rgb[k]=p.depth>0?p.color:q.color;}
        else{++r.holes;r.rgb[k]=nearest.rgb[k];} // Explicit approximate fallback, not geometric repair.
    }
    return r;
}
double error(const std::vector<uint32_t>& a,const std::vector<uint32_t>& b){
    require(a.size()==b.size()&&!a.empty(),"comparison size");uint64_t e=0;
    for(size_t i=0;i<a.size();++i)for(unsigned shift:{0u,8u,16u})
        e+=uint64_t(std::abs(int((a[i]>>shift)&255)-int((b[i]>>shift)&255)));
    return double(e)/(a.size()*3.*255.);
}
void save(const fs::path& path,int w,int h,const std::vector<uint32_t>& rgb){
    std::ofstream out(path,std::ios::binary);out<<"P6\n"<<w<<" "<<h<<"\n255\n";
    for(auto c:rgb){char p[]={char(c>>16),char(c>>8),char(c)};out.write(p,3);}require(bool(out),"preview write");
}
}
int main(int argc,char** argv){
    using namespace nru9temporal;
    try{
        require(argc==5,"usage: temporal009 scene output width height");
        int w=std::stoi(argv[3]),h=std::stoi(argv[4]);require(w>=64&&w<=1920&&h>=64&&h<=1080,"resolution");
        fs::path out=argv[2];fs::create_directories(out);
        Engine e(argv[1],w,h,true,true);e.frame.fast=true;e.frame.hierarchical=true;e.frame.trackSamples=true;
        std::ofstream log(out/"temporal.csv");log<<"seed,interval,fraction,endpoint_ms,generated_ms,reference_ms,mae,nearest_mae,both,one,holes,conflict\n";
        for(size_t seed:std::array<size_t,5>{0,4,6,7,15}){
            require(seed<e.scene.cams.size(),"seed");Cam origin=e.scene.cams[seed];View v(origin,w,h);
            auto pose=[&](int i){double t=i/12.;Cam c=origin;c.pos=c.pos+v.right*(.7*t)+v.forward*(.45*t);c.target=c.target+v.right*(1.15*t)+v.forward*(.45*t);return c;};
            auto capture=[&](const Cam& c,double& ms){auto start=std::chrono::steady_clock::now();Snapshot s(c,e.render(c,false,false));ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();return s;};
            double first=0;Snapshot a=capture(pose(0),first);
            for(int i=1;i<=12;++i){
                double endpoint=0;Snapshot b=capture(pose(i),endpoint);
                for(double t:{.25,.5,.75}){
                    auto start=std::chrono::steady_clock::now();auto r=generate(a,b,t);
                    double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
                    double refms=0;auto ref=capture(interpolate(a.cam,b.cam,t),refms);
                    require(r.both+r.one+r.holes==r.rgb.size(),"sample accounting");
                    double mae=error(r.rgb,ref.rgb),nearest=error((t<.5?a:b).rgb,ref.rgb);
                    log<<seed<<','<<i<<','<<t<<','<<endpoint<<','<<ms<<','<<refms<<','<<mae<<','<<nearest<<','<<r.both<<','<<r.one<<','<<r.holes<<','<<r.conflict<<'\n';
                    if(i==6&&t==.5){save(out/fileid(uint32_t(seed),"_generated.ppm"),w,h,r.rgb);save(out/fileid(uint32_t(seed),"_reference.ppm"),w,h,ref.rgb);}
                }
                a=std::move(b);
            }
        }
        std::cout<<"180 independently verified generated intermediate frames\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}

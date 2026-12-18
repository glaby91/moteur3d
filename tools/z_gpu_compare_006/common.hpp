#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>
namespace z {
struct P { float x,y,z,w; };
struct C { uint32_t width=1280,height=720,count=200000,lanes=16; float nearZ=.08f,farZ=10.f,tanHalf=1.f,aspect=1280.f/720.f; };
static_assert(sizeof(C)==32);
struct Args { C c; unsigned size=4,visible=25,frames=5,warmup=2; std::string mode="compute",prefix="results",perfPhase="total"; bool software=false,listPerf=false,preciseBarriers=false; int perfCounter=-1; };
inline Args args(int argc,char** argv){
 Args a; for(int i=1;i<argc;++i){std::string k=argv[i];if(k=="--software"){a.software=true;continue;}if(k=="--list-perf"){a.listPerf=true;continue;}if(k=="--targeted"){a.preciseBarriers=true;continue;}if(i+1==argc)throw std::runtime_error("Missing argument "+k);std::string v=argv[++i];if(k=="--mode")a.mode=v;else if(k=="--out")a.prefix=v;else if(k=="--perf-phase")a.perfPhase=v;else {auto n=std::stoul(v);if(n>4000000)throw std::runtime_error("Number too large");if(k=="--width")a.c.width=n;else if(k=="--height")a.c.height=n;else if(k=="--count")a.c.count=n;else if(k=="--size")a.size=n;else if(k=="--visible")a.visible=n;else if(k=="--frames")a.frames=n;else if(k=="--warmup")a.warmup=n;else if(k=="--lanes")a.c.lanes=n;else if(k=="--perf-counter")a.perfCounter=int(n);else throw std::runtime_error("Unknown "+k);}}
 if(a.c.width<128||a.c.width>3840||a.c.height<128||a.c.height>2160)throw std::runtime_error("Invalid resolution");
 a.c.aspect=float(a.c.width)/a.c.height;
 if(a.c.count<1||a.size<1||a.size>64||a.visible>100||a.visible<1||a.frames<1||a.frames>60||a.warmup<1||a.warmup>10||!a.c.lanes||a.c.lanes>64||(a.c.lanes&(a.c.lanes-1))||(a.mode!="compute"&&a.mode!="compact"&&a.mode!="compact-group"&&a.mode!="raster"&&a.mode!="raster-filter"&&a.mode!="raster-instanced"&&a.mode!="raster-filter-instanced"&&a.mode!="depth"))throw std::runtime_error("Invalid arguments");
 if(uint64_t(a.c.count)*a.visible*a.size*a.size/100>96000000ull)throw std::runtime_error("Footprint budget exceeded (96M bounding-box tests); reduce count/size/visible");
 return a;
}
inline bool compute(const Args& a){return a.mode=="compute"||a.mode=="compact"||a.mode=="compact-group";}
inline bool compact(const Args& a){return a.mode=="compact"||a.mode=="compact-group";}
inline bool filtered(const Args& a){return a.mode=="raster-filter"||a.mode=="raster-filter-instanced";}
inline bool instanced(const Args& a){return a.mode=="raster-instanced"||a.mode=="raster-filter-instanced";}
inline std::vector<uint32_t> filter(const Args& a,std::vector<P>& v,double& hostMs){
 auto start=std::chrono::steady_clock::now();std::vector<uint32_t> ids;
 if(filtered(a)){ids.reserve(v.size());size_t dst=0;for(size_t i=0;i<v.size();++i){auto t=v[i];
 // Conservative screen-space rejection (2px margin), stable original primitive order.
 if(t.x>float(a.c.width)+2||t.y>float(a.c.height)+2||t.x+t.w< -2||t.y+t.w< -2)continue;
 v[dst++]=t;ids.push_back(uint32_t(i+1));}v.resize(dst);}
 else ids.push_back(0);
 hostMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();return ids;
}
inline std::vector<P> scene(const Args& a){
 std::mt19937 rng(0x5EED);auto unit=[&](){return float(rng()>>8)*(1.f/16777216.f);};
 std::vector<P> v;v.reserve(a.c.count);
 for(unsigned i=0;i<a.c.count;++i){
  float depth=.2f+8.f*unit();float x=2.f+unit()*(a.c.width-a.size-4),y=2.f+unit()*(a.c.height-a.size-4);
  if((i%100)>=a.visible)x+=2.f*a.c.width;
  v.push_back({x,y,depth,float(a.size)});
 }
 return v;
}
inline void header(std::ostream& o){o<<"api,adapter,mode,count,visible_percent,size_px,lanes,frame,gpu_total_ms,prepare_ms,depth_ms,owner_ms,shade_ms,raster_combined_ms,clear_ms,ia_primitives,vs_invocations,clip_primitives,ps_invocations,cs_invocations,pipeline_stats_valid,valid,submitted_triangles,host_filter_ms,barriers,profiled\n";}
inline void row(std::ostream& o,const char* api,const std::string& gpu,const Args& a,unsigned f,const std::array<double,7>& ms,const std::array<uint64_t,5>& stats,bool statsValid,bool valid,uint32_t submitted,double filterMs){
 o<<api<<",\""<<gpu<<"\","<<a.mode<<','<<a.c.count<<','<<a.visible<<','<<a.size<<','<<a.c.lanes<<','<<f;
 for(double t:ms){o<<',';if(t>=0)o<<std::fixed<<std::setprecision(6)<<t;}
 for(auto n:stats)o<<','<<n;o<<','<<statsValid<<','<<valid<<','<<submitted<<','<<filterMs<<','<<(a.preciseBarriers?"targeted":"global")<<','<<(a.perfCounter>=0)<<'\n';o.flush();
}
inline int compare(const char* x,const char* y){
 std::ifstream a(x,std::ios::binary|std::ios::ate),b(y,std::ios::binary|std::ios::ate);
 if(!a||!b||a.tellg()!=b.tellg()||a.tellg()<=0||std::streamoff(a.tellg())%4)throw std::runtime_error("Invalid owner maps");
 size_t n=size_t(a.tellg())/4;std::vector<uint32_t> v(n),w(n);a.seekg(0);b.seekg(0);a.read((char*)v.data(),n*4);b.read((char*)w.data(),n*4);
 uint64_t av=0,bv=0,d=0,coverage=0,owner=0;
 for(size_t i=0;i<n;++i){av+=v[i]!=0;bv+=w[i]!=0;d+=v[i]!=w[i];coverage+=(v[i]!=0)!=(w[i]!=0);owner+=v[i]&&w[i]&&v[i]!=w[i];}
 std::cout<<n<<','<<av<<','<<bv<<','<<d<<','<<coverage<<','<<owner<<'\n';return 0;
}
inline uint32_t groups(uint64_t threads){return uint32_t((threads+63)/64);}
inline std::array<uint32_t,2> grid(uint32_t n){return {(std::min)(n,32768u),(n+32767u)/32768u};}
}

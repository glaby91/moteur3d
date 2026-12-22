#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <vector>
#include <string>
#include <stdexcept>
#include <numeric>
#include <chrono>
#include <tuple>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#endif
struct I4{int x,y,z,w;};struct Tri{I4 a,b,c,box;};static_assert(sizeof(Tri)==64);
struct V{double x,y,z;};
V add(V a,V b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
V mul(V a,double s){return {a.x*s,a.y*s,a.z*s};}
struct Case{int area,dist,orientation,shape,fov,offset;};
constexpr double pi=3.141592653589793;
I4 edge(int x,int y,int X,int Y){int a=y-Y,b=X-x;return {a,b,-a*x-b*y,0};}
int eval(I4 e,int x,int y){return e.x*x+e.y*y+e.z;}
uint32_t reference(const Tri&t){uint32_t n=0;for(int y=t.box.y;y<=t.box.w;++y)for(int x=t.box.x;x<=t.box.z;++x)n+=eval(t.a,x,y)>=0&&eval(t.b,x,y)>=0&&eval(t.c,x,y)>=0;return n;}
int floorDiv(int n,int d){return n/d-(n%d<0);}
int ceilDiv(int n,int d){return n/d+(n%d>0);}
uint32_t scan(const Tri&t){uint32_t n=0;for(int y=t.box.y;y<=t.box.w;++y){int lo=t.box.x,hi=t.box.z;for(auto e:{t.a,t.b,t.c}){int k=e.y*y+e.z;if(e.x>0)lo=std::max(lo,ceilDiv(-k,e.x));else if(e.x<0)hi=std::min(hi,floorDiv(k,-e.x));else if(k<0)hi=lo-1;}n+=std::max(0,hi-lo+1);}return n;}
uint32_t incremental(const Tri&t){uint32_t n=0;for(int y=t.box.y;y<=t.box.w;++y){int a=eval(t.a,t.box.x,y),b=eval(t.b,t.box.x,y),c=eval(t.c,t.box.x,y);for(int x=t.box.x;x<=t.box.z;++x){n+=a>=0&&b>=0&&c>=0;a+=t.a.x;b+=t.b.x;c+=t.c.x;}}return n;}
int main(int argc,char**argv){
 constexpr double areas[]={.001,.01,.05,.125,.25,.5,1,2};
 constexpr double distances[]={1,2,5,10,15,25,50,75,100,200};
 constexpr double aspects[]={.0625,.25,1,4,16,64};
 constexpr double fovs[]={70,90,110};
 constexpr int W=128,H=72; // bounded coverage microbench viewport
 std::vector<Tri> tris;std::vector<uint32_t> expected;std::vector<Case> cases;
 uint64_t rejected=0,clipped=0,degenerate=0;
 for(int a=0;a<8;++a)for(int d=0;d<10;++d)for(int o=0;o<36;++o)for(int s=0;s<6;++s)for(int f=0;f<3;++f)for(int offset=0;offset<3;++offset){
  double yaw=(o%6)*pi/3,tilt=(o/6)*pi/6,roll=(o%6)*pi/6;
  V u{cos(yaw),sin(yaw),0},v{-sin(yaw)*cos(tilt),cos(yaw)*cos(tilt),sin(tilt)};
  V U=add(mul(u,cos(roll)),mul(v,sin(roll))),Vv=add(mul(u,-sin(roll)),mul(v,cos(roll)));
  double l=sqrt(2*areas[a]*aspects[s]),h=2*areas[a]/l, z=distances[d], focal=W/(2*tan(fovs[f]*pi/360));
  V center{offset==0?0:offset==1?z*.45:z*1.1,0,z};
  std::vector<V> poly{add(center,add(mul(U,-l/3),mul(Vv,-h/3))),add(center,add(mul(U,2*l/3),mul(Vv,-h/3))),add(center,add(mul(U,-l/3),mul(Vv,2*h/3)))};
  std::vector<V> out;for(size_t i=0;i<poly.size();++i){V p=poly[i],q=poly[(i+1)%poly.size()];bool ip=p.z>=.08,iq=q.z>=.08;if(ip)out.push_back(p);if(ip!=iq){double t=(.08-p.z)/(q.z-p.z);out.push_back(add(p,mul(add(q,mul(p,-1)),t)));}}
  if(out.size()<3){++rejected;continue;}if(out.size()!=3||poly[0].z<.08||poly[1].z<.08||poly[2].z<.08)++clipped;
  // Clip projected polygon against viewport before integer conversion.
  for(auto &p:out){p.x=W*.5+focal*p.x/p.z;p.y=H*.5-focal*p.y/p.z;}
  for(int side=0;side<4;++side){std::vector<V> next;auto sd=[&](V p){return side==0?p.x:side==1?W-p.x:side==2?p.y:H-p.y;};for(size_t i=0;i<out.size();++i){V p=out[i],q=out[(i+1)%out.size()];double x=sd(p),y=sd(q);if(x>=0)next.push_back(p);if((x>=0)!=(y>=0))next.push_back(add(p,mul(add(q,mul(p,-1)),x/(x-y))));}out.swap(next);}
  if(out.size()<3){++rejected;continue;}
  for(size_t k=1;k+1<out.size();++k){std::array<V,3> p{out[0],out[k],out[k+1]};int x[3],y[3];for(int i=0;i<3;++i){x[i]=int(std::lround(p[i].x-.5));y[i]=int(std::lround(p[i].y-.5));}
   int det=(x[1]-x[0])*(y[2]-y[0])-(y[1]-y[0])*(x[2]-x[0]);if(!det){++degenerate;continue;}if(det<0){std::swap(x[1],x[2]);std::swap(y[1],y[2]);}
   Tri t{edge(x[0],y[0],x[1],y[1]),edge(x[1],y[1],x[2],y[2]),edge(x[2],y[2],x[0],y[0]),{std::max(0,*std::min_element(x,x+3)),std::max(0,*std::min_element(y,y+3)),std::min(W-1,*std::max_element(x,x+3)),std::min(H-1,*std::max_element(y,y+3))}};
   uint32_t n=reference(t);if(scan(t)!=n||incremental(t)!=n)return 2;tris.push_back(t);expected.push_back(n);cases.push_back({a,d,o,s,f,offset});
  }
 }
 std::cout<<"input_cases=155520 generated="<<tris.size()<<" rejected="<<rejected<<" near_clipped="<<clipped<<" degenerate="<<degenerate<<" cpu_parity=OK\n";
 std::ofstream meta("cases.csv");meta<<"area_m2,distance_m,orientation,aspect,fov,offset,coverage\n";for(size_t i=0;i<cases.size();++i){auto c=cases[i];meta<<areas[c.area]<<','<<distances[c.dist]<<','<<c.orientation<<','<<aspects[c.shape]<<','<<fovs[c.fov]<<','<<c.offset<<','<<expected[i]<<'\n';}
#ifdef _WIN32
 auto check=[](HRESULT h){if(FAILED(h))throw std::runtime_error("D3D HRESULT "+std::to_string(uint32_t(h)));};
 bool warp=false,sweep=false;for(int i=1;i<argc;++i){const std::string arg=argv[i];if(arg=="--warp")warp=true;else if(arg=="--sweep")sweep=true;else throw std::runtime_error("unknown option "+arg);}
 if(sweep&&tris.size()>2048){auto full=std::move(tris);auto ref=std::move(expected);for(size_t i=0;i<2048;++i){size_t k=i*full.size()/2048;tris.push_back(full[k]);expected.push_back(ref[k]);}}
 ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;D3D_FEATURE_LEVEL fl;
 check(D3D11CreateDevice(nullptr,warp?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,&fl,&ctx));
 auto compile=[&](UINT groupSize){
  const std::string group=std::to_string(groupSize);D3D_SHADER_MACRO macros[]={{"GENESIS_GROUP_SIZE",group.c_str()},{nullptr,nullptr}};
  ComPtr<ID3DBlob> blob,err;HRESULT hr=D3DCompileFromFile(L"coverage.hlsl",macros,nullptr,"main","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&err);
  if(FAILED(hr)&&err)std::cerr<<(char*)err->GetBufferPointer();check(hr);
  ComPtr<ID3D11ComputeShader> sh;check(dev->CreateComputeShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,&sh));return sh;
 };
 auto buffer=[&](UINT bytes,UINT stride,UINT bind,const void* data){D3D11_BUFFER_DESC b{};b.ByteWidth=bytes;b.Usage=D3D11_USAGE_DEFAULT;b.BindFlags=bind;b.StructureByteStride=stride;b.MiscFlags=stride?D3D11_RESOURCE_MISC_BUFFER_STRUCTURED:0;D3D11_SUBRESOURCE_DATA init{};init.pSysMem=data;ComPtr<ID3D11Buffer> p;check(dev->CreateBuffer(&b,data?&init:nullptr,&p));return p;};
 UINT n=UINT(tris.size());auto input=buffer(n*sizeof(Tri),sizeof(Tri),D3D11_BIND_SHADER_RESOURCE,tris.data());auto output=buffer(n*4,4,D3D11_BIND_UNORDERED_ACCESS,nullptr);auto cb=buffer(16,0,D3D11_BIND_CONSTANT_BUFFER,nullptr);
 D3D11_SHADER_RESOURCE_VIEW_DESC sd{};sd.Format=DXGI_FORMAT_UNKNOWN;sd.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;sd.Buffer.NumElements=n;ComPtr<ID3D11ShaderResourceView> srv;check(dev->CreateShaderResourceView(input.Get(),&sd,&srv));
 D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=n;ComPtr<ID3D11UnorderedAccessView> uav;check(dev->CreateUnorderedAccessView(output.Get(),&ud,&uav));
 D3D11_BUFFER_DESC st{};st.ByteWidth=n*4;st.Usage=D3D11_USAGE_STAGING;st.CPUAccessFlags=D3D11_CPU_ACCESS_READ;ComPtr<ID3D11Buffer> staging;check(dev->CreateBuffer(&st,nullptr,&staging));
 auto query=[&](D3D11_QUERY type){D3D11_QUERY_DESC q{};q.Query=type;ComPtr<ID3D11Query> p;check(dev->CreateQuery(&q,&p));return p;};
 auto wait=[&](ID3D11Query* q,void* p,UINT bytes){HRESULT h;const auto begin=std::chrono::steady_clock::now();while((h=ctx->GetData(q,p,bytes,0))==S_FALSE){if(std::chrono::steady_clock::now()-begin>std::chrono::seconds(60))throw std::runtime_error("GPU query timeout");Sleep(0);}check(h);};
 std::ofstream csv(sweep?"gpu_sweep.csv":"gpu.csv");
 if(sweep)csv<<"device,mode,lanes,repeat,gpu_ms,coverage_count_mismatches,group_size,dispatch_pitch,order,triangles\n";
 else csv<<"device,mode,lanes,repeat,gpu_ms,coverage_count_mismatches\n";
 const auto original=tris;const auto referenceCounts=expected;
 std::vector<size_t> ordering(n);std::vector<Tri> ordered(n);std::vector<uint32_t> orderedRef(n);
 std::vector<UINT> sizes=sweep?std::vector<UINT>{32,64,128,256}:std::vector<UINT>{64};
 std::vector<UINT> pitches=sweep?std::vector<UINT>{16,32,64,128,256}:std::vector<UINT>{32768};
 size_t tested=0;
 for(UINT groupSize:sizes){
  auto sh=compile(groupSize);
  for(unsigned order=0;order<(sweep?5u:1u);++order){
   std::iota(ordering.begin(),ordering.end(),size_t(0));
   auto key=[&](size_t i){const auto& t=original[i];const int w=std::max(0,t.box.z-t.box.x+1),h=std::max(0,t.box.w-t.box.y+1);return order==1?w*h:order==2?-w*h:order==3?h:w;};
   if(order)std::stable_sort(ordering.begin(),ordering.end(),[&](size_t a,size_t b){return key(a)<key(b);});
   for(size_t i=0;i<n;++i){ordered[i]=original[ordering[i]];orderedRef[i]=referenceCounts[ordering[i]];}
   ID3D11ShaderResourceView* nullS=nullptr;ctx->CSSetShaderResources(0,1,&nullS);
   ctx->UpdateSubresource(input.Get(),0,nullptr,ordered.data(),0,0);
   for(UINT mode=0;mode<3;++mode)for(UINT lanes=1;lanes<=groupSize;lanes*=2)for(UINT pitch:pitches){
    ++tested;
    for(int rep=-1;rep<(sweep?2:5);++rep){
     UINT params[4]={n,mode,lanes,pitch};ctx->UpdateSubresource(cb.Get(),0,nullptr,params,0,0);ctx->CSSetShader(sh.Get(),nullptr,0);auto b=cb.Get();auto s=srv.Get();auto u=uav.Get();ctx->CSSetConstantBuffers(0,1,&b);ctx->CSSetShaderResources(0,1,&s);ctx->CSSetUnorderedAccessViews(0,1,&u,nullptr);
     auto dis=query(D3D11_QUERY_TIMESTAMP_DISJOINT),start=query(D3D11_QUERY_TIMESTAMP),end=query(D3D11_QUERY_TIMESTAMP);
     ctx->Begin(dis.Get());ctx->End(start.Get());UINT groups=(n+groupSize/lanes-1)/(groupSize/lanes);ctx->Dispatch(std::min(groups,pitch),(groups+pitch-1)/pitch,1);ctx->End(end.Get());ctx->End(dis.Get());ctx->Flush();
     D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};UINT64 a=0,z=0;wait(dis.Get(),&dj,sizeof(dj));wait(start.Get(),&a,8);wait(end.Get(),&z,8);if(dj.Disjoint||!dj.Frequency)return 3;
     ID3D11UnorderedAccessView* nullU=nullptr;ctx->CSSetUnorderedAccessViews(0,1,&nullU,nullptr);ctx->CopyResource(staging.Get(),output.Get());D3D11_MAPPED_SUBRESOURCE m{};check(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));auto ptr=static_cast<const uint32_t*>(m.pData);size_t bad=0;for(UINT i=0;i<n;++i)bad+=ptr[i]!=orderedRef[i];ctx->Unmap(staging.Get(),0);
     const double ms=1000.*double(z-a)/double(dj.Frequency);
     if(rep>=0){csv<<(warp?"WARP":"hardware")<<','<<mode<<','<<lanes<<','<<rep<<','<<ms<<','<<bad;if(sweep)csv<<','<<groupSize<<','<<pitch<<','<<order<<','<<n;csv<<std::endl;}
     if(bad){std::cerr<<"Coverage mismatch: group="<<groupSize<<" lanes="<<lanes<<" mode="<<mode<<" pitch="<<pitch<<" order="<<order<<std::endl;return 4;}
    }
   }
  }
 }
 std::cout<<"tested_configurations="<<tested<<" triangles_per_config="<<n<<" coverage_parity=OK\n";
 if(sweep&&tested!=2250)return 5;
#else
 (void)argc;(void)argv;
#endif
}

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "m3d_genesis010_d3d11.h"
#include "m3d_dx11_r001.h"
#include "m3d_lumatrace_shader.h"
#include <iostream>
#include <random>
#include <chrono>
#include <cmath>
int main(int argc,char** argv){
 using namespace m3d::genesis010;
 const unsigned cases=argc>1?unsigned(std::atoi(argv[1])):2386u;
 if(!cases||cases>10000)return 2;
 ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> c;D3D_FEATURE_LEVEL fl;
 if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,&fl,&c)))return 1;
 // Compile both LT profiles for all real entry points, not just synthetic shaders.
 for(const char* variant:{"0","1"}){
  _putenv_s("CSE_WARP_GENESIS013_OPT",variant);
  const auto& src=m3d::lumatrace_detail::computeShaderSource();
  for(const char* entry:{"CSShadeTriangles","CSBuildProbeVolume","CSBuildSurfaceVisibility","CSBuildSurfaceAtlas","CSShadeSelectedPoints"}){
   ComPtr<ID3DBlob> code,diag;
   const HRESULT hr=D3DCompile(src.data(),src.size(),"GENESIS013-LT",nullptr,nullptr,entry,"cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&diag);
   if(FAILED(hr)){std::cerr<<"LT shader "<<entry<<" variant "<<variant<<" failed: "<<(diag?(const char*)diag->GetBufferPointer():"")<<"\n";return 14;}
  }
 }
 std::mt19937 rng(1102386);auto unit=[&](){return float(rng()>>8)*(1.f/16777216.f);};
 Visibility ref,opt,direct;std::wstring err;std::vector<uint32_t> rd,ri,dep,ids;unsigned fallbackCases=0,tileCases=0,tileFallbackCases=0,adaptiveFallback=0,adaptiveSmall=0,adaptiveLarge=0,bandCases=0,bandOverflows=0;
 auto start=std::chrono::steady_clock::now();
 for(unsigned test=0;test<cases;++test){
  // Reproducible varying depth, overlap, degenerate, offscreen, clipping,
  // ties, sample patterns, work-block partition and viewport. No asserts.
  const unsigned n=9u+test%12u;std::vector<float> verts;verts.reserve(n*9);
  for(unsigned i=0;i<n;++i){
   const float z=.04f+unit()*7.f,x=(unit()-.5f)*z*3.f,y=(unit()-.5f)*z*3.f,r=.005f+unit()*z;
   float p[9]={x-r,y-r,z,x+r,y-r,z+.01f,y==0?x:x,y+r,z+.03f};
   if(i==0){const float f[9]={-.5f,-.5f,1,.5f,-.5f,1,0,.5f,1};std::copy(f,f+9,p);}
   if(i==1){std::copy(verts.begin(),verts.begin()+9,p);}
   if(i==2){p[2]=.04f;p[5]=.2f;p[8]=.2f;}
   if(i==3){p[2]=12.f;p[5]=9.f;p[8]=9.f;}
   if(i==4){p[3]=p[0];p[4]=p[1];p[5]=p[2];}
   verts.insert(verts.end(),p,p+9);
  }
  const bool indexed=(test&4u)!=0u;const unsigned stride=(test&8u)?36u:12u;
  std::vector<float> packed(n*3u*(stride/4u),0.f);std::vector<uint32_t> indices(n*3u);
  std::vector<unsigned> permutation(n*3u);for(unsigned i=0;i<n*3u;++i)permutation[i]=i;
  if(indexed)std::shuffle(permutation.begin(),permutation.end(),rng);
  for(unsigned i=0;i<n*3u;++i){unsigned dest=permutation[i];if(indexed&&i>=3u&&i<6u)dest=indices[i-3u];indices[i]=dest;std::copy_n(verts.data()+i*3u,3u,packed.data()+dest*(stride/4u));}
  D3D11_BUFFER_DESC b{};b.ByteWidth=UINT(packed.size()*4u);b.Usage=D3D11_USAGE_IMMUTABLE;b.BindFlags=D3D11_BIND_SHADER_RESOURCE;b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
  D3D11_SUBRESOURCE_DATA init{};init.pSysMem=packed.data();ComPtr<ID3D11Buffer> vb;if(FAILED(d->CreateBuffer(&b,&init,&vb)))return 3;
  D3D11_SHADER_RESOURCE_VIEW_DESC sv{};sv.Format=DXGI_FORMAT_R32_TYPELESS;sv.ViewDimension=D3D11_SRV_DIMENSION_BUFFEREX;sv.BufferEx.NumElements=UINT(packed.size());sv.BufferEx.Flags=D3D11_BUFFEREX_SRV_FLAG_RAW;
  ComPtr<ID3D11ShaderResourceView> view;if(FAILED(d->CreateShaderResourceView(vb.Get(),&sv,&view)))return 4;
  ComPtr<ID3D11Buffer> ib;ComPtr<ID3D11ShaderResourceView> indexView;
  if(indexed){D3D11_BUFFER_DESC id{};id.ByteWidth=UINT(indices.size()*4u);id.Usage=D3D11_USAGE_IMMUTABLE;id.BindFlags=D3D11_BIND_SHADER_RESOURCE;
   D3D11_SUBRESOURCE_DATA ii{};ii.pSysMem=indices.data();if(FAILED(d->CreateBuffer(&id,&ii,&ib)))return 9;
   D3D11_SHADER_RESOURCE_VIEW_DESC iv{};iv.Format=DXGI_FORMAT_R32_UINT;iv.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;iv.Buffer.NumElements=UINT(indices.size());if(FAILED(d->CreateShaderResourceView(ib.Get(),&iv,&indexView)))return 10;}
  Params p{};float yaw=(unit()-.5f)*.7f;p.forward[0]=std::sin(yaw);p.forward[2]=std::cos(yaw);p.right[0]=p.forward[2];p.right[2]=-p.forward[0];p.up[1]=1;
  p.eye[0]=(unit()-.5f)*.1f;p.eye[1]=(unit()-.5f)*.1f;
  p.dims[0]=15u+test%21u;p.dims[1]=(test%19u==0)?97u:13u+(test/3u)%17u;p.dims[2]=n;p.dims[3]=stride;p.config[0]=indexed?1u:0u;p.config[1]=3;p.config[3]=8;
  p.projection[0]=.6f+unit()*.8f;p.projection[1]=float(p.dims[0])/p.dims[1];p.projection[2]=.08f;p.projection[3]=10.f;p.options[0]=1u<<(test%4u);
  _putenv_s("CSE_WARP_GENESIS013_OPT","0");
  if(!ref.run(d.Get(),c.Get(),view.Get(),indexView.Get(),p,err)||!ref.read(c.Get(),rd,ri)){std::wcerr<<err;return 5;}
  struct Point{float x,y,z;};struct Camera{Point eye,f,r,u;float tanHalf,aspect;};
  Camera cam{{p.eye[0],p.eye[1],p.eye[2]},{p.forward[0],p.forward[1],p.forward[2]},{p.right[0],p.right[1],p.right[2]},{p.up[0],p.up[1],p.up[2]},p.projection[0],p.projection[1]};
  m3d::dx11::r001::Frustum frustum(cam);
  std::vector<WorkBlock> work;for(unsigned i=0;i<n;){unsigned k=(std::min)(1u+test%9u,n-i);
   Point lo{verts[i*9u],verts[i*9u+1],verts[i*9u+2]},hi=lo;
   for(unsigned j=i*3u;j<(i+k)*3u;++j){float x=verts[j*3u],y=verts[j*3u+1],z=verts[j*3u+2];lo.x=(std::min)(lo.x,x);lo.y=(std::min)(lo.y,y);lo.z=(std::min)(lo.z,z);hi.x=(std::max)(hi.x,x);hi.y=(std::max)(hi.y,y);hi.z=(std::max)(hi.z,z);}
   if(frustum.visible(lo,hi))work.push_back({i,k});i+=k;}
  _putenv_s("CSE_WARP_GENESIS013_OPT","1");
  std::vector<WorkBlock> reordered=work;std::vector<uint32_t> keys;for(size_t i=0;i<work.size();++i)keys.push_back(uint32_t(work.size()-i));
  sortLocalized(reordered,keys,1u+test%7u);
  auto sorted=reordered;std::sort(sorted.begin(),sorted.end(),[](auto a,auto b){return a.first<b.first;});
  if(sorted.size()!=work.size()||!std::equal(sorted.begin(),sorted.end(),work.begin(),[](auto a,auto b){return a.first==b.first&&a.count==b.count;}))return 15;
  unsigned preparedCount=0;bool preparedValid=false;
  for(unsigned mode:{3u,4u,5u,6u,7u,8u,9u,10u,11u,12u,13u,14u,15u,16u,17u,18u,19u,20u,21u,22u,23u,24u,25u,26u,27u,28u}){
   p.config[1]=mode;p.config[3]=mode>=7u?1u<<((test/4u)%7u):8u;p.options[2]=(test%29u==0)?1u:0u;p.options[3]=(test%31u==0)?1u:0u;
   auto& candidate=directMode(mode)?direct:opt;const auto& catalogue=spatialWindow(mode)?reordered:work;
   if(!candidate.run(d.Get(),c.Get(),view.Get(),indexView.Get(),p,err,false,&catalogue)||!candidate.read(c.Get(),dep,ids)){std::wcerr<<err;return 6;}
   if(rd!=dep||ri!=ids){size_t k=0;while(k<rd.size()&&rd[k]==dep[k]&&ri[k]==ids[k])++k;std::cerr<<"Mismatch case="<<test<<" mode="<<mode<<" sample="<<k<<" ref="<<rd[k]<<"/"<<ri[k]<<" got="<<dep[k]<<"/"<<ids[k]<<"\n";return 7;}
   if(mode<4u)continue;
   // Observe actual GPU overflow flags (not merely the requested injection).
   D3D11_BUFFER_DESC sd{};sd.ByteWidth=16;sd.Usage=D3D11_USAGE_STAGING;sd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;ComPtr<ID3D11Buffer> staging;
   if(FAILED(d->CreateBuffer(&sd,nullptr,&staging)))return 11;
   c->CopyResource(staging.Get(),candidate.statusBuffer());D3D11_MAPPED_SUBRESOURCE sm{};
   if(FAILED(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&sm)))return 12;
   Report report{};std::memcpy(&report,sm.pData,sizeof(report));c->Unmap(staging.Get(),0);
   if(mode==20u){preparedCount=report.projected;preparedValid=!report.recordOverflow;}
   if(bandMode(mode)){if(report.recordOverflow)++bandOverflows;else if(preparedValid&&report.projected>preparedCount)++bandCases;}
   if(adaptiveMode(mode)){if(report.recordOverflow)++adaptiveFallback;else{adaptiveSmall+=report.binEntries>0;adaptiveLarge+=report.projected>report.binEntries;}}
   if(mode==5u||mode==9u||mode==11u||mode==28u){if(report.recordOverflow)++fallbackCases;else if(report.tileOverflow)++tileFallbackCases;else ++tileCases;}
  }
  if((test+1)%200u==0)std::cout<<"checked "<<test+1<<"/"<<cases<<"\n";
 }
 if(cases>=2386u&&(!fallbackCases||!tileFallbackCases||!tileCases||!adaptiveFallback||!adaptiveSmall||!adaptiveLarge||!bandCases||!bandOverflows)){std::cerr<<"Missing exercised fallback or tile path";return 13;}
 std::cout<<"GENESIS017 "<<cases<<" cases, "<<26u*cases<<" candidate depth/owner comparisons, forced record cap "<<fallbackCases<<", actual tile overflow "<<tileFallbackCases<<", actual tile path "<<tileCases<<", adaptive overflow "<<adaptiveFallback<<", adaptive small "<<adaptiveSmall<<", adaptive large "<<adaptiveLarge<<", split bands "<<bandCases<<", band overflow "<<bandOverflows<<", seconds="<<std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()<<"\n";
 return 0;
}


#pragma once
// GENESIS008: opt-in real-scene compute visibility. No raster replacement yet.
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
namespace m3d::genesis008 {
using Microsoft::WRL::ComPtr;
inline const char* visibilityHlsl=R"HLSL(
ByteAddressBuffer positions : register(t0);
Buffer<uint> indices : register(t1);
RWBuffer<uint> depthKeys : register(u0);
RWBuffer<uint> owners : register(u1);
cbuffer Params : register(b0) {
 float4 eye; float4 forward; float4 right; float4 up;
 uint4 dims; // width,height,source triangle count,position stride
 uint4 config; // indexed,mode,stageIndex,lanes per triangle
 float4 projection; // tanHalf,aspect,near,far
};
float3 viewPoint(uint source){
 uint id=config.x!=0?indices[source]:source;
 float3 q=asfloat(positions.Load3(id*dims.w))-eye.xyz;
 return float3(dot(q,right.xyz),dot(q,up.xyz),dot(q,forward.xyz));
}
float sideZ(float3 p,float z,bool lower){return lower?p.z-z:z-p.z;}
uint clipZ(float3 inputPoly[6],uint n,float z,bool lower,out float3 outputPoly[6]){
 [unroll] for(uint j=0;j<6;++j)outputPoly[j]=0;
 uint count=0;
 [loop] for(uint i=0;i<n;++i){
  float3 a=inputPoly[i],b=inputPoly[(i+1)%n];float da=sideZ(a,z,lower),db=sideZ(b,z,lower);
  if(da>=0){outputPoly[count]=a;++count;}
  if((da>=0)!=(db>=0)){outputPoly[count]=lerp(a,b,da/(da-db));++count;}
 }
 return count;
}
float3 screen(float3 p){
 float inv=1.0/p.z;
 return float3((.5+.5*p.x*inv/projection.x)*dims.x,
  (.5-.5*p.y*inv*projection.y/projection.x)*dims.y,inv);
}
float3 edgeEq(float2 a,float2 b){return float3(a.y-b.y,b.x-a.x,a.x*b.y-a.y*b.x);}
float eval(float3 e,float2 p){return (e.x*p.x+e.y*p.y)+e.z;}
void constrain(float3 e,float y,inout int lo,inout int hi){
 // Conservative span: expand estimate, then use the exact same edge test.
 // Near-horizontal edges cannot reduce the span safely.
 if(abs(e.x)<1e-5)return;
 float v=-(e.y*y+e.z)/e.x-.5;
 float guard=2.+1e-5*(abs(e.y*y)+abs(e.z))/abs(e.x);
 if(e.x>0)lo=max(lo,int(clamp(floor(v-guard),-1.,float(dims.x))));
 else hi=min(hi,int(clamp(ceil(v+guard),-1.,float(dims.x))));
}
void raster(float3 a,float3 b,float3 c,uint id,uint local){
 float3 e0=edgeEq(b.xy,c.xy),e1=edgeEq(c.xy,a.xy),e2=edgeEq(a.xy,b.xy);
 float area=eval(e0,a.xy);
 if(!isfinite(area)||abs(area)<1e-7)return;
 if(area<0){e0=-e0;e1=-e1;e2=-e2;area=-area;}
 float2 mn=min(a.xy,min(b.xy,c.xy)),mx=max(a.xy,max(b.xy,c.xy));
 if(!all(isfinite(mn))||!all(isfinite(mx))||mx.x<.5||mx.y<.5||mn.x>dims.x-.5||mn.y>dims.y-.5)return;
 int x0=int(clamp(ceil(mn.x-.5),0.,float(dims.x-1)));
 int x1=int(clamp(floor(mx.x-.5),0.,float(dims.x-1)));
 int y0=int(clamp(ceil(mn.y-.5),0.,float(dims.y-1)));
 int y1=int(clamp(floor(mx.y-.5),0.,float(dims.y-1)));
 [loop] for(int y=y0+int(local);y<=y1;y+=int(config.w)){
  int lo=x0,hi=x1;float sy=float(y)+.5;
  if(config.y==1){constrain(e0,sy,lo,hi);constrain(e1,sy,lo,hi);constrain(e2,sy,lo,hi);}
  [loop] for(int x=lo;x<=hi;++x){
   float2 pt=float2(float(x)+.5,sy);
   float w0=eval(e0,pt),w1=eval(e1,pt),w2=eval(e2,pt);
   if(w0<0||w1<0||w2<0)continue;
   float inv=((w0*a.z+w1*b.z)+w2*c.z)/area;
   if(!isfinite(inv)||inv<=0)continue;
   uint key=asuint(inv),pix=uint(y)*dims.x+uint(x),previous;
   if(config.z==0)InterlockedMax(depthKeys[pix],key,previous);
   else if(depthKeys[pix]==key)InterlockedMin(owners[pix],id+1,previous);
  }
 }
}
[numthreads(64,1,1)]
void main(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 uint lanes=config.w,local=lane%lanes;
 uint id=(group.x+group.y*32768u)*(64u/lanes)+lane/lanes;
 if(id>=dims.z)return;
 float3 p[6],q[6],r[6];
 [unroll] for(uint k=0;k<6;++k)p[k]=0;
 p[0]=viewPoint(id*3);p[1]=viewPoint(id*3+1);p[2]=viewPoint(id*3+2);
 if(!all(isfinite(p[0]))||!all(isfinite(p[1]))||!all(isfinite(p[2])))return;
 uint n=clipZ(p,3,projection.z,true,q);if(n<3)return;
 n=clipZ(q,n,projection.w,false,r);if(n<3)return;
 float3 a=screen(r[0]);
 [loop] for(uint k=1;k+1<n;++k)raster(a,screen(r[k]),screen(r[k+1]),id,local);
}
)HLSL";
struct alignas(16) Params{
 float eye[4]{},forward[4]{},right[4]{},up[4]{};
 uint32_t dims[4]{},config[4]{};
 float projection[4]{};
};
static_assert(sizeof(Params)==112,"GENESIS008 constant layout");
inline unsigned envMode(){
 const char* p=std::getenv("CSE_WARP_GENESIS008_MODE");
 return p&&std::strcmp(p,"scanline")==0?1u:p&&std::strcmp(p,"pineda")==0?2u:0u;
}
inline unsigned envLanes(){
 const char* p=std::getenv("CSE_WARP_GENESIS008_LANES");
 if(p)for(unsigned n:{1u,2u,4u,8u,16u,32u,64u})if(std::to_string(n)==p)return n;
 return 8;
}
class Visibility {
 ComPtr<ID3D11Device> device_;
 ComPtr<ID3D11ComputeShader> shader_;
 ComPtr<ID3D11Buffer> constants_,depth_,owner_;
 ComPtr<ID3D11UnorderedAccessView> depthUav_,ownerUav_;
 uint32_t pixels_=0;
 bool logged_=false;
 bool ensure(ID3D11Device* d,uint32_t pixels,std::wstring& error){
  if(device_.Get()!=d){*this=Visibility{};device_=d;}
  if(!shader_){
   ComPtr<ID3DBlob> code,diag;
   HRESULT hr=D3DCompile(visibilityHlsl,std::strlen(visibilityHlsl),"GENESIS008",nullptr,nullptr,"main","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_IEEE_STRICTNESS,0,&code,&diag);
   if(FAILED(hr)){if(diag)std::fprintf(stderr,"%s\n",(const char*)diag->GetBufferPointer());error=L"GENESIS008 shader compilation failed";return false;}
   if(FAILED(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shader_))){error=L"GENESIS008 shader creation failed";return false;}
   D3D11_BUFFER_DESC b{};b.ByteWidth=sizeof(Params);b.Usage=D3D11_USAGE_DEFAULT;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
   if(FAILED(d->CreateBuffer(&b,nullptr,&constants_))){shader_.Reset();error=L"GENESIS008 constants failed";return false;}
  }
  if(pixels_==pixels&&depthUav_&&ownerUav_)return true;
  pixels_=0;depthUav_.Reset();ownerUav_.Reset();depth_.Reset();owner_.Reset();
  D3D11_BUFFER_DESC b{};b.ByteWidth=pixels*4;b.Usage=D3D11_USAGE_DEFAULT;b.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
  D3D11_UNORDERED_ACCESS_VIEW_DESC u{};u.Format=DXGI_FORMAT_R32_UINT;u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;u.Buffer.NumElements=pixels;
  if(FAILED(d->CreateBuffer(&b,nullptr,&depth_))||FAILED(d->CreateBuffer(&b,nullptr,&owner_))||
    FAILED(d->CreateUnorderedAccessView(depth_.Get(),&u,&depthUav_))||FAILED(d->CreateUnorderedAccessView(owner_.Get(),&u,&ownerUav_))){error=L"GENESIS008 visibility buffer allocation failed";return false;}
  pixels_=pixels;return true;
 }
public:
 bool read(ID3D11DeviceContext* c,std::vector<uint32_t>& depth,std::vector<uint32_t>& owner){
  if(!pixels_||!device_||!depth_||!owner_)return false;
  D3D11_BUFFER_DESC b{};b.ByteWidth=pixels_*4;b.Usage=D3D11_USAGE_STAGING;b.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> stage;if(FAILED(device_->CreateBuffer(&b,nullptr,&stage)))return false;
  auto get=[&](ID3D11Buffer* src,std::vector<uint32_t>& out){
   out.resize(pixels_);c->CopyResource(stage.Get(),src);D3D11_MAPPED_SUBRESOURCE m{};
   if(FAILED(c->Map(stage.Get(),0,D3D11_MAP_READ,0,&m)))return false;
   std::memcpy(out.data(),m.pData,pixels_*4);c->Unmap(stage.Get(),0);return true;
  };return get(depth_.Get(),depth)&&get(owner_.Get(),owner);
 }
 bool run(ID3D11Device* d,ID3D11DeviceContext* c,ID3D11ShaderResourceView* vertices,ID3D11ShaderResourceView* indices,Params p,std::wstring& error,bool capture=true){
  uint64_t pixels=uint64_t(p.dims[0])*p.dims[1];
  if(!d||!c||!vertices||!p.dims[0]||!p.dims[1]||pixels>3840ull*2160||!p.dims[2]||p.dims[2]>4000000||
    (p.dims[3]!=12&&p.dims[3]!=36)||p.config[0]!=(indices?1u:0u)||p.config[1]<1||p.config[1]>2||
    !p.config[3]||p.config[3]>64||(p.config[3]&(p.config[3]-1))){error=L"GENESIS008 invalid geometry/viewport";return false;}
  if(!ensure(d,uint32_t(pixels),error))return false;
  UINT zero[4]{},empty[4]={0xffffffffu,0xffffffffu,0xffffffffu,0xffffffffu};
  c->ClearUnorderedAccessViewUint(depthUav_.Get(),zero);c->ClearUnorderedAccessViewUint(ownerUav_.Get(),empty);
  ID3D11ShaderResourceView* srv[]={vertices,indices};ID3D11UnorderedAccessView* uav[]={depthUav_.Get(),ownerUav_.Get()};auto cb=constants_.Get();
  c->CSSetShader(shader_.Get(),nullptr,0);c->CSSetConstantBuffers(0,1,&cb);c->CSSetShaderResources(0,2,srv);
  UINT per=64/p.config[3],groups=(p.dims[2]+per-1)/per;
  for(UINT phase=0;phase<2;++phase){
   p.config[2]=phase;c->UpdateSubresource(constants_.Get(),0,nullptr,&p,0,0);
   c->CSSetUnorderedAccessViews(0,2,uav,nullptr);c->Dispatch((std::min)(groups,32768u),(groups+32767)/32768,1);
   ID3D11UnorderedAccessView* none[2]{};c->CSSetUnorderedAccessViews(0,2,none,nullptr);
  }
  ID3D11ShaderResourceView* ns[2]{};c->CSSetShaderResources(0,2,ns);c->CSSetShader(nullptr,nullptr,0);
  ID3D11Buffer* nc=nullptr;c->CSSetConstantBuffers(0,1,&nc);
  if(capture&&!logged_){
   std::vector<uint32_t> dep,ids;if(!read(c,dep,ids)){error=L"GENESIS008 capture failed";return false;}
   uint64_t hash=14695981039346656037ull,visible=0,invalid=0;
   for(size_t i=0;i<dep.size();++i){hash=(hash^dep[i])*1099511628211ull;hash=(hash^ids[i])*1099511628211ull;visible+=ids[i]!=0xffffffffu;invalid+=(dep[i]!=0)!=(ids[i]!=0xffffffffu);}
   if(invalid){error=L"GENESIS008 depth/owner mismatch";return false;}
   const char* path=std::getenv("CSE_WARP_GENESIS008_DUMP");
   if(path&&*path){std::ofstream file(std::string(path)+".ppm",std::ios::binary);file<<"P6\n"<<p.dims[0]<<" "<<p.dims[1]<<"\n255\n";
    for(uint32_t id:ids){uint32_t color=id*2654435761u;char rgb[3]={char(color>>16),char(color>>8),char(color)};if(id==0xffffffffu)rgb[0]=rgb[1]=rgb[2]=0;file.write(rgb,3);}if(!file){error=L"GENESIS008 dump write failed";return false;}}
   std::fprintf(stderr,"GENESIS008_ACTIVE mode=%u lanes=%u triangles=%u width=%u height=%u visible=%llu hash=%016llx\n",p.config[1],p.config[3],p.dims[2],p.dims[0],p.dims[1],(unsigned long long)visible,(unsigned long long)hash);std::fflush(stderr);logged_=true;
  }
  return true;
 }
};
}

#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdint>
#include <vector>
#include <iostream>
#include <stdexcept>
#include <string>
#include <cstring>
#include <chrono>
#include <fstream>
#include <limits>
using Microsoft::WRL::ComPtr;
static void check(HRESULT h){if(FAILED(h))throw std::runtime_error("D3D11 HRESULT "+std::to_string((unsigned)h));}
struct Draw {uint32_t color,depth,w,h;int32_t left,top;uint32_t diameter,id;float z,radius;uint32_t pad[2];};
static_assert(sizeof(Draw)==48);
struct Tile {uint32_t offset,count;};
struct Config {uint32_t w,h,tiles,count;};
int main(int argc,char**argv){
 try {
 bool hardware=argc>1&&std::string(argv[1])=="hardware";
 bool scene=argc==4&&std::string(argv[1])=="scene";
 ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;D3D_FEATURE_LEVEL level;
 check(D3D11CreateDevice(nullptr,hardware?D3D_DRIVER_TYPE_HARDWARE:D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,&level,&ctx));
 ComPtr<ID3DBlob> code,errors;
 HRESULT hr=D3DCompileFromFile(L"compose.hlsl",nullptr,nullptr,"main","cs_5_0",D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&errors);
 if(errors)std::cerr<<(const char*)errors->GetBufferPointer();check(hr);
 ComPtr<ID3D11ComputeShader> shader;check(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shader));
 auto buffer=[&](UINT bytes,UINT bind,UINT misc,UINT stride,const void* data,D3D11_USAGE usage=D3D11_USAGE_DEFAULT,UINT cpu=0){
  D3D11_BUFFER_DESC b{};b.ByteWidth=bytes;b.BindFlags=bind;b.MiscFlags=misc;b.StructureByteStride=stride;b.Usage=usage;b.CPUAccessFlags=cpu;
  D3D11_SUBRESOURCE_DATA init{};init.pSysMem=data;ComPtr<ID3D11Buffer> result;check(dev->CreateBuffer(&b,data?&init:nullptr,&result));return result;
 };
 auto srv=[&](ID3D11Buffer* b,UINT n,bool raw){
  D3D11_SHADER_RESOURCE_VIEW_DESC d{};d.Format=raw?DXGI_FORMAT_R32_TYPELESS:DXGI_FORMAT_UNKNOWN;d.ViewDimension=raw?D3D11_SRV_DIMENSION_BUFFEREX:D3D11_SRV_DIMENSION_BUFFER;
  if(raw){d.BufferEx.NumElements=n;d.BufferEx.Flags=D3D11_BUFFEREX_SRV_FLAG_RAW;}else d.Buffer.NumElements=n;
  ComPtr<ID3D11ShaderResourceView> s;check(dev->CreateShaderResourceView(b,&d,&s));return s;
 };
 UINT W=128,H=72;
 std::vector<uint32_t> pages(16,0);for(int i=0;i<4;i++){pages[i]=0xff0000ff;pages[8+i]=0x8000ff00;}
 std::vector<Draw> draws={{0,16,2,2,0,0,W,0,3,1,{0,0}},{32,48,2,2,0,0,W,1,2,1,{0,0}}};
 std::vector<Tile> tiles;std::vector<uint32_t> indices={0,1};
 if(scene){
  std::ifstream in(argv[2],std::ios::binary);uint32_t header[6]{};
  auto read=[&](void* p,size_t n){if(!in.read(static_cast<char*>(p),n))throw std::runtime_error("invalid scene packet");};
  read(header,sizeof(header));W=header[0];H=header[1];
  if(!W||!H||W>4096||H>4096||header[2]>128u*1024*1024||header[2]%4||!header[2]||!header[3]||header[3]>100000||header[4]!=((W+7)/8)*((H+7)/8)||header[5]>50000000)throw std::runtime_error("packet limits");
  pages.resize(header[2]/4);draws.resize(header[3]);tiles.resize(header[4]);indices.resize(header[5]);
  read(pages.data(),pages.size()*4);read(draws.data(),draws.size()*sizeof(Draw));read(tiles.data(),tiles.size()*sizeof(Tile));read(indices.data(),indices.size()*4);
  for(auto& d:draws){uint64_t n=uint64_t(d.w)*d.h*4;if(!d.w||!d.h||!d.diameter||uint64_t(d.color)+n>header[2]||uint64_t(d.depth)+n>header[2])throw std::runtime_error("invalid page");}
  for(auto t:tiles)if(uint64_t(t.offset)+t.count>indices.size())throw std::runtime_error("invalid tile");
  for(auto i:indices)if(i>=draws.size())throw std::runtime_error("invalid draw index");
 }else tiles.assign(((W+7)/8)*((H+7)/8),{0,2});
 const UINT TX=(W+7)/8,TY=(H+7)/8;Config config{W,H,TX,UINT(draws.size())};
 auto arena=buffer(UINT(pages.size()*4),D3D11_BIND_SHADER_RESOURCE,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0,pages.data(),D3D11_USAGE_IMMUTABLE);
 auto db=buffer(UINT(draws.size()*sizeof(Draw)),D3D11_BIND_SHADER_RESOURCE,D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,sizeof(Draw),draws.data());
 auto tb=buffer(UINT(tiles.size()*sizeof(Tile)),D3D11_BIND_SHADER_RESOURCE,D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,sizeof(Tile),tiles.data());
 auto ib=buffer(UINT(indices.size()*4),D3D11_BIND_SHADER_RESOURCE,D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,4,indices.data());
 auto cb=buffer(sizeof(config),D3D11_BIND_CONSTANT_BUFFER,0,0,&config);
 auto ob=buffer(W*H*4,D3D11_BIND_UNORDERED_ACCESS,D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,4,nullptr);
 auto rb=buffer(W*H*4,0,0,0,nullptr,D3D11_USAGE_STAGING,D3D11_CPU_ACCESS_READ);
 auto s0=srv(arena.Get(),UINT(pages.size()),true),s1=srv(db.Get(),UINT(draws.size()),false),s2=srv(tb.Get(),UINT(tiles.size()),false),s3=srv(ib.Get(),UINT(indices.size()),false);
 D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=W*H;
 ComPtr<ID3D11UnorderedAccessView> u;check(dev->CreateUnorderedAccessView(ob.Get(),&ud,&u));
 ID3D11ShaderResourceView* ss[]={s0.Get(),s1.Get(),s2.Get(),s3.Get()};ID3D11UnorderedAccessView* us[]={u.Get()};ID3D11Buffer* cs[]={cb.Get()};
 ctx->CSSetShader(shader.Get(),nullptr,0);ctx->CSSetShaderResources(0,4,ss);ctx->CSSetConstantBuffers(0,1,cs);
 auto run=[&](uint32_t expected){
 auto started=std::chrono::steady_clock::now();
 ctx->CSSetUnorderedAccessViews(0,1,us,nullptr);ctx->Dispatch(TX,TY,1);ID3D11UnorderedAccessView* nil=nullptr;ctx->CSSetUnorderedAccessViews(0,1,&nil,nullptr);
 ctx->CopyResource(rb.Get(),ob.Get());D3D11_MAPPED_SUBRESOURCE map{};check(ctx->Map(rb.Get(),0,D3D11_MAP_READ,0,&map));
 auto* p=static_cast<const uint32_t*>(map.pData);bool ok=true;if(scene){std::ofstream out(argv[3],std::ios::binary);out.write(reinterpret_cast<const char*>(p),size_t(W)*H*4);ok=bool(out);}else for(UINT i=0;i<W*H;i++)ok&=p[i]==expected;ctx->Unmap(rb.Get(),0);if(!ok)throw std::runtime_error("pixel mismatch");
 if(scene)std::cout<<"scene dispatch + readback ms: "<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count()<<"\n";
 };
 if(scene){run(0);return 0;}
 run(0xff00807f);
 // Switch only page descriptor, never rewrite the immutable arena.
 draws[1].color=0;draws[1].depth=16;ctx->UpdateSubresource(db.Get(),0,nullptr,draws.data(),0,0);run(0xff0000ff);
 std::cout<<"NPM DX11 "<<(hardware?"hardware":"software WARP")<<" smoke: page switch, depth and transparency passed; "<<W*H<<" pixels per case\n";return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}

#pragma once
// ZE2 020: threshold, packed and explicit stacks, stackless DFS and compiler diagnostics.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>
using Microsoft::WRL::ComPtr;
using U=uint32_t;
struct Node {float lo[3];U c0;float hi[3];U c1,c2,c3,first,count,children,pad;};
struct Triangle {float a[3],b[3],c[3];};
struct Ray {float o[3],low,d[3];U previous;};
using Hit=std::array<U,8>;
static_assert(sizeof(Node)==56&&sizeof(Triangle)==36&&sizeof(Ray)==32&&sizeof(Hit)==32);
static void ck(HRESULT hr,const char* s){if(FAILED(hr))throw std::runtime_error(std::string(s)+" HRESULT="+std::to_string(static_cast<unsigned long>(hr)));}
struct Scene{
 std::vector<Node> nodes;
 std::vector<Triangle> triangles;
 std::vector<U> order;
 U build(int x,int y,int size){
  U id=static_cast<U>(nodes.size());nodes.emplace_back();Node n{};
  if(size==1){
   float a=float(x)-16.f,b=float(y)-16.f,z=8.f+float((x*13+y*7)%17)*.0625f;
   n.lo[0]=a;n.lo[1]=b;n.lo[2]=z;n.hi[0]=a+.875f;n.hi[1]=b+.875f;n.hi[2]=z;
   n.first=static_cast<U>(order.size());n.count=1;
   order.push_back(static_cast<U>(triangles.size()));triangles.push_back({{a,b,z},{a+.875f,b,z},{a,b+.875f,z}});
  }else{
   int h=size/2;U k[4]={build(x,y,h),build(x+h,y,h),build(x,y+h,h),build(x+h,y+h,h)};
   n.c0=k[0];n.c1=k[1];n.c2=k[2];n.c3=k[3];n.children=4;
   for(int axis=0;axis<3;++axis){n.lo[axis]=nodes[k[0]].lo[axis];n.hi[axis]=nodes[k[0]].hi[axis];for(int j=1;j<4;++j){n.lo[axis]=std::min(n.lo[axis],nodes[k[j]].lo[axis]);n.hi[axis]=std::max(n.hi[axis],nodes[k[j]].hi[axis]);}}
  }
  n.pad=static_cast<U>(nodes.size());nodes[id]=n;return id;
 }
};
struct Device {
 ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> c;
 explicit Device(bool warp){
  ComPtr<IDXGIFactory1> factory;ComPtr<IDXGIAdapter1> intel,adapter;
  if(!warp){
   ck(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),"factory");
   for(U i=0;factory->EnumAdapters1(i,&adapter)==S_OK;++i){DXGI_ADAPTER_DESC1 desc{};adapter->GetDesc1(&desc);if(desc.VendorId==0x8086&&!(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)){intel=adapter;break;}adapter.Reset();}
   if(!intel)throw std::runtime_error("No Intel hardware adapter. Use --warp for correctness only.");
  }
  D3D_FEATURE_LEVEL level{},want=D3D_FEATURE_LEVEL_11_0;
  ck(D3D11CreateDevice(intel.Get(),warp?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_UNKNOWN,nullptr,0,&want,1,D3D11_SDK_VERSION,&d,&level,&c),"device");
  ComPtr<IDXGIDevice> dx;ComPtr<IDXGIAdapter> actual;DXGI_ADAPTER_DESC desc{};
  ck(d.As(&dx),"DXGI device");ck(dx->GetAdapter(&actual),"adapter");ck(actual->GetDesc(&desc),"adapter desc");
  std::cout<<"adapter_vendor="<<desc.VendorId<<" device="<<desc.DeviceId<<" warp="<<warp<<"\n";
 }
 ComPtr<ID3D11Buffer> buffer(U count,U stride,U bind,const void* initial=nullptr,bool structured=true){
  D3D11_BUFFER_DESC b{};b.ByteWidth=count*stride;b.Usage=initial?D3D11_USAGE_IMMUTABLE:D3D11_USAGE_DEFAULT;b.BindFlags=bind;
  if(structured){b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;b.StructureByteStride=stride;}
  D3D11_SUBRESOURCE_DATA data{};data.pSysMem=initial;ComPtr<ID3D11Buffer> result;
  ck(d->CreateBuffer(&b,initial?&data:nullptr,&result),"buffer");return result;
 }
 ComPtr<ID3D11ShaderResourceView> srv(ID3D11Buffer* b,U count){
  D3D11_SHADER_RESOURCE_VIEW_DESC s{};s.Format=DXGI_FORMAT_UNKNOWN;s.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;s.Buffer.NumElements=count;ComPtr<ID3D11ShaderResourceView> v;
  ck(d->CreateShaderResourceView(b,&s,&v),"srv");return v;
 }
 ComPtr<ID3D11Query> query(D3D11_QUERY type){
  D3D11_QUERY_DESC q{};q.Query=type;ComPtr<ID3D11Query> x;ck(d->CreateQuery(&q,&x),"query");return x;
 }
 template<class T> void get(ID3D11Query* q,T& out){
  auto end=std::chrono::steady_clock::now()+std::chrono::seconds(90);
  for(;;){auto hr=c->GetData(q,&out,sizeof(out),0);if(hr==S_OK)return;ck(hr,"GetData");if(std::chrono::steady_clock::now()>end)throw std::runtime_error("GPU timeout");Sleep(1);}
 }
 ComPtr<ID3D11ComputeShader> compile(const std::filesystem::path& file){
  ComPtr<ID3DBlob> blob,errors;auto hr=D3DCompileFromFile(file.c_str(),nullptr,nullptr,"CSTrace","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_IEEE_STRICTNESS,0,&blob,&errors);
  if(errors)std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()),errors->GetBufferSize());
  ck(hr,"compile trace");
  std::filesystem::create_directories("dxbc");
  auto stem=std::filesystem::path("dxbc")/file.stem();
  auto write=[&](const char* ext,ID3DBlob* data){auto p=stem;p+=ext;std::ofstream o(p,std::ios::binary);o.write(static_cast<const char*>(data->GetBufferPointer()),data->GetBufferSize());if(!o)throw std::runtime_error("diagnostic write");};
  write(".dxbc",blob.Get());
  ComPtr<ID3DBlob> asmText;ck(D3DDisassemble(blob->GetBufferPointer(),blob->GetBufferSize(),0,nullptr,&asmText),"disassemble");write(".asm",asmText.Get());
  ComPtr<ID3D11ShaderReflection> reflection;ck(D3DReflect(blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&reflection)),"reflect");
  D3D11_SHADER_DESC desc{};ck(reflection->GetDesc(&desc),"shader description");
  std::ofstream stats("ZFLOW_021_REFLECTION.csv",std::ios::app);
  stats<<file.stem().string()<<','<<blob->GetBufferSize()<<','<<desc.InstructionCount<<','<<desc.TempRegisterCount<<','<<desc.TempArrayCount<<','<<desc.StaticFlowControlCount<<','<<desc.DynamicFlowControlCount<<','<<desc.TextureLoadInstructions<<','<<desc.FloatInstructionCount<<','<<desc.IntInstructionCount<<','<<desc.UintInstructionCount<<'\n';
  if(!stats)throw std::runtime_error("reflection CSV");
  std::cout<<"DXBC "<<file.stem().string()<<" bytes="<<blob->GetBufferSize()<<" instructions="<<desc.InstructionCount<<" temp="<<desc.TempRegisterCount<<" arrays="<<desc.TempArrayCount<<" dynamic="<<desc.DynamicFlowControlCount<<"\n";
  ComPtr<ID3D11ComputeShader> cs;ck(d->CreateComputeShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,&cs),"create shader");return cs;
 }
};

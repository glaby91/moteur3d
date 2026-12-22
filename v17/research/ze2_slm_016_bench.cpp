// Standalone native DX11 A/B. Original ZE2 CSTrace math, synthetic DFS BVH.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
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
  nodes[id]=n;return id;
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
  ck(hr,"compile trace");ComPtr<ID3D11ComputeShader> cs;ck(d->CreateComputeShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,&cs),"create shader");return cs;
 }
};
int main(int argc,char** argv){
 try{
  bool warp=argc>1&&std::string(argv[1])=="--warp";
  U count=warp?259u:8195u;int repeats=warp?1:5;
  Device g(warp);Scene s;s.build(0,0,32);
  auto nb=g.buffer(U(s.nodes.size()),sizeof(Node),D3D11_BIND_SHADER_RESOURCE,s.nodes.data());
  auto ob=g.buffer(U(s.order.size()),sizeof(U),D3D11_BIND_SHADER_RESOURCE,s.order.data());
  auto tb=g.buffer(U(s.triangles.size()),sizeof(Triangle),D3D11_BIND_SHADER_RESOURCE,s.triangles.data());
  auto nv=g.srv(nb.Get(),U(s.nodes.size())),ov=g.srv(ob.Get(),U(s.order.size())),tv=g.srv(tb.Get(),U(s.triangles.size()));
  auto rb=g.buffer(count,sizeof(Ray),D3D11_BIND_SHADER_RESOURCE);auto rv=g.srv(rb.Get(),count);
  auto hb=g.buffer(count,sizeof(Hit),D3D11_BIND_UNORDERED_ACCESS);
  D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=count;
  ComPtr<ID3D11UnorderedAccessView> hv;ck(g.d->CreateUnorderedAccessView(hb.Get(),&ud,&hv),"uav");
  D3D11_BUFFER_DESC sd{};sd.ByteWidth=count*sizeof(Hit);sd.Usage=D3D11_USAGE_STAGING;sd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> read;ck(g.d->CreateBuffer(&sd,nullptr,&read),"readback");
  auto cb=g.buffer(1,16,D3D11_BIND_CONSTANT_BUFFER,nullptr,false);U params[]={count,U(s.nodes.size()),U(s.triangles.size()),U(s.order.size())};
  g.c->UpdateSubresource(cb.Get(),0,nullptr,params,0,0);
  auto dis=g.query(D3D11_QUERY_TIMESTAMP_DISJOINT),start=g.query(D3D11_QUERY_TIMESTAMP),end=g.query(D3D11_QUERY_TIMESTAMP);
  struct Variant{U group,slots;ComPtr<ID3D11ComputeShader> shader;};
  std::vector<Variant> variants;
  auto load=[&](U group,U slots){auto name="g"+std::to_string(group)+"_s"+std::to_string(slots)+".hlsl";variants.push_back({group,slots,g.compile(std::filesystem::path("slm-shaders")/name)});};
  load(64,0);
  for(U group:{32u,64u,128u})for(U slots:{0u,1u,8u,32u})if(group!=64||slots!=0)load(group,slots);
  std::ofstream csv("ZE2_SLM_016.csv");if(!csv)throw std::runtime_error("CSV");
  csv<<"pattern,group,slm_nodes,slm_bytes,rays,repeat,gpu_ms,identical,warp\n";
  std::mt19937 rng(16025);
  for(int pattern=0;pattern<3;++pattern){
   std::vector<Ray> rays(count);
   for(U i=0;i<count;++i){
    U cell=pattern==0?(i%1024u):(rng()%1024u);
    float x=float(cell%32u)-15.875f,y=float(cell/32u)-15.875f;
    if(pattern==2&&i%3==0)x+=64.f;
    rays[i]={{x,y,0},.001f,{0,0,1},0xffffffffu};
   }
   g.c->UpdateSubresource(rb.Get(),0,nullptr,rays.data(),0,0);
   std::vector<Hit> reference(count),actual(count);
   auto dispatch=[&](const Variant& v,bool timed){
    ID3D11ShaderResourceView* sr[]={nv.Get(),ov.Get(),tv.Get(),rv.Get()};
    ID3D11UnorderedAccessView* ua=hv.Get();ID3D11Buffer* cc=cb.Get();
    g.c->CSSetShader(v.shader.Get(),nullptr,0);g.c->CSSetShaderResources(0,4,sr);g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);g.c->CSSetConstantBuffers(0,1,&cc);
    if(timed){g.c->Begin(dis.Get());g.c->End(start.Get());}
    g.c->Dispatch((count+v.group-1)/v.group,1,1);
    if(timed){g.c->End(end.Get());g.c->End(dis.Get());}
    ID3D11ShaderResourceView* zero[4]{};ua=nullptr;g.c->CSSetShaderResources(0,4,zero);g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);
    double ms=-1;
    if(timed){D3D11_QUERY_DATA_TIMESTAMP_DISJOINT di{};UINT64 a=0,b=0;g.get(dis.Get(),di);g.get(start.Get(),a);g.get(end.Get(),b);if(!di.Disjoint&&di.Frequency&&b>=a)ms=1000.*double(b-a)/double(di.Frequency);}
    g.c->CopyResource(read.Get(),hb.Get());D3D11_MAPPED_SUBRESOURCE m{};ck(g.c->Map(read.Get(),0,D3D11_MAP_READ,0,&m),"map");
    std::memcpy(actual.data(),m.pData,count*sizeof(Hit));g.c->Unmap(read.Get(),0);return ms;
   };
   dispatch(variants[0],false);reference=actual;
   for(U i=0;i<count;++i){const bool hit=pattern!=2||i%3!=0;if(reference[i][1]!=(hit?1u:0u))throw std::runtime_error("reference expected hit/miss mismatch");}
   // One warmup per candidate, then alternate forward/reverse order.
   for(auto& v:variants){dispatch(v,false);if(actual!=reference)throw std::runtime_error("warmup parity mismatch");}
   for(int rep=0;rep<repeats;++rep)for(size_t j=0;j<variants.size();++j){
    const auto& v=variants[rep%2?variants.size()-1-j:j];double ms=dispatch(v,true);bool same=actual==reference;
    csv<<pattern<<','<<v.group<<','<<v.slots<<','<<v.slots*sizeof(Node)<<','<<count<<','<<rep<<','<<ms<<','<<same<<','<<warp<<'\n';csv.flush();
    if(!same)throw std::runtime_error("bitwise hit parity mismatch");
   }
   std::cout<<"pattern "<<pattern<<" PASS all variants, "<<count<<" rays\n";
  }
  std::cout<<"PASS 12 variants; exact 32-byte hit records. GPU time is kernel only, not FPS.\n";
  return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}

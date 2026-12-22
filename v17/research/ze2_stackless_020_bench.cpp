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
  std::ofstream stats("DXBC_020_REFLECTION.csv",std::ios::app);
  stats<<file.stem().string()<<','<<blob->GetBufferSize()<<','<<desc.InstructionCount<<','<<desc.TempRegisterCount<<','<<desc.TempArrayCount<<','<<desc.StaticFlowControlCount<<','<<desc.DynamicFlowControlCount<<','<<desc.TextureLoadInstructions<<','<<desc.FloatInstructionCount<<','<<desc.IntInstructionCount<<','<<desc.UintInstructionCount<<'\n';
  if(!stats)throw std::runtime_error("reflection CSV");
  std::cout<<"DXBC "<<file.stem().string()<<" bytes="<<blob->GetBufferSize()<<" instructions="<<desc.InstructionCount<<" temp="<<desc.TempRegisterCount<<" arrays="<<desc.TempArrayCount<<" dynamic="<<desc.DynamicFlowControlCount<<"\n";
  ComPtr<ID3D11ComputeShader> cs;ck(d->CreateComputeShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,&cs),"create shader");return cs;
 }
};
int main(int argc,char** argv){
 try{
  bool warp=argc>1&&std::string(argv[1])=="--warp";
  const std::string profile=argc==3&&std::string(argv[1])=="--profile"?argv[2]:"";
  const auto shaderRoot=std::filesystem::absolute("register-shaders");
  if(!profile.empty()){
   if(profile.find_first_not_of("gcr_0123456789")!=std::string::npos)throw std::runtime_error("Invalid profile name");
   const auto dir=std::filesystem::path("profiles")/profile;std::filesystem::create_directories(dir);std::filesystem::current_path(dir);
  }
  U count=warp?259u:8195u;int repeats=warp?1:5;
  Device g(warp);Scene s;s.build(0,0,32);
  auto nb=g.buffer(U(s.nodes.size()),sizeof(Node),D3D11_BIND_SHADER_RESOURCE);
  auto ob=g.buffer(U(s.order.size()),sizeof(U),D3D11_BIND_SHADER_RESOURCE,s.order.data());
  auto tb=g.buffer(U(s.triangles.size()),sizeof(Triangle),D3D11_BIND_SHADER_RESOURCE,s.triangles.data());
  auto nv=g.srv(nb.Get(),U(s.nodes.size())),ov=g.srv(ob.Get(),U(s.order.size())),tv=g.srv(tb.Get(),U(s.triangles.size()));
  auto rb=g.buffer(count,sizeof(Ray),D3D11_BIND_SHADER_RESOURCE);auto rv=g.srv(rb.Get(),count);
  auto hb=g.buffer(count,sizeof(Hit),D3D11_BIND_UNORDERED_ACCESS);
  D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=count;
  ComPtr<ID3D11UnorderedAccessView> hv;ck(g.d->CreateUnorderedAccessView(hb.Get(),&ud,&hv),"uav");
  D3D11_BUFFER_DESC sd{};sd.ByteWidth=count*sizeof(Hit);sd.Usage=D3D11_USAGE_STAGING;sd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> read;ck(g.d->CreateBuffer(&sd,nullptr,&read),"readback");
  // Per-ray disjoint address ranges; no shared writes or initialization needed.
  auto scratch=g.buffer(count*128u,8,D3D11_BIND_UNORDERED_ACCESS);
  D3D11_UNORDERED_ACCESS_VIEW_DESC su{};su.Format=DXGI_FORMAT_UNKNOWN;su.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;su.Buffer.NumElements=count*128u;
  ComPtr<ID3D11UnorderedAccessView> scratchView;ck(g.d->CreateUnorderedAccessView(scratch.Get(),&su,&scratchView),"scratch uav");
  auto cb=g.buffer(1,16,D3D11_BIND_CONSTANT_BUFFER,nullptr,false);U params[]={count,U(s.nodes.size()),U(s.triangles.size()),U(s.order.size())};
  g.c->UpdateSubresource(cb.Get(),0,nullptr,params,0,0);
  auto dis=g.query(D3D11_QUERY_TIMESTAMP_DISJOINT),start=g.query(D3D11_QUERY_TIMESTAMP),end=g.query(D3D11_QUERY_TIMESTAMP);
  struct Variant{U group,capacity,compact;ComPtr<ID3D11ComputeShader> shader;};
  std::vector<Variant> variants;
  auto variantName=[](U group,U capacity,U compact){return "g"+std::to_string(group)+"_c"+std::to_string(capacity)+"_r"+std::to_string(compact);};
  auto load=[&](U group,U capacity,U compact){auto name=variantName(group,capacity,compact);if(!profile.empty()&&name!=profile&&name!="g64_c128_r0")return;variants.push_back({group,capacity,compact,g.compile(shaderRoot/(name+".hlsl"))});};
  {std::ofstream stats("DXBC_020_REFLECTION.csv");stats<<"variant,bytes,instructions,temp_registers,temp_arrays,static_flow,dynamic_flow,texture_load,float_instructions,int_instructions,uint_instructions\n";}
  load(64,128,0);
  for(U cap:{8u,36u,37u,38u,39u,40u})load(64,cap,0);
  for(U cap:{16u,32u,40u,64u,128u})load(64,cap,4);
  for(U group:{16u,32u,64u})load(group,0,5);
  for(U cap:{32u,128u})load(64,cap,6);
  auto repairShader=g.compile(shaderRoot/"repair.hlsl");
  std::ofstream csv("ZE2_STACKLESS_020.csv");if(!csv)throw std::runtime_error("CSV");
  csv<<"pattern,group,capacity,mode,stack_bytes,rays,repeat,raw_gpu_ms,repair_gpu_ms,overflow,identical,warp\n";
  U stressOverflows=0;
  std::mt19937 rng(16025);
  for(int pattern=0;pattern<6;++pattern){
   const U active=pattern==3?259u:count;
   auto nodes=s.nodes;
   // Expand all bounds to the original root: valid conservative but strongly
   // overlapping BVH, forces pending siblings and short-stack overflow.
   if(pattern==3)for(auto& node:nodes)for(int a=0;a<3;++a){node.lo[a]=s.nodes[0].lo[a];node.hi[a]=s.nodes[0].hi[a];}
   g.c->UpdateSubresource(nb.Get(),0,nullptr,nodes.data(),0,0);
   params[0]=active;g.c->UpdateSubresource(cb.Get(),0,nullptr,params,0,0);
   std::vector<Ray> rays(count);
   for(U i=0;i<count;++i){
    U cell=pattern==0?(i%1024u):(rng()%1024u);
    float x=float(cell%32u)-15.875f,y=float(cell/32u)-15.875f;
    if(pattern==2&&i%3==0)x+=64.f;
    rays[i]={{x,y,0},.001f,{0,0,1},0xffffffffu};
    if(pattern==4)rays[i]={{x-.085f,y-.1275f,0},.001f,{.01f,.015f,1},0xffffffffu};
    if(pattern==5)rays[i]={{x,y,20},.001f,{0,0,-1},i%7==0?cell:0xffffffffu};
   }
   g.c->UpdateSubresource(rb.Get(),0,nullptr,rays.data(),0,0);
   std::vector<Hit> reference(active),actual(active);
   auto dispatch=[&](const Variant& v,bool timed,bool repair){
    ID3D11ShaderResourceView* sr[]={nv.Get(),ov.Get(),tv.Get(),rv.Get()};
    ID3D11UnorderedAccessView* ua=hv.Get();ID3D11Buffer* cc=cb.Get();
    g.c->CSSetShader(v.shader.Get(),nullptr,0);g.c->CSSetShaderResources(0,4,sr);
    ID3D11UnorderedAccessView* views[2]={ua,v.compact==6?scratchView.Get():nullptr};
    g.c->CSSetUnorderedAccessViews(0,2,views,nullptr);g.c->CSSetConstantBuffers(0,1,&cc);
    if(timed){g.c->Begin(dis.Get());g.c->End(start.Get());}
    g.c->Dispatch((active+v.group-1)/v.group,1,1);
    if(repair){
     // Unbind/rebind the same UAV before the dependent dispatch. Repair
     // only status=2 rays with the full reference shader, preserving math.
     ID3D11UnorderedAccessView* none=nullptr;
     ID3D11UnorderedAccessView* clear[2]={none,none};
     g.c->CSSetUnorderedAccessViews(0,2,clear,nullptr);
     g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);
     g.c->CSSetShader(repairShader.Get(),nullptr,0);
     g.c->Dispatch((active+63)/64,1,1);
    }
    if(timed){g.c->End(end.Get());g.c->End(dis.Get());}
    ID3D11ShaderResourceView* zero[4]{};ID3D11UnorderedAccessView* clear[2]{};
    g.c->CSSetShaderResources(0,4,zero);g.c->CSSetUnorderedAccessViews(0,2,clear,nullptr);
    double ms=-1;
    if(timed){D3D11_QUERY_DATA_TIMESTAMP_DISJOINT di{};UINT64 a=0,b=0;g.get(dis.Get(),di);g.get(start.Get(),a);g.get(end.Get(),b);if(!di.Disjoint&&di.Frequency&&b>=a)ms=1000.*double(b-a)/double(di.Frequency);}
    g.c->CopyResource(read.Get(),hb.Get());D3D11_MAPPED_SUBRESOURCE m{};ck(g.c->Map(read.Get(),0,D3D11_MAP_READ,0,&m),"map");
    std::memcpy(actual.data(),m.pData,active*sizeof(Hit));g.c->Unmap(read.Get(),0);return ms;
   };
   dispatch(variants[0],false,false);reference=actual;
   for(U i=0;i<active;++i){
    if(reference[i][1]>1u)throw std::runtime_error("reference trace failed");
    if(pattern<4){const bool hit=pattern!=2||i%3!=0;if(reference[i][1]!=(hit?1u:0u))throw std::runtime_error("reference expected hit/miss mismatch");}
   }
   auto checkRaw=[&](){U n=0;for(U i=0;i<active;++i){if(actual[i][1]==2u)++n;else if(actual[i]!=reference[i])throw std::runtime_error("non-overflow parity mismatch");}return n;};
   for(auto& v:variants){dispatch(v,false,false);checkRaw();dispatch(v,false,true);if(actual!=reference)throw std::runtime_error("warmup repair mismatch");}
   if(!profile.empty()){
    auto it=std::find_if(variants.begin(),variants.end(),[&](const Variant& v){return variantName(v.group,v.capacity,v.compact)==profile;});
    if(it==variants.end())throw std::runtime_error("Unknown profile variant");
    dispatch(*it,false,false);if(checkRaw())throw std::runtime_error("Profile requires zero overflow");
    std::cout<<"PROFILE_BEGIN "<<profile<<" (coherent, 8195 rays/dispatch)"<<std::endl;
    ID3D11ShaderResourceView* sr[]={nv.Get(),ov.Get(),tv.Get(),rv.Get()};
    ID3D11UnorderedAccessView* views[2]={hv.Get(),it->compact==6?scratchView.Get():nullptr};
    ID3D11Buffer* cc=cb.Get();
    g.c->CSSetShader(it->shader.Get(),nullptr,0);g.c->CSSetShaderResources(0,4,sr);g.c->CSSetUnorderedAccessViews(0,2,views,nullptr);g.c->CSSetConstantBuffers(0,1,&cc);
    auto event=g.query(D3D11_QUERY_EVENT);auto until=std::chrono::steady_clock::now()+std::chrono::seconds(15);uint64_t total=0;
    do{
     for(int k=0;k<16;++k){g.c->Dispatch((active+it->group-1)/it->group,1,1);++total;}
     g.c->End(event.Get());BOOL done=FALSE;g.get(event.Get(),done);
     if(!done)throw std::runtime_error("event not complete");
    }while(std::chrono::steady_clock::now()<until);
    std::cout<<"PROFILE_END "<<profile<<" dispatches="<<total<<std::endl;return 0;
   }
   for(int rep=0;rep<repeats;++rep)for(size_t j=0;j<variants.size();++j){
    const auto& v=variants[rep%2?variants.size()-1-j:j];
    double ms=dispatch(v,true,false);U overflow=checkRaw();
    double repaired=dispatch(v,true,true);bool same=actual==reference;
    if(pattern==3)stressOverflows+=overflow;
    csv<<pattern<<','<<v.group<<','<<v.capacity<<','<<v.compact<<','<<v.capacity*8u<<','<<active<<','<<rep<<','<<ms<<','<<repaired<<','<<overflow<<','<<same<<','<<warp<<'\n';csv.flush();
    if(!same)throw std::runtime_error("bitwise repaired parity mismatch");
   }
   std::cout<<"pattern "<<pattern<<" PASS all variants, "<<active<<" rays\n";
  }
  if(!stressOverflows)throw std::runtime_error("stress did not exercise overflow recovery");
  std::cout<<"PASS 17 variants, "<<stressOverflows<<" stress overflows repaired; exact 32-byte hit records. GPU times are kernel only, not FPS.\n";
  return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}

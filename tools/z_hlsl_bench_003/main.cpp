#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../z_gpu_analyzer/gpu_detection.hpp"
#include <d3d11.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <numeric>
#include <random>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
using Microsoft::WRL::ComPtr;
namespace fs=std::filesystem;
using U=uint32_t;
using Clock=std::chrono::steady_clock;
void ck(HRESULT h,const char* s){if(FAILED(h))throw std::runtime_error(std::string(s)+" HRESULT="+std::to_string(U(h)));}
struct Config {fs::path out="results";U gpu=UINT32_MAX,triangles=2000000,group=64,reps=3,chunk=65536,texSide=2048,texLayers=16,pageShift=22,requested=2000000;bool warp=false,smoke=false;std::string campaign="all";};
struct Case{std::string name,family,form,body;U ops,bytes;bool integer=false,atomic=false;};
std::vector<Case> cases(){
 std::vector<Case> a;
 auto add=[&](std::string n,std::string f,std::string form,std::string body,U ops,U bytes=0,bool integer=false,bool atomic=false){a.push_back({n,f,form,body,ops,bytes,integer,atomic});};
 add("baseline_float","baseline","base","",0);
 add("baseline_uint","baseline","base","",0,0,true);
 add("baseline_geometry","baseline","geometry","",0);
 auto floating=[&](std::string name,std::string expr){
  auto subst=[&](std::string x,std::string k){std::string s=expr;size_t p=0;while((p=s.find("@X",p))!=std::string::npos){s.replace(p,2,x);p+=x.size();}p=0;while((p=s.find("@K",p))!=std::string::npos){s.replace(p,2,k);p+=k.size();}return s;};
  add(name+"_ind",name,"independent","x="+subst("x","k")+";",4);
  std::string serial;for(auto lane:{"x","y","z","w"})serial+="x.x="+subst("x.x",std::string("k.")+lane)+";";
  add(name+"_dep",name,"dependent",serial,4);
 };
 floating("fadd","@X+@K");
 floating("fmul","@X*@K");
 floating("mad","mad(@X,@K,0.013)");
 floating("fdiv","@X/@K");
 floating("rcp","rcp(@X)");
 floating("sqrt","sqrt(@X)");
 floating("rsqrt","rsqrt(@X)");
 floating("sin","sin(@X)");
 floating("cos","cos(@X)");
 floating("min","min(@X,@K)");
 floating("max","max(@X,@K)");
 floating("abs","abs(@X-@K)"); // sub + abs, not a pure abs instruction
 floating("frac","frac(@X+@K)"); // add + frac
 auto integer=[&](std::string name,std::string expr){
  auto subst=[&](std::string x,std::string k){std::string s=expr;size_t p=0;while((p=s.find("@X",p))!=std::string::npos){s.replace(p,2,x);p+=x.size();}p=0;while((p=s.find("@K",p))!=std::string::npos){s.replace(p,2,k);p+=k.size();}return s;};
  add(name+"_ind",name,"independent","u="+subst("u","v")+";",4,0,true);
  std::string serial;for(auto lane:{"x","y","z","w"})serial+="u.x="+subst("u.x",std::string("v.")+lane)+";";
  add(name+"_dep",name,"dependent",serial,4,0,true);
 };
 integer("iadd","@X+@K");
 integer("imul","@X*@K");
 integer("xor","@X^@K");
 integer("shift","@X<<(@K&7u)");
 integer("udiv","(@X|0x80000000u)/((@K&255u)+1u)");
 integer("urem","(@X|0x80000000u)%((@K&255u)+1u)");
 integer("or_mask","@X|0x80000000u");
 add("dot3","dot3","geometry","x=float4(dot(x.xyz,k.xyz),dot(x.yzw,k.yzw),dot(x.zwx,k.zwx),dot(x.wxy,k.wxy));",4);
 add("compare_select","compare_select","geometry","x=float4(x.x>k.x?x.x:k.y,x.y>k.y?x.y:k.z,x.z>k.z?x.z:k.w,x.w>k.w?x.w:k.x);",4);
 add("branch_uniform","branch","uniform","[branch] if(((i/GROUP)&1u)==0u){x=x+k;}else{x=x*k;}",4);
 add("branch_divergent","branch","divergent","[branch] if((i&1u)==0u){x=x+k;}else{x=x*k;}",4);
 const std::string address="uint p=(i*stride+j*addressStep)&domainMask;p=p>=total?p-total:p;";
 const std::string indexed=address+"float3 r=readPos(indexBuffer[p*3u]);x+=float4(r,r.x)*0.001;";
 add("address_seq","memory","address_only_sequential",address+"u.x+=p;",1,0,true);
 add("address_scatter","memory","address_only_scattered",address+"u.x+=p;",1,0,true);
 add("load_seq","memory","sequential",indexed,1,16);
 add("load_scatter","memory","scattered",indexed,1,16);
 add("load_direct","memory","direct_sequential",address+"float3 r=readPos(p*3u);x+=float4(r,r.x)*0.001;",1,12);
 add("load_attrs","memory","two_attribute_streams",address+"uint addr=indexBuffer[p*3u];float3 r=readA(addr);float3 s=readB(addr);x+=float4(r+s,r.x+s.x)*0.001;",1,28);
 const std::string texAddress="uint p=i+j*7919u;uint layer=((i>>12u)+j)&(layers-1u);uint2 q=uint2(p&(side-1u),(p>>sideShift)&(side-1u));";
 const std::string uv="float2 uv=(float2(q)+0.37)*invSide;";
 add("texture_load","texture","texel_load",texAddress+"x+=atlas.Load(int4(q,layer,0))*0.001;",1,4);
 add("texture_point","texture","point_sampler",texAddress+uv+"x+=atlas.SampleLevel(pointSampler,float3(uv,float(layer)),0)*0.001;",1,0);
 add("texture_linear","texture","linear_sampler",texAddress+uv+"x+=atlas.SampleLevel(linearSampler,float3(uv,float(layer)),0)*0.001;",1,0);
 add("slm_neighbor","shared","barrier","sharedData[lane]=asuint(x.x);GroupMemoryBarrierWithGroupSync();x.x+=asfloat(sharedData[(lane+1u)&(GROUP-1u)])*0.001;GroupMemoryBarrierWithGroupSync();",1);
 add("atomic_unique","atomic","unique","uint old;InterlockedAdd(atomics[i],1u,old);u.x+=old;",1,0,true,true);
 add("atomic_8","atomic","8_to_1","uint old;InterlockedAdd(atomics[i/8u],1u,old);u.x+=old;",1,0,true,true);
 add("atomic_64","atomic","64_to_1","uint old;InterlockedAdd(atomics[i/64u],1u,old);u.x+=old;",1,0,true,true);
 add("atomic_max_8","atomic_max","8_to_1","uint old;InterlockedMax(atomics[i/8u],u.x,old);u.x^=old;",1,0,true,true);
 add("atomic_add_unique_noreturn","atomic","unique_no_return","InterlockedAdd(atomics[i],1u);",1,0,true,true);
 add("atomic_add_8_noreturn","atomic","8_to_1_no_return","InterlockedAdd(atomics[i>>3u],1u);",1,0,true,true);
 add("atomic_max_8_noreturn","atomic_max","8_to_1_no_return","InterlockedMax(atomics[i>>3u],u.x);",1,0,true,true);
 add("projection","genesis","projection","float3 q=x.xyz;float z=max(q.z,0.08);float inv=1.0/z;x=float4(q.x*inv,q.y*inv,z,inv)+k*0.01;",1);
 add("edge_equation","genesis","edge","float2 a=x.xy,b=x.zw;float3 e=float3(a.y-b.y,b.x-a.x,a.x*b.y-a.y*b.x);x=float4(e,dot(e,float3(k.xy,1.0))) * 0.1+k;",1);
 add("scanline","genesis","span","float ex=x.x+0.001;float v=-(x.y*k.y+x.z)/ex;float guard=2.+0.00001*(abs(x.y*k.y)+abs(x.z))/abs(ex);x=float4(floor(v-guard),ceil(v+guard),x.z,x.w)*0.01+k;",1);
 add("scanline_rcp","genesis","span_reciprocal","float ex=x.x+0.001;precise float inv=rcp(ex);float v=-(x.y*k.y+x.z)*inv;float guard=2.+0.00001*(abs(x.y*k.y)+abs(x.z))*abs(inv);x=float4(floor(v-guard),ceil(v+guard),x.z,x.w)*0.01+k;",1);
 // The global profiles use one operation per triangle, not a repeated
 // artificial loop. Same projection/lookup/texture/atomic workload for the
 // coherent and scattered variants; only address policy changes at runtime.
 const std::string project="float2 pa=a.xy*rcp(max(a.z,0.08));float2 pb=b.xy*rcp(max(b.z,0.08));float2 pc=c.xy*rcp(max(c.z,0.08));float2 center=(pa+pb+pc)*(1.0/3.0);float area=abs((pb.x-pa.x)*(pc.y-pa.y)-(pb.y-pa.y)*(pc.x-pa.x));float depth=rcp(max(min(a.z,min(b.z,c.z)),0.08));";
 add("global_geometry","scale","geometry_only",project+"x=float4(center,area,depth);",1);
 const std::string global=project+address+"uint vi=indexBuffer[p*3u];float3 gp=readPos(vi);float3 ga=readA(vi);float3 gb=readB(vi);float2 uv=frac(center*0.25+ga.xy*0.1);uint layer=(i>>10u)&(layers-1u);float4 tex=atlas.SampleLevel(linearSampler,float3(uv,float(layer)),0);float2 coords=saturate(center*0.35)*float2(screenWidth-1u,screenHeight-1u);uint2 pixel=uint2(coords);uint pix=pixel.y*screenWidth+pixel.x;uint key=asuint(depth);InterlockedMax(atomics[pix],key);x=tex+float4((gp+ga+gb)*0.05,area+depth);";
 add("global_coherent","scale","projection_attributes_texture_visibility",global,1,0,false,true);
 add("global_scatter","scale","projection_attributes_texture_visibility_scatter",global,1,0,false,true);
 return a;
}
std::string category(const Case& k){
 if(k.family=="baseline")return "baseline";
 if(k.family=="scale")return "scale";
 if(k.family=="memory"||k.family=="texture")return "memory";
 if(k.atomic)return "atomic";
 if(k.family=="shared"||k.family=="branch")return "scheduling";
 if(k.family=="genesis")return "genesis";
 return "alu";
}
bool geometry(const Case& k){auto cat=category(k);return cat=="memory"||cat=="genesis"||cat=="scale"||k.name=="baseline_geometry";}
std::array<U,3> levels(const Case& k,bool smoke){
 (void)smoke; // use the actual iteration counts even in reduced-size smoke tests
 if(category(k)=="scale")return {0,1,1};
 return category(k)=="alu"||category(k)=="scheduling"?std::array<U,3>{0,32,256}:std::array<U,3>{0,8,32};
}
bool atomicOrder(const Case& k){return k.family!="scale"&&k.atomic&&k.name.find("noreturn")==std::string::npos&&k.name!="atomic_unique";}

static constexpr U Pages=6,Streams=3,Slots=Pages*Streams+2;
std::string pageSource(U shift){
 std::string src="#define PAGE_SHIFT "+std::to_string(shift)+"\n";
 const char* names[]={"pageP","pageA","pageB"};const char* funcs[]={"readPos","readA","readB"};
 for(U st=0;st<Streams;++st){
  for(U pg=0;pg<Pages;++pg)src+="ByteAddressBuffer "+std::string(names[st])+std::to_string(pg)+":register(t"+std::to_string(st*Pages+pg)+");\n";
  src+="float3 "+std::string(funcs[st])+"(uint vid){uint pg=vid>>PAGE_SHIFT;uint off=(vid&((1u<<PAGE_SHIFT)-1u))*12u;\n";
  for(U pg=0;pg<Pages-1;++pg)src+="[branch] if(pg=="+std::to_string(pg)+"u) return asfloat("+names[st]+std::to_string(pg)+".Load3(off));\n";
  src+="return asfloat("+std::string(names[st])+std::to_string(Pages-1)+".Load3(off));}\n";
 }
 return src;
}
const char* pre=R"HLSL(
Buffer<uint> indexBuffer:register(t18);
Texture2DArray<float4> atlas:register(t19);
RWStructuredBuffer<uint4> output:register(u0);
RWBuffer<uint> atomics:register(u1);
SamplerState linearSampler:register(s0);
SamplerState pointSampler:register(s1);
cbuffer Params:register(b0){uint total;uint base;uint count;uint iters;uint side;uint layers;uint screenWidth;uint domainMask;uint stride;uint addressStep;uint sideShift;float invSide;uint screenHeight;uint pad1;uint pad2;uint pad3;};
groupshared uint sharedData[GROUP];
[numthreads(GROUP,1,1)]
void main(uint3 tid:SV_DispatchThreadID,uint lane:SV_GroupIndex){
 uint raw=base+tid.x;uint i=min(raw,total-1u);
 )HLSL";
const char* geomPre=R"HLSL(
 uint j0=i*3u;
 float3 a=readPos(indexBuffer[j0]);
 float3 b=readPos(indexBuffer[j0+1u]);
 float3 c=readPos(indexBuffer[j0+2u]);
 precise float4 x=float4(a.x+b.y+c.z,a.y+b.z+c.x,a.z+b.x+c.y,a.x+b.x+c.x)*0.2+0.15;
 precise float4 k=float4(a.z,b.x,c.y,b.z)*0.08+0.94;
 uint4 u=asuint(x),v=asuint(k)|1u;
)HLSL";
const char* aluPre=R"HLSL(
 uint h=i*1664525u+1013904223u;
 float q=readPos(i*3u).x;
 precise float4 x=float4(q,0.2+float(h&255u)*0.002,0.3+float((h>>8u)&255u)*0.002,0.4+float((h>>16u)&255u)*0.002);
 precise float4 k=0.985+float4((h>>2u)&31u,(h>>7u)&31u,(h>>12u)&31u,(h>>17u)&31u)*0.0009;
 uint4 u=asuint(x),v=asuint(k)|1u;
)HLSL";
struct Trial{double gpu=0,wall=0,clear=0;uint64_t hash=0;U valid=0;};
struct Gpu {
 ComPtr<ID3D11Device>d;ComPtr<ID3D11DeviceContext>ctx;
 std::array<ComPtr<ID3D11Buffer>,Pages*Streams> pageBuffers;
 std::array<ComPtr<ID3D11ShaderResourceView>,Pages*Streams> pageViews;
 ComPtr<ID3D11Buffer>index,out,atom,cb,stage;
 ComPtr<ID3D11ShaderResourceView>is,ts;
 ComPtr<IDXGIAdapter3> adapter3;
 U pageCount=0;
 ComPtr<ID3D11UnorderedAccessView>ou,au;
 ComPtr<ID3D11SamplerState>sampler,pointSampler;
 static constexpr U Batch=8;
 std::array<ComPtr<ID3D11Query>,Batch> qb,qe;ComPtr<ID3D11Query>qd;
 Config c;
 std::string model,driver;U vendor=0,device=0;uint64_t bytes=0;
 uint32_t rng=0x9e3779b9u;
 U rnd(){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
 float val(){return 0.25f+float(rnd()&65535u)/65536.f;}
 Gpu(Config cfg):c(cfg){
  ComPtr<IDXGIAdapter> adapter;
  if(!c.warp){
   auto list=zgpu::detectGpus();const auto& g=zgpu::chooseGpu(list,c.gpu);
   ComPtr<IDXGIFactory1> f;ck(CreateDXGIFactory1(IID_PPV_ARGS(&f)),"factory");
   ComPtr<IDXGIAdapter1>a;ck(f->EnumAdapters1(g.index,&a),"adapter");ck(a.As(&adapter),"adapter cast");a.As(&adapter3);
   DXGI_ADAPTER_DESC1 desc{};ck(a->GetDesc1(&desc),"adapter desc");
   if(!zgpu::sameLuid(desc.AdapterLuid,g.luid)||desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)throw std::runtime_error("Adapter identity mismatch");
   model=zgpu::utf8(g.name);vendor=g.vendorId;device=g.deviceId;
   LARGE_INTEGER ver{};if(SUCCEEDED(a->CheckInterfaceSupport(__uuidof(IDXGIDevice),&ver)))driver=std::to_string(uint64_t(ver.QuadPart));
  }else model="Microsoft WARP software";
  D3D_FEATURE_LEVEL want=D3D_FEATURE_LEVEL_11_0,actual{};
  ck(D3D11CreateDevice(adapter.Get(),c.warp?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_UNKNOWN,nullptr,0,&want,1,D3D11_SDK_VERSION,&d,&actual,&ctx),"device");
  resources();
 }
 void memory(const char* stageName){
  std::ofstream outFile(c.out/"memory.csv",std::ios::app);
  if(std::string(stageName)=="allocated")outFile<<"stage,segment,available,budget_bytes,current_usage_bytes,available_for_reservation_bytes,current_reservation_bytes\n";
  for(auto seg:{DXGI_MEMORY_SEGMENT_GROUP_LOCAL,DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL}){
   DXGI_QUERY_VIDEO_MEMORY_INFO info{};bool ok=adapter3&&SUCCEEDED(adapter3->QueryVideoMemoryInfo(0,seg,&info));
   outFile<<stageName<<','<<(seg==DXGI_MEMORY_SEGMENT_GROUP_LOCAL?"local":"nonlocal")<<','<<ok<<',';
   if(ok)outFile<<info.Budget<<','<<info.CurrentUsage<<','<<info.AvailableForReservation<<','<<info.CurrentReservation;
   else outFile<<",,,";
   outFile<<'\n';
  }
 }
 void buffer(U n,U bind,U misc,U stride,const void* initial,ComPtr<ID3D11Buffer>&b){
  D3D11_BUFFER_DESC desc{};desc.ByteWidth=n;desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=bind;desc.MiscFlags=misc;desc.StructureByteStride=stride;
  D3D11_SUBRESOURCE_DATA data{};data.pSysMem=initial;ck(d->CreateBuffer(&desc,initial?&data:nullptr,&b),"buffer");bytes+=n;
 }
 void resources(){
  const U n=c.triangles;
  // Every page is allocated concurrently. Global address selects a page
  // with shifts/masks, so random reads may cross all allocated pages.
  const U nv=n*3u, maxVertices=1u<<c.pageShift;
  pageCount=(nv+maxVertices-1u)/maxVertices;
  if(pageCount>Pages)throw std::runtime_error("Too many geometry pages");
  D3D11_SHADER_RESOURCE_VIEW_DESC s{};
  for(U st=0;st<Streams;++st){
   rng=0x9e3779b9u+st*0x1234567u; // same prefix for every triangle count
   for(U pg=0;pg<pageCount;++pg){
    U count=(std::min)(maxVertices,nv-pg*maxVertices);U slot=st*Pages+pg;
    std::vector<float> data(size_t(count)*3u);for(auto& x:data)x=val();
    buffer(count*12u,D3D11_BIND_SHADER_RESOURCE,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0,data.data(),pageBuffers[slot]);
    s={};s.Format=DXGI_FORMAT_R32_TYPELESS;s.ViewDimension=D3D11_SRV_DIMENSION_BUFFEREX;s.BufferEx.NumElements=count*3u;s.BufferEx.Flags=D3D11_BUFFEREX_SRV_FLAG_RAW;
    ck(d->CreateShaderResourceView(pageBuffers[slot].Get(),&s,&pageViews[slot]),"geometry page SRV");
   }
  }
  {std::vector<U> data(size_t(n)*3u);for(U i=0;i<n*3u;++i)data[i]=i;
   buffer(n*12u,D3D11_BIND_SHADER_RESOURCE,0,0,data.data(),index);}
  s={};s.Format=DXGI_FORMAT_R32_UINT;s.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;s.Buffer.NumElements=n*3u;
  ck(d->CreateShaderResourceView(index.Get(),&s,&is),"index SRV");
  buffer(n*16u,D3D11_BIND_UNORDERED_ACCESS,D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,16,nullptr,out);
  ck(d->CreateUnorderedAccessView(out.Get(),nullptr,&ou),"output UAV");
  buffer(n*4u,D3D11_BIND_UNORDERED_ACCESS,0,0,nullptr,atom);
  D3D11_UNORDERED_ACCESS_VIEW_DESC u{};u.Format=DXGI_FORMAT_R32_UINT;u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;u.Buffer.NumElements=n;
  ck(d->CreateUnorderedAccessView(atom.Get(),&u,&au),"atomic UAV");
  buffer(64,D3D11_BIND_CONSTANT_BUFFER,0,0,nullptr,cb);
  D3D11_TEXTURE2D_DESC t{};t.Width=t.Height=c.texSide;t.MipLevels=1;t.ArraySize=c.texLayers;t.Format=DXGI_FORMAT_R8G8B8A8_UNORM;t.SampleDesc.Count=1;t.Usage=D3D11_USAGE_DEFAULT;t.BindFlags=D3D11_BIND_SHADER_RESOURCE;
  ComPtr<ID3D11Texture2D> tex;ck(d->CreateTexture2D(&t,nullptr,&tex),"texture array");bytes+=uint64_t(c.texSide)*c.texSide*c.texLayers*4;
  {rng=0x44332211u;std::vector<U> pixels(size_t(c.texSide)*c.texSide);for(U layer=0;layer<c.texLayers;++layer){for(auto& v:pixels)v=rnd();ctx->UpdateSubresource(tex.Get(),layer,nullptr,pixels.data(),c.texSide*4,0);}}
  ck(d->CreateShaderResourceView(tex.Get(),nullptr,&ts),"atlas SRV");
  D3D11_SAMPLER_DESC sm{};sm.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;sm.AddressU=sm.AddressV=sm.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;sm.MaxAnisotropy=1;sm.ComparisonFunc=D3D11_COMPARISON_NEVER;sm.MaxLOD=D3D11_FLOAT32_MAX;ck(d->CreateSamplerState(&sm,&sampler),"sampler");sm.Filter=D3D11_FILTER_MIN_MAG_MIP_POINT;ck(d->CreateSamplerState(&sm,&pointSampler),"point sampler");
  D3D11_BUFFER_DESC st{};st.ByteWidth=4096;st.Usage=D3D11_USAGE_STAGING;st.CPUAccessFlags=D3D11_CPU_ACCESS_READ;ck(d->CreateBuffer(&st,nullptr,&stage),"readback staging");
  D3D11_QUERY_DESC q{D3D11_QUERY_TIMESTAMP,0};for(U i=0;i<Batch;++i){ck(d->CreateQuery(&q,&qb[i]),"timestamp begin");ck(d->CreateQuery(&q,&qe[i]),"timestamp end");}q.Query=D3D11_QUERY_TIMESTAMP_DISJOINT;ck(d->CreateQuery(&q,&qd),"disjoint");
 }
 ComPtr<ID3D11ComputeShader> compile(const Case& k){
  std::string source="#define GROUP "+std::to_string(c.group)+"\n"+pageSource(c.pageShift)+pre;
  if(k.family!="shared")source+="if(tid.x>=count) return;\n";
  source+=geometry(k)?geomPre:aluPre;
  // Dot recurrence otherwise grows ~3^256 and overflows. Keep the weights
  // near a sum of one, without inserting arithmetic inside the timed loop.
  if(k.name=="dot3")source+="k*=0.3333333333;\n";
  if(category(k)=="scale")source+="{uint j=0u;"+k.body+"}\n";
  else if(k.ops)source+="[loop] for(uint j=0;j<iters;++j){"+k.body+"}\n";
  source+=k.integer?"if(tid.x<count)output[raw]=u^v;}\n":"if(tid.x<count)output[raw]=asuint(x+k);}\n";
  std::ofstream(c.out/"dxbc"/(k.name+".hlsl"))<<source;
  ComPtr<ID3DBlob> code,diag;
  HRESULT hr=D3DCompile(source.data(),source.size(),k.name.c_str(),nullptr,nullptr,"main","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_IEEE_STRICTNESS,0,&code,&diag);
  if(diag)std::ofstream(c.out/"dxbc"/(k.name+".log")).write((const char*)diag->GetBufferPointer(),diag->GetBufferSize());
  if(FAILED(hr)){if(diag)std::cerr.write((const char*)diag->GetBufferPointer(),diag->GetBufferSize());throw std::runtime_error("HLSL compile failed: "+k.name);}
  std::ofstream(c.out/"dxbc"/(k.name+".dxbc"),std::ios::binary).write((const char*)code->GetBufferPointer(),code->GetBufferSize());
  ComPtr<ID3DBlob> dis;ck(D3DDisassemble(code->GetBufferPointer(),code->GetBufferSize(),0,nullptr,&dis),"disassemble");
  std::ofstream(c.out/"dxbc"/(k.name+".asm")).write((const char*)dis->GetBufferPointer(),dis->GetBufferSize());
  ComPtr<ID3D11ComputeShader> sh;ck(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&sh),"shader");return sh;
 }
 template<class T> void wait(ID3D11Query*q,T&data){
  auto end=Clock::now()+std::chrono::seconds(30);
  for(;;){HRESULT h=ctx->GetData(q,&data,sizeof(data),0);if(h==S_OK)return;ck(h,"query");
   if(Clock::now()>=end)throw std::runtime_error("GPU query timeout");std::this_thread::sleep_for(std::chrono::milliseconds(1));}
 }
 Trial run(const Case& k,ID3D11ComputeShader* sh,U iters){
  Trial r;auto wall=Clock::now();
  ID3D11ShaderResourceView* sr[Slots]{};
  for(U st=0;st<Streams;++st)for(U pg=0;pg<Pages;++pg)sr[st*Pages+pg]=pageViews[st*Pages+(pg<pageCount?pg:0)].Get();
  sr[18]=is.Get();sr[19]=ts.Get();
  ID3D11UnorderedAccessView* ua[]={ou.Get(),au.Get()};auto b=cb.Get();ID3D11SamplerState* sm[]={sampler.Get(),pointSampler.Get()};
  ctx->CSSetShader(sh,nullptr,0);ctx->CSSetShaderResources(0,Slots,sr);ctx->CSSetUnorderedAccessViews(0,2,ua,nullptr);ctx->CSSetConstantBuffers(0,1,&b);ctx->CSSetSamplers(0,2,sm);
  if(k.atomic){
   U zero[4]{};
   bool timed=category(k)=="scale";
   if(timed){ctx->Begin(qd.Get());ctx->End(qb[0].Get());}
   ctx->ClearUnorderedAccessViewUint(au.Get(),zero);
   if(timed){
    ctx->End(qe[0].Get());ctx->End(qd.Get());ctx->Flush();
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT f{};UINT64 a=0,z=0;
    wait(qd.Get(),f);wait(qb[0].Get(),a);wait(qe[0].Get(),z);
    if(f.Disjoint||!f.Frequency||z<a)throw std::runtime_error("Invalid visibility clear timestamp");
    r.clear=1000.*double(z-a)/double(f.Frequency);
   }
  }
  // Submit up to 8 bounded dispatches before waiting. Per-dispatch timestamps
  // exclude CPU wait time and constant-buffer updates outside the query pair.
  U domain=1;while(domain<c.triangles)domain<<=1;
  U shift=0;while((1u<<shift)<c.texSide)++shift;
  bool scatter=k.name.find("scatter")!=std::string::npos;
  float invSide=1.f/float(c.texSide);U invBits;std::memcpy(&invBits,&invSide,4);
  for(U first=0;first<c.triangles;first+=Batch*c.chunk){
   U used=0;ctx->Begin(qd.Get());
   for(U base=first;base<c.triangles&&used<Batch;base+=c.chunk,++used){
    U count=(std::min)(c.chunk,c.triangles-base);
    U p[]={c.triangles,base,count,iters,c.texSide,c.texLayers,c.smoke?32u:1366u,domain-1u,scatter?1664525u:1u,scatter?7919u:1u,shift,invBits,c.smoke?32u:768u,0,0,0};
    ctx->UpdateSubresource(cb.Get(),0,nullptr,p,0,0);
    ctx->End(qb[used].Get());ctx->Dispatch((count+c.group-1)/c.group,1,1);ctx->End(qe[used].Get());
   }
   ctx->End(qd.Get());ctx->Flush();
   D3D11_QUERY_DATA_TIMESTAMP_DISJOINT f{};wait(qd.Get(),f);
   for(U n=0;n<used;++n){UINT64 a=0,z=0;wait(qb[n].Get(),a);wait(qe[n].Get(),z);
    if(!f.Disjoint&&f.Frequency&&z>a){r.gpu+=1000.*double(z-a)/double(f.Frequency);++r.valid;}}
  }
  ID3D11UnorderedAccessView* nu[2]{};ID3D11ShaderResourceView* ns[Slots]{};
  ctx->CSSetUnorderedAccessViews(0,2,nu,nullptr);ctx->CSSetShaderResources(0,Slots,ns);ctx->CSSetShader(nullptr,nullptr,0);
  // Sparse deterministic readback, not in GPU time. Atomics with competing
  // writers may legitimately have a different per-thread return order.
  uint64_t hash=14695981039346656037ull;
  for(U offset:{0u,(c.triangles/2u)-128u,c.triangles-256u}){
   D3D11_BOX box{offset*16u,0,0,(offset+256u)*16u,1,1};
   ctx->CopySubresourceRegion(stage.Get(),0,0,0,0,out.Get(),0,&box);
   D3D11_MAPPED_SUBRESOURCE m{};ck(ctx->Map(stage.Get(),0,D3D11_MAP_READ,0,&m),"map");
   auto p=(const U*)m.pData;bool finite=true;for(U i=0;i<1024;++i){hash=(hash^p[i])*1099511628211ull;if(!k.integer){float x;std::memcpy(&x,p+i,4);finite=finite&&std::isfinite(x);}}
   ctx->Unmap(stage.Get(),0);if(!finite)throw std::runtime_error("Nonfinite sampled output: "+k.name);
  }
  if(k.atomic&&k.family=="atomic"){
   U share=k.name.find("unique")!=std::string::npos?1u:k.name.find("64")!=std::string::npos?64u:8u;
   D3D11_BOX box{0,0,0,1024,1,1};
   ctx->CopySubresourceRegion(stage.Get(),0,0,0,0,atom.Get(),0,&box);
   D3D11_MAPPED_SUBRESOURCE m{};ck(ctx->Map(stage.Get(),0,D3D11_MAP_READ,0,&m),"atomic map");
   auto p=(const U*)m.pData;bool ok=true;
   for(U j=0;j<256;++j){U start=j*share;U writers=start<c.triangles?(std::min)(share,c.triangles-start):0u;ok=ok&&p[j]==writers*iters;}
   ctx->Unmap(stage.Get(),0);if(!ok)throw std::runtime_error("Atomic counter mismatch: "+k.name);
  }
  if(k.atomic&&category(k)=="scale"){
   U pixels=c.smoke?1024u:1366u*768u;
   for(U start:{0u,pixels/2u-128u,pixels-256u}){
    D3D11_BOX box{start*4u,0,0,(start+256u)*4u,1,1};
    ctx->CopySubresourceRegion(stage.Get(),0,0,0,0,atom.Get(),0,&box);
    D3D11_MAPPED_SUBRESOURCE m{};ck(ctx->Map(stage.Get(),0,D3D11_MAP_READ,0,&m),"visibility map");
    auto p=(const U*)m.pData;for(U j=0;j<256;++j)hash=(hash^p[j])*1099511628211ull;
    ctx->Unmap(stage.Get(),0);
   }
  }
  r.hash=hash;r.wall=std::chrono::duration<double,std::milli>(Clock::now()-wall).count();return r;
 }
};
double median(std::vector<double> v){if(v.empty())return -1;std::sort(v.begin(),v.end());size_t i=v.size()/2;return v.size()%2?v[i]:(v[i-1]+v[i])/2;}
int main(int argc,char**argv){try{
 Config c;for(int i=1;i<argc;++i){std::string a=argv[i];auto arg=[&](){if(++i>=argc)throw std::runtime_error("missing option value");return std::string(argv[i]);};
  if(a=="--out")c.out=fs::u8path(arg());else if(a=="--gpu")c.gpu=U(std::stoul(arg()));else if(a=="--triangles")c.requested=U(std::stoul(arg()));else if(a=="--group")c.group=U(std::stoul(arg()));else if(a=="--reps")c.reps=U(std::stoul(arg()));else if(a=="--campaign")c.campaign=arg();else if(a=="--warp")c.warp=true;else if(a=="--smoke")c.smoke=true;else throw std::runtime_error("unknown option "+a);
 }
 if(c.group!=32&&c.group!=64&&c.group!=128&&c.group!=256)throw std::runtime_error("group must be 32/64/128/256");
 if(c.campaign!="all"&&c.campaign!="alu"&&c.campaign!="memory"&&c.campaign!="atomic"&&c.campaign!="scheduling"&&c.campaign!="genesis"&&c.campaign!="scale")throw std::runtime_error("unknown campaign");
 if(c.reps<2||c.reps>9)throw std::runtime_error("reps must be 2..9");
 if(c.warp&&!c.smoke)throw std::runtime_error("software WARP is for smoke only, not hardware cost table");
 if(c.requested<1500000u||c.requested>8000000u)throw std::runtime_error("triangles must be 1500000..8000000");
 c.triangles=c.requested;
 if(c.smoke){c.triangles=(c.requested+1023u)/1024u;c.pageShift=12;c.chunk=512;c.texSide=64;c.texLayers=2;c.reps=2;}
 fs::create_directories(c.out/"dxbc");Gpu gpu(c);gpu.memory("allocated");
 std::ofstream meta(c.out/"manifest.txt");meta<<"adapter="<<gpu.model<<"\nvendor="<<gpu.vendor<<"\ndevice="<<gpu.device<<"\ndriver_interface_version_raw="<<gpu.driver<<"\nsoftware="<<c.warp<<"\nsmoke="<<c.smoke<<"\nrequested_triangles="<<c.requested<<"\npage_shift="<<c.pageShift<<"\ngeometry_pages_per_stream="<<gpu.pageCount<<"\ntriangles="<<c.triangles<<"\nvertices="<<c.triangles*3u<<"\nresource_bytes="<<gpu.bytes<<"\ngroup="<<c.group<<"\nchunk="<<c.chunk<<"\nrepetitions="<<c.reps<<"\ncampaign="<<c.campaign<<"\nquery_batch="<<Gpu::Batch<<"\nalu_scheduling_iterations=0,32,256\nother_iterations=0,8,32\nsmoke_uses_full_iteration_counts=1\n";meta.close();
 std::ofstream raw(c.out/"trials.csv");raw<<"case,campaign,family,form,role,shader,iterations,rep,triangles,group,nominal_ops,extra_requested_load_bytes,gpu_ms,clear_gpu_ms,wall_ms,valid_chunks,expected_chunks,hash\n";raw<<std::setprecision(12);
 const auto all=cases();std::map<std::string,ComPtr<ID3D11ComputeShader>> shaders;
 std::vector<Case> tests;
 for(const auto& k:all)if(category(k)=="baseline"||(c.campaign=="all"&&category(k)!="scale")||category(k)==c.campaign){
  shaders[k.name]=gpu.compile(k);if(category(k)!="baseline")tests.push_back(k);
 }
 const U chunks=(c.triangles+c.chunk-1)/c.chunk;
 auto lookup=[&](const std::string& n)->const Case&{for(const auto& k:all)if(k.name==n)return k;throw std::runtime_error("missing reference");};
 auto checked=[&](const Case& k,U it){auto r=gpu.run(k,shaders.at(k.name).Get(),it);if(r.valid!=chunks)throw std::runtime_error("Invalid timestamp coverage: "+k.name);return r;};
 auto record=[&](const Case& k,const Case& actual,const char* role,U it,U rep,const Trial& r){
  raw<<k.name<<','<<category(k)<<','<<k.family<<','<<k.form<<','<<role<<','<<actual.name<<','<<it<<','<<rep<<','<<c.triangles<<','<<c.group<<','<<uint64_t(c.triangles)*it*actual.ops<<','<<uint64_t(c.triangles)*it*actual.bytes<<','<<r.gpu<<','<<r.clear<<','<<r.wall<<','<<r.valid<<','<<chunks<<','<<r.hash<<'\n';raw.flush();
 };
 if(c.campaign=="scale"){
  std::map<std::string,std::vector<Trial>> samples;
  const auto& ref=lookup("baseline_geometry");
  for(const auto& k:tests)checked(k,1);
  gpu.memory("warmed");
  for(U rep=0;rep<c.reps;++rep){
   auto order=tests;std::rotate(order.begin(),order.begin()+rep%order.size(),order.end());
   auto before=checked(ref,0);record(ref,ref,"control_before",0,rep,before);
   for(const auto& k:order){auto r=checked(k,1);record(k,k,"test",1,rep,r);samples[k.name].push_back(r);}
   auto after=checked(ref,0);record(ref,ref,"control_after",0,rep,after);
  }
  std::ofstream summary(c.out/"global.csv");summary<<"case,triangles,requested_triangles,group,resource_bytes,median_gpu_ms,median_clear_ms,median_compute_plus_clear_ms,min_total_ms,max_total_ms,mad_total_ms,ms_per_million_triangles,triangles_per_second,stable_sample_hash,quality\n";summary<<std::setprecision(12);
  for(const auto& k:tests){
   auto& ss=samples.at(k.name);std::vector<double> comp,clear,total,dev;bool stable=true;
   for(auto& r:ss){comp.push_back(r.gpu);clear.push_back(r.clear);total.push_back(r.gpu+r.clear);stable=stable&&r.hash==ss.front().hash;}
   double t=median(total);for(double v:total)dev.push_back(std::abs(v-t));double mad=median(dev);
   summary<<k.name<<','<<c.triangles<<','<<c.requested<<','<<c.group<<','<<gpu.bytes<<','<<median(comp)<<','<<median(clear)<<','<<t<<','<<*std::min_element(total.begin(),total.end())<<','<<*std::max_element(total.begin(),total.end())<<','<<mad<<','<<t*1e6/c.triangles<<','<<c.triangles*1000./t<<','<<(stable?"yes":"NO")<<','<<(c.smoke?"software_only":mad/t>0.15?"noisy":"measured")<<'\n';
   if(!stable)throw std::runtime_error("Unstable global output: "+k.name);
  }
  gpu.memory("measured");
  std::cout<<"Z HLSL 003 scale "<<c.requested<<" triangles; measured "<<c.triangles<<", "<<tests.size()<<" profiles, "<<c.reps<<" repeats"<<std::endl;
  return 0;
 }
 struct Sample{std::array<Trial,3> t;double drift;};
 std::map<std::string,std::vector<Sample>> samples;
 // All kernels warmed, then repeat the same reference on both sides of each 3-point sweep.
 for(const auto& k:all)if(shaders.count(k.name)){checked(k,levels(k,c.smoke)[1]);std::cout<<"Warm "<<k.name<<std::endl;}
 std::vector<std::string> campaigns={"alu","memory","atomic","scheduling","genesis"};
 for(U rep=0;rep<c.reps;++rep){
  auto order=campaigns;if(rep&1u)std::reverse(order.begin(),order.end());
  for(const auto& cat:order){
   std::vector<Case> suite;for(const auto& k:tests)if(category(k)==cat)suite.push_back(k);
   std::mt19937 rand(620u+rep*1709u+U(cat.size()));std::shuffle(suite.begin(),suite.end(),rand);
   for(const auto& k:suite){
    const auto& ref=lookup(geometry(k)?"baseline_geometry":k.integer?"baseline_uint":"baseline_float");
    const auto ls=levels(k,c.smoke);
    auto before=checked(ref,0);record(k,ref,"control_before",0,rep,before);
    Sample sample{};std::array<U,3> indices={0,1,2};
    std::rotate(indices.begin(),indices.begin()+rep%3,indices.end());if((rep/3)&1u)std::reverse(indices.begin(),indices.end());
    for(U q:indices){sample.t[q]=checked(k,ls[q]);record(k,k,"test",ls[q],rep,sample.t[q]);}
    auto after=checked(ref,0);record(k,ref,"control_after",0,rep,after);
    sample.drift=2.*std::abs(after.gpu-before.gpu)/(after.gpu+before.gpu);
    samples[k.name].push_back(sample);
    std::cout<<"G"<<c.group<<" "<<cat<<" "<<k.name<<" round "<<rep+1<<"/"<<c.reps<<std::endl;
   }
  }
 }
 std::ofstream table(c.out/"cost.csv");
 table<<"case,campaign,family,form,group,low_iters,high_iters,median_zero_ms,median_low_ms,median_high_ms,median_delta_high_low_ms,delta_mad_ms,min_delta_ms,max_delta_ms,median_control_drift_pct,nominal_units_per_iteration,effective_ns_per_nominal_unit,effective_gunits_per_s,quality,deterministic_sample_hash\n";table<<std::setprecision(10);
 U resolved=0;
 for(const auto& k:tests){
  const auto ls=levels(k,c.smoke);auto& ss=samples.at(k.name);
  std::vector<double> zero,lo,hi,delta,drift;bool stable=true;
  for(const auto& r:ss){
   zero.push_back(r.t[0].gpu);lo.push_back(r.t[1].gpu);hi.push_back(r.t[2].gpu);delta.push_back(r.t[2].gpu-r.t[1].gpu);drift.push_back(r.drift);
   for(U q=0;q<3;++q)stable=stable&&r.t[q].hash==ss.front().t[q].hash;
  }
  double d=median(delta),mlo=median(lo),mdrift=median(drift);std::vector<double> dev;for(double v:delta)dev.push_back(std::abs(v-d));
  double mad=median(dev),mind=*std::min_element(delta.begin(),delta.end()),maxd=*std::max_element(delta.begin(),delta.end());
  uint64_t units=uint64_t(c.triangles)*(ls[2]-ls[1])*k.ops;
  std::string quality=c.warp?"software_only":!stable&&!atomicOrder(k)?"unstable_output":mdrift>0.15?"reference_drift":mind<=0?"nonpositive_delta":d<=std::max({3.*mad,0.02*mlo,0.02})?"below_noise":"resolved";
  table<<k.name<<','<<category(k)<<','<<k.family<<','<<k.form<<','<<c.group<<','<<ls[1]<<','<<ls[2]<<','<<median(zero)<<','<<mlo<<','<<median(hi)<<','<<d<<','<<mad<<','<<mind<<','<<maxd<<','<<100.*mdrift<<','<<k.ops<<',';
  if(quality=="resolved"&&units){table<<d*1e6/double(units)<<','<<double(units)/(d*1e6);++resolved;}else table<<',';
  table<<','<<quality<<','<<(stable?"yes":atomicOrder(k)?"order_dependent":"NO")<<'\n';table.flush();
  if(!stable&&!atomicOrder(k))throw std::runtime_error("Nondeterministic output: "+k.name);
 }
 std::cout<<"Z HLSL BENCH 003 finished: "<<tests.size()<<" kernels, "<<tests.size()*c.reps*5<<" timed trials, "<<c.triangles<<" triangles, "<<gpu.bytes<<" resource bytes, "<<gpu.model<<", resolved="<<resolved<<std::endl;
 gpu.memory("measured");
 return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}}

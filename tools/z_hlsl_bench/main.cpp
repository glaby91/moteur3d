#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../z_gpu_analyzer/gpu_detection.hpp"
#include <d3d11.h>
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
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
using Microsoft::WRL::ComPtr;
namespace fs=std::filesystem;
using U=uint32_t;
using Clock=std::chrono::steady_clock;
void ck(HRESULT h,const char* s){if(FAILED(h))throw std::runtime_error(std::string(s)+" HRESULT="+std::to_string(U(h)));}
struct Config {fs::path out="results";U gpu=UINT32_MAX,triangles=2000000,group=64,reps=3,chunk=65536,texSide=2048,texLayers=16;bool warp=false,smoke=false;};
struct Case{std::string name,family,form,body;U ops,bytes;bool integer=false,atomic=false;};
std::vector<Case> cases(){
 std::vector<Case> a;
 auto add=[&](std::string n,std::string f,std::string form,std::string body,U ops,U bytes=0,bool integer=false,bool atomic=false){a.push_back({n,f,form,body,ops,bytes,integer,atomic});};
 add("baseline_float","baseline","base","",0);
 add("baseline_uint","baseline","base","",0,0,true);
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
 integer("udiv","@X/((@K&255u)+1u)");
 add("dot3","dot3","geometry","x=float4(dot(x.xyz,k.xyz),dot(x.yzw,k.yzw),dot(x.zwx,k.zwx),dot(x.wxy,k.wxy));",4);
 add("compare_select","compare_select","geometry","x=float4(x.x>k.x?x.x:k.y,x.y>k.y?x.y:k.z,x.z>k.z?x.z:k.w,x.w>k.w?x.w:k.x);",4);
 add("branch_uniform","branch","uniform","[branch] if(((i/GROUP)&1u)==0u){x=x+k;}else{x=x*k;}",4);
 add("branch_divergent","branch","divergent","[branch] if((i&1u)==0u){x=x+k;}else{x=x*k;}",4);
 add("load_seq","memory","sequential","uint p=(i+j)%total;float3 r=asfloat(vertices.Load3(indexBuffer[p*3u]*12u));x+=float4(r,r.x)*0.001;",1,16);
 add("load_scatter","memory","scattered","uint p=(i*1664525u+j*1013904223u)%total;float3 r=asfloat(vertices.Load3(indexBuffer[p*3u]*12u));x+=float4(r,r.x)*0.001;",1,16);
 add("load_attrs","memory","full_vertex","uint p=(i+j)%total;uint addr=indexBuffer[p*3u]*12u;float3 r=asfloat(attributesA.Load3(addr));float3 s=asfloat(attributesB.Load3(addr));x+=float4(r+s,r.x+s.x)*0.001;",1,28);
 add("texture_point","texture","point","uint p=i+j*7919u;uint layer=(i/4096u+j)%layers;uint2 q=uint2(p%side,(p/side)%side);x+=atlas.Load(int4(q,layer,0))*0.001;",1,4);
 add("texture_linear","texture","linear","uint p=i+j*7919u;uint layer=(i/4096u+j)%layers;float2 q=(float2(p%side,(p/side)%side)+0.37)/float(side);x+=atlas.SampleLevel(linearSampler,float3(q,float(layer)),0)*0.001;",1);
 add("slm_neighbor","shared","barrier","sharedData[lane]=asuint(x.x);GroupMemoryBarrierWithGroupSync();x.x+=asfloat(sharedData[(lane+1u)%GROUP])*0.001;GroupMemoryBarrierWithGroupSync();",1);
 add("atomic_unique","atomic","unique","uint old;InterlockedAdd(atomics[i],1u,old);u.x+=old;",1,0,true,true);
 add("atomic_8","atomic","8_to_1","uint old;InterlockedAdd(atomics[i/8u],1u,old);u.x+=old;",1,0,true,true);
 add("atomic_64","atomic","64_to_1","uint old;InterlockedAdd(atomics[i/64u],1u,old);u.x+=old;",1,0,true,true);
 add("atomic_max_8","atomic_max","8_to_1","uint old;InterlockedMax(atomics[i/8u],u.x,old);u.x^=old;",1,0,true,true);
 add("projection","genesis","projection","float3 q=x.xyz;float z=max(q.z,0.08);float inv=1.0/z;x=float4(q.x*inv,q.y*inv,z,inv)+k*0.01;",1);
 add("edge_equation","genesis","edge","float2 a=x.xy,b=x.zw;float3 e=float3(a.y-b.y,b.x-a.x,a.x*b.y-a.y*b.x);x=float4(e,dot(e,float3(k.xy,1.0))) * 0.1+k;",1);
 add("scanline","genesis","span","float ex=x.x+0.001;float v=-(x.y*k.y+x.z)/ex;float guard=2.+0.00001*(abs(x.y*k.y)+abs(x.z))/abs(ex);x=float4(floor(v-guard),ceil(v+guard),x.z,x.w)*0.01+k;",1);
 return a;
}
const char* pre=R"HLSL(
ByteAddressBuffer vertices:register(t0);
Buffer<uint> indexBuffer:register(t1);
Texture2DArray<float4> atlas:register(t2);
ByteAddressBuffer attributesA:register(t3);
ByteAddressBuffer attributesB:register(t4);
RWStructuredBuffer<uint4> output:register(u0);
RWBuffer<uint> atomics:register(u1);
SamplerState linearSampler:register(s0);
cbuffer Params:register(b0){uint total;uint base;uint count;uint iters;uint side;uint layers;uint seed;uint pad;};
groupshared uint sharedData[GROUP];
[numthreads(GROUP,1,1)]
void main(uint3 tid:SV_DispatchThreadID,uint lane:SV_GroupIndex){
 uint raw=base+tid.x;uint i=min(raw,total-1u);
 uint j0=i*3u;
 float3 a=asfloat(vertices.Load3(indexBuffer[j0]*12u));
 float3 b=asfloat(vertices.Load3(indexBuffer[j0+1u]*12u));
 float3 c=asfloat(vertices.Load3(indexBuffer[j0+2u]*12u));
 precise float4 x=float4(a.x+b.y+c.z,a.y+b.z+c.x,a.z+b.x+c.y,a.x+b.x+c.x)*0.2+0.15;
 precise float4 k=float4(a.z,b.x,c.y,b.z)*0.08+0.94;
 uint4 u=asuint(x),v=asuint(k)|1u;
)HLSL";
struct Trial{double gpu=0,wall=0;uint64_t hash=0;U valid=0;};
struct Row{Case c;U iterations,rep;Trial t;};
struct Gpu {
 ComPtr<ID3D11Device>d;ComPtr<ID3D11DeviceContext>ctx;
 ComPtr<ID3D11Buffer>vertex,attrA,attrB,index,out,atom,cb,stage;
 ComPtr<ID3D11ShaderResourceView>vs,as,bs,is,ts;
 ComPtr<ID3D11UnorderedAccessView>ou,au;
 ComPtr<ID3D11SamplerState>sampler;
 ComPtr<ID3D11Query>qb,qe,qd;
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
   ComPtr<IDXGIAdapter1>a;ck(f->EnumAdapters1(g.index,&a),"adapter");ck(a.As(&adapter),"adapter cast");
   DXGI_ADAPTER_DESC1 desc{};ck(a->GetDesc1(&desc),"adapter desc");
   if(!zgpu::sameLuid(desc.AdapterLuid,g.luid)||desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)throw std::runtime_error("Adapter identity mismatch");
   model=zgpu::utf8(g.name);vendor=g.vendorId;device=g.deviceId;
   LARGE_INTEGER ver{};if(SUCCEEDED(a->CheckInterfaceSupport(__uuidof(IDXGIDevice),&ver)))driver=std::to_string(uint64_t(ver.QuadPart));
  }else model="Microsoft WARP software";
  D3D_FEATURE_LEVEL want=D3D_FEATURE_LEVEL_11_0,actual{};
  ck(D3D11CreateDevice(adapter.Get(),c.warp?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_UNKNOWN,nullptr,0,&want,1,D3D11_SDK_VERSION,&d,&actual,&ctx),"device");
  resources();
 }
 void buffer(U n,U bind,U misc,U stride,const void* initial,ComPtr<ID3D11Buffer>&b){
  D3D11_BUFFER_DESC desc{};desc.ByteWidth=n;desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=bind;desc.MiscFlags=misc;desc.StructureByteStride=stride;
  D3D11_SUBRESOURCE_DATA data{};data.pSysMem=initial;ck(d->CreateBuffer(&desc,initial?&data:nullptr,&b),"buffer");bytes+=n;
 }
 void resources(){
  const U n=c.triangles;
  // Separate 72 MB streams avoid a 216 MB single-buffer allocation on
  // integrated GPUs with low per-resource limits. Total geometry is unchanged.
  D3D11_SHADER_RESOURCE_VIEW_DESC s{};s.Format=DXGI_FORMAT_R32_TYPELESS;s.ViewDimension=D3D11_SRV_DIMENSION_BUFFEREX;s.BufferEx.NumElements=n*9u;s.BufferEx.Flags=D3D11_BUFFEREX_SRV_FLAG_RAW;
  {std::vector<float> data(size_t(n)*9u);
   auto stream=[&](ComPtr<ID3D11Buffer>& b,ComPtr<ID3D11ShaderResourceView>& view){for(auto& x:data)x=val();buffer(n*36u,D3D11_BIND_SHADER_RESOURCE,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0,data.data(),b);ck(d->CreateShaderResourceView(b.Get(),&s,&view),"geometry raw SRV");};
   stream(vertex,vs);stream(attrA,as);stream(attrB,bs);}
  {std::vector<U> data(size_t(n)*3u);for(U i=0;i<n*3u;++i)data[i]=i;
   buffer(n*12u,D3D11_BIND_SHADER_RESOURCE,0,0,data.data(),index);}
  s={};s.Format=DXGI_FORMAT_R32_UINT;s.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;s.Buffer.NumElements=n*3u;
  ck(d->CreateShaderResourceView(index.Get(),&s,&is),"index SRV");
  buffer(n*16u,D3D11_BIND_UNORDERED_ACCESS,D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,16,nullptr,out);
  ck(d->CreateUnorderedAccessView(out.Get(),nullptr,&ou),"output UAV");
  buffer(n*4u,D3D11_BIND_UNORDERED_ACCESS,0,0,nullptr,atom);
  D3D11_UNORDERED_ACCESS_VIEW_DESC u{};u.Format=DXGI_FORMAT_R32_UINT;u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;u.Buffer.NumElements=n;
  ck(d->CreateUnorderedAccessView(atom.Get(),&u,&au),"atomic UAV");
  buffer(32,D3D11_BIND_CONSTANT_BUFFER,0,0,nullptr,cb);
  D3D11_TEXTURE2D_DESC t{};t.Width=t.Height=c.texSide;t.MipLevels=1;t.ArraySize=c.texLayers;t.Format=DXGI_FORMAT_R8G8B8A8_UNORM;t.SampleDesc.Count=1;t.Usage=D3D11_USAGE_DEFAULT;t.BindFlags=D3D11_BIND_SHADER_RESOURCE;
  ComPtr<ID3D11Texture2D> tex;ck(d->CreateTexture2D(&t,nullptr,&tex),"texture array");bytes+=uint64_t(c.texSide)*c.texSide*c.texLayers*4;
  {std::vector<U> pixels(size_t(c.texSide)*c.texSide);for(U layer=0;layer<c.texLayers;++layer){for(auto& v:pixels)v=rnd();ctx->UpdateSubresource(tex.Get(),layer,nullptr,pixels.data(),c.texSide*4,0);}}
  ck(d->CreateShaderResourceView(tex.Get(),nullptr,&ts),"atlas SRV");
  D3D11_SAMPLER_DESC sm{};sm.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;sm.AddressU=sm.AddressV=sm.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;sm.MaxAnisotropy=1;sm.ComparisonFunc=D3D11_COMPARISON_NEVER;sm.MaxLOD=D3D11_FLOAT32_MAX;ck(d->CreateSamplerState(&sm,&sampler),"sampler");
  D3D11_BUFFER_DESC st{};st.ByteWidth=4096;st.Usage=D3D11_USAGE_STAGING;st.CPUAccessFlags=D3D11_CPU_ACCESS_READ;ck(d->CreateBuffer(&st,nullptr,&stage),"readback staging");
  D3D11_QUERY_DESC q{D3D11_QUERY_TIMESTAMP,0};ck(d->CreateQuery(&q,&qb),"timestamp begin");ck(d->CreateQuery(&q,&qe),"timestamp end");q.Query=D3D11_QUERY_TIMESTAMP_DISJOINT;ck(d->CreateQuery(&q,&qd),"disjoint");
 }
 ComPtr<ID3D11ComputeShader> compile(const Case& k){
  std::string source="#define GROUP "+std::to_string(c.group)+"\n"+pre;
  if(k.ops)source+="[loop] for(uint j=0;j<iters;++j){"+k.body+"}\n";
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
  ID3D11ShaderResourceView* sr[]={vs.Get(),is.Get(),ts.Get(),as.Get(),bs.Get()};
  ID3D11UnorderedAccessView* ua[]={ou.Get(),au.Get()};auto b=cb.Get();auto sm=sampler.Get();
  ctx->CSSetShader(sh,nullptr,0);ctx->CSSetShaderResources(0,5,sr);ctx->CSSetUnorderedAccessViews(0,2,ua,nullptr);ctx->CSSetConstantBuffers(0,1,&b);ctx->CSSetSamplers(0,1,&sm);
  if(k.atomic){U zero[4]{};ctx->ClearUnorderedAccessViewUint(au.Get(),zero);}
  // Queries cover each bounded dispatch, not host upload/wait between chunks.
  for(U base=0;base<c.triangles;base+=c.chunk){
   U count=(std::min)(c.chunk,c.triangles-base);U p[]={c.triangles,base,count,iters,c.texSide,c.texLayers,620,0};
   ctx->UpdateSubresource(cb.Get(),0,nullptr,p,0,0);
   ctx->Begin(qd.Get());ctx->End(qb.Get());
   ctx->Dispatch((count+c.group-1)/c.group,1,1);
   ctx->End(qe.Get());ctx->End(qd.Get());ctx->Flush();
   D3D11_QUERY_DATA_TIMESTAMP_DISJOINT f{};UINT64 a=0,z=0;
   wait(qd.Get(),f);wait(qb.Get(),a);wait(qe.Get(),z);
   if(!f.Disjoint&&f.Frequency&&z>a){r.gpu+=1000.*double(z-a)/double(f.Frequency);++r.valid;}
  }
  ID3D11UnorderedAccessView* nu[2]{};ID3D11ShaderResourceView* ns[5]{};
  ctx->CSSetUnorderedAccessViews(0,2,nu,nullptr);ctx->CSSetShaderResources(0,5,ns);ctx->CSSetShader(nullptr,nullptr,0);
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
  r.hash=hash;r.wall=std::chrono::duration<double,std::milli>(Clock::now()-wall).count();return r;
 }
};
double median(std::vector<double> v){if(v.empty())return -1;std::sort(v.begin(),v.end());size_t i=v.size()/2;return v.size()%2?v[i]:(v[i-1]+v[i])/2;}
int main(int argc,char**argv){try{
 Config c;for(int i=1;i<argc;++i){std::string a=argv[i];auto arg=[&](){if(++i>=argc)throw std::runtime_error("missing option value");return std::string(argv[i]);};
  if(a=="--out")c.out=fs::u8path(arg());else if(a=="--gpu")c.gpu=U(std::stoul(arg()));else if(a=="--group")c.group=U(std::stoul(arg()));else if(a=="--reps")c.reps=U(std::stoul(arg()));else if(a=="--warp")c.warp=true;else if(a=="--smoke")c.smoke=true;else throw std::runtime_error("unknown option "+a);
 }
 if(c.group!=64&&c.group!=128&&c.group!=256)throw std::runtime_error("group must be 64/128/256");
 if(c.reps<2||c.reps>9)throw std::runtime_error("reps must be 2..9");
 if(c.warp&&!c.smoke)throw std::runtime_error("software WARP is for smoke only, not hardware cost table");
 if(c.smoke){c.triangles=4096;c.chunk=1024;c.texSide=64;c.texLayers=2;c.reps=2;}
 fs::create_directories(c.out/"dxbc");Gpu gpu(c);
 std::ofstream meta(c.out/"manifest.txt");meta<<"adapter="<<gpu.model<<"\nvendor="<<gpu.vendor<<"\ndevice="<<gpu.device<<"\ndriver_interface_version_raw="<<gpu.driver<<"\nsoftware="<<c.warp<<"\nsmoke="<<c.smoke<<"\ntriangles="<<c.triangles<<"\nvertices="<<c.triangles*3u<<"\nresource_bytes="<<gpu.bytes<<"\ngroup="<<c.group<<"\nchunk="<<c.chunk<<"\nrepetitions="<<c.reps<<"\niterations=8,32\n";meta.close();
 std::ofstream raw(c.out/"trials.csv");raw<<"case,family,form,iterations,rep,triangles,group,nominal_ops,extra_requested_load_bytes,gpu_ms,wall_ms,valid_chunks,expected_chunks,hash\n";raw<<std::setprecision(12);
 const auto all=cases();std::map<std::string,ComPtr<ID3D11ComputeShader>> shaders;
 for(const auto& k:all)shaders[k.name]=gpu.compile(k);
 const U chunks=(c.triangles+c.chunk-1)/c.chunk;
 std::vector<Row> rows;
 // Warm every kernel once; reverse case order every other round to reduce drift.
 for(const auto& k:all){gpu.run(k,shaders[k.name].Get(),8);std::cout<<"Warm "<<k.name<<"\n";}
 for(U rep=0;rep<c.reps;++rep){
  for(size_t j=0;j<all.size();++j){const auto& k=all[rep%2?all.size()-1-j:j];
   for(U q=0;q<2;++q){U it=(q^(rep&1u))?32u:8u;auto r=gpu.run(k,shaders[k.name].Get(),it);
    raw<<k.name<<','<<k.family<<','<<k.form<<','<<it<<','<<rep<<','<<c.triangles<<','<<c.group<<','<<uint64_t(c.triangles)*it*k.ops<<','<<uint64_t(c.triangles)*it*k.bytes<<','<<r.gpu<<','<<r.wall<<','<<r.valid<<','<<chunks<<','<<r.hash<<'\n';raw.flush();
    if(r.valid!=chunks)throw std::runtime_error("Invalid timestamp coverage: "+k.name);
    rows.push_back({k,it,rep,r});}
   std::cout<<"Measured "<<k.name<<" round "<<rep+1<<"/"<<c.reps<<"\n";
  }
 }
 std::ofstream table(c.out/"cost.csv");table<<"case,family,form,median_8_ms,median_32_ms,delta_median_ms,min_32_ms,max_32_ms,nominal_units_per_iteration,delta_ns_per_nominal_unit,nominal_gunits_per_s,deterministic_sample_hash\n";table<<std::setprecision(10);
 for(const auto& k:all){
  std::vector<double> lo,hi,delta;bool stable=true;std::map<U,uint64_t> hashes;
  for(U rep=0;rep<c.reps;++rep){double a=-1,b=-1;for(auto& r:rows)if(r.c.name==k.name&&r.rep==rep){if(r.iterations==8)a=r.t.gpu;else b=r.t.gpu;auto it=hashes.find(r.iterations);if(it==hashes.end())hashes[r.iterations]=r.t.hash;else stable=stable&&it->second==r.t.hash;}if(a>=0&&b>=0){lo.push_back(a);hi.push_back(b);delta.push_back(b-a);}}
  double d=median(delta);uint64_t units=uint64_t(c.triangles)*24u*k.ops;
  table<<k.name<<','<<k.family<<','<<k.form<<','<<median(lo)<<','<<median(hi)<<','<<d<<','<<*std::min_element(hi.begin(),hi.end())<<','<<*std::max_element(hi.begin(),hi.end())<<','<<k.ops<<',';
  if(d>0&&units)table<<d*1e6/double(units)<<','<<double(units)/(d*1e6);else table<<',';
  table<<','<<(stable?"yes":k.atomic?"order_dependent":"NO")<<'\n';
  if(!stable&&!k.atomic)throw std::runtime_error("Nondeterministic output: "+k.name);
 }
 std::cout<<"Z HLSL BENCH 001 finished: "<<all.size()<<" kernels, "<<rows.size()<<" measured trials, "<<c.triangles<<" triangles, "<<gpu.bytes<<" resource bytes, "<<gpu.model<<"\n";
 return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}}

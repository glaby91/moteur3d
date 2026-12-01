#pragma once
#include "calibration_plan.hpp"
#include "gpu_detection.hpp"
#include <d3d11.h>
#include <mmsystem.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>
#include <stdexcept>
#include <string>
#include <cstdint>
#include <cstring>
namespace zgpu {
using Microsoft::WRL::ComPtr;
inline void checkHR(HRESULT hr,const char* op){if(FAILED(hr))throw std::runtime_error(std::string(op)+" HRESULT="+std::to_string(static_cast<uint32_t>(hr)));}
inline constexpr const char* workloadHlsl=R"HLSL(
cbuffer Params : register(b0) { uint seed; uint mode; uint pad0; uint pad1; }
StructuredBuffer<uint4> src : register(t0);
RWStructuredBuffer<uint4> dst : register(u0);
Texture2D<float4> tex : register(t1);
SamplerState samp : register(s0);
float4 alu(float4 x) {
 precise float4 a=x*.1+.2,b=x.yzwx*.13+.11,c=x.zwxy*.07+.31,d=x.wxyz*.09+.27;
 [loop] for(uint j=0;j<96;j++){
  a=mad(a,b,float4(.00013,.00017,.00019,.00023));
  b=mad(b,c,float4(.81,.82,.83,.84));
  c=mad(c,d,float4(.19,.18,.17,.16));
  d=mad(d,a,float4(.51,.52,.53,.54));
  a=frac(a); b=frac(b); c=frac(c); d=frac(d);
 }
 return a+b+c+d;
}
[numthreads(256,1,1)] void csAlu(uint3 id:SV_DispatchThreadID) {
 uint i=id.x; float x=float((i+seed)&65535u)/65536.;
 dst[i]=asuint(alu(float4(x,x*.73,x*.47,x*.19)));
}
[numthreads(256,1,1)] void csRead(uint3 id:SV_DispatchThreadID) {
 uint i=id.x; uint4 v=uint4(0,0,0,0);
 [unroll] for(uint k=0;k<8;k++) v+=src[(i*8u+k+seed*65536u)&2097151u];
 dst[i]=v;
}
[numthreads(256,1,1)] void csWrite(uint3 id:SV_DispatchThreadID) {
 uint i=id.x; dst[i]=uint4(i+seed,i^seed,i*1664525u+seed,~i);
}
float4 vsFull(uint i:SV_VertexID):SV_Position {
 return float4(i==2?3.:-1.,i==1?3.:-1.,0.5,1.);
}
float4 vsRaster(uint i:SV_VertexID):SV_Position {
 uint tri=i/3u,v=i%3u;
 float2 p=float2(tri&255u,tri>>8u)/128.-1.;
 p+=float2(v==2?1./128.:0.,v==1?1./128.:0.);
 return float4(p,0.5,1.);
}
float4 psAlu(float4 p:SV_Position):SV_Target {
 float x=frac((p.x+p.y*.37+float(seed))*.000977);
 return alu(float4(x,x*.73,x*.47,x*.19))*.24;
}
float4 psTex(float4 p:SV_Position):SV_Target {
 float2 uv=mode==0?frac(p.xy/64.)*(64./2048.):frac(p.xy/1024.+float2(seed*.019,seed*.031));
 float4 sum=0;
 [unroll] for(uint j=0;j<8;j++){
  float2 offset=mode==0?float2(j*3.,j*5.)/2048.:float2(j*.127,j*.071);
  sum+=tex.SampleLevel(samp,uv+offset,0);
 }
 return sum*.125;
}
float4 psRaster(float4 p:SV_Position):SV_Target {return float4(frac(p.x*.03125),.25,.5,1);}
)HLSL";
inline ComPtr<ID3DBlob> compileWorkload(const char* entry,const char* profile){
 ComPtr<ID3DBlob> code,err;auto hr=D3DCompile(workloadHlsl,std::strlen(workloadHlsl),"zgpu_calibration",nullptr,nullptr,entry,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&err);
 if(FAILED(hr)){std::string msg=err?std::string(static_cast<const char*>(err->GetBufferPointer()),err->GetBufferSize()):"no compiler diagnostic";throw std::runtime_error(std::string(entry)+": "+msg);}
 return code;
}
inline void checkWorkloadShaders(){
 for(auto e:{"csAlu","csRead","csWrite"})compileWorkload(e,"cs_5_0");
 for(auto e:{"vsFull","vsRaster"})compileWorkload(e,"vs_5_0");
 for(auto e:{"psAlu","psTex","psRaster"})compileWorkload(e,"ps_5_0");
}
class CalibrationWorkload {
 ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;
 ComPtr<ID3D11Buffer> input,output,params;
 ComPtr<ID3D11ShaderResourceView> inputView,textureView;
 ComPtr<ID3D11UnorderedAccessView> outputView;
 ComPtr<ID3D11RenderTargetView> target;
 ComPtr<ID3D11SamplerState> sampler;
 ComPtr<ID3D11RasterizerState> rasterState;
 ComPtr<ID3D11DepthStencilState> depthState;
 ComPtr<ID3D11ComputeShader> aluCS,readCS,writeCS;
 ComPtr<ID3D11VertexShader> fullVS,rasterVS;
 ComPtr<ID3D11PixelShader> aluPS,texturePS,rasterPS;
 ComPtr<ID3D11Query> fence;
 std::atomic<bool> stopFlag{false},failedFlag{false};
 std::atomic<uint64_t> batches{0},commands{0};
 ComPtr<ID3D11Query> gpuBegin,gpuEnd,gpuDisjoint;
 uint64_t gpuTicks=0;double gpuMeasuredMs=0;bool gpuTimingValid=false,timingSupported=false;
 bool timerRaised=false;
 std::thread worker;uint32_t seed=1;bool smoke=false;
 static constexpr uint32_t elements=2097152u;
 void cs(ComPtr<ID3D11ComputeShader>& shader,const char* name){
  auto b=compileWorkload(name,"cs_5_0");checkHR(dev->CreateComputeShader(b->GetBufferPointer(),b->GetBufferSize(),nullptr,&shader),name);
 }
 void vs(ComPtr<ID3D11VertexShader>& shader,const char* name){
  auto b=compileWorkload(name,"vs_5_0");checkHR(dev->CreateVertexShader(b->GetBufferPointer(),b->GetBufferSize(),nullptr,&shader),name);
 }
 void ps(ComPtr<ID3D11PixelShader>& shader,const char* name){
  auto b=compileWorkload(name,"ps_5_0");checkHR(dev->CreatePixelShader(b->GetBufferPointer(),b->GetBufferSize(),nullptr,&shader),name);
 }
 void resources(){
  D3D11_BUFFER_DESC b{};b.ByteWidth=elements*16u;b.Usage=D3D11_USAGE_DEFAULT;b.BindFlags=D3D11_BIND_SHADER_RESOURCE;b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;b.StructureByteStride=16;
  std::vector<uint32_t> data(size_t(elements)*4);
  uint32_t x=620;for(auto& v:data){x^=x<<13;x^=x>>17;x^=x<<5;v=x;}
  D3D11_SUBRESOURCE_DATA init{};init.pSysMem=data.data();
  checkHR(dev->CreateBuffer(&b,&init,&input),"read buffer");
  checkHR(dev->CreateShaderResourceView(input.Get(),nullptr,&inputView),"read SRV");
  b.BindFlags=D3D11_BIND_UNORDERED_ACCESS;checkHR(dev->CreateBuffer(&b,nullptr,&output),"write buffer");
  checkHR(dev->CreateUnorderedAccessView(output.Get(),nullptr,&outputView),"write UAV");
  b={};b.ByteWidth=16;b.Usage=D3D11_USAGE_DEFAULT;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;checkHR(dev->CreateBuffer(&b,nullptr,&params),"params");
  D3D11_TEXTURE2D_DESC t{};t.Width=t.Height=2048;t.MipLevels=t.ArraySize=1;t.Format=DXGI_FORMAT_R8G8B8A8_UNORM;t.SampleDesc.Count=1;t.Usage=D3D11_USAGE_DEFAULT;t.BindFlags=D3D11_BIND_SHADER_RESOURCE;
  init={};init.pSysMem=data.data();init.SysMemPitch=2048u*4u;
  ComPtr<ID3D11Texture2D> texture;checkHR(dev->CreateTexture2D(&t,&init,&texture),"texture");
  checkHR(dev->CreateShaderResourceView(texture.Get(),nullptr,&textureView),"texture SRV");
  t.Width=t.Height=1024;t.BindFlags=D3D11_BIND_RENDER_TARGET;ComPtr<ID3D11Texture2D> rt;checkHR(dev->CreateTexture2D(&t,nullptr,&rt),"render target");
  checkHR(dev->CreateRenderTargetView(rt.Get(),nullptr,&target),"RTV");
  D3D11_SAMPLER_DESC sd{};sd.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;sd.MaxAnisotropy=1;sd.ComparisonFunc=D3D11_COMPARISON_NEVER;sd.MaxLOD=D3D11_FLOAT32_MAX;
  checkHR(dev->CreateSamplerState(&sd,&sampler),"sampler");
  D3D11_RASTERIZER_DESC rd{};rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;rd.DepthClipEnable=TRUE;checkHR(dev->CreateRasterizerState(&rd,&rasterState),"raster state");
  D3D11_DEPTH_STENCIL_DESC dd{};dd.DepthEnable=FALSE;dd.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;dd.DepthFunc=D3D11_COMPARISON_ALWAYS;checkHR(dev->CreateDepthStencilState(&dd,&depthState),"depth state");
  D3D11_QUERY_DESC q{D3D11_QUERY_EVENT,0};checkHR(dev->CreateQuery(&q,&fence),"event query");
  q.Query=D3D11_QUERY_TIMESTAMP;const auto first=dev->CreateQuery(&q,&gpuBegin);const auto last=dev->CreateQuery(&q,&gpuEnd);
  q.Query=D3D11_QUERY_TIMESTAMP_DISJOINT;const auto disjoint=dev->CreateQuery(&q,&gpuDisjoint);
  timingSupported=SUCCEEDED(first)&&SUCCEEDED(last)&&SUCCEEDED(disjoint);
 }
 void submit(Load mode){
  const uint32_t p[4]={seed++,mode==Load::TextureCold?1u:0u,0,0};
  ctx->UpdateSubresource(params.Get(),0,nullptr,p,0,0);
  auto cb=params.Get();auto u=outputView.Get();auto srv=inputView.Get();
  if(mode==Load::ComputeAlu||mode==Load::MemoryRead||mode==Load::MemoryWrite){
   ctx->CSSetConstantBuffers(0,1,&cb);ctx->CSSetUnorderedAccessViews(0,1,&u,nullptr);ctx->CSSetShaderResources(0,1,&srv);
   ctx->CSSetShader(mode==Load::ComputeAlu?aluCS.Get():mode==Load::MemoryRead?readCS.Get():writeCS.Get(),nullptr,0);
   ctx->Dispatch(smoke?1u:mode==Load::MemoryWrite?8192u:mode==Load::MemoryRead?1024u:256u,1,1);
  }else{
   auto rt=target.Get();ctx->OMSetRenderTargets(1,&rt,nullptr);ctx->OMSetDepthStencilState(depthState.Get(),0);ctx->RSSetState(rasterState.Get());
   const float dim=smoke?64.f:1024.f;D3D11_VIEWPORT vp{0,0,dim,dim,0,1};ctx->RSSetViewports(1,&vp);ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
   ctx->VSSetShader(mode==Load::Raster?rasterVS.Get():fullVS.Get(),nullptr,0);
   ctx->PSSetConstantBuffers(0,1,&cb);auto tv=textureView.Get();auto sm=sampler.Get();ctx->PSSetShaderResources(1,1,&tv);ctx->PSSetSamplers(0,1,&sm);
   ctx->PSSetShader(mode==Load::PixelAlu?aluPS.Get():mode==Load::Raster?rasterPS.Get():texturePS.Get(),nullptr,0);
   // Each draw is bounded; only a small group is outstanding.
   ctx->Draw(mode==Load::Raster?(smoke?256u:65536u)*3u:3u,0);
  }
 }
 bool waitFence(){
  ctx->End(fence.Get());ctx->Flush();
  auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(750);
  for(;;){BOOL done=FALSE;auto hr=ctx->GetData(fence.Get(),&done,sizeof(done),D3D11_ASYNC_GETDATA_DONOTFLUSH);
   if(hr==S_OK&&done)return true;if(FAILED(hr)||std::chrono::steady_clock::now()>=deadline)return false;
   std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
 }
 bool batch(Load mode){
  const unsigned n=commandsPerBatch(mode,smoke);
  if(timingSupported)ctx->End(gpuBegin.Get());
  for(unsigned i=0;i<n;++i)submit(mode);
  if(timingSupported)ctx->End(gpuEnd.Get());
  if(!waitFence())return false;
  UINT64 begin=0,end=0;
  if(timingSupported&&ctx->GetData(gpuBegin.Get(),&begin,sizeof(begin),D3D11_ASYNC_GETDATA_DONOTFLUSH)==S_OK&&
     ctx->GetData(gpuEnd.Get(),&end,sizeof(end),D3D11_ASYNC_GETDATA_DONOTFLUSH)==S_OK&&end>=begin&&end-begin<=UINT64_MAX-gpuTicks){gpuTicks+=end-begin;}
  else gpuTimingValid=false;
  commands.fetch_add(n);
  return true;
 }
public:
 explicit CalibrationWorkload(const GpuAdapter& selected,bool software=false):smoke(software){
  ComPtr<IDXGIAdapter> adapter;
  if(!software){
   ComPtr<IDXGIFactory1> factory;checkHR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),"DXGI factory");
   unsigned matches=0;
   for(UINT i=0;;++i){ComPtr<IDXGIAdapter1>a;auto hr=factory->EnumAdapters1(i,&a);if(hr==DXGI_ERROR_NOT_FOUND)break;checkHR(hr,"enumerate adapter");
    DXGI_ADAPTER_DESC1 d{};checkHR(a->GetDesc1(&d),"adapter description");
    if(d.VendorId==selected.vendorId&&d.DeviceId==selected.deviceId&&sameLuid(d.AdapterLuid,selected.luid)&&!(d.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)){checkHR(a.As(&adapter),"adapter cast");++matches;}
   }
   if(matches!=1)throw std::runtime_error("Calibration requires the selected DXGI hardware adapter");
  }
  D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0,actual{};
  checkHR(D3D11CreateDevice(adapter.Get(),software?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_UNKNOWN,nullptr,0,&level,1,D3D11_SDK_VERSION,&dev,&actual,&ctx),"D3D11 device");
  cs(aluCS,"csAlu");cs(readCS,"csRead");cs(writeCS,"csWrite");vs(fullVS,"vsFull");vs(rasterVS,"vsRaster");ps(aluPS,"psAlu");ps(texturePS,"psTex");ps(rasterPS,"psRaster");resources();
  timerRaised=timeBeginPeriod(1)==TIMERR_NOERROR;
 }
 ~CalibrationWorkload(){finish();if(timerRaised)timeEndPeriod(1);}
 void start(Load mode){
  finish();if(failedFlag.load())throw std::runtime_error("GPU workload previously failed");
  batches.store(0);commands.store(0);gpuTicks=0;gpuMeasuredMs=0;gpuTimingValid=false;stopFlag.store(false);
  if(mode==Load::Idle)return;
  worker=std::thread([this,mode]{
   try{
    gpuTimingValid=timingSupported;if(timingSupported)ctx->Begin(gpuDisjoint.Get());
    while(!stopFlag.load()){if(!batch(mode)){failedFlag.store(true);break;}++batches;}
    if(timingSupported)ctx->End(gpuDisjoint.Get());
    if(timingSupported&&!failedFlag.load()&&waitFence()){
     D3D11_QUERY_DATA_TIMESTAMP_DISJOINT t{};
     if(ctx->GetData(gpuDisjoint.Get(),&t,sizeof(t),D3D11_ASYNC_GETDATA_DONOTFLUSH)==S_OK&&!t.Disjoint&&t.Frequency&&gpuTimingValid)gpuMeasuredMs=double(gpuTicks)*1000.0/double(t.Frequency);
     else gpuTimingValid=false;
    }else gpuTimingValid=false;
   }catch(...){failedFlag.store(true);gpuTimingValid=false;}
   ctx->ClearState();ctx->Flush();
  });
 }
 void finish(){stopFlag.store(true);if(worker.joinable())worker.join();}
 uint64_t count()const{return batches.load();}
 uint64_t commandCount()const{return commands.load();}
 double measuredGpuMs()const{return gpuTimingValid?gpuMeasuredMs:-1;}
 bool fineTimer()const{return timerRaised;}
 bool hasGpuTiming()const{return timingSupported;}
 bool failed()const{return failedFlag.load();}
};
}

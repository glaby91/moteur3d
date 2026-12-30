#pragma once
// Optional screen-space reflection pass. No scene traversal or second camera.
// Input and output never alias. The caller owns the primary depth buffer.
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <string>
#include "m3d_dx11_shader_cache.h"
#include "m3d_ssr_shader.h"
#include "m3d_local_reflection_probes.h"

namespace m3d::ssr {
using Microsoft::WRL::ComPtr;


struct alignas(16) Constants {
 float projection[4],dimensions[4];probes::Bindings probes;
 float previousEye[4],previousForward[4],previousRight[4],previousUp[4],previousProjection[4];
};
static_assert(sizeof(Constants)==272,"SSR constant layout");
struct PixelCounts {
 bool valid=false;
 uint64_t eligible=0,screenHits=0,probePixels=0,historyAccepted=0;
};

class Pass {
 ComPtr<ID3D11Device> device_;
 ComPtr<ID3D11VertexShader> vs_;
 ComPtr<ID3D11PixelShader> ps_,psMs_,temporalPs_,temporalMs_;
 ComPtr<ID3D11PixelShader> diagnosticPs_,diagnosticMs_;
 ComPtr<ID3D11Texture2D> diagnosticTexture_,diagnosticReadback_;
 ComPtr<ID3D11RenderTargetView> diagnosticRtv_;
 UINT diagnosticW_=0,diagnosticH_=0;
 PixelCounts pixels_{};
 ComPtr<ID3D11Texture2D> history_[2];
 ComPtr<ID3D11RenderTargetView> historyRtv_[2];
 ComPtr<ID3D11ShaderResourceView> historySrv_[2];
 ComPtr<ID3D11Texture2D> historySurface_[2];
 ComPtr<ID3D11RenderTargetView> historySurfaceRtv_[2];
 ComPtr<ID3D11ShaderResourceView> historySurfaceSrv_[2];
 ComPtr<ID3D11ShaderResourceView> previousProbes_;
 bool previousSsrEnabled_=false;
 UINT historyW_=0,historyH_=0,historyRead_=0;
 bool historyValid_=false;
 uint64_t historyKey_=0;
 probes::Bindings previousBindings_{};
 float previousProjection_[4]{};
 ComPtr<ID3D11Buffer> constants_;
 ComPtr<ID3D11SamplerState> sampler_;
 ComPtr<ID3D11Texture2D> copy_;
 ComPtr<ID3D11ShaderResourceView> copySrv_;
 ComPtr<ID3D11Texture2D> surface_;
 ComPtr<ID3D11RenderTargetView> surfaceRtv_;
 ComPtr<ID3D11ShaderResourceView> surfaceSrv_;
 UINT width_=0,height_=0,surfaceWidth_=0,surfaceHeight_=0,surfaceSamples_=0,surfaceQuality_=0;
 bool ensure(ID3D11Device* d,UINT w,UINT h,std::wstring& error) {
  if(device_.Get()!=d){*this=Pass{};device_=d;}
  if(!vs_||!ps_||!psMs_||!constants_||!sampler_){
   auto compile=[&](const char* entry,const char* target,bool ms,ComPtr<ID3DBlob>& code){
    D3D_SHADER_MACRO macros[]={{"SSR_MSAA","1"},{nullptr,nullptr}};
    ComPtr<ID3DBlob> diagnostics;
    HRESULT hr=dx11::compileCached(shader,sizeof(shader)-1,"CSE_WARP_SSR_004",
     ms?macros:nullptr,nullptr,entry,target,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&diagnostics);
    if(FAILED(hr))error=L"SSR : compilation du shader impossible.";
    return SUCCEEDED(hr);
   };
   ComPtr<ID3DBlob> v,p,m;
   if(!compile("VS","vs_4_0",false,v)||!compile("PS","ps_5_0",false,p)||!compile("PS","ps_5_0",true,m))return false;
   ComPtr<ID3D11VertexShader> vs;ComPtr<ID3D11PixelShader> ps,psMs;
   ComPtr<ID3D11Buffer> cb;ComPtr<ID3D11SamplerState> sampler;
   D3D11_BUFFER_DESC b{};b.ByteWidth=sizeof(Constants);b.Usage=D3D11_USAGE_DEFAULT;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
   D3D11_SAMPLER_DESC s{};s.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
   s.AddressU=s.AddressV=s.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;s.MaxLOD=D3D11_FLOAT32_MAX;
   if(FAILED(d->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs))||
      FAILED(d->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&ps))||
      FAILED(d->CreatePixelShader(m->GetBufferPointer(),m->GetBufferSize(),nullptr,&psMs))||
      FAILED(d->CreateBuffer(&b,nullptr,&cb))||FAILED(d->CreateSamplerState(&s,&sampler))){
    error=L"SSR : création des ressources DirectX 11 impossible.";return false;
   }
   vs_=vs;ps_=ps;psMs_=psMs;constants_=cb;sampler_=sampler;
  }
  if(width_!=w||height_!=h||!copy_||!copySrv_){
   D3D11_TEXTURE2D_DESC t{};t.Width=w;t.Height=h;t.MipLevels=1;t.ArraySize=1;
   t.Format=DXGI_FORMAT_R8G8B8A8_TYPELESS;t.SampleDesc.Count=1;t.Usage=D3D11_USAGE_DEFAULT;
   t.BindFlags=D3D11_BIND_SHADER_RESOURCE;
   D3D11_SHADER_RESOURCE_VIEW_DESC s{};s.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
   s.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;s.Texture2D.MipLevels=1;
   ComPtr<ID3D11Texture2D> copy;ComPtr<ID3D11ShaderResourceView> srv;
   if(FAILED(d->CreateTexture2D(&t,nullptr,&copy))||FAILED(d->CreateShaderResourceView(copy.Get(),&s,&srv))){
    error=L"SSR : copie couleur indisponible.";return false;
   }
   copy_=copy;copySrv_=srv;width_=w;height_=h;
  }
  return true;
 }
 bool ensureHistory(ID3D11Device* d,UINT w,UINT h,std::wstring& error) {
  if(!temporalPs_||!temporalMs_) {
   auto make=[&](bool ms,ComPtr<ID3D11PixelShader>& out) {
    D3D_SHADER_MACRO macros[]={{"SSR_MSAA","1"},{nullptr,nullptr}};
    ComPtr<ID3DBlob> code,diagnostics;
    return SUCCEEDED(dx11::compileCached(shader,sizeof(shader)-1,"CSE_WARP_SSR_TEMPORAL_003",
     ms?macros:nullptr,nullptr,"PSTemporal","ps_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&diagnostics)) &&
     SUCCEEDED(d->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&out));
   };
   ComPtr<ID3D11PixelShader> a,b;
   if(!make(false,a)||!make(true,b)){error=L"SSR : filtre temporel indisponible.";return false;}
   temporalPs_=a;temporalMs_=b;
  }
  if(historyW_==w&&historyH_==h&&history_[0]&&history_[1])return true;
  D3D11_TEXTURE2D_DESC t{};t.Width=w;t.Height=h;t.MipLevels=1;t.ArraySize=1;
  t.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;t.SampleDesc.Count=1;t.Usage=D3D11_USAGE_DEFAULT;
  t.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
  ComPtr<ID3D11Texture2D> textures[2];ComPtr<ID3D11RenderTargetView> rt[2];
  ComPtr<ID3D11ShaderResourceView> sv[2];
  ComPtr<ID3D11Texture2D> surfaces[2];
  ComPtr<ID3D11RenderTargetView> surfaceRt[2];
  ComPtr<ID3D11ShaderResourceView> surfaceSv[2];
  for(unsigned i=0;i<2;++i) {
   if(FAILED(d->CreateTexture2D(&t,nullptr,&textures[i]))||
      FAILED(d->CreateRenderTargetView(textures[i].Get(),nullptr,&rt[i]))||
      FAILED(d->CreateShaderResourceView(textures[i].Get(),nullptr,&sv[i]))||
      FAILED(d->CreateTexture2D(&t,nullptr,&surfaces[i]))||
      FAILED(d->CreateRenderTargetView(surfaces[i].Get(),nullptr,&surfaceRt[i]))||
      FAILED(d->CreateShaderResourceView(surfaces[i].Get(),nullptr,&surfaceSv[i]))) {
    error=L"SSR : historique temporel indisponible.";return false;
   }
  }
  for(unsigned i=0;i<2;++i){
   history_[i]=textures[i];historyRtv_[i]=rt[i];historySrv_[i]=sv[i];
   historySurface_[i]=surfaces[i];historySurfaceRtv_[i]=surfaceRt[i];historySurfaceSrv_[i]=surfaceSv[i];
  }
  historyW_=w;historyH_=h;historyRead_=0;historyValid_=false;return true;
 }
 bool ensureDiagnostics(ID3D11Device* d,UINT w,UINT h) {
  if(!diagnosticPs_||!diagnosticMs_) {
   auto make=[&](bool ms,ComPtr<ID3D11PixelShader>& out) {
    D3D_SHADER_MACRO macros[]={{"SSR_MSAA","1"},{nullptr,nullptr}};
    ComPtr<ID3DBlob> code,diagnostics;
    return SUCCEEDED(dx11::compileCached(shader,sizeof(shader)-1,"CSE_WARP_SSR_DIAGNOSTICS_001",
     ms?macros:nullptr,nullptr,"PSOpticalDiagnostics","ps_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&diagnostics)) &&
     SUCCEEDED(d->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&out));
   };
   ComPtr<ID3D11PixelShader> a,b;
   if(!make(false,a)||!make(true,b))return false;
   diagnosticPs_=a;diagnosticMs_=b;
  }
  if(diagnosticW_==w&&diagnosticH_==h&&diagnosticRtv_&&diagnosticReadback_)return true;
  D3D11_TEXTURE2D_DESC t{};t.Width=w;t.Height=h;t.MipLevels=1;t.ArraySize=1;
  t.Format=DXGI_FORMAT_R8G8B8A8_UNORM;t.SampleDesc.Count=1;t.Usage=D3D11_USAGE_DEFAULT;
  t.BindFlags=D3D11_BIND_RENDER_TARGET;
  ComPtr<ID3D11Texture2D> target,readback;ComPtr<ID3D11RenderTargetView> view;
  if(FAILED(d->CreateTexture2D(&t,nullptr,&target))||
     FAILED(d->CreateRenderTargetView(target.Get(),nullptr,&view)))return false;
  t.Usage=D3D11_USAGE_STAGING;t.BindFlags=0;t.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
  if(FAILED(d->CreateTexture2D(&t,nullptr,&readback)))return false;
  diagnosticTexture_=target;diagnosticRtv_=view;diagnosticReadback_=readback;
  diagnosticW_=w;diagnosticH_=h;return true;
 }
 void readDiagnostics(ID3D11DeviceContext* c,UINT w,UINT h) {
  c->CopyResource(diagnosticReadback_.Get(),diagnosticTexture_.Get());
  D3D11_MAPPED_SUBRESOURCE mapped{};
  if(FAILED(c->Map(diagnosticReadback_.Get(),0,D3D11_MAP_READ,0,&mapped)))return;
  for(UINT y=0;y<h;++y) {
   const auto* row=static_cast<const unsigned char*>(mapped.pData)+size_t(y)*mapped.RowPitch;
   for(UINT x=0;x<w;++x) {
    const auto* p=row+size_t(x)*4;
    pixels_.eligible+=p[0]>127;pixels_.screenHits+=p[1]>127;
    pixels_.probePixels+=p[2]>127;pixels_.historyAccepted+=p[3]>127;
   }
  }
  c->Unmap(diagnosticReadback_.Get(),0);pixels_.valid=true;
 }
public:
 void invalidateHistory(){historyValid_=false;}
 const PixelCounts& pixelCounts()const{return pixels_;}
 bool prepareSurface(ID3D11Device* d,UINT w,UINT h,UINT samples,UINT quality,std::wstring& error){
  if(!d||!w||!h||!samples){error=L"SSR : dimensions du matériau invalides.";return false;}
  if(device_.Get()!=d){*this=Pass{};device_=d;}
  if(surfaceRtv_&&surfaceSrv_&&surfaceWidth_==w&&surfaceHeight_==h&&
     surfaceSamples_==samples&&surfaceQuality_==quality)return true;
  D3D11_TEXTURE2D_DESC t{};t.Width=w;t.Height=h;t.MipLevels=1;t.ArraySize=1;
  t.Format=DXGI_FORMAT_R8G8B8A8_UNORM;t.SampleDesc.Count=samples;t.SampleDesc.Quality=quality;
  t.Usage=D3D11_USAGE_DEFAULT;t.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
  ComPtr<ID3D11Texture2D> texture;ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11ShaderResourceView> srv;
  if(FAILED(d->CreateTexture2D(&t,nullptr,&texture))||
     FAILED(d->CreateRenderTargetView(texture.Get(),nullptr,&rtv))||
     FAILED(d->CreateShaderResourceView(texture.Get(),nullptr,&srv))){
   error=L"SSR : tampon des matériaux indisponible.";return false;
  }
  surface_=texture;surfaceRtv_=rtv;surfaceSrv_=srv;
  surfaceWidth_=w;surfaceHeight_=h;surfaceSamples_=samples;surfaceQuality_=quality;
  return true;
 }
 ID3D11RenderTargetView* surfaceTarget() const{return surfaceRtv_.Get();}
 ID3D11ShaderResourceView* surfaceView() const{return surfaceSrv_.Get();}
 bool draw(ID3D11Device* d,ID3D11DeviceContext* c,ID3D11Texture2D* source,
  ID3D11ShaderResourceView* depth,ID3D11RenderTargetView* output,ID3D11RasterizerState* raster,
  UINT w,UINT h,UINT samples,float tanHalf,float aspect,float nearPlane,float farPlane,
  const probes::Bindings& bindings,ID3D11ShaderResourceView* probesView,bool ssrEnabled,
  bool temporal,uint64_t historyKey,std::wstring& error) {
  if(!d||!c||!source||!depth||!output||!surfaceSrv_||surfaceWidth_!=w||
     surfaceHeight_!=h||surfaceSamples_!=samples||!w||!h||!samples||tanHalf<=0||aspect<=0){
   error=L"SSR : paramètres invalides.";return false;
  }
  if(!ensure(d,w,h,error))return false;
  pixels_={};
  // Explicit lab-only readback. This synchronizes the GPU and must never be
  // used for performance measurements or enabled during normal viewing.
  const char* diagnosticEnv=std::getenv("CSE_WARP_OPTICS_PIXEL_DIAGNOSTICS");
  std::wstring diagnosticError;
  const bool diagnostic=diagnosticEnv&&std::strcmp(diagnosticEnv,"1")==0&&
   ensureHistory(d,w,h,diagnosticError)&&ensureDiagnostics(d,w,h);
  // Source must be single-sample, resolved before this pass. Copy before
  // binding the output even when source and output refer to the same texture.
  c->CopyResource(copy_.Get(),source);
  if(temporal&&!ensureHistory(d,w,h,error))return false;
  const float projection[]={tanHalf,aspect,nearPlane,farPlane};
  // Reproject small camera movements. Cuts, projection changes, changed
  // lighting/scene/probes or a changed SSR mode start a fresh history.
  float distance2=0.f,forwardDot=0.f;
  for(unsigned i=0;i<3;++i){
   const float delta=bindings.eye[i]-previousBindings_.eye[i];
   distance2+=delta*delta;forwardDot+=bindings.forward[i]*previousBindings_.forward[i];
  }
  const bool valid=temporal&&historyValid_&&historyKey_==historyKey&&
   distance2<=4.f&&forwardDot>=.90f&&previousSsrEnabled_==ssrEnabled&&
   previousProbes_.Get()==probesView&&previousBindings_.eye[3]==bindings.eye[3]&&
   std::memcmp(previousBindings_.center,bindings.center,sizeof(bindings.center))==0&&
   std::memcmp(previousBindings_.extent,bindings.extent,sizeof(bindings.extent))==0&&
   std::memcmp(previousProjection_,projection,sizeof(projection))==0;
  Constants p{};
  std::memcpy(p.projection,projection,sizeof(projection));
  p.dimensions[0]=float(w);p.dimensions[1]=float(h);p.dimensions[2]=float(samples);p.dimensions[3]=.7f;
  p.probes=bindings;
  std::memcpy(p.previousEye,previousBindings_.eye,sizeof(p.previousEye));
  std::memcpy(p.previousForward,previousBindings_.forward,sizeof(p.previousForward));
  std::memcpy(p.previousRight,previousBindings_.right,sizeof(p.previousRight));
  std::memcpy(p.previousUp,previousBindings_.up,sizeof(p.previousUp));
  std::memcpy(p.previousProjection,previousProjection_,sizeof(p.previousProjection));
  p.probes.forward[3]=ssrEnabled?1.f:0.f;p.probes.right[3]=valid?1.f:0.f;
  c->UpdateSubresource(constants_.Get(),0,nullptr,&p,0,0);
  D3D11_VIEWPORT vp{};vp.Width=float(w);vp.Height=float(h);vp.MaxDepth=1;
  c->RSSetViewports(1,&vp);c->RSSetState(raster);
  const UINT historyWrite=1-historyRead_;
  if(diagnostic){
   ID3D11RenderTargetView* targets[]={output,historyRtv_[historyWrite].Get(),
     historySurfaceRtv_[historyWrite].Get(),diagnosticRtv_.Get()};
   c->OMSetRenderTargets(4,targets,nullptr);
  }else if(temporal){
   ID3D11RenderTargetView* targets[]={output,historyRtv_[historyWrite].Get(),historySurfaceRtv_[historyWrite].Get()};
   c->OMSetRenderTargets(3,targets,nullptr);
  }else c->OMSetRenderTargets(1,&output,nullptr);
  c->OMSetDepthStencilState(nullptr,0);
  c->OMSetBlendState(nullptr,nullptr,0xffffffffu);
  c->IASetInputLayout(nullptr);c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  c->VSSetShader(vs_.Get(),nullptr,0);
  c->PSSetShader(diagnostic?(samples>1?diagnosticMs_.Get():diagnosticPs_.Get()):
   (temporal?(samples>1?temporalMs_.Get():temporalPs_.Get()):(samples>1?psMs_.Get():ps_.Get())),nullptr,0);
  ID3D11Buffer* cb=constants_.Get();c->PSSetConstantBuffers(0,1,&cb);
  ID3D11SamplerState* sampler=sampler_.Get();c->PSSetSamplers(0,1,&sampler);
  ID3D11ShaderResourceView* views[]={copySrv_.Get(),depth,surfaceSrv_.Get(),probesView,
   temporal&&valid?historySrv_[historyRead_].Get():nullptr,
   temporal&&valid?historySurfaceSrv_[historyRead_].Get():nullptr};
  c->PSSetShaderResources(0,6,views);
  c->Draw(3,0);
  ID3D11ShaderResourceView* none[6]{};c->PSSetShaderResources(0,6,none);
  c->OMSetRenderTargets(0,nullptr,nullptr);
  if(diagnostic)readDiagnostics(c,w,h);
  if(temporal){
   historyRead_=historyWrite;historyValid_=true;historyKey_=historyKey;
   previousBindings_=bindings;previousProbes_=probesView;previousSsrEnabled_=ssrEnabled;
   std::memcpy(previousProjection_,projection,sizeof(projection));
  }else {historyValid_=false;previousProbes_.Reset();}
  return true;
 }
};
}

#pragma once
// Independent optional half-resolution SSAO and scene-linear HDR bloom.
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <string>
#include "m3d_dx11_shader_cache.h"
#include "m3d_surface_effects_shader.h"
#include "m3d_effect_timing_d3d11.h"

namespace m3d::surfacefx {
using Microsoft::WRL::ComPtr;
struct alignas(16) Constants {float projection[4],dimensions[4],controls[4];};
static_assert(sizeof(Constants)==48,"surface effects constants");
class Pass {
 struct Image {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11ShaderResourceView> view;
 };
 ID3D11Device* device_=nullptr;
 ComPtr<ID3D11VertexShader> vs_;
 ComPtr<ID3D11PixelShader> ao_,aoMs_,bright_,blur_,composite_,compositeMs_;
 ComPtr<ID3D11Buffer> constants_;
 ComPtr<ID3D11SamplerState> sampler_;
 ComPtr<ID3D11Texture2D> colorCopy_,hdrSurface_,hdrResolved_;
 ComPtr<ID3D11ShaderResourceView> colorView_,hdrView_;
 ComPtr<ID3D11RenderTargetView> hdrTarget_;
 Image aoImage_,brightImage_,blurImage_;
 UINT width_=0,height_=0,samples_=0,quality_=0;
 bool shaders(ID3D11Device* d,std::wstring& error) {
  if(device_!=d){*this=Pass{};device_=d;}
  if(vs_&&ao_&&aoMs_&&bright_&&blur_&&composite_&&compositeMs_)return true;
  auto compile=[&](const char* entry,const char* profile,bool ms,ComPtr<ID3DBlob>& code) {
   D3D_SHADER_MACRO macros[]={{"FX_MSAA","1"},{nullptr,nullptr}};
   ComPtr<ID3DBlob> diagnostics;
   return SUCCEEDED(dx11::compileCached(shader,sizeof(shader)-1,"CSE_WARP_SURFACE_FX_002",
     ms?macros:nullptr,nullptr,entry,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&diagnostics));
  };
  ComPtr<ID3DBlob> v,a,am,b,bl,c,cm;
  if(!compile("VS","vs_4_0",false,v)||!compile("PSAo","ps_5_0",false,a)||
     !compile("PSAo","ps_5_0",true,am)||!compile("PSBright","ps_5_0",false,b)||
     !compile("PSBlur","ps_5_0",false,bl)||!compile("PSComposite","ps_5_0",false,c)||
     !compile("PSComposite","ps_5_0",true,cm)) {
   error=L"SSAO et bloom : shaders indisponibles.";return false;
  }
  ComPtr<ID3D11VertexShader> vs;
  ComPtr<ID3D11PixelShader> ao,aoMs,bright,blur,comp,compMs;
  ComPtr<ID3D11Buffer> cb;ComPtr<ID3D11SamplerState> sampler;
  D3D11_BUFFER_DESC bd{};bd.ByteWidth=sizeof(Constants);bd.Usage=D3D11_USAGE_DEFAULT;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
  D3D11_SAMPLER_DESC sd{};sd.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
  sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;sd.MaxLOD=D3D11_FLOAT32_MAX;
  auto pixel=[&](ID3DBlob* code,ComPtr<ID3D11PixelShader>& out){
   return SUCCEEDED(d->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&out));
  };
  if(FAILED(d->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs))||
     !pixel(a.Get(),ao)||!pixel(am.Get(),aoMs)||!pixel(b.Get(),bright)||!pixel(bl.Get(),blur)||
     !pixel(c.Get(),comp)||!pixel(cm.Get(),compMs)||FAILED(d->CreateBuffer(&bd,nullptr,&cb))||
     FAILED(d->CreateSamplerState(&sd,&sampler))) {
   error=L"SSAO et bloom : ressources DirectX 11 indisponibles.";return false;
  }
  vs_=vs;ao_=ao;aoMs_=aoMs;bright_=bright;blur_=blur;composite_=comp;compositeMs_=compMs;
  constants_=cb;sampler_=sampler;return true;
 }
 static bool image(ID3D11Device* d,UINT w,UINT h,Image& out) {
  D3D11_TEXTURE2D_DESC t{};t.Width=w;t.Height=h;t.MipLevels=1;t.ArraySize=1;
  t.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;t.SampleDesc.Count=1;t.Usage=D3D11_USAGE_DEFAULT;
  t.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
  Image tmp;
  if(FAILED(d->CreateTexture2D(&t,nullptr,&tmp.texture))||
     FAILED(d->CreateRenderTargetView(tmp.texture.Get(),nullptr,&tmp.target))||
     FAILED(d->CreateShaderResourceView(tmp.texture.Get(),nullptr,&tmp.view)))return false;
  out=tmp;return true;
 }
 bool resources(ID3D11Device* d,UINT w,UINT h,UINT samples,UINT quality,std::wstring& error) {
  if(width_==w&&height_==h&&samples_==samples&&quality_==quality&&colorView_)return true;
  D3D11_TEXTURE2D_DESC t{};t.Width=w;t.Height=h;t.MipLevels=1;t.ArraySize=1;
  t.Format=DXGI_FORMAT_R8G8B8A8_TYPELESS;t.SampleDesc.Count=1;t.Usage=D3D11_USAGE_DEFAULT;
  t.BindFlags=D3D11_BIND_SHADER_RESOURCE;
  D3D11_SHADER_RESOURCE_VIEW_DESC sv{};sv.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
  sv.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;sv.Texture2D.MipLevels=1;
  ComPtr<ID3D11Texture2D> copy;ComPtr<ID3D11ShaderResourceView> view;
  if(FAILED(d->CreateTexture2D(&t,nullptr,&copy))||
     FAILED(d->CreateShaderResourceView(copy.Get(),&sv,&view))) {
   error=L"SSAO et bloom : tampon couleur indisponible.";return false;
  }
  colorCopy_=copy;colorView_=view;aoImage_=Image{};brightImage_=Image{};blurImage_=Image{};
  hdrSurface_.Reset();hdrResolved_.Reset();hdrView_.Reset();hdrTarget_.Reset();
  width_=w;height_=h;samples_=samples;quality_=quality;return true;
 }
public:
 bool prepare(ID3D11Device* d,UINT w,UINT h,UINT samples,UINT quality,bool ao,bool bloom,std::wstring& error) {
  if(!d||!w||!h||!samples||!shaders(d,error)||!resources(d,w,h,samples,quality,error))return false;
  const UINT hw=(w+1)/2,hh=(h+1)/2;
  if(ao&&!aoImage_.view&&!image(d,hw,hh,aoImage_)){
   error=L"SSAO : tampon indisponible.";return false;
  }
  if(bloom&&!brightImage_.view&&(!image(d,hw,hh,brightImage_)||!image(d,hw,hh,blurImage_))){
   error=L"Bloom : tampons indisponibles.";return false;
  }
  if(!bloom||hdrTarget_)return true;
  UINT levels=0;
  if(samples>1&&(FAILED(d->CheckMultisampleQualityLevels(DXGI_FORMAT_R16G16B16A16_FLOAT,samples,&levels))||
                 quality>=levels)) {
   error=L"Bloom HDR : format flottant incompatible avec cet anticrénelage.";return false;
  }
  D3D11_TEXTURE2D_DESC t{};t.Width=w;t.Height=h;t.MipLevels=1;t.ArraySize=1;
  t.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;t.SampleDesc.Count=samples;t.SampleDesc.Quality=quality;
  t.Usage=D3D11_USAGE_DEFAULT;t.BindFlags=D3D11_BIND_RENDER_TARGET;
  ComPtr<ID3D11Texture2D> surface,resolved;ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11ShaderResourceView> view;
  if(FAILED(d->CreateTexture2D(&t,nullptr,&surface))||
     FAILED(d->CreateRenderTargetView(surface.Get(),nullptr,&target))) {
   error=L"Bloom HDR : cible radiométrique indisponible.";return false;
  }
  t.SampleDesc.Count=1;t.SampleDesc.Quality=0;t.BindFlags=D3D11_BIND_SHADER_RESOURCE;
  if(FAILED(d->CreateTexture2D(&t,nullptr,&resolved))||
     FAILED(d->CreateShaderResourceView(resolved.Get(),nullptr,&view))) {
   error=L"Bloom HDR : résolution radiométrique indisponible.";return false;
  }
  hdrSurface_=surface;hdrTarget_=target;hdrResolved_=resolved;hdrView_=view;return true;
 }
 ID3D11RenderTargetView* hdrTarget()const{return hdrTarget_.Get();}
 bool draw(ID3D11DeviceContext* c,ID3D11Texture2D* source,ID3D11ShaderResourceView* depth,
           ID3D11ShaderResourceView* surface,ID3D11RenderTargetView* output,ID3D11RasterizerState* raster,
           float tanHalf,float aspect,float nearPlane,float farPlane,bool ao,bool bloom,
           effect_timing::Timer* timing,std::wstring& error) {
  if(!c||!source||!depth||!output||!colorView_||(ao&&!surface)||(bloom&&!hdrView_)) {
   error=L"SSAO et bloom : entrées invalides.";return false;
  }
  // All previous outputs are unbound before copying or resolving.
  c->OMSetRenderTargets(0,nullptr,nullptr);c->CopyResource(colorCopy_.Get(),source);
  if(bloom) {
   if(samples_>1)c->ResolveSubresource(hdrResolved_.Get(),0,hdrSurface_.Get(),0,DXGI_FORMAT_R16G16B16A16_FLOAT);
   else c->CopyResource(hdrResolved_.Get(),hdrSurface_.Get());
  }
  Constants cb{{tanHalf,aspect,nearPlane,farPlane},{float(width_),float(height_),float(samples_),ao?1.f:0.f},
               {bloom?1.f:0.f,0,0,0}};
  auto pass=[&](ID3D11PixelShader* ps,ID3D11RenderTargetView* dest,UINT w,UINT h,
                ID3D11ShaderResourceView* color,ID3D11ShaderResourceView* hdr,
                ID3D11ShaderResourceView* glow,ID3D11ShaderResourceView* av) {
   c->UpdateSubresource(constants_.Get(),0,nullptr,&cb,0,0);
   D3D11_VIEWPORT vp{};vp.Width=float(w);vp.Height=float(h);vp.MaxDepth=1;
   c->RSSetViewports(1,&vp);c->RSSetState(raster);c->OMSetRenderTargets(1,&dest,nullptr);
   c->OMSetDepthStencilState(nullptr,0);c->OMSetBlendState(nullptr,nullptr,0xffffffffu);
   c->IASetInputLayout(nullptr);c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
   c->VSSetShader(vs_.Get(),nullptr,0);c->PSSetShader(ps,nullptr,0);
   ID3D11Buffer* b=constants_.Get();c->PSSetConstantBuffers(0,1,&b);
   ID3D11SamplerState* s=sampler_.Get();c->PSSetSamplers(0,1,&s);
   ID3D11ShaderResourceView* views[]={color,depth,hdr,glow,av,surface};c->PSSetShaderResources(0,6,views);
   c->Draw(3,0);ID3D11ShaderResourceView* none[6]{};c->PSSetShaderResources(0,6,none);
   c->OMSetRenderTargets(0,nullptr,nullptr);
  };
  const UINT hw=(width_+1)/2,hh=(height_+1)/2;
  if(ao){
   effect_timing::Scope scope(timing,effect_timing::Stage::Ao);
   pass(samples_>1?aoMs_.Get():ao_.Get(),aoImage_.target.Get(),hw,hh,nullptr,nullptr,nullptr,nullptr);
  }
  if(bloom) {
   effect_timing::Scope scope(timing,effect_timing::Stage::Bloom);
   pass(bright_.Get(),brightImage_.target.Get(),hw,hh,nullptr,hdrView_.Get(),nullptr,nullptr);
   cb.controls[1]=1.f/hw;
   pass(blur_.Get(),blurImage_.target.Get(),hw,hh,nullptr,brightImage_.view.Get(),nullptr,nullptr);
   cb.controls[1]=0;cb.controls[2]=1.f/hh;
   pass(blur_.Get(),brightImage_.target.Get(),hw,hh,nullptr,blurImage_.view.Get(),nullptr,nullptr);
   cb.controls[2]=0;
  }
  {
   effect_timing::Scope scope(timing,ao?effect_timing::Stage::AoComposite:effect_timing::Stage::Composite);
   pass(samples_>1?compositeMs_.Get():composite_.Get(),output,width_,height_,colorView_.Get(),nullptr,
        bloom?brightImage_.view.Get():nullptr,ao?aoImage_.view.Get():nullptr);
  }
  return true;
 }
};
}

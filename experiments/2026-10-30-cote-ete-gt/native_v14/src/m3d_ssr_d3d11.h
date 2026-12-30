#pragma once
// Optional screen-space reflection pass. No scene traversal or second camera.
// Input and output never alias. The caller owns the primary depth buffer.
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstring>
#include <string>
#include "m3d_dx11_shader_cache.h"
#include "m3d_ssr_shader.h"

namespace m3d::ssr {
using Microsoft::WRL::ComPtr;


struct alignas(16) Constants {float projection[4],dimensions[4];};
static_assert(sizeof(Constants)==32,"SSR constant layout");

class Pass {
 ComPtr<ID3D11Device> device_;
 ComPtr<ID3D11VertexShader> vs_;
 ComPtr<ID3D11PixelShader> ps_,psMs_;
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
    HRESULT hr=dx11::compileCached(shader,sizeof(shader)-1,"CSE_WARP_SSR_002",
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
public:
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
 bool draw(ID3D11Device* d,ID3D11DeviceContext* c,ID3D11Texture2D* source,
  ID3D11ShaderResourceView* depth,ID3D11RenderTargetView* output,ID3D11RasterizerState* raster,
  UINT w,UINT h,UINT samples,float tanHalf,float aspect,float nearPlane,float farPlane,std::wstring& error) {
  if(!d||!c||!source||!depth||!output||!surfaceSrv_||surfaceWidth_!=w||
     surfaceHeight_!=h||surfaceSamples_!=samples||!w||!h||!samples||tanHalf<=0||aspect<=0){
   error=L"SSR : paramètres invalides.";return false;
  }
  if(!ensure(d,w,h,error))return false;
  // Source must be single-sample, resolved before this pass. Copy before
  // binding the output even when source and output refer to the same texture.
  c->CopyResource(copy_.Get(),source);
  Constants p{{tanHalf,aspect,nearPlane,farPlane},{float(w),float(h),float(samples),.7f}};
  c->UpdateSubresource(constants_.Get(),0,nullptr,&p,0,0);
  D3D11_VIEWPORT vp{};vp.Width=float(w);vp.Height=float(h);vp.MaxDepth=1;
  c->RSSetViewports(1,&vp);c->RSSetState(raster);
  c->OMSetRenderTargets(1,&output,nullptr);c->OMSetDepthStencilState(nullptr,0);
  c->OMSetBlendState(nullptr,nullptr,0xffffffffu);
  c->IASetInputLayout(nullptr);c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  c->VSSetShader(vs_.Get(),nullptr,0);c->PSSetShader(samples>1?psMs_.Get():ps_.Get(),nullptr,0);
  ID3D11Buffer* cb=constants_.Get();c->PSSetConstantBuffers(0,1,&cb);
  ID3D11SamplerState* sampler=sampler_.Get();c->PSSetSamplers(0,1,&sampler);
  ID3D11ShaderResourceView* views[]={copySrv_.Get(),depth,surfaceSrv_.Get()};c->PSSetShaderResources(0,3,views);
  c->Draw(3,0);
  ID3D11ShaderResourceView* none[3]{};c->PSSetShaderResources(0,3,none);
  c->OMSetRenderTargets(0,nullptr,nullptr);
  return true;
 }
};
}

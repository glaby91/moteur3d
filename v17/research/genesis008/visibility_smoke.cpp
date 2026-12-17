#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "m3d_genesis008_d3d11.h"
#include <iostream>
int main(){
 using namespace m3d::genesis008;
 ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> c;D3D_FEATURE_LEVEL fl;
 if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,&fl,&c)))return 1;
 // Two overlapping triangles: near triangle must win; third crosses near plane.
 float v[]={-1,-1,4,1,-1,4,0,1,4, -.5f,-.5f,2,.5f,-.5f,2,0,.5f,2, -.02f,-.02f,.04f,.04f,-.04f,.2f,0,.04f,.2f};
 D3D11_BUFFER_DESC b{};b.ByteWidth=sizeof(v);b.Usage=D3D11_USAGE_IMMUTABLE;b.BindFlags=D3D11_BIND_SHADER_RESOURCE;b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
 D3D11_SUBRESOURCE_DATA init{};init.pSysMem=v;ComPtr<ID3D11Buffer> vb;if(FAILED(d->CreateBuffer(&b,&init,&vb)))return 2;
 D3D11_SHADER_RESOURCE_VIEW_DESC s{};s.Format=DXGI_FORMAT_R32_TYPELESS;s.ViewDimension=D3D11_SRV_DIMENSION_BUFFEREX;s.BufferEx.NumElements=sizeof(v)/4;s.BufferEx.Flags=D3D11_BUFFEREX_SRV_FLAG_RAW;
 ComPtr<ID3D11ShaderResourceView> srv;if(FAILED(d->CreateShaderResourceView(vb.Get(),&s,&srv)))return 3;
 Params p{};p.forward[2]=p.right[0]=p.up[1]=1;p.dims[0]=128;p.dims[1]=72;p.dims[2]=3;p.dims[3]=12;p.projection[0]=1;p.projection[1]=128.f/72;p.projection[2]=.08f;p.projection[3]=100;
 Visibility vis;std::vector<uint32_t> refD,refI,dep,ids;std::wstring error;
 for(unsigned mode:{2u,1u})for(unsigned lanes:{1u,2u,4u,8u,16u,32u,64u}){
  p.config[1]=mode;p.config[3]=lanes;if(!vis.run(d.Get(),c.Get(),srv.Get(),nullptr,p,error,false)){std::wcerr<<error;return 4;}
  if(!vis.read(c.Get(),dep,ids))return 5;
  if(refD.empty()){refD=dep;refI=ids;unsigned visible=0;for(size_t i=0;i<dep.size();++i){visible+=ids[i]!=0xffffffffu;if((dep[i]!=0)!=(ids[i]!=0xffffffffu))return 6;}if(!visible||std::find(ids.begin(),ids.end(),2u)==ids.end()||std::find(ids.begin(),ids.end(),3u)==ids.end())return 7;}
  else if(dep!=refD||ids!=refI){std::cerr<<"mismatch mode="<<mode<<" lanes="<<lanes;return 8;}
 }
 std::cout<<"GENESIS008 depth and owner parity: 14 configurations passed (WARP)\n";
}
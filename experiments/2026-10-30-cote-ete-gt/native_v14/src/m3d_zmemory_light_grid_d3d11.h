#pragma once
#include "m3d_zmemory_light_grid.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <new>
#include <stdexcept>
namespace m3d::zmemory {
class LightGridGpu {
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view_;
    ID3D11Device* device_=nullptr;
    float key_[256][4]{};
    uint32_t count_=0,words_=0;
    bool valid_=false;
public:
    bool prepare(ID3D11Device* d,const float (&lights)[256][4],uint32_t count){
        if(!d||count>256)return false;
        if(valid_&&device_==d&&count_==count&&std::memcmp(key_,lights,sizeof(key_))==0)return bool(view_);
        view_.Reset();words_=0;device_=d;count_=count;std::memcpy(key_,lights,sizeof(key_));valid_=true;
        try {
            std::vector<uint32_t> data;
            if(!buildLightGrid(lights,count,data)||data.size()>payload+cells*64u)return false;
            D3D11_BUFFER_DESC b{};b.ByteWidth=UINT(data.size()*4u);b.StructureByteStride=4;
            b.Usage=D3D11_USAGE_IMMUTABLE;b.BindFlags=D3D11_BIND_SHADER_RESOURCE;b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
            D3D11_SUBRESOURCE_DATA init{};init.pSysMem=data.data();
            Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
            if(FAILED(d->CreateBuffer(&b,&init,buffer.GetAddressOf())))return false;
            D3D11_SHADER_RESOURCE_VIEW_DESC s{};s.Format=DXGI_FORMAT_UNKNOWN;s.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;s.Buffer.NumElements=UINT(data.size());
            if(FAILED(d->CreateShaderResourceView(buffer.Get(),&s,view_.ReleaseAndGetAddressOf())))return false;
            words_=UINT(data.size());return true;
        }catch(const std::bad_alloc&){return false;}catch(const std::length_error&){return false;}
    }
    ID3D11ShaderResourceView* view()const noexcept{return view_.Get();}
    uint32_t words()const noexcept{return words_;}
};
}

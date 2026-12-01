#pragma once
#include "m3d_zmemory_ray_pack.h"
#include "m3d_lumatrace_bvh4.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <new>
#include <stdexcept>
namespace m3d::escargot_gpu {
// Original scene IDs are still in order_; positions occupy BVH leaf order.
// Both optical paths and LT intersections may read the same immutable SRV.
class SharedRayGeometry {
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> positions_,order_;
    const Scene* source_=nullptr; ID3D11Device* device_=nullptr;
    uint64_t identity_=0,revision_=0,geometryRevision_=0;
    template<class T> static bool make(ID3D11Device* d,const std::vector<T>& data,Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& v){
        if(data.empty()||data.size()>2000000u)return false;
        D3D11_BUFFER_DESC b{};b.ByteWidth=UINT(data.size()*sizeof(T));b.StructureByteStride=UINT(sizeof(T));
        b.Usage=D3D11_USAGE_IMMUTABLE;b.BindFlags=D3D11_BIND_SHADER_RESOURCE;b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        D3D11_SUBRESOURCE_DATA init{};init.pSysMem=data.data();
        Microsoft::WRL::ComPtr<ID3D11Buffer> buf;
        if(FAILED(d->CreateBuffer(&b,&init,buf.GetAddressOf())))return false;
        D3D11_SHADER_RESOURCE_VIEW_DESC s{};s.Format=DXGI_FORMAT_UNKNOWN;s.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;s.Buffer.NumElements=UINT(data.size());
        return SUCCEEDED(d->CreateShaderResourceView(buf.Get(),&s,v.ReleaseAndGetAddressOf()));
    }
public:
    bool ready(ID3D11Device* d,const Scene& s)const noexcept{
        return positions_&&order_&&device_==d&&source_==&s&&identity_==s.gpuCacheIdentity&&revision_==s.gpuCacheRevision&&geometryRevision_==s.gpuGeometryRevision;
    }
    bool prepare(ID3D11Device* d,const Scene& s,std::wstring& error){
        if(ready(d,s))return true;
        positions_.Reset();order_.Reset();source_=nullptr;
        if(!d){error=L"ZMemory: missing ray device";return false;}
        try{
            for(const auto& o:s.obj)if(o.kind!=Kind::Triangle){error=L"ZMemory: ray geometry requires triangles";return false;}
            std::vector<zmemory::RayTriangle> packed;
            if(!zmemory::packOrdered(s.obj,s.order,packed)||!make(d,packed,positions_)||!make(d,s.order,order_)){
                positions_.Reset();order_.Reset();error=L"ZMemory: invalid or unavailable shared ray buffers";return false;
            }
        }catch(const std::bad_alloc&){positions_.Reset();order_.Reset();error=L"ZMemory: shared ray allocation";return false;}
         catch(const std::length_error&){positions_.Reset();order_.Reset();error=L"ZMemory: shared ray limit";return false;}
        source_=&s;device_=d;identity_=s.gpuCacheIdentity;revision_=s.gpuCacheRevision;geometryRevision_=s.gpuGeometryRevision;return true;
    }
    ID3D11ShaderResourceView* positions()const noexcept{return positions_.Get();}
    ID3D11ShaderResourceView* order()const noexcept{return order_.Get();}
};
}

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "m3d_genesis010_d3d11.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <random>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace {
struct Point {float x,y,z;};
struct Scene {
    ComPtr<ID3D11Buffer> vertices;
    ComPtr<ID3D11ShaderResourceView> view;
    std::vector<m3d::genesis010::WorkBlock> blocks;
    uint32_t triangles=0;
};
bool makeScene(ID3D11Device* d,unsigned fixture,Scene& scene){
    std::vector<Point> points;
    std::mt19937 rng(170051);
    auto random=[&](){return float(rng()&0xffffu)/65535.f;};
    const unsigned count=fixture==0?24u:fixture==1?180u:fixture==2?1u:2u;
    for(unsigned i=0;i<count;++i){
        float x,y,z,r;
        if(fixture==0){
            x=(random()*1.8f-.9f)*3.f;y=(random()*1.8f-.9f)*3.f;
            z=.4f+random()*5.f;r=.12f+random()*.45f;
        }else if(fixture==1){
            x=(random()-.5f)*1.8f;y=(random()-.5f)*1.8f;
            z=.5f+random()*4.f;r=.5f+random()*1.8f;
        }else{
            // A single small face, then two exactly overlapping faces.
            x=0.f;y=0.f;z=2.f;r=fixture==2?.12f:.8f;
        }
        // Include triangles crossing the near and far planes.
        const float za=fixture>=2?z:(i%13==0?.04f:z),zb=fixture>=2?z:(i%17==0?12.f:z+.04f);
        points.push_back({x-r,y-r,za});
        points.push_back({x+r,y-r*.61f,zb});
        points.push_back({x+r*.17f,y+r,z});
    }
    scene.triangles=count;
    for(unsigned i=0;i<count;i+=64u)scene.blocks.push_back({i,(std::min)(64u,count-i)});
    D3D11_BUFFER_DESC b{};b.ByteWidth=UINT(points.size()*sizeof(Point));b.Usage=D3D11_USAGE_IMMUTABLE;
    b.BindFlags=D3D11_BIND_SHADER_RESOURCE;b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    D3D11_SUBRESOURCE_DATA data{};data.pSysMem=points.data();
    if(FAILED(d->CreateBuffer(&b,&data,&scene.vertices)))return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC s{};s.Format=DXGI_FORMAT_R32_TYPELESS;s.ViewDimension=D3D11_SRV_DIMENSION_BUFFEREX;
    s.BufferEx.NumElements=b.ByteWidth/4;s.BufferEx.Flags=D3D11_BUFFEREX_SRV_FLAG_RAW;
    return SUCCEEDED(d->CreateShaderResourceView(scene.vertices.Get(),&s,&scene.view));
}
bool run(m3d::genesis010::Visibility& visibility,ID3D11Device* d,ID3D11DeviceContext* c,
         const Scene& scene,unsigned samples,unsigned mode,unsigned overflow,
         std::vector<uint32_t>& depth,std::vector<uint32_t>& owner){
    m3d::genesis010::Params p{};
    p.forward[2]=1;p.right[0]=1;p.up[1]=1;
    p.dims[0]=65;p.dims[1]=49;p.dims[2]=scene.triangles;p.dims[3]=12;
    p.config[1]=mode;p.config[3]=8;
    p.projection[0]=1;p.projection[1]=65.f/49.f;p.projection[2]=.08f;p.projection[3]=10.f;
    p.options[0]=samples;
    if(overflow){p.options[2]=1;if(overflow==1)p.options[3]=2;}
    std::wstring error;
    if(!visibility.run(d,c,scene.view.Get(),nullptr,p,error,false,&scene.blocks) ||
       !visibility.read(c,depth,owner)){
        std::fwprintf(stderr,L"GEN mode %u failed: %ls\n",mode,error.c_str());return false;
    }
    return true;
}
}
int main(){
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> c;D3D_FEATURE_LEVEL level{};
    const HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,
        D3D11_SDK_VERSION,&d,&level,&c);
    if(FAILED(hr)||level<D3D_FEATURE_LEVEL_11_0){std::fprintf(stderr,"D3D11 WARP unavailable: %08lx\n",static_cast<unsigned long>(hr));return 1;}
    m3d::genesis010::Visibility visibility;
    unsigned cases=0;
    for(unsigned fixture=0;fixture<4;++fixture){
        Scene scene;if(!makeScene(d.Get(),fixture,scene))return 1;
        for(unsigned samples:{1u,2u,4u,8u}){
            std::vector<uint32_t> refDepth,refOwner;
            if(!run(visibility,d.Get(),c.Get(),scene,samples,4,false,refDepth,refOwner))return 1;
            size_t visible=0;for(auto id:refOwner)visible+=id!=0;
            if(!visible){std::fprintf(stderr,"Empty reference image\n");return 1;}
            for(unsigned mode:{28u,29u,30u})for(unsigned overflow:{0u,1u,2u}){
                if(overflow==2u&&mode!=30u)continue;
                std::vector<uint32_t> depth,owner;
                if(!run(visibility,d.Get(),c.Get(),scene,samples,mode,overflow,depth,owner))return 1;
                if(depth.size()!=refDepth.size()||owner.size()!=refOwner.size())return 1;
                size_t different=0,invalid=0;
                for(size_t i=0;i<depth.size();++i){
                    different+=(depth[i]!=refDepth[i]||owner[i]!=refOwner[i]);
                    invalid+=((depth[i]!=0)!=(owner[i]!=0));
                }
                std::printf("fixture=%u samples=%u mode=%u overflow=%d visible=%zu differences=%zu invalid=%zu\n",
                    fixture,samples,mode,int(overflow),visible,different,invalid);
                if(different||invalid)return 1;
                ++cases;
            }
        }
    }
    std::printf("GEN10/GEN17/GEN19 WARP parity: %u comparisons passed\n",cases);
    return 0;
}

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "m3d_ssr_shader.h"
#include "m3d_surface_effects_shader.h"
#include "m3d_directx11_raster_shader.h"
#include "m3d_genesis010_d3d11.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <string>

namespace {
bool compile(const char* source,size_t size,const char* entry,const char* profile,
             const D3D_SHADER_MACRO* macros=nullptr,UINT flags=0) {
    Microsoft::WRL::ComPtr<ID3DBlob> code,errors;
    const HRESULT hr=D3DCompile(source,size,entry,macros,nullptr,entry,profile,
        D3DCOMPILE_OPTIMIZATION_LEVEL3|flags,0,&code,&errors);
    if(FAILED(hr)){
        std::fprintf(stderr,"%s (%s) failed\n",entry,profile);
        if(errors)std::fprintf(stderr,"%.*s\n",int(errors->GetBufferSize()),
            static_cast<const char*>(errors->GetBufferPointer()));
        return false;
    }
    return true;
}
}
int main(){
    const D3D_SHADER_MACRO msaa[]={{"SSR_MSAA","1"},{nullptr,nullptr}};
    const char* ssr=m3d::ssr::shader;const size_t size=sizeof(m3d::ssr::shader)-1;
    if(!compile(ssr,size,"VS","vs_4_0") || !compile(ssr,size,"PS","ps_5_0") ||
       !compile(ssr,size,"PS","ps_5_0",msaa) ||
       !compile(ssr,size,"PSTemporal","ps_5_0") ||
       !compile(ssr,size,"PSTemporal","ps_5_0",msaa))return 1;
    const auto* fx=m3d::surfacefx::shader;const size_t fxSize=sizeof(m3d::surfacefx::shader)-1;
    const D3D_SHADER_MACRO fxMsaa[]={{"FX_MSAA","1"},{nullptr,nullptr}};
    if(!compile(fx,fxSize,"VS","vs_4_0"))return 1;
    for(const char* entry:{"PSAo","PSBright","PSBlur","PSComposite"})
        if(!compile(fx,fxSize,entry,"ps_5_0"))return 1;
    for(const char* entry:{"PSAo","PSComposite"})
        if(!compile(fx,fxSize,entry,"ps_5_0",fxMsaa))return 1;
    using namespace m3d::genesis010;
    for(const char* prefix:{"","#define GENESIS013_COST_PROFILE 1\n"}){
        const std::string h=std::string(prefix)+visibilityHlsl+optimizedHlslPart1+
            optimizedHlslPart2+m3d::genesis017::tilePreparedHlsl+m3d::genesis019::tilePrunedHlsl;
        for(const char* entry:{"Build","BuildGroup","Finish","Compact","TileHybrid","TileHybridPrepared","TileHybridPruned"})
            if(!compile(h.data(),h.size(),entry,"cs_5_0",nullptr,D3DCOMPILE_IEEE_STRICTNESS))return 1;
    }
    using namespace m3d::dx11::shaders::raster;
    const std::string raster=std::string(kShader)+kShadow005Continuation+kShadow005ContinuationB+
        kEscargotGpuShader+kShaderAfterEscargot+kShaderAfterEscargotB+kShaderPart2+kShaderPart2B;
    const D3D_SHADER_MACRO optimized[]={{"M3D_V17_OPTIMIZE_PIXELS","1"},
        {"M3D_V17_LIGHT_AABB_CULL","1"},{nullptr,nullptr}};
    if(!compile(raster.data(),raster.size(),"PSSsrMaterial","ps_4_0") ||
       !compile(raster.data(),raster.size(),"PSSsrMaterial","ps_4_0",optimized) ||
       !compile(raster.data(),raster.size(),"PSSsrHybridMaterial","ps_4_0") ||
       !compile(raster.data(),raster.size(),"PSSsrHybridMaterial","ps_4_0",optimized))return 1;
    return 0;
}

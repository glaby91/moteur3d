#include "m3d_dx11_atmosphere_shader.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <utility>
int main() {
    using Microsoft::WRL::ComPtr;
    using namespace m3d::dx11::shaders::atmosphere;
    const D3D_SHADER_MACRO msaa[]={{"ZATM_MSAA","1"},{nullptr,nullptr}};
    for(const D3D_SHADER_MACRO* macros:{static_cast<const D3D_SHADER_MACRO*>(nullptr),msaa}) {
        for(const auto& entry:{std::pair{"VS","vs_5_0"},std::pair{"CompositePS","ps_5_0"}}) {
            ComPtr<ID3DBlob> bytecode,errors;
            const auto result=D3DCompile(code,sizeof(code)-1,"warp_atmosphere_test",macros,nullptr,
                entry.first,entry.second,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&bytecode,&errors);
            if(FAILED(result)) {
                if(errors)std::fprintf(stderr,"%.*s",int(errors->GetBufferSize()),
                    static_cast<const char*>(errors->GetBufferPointer()));
                return 1;
            }
        }
    }
    return 0;
}

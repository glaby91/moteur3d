#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <wrl/client.h>
#include <filesystem>
#include <cstdio>
#include <string>
#include <initializer_list>
using Microsoft::WRL::ComPtr;
int wmain(int argc,wchar_t** argv) {
    if(argc!=2) {
        std::fwprintf(stderr,L"Usage: shader_check.exe shader.hlsl\n");
        return 2;
    }
    const std::filesystem::path file(argv[1]);
    struct Shape { const char* x; const char* y; UINT nx,ny; };
    const Shape shapes[]={{"8","8",8,8},{"16","4",16,4},{"32","2",32,2},
                          {"8","4",8,4},{"16","8",16,8}};
    for(const auto& shape:shapes) for(const char* entry:{"CSMain","CSIndirect"}) {
        const D3D_SHADER_MACRO macros[]={{"CSE_GPC_GROUP_X",shape.x},{"CSE_GPC_GROUP_Y",shape.y},{nullptr,nullptr}};
        ComPtr<ID3DBlob> bytecode,diagnostics;
        const HRESULT result=D3DCompileFromFile(file.c_str(),macros,
            D3D_COMPILE_STANDARD_FILE_INCLUDE,entry,"cs_5_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&bytecode,&diagnostics);
        if(diagnostics && diagnostics->GetBufferSize()>0)
            std::fprintf(stderr,"%s\n",
                         static_cast<const char*>(diagnostics->GetBufferPointer()));
        if(FAILED(result)||!bytecode||bytecode->GetBufferSize()==0) {
            std::fwprintf(stderr,L"V16 HLSL entry compile failed: %ls HRESULT 0x%08lX\n",
                          file.c_str(),static_cast<unsigned long>(result));
            return 1;
        }
        ComPtr<ID3D11ShaderReflection> reflection;
        if(FAILED(D3DReflect(bytecode->GetBufferPointer(),bytecode->GetBufferSize(),
                            __uuidof(ID3D11ShaderReflection),
                            reinterpret_cast<void**>(reflection.GetAddressOf()))))return 3;
        UINT x=0,y=0,z=0;
        reflection->GetThreadGroupSize(&x,&y,&z);
        if(x!=shape.nx||y!=shape.ny||z!=1)return 4;
        std::printf("PASS: HLSL %s SM5.0 %ux%u compiled (%zu bytes)\n",
                    entry,x,y,bytecode->GetBufferSize());
    }
    return 0;
}

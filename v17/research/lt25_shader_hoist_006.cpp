// Standalone Windows shader compiler comparison. No changes to the runtime shader.
#include "m3d_directx11_raster_shader.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
using Microsoft::WRL::ComPtr;
static void replaceOne(std::string& s,const std::string& a,const std::string& b){
    auto p=s.find(a);if(p==std::string::npos||s.find(a,p+a.size())!=std::string::npos)throw std::runtime_error("unexpected shader source");
    s.replace(p,a.size(),b);
}
static ComPtr<ID3DBlob> compile(const std::string& s,const char* stem){
    const D3D_SHADER_MACRO macros[]={{"M3D_V17_OPTIMIZE_PIXELS","1"},{"M3D_V17_LIGHT_AABB_CULL","1"},{nullptr,nullptr}};
    ComPtr<ID3DBlob> blob,errors,assembly;
    HRESULT hr=D3DCompile(s.data(),s.size(),"lt25_research",macros,nullptr,"PSMain","ps_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&errors);
    if(errors)std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()),errors->GetBufferSize());
    if(FAILED(hr))throw std::runtime_error("D3DCompile failed");
    if(FAILED(D3DDisassemble(blob->GetBufferPointer(),blob->GetBufferSize(),0,nullptr,&assembly)))throw std::runtime_error("D3DDisassemble failed");
    std::ofstream out(std::string(stem)+".asm",std::ios::binary);
    out.write(static_cast<const char*>(assembly->GetBufferPointer()),assembly->GetBufferSize());
    if(!out)throw std::runtime_error("assembly write failed");
    std::cout<<stem<<" bytes="<<blob->GetBufferSize()<<"\n";
    return blob;
}
int main(){
    using namespace m3d::dx11::shaders::raster;
    try{
        std::string reference=std::string("#define CSE_LT25_MAIN_012 1\n")+kShader+kShadow005Continuation+kEscargotGpuShader+kShaderAfterEscargot+kShaderPart2;
        auto candidate=reference;
        replaceOne(candidate,"    uint lightFirst,lightCandidates;\n    bool indexed=zMemoryLightRange",
            "    const float pointPower=(authoredRaster&16u)!=0u?specularPower:clamp(specularPower,8.0,120.0);\n"
            "    const float pointStrength=(authoredRaster&8u)!=0u?materialSpecular[i.mat].x:max(materialSpecular[i.mat].x,.035);\n"
            "    const float pointFresnel=(0.88+0.22*fresnel);\n"
            "    uint lightFirst,lightCandidates;\n    bool indexed=zMemoryLightRange");
        replaceOne(candidate,"                    float pointPower=(authoredRaster&16u)!=0u?specularPower:clamp(specularPower,8.0,120.0);\n","");
        replaceOne(candidate,"*((authoredRaster&8u)!=0u?materialSpecular[i.mat].x:max(materialSpecular[i.mat].x,.035))","*pointStrength");
        replaceOne(candidate,"color += specTint*lightColorIntensity[l].rgb*pointSpec\n                        *(0.88+0.22*fresnel);","color += specTint*lightColorIntensity[l].rgb*pointSpec\n                        *pointFresnel;");
        auto a=compile(reference,"reference"),b=compile(candidate,"hoist");
        bool same=a->GetBufferSize()==b->GetBufferSize()&&std::memcmp(a->GetBufferPointer(),b->GetBufferPointer(),a->GetBufferSize())==0;
        std::cout<<"bytecode_identical="<<same<<"\n";
        // Different bytecode is not proof of speedup or parity.
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}

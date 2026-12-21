// Real Vulkan GPU offscreen smoke to run on HD620; CI compiles it without requiring a Vulkan ICD.
#include "m3d_engine.h"
#include "../escargot_spirv/plan_session.h"
#include <QImage>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <iostream>

namespace {
constexpr int skipNoVulkanDevice=77;
bool missingVulkanRuntimeOrDevice(const std::wstring& error){
    return error.find(L"Vulkan runtime vulkan-1.dll unavailable")!=std::wstring::npos||
           error.find(L"No Vulkan GPU/driver installed")!=std::wstring::npos||
           error.find(L"No hardware GPU exposing Vulkan API")!=std::wstring::npos;
}
}

int main(int argc,char**argv){
    using namespace m3d;
    const int w=320,h=180;
    Scene scene;
    scene.mat.resize(2);
    scene.mat[0].name="test_surface";
    ColorLevel img;img.size=4;img.p.resize(16,0x00e02020u);
    scene.mat[0].colorMip.push_back(std::move(img));
    scene.mat[1].name="test_reflection_source";
    ColorLevel sourceImg;sourceImg.size=4;sourceImg.p.resize(16,0x0020e020u);
    scene.mat[1].colorMip.push_back(std::move(sourceImg));
    Obj o{};o.kind=Kind::Triangle;o.mat=0;
    o.a={-1.f,0.f,-2.f};o.b={1.f,0.f,-2.f};o.c={0.f,2.f,-2.f};
    o.n0=o.n1=o.n2={0.f,0.f,1.f};
    o.uv0={0.f,0.f,0.f};o.uv1={1.f,0.f,0.f};o.uv2={.5f,1.f,0.f};
    o.mn={-1.f,0.f,-2.f};o.mx={1.f,2.f,-2.f};
    scene.obj.push_back(o);
    scene.gpuCacheIdentity=0x13579u;
    Camera c{};c.eye={0.f,1.f,2.f};c.f={0.f,0.f,-1.f};c.r={1.f,0.f,0.f};
    c.u={0.f,1.f,0.f};c.aspect=float(w)/h;c.tanHalf=.7f;
    ShadowMap sm{};sm.size=1;sm.d={1e9f};
    std::vector<uint32_t> pixels;
    Stats stats{};std::wstring error;
    if(!renderVulkanPreview(scene,sm,c,w,h,pixels,stats,error)){
        if(missingVulkanRuntimeOrDevice(error)){
            std::wcerr<<L"SKIP Vulkan GPU smoke: "<<error<<L"\n";
            return skipNoVulkanDevice;
        }
        std::wcerr<<L"Vulkan renderer failed: "<<error<<L"\n";return 2;
    }
    // A single opaque triangle must be submitted twice: Z-only + shaded.
    if(pixels.size()!=size_t(w*h)||!stats.gpu||stats.gpuDrawCalls!=3){
        std::cerr<<"Expected three Vulkan calls (sky, Z-prepass, shaded); got "
                 <<stats.gpuDrawCalls<<"\n";return 3;
    }
    bool nonBackground=false;
    const auto ref=pixels.front();
    for(auto p:pixels)if(p!=ref){nonBackground=true;break;}
    if(!nonBackground){std::cerr<<"Render is flat / no visible triangles\n";return 4;}
    // Exercise the opt-in resident/compositor Vulkan path, not only ordinary raster.
    Scene opticalScene;
    opticalScene.mat=scene.mat;
    opticalScene.mat[0].surfaceAuthored=true;
    opticalScene.mat[0].waterSurface=true;
    opticalScene.mat[0].transmissionPercent=100;
    auto triangleAt=[](float x0,float x1,float y0,float y1,float z,uint32_t material){
        Obj t{};t.kind=Kind::Triangle;t.mat=material;
        t.a={x0,y0,z};t.b={x1,y0,z};t.c={(x0+x1)*.5f,y1,z};
        const V normal=material==0u?V{0.f,1.f,0.f}:V{0.f,0.f,1.f};
        t.n0=t.n1=t.n2=normal;
        t.uv0={0.f,0.f,0.f};t.uv1={1.f,0.f,0.f};t.uv2={.5f,1.f,0.f};
        t.mn={x0,y0,z};t.mx={x1,y1,z};
        return t;
    };
    opticalScene.obj.push_back(triangleAt(-8.f,8.f,-8.f,8.f,-2.f,0u)); // receiver plane
    opticalScene.obj.push_back(triangleAt(2.2f,3.2f,.5f,1.5f,0.f,1u)); // front-side source; its mirror is in view
    opticalScene.escargotReceiverIds={1u,0u};
    opticalScene.gpuCacheIdentity=0x24680u;

    EscargotPacketBuild opticalPacket;
    opticalPacket.projectedKey=1u;
    opticalPacket.rasterProjected=true;
    opticalPacket.resident.enabled=true;
    opticalPacket.resident.blocks.push_back({1u,1u});
    EscargotProjectedRange range{};
    range.receiver=1u;range.first=0u;range.transparent=3u;
    range.x=0;range.y=0;range.w=w;range.h=h;range.resolutionPercent=75u;
    range.blockFirst=0u;range.blockOpaque=0u;range.blockTransparent=1u;
    opticalPacket.projectedRanges.push_back(range);
    opticalPacket.data.assign(16u,0.f);
    opticalPacket.data[0]=1.f;
    opticalPacket.data[8]=1.f;
    opticalPacket.data[11]=1.f;
    opticalPacket.data[12]=-2.f;

    // R049: sharing immutable source geometry must preserve every draw block
    // and every decoded vertex byte, including duplicates in different mirrors.
    {
        auto repeated=opticalPacket;
        repeated.resident.blocks={{1u,1u},{0u,2u},{1u,1u},{0u,2u}};
        using namespace m3d::vulkan::escargotSpirv;
        std::vector<SourceVertex> baseline,compact;
        std::vector<EscargotResidentBlock> oldBlocks,newBlocks;
        std::string packError;
        if(!buildResidentGeometry(opticalScene,repeated,baseline,oldBlocks,packError,false)||
           !buildResidentGeometry(opticalScene,repeated,compact,newBlocks,packError,true)||
           compact.size()!=9u||baseline.size()!=18u||oldBlocks.size()!=newBlocks.size()){
            std::cerr<<"R049 resident packing size mismatch: "<<packError<<"\n";return 10;
        }
        for(size_t i=0;i<oldBlocks.size();++i){
            if(oldBlocks[i].count!=newBlocks[i].count||
               std::memcmp(baseline.data()+3u*oldBlocks[i].first,compact.data()+3u*newBlocks[i].first,
                           size_t(oldBlocks[i].count)*3u*sizeof(SourceVertex))!=0){
                std::cerr<<"R049 resident packing bytes changed\n";return 11;
            }
        }
        std::vector<EscargotResidentBlock> ordered,scratch;
        for(uint32_t i=0;i<4096u;++i)ordered.push_back({i,1u+(i*17u)%32u});
        auto expected=ordered;
        std::stable_sort(expected.begin(),expected.end(),[](const auto& a,const auto& b){
            return escargotResidentWidth(a.count)<escargotResidentWidth(b.count);
        });
        m3d::escargot::projected::stableResidentWidthSort(ordered,scratch);
        for(size_t i=0;i<expected.size();++i)if(ordered[i].first!=expected[i].first||ordered[i].count!=expected[i].count){
            std::cerr<<"R049 stable bucket changed draw order\n";return 12;
        }
        std::cout<<"PASS R049 resident packing parity and exact stable width sorting\n";
    }

    std::vector<uint32_t> referencePixels;
    Stats referenceStats{};
    std::wstring referenceError;
    if(!renderVulkanPreview(opticalScene,sm,c,w,h,referencePixels,referenceStats,referenceError)){
        std::wcerr<<L"Vulkan reference render failed: "<<referenceError<<L"\\n";
        releaseVulkanPreviewForCurrentThread();return 5;
    }
    std::vector<uint32_t> opticalPixels;
    Stats opticalStats{};
    std::wstring opticalError;
    if(!renderVulkanEscargotSpirvPreview(opticalScene,sm,c,w,h,opticalPacket,
                                          opticalPixels,opticalStats,opticalError)){
        std::wcerr<<L"Z-Escargot-SPIR-V Vulkan renderer failed: "<<opticalError<<L"\\n";
        releaseVulkanPreviewForCurrentThread();return 6;
    }
    if(opticalPixels.size()!=size_t(w*h)||!opticalStats.gpu||
       opticalStats.gpuDrawCalls<=stats.gpuDrawCalls){
        std::cerr<<"Z-Escargot-SPIR-V pass did not submit Vulkan GPU work\\n";
        releaseVulkanPreviewForCurrentThread();return 7;
    }
    size_t reflectedPixels=0;uint64_t reflectedDelta=0;
    for(size_t i=0;i<opticalPixels.size()&&i<referencePixels.size();++i){
        const uint32_t a=opticalPixels[i],b=referencePixels[i];
        uint32_t delta=0;
        for(uint32_t shift:{0u,8u,16u}){
            const uint32_t ca=(a>>shift)&0xffu,cb=(b>>shift)&0xffu;
            delta+=ca>cb?ca-cb:cb-ca;
        }
        if(delta){++reflectedPixels;reflectedDelta+=delta;}
    }
    if(reflectedPixels<8u||reflectedDelta<10000u){
        std::cerr<<"Z-Escargot-SPIR-V transparent-water reflection is missing or too faint (pixels="
                 <<reflectedPixels<<", delta="<<reflectedDelta<<")\\n";
        releaseVulkanPreviewForCurrentThread();return 8;
    }
    releaseVulkanPreviewForCurrentThread();
    std::cout<<"PASS Z-Escargot-SPIR-V visible transparent-water reflection pixels="
             <<reflectedPixels<<" delta="<<reflectedDelta<<"\\n";

    if(argc>=2){
        QImage out(w,h,QImage::Format_ARGB32);
        memcpy(out.bits(),opticalPixels.data(),opticalPixels.size()*sizeof(uint32_t));
        if(!out.save(QString::fromLocal8Bit(argv[1])))return 5;
    }
    std::cout<<"PASS Vulkan hardware GPU raster "<<w<<"x"<<h
             <<" draw_ms="<<stats.gpuDrawMs<<" total_ms="<<stats.ms<<"\n";
    return 0;
}

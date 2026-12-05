#include "backend_capabilities.h"
#include <iostream>
#include <string_view>
#include <vector>

using namespace cse::backends::capability;
namespace {
unsigned checks=0;
#define CHECK(expr) do{if(!(expr)){std::cerr<<"FAIL line "<<__LINE__<<": " #expr "\n";return 1;}++checks;}while(false)

Profile base(std::string_view key,uint32_t features,uint8_t shadows,
             uint32_t textures,uint32_t maxDimension){
    Profile p;p.key=key;p.supportedFeatures=features;p.preferredFeatures=features;
    p.supportedShadowFormats=shadows;p.supportedTextureFormats=textures;
    p.maxRenderWidth=maxDimension;p.maxRenderHeight=maxDimension;
    if(features&Compute){p.maxWorkgroupX=1024;p.maxWorkgroupY=1024;p.preferredWorkgroupX=8;p.preferredWorkgroupY=8;}
    return p;
}
bool same(const Plan& a,const Plan& b){
    return a.ok==b.ok&&a.error==b.error&&a.width==b.width&&a.height==b.height&&
        a.preferredFeatures==b.preferredFeatures&&
        a.resolutionReduced==b.resolutionReduced&&a.rayTracing==b.rayTracing&&
        a.rayTracingFallback==b.rayTracingFallback&&a.shadows==b.shadows&&
        a.shadowFallback==b.shadowFallback&&a.shadowPrecisionReduced==b.shadowPrecisionReduced&&
        a.shadowFormat==b.shadowFormat&&a.textureFormat==b.textureFormat&&
        a.textureFallback==b.textureFallback&&a.workgroupX==b.workgroupX&&a.workgroupY==b.workgroupY;
}
uint32_t next(uint32_t& s){s^=s<<13;s^=s>>17;s^=s<<5;return s;}
}

int main(){
    const uint8_t u8=shadowFormatBit(ShadowFormat::UNorm8);
    const uint8_t u16=shadowFormatBit(ShadowFormat::UNorm16);
    const uint8_t f16=shadowFormatBit(ShadowFormat::Float16);
    const uint8_t f32=shadowFormatBit(ShadowFormat::Float32);
    const uint32_t rgba=textureFormatBit(TextureFormat::RGBA8);
    const uint32_t etc2=textureFormatBit(TextureFormat::ETC2);
    const uint32_t bc7=textureFormatBit(TextureFormat::BC7);

    // Synthetic profiles exercise policy only; none represents a measured GPU.
    auto limited=base("synthetic-8bit-compute",Raster|Compute,u8,rgba,2048);
    limited.preferredShadowFormat=ShadowFormat::UNorm8;
    limited.texturePreferenceOrder[0]=TextureFormat::RGBA8;limited.texturePreferenceCount=1;
    limited.maxWorkgroupX=8;limited.maxWorkgroupY=8;
    limited.preferredWorkgroupX=32;limited.preferredWorkgroupY=16;

    auto vk=base("synthetic-vulkan-raster",Raster|Compute,u16|f16|f32,rgba|etc2,4096);
    vk.preferredShadowFormat=ShadowFormat::UNorm16;
    vk.texturePreferenceOrder[0]=TextureFormat::ETC2;vk.texturePreferenceOrder[1]=TextureFormat::RGBA8;
    vk.texturePreferenceCount=2;vk.preferredWorkgroupX=8;vk.preferredWorkgroupY=8;

    auto gpu=base("synthetic-gpu-rt",Raster|Compute|RayTracing|Float16Arithmetic|Float32Arithmetic,
                  u16|f16|f32,rgba|bc7,8192);
    gpu.preferredShadowFormat=ShadowFormat::Float16;
    gpu.texturePreferenceOrder[0]=TextureFormat::BC7;gpu.texturePreferenceOrder[1]=TextureFormat::RGBA8;
    gpu.texturePreferenceCount=2;gpu.preferredWorkgroupX=16;gpu.preferredWorkgroupY=8;

    auto cpu=base("synthetic-cpu",Raster,f32,rgba,4096);
    cpu.preferredShadowFormat=ShadowFormat::Float32;
    cpu.texturePreferenceOrder[0]=TextureFormat::RGBA8;cpu.texturePreferenceCount=1;

    CHECK(validProfile(limited));CHECK(validProfile(vk));CHECK(validProfile(gpu));CHECK(validProfile(cpu));

    Request req;req.width=3840;req.height=2160;req.wantRayTracing=true;
    req.minimumShadowBits=16;req.preferCompressedTextures=true;
    const auto constrained=resolve(limited,req);
    CHECK(constrained.ok);CHECK(!constrained.rayTracing&&constrained.rayTracingFallback);
    CHECK(constrained.width==2048&&constrained.height==1152&&constrained.resolutionReduced);
    CHECK(constrained.shadows&&constrained.shadowFormat==ShadowFormat::UNorm8);
    CHECK(constrained.shadowPrecisionReduced&&constrained.shadowFallback);
    CHECK(constrained.textureFormat==TextureFormat::RGBA8&&constrained.textureFallback);
    CHECK(constrained.workgroupX==8&&constrained.workgroupY==8);

    req.requireRayTracing=true;
    CHECK(resolve(limited,req).error==Error::RayTracingUnsupported);
    req.requireRayTracing=false;req.requireShadows=true;
    CHECK(resolve(limited,req).error==Error::ShadowPrecisionUnavailable);
    req.requireShadows=false;req.minimumShadowBits=8;req.requireCompressedTextures=true;
    CHECK(resolve(limited,req).error==Error::CompressedTextureUnsupported);

    req.width=2560;req.height=1440;req.minimumShadowBits=16;req.requireCompressedTextures=false;
    const auto vkPlan=resolve(vk,req);
    CHECK(vkPlan.ok&&vkPlan.width==2560&&vkPlan.height==1440);
    CHECK(vkPlan.shadowFormat==ShadowFormat::UNorm16&&!vkPlan.shadowPrecisionReduced);
    CHECK(vkPlan.textureFormat==TextureFormat::ETC2&&compressed(vkPlan.textureFormat));
    CHECK(!vkPlan.rayTracing&&vkPlan.rayTracingFallback);

    req.wantRayTracing=false;req.minimumShadowBits=16;req.width=7680;req.height=4320;
    const auto gpuPlan=resolve(gpu,req);
    CHECK(gpuPlan.ok&&gpuPlan.width==7680&&gpuPlan.height==4320);
    CHECK(gpuPlan.shadowFormat==ShadowFormat::Float16);
    CHECK(gpuPlan.textureFormat==TextureFormat::BC7&&compressed(gpuPlan.textureFormat));
    CHECK(gpuPlan.workgroupX==16&&gpuPlan.workgroupY==8);
    const auto cpuPlan=resolve(cpu,req);
    CHECK(cpuPlan.ok&&cpuPlan.workgroupX==0&&cpuPlan.workgroupY==0);
    CHECK(cpuPlan.textureFormat==TextureFormat::RGBA8);

    auto asymmetric=vk;asymmetric.maxRenderWidth=2048;asymmetric.maxRenderHeight=1024;
    Request wide;wide.width=3840;wide.height=2160;wide.minimumShadowBits=16;
    const auto asymmetricPlan=resolve(asymmetric,wide);
    CHECK(asymmetricPlan.ok&&asymmetricPlan.width<=2048&&asymmetricPlan.height<=1024);
    CHECK(asymmetricPlan.resolutionReduced&&asymmetricPlan.height==1024);
    auto noShadows=cpu;noShadows.supportedShadowFormats=0;noShadows.preferredShadowFormat=ShadowFormat::None;
    Request optionalShadow;optionalShadow.wantShadows=true;optionalShadow.requireShadows=false;
    const auto noShadowPlan=resolve(noShadows,optionalShadow);
    CHECK(noShadowPlan.ok&&!noShadowPlan.shadows&&noShadowPlan.shadowFallback);

    Profile bad=limited;bad.preferredFeatures|=RayTracing;
    CHECK(!validProfile(bad));
    bad=limited;bad.texturePreferenceOrder[1]=bad.texturePreferenceOrder[0];bad.texturePreferenceCount=2;
    CHECK(!validProfile(bad));
    Request badRequest=req;badRequest.width=0;
    CHECK(resolve(vk,badRequest).error==Error::InvalidRequest);
    badRequest=req;badRequest.requireShadows=true;badRequest.wantShadows=false;
    CHECK(resolve(vk,badRequest).error==Error::InvalidRequest);

    std::vector<Profile> profiles{limited,vk,gpu,cpu};
    uint32_t seed=0x5EED2026u;
    uint32_t skippedUnsupportedRayRequests=0,reducedResolutions=0;
    uint32_t shadowPrecisionFallbacks=0,textureCompressionFallbacks=0,clampedWorkgroups=0;
    uint32_t unsupportedFormatSelections=0;
    constexpr unsigned rounds=1000;
    for(unsigned i=0;i<rounds;++i){
        for(const auto& p:profiles){
            Request r;
            r.width=1+(next(seed)%16384);r.height=1+(next(seed)%16384);
            r.wantRayTracing=(next(seed)&1u)!=0;
            r.minimumShadowBits=(next(seed)%4u)*8u;
            r.preferCompressedTextures=(next(seed)&1u)!=0;
            r.requireTextures=true;
            const auto a=resolve(p,r),b=resolve(p,r);
            CHECK(a.ok&&same(a,b));
            CHECK(a.width&&a.height&&a.width<=p.maxRenderWidth&&a.height<=p.maxRenderHeight);
            CHECK(!a.rayTracing||supports(p,RayTracing));
            CHECK(supports(p,a.textureFormat));
            CHECK(!a.shadows||supports(p,a.shadowFormat));
            if(a.shadows&&shadowFormatBits(a.shadowFormat)<r.minimumShadowBits)CHECK(a.shadowPrecisionReduced);
            if(supports(p,Compute))CHECK(a.workgroupX&&a.workgroupY&&a.workgroupX<=p.maxWorkgroupX&&a.workgroupY<=p.maxWorkgroupY);
            if(a.rayTracingFallback)++skippedUnsupportedRayRequests;
            if(a.resolutionReduced)++reducedResolutions;
            if(a.shadowFallback||a.shadowPrecisionReduced)++shadowPrecisionFallbacks;
            if(a.textureFallback)++textureCompressionFallbacks;
            if(supports(p,Compute)&&(p.preferredWorkgroupX>p.maxWorkgroupX||p.preferredWorkgroupY>p.maxWorkgroupY))++clampedWorkgroups;
            if((a.rayTracing&&!supports(p,RayTracing))||
               (a.shadows&&!supports(p,a.shadowFormat))||!supports(p,a.textureFormat))++unsupportedFormatSelections;
            ++checks; // successful request also counts as a simulated profile resolution
        }
    }
    std::cout<<"{\"status\":\"pass\",\"passes\":"<<rounds
             <<",\"profiles\":"<<profiles.size()<<",\"requests_simulated\":"<<rounds*profiles.size()
             <<",\"checks\":"<<checks<<",\"seed\":1592598566"
             <<",\"unsupported_ray_requests_skipped\":"<<skippedUnsupportedRayRequests
             <<",\"resolution_reductions\":"<<reducedResolutions
             <<",\"shadow_precision_fallbacks\":"<<shadowPrecisionFallbacks
             <<",\"texture_compression_fallbacks\":"<<textureCompressionFallbacks
             <<",\"workgroup_clamps\":"<<clampedWorkgroups
             <<",\"unsupported_format_selections\":"<<unsupportedFormatSelections
             <<",\"hardware_benchmark\":false}\n";
    return 0;
}

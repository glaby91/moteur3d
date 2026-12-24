#include "../engine/render/function_profile.h"
#include "moteur3d_v17_render.h"
#include "backends/owned_pixel_image.h"

#include <algorithm>
#include <cstring>
#include <thread>
#include <utility>

namespace cse::v17render {

BackendResult renderCpu(const Request& request,const m3d::Camera& camera,
                        const m3d::ShadowMap& shadow,bool shadowReused){
    cse::warp::profile::Scope functionTiming(cse::warp::profile::Stage::CpuRender);
    (void)shadowReused; // All legacy CPU backend IDs now share this same integrator.
    BackendResult result;
    if(!isCpu(request.backend)){
        result.reason=L"Invalid backend routed to the CPU PBR + GI renderer.";
        return result;
    }
    if(!request.scene||!request.serial||
       !m3d::validCpuPbrWorkload(request.width,request.height,request.sampleCount)){
        result.reason=L"CPU PBR + GI workload exceeds the supported resolution or sample limits.";
        return result;
    }
    const auto& scene=request.scene->renderScene;
    const unsigned maxBounces=m3d::clampCpuPathBounces(request.maxBounces);
    const unsigned workers=std::max(1u,std::min(8u,std::thread::hardware_concurrency()));
    std::vector<m3d::V> hdrAccum;
    unsigned completed=0;
    double totalMs=0.0;
    while(completed<request.sampleCount){
        if(request.serial->load()!=request.generation){
            result.cancelled=true;
            return result;
        }
        const unsigned batch=request.progressive
            ?std::min(std::max(1u,completed),request.sampleCount-completed)
            :request.sampleCount-completed;
        const auto pass=[&] {
            cse::warp::profile::Scope timing(cse::warp::profile::Stage::CpuIntegrate);
            return m3d::renderGiAccumulatePass(scene,shadow,camera,
            request.width,request.height,hdrAccum,result.pixels,completed,batch,workers,
            *request.serial,request.generation,maxBounces);
        }();
        if(request.serial->load()!=request.generation){
            result.cancelled=true;
            return result;
        }
        completed+=batch;
        totalMs+=pass.ms;
        result.stats.rays+=pass.rays;
        result.stats.tests+=pass.tests;
        result.stats.aabb+=pass.aabb;
        result.stats.nodes+=pass.nodes;
        result.stats.hits+=pass.hits;
        result.stats.sky+=pass.sky;
        result.stats.texels+=pass.texels;
        result.stats.depthReads+=pass.depthReads;
        result.stats.shadowRays+=pass.shadowRays;
        result.stats.simdRayPackets+=pass.simdRayPackets;
        result.stats.simdTrianglePackets+=pass.simdTrianglePackets;
        result.stats.simdTextureSamples+=pass.simdTextureSamples;
        result.stats.simdLightBatches+=pass.simdLightBatches;
        result.stats.primarySamples+=pass.primarySamples;
        result.stats.postMs+=pass.postMs;
        result.stats.shadowMs+=pass.shadowMs;
        result.stats.threads=pass.threads;
        result.stats.avx2=pass.avx2;
        result.stats.ms=totalMs;

        if(result.pixels.size()!=size_t(request.width)*size_t(request.height)){
            result.reason=L"CPU PBR + GI: incomplete pixel buffer before postprocessing.";
            return result;
        }
        const bool finalFrame=completed==request.sampleCount;
        if(!finalFrame&&!request.publishProgressiveFrame)continue;
        cse::warp::profile::Scope postTiming(cse::warp::profile::Stage::CpuPost);
        std::vector<uint32_t> filtered;
        const std::vector<uint32_t>* display=&result.pixels;
        if(request.denoise&&completed>=4){
            filtered=m3d::denoiseBilateral(*display,request.width,request.height,workers);
            display=&filtered;
        }
        if(request.edgeAA){
            filtered=m3d::antialiasEdges4(*display,request.width,request.height,4,false);
            display=&filtered;
        }
        if(display->size()!=size_t(request.width)*size_t(request.height)){
            result.reason=L"CPU PBR + GI: incomplete pixel buffer.";
            return result;
        }
        // Filtered frames own their storage; raw intermediate progressive
        // frames must retain result.pixels for the next accumulation pass.
        QImage image;
        if(display==&filtered)image=takePixelImage(std::move(filtered),request.width,request.height);
        else if(finalFrame)image=takePixelImage(std::move(result.pixels),request.width,request.height);
        else {
            image=QImage(request.width,request.height,QImage::Format_ARGB32);
            if(!image.isNull())for(int y=0;y<request.height;++y)
                std::memcpy(image.scanLine(y),display->data()+size_t(y)*request.width,size_t(request.width)*4);
        }
        if(image.isNull()){
            result.reason=L"CPU PBR + GI: image allocation failed.";
            return result;
        }
        if(!finalFrame){
            if(request.publishProgressiveFrame)
                request.publishProgressiveFrame(std::move(image),completed,
                    request.sampleCount,request.width,request.height);
        }else{
            result.image=std::move(image);
        }
    }
    result.renderer=QStringLiteral("CPU PBR + GI unifié — %1 rebonds, %2 spp, HDR%3 — %4×%5")
        .arg(maxBounces).arg(request.sampleCount)
        .arg(request.denoise?QStringLiteral(", débruité"):QString())
        .arg(request.width).arg(request.height);
    result.milliseconds=totalMs;
    result.ok=true;
    return result;
}

} // namespace cse::v17render

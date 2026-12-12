#pragma once
// Physics / lighting: bounded asynchronous shadow generation.
// Included by the render adapter; backend consumers see immutable full maps.
// Spatial publication is deliberately not enabled until GPU sampling supports
// independent projection generations and tile borders.
#include "../moteur3d_v17_render.h"
#include "../weather/solar_cycle.h"
#include <QDateTime>
#include <QFile>
#include <QIODevice>
#include <chrono>
#include <cmath>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace cse::v17render::physics {
inline std::shared_ptr<const m3d::ShadowMap> acquireShadow(
    const Request& request,double* buildMilliseconds,bool profileRasterBuild,bool* reused,Result* result){
    if(buildMilliseconds)*buildMilliseconds=0.0;
    if(reused)*reused=false;
    if(!request.shadowCache||!request.scene)return {};
    auto& cache=*request.shadowCache;
    std::lock_guard<std::mutex> lock(cache.mutex);
    const auto& renderScene=request.scene->renderScene;
    const auto revision=renderScene.gpuCacheRevision;
    const bool legacyPrefetch=request.lt2PrepEnabled&&isLumaTrace(request.backend)&&request.directPresent;
    const bool async=legacyPrefetch||request.asyncShadowUpdates;
    const bool canDefer=request.asyncShadowUpdates&&cache.shadow&&cache.scene.lock()==request.scene&&cache.contentRevision==revision;
    // Keep at most one alternate immutable map and one in-flight job.
    // Only cold/invalidated scenes may wait for an exact map. Warm updates never wait.
    if(cache.prefetch.valid()){
        const bool needed=async&&cache.pendingKey.matches(request.scene,request.shadowHour,revision);
        if((needed&&!canDefer)||cache.prefetch.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            const auto start=std::chrono::steady_clock::now();
            try{
                auto entry=cache.prefetch.get();
                if(entry.shadow&&entry.scene.lock()==request.scene&&entry.revision==revision){
                    cache.alternate=std::move(entry);
                    if(needed&&result){result->shadowPrefetchHit=true;result->shadowPrefetchComputeMs=cache.alternate.computeMs;
                        result->shadowPrefetchWaitMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();}
                }
            }catch(...){ /* exact normal build below */ }
            cache.pendingKey={};
        }
    }
    const auto launchPrefetch=[&](float h){
        if(!async||!std::isfinite(h)||h<0.f||h>=24.f||cache.prefetch.valid()||
           (cache.shadow&&cache.scene.lock()==request.scene&&cache.contentRevision==revision&&cache.hour==h)||
           (cache.alternate.shadow&&cache.alternate.matches(request.scene,h,revision)))return;
        const auto scene=request.scene;
        const auto solar=cse::weather::solarMotion(h,scene->solarPolicy);
        cache.pendingKey={scene,{},h,revision,0};
        try{
            cache.prefetch=std::async(std::launch::async,[scene,h,revision,solar]{
#ifdef _WIN32
                SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
#endif
                const auto started=std::chrono::steady_clock::now();
                m3d::Stats st;
                auto map=std::make_shared<m3d::ShadowMap>(m3d::buildShadowLimited(scene->renderScene,st,
                    m3d::V{solar.east,solar.up,solar.north},1));
                m3d::stampImmutableShadow(*map);
                return ShadowEntry{scene,std::move(map),h,revision,std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now()-started).count()};
            });
        }catch(...){cache.pendingKey={};}
    };
    if(cache.scene.lock()==request.scene&&cache.hour==request.shadowHour&&cache.contentRevision==revision&&cache.shadow){
        if(reused)*reused=true;launchPrefetch(request.shadowPrefetchHour);return cache.shadow;
    }
    // During an accelerated cycle, a completed intermediate generation is
    // preferable to indefinitely retaining the original map. Never reuse
    // another scene/revision. Exact requests outside animation stay exact.
    if(async&&cache.alternate.shadow&&
       (cache.alternate.matches(request.scene,request.shadowHour,revision)||
        (canDefer&&cache.alternate.scene.lock()==request.scene&&
         cache.alternate.revision==revision&&cache.alternate.hour!=cache.hour&&
         std::abs(std::remainder(cache.alternate.hour-request.shadowHour,24.f))<
         std::abs(std::remainder(cache.hour-request.shadowHour,24.f))))){
        auto entry=std::move(cache.alternate);
        cache.alternate={cache.scene,cache.shadow,cache.hour,cache.contentRevision,0};
        cache.scene=request.scene;cache.hour=request.shadowHour;cache.contentRevision=revision;cache.shadow=std::move(entry.shadow);
        if(reused)*reused=true;
        if(result){result->shadowPrefetchHit=true;result->shadowPrefetchComputeMs=entry.computeMs;}
        launchPrefetch(cache.hour==request.shadowHour?request.shadowPrefetchHour:request.shadowHour);return cache.shadow;
    }

    // Never wait for a replacement while a coherent same-scene map exists.
    // Keep its projection and all depth/edge data together until publication.
    if(canDefer){
        launchPrefetch(request.shadowHour);
        if(reused)*reused=true;
        return cache.shadow;
    }

    m3d::Stats shadowStats;
    const auto start=std::chrono::steady_clock::now();
    const auto solar=cse::weather::solarMotion(request.shadowHour,request.scene->solarPolicy);
    auto shadow=std::make_shared<m3d::ShadowMap>(
        m3d::buildShadow(renderScene,shadowStats,m3d::V{solar.east,solar.up,solar.north}));
    m3d::stampImmutableShadow(*shadow);
    const double elapsed=std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now()-start).count();
    if(buildMilliseconds)*buildMilliseconds=elapsed;

    if(profileRasterBuild){
        const QByteArray profilePath=qgetenv("CSE_WARP_VK_SHADOW_PROFILE");
        if(!profilePath.isEmpty()){
            QFile log(QString::fromLocal8Bit(profilePath));
            if(log.open(QIODevice::WriteOnly|QIODevice::Append|QIODevice::Text)){
                const QString backend=isVulkan(request.backend)
                    ?QStringLiteral("Vulkan"):QStringLiteral("DX11");
                const QString line=QStringLiteral(
                    "%1,shadow_build_ms=%2,solar_hour=%3,shadow_bin=%4,backend=%5\n")
                    .arg(QDateTime::currentMSecsSinceEpoch())
                    .arg(elapsed,0,'f',3)
                    .arg(request.renderHour,0,'f',5)
                    .arg(request.shadowHour,0,'f',2)
                    .arg(backend);
                log.write(line.toUtf8());
            }
        }
    }
    if(async&&cache.scene.lock()==request.scene&&cache.contentRevision==revision&&cache.shadow)
        cache.alternate={cache.scene,cache.shadow,cache.hour,cache.contentRevision,0};
    cache.scene=request.scene;
    cache.hour=request.shadowHour;
    cache.contentRevision=renderScene.gpuCacheRevision;
    cache.shadow=shadow;
    launchPrefetch(request.shadowPrefetchHour);
    return shadow;
}

}

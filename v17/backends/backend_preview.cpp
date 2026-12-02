// Experimental native preview module. Public ABI only exposes fixed-width C
// structures; Qt and legacy scene/runtime types remain private to this library.
#include "backend_abi.h"
#include "backend_policy.h"
#include "../moteur3d_v17_render.h"
#include "../weather/solar_cycle.h"
#include <QFileInfo>
#include <QDir>
#include <QByteArray>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <new>
#include <thread>

#ifndef CSE_BACKEND_NAME
#error CSE_BACKEND_NAME must be defined
#endif
#if !defined(CSE_BACKEND_CPU) && !defined(CSE_BACKEND_COMPUTE) && !defined(CSE_BACKEND_DX11) && !defined(CSE_BACKEND_VULKAN) && !defined(CSE_BACKEND_LUMATRACE)
#error No renderer selected
#endif
using namespace cse::v17render;
using namespace cse::backends;
struct CseBackendInstance { std::thread::id owner=std::this_thread::get_id(); };
struct CseBackendScene {
    CseBackendInstance* owner=nullptr;
    std::shared_ptr<m3d::v16::Runtime> runtime;
    std::shared_ptr<const m3d::v16::SceneDatabase> database;
    std::shared_ptr<const m3d::ShadowMap> shadow;
    float shadowHour=-1.f;
    uint64_t shadowRevision=0;
    std::shared_ptr<std::atomic<uint64_t>> serial=std::make_shared<std::atomic<uint64_t>>(0);
};
namespace {
constexpr uint64_t caps=CSE_BACKEND_CAP_PREVIEW
#ifdef CSE_BACKEND_CPU
    |CSE_BACKEND_CAP_CPU_GI|CSE_BACKEND_CAP_EDGE_AA|CSE_BACKEND_CAP_DENOISE
#elif defined(CSE_BACKEND_COMPUTE)
    |CSE_BACKEND_CAP_EDGE_AA
#endif
    ;
bool onThread(const CseBackendInstance* p) noexcept {
    return p&&p->owner==std::this_thread::get_id();
}
CseBackendStatus CSE_BACKEND_CALL create(CseBackendInstance** out) noexcept {
    if(!out)return CSE_BACKEND_INVALID;
    *out=nullptr;
    try{*out=new CseBackendInstance;return CSE_BACKEND_OK;}
    catch(...){return CSE_BACKEND_FAILED;}
}
CseBackendStatus CSE_BACKEND_CALL prepare(CseBackendInstance* instance,const uint8_t* data,uint64_t size,CseBackendScene** out) noexcept {
    if(!out)return CSE_BACKEND_INVALID;
    *out=nullptr;
    if(!onThread(instance)||!validPayload(data,size))return CSE_BACKEND_INVALID;
    try{
        const QByteArray pathBytes(reinterpret_cast<const char*>(data)+scenePrefix.size(),
                                   qsizetype(size-scenePrefix.size()));
        const QString path=QString::fromUtf8(pathBytes);
        if(path.toUtf8()!=pathBytes||!QDir::isAbsolutePath(path))return CSE_BACKEND_INVALID;
        const QFileInfo manifest(path);
        if(!manifest.isFile()||manifest.fileName()!=QStringLiteral("scene.json"))return CSE_BACKEND_INVALID;
        auto loaded=m3d::v16::loadScene(manifest.canonicalFilePath());
        if(!loaded)return CSE_BACKEND_FAILED;
        auto built=m3d::v16::buildRuntime(loaded.scene,2048);
        if(!built)return CSE_BACKEND_FAILED;
        auto scene=std::make_unique<CseBackendScene>();
        scene->owner=instance;
        scene->runtime=std::make_shared<m3d::v16::Runtime>(std::move(built.runtime));
        scene->database=std::make_shared<m3d::v16::SceneDatabase>(std::move(loaded.scene));
        *out=scene.release();return CSE_BACKEND_OK;
    }catch(...){return CSE_BACKEND_FAILED;}
}
const m3d::ShadowMap& shadowFor(CseBackendScene& s,float hour,bool& reused){
    const auto& rt=*s.runtime;
    const auto revision=rt.renderScene.gpuCacheRevision;
    reused=s.shadow&&s.shadowHour==hour&&s.shadowRevision==revision;
    if(!reused){
        m3d::Stats st{};
        const auto solar=cse::weather::solarMotion(hour,rt.solarPolicy);
        auto next=std::make_shared<m3d::ShadowMap>(
            m3d::buildShadow(rt.renderScene,st,m3d::V{solar.east,solar.up,solar.north}));
        // One process-wide allocator in the shared core prevents cross-module
        // collisions and allows the GPU to retain the complete immutable map.
        m3d::stampImmutableShadow(*next);
        s.shadow=std::move(next);s.shadowHour=hour;s.shadowRevision=revision;
    }
    return *s.shadow;
}
Request requestFor(CseBackendScene& s,const CseBackendFrame& f){
    Request r;
    r.scene=s.runtime;r.sceneDatabase=s.database;
    s.serial->store(f.generation,std::memory_order_relaxed);
    r.serial=s.serial;
    r.generation=f.generation;r.width=int(f.width);r.height=int(f.height);
    r.cameraPose.eye={f.eye[0],f.eye[1],f.eye[2]};
    r.cameraPose.target={f.target[0],f.target[1],f.target[2]};
    r.cameraPose.fov=f.fov;r.renderHour=f.render_hour;r.shadowHour=f.shadow_hour;
    r.sampleCount=f.samples;r.maxBounces=f.bounces;
    r.edgeAA=(f.flags&CSE_BACKEND_FRAME_EDGE_AA)!=0;
    r.denoise=(f.flags&CSE_BACKEND_FRAME_DENOISE)!=0;r.denoiseDirect=r.denoise;
#ifdef CSE_BACKEND_CPU
    r.backend=int((f.flags&CSE_BACKEND_FRAME_GI)?Backend::CpuGi:Backend::Cpu);
#elif defined(CSE_BACKEND_COMPUTE)
    r.backend=int(Backend::D3D11Compute);
#elif defined(CSE_BACKEND_DX11)
    r.backend=int(Backend::D3D11Raster);
#elif defined(CSE_BACKEND_VULKAN)
    r.backend=int(Backend::Vulkan);
#else
    r.backend=int(Backend::LumaTrace);
#endif
    r.backendKey=std::string(backendKey(r.backend));
    return r;
}
BackendResult renderFrame(CseBackendScene& s,const CseBackendFrame& f){
    auto r=requestFor(s,f);
    m3d::updateLighting(r.renderHour,s.runtime->solarPolicy);
    const auto camera=m3d::v16::makeCamera(r.cameraPose,r.width,r.height);
#ifdef CSE_BACKEND_COMPUTE
    return renderD3D11Compute(r,camera);
#else
    bool reused=false;const auto& shadow=shadowFor(s,r.shadowHour,reused);
#ifdef CSE_BACKEND_CPU
    return renderCpu(r,camera,shadow,reused);
#elif defined(CSE_BACKEND_DX11)
    return renderD3D11Raster(r,camera,shadow);
#elif defined(CSE_BACKEND_VULKAN)
    return renderVulkanRaster(r,camera,shadow);
#else
    return renderLumaTrace(r,camera,shadow);
#endif
#endif
}
bool copyOutput(const CseBackendFrame& f,BackendResult& r,CseBackendOutput& out){
    const size_t count=size_t(f.width)*f.height;
    if(!r.image.isNull()){
        if(r.image.width()!=int(f.width)||r.image.height()!=int(f.height)||
           r.image.format()!=QImage::Format_ARGB32)return false;
        for(uint32_t y=0;y<f.height;++y)
            std::memcpy(out.pixels+size_t(y)*f.width,r.image.constScanLine(int(y)),size_t(f.width)*sizeof(uint32_t));
    }else{
        if(r.pixels.size()!=count)return false;
#if defined(CSE_BACKEND_CPU) || defined(CSE_BACKEND_COMPUTE)
        if(f.flags&CSE_BACKEND_FRAME_EDGE_AA)
            r.pixels=m3d::antialiasEdges4(r.pixels,int(f.width),int(f.height),4,false);
#endif
        if(r.pixels.size()!=count)return false;
        std::memcpy(out.pixels,r.pixels.data(),count*sizeof(uint32_t));
    }
    out.pixels_written=count;return true;
}
CseBackendStatus CSE_BACKEND_CALL render(CseBackendInstance* instance,CseBackendScene* scene,const CseBackendFrame* frame,CseBackendOutput* out) noexcept {
    if(!onThread(instance)||!scene||scene->owner!=instance||!frame||!out||
       !validFrame(*frame,*out,caps))return CSE_BACKEND_INVALID;
    out->pixels_written=0;out->render_ms=0;
    try{
        const auto start=std::chrono::steady_clock::now();
        auto r=renderFrame(*scene,*frame);
        if(r.cancelled)return CSE_BACKEND_CANCELLED;
        if(!r.ok||!copyOutput(*frame,r,*out))return CSE_BACKEND_FAILED;
        out->render_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        return CSE_BACKEND_OK;
    }catch(...){out->pixels_written=0;return CSE_BACKEND_FAILED;}
}
void CSE_BACKEND_CALL releaseScene(CseBackendInstance* instance,CseBackendScene* scene) noexcept {
    if(!onThread(instance)||!scene||scene->owner!=instance)return;
    // The preview cache still lives in the shared legacy core; release the
    // exposed contexts before dropping their scene data.
    m3d::releaseVulkanDirectForCurrentThread();
    m3d::releaseVulkanPreviewForCurrentThread();
    m3d::releaseDirectX11NativeForCurrentThread();
    delete scene;
}
void CSE_BACKEND_CALL destroy(CseBackendInstance* instance) noexcept {
    if(onThread(instance))delete instance;
}
const CseBackendApi api={sizeof(CseBackendApi),CSE_BACKEND_ABI_VERSION,CSE_BACKEND_NAME,"0.1-preview",caps,
                         create,prepare,render,releaseScene,destroy};
}
extern "C" CSE_BACKEND_EXPORT const CseBackendApi* CSE_BACKEND_CALL cse_backend_query(uint32_t version){
    return version==CSE_BACKEND_ABI_VERSION?&api:nullptr;
}

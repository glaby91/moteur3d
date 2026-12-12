#include "backend_shared_scene.h"
#include "backend_policy.h"
#include "resource_lifecycle.h"
#include "../weather/solar_cycle.h"
#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <stdexcept>

namespace cse::backends {
namespace {
using cse::v17render::ResourceFamily;
thread_local CseBackendSharedScene* activeScene=nullptr;
thread_local ResourceFamily activeFamily=ResourceFamily::None;
void releaseFamily(ResourceFamily next){
    const auto release=cse::v17render::releaseOnSwitch(activeFamily,next);
    if(release.dx)m3d::releaseDirectX11ResourcesForCurrentThread();
    if(release.compute)m3d::releaseCompute11SceneResources();
    if(release.vulkan){
        m3d::releaseVulkanDirectForCurrentThread();
        m3d::releaseVulkanPreviewForCurrentThread();
    }
    activeFamily=next;
}
}
void activateSharedBackend(CseBackendSharedScene& s,int backend){
    if(s.owner!=std::this_thread::get_id())throw std::logic_error("wrong shared scene thread");
    const auto next=cse::v17render::resourceFamily(backend);
    if(next==ResourceFamily::None)throw std::logic_error("invalid backend family");
    releaseFamily(next);
    activeScene=&s;
}
CseBackendSharedScene* loadSharedScene(const uint8_t* data,uint64_t size) noexcept{
    if(!validPayload(data,size))return nullptr;
    try{
        const QByteArray pathBytes(reinterpret_cast<const char*>(data)+scenePrefix.size(),
                                   qsizetype(size-scenePrefix.size()));
        const QString path=QString::fromUtf8(pathBytes);
        if(path.toUtf8()!=pathBytes||!QDir::isAbsolutePath(path))return nullptr;
        const QFileInfo manifest(path);
        if(!manifest.isFile()||manifest.fileName()!=QStringLiteral("scene.json"))return nullptr;
        auto loaded=cse::v17render::scenecompat::loadScene(manifest.canonicalFilePath());
        if(!loaded)return nullptr;
        auto built=cse::v17render::scenecompat::buildRuntime(loaded.scene,2048);
        if(!built)return nullptr;
        auto scene=std::make_unique<CseBackendSharedScene>();
        scene->runtime=std::make_shared<cse::v17render::scenecompat::Runtime>(std::move(built.runtime));
        scene->database=std::make_shared<cse::v17render::scenecompat::Database>(std::move(loaded.scene));
        return scene.release();
    }catch(...){return nullptr;}
}
bool retainSharedScene(CseBackendSharedScene* s) noexcept{
    if(!s||s->owner!=std::this_thread::get_id()||s->refs==UINT32_MAX)return false;
    ++s->refs;return true;
}
void releaseSharedScene(CseBackendSharedScene* s) noexcept{
    if(!s)return;
    if(s->owner!=std::this_thread::get_id()||!s->refs)std::terminate();
    if(--s->refs==0){
        if(activeScene==s){
            releaseFamily(ResourceFamily::None);
            activeScene=nullptr;
        }
        delete s;
    }
}
const m3d::ShadowMap& sharedShadow(CseBackendSharedScene& s,float hour,bool& reused){
    if(s.owner!=std::this_thread::get_id())throw std::logic_error("wrong shared scene thread");
    const auto& rt=*s.runtime;
    const auto revision=rt.renderScene.gpuCacheRevision;
    reused=s.shadow&&s.shadowHour==hour&&s.shadowRevision==revision;
    if(!reused){
        m3d::Stats st{};
        const auto solar=cse::weather::solarMotion(hour,rt.solarPolicy);
        auto next=std::make_shared<m3d::ShadowMap>(
            m3d::buildShadow(rt.renderScene,st,m3d::V{solar.east,solar.up,solar.north}));
        m3d::stampImmutableShadow(*next);
        s.shadow=std::move(next);s.shadowHour=hour;s.shadowRevision=revision;
    }
    return *s.shadow;
}
}

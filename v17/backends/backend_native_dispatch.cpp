// Native loader: exact renderer wrappers, no conversion of scene or pixel data.
#include "backend_native_api.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLibrary>
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <memory>
#include <utility>

namespace cse::v17render {
namespace {
using cse::backends::native::Api;
using cse::backends::native::Query;
struct Slot{
    std::mutex mutex;
    std::unique_ptr<QLibrary> library;
    std::atomic<const Api*> api{nullptr};
    QString permanentError; // Same-build module contract; retry only after process restart.
};
std::array<Slot,5>& moduleRegistry(){
    // Process-lifetime libraries: renderer TLS and asynchronous scene
    // preparation must never call into an unloaded module.
    static std::array<Slot,5> all;
    return all;
}
constexpr const char* names[]={"cpu","d3d11_compute","d3d11_raster","vulkan","lumatrace"};
const char* suffix(){
#if defined(_WIN32)
    return ".dll";
#elif defined(__APPLE__)
    return ".dylib";
#else
    return ".so";
#endif
}
const Api* load(unsigned index,QString& error){
    if(index>=moduleRegistry().size()){error=QStringLiteral("Index de module natif invalide");return nullptr;}
    auto& slot=moduleRegistry()[index];
    if(const auto* ready=slot.api.load(std::memory_order_acquire))return ready;
    std::lock_guard<std::mutex> lock(slot.mutex);
    if(const auto* ready=slot.api.load(std::memory_order_relaxed))return ready;
    if(!slot.permanentError.isEmpty()){error=slot.permanentError;return nullptr;}
    auto reject=[&](QString reason)->const Api*{slot.permanentError=std::move(reason);error=slot.permanentError;return nullptr;};
    const QDir root(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("backends")));
    const QString name=QString::fromLatin1(names[index]);
    const QFileInfo file(root.absoluteFilePath(name+QString::fromLatin1(suffix())));
    if(root.canonicalPath().isEmpty()||!file.isFile()||
       QFileInfo(file.canonicalFilePath()).absolutePath()!=root.canonicalPath()){
        return reject(QStringLiteral("Module natif absent : ")+name);
    }
    auto library=std::make_unique<QLibrary>(file.canonicalFilePath());
    library->setLoadHints(QLibrary::PreventUnloadHint);
    // A loader error may be transient (memory pressure, locked file); allow retry.
    if(!library->load()){error=library->errorString();return nullptr;}
    const auto query=reinterpret_cast<Query>(library->resolve("cse_backend_native_query"));
    const auto* api=query?query(cse::backends::native::version):nullptr;
    if(!api||api->size!=sizeof(Api)||api->revision!=cse::backends::native::version||
       !api->name||std::strcmp(api->name,names[index])||!api->build||
       std::strcmp(api->build,CSE_NATIVE_BUILD_TOKEN)||!api->render||
       (index==4&&!api->prepareEscargot)){
        return reject(QStringLiteral("Module natif incompatible : ")+name);
    }
    // Keep valid module code resident until process exit.
    slot.library=std::move(library);
    slot.api.store(api,std::memory_order_release);
    return api;
}
BackendResult call(unsigned index,const Request& request,const m3d::Camera& camera,
                   const m3d::ShadowMap* shadow,bool reused=false){
    BackendResult result;QString error;
    const auto* api=load(index,error);
    if(!api){result.reason=error.toStdWString();return result;}
    api->render(&request,&camera,shadow,reused,&result);
    return result;
}
}
BackendResult renderCpu(const Request& r,const m3d::Camera& c,const m3d::ShadowMap& s,bool reused){
    return call(0,r,c,&s,reused);
}
#if defined(CSE_NATIVE_DX11)
BackendResult renderD3D11Compute(const Request& r,const m3d::Camera& c){return call(1,r,c,nullptr);}
BackendResult renderD3D11Raster(const Request& r,const m3d::Camera& c,const m3d::ShadowMap& s){return call(2,r,c,&s);}
BackendResult renderLumaTrace(const Request& r,const m3d::Camera& c,const m3d::ShadowMap& s){return call(4,r,c,&s);}
bool prepareEscargotScene(scenecompat::Runtime& rt){
    QString error;const auto* api=load(4,error);
    return api&&api->prepareEscargot&&api->prepareEscargot(&rt);
}
#endif
#if defined(CSE_NATIVE_VULKAN)
BackendResult renderVulkanRaster(const Request& r,const m3d::Camera& c,const m3d::ShadowMap& s){return call(3,r,c,&s);}
#endif
}

#pragma once
#include "backend_abi.h"
#include "backend_policy.h"
#include <QLibrary>
#include <QDir>
#include <QByteArray>
#include <QFileInfo>
#include <QString>
#include <QThread>
#include <exception>

namespace cse::backends {
// One owner per loaded module. All modules share the host render thread until
// the legacy core's global lighting/device state has been removed.
class Module final {
    QLibrary library_;
    const CseBackendApi* api_=nullptr;
    CseBackendInstance* instance_=nullptr;
    CseBackendScene* scene_=nullptr;
    Qt::HANDLE owner_=nullptr;
    bool owningThread() const noexcept {return !owner_||owner_==QThread::currentThreadId();}
    static QString suffix(){
#if defined(_WIN32)
        return QStringLiteral(".dll");
#elif defined(__APPLE__)
        return QStringLiteral(".dylib");
#else
        return QStringLiteral(".so");
#endif
    }
public:
    Module()=default;
    Module(const Module&)=delete;
    Module& operator=(const Module&)=delete;
    ~Module(){close();}
    bool open(const QDir& directory,const QString& name,QString& error){
        if(!owningThread()){error=QStringLiteral("Wrong render thread");return false;}
        const auto ascii=name.toLatin1();
        if(QString::fromLatin1(ascii)!=name||!validName(std::string_view(ascii.constData(),size_t(ascii.size())))){
            error=QStringLiteral("Invalid backend name");return false;
        }
        const QString root=directory.canonicalPath();
        const QFileInfo file(directory.absoluteFilePath(name+suffix()));
        if(root.isEmpty()||!file.isFile()||QFileInfo(file.canonicalFilePath()).absolutePath()!=root){
            error=QStringLiteral("Backend library missing or outside module directory");return false;
        }
        close();
        owner_=QThread::currentThreadId();
        library_.setFileName(file.canonicalFilePath());
        if(!library_.load()){error=library_.errorString();close();return false;}
        auto query=reinterpret_cast<CseBackendQuery>(library_.resolve("cse_backend_query"));
        if(query)api_=query(CSE_BACKEND_ABI_VERSION);
        if(!api_||api_->struct_size<sizeof(CseBackendApi)||
           api_->abi_version!=CSE_BACKEND_ABI_VERSION||!api_->name||
           QString::fromUtf8(api_->name)!=name||!api_->version||
           !(api_->capabilities&CSE_BACKEND_CAP_PREVIEW)||
           !api_->create||!api_->prepare_scene||!api_->render||
           !api_->release_scene||!api_->destroy||
           ((api_->capabilities&CSE_BACKEND_CAP_SHARED_SCENE)&&!api_->prepare_shared_scene)){
            error=QStringLiteral("Incompatible backend ABI or identity");
            api_=nullptr;close();return false;
        }
        if(api_->create(&instance_)!=CSE_BACKEND_OK||!instance_){
            error=QStringLiteral("Backend initialization failed");close();return false;
        }
        error.clear();return true;
    }
    uint64_t capabilities() const noexcept {return owningThread()&&api_?api_->capabilities:0;}
private:
    CseBackendStatus installPrepared(CseBackendStatus status,CseBackendScene* next){
        if(status!=CSE_BACKEND_OK||!next){
            if(next&&next!=scene_)api_->release_scene(instance_,next);
            return status==CSE_BACKEND_OK?CSE_BACKEND_FAILED:status;
        }
        if(scene_&&scene_!=next)api_->release_scene(instance_,scene_);
        scene_=next;return CSE_BACKEND_OK;
    }
public:
    CseBackendStatus prepare(const uint8_t* bytes,uint64_t size){
        if(!owningThread()||!instance_||!validPayload(bytes,size))return CSE_BACKEND_INVALID;
        CseBackendScene* next=nullptr;
        const auto status=api_->prepare_scene(instance_,bytes,size,&next);
        return installPrepared(status,next);
    }
    CseBackendStatus prepareShared(CseBackendSharedScene* shared){
        if(!owningThread()||!instance_||!shared)return CSE_BACKEND_INVALID;
        if(!(api_->capabilities&CSE_BACKEND_CAP_SHARED_SCENE)||!api_->prepare_shared_scene)return CSE_BACKEND_UNSUPPORTED;
        CseBackendScene* next=nullptr;
        const auto status=api_->prepare_shared_scene(instance_,shared,&next);
        return installPrepared(status,next);
    }
    CseBackendStatus render(const CseBackendFrame& frame,CseBackendOutput& output){
        if(!owningThread()||!instance_||!scene_||!validFrame(frame,output,api_->capabilities))
            return CSE_BACKEND_INVALID;
        auto* const pixels=output.pixels;
        const uint64_t capacity=output.pixel_capacity;
        const uint32_t structSize=output.struct_size;
        output.pixels_written=0;output.render_ms=0;
        auto status=api_->render(instance_,scene_,&frame,&output);
        const bool ok=validResult(frame,output,pixels,capacity);
        output.pixels=pixels;output.pixel_capacity=capacity;output.struct_size=structSize;
        if(status!=CSE_BACKEND_OK||!ok){
            output.pixels_written=0;output.render_ms=0;
            return status==CSE_BACKEND_OK?CSE_BACKEND_FAILED:status;
        }
        return CSE_BACKEND_OK;
    }
    void close() noexcept {
        // Destruction on another thread is a programming error: never unload
        // live GPU resources on a foreign thread.
        if(!owningThread())std::terminate();
        if(api_&&instance_){
            if(scene_)api_->release_scene(instance_,scene_);
            api_->destroy(instance_);
        }
        scene_=nullptr;instance_=nullptr;api_=nullptr;
        if(library_.isLoaded())library_.unload();
        owner_=nullptr;
    }
};
}

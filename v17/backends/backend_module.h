#pragma once
#include "backend_abi.h"
#include <QLibrary>
#include <QDir>
#include <QString>
#include <memory>
#include <cstring>

namespace cse::backends {
// One owner per loaded module. Instances and scenes must be released before unloading.
class Module final {
    QLibrary library_;
    const CseBackendApi* api_=nullptr;
    CseBackendInstance* instance_=nullptr;
    CseBackendScene* scene_=nullptr;
public:
    Module()=default;
    Module(const Module&)=delete;
    Module& operator=(const Module&)=delete;
    ~Module(){ close(); }
    bool open(const QDir& directory,const QString& name,QString& error){
        close();
        if(name.isEmpty()||name.size()>64){
            error=QStringLiteral("Invalid backend name");return false;
        }
        for(const auto ch:name)
            if(!((ch>=QLatin1Char('A')&&ch<=QLatin1Char('Z'))||
                 (ch>=QLatin1Char('a')&&ch<=QLatin1Char('z'))||
                 (ch>=QLatin1Char('0')&&ch<=QLatin1Char('9'))||ch==QLatin1Char('_'))){
                error=QStringLiteral("Invalid backend name");return false;
            }
        library_.setFileName(directory.absoluteFilePath(name));
        if(!library_.load()){error=library_.errorString();return false;}
        auto query=reinterpret_cast<CseBackendQuery>(library_.resolve("cse_backend_query"));
        if(query)api_=query(CSE_BACKEND_ABI_VERSION);
        if(!api_||api_->struct_size<sizeof(CseBackendApi)||
           api_->abi_version!=CSE_BACKEND_ABI_VERSION||!api_->name||
           QString::fromUtf8(api_->name)!=name||!api_->version||
           !api_->create||!api_->prepare_scene||!api_->render||
           !api_->release_scene||!api_->destroy){
            error=QStringLiteral("Incompatible backend ABI or identity");
            api_=nullptr;close();return false;
        }
        if(api_->create(&instance_)!=CSE_BACKEND_OK||!instance_){
            error=QStringLiteral("Backend initialization failed");close();return false;
        }
        error.clear();return true;
    }
    CseBackendStatus prepare(const uint8_t* bytes,uint64_t size){
        if(!instance_||!bytes||!size)return CSE_BACKEND_INVALID;
        CseBackendScene* next=nullptr;
        auto status=api_->prepare_scene(instance_,bytes,size,&next);
        if(status!=CSE_BACKEND_OK||!next){
            if(next)api_->release_scene(instance_,next);
            return status==CSE_BACKEND_OK?CSE_BACKEND_FAILED:status;
        }
        if(scene_)api_->release_scene(instance_,scene_);
        scene_=next;return CSE_BACKEND_OK;
    }
    CseBackendStatus render(const CseBackendFrame& frame,CseBackendOutput& output){
        if(!instance_||!scene_||frame.struct_size<sizeof(frame)||
           output.struct_size<sizeof(output)||!frame.width||!frame.height||
           !output.pixels||uint64_t(frame.width)*frame.height>output.pixel_capacity)
            return CSE_BACKEND_INVALID;
        output.pixels_written=0;
        auto status=api_->render(instance_,scene_,&frame,&output);
        if(status==CSE_BACKEND_OK&&output.pixels_written!=uint64_t(frame.width)*frame.height)
            return CSE_BACKEND_FAILED;
        return status;
    }
    void close() noexcept {
        if(api_&&instance_){
            if(scene_)api_->release_scene(instance_,scene_);
            api_->destroy(instance_);
        }
        scene_=nullptr;instance_=nullptr;api_=nullptr;
        if(library_.isLoaded())library_.unload();
    }
};
}

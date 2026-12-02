// Reference: original production preview route, with identical scene and camera.
#include "backend_probe_config.h"
#include "../moteur3d_v17_render.h"
#include <QGuiApplication>
#include <QWindow>
#include <cstdlib>
#include <chrono>
#include <cstring>

int main(int argc,char** argv){
    QGuiApplication app(argc,argv);
    const bool nativeWindow=argc==5&&std::string_view(argv[4])=="--native-window";
    if(argc!=4&&!nativeWindow)return 2;
    const auto* d=cse::v17render::backendByName(argv[1]);
    const std::string_view period=argv[3];
    if(!d||(period!="day"&&period!="night"))return 2;
    const auto sceneStart=std::chrono::steady_clock::now();
    m3d::setRasterCloudsEnabled(false); // deterministic parity, no time-varying clouds
    auto loaded=m3d::v16::loadScene(QFileInfo(QString::fromLocal8Bit(argv[2])).canonicalFilePath());
    if(!loaded)return 1;
    auto built=m3d::v16::buildRuntime(loaded.scene,2048);
    if(!built)return 1;
    cse::v17render::Request r;
    r.scene=std::make_shared<m3d::v16::Runtime>(std::move(built.runtime));
    r.sceneDatabase=std::make_shared<m3d::v16::SceneDatabase>(std::move(loaded.scene));
    r.shadowCache=std::make_shared<cse::v17render::CpuShadowCache>();
    const auto f=cse::backends::probe::frame(*d,period=="night");
    r.generation=f.generation;r.serial=std::make_shared<std::atomic<uint64_t>>(f.generation);
    r.backend=int(d->id);r.backendKey=std::string(d->key);
    r.cameraPose.eye={f.eye[0],f.eye[1],f.eye[2]};r.cameraPose.target={f.target[0],f.target[1],f.target[2]};r.cameraPose.fov=f.fov;
    r.width=int(f.width);r.height=int(f.height);r.sampleCount=f.samples;r.maxBounces=f.bounces;
    r.renderHour=f.render_hour;r.shadowHour=f.shadow_hour;
    const double sceneMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-sceneStart).count();
    std::cout<<"scene_prepare_ms "<<sceneMs<<"\n";
    QWindow window;
    if(nativeWindow){
        if(!d->raster||QGuiApplication::platformName()==QStringLiteral("offscreen"))return 2;
        window.resize(r.width,r.height);window.show();QCoreApplication::processEvents();
        r.directPresent=true;r.nativeHandle=quintptr(window.winId());
    }
    auto result=cse::v17render::execute(r);
    if(nativeWindow){
        const bool ok=result.error.isEmpty()&&result.directPresented&&result.gpu&&!result.nativeFallback&&result.telemetryStats.readbackBufferCount==0;
        std::cout<<"native_present "<<ok<<" wall_ms "<<result.telemetryWallMs<<" readback "<<result.telemetryStats.readbackBufferCount<<"\n";
        if(!ok)std::cerr<<result.error.toStdString()<<" "<<result.nativeFailure.toStdString()<<"\n";
        m3d::releaseVulkanDirectForCurrentThread();m3d::releaseVulkanPreviewForCurrentThread();m3d::releaseDirectX11ResourcesForCurrentThread();
        return ok?0:1;
    }
    if(!result.error.isEmpty()||result.image.isNull()||result.image.width()!=r.width||
       result.image.height()!=r.height||result.image.format()!=QImage::Format_ARGB32){
        std::cerr<<result.error.toStdString()<<"\n";return 1;
    }
    QByteArray bytes(qsizetype(r.width)*r.height*4,'\0');
    for(int y=0;y<r.height;++y)std::memcpy(bytes.data()+qsizetype(y)*r.width*4,result.image.constScanLine(y),size_t(r.width)*4);
    if(!cse::backends::probe::report(bytes,result.telemetryWallMs))return 3;
    if(const char* warm=std::getenv("CSE_BACKEND_PROBE_WARM");warm&&std::strcmp(warm,"1")==0){
        const auto second=cse::v17render::execute(r);
        if(!second.error.isEmpty()||second.image.isNull())return 1;
        std::cout<<"warm_frame_ms "<<second.telemetryWallMs<<" shadow_build_ms "<<second.telemetryShadowBuildMs<<"\n";
    }
    m3d::releaseVulkanPreviewForCurrentThread();
    m3d::releaseVulkanDirectForCurrentThread();
    m3d::releaseDirectX11NativeForCurrentThread();
    return 0;
}

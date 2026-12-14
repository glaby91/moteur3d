// Separate NRU compositor translation unit. Qt is included after the standalone core.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define main nru012_standalone_entry
#include "scene011.cpp"
#undef main
#include "../moteur3d_v17_render.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QCoreApplication>

namespace cse::v17render {
namespace {
struct State {
    std::weak_ptr<scenecompat::Runtime> runtime;
    std::weak_ptr<const scenecompat::Database> db;
    uint64_t revision=0;
    int w=0,h=0;
    QString mode;
    std::unique_ptr<n4::Engine> engine;
};
thread_local State state;
std::filesystem::path nativePath(const QString& p){
#ifdef _WIN32
    return std::filesystem::path(p.toStdWString());
#else
    return std::filesystem::path(p.toStdString());
#endif
}
void verifySource(const scenecompat::Database& db,const QString& dir){
    QFile index(QDir(dir).filePath("source012.json"));
    n4::require(index.open(QIODevice::ReadOnly),"NRU012 dictionary missing (source012.json)");
    const auto doc=QJsonDocument::fromJson(index.readAll()).object();
    n4::require(doc.value("revision").toString()==db.revision&&db.revision=="V17.650","NRU012 incompatible scene revision");
    const auto files=doc.value("files").toObject();
    n4::require(!files.isEmpty(),"NRU012 missing scene fingerprints");
    const QString root=QFileInfo(db.rootPath).canonicalFilePath();
    for(auto it=files.begin();it!=files.end();++it){
        QFile f(QDir(root).filePath(it.key()));
        QString canonical=QFileInfo(f).canonicalFilePath();
        n4::require(!root.isEmpty()&&canonical.startsWith(root+"/")&&f.open(QIODevice::ReadOnly),"NRU012 missing scene resource");
        QCryptographicHash hash(QCryptographicHash::Sha256);
        n4::require(hash.addData(&f)&&QString::fromLatin1(hash.result().toHex())==it.value().toString(),"NRU012 scene content differs; rebuild dictionary");
    }
}
}
void releaseNru012(){state=State{};}
Result renderNru012(const Request& req,Result result){
    const auto started=std::chrono::steady_clock::now();
    if(!req.sceneDatabase){result.error="NRU012 : base de scène absente";return result;}
    QString mode=qEnvironmentVariable("CSE_WARP_NRU_MODE","texture");
    if(mode!="flat"&&mode!="texture"&&mode!="color"){result.error="NRU012 : mode inconnu";return result;}
    auto& db=*req.sceneDatabase;
    const auto revision=req.scene->renderScene.gpuCacheRevision;
    const bool same=state.runtime.lock()==req.scene&&state.db.lock()==req.sceneDatabase;
    if(same&&state.revision!=revision){releaseNru012();result.error="NRU012 : scène modifiée, recharger la scène compilée";return result;}
    // Bounded research resolution; WARP scales the image in its own viewport.
    int w=std::min(req.width,1280),h=std::max(1,int(double(req.height)*w/req.width+.5));
    if(h>720){w=std::max(1,int(double(w)*720/h+.5));h=720;}
    if(!same||!state.engine||state.w!=w||state.h!=h||state.mode!=mode){
        QString dir=qEnvironmentVariable("CSE_WARP_NRU_DIR");
        if(dir.isEmpty())dir=QDir(db.rootPath).filePath("nru012");
        verifySource(db,dir);
        auto e=std::make_unique<n4::Engine>(nativePath(dir),w,h,true,true);
        n4::require(e->scene.objs.size()==size_t(req.scene->objects.size()),"NRU012 runtime object count mismatch");
        e->frame.fast=true;e->frame.hierarchical=true;e->frame.spans=true;
        if(mode!="flat")e->loadImages011();
        if(mode=="color")e->colors=std::make_unique<n4::ColorBank011>(e->scene.root/"color011.nrc");
        state.runtime=req.scene;state.db=req.sceneDatabase;state.revision=revision;state.w=w;state.h=h;state.mode=mode;state.engine=std::move(e);
    }
    const auto cv=[](m3d::V v){return n4::V{v.x,v.y,v.z};};
    n4::Cam cam;cam.pos=cv(req.cameraPose.eye);cam.target=cv(req.cameraPose.target);cam.fov=req.cameraPose.fov;
    const auto& f=state.engine->render(cam,false,true);
    QImage image(w,h,QImage::Format_RGB32);
    n4::require(!image.isNull(),"NRU012 image allocation");
    for(int y=0;y<h;++y){auto* row=reinterpret_cast<QRgb*>(image.scanLine(y));for(int x=0;x<w;++x)row[x]=0xff000000u|f.rgb[size_t(y)*w+x];}
    result.image=std::move(image);result.gpu=false;result.directPresented=false;result.skyCompositing=false;
    result.telemetryWidth=w;result.telemetryHeight=h;
    result.renderer=QStringLiteral("NoRender Ultimate 012 — %1 — motifs %2 (RGBD %3) — tri %4 — repli %5 — %6x%7")
        .arg(mode).arg(qulonglong(f.st.tiles)).arg(qulonglong(f.st.colorTiles)).arg(qulonglong(f.st.tri)).arg(qulonglong(f.st.colorFallback)).arg(w).arg(h);
    result.milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    result.telemetryStats.ms=result.milliseconds;
    return result;
}
}

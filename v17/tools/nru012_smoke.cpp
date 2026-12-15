// Production dispatcher smoke: validates the embedded NRU route on real V17.650.
#include "../moteur3d_v17_render.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QDebug>
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    if(argc!=3&&argc!=4)return 2;
    auto loaded=cse::v17render::scenecompat::loadScene(QString::fromLocal8Bit(argv[1]));
    if(!loaded){qCritical()<<loaded.error;return 3;}
    auto db=std::make_shared<const cse::v17render::scenecompat::Database>(std::move(loaded.scene));
    auto built=cse::v17render::scenecompat::buildRuntime(*db,128);
    if(!built){qCritical()<<built.error;return 4;}
    auto rt=std::make_shared<cse::v17render::scenecompat::Runtime>(std::move(built.runtime));
    cse::v17render::Request req;
    req.scene=rt;req.sceneDatabase=db;req.serial=std::make_shared<std::atomic<uint64_t>>(1);
    req.backend=7;req.backendKey="nru";req.generation=1;req.width=640;req.height=360;
    QDir out(QString::fromLocal8Bit(argv[2]));if(!QDir().mkpath(out.absolutePath()))return 5;
    if(rt->cameras.empty())return 6;
    auto pose=rt->cameras.front();
    for(const auto& p:rt->cameras)if(p.id.contains("zorb",Qt::CaseInsensitive)){pose=p;break;}
    req.cameraPose=pose;
    if(argc==4&&std::string(argv[3])=="dx11"){
        req.backend=4;req.backendKey="d3d11_raster";req.shadowCache=std::make_shared<cse::v17render::CpuShadowCache>();
        req.escargot=false;req.edgeAA=false;req.directPresent=false;
        for(int i=0;i<3;++i){
            if(i==1){req.cameraPose.eye.x+=.2f;req.cameraPose.target.x+=.35f;}
            if(i==2){req.cameraPose.eye.x-=.4f;req.cameraPose.target.x-=.7f;}
            auto a=cse::v17render::execute(req);
            if(!a.error.isEmpty()||a.image.isNull()||!a.gpu){qCritical()<<a.error;return 12;}
            if(!a.image.save(out.filePath(QStringLiteral("dx11-%1.png").arg(i))))return 13;
            const auto& s=a.telemetryStats;
            qInfo()<<"DX11 NRU013 frame"<<i<<"ms"<<a.milliseconds<<"indexed"<<s.geometryPreparationEnabled
                <<"vertex_bytes"<<qulonglong(s.geometryVertexBytes)<<"index_bytes"<<qulonglong(s.geometryIndexBytes);
        }return 0;
    }
    for(const char* mode:{"flat","texture","color"}){
        qputenv("CSE_WARP_NRU_MODE",mode);
        auto a=cse::v17render::execute(req);
        if(!a.error.isEmpty()||a.image.isNull()||a.directPresented||a.gpu||a.backendIndex!=7){qCritical()<<mode<<a.error<<a.renderer;return 7;}
        if(!a.image.save(out.filePath(QString::fromLatin1(mode)+".png")))return 8;
        auto moved=req;moved.cameraPose.eye.x+=.2f;moved.cameraPose.target.x+=.35f;
        auto b=cse::v17render::execute(moved);
        if(!b.error.isEmpty()||b.image.isNull()||a.image==b.image){qCritical()<<mode<<"camera movement failed"<<b.error;return 9;}
        if(!b.image.save(out.filePath(QString::fromLatin1(mode)+"-moved.png")))return 10;
        qInfo()<<a.renderer<<a.milliseconds<<"ms";
    }
    qputenv("CSE_WARP_NRU_DIR","nonexistent-nru-dictionary");
    qputenv("CSE_WARP_NRU_MODE","flat");
    const auto rejected=cse::v17render::execute(req);
    if(rejected.error.isEmpty())return 11;
    qInfo()<<"NRU012 production dispatch: three modes, live camera, missing bank rejected";
    return 0;
}

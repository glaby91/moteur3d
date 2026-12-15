#include "m3d_engine.h"
#include "src/m3d_scene_v16.h"
#include "src/m3d_v16_bridge.h"
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QSaveFile>
#include <QSysInfo>
using namespace m3d;

static bool writeMaster(const QString& path,const std::vector<V>& sum,int w,int h,unsigned spp) {
    static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559);
    if(!spp || sum.size()!=size_t(w)*h) return false;
    QSaveFile f(path);
    if(!f.open(QIODevice::WriteOnly)) return false;
    const QByteArray header=QStringLiteral("PF\n%1 %2\n%3\n").arg(w).arg(h)
        .arg(QSysInfo::ByteOrder==QSysInfo::LittleEndian?"-1.0":"1.0").toLatin1();
    if(f.write(header)!=header.size()) return false;
    std::vector<float> row(size_t(w)*3);
    for(int y=h-1;y>=0;--y){
        for(int x=0;x<w;++x){
            V c=sum[size_t(y)*w+x]/float(spp);
            if(!std::isfinite(c.x)||!std::isfinite(c.y)||!std::isfinite(c.z)) return false;
            row[3*x]=c.x; row[3*x+1]=c.y; row[3*x+2]=c.z;
        }
        const qint64 bytes=qint64(row.size()*sizeof(float));
        if(f.write(reinterpret_cast<const char*>(row.data()),bytes)!=bytes) return false;
    }
    return f.commit();
}

int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if(args.size()<6 || args.size()>8){
        qInfo()<<"nru_cpu_master scene.json output width height spp [cameraId] [textureResolution]";
        return 2;
    }
    const int w=args[3].toInt(),h=args[4].toInt(),tex=args.value(7,"1024").toInt();
    const unsigned spp=args[5].toUInt();
    if(!validCpuPbrWorkload(w,h,spp)||w>3840||h>3840||tex<128||tex>4096||spp<4) return 2;
    const auto db=v16::loadScene(QFileInfo(args[1]).absoluteFilePath());
    if(!db){qCritical()<<db.error;return 3;}
    auto build=v16::buildRuntime(db.scene,tex);
    if(!build){qCritical()<<build.error;return 4;}
    auto& rt=build.runtime;
    const auto id=args.value(6,"v7_pool_fresco");
    const auto it=std::find_if(rt.cameras.cbegin(),rt.cameras.cend(),
        [&](const auto& preset){return preset.id==id;});
    v16::CameraPreset pose;
    if(id=="capture-piscine"){
        pose.eye={19.597f,3.300f,-19.768f};
        const float yaw=229.5f*PI/180.f,pitch=.4f*PI/180.f;
        pose.target=pose.eye+V{std::sin(yaw)*std::cos(pitch),std::sin(pitch),
                              -std::cos(yaw)*std::cos(pitch)};
        pose.fov=70.f;
    }else if(it!=rt.cameras.cend())pose=*it;
    else {qCritical()<<"Missing camera"<<id;return 5;}
    const auto cam=v16::makeCamera(pose,w,h);
    updateLighting(rt.daylightHour);
    Stats shadowStats;
    const auto shadow=buildShadow(rt.renderScene,shadowStats);
    const unsigned workers=std::clamp(std::thread::hardware_concurrency(),1u,32u);
    std::atomic<uint64_t> serial{1};
    QDir out(args[2]);
    if(!out.mkpath(".")) return 6;
    qInfo()<<id<<w<<h<<spp<<"spp, 8 bounces, texture limit"<<tex;
    // Same camera, seeds, sample count and preview encoding for all paths.
    for(int mode=0;mode<3;++mode){
        const QString prefix=out.filePath(mode==0?"reference":mode==1?"detail":"master");
        if(QFileInfo::exists(prefix+".pfm")||QFileInfo::exists(prefix+".png")){
            qCritical()<<"Choose a fresh output directory";return 7;
        }
        std::vector<V> sums;
        std::vector<uint32_t> rgb;
        const float scale=spp>=16?.5f:1.f;
        const auto stats=mode
            ?renderGiMasterPass(rt.renderScene,shadow,cam,w,h,sums,rgb,0,spp,workers,serial,1,8,mode==2,scale)
            :renderGiAccumulatePass(rt.renderScene,shadow,cam,w,h,sums,rgb,0,spp,workers,serial,1,8);
        if(stats.primarySamples!=uint64_t(w)*h*spp||rgb.size()!=size_t(w)*h) return 8;
        if(!writeMaster(prefix+".pfm",sums,w,h,spp)) return 9;
        QImage preview(reinterpret_cast<const uchar*>(rgb.data()),w,h,w*4,QImage::Format_ARGB32);
        if(!preview.save(prefix+".png")) return 10;
        qInfo()<<prefix<<stats.ms<<"ms";
    }
    return 0;
}

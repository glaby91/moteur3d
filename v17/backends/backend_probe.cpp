#include "backend_module.h"
#include <QGuiApplication>
#include <QFileInfo>
#include <QCryptographicHash>
#include <iostream>
#include <vector>
int main(int argc,char** argv){
    QGuiApplication app(argc,argv);
    if(argc!=4){std::cerr<<"usage: v17_backend_probe module_dir name scene.json\n";return 2;}
    cse::backends::Module module;QString error;
    if(!module.open(QDir(QString::fromLocal8Bit(argv[1])),QString::fromLocal8Bit(argv[2]),error)){
        std::cerr<<error.toStdString()<<"\n";return 1;
    }
    const auto path=QFileInfo(QString::fromLocal8Bit(argv[3])).canonicalFilePath();
    const QByteArray payload=QByteArray("CSE_SCENE_PATH_V1\n")+path.toUtf8();
    if(path.isEmpty()||module.prepare(reinterpret_cast<const uint8_t*>(payload.constData()),uint64_t(payload.size()))!=CSE_BACKEND_OK)return 1;
    CseBackendFrame f{};f.struct_size=sizeof(f);f.width=640;f.height=360;f.samples=1;f.bounces=4;
    f.eye[0]=29.9061f;f.eye[1]=2.245f;f.eye[2]=-18.3396f;
    f.target[0]=29.0431f;f.target[1]=2.2861f;f.target[2]=-18.8431f;
    f.fov=61;f.render_hour=14.75f;f.shadow_hour=14.75f;
    std::vector<uint32_t> pixels(size_t(f.width)*f.height);
    CseBackendOutput o{};o.struct_size=sizeof(o);o.pixels=pixels.data();o.pixel_capacity=pixels.size();
    if(module.render(f,o)!=CSE_BACKEND_OK)return 1;
    const QByteArray bytes(reinterpret_cast<const char*>(pixels.data()),qsizetype(pixels.size()*sizeof(uint32_t)));
    std::cout<<"pixels "<<o.pixels_written<<" wall_ms "<<o.render_ms<<" sha256 "<<QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex().constData()<<"\n";
    return 0;
}

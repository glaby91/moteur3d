#include "backend_module.h"
#include "backend_probe_config.h"
#include "m3d_engine.h"
#include <QGuiApplication>
#include <vector>
int main(int argc,char** argv){
    QGuiApplication app(argc,argv);
    m3d::setRasterCloudsEnabled(false);
    if(argc!=5){std::cerr<<"usage: v17_backend_probe module_dir mode scene.json day|night\n";return 2;}
    const auto* d=cse::v17render::backendByName(argv[2]);
    const std::string_view period=argv[4];
    if(!d||(period!="day"&&period!="night"))return 2;
    cse::backends::Module module;QString error;
    if(!module.open(QDir(QString::fromLocal8Bit(argv[1])),QString::fromLatin1(d->module.data(),qsizetype(d->module.size())),error)){
        std::cerr<<error.toStdString()<<"\n";return 1;
    }
    const auto path=QFileInfo(QString::fromLocal8Bit(argv[3])).canonicalFilePath();
    const QByteArray payload=QByteArray("CSE_SCENE_PATH_V1\n")+path.toUtf8();
    if(path.isEmpty()||module.prepare(reinterpret_cast<const uint8_t*>(payload.constData()),uint64_t(payload.size()))!=CSE_BACKEND_OK)return 1;
    const auto f=cse::backends::probe::frame(*d,period=="night");
    std::vector<uint32_t> pixels(size_t(f.width)*f.height);
    CseBackendOutput o{};o.struct_size=sizeof(o);o.pixels=pixels.data();o.pixel_capacity=pixels.size();
    if(module.render(f,o)!=CSE_BACKEND_OK)return 1;
    const QByteArray bytes(reinterpret_cast<const char*>(pixels.data()),qsizetype(pixels.size()*sizeof(uint32_t)));
    if(!cse::backends::probe::report(bytes,o.render_ms))return 3;
    return 0;
}

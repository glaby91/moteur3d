#include "backend_module.h"
#include "backend_shared_scene.h"
#include "backend_probe_config.h"
#include <QGuiApplication>
#include <vector>
int main(int argc,char** argv){
    QGuiApplication app(argc,argv);
    if(argc!=4)return 2;
    const QDir dir(QString::fromLocal8Bit(argv[1]));
    const auto path=QFileInfo(QString::fromLocal8Bit(argv[2])).canonicalFilePath();
    const QByteArray payload=QByteArray("CSE_SCENE_PATH_V1\n")+path.toUtf8();
    using namespace cse::backends;
    using namespace cse::v17render;
    std::unique_ptr<CseBackendSharedScene,void(*)(CseBackendSharedScene*)> scene(
        loadSharedScene(reinterpret_cast<const uint8_t*>(payload.constData()),uint64_t(payload.size())),releaseSharedScene);
    if(!scene)return 1;
    Module first,second;QString error;
    const auto* d=backendByName(argv[3]);
    if(!d)return 2;
    if(!first.open(dir,QStringLiteral("cpu"),error)||
       !second.open(dir,QString::fromLatin1(d->module.data(),qsizetype(d->module.size())),error))return 1;
    if(first.prepareShared(scene.get())!=CSE_BACKEND_OK||second.prepareShared(scene.get())!=CSE_BACKEND_OK||
       scene->refs!=3)return 1;
    auto f=probe::frame(*backendByName("cpu"),false);
    f.width=160;f.height=90;
    std::vector<uint32_t> pixels(size_t(f.width)*f.height);
    CseBackendOutput o{};o.struct_size=sizeof(o);o.pixels=pixels.data();o.pixel_capacity=pixels.size();
    if(first.render(f,o)!=CSE_BACKEND_OK||!scene->shadow||!scene->shadow->immutableSerial)return 1;
    const uint64_t shadowSerial=scene->shadow->immutableSerial;
    f=probe::frame(*d,false);f.width=160;f.height=90;
    if(second.render(f,o)!=CSE_BACKEND_OK||scene->shadow->immutableSerial!=shadowSerial)return 1;
    first.close();
    if(scene->refs!=2)return 1;
    scene.reset(); // module still owns the only live reference.
    if(second.render(f,o)!=CSE_BACKEND_OK)return 1;
    second.close();
    std::cout<<"Shared runtime and immutable shadow lifetime passed\n";
}

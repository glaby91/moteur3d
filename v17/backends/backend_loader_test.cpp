#include "backend_module.h"
#include <QCoreApplication>
#include <iostream>
#include <thread>
#define CHECK(e) do{if(!(e)){std::cerr<<"FAIL line "<<__LINE__<<"\n";return 1;}}while(false)
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);CHECK(argc==2);
    using namespace cse::backends;
    const QDir dir(QString::fromLocal8Bit(argv[1]));QString err;
    const QByteArray good("CSE_SCENE_PATH_V1\n/fixture/scene.json"),bad("CSE_SCENE_PATH_V1\n/fixture/scene.json!");
    Module module;
    CHECK(!module.open(dir,QStringLiteral("../fixture"),err));
    CHECK(!module.open(dir,QStringLiteral("missing_backend"),err));
    for(unsigned i=0;i<100;++i){
        CHECK(module.open(dir,QStringLiteral("fixture"),err));
        CHECK(module.prepare(reinterpret_cast<const uint8_t*>(good.constData()),uint64_t(good.size()))==CSE_BACKEND_OK);
        CHECK(module.prepare(reinterpret_cast<const uint8_t*>(bad.constData()),uint64_t(bad.size()))==CSE_BACKEND_FAILED);
        CseBackendFrame f{};f.struct_size=sizeof(f);f.width=2;f.height=2;f.samples=1;f.target[2]=1;f.fov=55;
        uint32_t pixels[4]{};CseBackendOutput o{};o.struct_size=sizeof(o);o.pixels=pixels;o.pixel_capacity=4;
        CHECK(module.render(f,o)==CSE_BACKEND_OK&&pixels[3]==0xff010203);
        f.generation=99;CHECK(module.render(f,o)==CSE_BACKEND_FAILED&&o.pixels_written==0);
        f.generation=0;CseBackendStatus cross=CSE_BACKEND_OK;
        std::thread worker([&]{cross=module.render(f,o);});worker.join();CHECK(cross==CSE_BACKEND_INVALID);
        module.close();
    }
    std::cout<<"100 load/prepare/render/release/unload cycles passed\n";
}

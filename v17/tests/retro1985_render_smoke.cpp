#include "../backends/render1985.h"
#include <QCoreApplication>
#include <QDebug>
#include <algorithm>
#include <chrono>
#include <numeric>
using namespace cse::v17render;
static m3d::Obj triangle(float x,float z,unsigned mat){
    m3d::Obj o{};o.mat=static_cast<uint8_t>(mat);
    o.a={x-1,-1,z};o.b={x+1,-1,z};o.c={x,1,z};
    o.mn={x-1,-1,z};o.mx={x+1,1,z};
    o.uv0={0,0,0};o.uv1={1,0,0};o.uv2={.5f,1,0};
    return o;
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    qputenv("M3D_1985_32K","0");
    qputenv("M3D_1985_XOR_BITS","0");
    qputenv("M3D_1985_XOR_ANIMATE","0");
    Request req;req.scene=std::make_shared<scenecompat::Runtime>();
    req.serial=std::make_shared<std::atomic<uint64_t>>(1);
    req.generation=1;req.width=320;req.height=180;
    auto& scene=req.scene->renderScene;scene.gpuCacheIdentity=1;
    scene.mat.resize(2);scene.mat[0].colorMip.push_back({1,{0x00112233u}});
    scene.mat[1].colorMip.push_back({1,{0x00998877u}});
    scene.obj.push_back(triangle(0,2,0));
    for(unsigned i=0;i<1000;++i)scene.obj.push_back(triangle(0,4,1));
    for(unsigned i=0;i<1000;++i)scene.obj.push_back(triangle(50,4,1));
    scene.order.resize(scene.obj.size());std::iota(scene.order.begin(),scene.order.end(),0u);
    // BVH leaf order is intentionally unlike submission order, including
    // equal-depth overlaps and crossing visibility-word boundaries.
    std::reverse(scene.order.begin(),scene.order.begin()+1001);
    std::reverse(scene.order.begin()+1001,scene.order.end());
    scene.node.resize(3);scene.root=0;
    scene.node[0].mn={-1,-1,2};scene.node[0].mx={51,1,4};
    scene.node[0].left=1;scene.node[0].right=2;
    scene.node[1].mn={-1,-1,2};scene.node[1].mx={1,1,4};
    scene.node[1].start=0;scene.node[1].count=1001;
    scene.node[2].mn={49,-1,4};scene.node[2].mx={51,1,4};
    scene.node[2].start=1001;scene.node[2].count=1000;
    m3d::Camera cam{};cam.f={0,0,1};cam.r={1,0,0};cam.u={0,1,0};
    cam.aspect=320.f/180.f;cam.tanHalf=1.f;
    double baseline=0,optimized=0;
    for(int i=0;i<5;++i){
        cam.eye.x=float(i-2)*.0625f;
        qputenv("M3D_1985_REFERENCE","1");const auto a=retro1985::render(req,cam);
        qputenv("M3D_1985_REFERENCE","0");const auto b=retro1985::render(req,cam);
        if(!a.ok||!b.ok||a.pixels!=b.pixels||b.pixels.size()!=57600u){
            qCritical()<<"1985 A/B failed at camera"<<i;return 1;
        }
        if(std::find(b.pixels.begin(),b.pixels.end(),0xff112233u)==b.pixels.end())return 2;
        baseline+=a.milliseconds;optimized+=b.milliseconds;
        qInfo().noquote()<<b.renderer;
    }
    qInfo()<<"1985 synthetic 5-camera A/B: baseline ms"<<baseline<<"optimized ms"<<optimized;
    return 0;
}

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
    // Derived scene: a real rectangular face, a gap and a distant complex
    // object. Test the conversion separately from the legacy BVH route.
    req.scene=std::make_shared<scenecompat::Runtime>();
    auto& derived=req.scene->renderScene;derived.gpuCacheIdentity=2;
    derived.mat.resize(1);derived.mat[0].colorMip.push_back({1,{0x00336699u}});
    auto a=triangle(0,4,0);
    a.a={-1,-1,4};a.b={1,-1,4};a.c={1,1,4};
    a.uv0={0,0,0};a.uv1={1,0,0};a.uv2={1,1,0};
    auto b=a;b.b=a.c;b.c={-1,1,4};b.uv1=a.uv2;b.uv2={0,1,0};
    // Real bridge stores triangle-specific edge dot products in UV.z.
    for(auto* o:{&a,&b}){
        const auto e1=o->b-o->a,e2=o->c-o->a;
        o->uv0.z=m3d::dot(e1,e1);
        o->uv1.z=m3d::dot(e1,e2);
        o->uv2.z=m3d::dot(e2,e2);
    }
    if(a.uv0.z==b.uv0.z)return 9;
    derived.obj={a,b};
    m3d::v16::ObjectInfo wall;wall.id="wall";wall.parent="Architecture/Palais";wall.firstTriangle=0;wall.triangleCount=2;
    req.scene->objects.push_back(wall);
    auto prepared=retro1985::scene25d::build(req);
    if(!prepared.valid||prepared.quads!=1||prepared.faces.size()!=1)return 3;
    auto wrong=b;wrong.uv2={.5f,1,0};
    if(retro1985::scene25d::mergePair(a,wrong))return 4;
    cam.eye={0,0,0};
    qputenv("M3D_1985_LEGACY_GEOMETRY","1");const auto legacy=retro1985::render(req,cam);
    qputenv("M3D_1985_LEGACY_GEOMETRY","0");const auto plane=retro1985::render(req,cam);
    if(!legacy.ok||!plane.ok||legacy.pixels!=plane.pixels)return 5;
    // A non-planar object far from the camera qualifies for a textured
    // cutout. The baked image must retain empty pixels as well as color.
    for(unsigned i=0;i<128;++i)derived.obj.push_back(triangle(4,20.f+float(i%2),0));
    m3d::v16::ObjectInfo statue;statue.id="statue";statue.parent="Place/Statue";statue.firstTriangle=2;statue.triangleCount=128;
    req.scene->objects.push_back(statue);derived.markGpuContentChanged();
    prepared=retro1985::scene25d::build(req);
    if(!prepared.valid||prepared.cardGroups!=1)return 6;
    auto& g=prepared.groups.back();
    const auto& card=retro1985::scene25d::bake(g,derived,2);
    if(!card.usable||std::count(card.pixels.begin(),card.pixels.end(),0u)==0||
       std::count(card.pixels.begin(),card.pixels.end(),0xff336699u)==0)return 7;
    const auto result=retro1985::render(req,cam);
    if(!result.ok||!result.renderer.contains("cards 1"))return 8;
    qInfo()<<"1985 scene conversion: exact quad, UV rejection, cutout bake and actual card draw PASS";
    return 0;
}

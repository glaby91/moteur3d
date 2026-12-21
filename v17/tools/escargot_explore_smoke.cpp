#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../moteur3d_v17_render.h"
#include "../escargot/footprint.h"
#include "../escargot/object_projected.h"
#include <QCoreApplication>
#include <QDebug>
#include <algorithm>
#include <random>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <QDir>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>
#include <set>
#include <QFile>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    if(app.arguments().size()<2||app.arguments().size()>3)return 2;
    qInstallMessageHandler([](QtMsgType,const QMessageLogContext&,const QString& message){
        const auto utf8=message.toUtf8();std::fprintf(stderr,"%s\n",utf8.constData());std::fflush(stderr);
    });
    _putenv_s("CSE_WARP_ESCARGOT_RESIDENT_007","1");
    _putenv_s("CSE_WARP_ESCARGOT_ADAPTIVE_008","0");
    _putenv_s("CSE_WARP_ESCARGOT_OBJECT_GPU","1");
    auto loaded=m3d::v16::loadScene(app.arguments().at(1));
    if(!loaded){qCritical()<<loaded.error;return 3;}
    auto built=m3d::v16::buildRuntime(loaded.scene,256);
    if(!built){qCritical()<<built.error;return 4;}
    cse::v17render::Request req;
    req.scene=std::make_shared<m3d::v16::Runtime>(std::move(built.runtime));
    req.sceneDatabase=std::make_shared<const m3d::v16::SceneDatabase>(loaded.scene);
    if(!cse::v17render::prepareEscargotScene(*req.scene))return 5;
    req.width=320;req.height=180;req.backend=6;
    auto& rt=*req.scene;
    auto it=std::find_if(rt.cameras.begin(),rt.cameras.end(),[](const auto& p){return p.id==QStringLiteral("v7_pool_fresco");});
    if(it==rt.cameras.end())return 6;
    m3d::setRasterPeripheralMultiresOverride(0);m3d::setRasterCloudsEnabled(false);
    m3d::setRasterHybridLightingEnabled(true);
    m3d::setRasterColorEnergyBalanceEnabled(true);m3d::setRasterFilmicTonemapEnabled(true);m3d::setRasterColorExposure(.85f);
    auto quality=m3d::rasterQualityProfile(m3d::RasterQualityProfile::High);
    quality.msaaSamples=1;quality.dynamicLod=false;
    std::wstring error;if(!m3d::setRasterQualitySettings(quality,error))return 7;
    m3d::updateLighting(rt.daylightHour);m3d::Stats shadowStats;
    auto shadow=m3d::buildShadow(rt.renderScene,shadowStats);
    const auto cam=m3d::v16::makeCamera(*it,req.width,req.height);
    // Compiled C++ parity check against the actual legacy clipping function, with real camera axes.
    namespace proj=m3d::escargot::projected;
    using m3d::V;
    std::mt19937 rng(0x600d);std::uniform_real_distribution<float> spread(-30.f,30.f),local(-2.f,2.f),extent(.001f,3.f);
    std::uniform_int_distribution<int> sx(0,req.width-1),sy(0,req.height-1);
    uint64_t rejects=0,tests=0;
    for(int i=0;i<10000;++i){
        const int x=sx(rng),y=sy(rng);const m3d::escargot::Rect footprint{x,y,1+sx(rng)%(req.width-x),1+sy(rng)%(req.height-y)};
        const V center=cam.eye+V{spread(rng),spread(rng),spread(rng)};
        std::array<proj::Box,32> boxes;proj::Box united{{std::numeric_limits<float>::infinity(),std::numeric_limits<float>::infinity(),std::numeric_limits<float>::infinity()},{-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity()}};
        for(auto& b:boxes){const V lo=center+V{local(rng),local(rng),local(rng)};b={lo,lo+V{extent(rng),extent(rng),extent(rng)}};proj::extendBox(united,b);}
        const bool rejected=proj::outsideFootprint(united,cam,footprint,req.width,req.height);rejects+=rejected;
        for(const auto& b:boxes){
            const auto a=m3d::escargot::projectBounds(b.lo,b.hi,cam,req.width,req.height),f=proj::fastBounds(b,cam,req.width,req.height);++tests;
            if(a.valid()!=f.valid()||(a.valid()&&(a.x!=f.x||a.y!=f.y||a.w!=f.w||a.h!=f.h))||(rejected&&proj::intersection(a,footprint).valid())){
                qCritical()<<"006 footprint parity failure"<<i;return 33;
            }
        }
    }
    const proj::Box cameraBox{cam.eye-V{.001f,.001f,.001f},cam.eye+V{.001f,.001f,.001f}};
    if(proj::outsideFootprint(cameraBox,cam,{0,0,1,1},req.width,req.height))return 34;
    qInfo()<<"006 actual footprint parity"<<qulonglong(tests)<<"triangles, skipped groups"<<qulonglong(rejects);
    auto A=cse::v17render::renderLumaTrace(req,cam,shadow);
    if(!A.ok){qCritical()<<QString::fromStdWString(A.reason);return 8;}
    // The normal toggle disables glass only. Test the separate benchmark
    // override and restore the original process environment before A/F16/004/006.
    char priorZ[64]{};const DWORD priorLen=GetEnvironmentVariableA("M3D_V17_ZREFLECT",priorZ,DWORD(sizeof(priorZ)));
    if(priorLen>=sizeof(priorZ))return 35;
    if(!SetEnvironmentVariableA("M3D_V17_ZREFLECT","0")||
       !SetEnvironmentVariableA("CSE_WARP_ESCARGOT_PROFILE_BASE_OFF","1"))return 35;
    auto noOptics=cse::v17render::renderLumaTrace(req,cam,shadow);
    if(!SetEnvironmentVariableA("CSE_WARP_ESCARGOT_PROFILE_BASE_OFF",nullptr)||
       !SetEnvironmentVariableA("M3D_V17_ZREFLECT",priorLen?priorZ:nullptr))return 35;
    if(!noOptics.ok||noOptics.stats.zReflectActive||noOptics.stats.zReflectEnabled){
        qCritical()<<"006 base-off isolation failed"<<noOptics.stats.zReflectActive;return 35;
    }
    qInfo()<<"006 base-off isolation verified (including water)";
    req.escargot=true;
    _putenv_s("CSE_WARP_ESCARGOT_OBJECT_GPU","0");
    _putenv_s("CSE_WARP_ESCARGOT_LEGACY_F16","1");
    auto F=cse::v17render::renderLumaTrace(req,cam,shadow);
    if(!F.ok||F.stats.zReflectActive||!F.renderer.contains("Z Escargot G F16"))return 18;
    _putenv_s("CSE_WARP_ESCARGOT_LEGACY_F16","0");
    _putenv_s("CSE_WARP_ESCARGOT_OBJECT_GPU","1");
    auto G=cse::v17render::renderLumaTrace(req,cam,shadow);
    if(!G.ok||G.stats.zReflectActive||!G.renderer.contains(QStringLiteral("Z Escargot Object 004"))||G.pixels.size()!=A.pixels.size()){
        qCritical()<<"Object004 failure:"<<G.ok<<G.renderer<<QString::fromStdWString(G.reason)<<"zReflect"<<G.stats.zReflectActive<<"pixels"<<G.pixels.size();return 9;
    }
    if(A.pixels==G.pixels||F.pixels==G.pixels){qCritical()<<"Object004 image did not differ from A or F16";return 10;}
    // Prove an optical signal, not just a different frame from Z Reflect.
    // Both images have identical pipelines; only water eligibility changes.
    namespace e=m3d::escargot;
    m3d::EscargotPacketBuild emptyPlan,waterPlan;
    emptyPlan.rasterDirect=waterPlan.rasterDirect=true;
    emptyPlan.rasterReceivers.assign(size_t(rt.objects.size())+1,0);
    waterPlan.rasterReceivers=emptyPlan.rasterReceivers;
    for(const auto& c:e::staticCandidates(rt,*req.sceneDatabase,e::Mode::Reflection))
        if(e::waterMaterial(rt.renderScene.mat[c.material]))waterPlan.rasterReceivers[c.object]=1;
    std::vector<uint32_t> waterOff,waterOn;
    auto optical=[&](const m3d::EscargotPacketBuild& plan,std::vector<uint32_t>& pixels){
        m3d::Stats st;m3d::EscargotBuildTiming timing;std::wstring error;
        if(!m3d::renderLumaTraceEscargotGpuBuiltPreview(rt.renderScene,rt.lumaTraceBvh4,shadow,cam,req.width,req.height,plan,pixels,st,timing,error)){
            qCritical()<<"Optical signal render failed"<<QString::fromStdWString(error);return false;
        }
        return pixels.size()==A.pixels.size()&&!st.zReflectActive;
    };
    if(!optical(emptyPlan,waterOff)||!optical(waterPlan,waterOn))return 22;
    uint64_t waterSignal=0,strongSignal=0;
    for(size_t j=0;j<waterOn.size();++j){
        const auto a=waterOn[j],b=waterOff[j];
        waterSignal+=(a&0xffffffu)!=(b&0xffffffu);
        int delta=0;for(int sh:{0,8,16})delta+=std::abs(int((a>>sh)&255)-int((b>>sh)&255));
        strongSignal+=delta>=12;
    }
    qInfo()<<"Water optical signal: changed pixels"<<qulonglong(waterSignal)<<"strong pixels"<<qulonglong(strongSignal);
    if(app.arguments().size()==3){
        QDir out(app.arguments().at(2));QDir().mkpath(out.absolutePath());
        QImage(reinterpret_cast<const uchar*>(waterOff.data()),req.width,req.height,req.width*4,QImage::Format_RGB32).save(out.filePath("water-off.png"));
        QImage(reinterpret_cast<const uchar*>(waterOn.data()),req.width,req.height,req.width*4,QImage::Format_RGB32).save(out.filePath("water-on.png"));
    }
    if(waterSignal<100||strongSignal<20){qCritical()<<"Water reflection missing or too weak";return 23;}
    _putenv_s("CSE_WARP_ESCARGOT_OBJECT_GPU","0");
    auto P=cse::v17render::renderLumaTrace(req,cam,shadow);
    if(!P.ok||P.stats.zReflectActive||!P.renderer.contains("Object 007")||P.stats.rays>e::projected::rayBudget||P.pixels.size()!=A.pixels.size()){
        qCritical()<<"Object007 failed"<<P.ok<<P.renderer<<QString::fromStdWString(P.reason)<<"rays"<<qulonglong(P.stats.rays);return 24;
    }
    e::projected::Session project(rt,*req.sceneDatabase,true);if(!project.valid())return 25;
    e::projected::Metrics pm;auto plan=project.build(cam,shadow,req.width,req.height,pm);
    if(pm.rays>e::projected::rayBudget||pm.triangles>e::projected::triangleBudget||!pm.triangles||!pm.receivers||!pm.water||
        !plan.resident.enabled||!plan.projectedVertices.empty()||plan.resident.blocks.empty()||plan.projectedRanges.size()!=pm.receivers){
        qCritical()<<"Object007 invalid planner metrics"<<pm.rays<<pm.triangles<<pm.receivers<<"catalogue"<<pm.catalogue<<"patches"<<pm.patches<<"visible"<<pm.visible<<"water"<<pm.water;return 26;
    }
    uint32_t end=0;
    for(const auto& r:plan.projectedRanges){
        if(r.first!=end||r.opaque%3||r.transparent%3||r.x<0||r.y<0||r.w<=0||r.h<=0||r.x+r.w>req.width||r.y+r.h>req.height){
            qCritical()<<"Object007 invalid projected layout"<<r.receiver;return 31;
        }
        end+=r.opaque+r.transparent;
    }
    if(end!=pm.triangles*3)return 32;
    uint64_t blockTriangles=0;for(const auto& b:plan.resident.blocks){if(!b.count||b.count>32||uint64_t(b.first)+b.count>rt.renderScene.obj.size())return 36;blockTriangles+=b.count;}
    if(blockTriangles!=pm.triangles||pm.submittedTriangles>e::projected::triangleBudget||pm.submittedTriangles<pm.triangles)return 36;
    // Same camera for 32 successive frames, then return from a moved camera.
    for(int i=0;i<32;++i){e::projected::Metrics t;const auto& same=project.build(cam,shadow,req.width,req.height,t);if(!t.reused||t.rays||same.projectedKey!=plan.projectedKey)return 37;}
    auto poseTest=*it;poseTest.eye.x+=.1f;poseTest.target.x+=.1f;
    e::projected::Metrics mm;project.build(m3d::v16::makeCamera(poseTest,req.width,req.height),shadow,req.width,req.height,mm);
    const auto& back=project.build(cam,shadow,req.width,req.height,mm);
    if(back.resident.blocks.size()!=plan.resident.blocks.size()||std::memcmp(back.resident.blocks.data(),plan.resident.blocks.data(),plan.resident.blocks.size()*sizeof(m3d::EscargotResidentBlock))||back.data!=plan.data)return 38;
    qInfo()<<"007 deterministic block catalogue and 32 static frames passed";
    e::projected::Session project008(rt,*req.sceneDatabase,true,true);if(!project008.valid())return 40;
    e::projected::Metrics m8;auto plan8=project008.build(cam,shadow,req.width,req.height,m8);
    if(m8.rays||!m8.triangles||!m8.receivers||m8.submittedTriangles>e::projected::triangleBudget)return 41;
    for(const auto& r:plan8.projectedRanges)if(r.resolutionPercent!=25&&r.resolutionPercent!=35&&r.resolutionPercent!=50&&r.resolutionPercent!=75)return 42;
    for(int i=0;i<32;++i){const auto& s8=project008.build(cam,shadow,req.width,req.height,m8);if(!m8.reused||m8.rays||s8.projectedKey!=plan8.projectedKey)return 43;}
    project008.build(m3d::v16::makeCamera(poseTest,req.width,req.height),shadow,req.width,req.height,m8);
    qInfo()<<"008 moved lock retained/lost"<<m8.lockedKept<<m8.lockedLost<<"index visits"<<m8.indexVisits<<"distance excluded"<<m8.distanceExcluded<<"cutoffs"<<m8.budgetCutoffs;
    if(m8.distanceExcluded&&!m8.budgetCutoffs)return 46;
    const auto& back8=project008.build(cam,shadow,req.width,req.height,m8);if(m8.rays||m8.submittedTriangles>e::projected::triangleBudget||back8.projectedRanges.empty())return 44;
    if(back8.data!=plan8.data||back8.resident.blocks.size()!=plan8.resident.blocks.size()||std::memcmp(back8.resident.blocks.data(),plan8.resident.blocks.data(),plan8.resident.blocks.size()*sizeof(m3d::EscargotResidentBlock)))return 47;
    std::vector<uint32_t> image8;if(!optical(plan8,image8)||image8.size()!=A.pixels.size())return 45;
    if(app.arguments().size()==3){QDir out(app.arguments().at(2));QDir().mkpath(out.absolutePath());QImage(reinterpret_cast<const uchar*>(image8.data()),req.width,req.height,req.width*4,QImage::Format_RGB32).save(out.filePath("Object008.png"));}
    qInfo()<<"008 zero rays, adaptive projection, static cache and movement budget smoke passed";
    auto empty=plan;empty.projectedKey=0;empty.projectedRanges.clear();empty.projectedVertices.clear();empty.resident.blocks.clear();std::fill(empty.data.begin()+4,empty.data.end(),0.f);
    std::vector<uint32_t> projectedOff;
    if(!optical(empty,projectedOff))return 27;
    uint64_t projectedSignal=0;
    for(size_t j=0;j<P.pixels.size();++j){int d=0;for(int shift:{0,8,16})d+=std::abs(int((P.pixels[j]>>shift)&255)-int((projectedOff[j]>>shift)&255));projectedSignal+=d>=12;}
    // Same projected path, identical camera/light; cached geometry uses zero queries.
    auto again=cse::v17render::renderLumaTrace(req,cam,shadow);
    if(!again.ok||again.stats.rays||again.pixels!=P.pixels){qCritical()<<"Object007 cache mismatch"<<again.renderer<<qulonglong(again.stats.rays);return 28;}
        // A sky-only pass has the same receiver map, Fresnel, opacity and sky fill.
    // The sole difference from the on-plan is the projected triangle geometry.
    auto skyOnly=plan;skyOnly.projectedKey=0;skyOnly.projectedVertices.clear();skyOnly.resident.blocks.clear();
    for(auto& r:skyOnly.projectedRanges){r.first=r.opaque=r.transparent=0;r.blockFirst=r.blockOpaque=r.blockTransparent=0;}
    // Limit the geometry-on/sky-only comparison specifically to the water.
    auto waterProjected=plan;waterProjected.projectedKey=0;
    for(size_t id=1;id<=size_t(rt.objects.size());++id){
        const auto& o=rt.objects[int(id)-1];
        if(o.triangleCount<=0||o.firstTriangle<0||size_t(o.firstTriangle)>=rt.renderScene.obj.size()||!e::waterMaterial(rt.renderScene.mat[rt.renderScene.obj[o.firstTriangle].mat])){
            waterProjected.data[4*(id+1)]=0;skyOnly.data[4*(id+1)]=0;
        }
    }
    std::vector<uint32_t> geometryOn,geometrySky;
    if(!optical(waterProjected,geometryOn)||!optical(skyOnly,geometrySky))return 30;
    uint64_t geometrySignal=0;
    for(size_t j=0;j<geometryOn.size();++j){
        int d=0;for(int shift:{0,8,16})d+=std::abs(int((geometryOn[j]>>shift)&255)-int((geometrySky[j]>>shift)&255));
        geometrySignal+=d>=12;
    }
    qInfo()<<"Projected geometry signal on water:"<<qulonglong(geometrySignal)<<"rays"<<pm.rays<<"triangles"<<pm.triangles<<"omitted"<<pm.omitted;
    if(app.arguments().size()==3){
        QDir out(app.arguments().at(2));QDir().mkpath(out.absolutePath());
        QImage(reinterpret_cast<const uchar*>(geometryOn.data()),req.width,req.height,req.width*4,QImage::Format_RGB32).save(out.filePath("Object007-water-geometry.png"));
        QImage(reinterpret_cast<const uchar*>(geometrySky.data()),req.width,req.height,req.width*4,QImage::Format_RGB32).save(out.filePath("Object007-water-sky-only.png"));
        QImage(reinterpret_cast<const uchar*>(P.pixels.data()),req.width,req.height,req.width*4,QImage::Format_RGB32).save(out.filePath("Object007.png"));
    }
    if(projectedSignal<20||geometrySignal<20){qCritical()<<"Object007 missing geometric signal"<<qulonglong(projectedSignal)<<qulonglong(geometrySignal);return 29;}
    auto pose=*it;pose.eye.x+=.075f;pose.target.x+=.075f;
    auto moved=m3d::v16::makeCamera(pose,req.width,req.height);
    auto M=cse::v17render::renderLumaTrace(req,moved,shadow);
    if(!M.ok||M.stats.zReflectActive||!M.renderer.contains(QStringLiteral("Z Escargot Object 007"))||M.pixels==P.pixels)return 11;
    req.escargot=false;
    auto restored=cse::v17render::renderLumaTrace(req,cam,shadow);
    if(!restored.ok||restored.pixels!=A.pixels)return 12;
    qInfo()<<"Escargot exploration integration: A / F16 / Object004 / Object007 / moved Object007 / A restore OK";
    // Same real HWND for both modes; no full-frame staging or QImage fallback.
    RECT bounds{0,0,req.width,req.height};
    AdjustWindowRect(&bounds,WS_OVERLAPPEDWINDOW,FALSE);
    HWND hwnd=CreateWindowExW(0,L"STATIC",L"Escargot native integration",
        WS_OVERLAPPEDWINDOW|WS_VISIBLE,0,0,bounds.right-bounds.left,bounds.bottom-bounds.top,
        nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!hwnd){qCritical()<<"Cannot create native test HWND"<<GetLastError();return 13;}
    struct WindowGuard{HWND hwnd;~WindowGuard(){m3d::releaseDirectX11NativeForCurrentThread();DestroyWindow(hwnd);}} guard{hwnd};
    req.nativeHandle=reinterpret_cast<quintptr>(hwnd);req.directPresent=true;
    auto nativeA=cse::v17render::renderLumaTrace(req,cam,shadow);
    const auto nativeOK=[](const auto& v){return v.ok&&!v.nativeFallback&&v.nativeFailure.isEmpty()&&v.pixels.empty()&&v.stats.readbackBufferCount==0;};
    const auto nativeG=[&](const auto& v){return nativeOK(v)&&!v.stats.zReflectActive&&v.renderer.contains(QStringLiteral("Z Escargot Object 007"))&&v.renderer.contains(QStringLiteral("swapchain"));};
    if(!nativeOK(nativeA)){qCritical()<<nativeA.nativeFailure<<QString::fromStdWString(nativeA.reason);return 14;}
    req.escargot=true;
    auto nativeF=cse::v17render::renderLumaTrace(req,cam,shadow);
    if(!nativeG(nativeF)){qCritical()<<nativeF.renderer<<nativeF.nativeFailure<<QString::fromStdWString(nativeF.reason);return 15;}
    auto nativeMoved=cse::v17render::renderLumaTrace(req,moved,shadow);
    if(!nativeG(nativeMoved))return 16;
    req.escargot=false;
    auto nativeRestore=cse::v17render::renderLumaTrace(req,cam,shadow);
    if(!nativeOK(nativeRestore)||nativeRestore.stats.zReflectActive!=nativeA.stats.zReflectActive)return 17;
    qInfo()<<"Native swapchain A / Object007 / moved Object007 / A restored, zero image readback";
    // Closed pool-side orbit: 64 camera steps at eye height 1.70 m, four cardinal looks and an exact return to the start.
    constexpr int poolLoopSteps=64;
    constexpr float poolCenterX=0.f,poolCenterZ=-32.f,poolRadiusX=27.8f,poolRadiusZ=14.8f,poolEyeY=1.70f,poolWaterY=.18f;
    std::vector<uint32_t> triangleOwner(rt.renderScene.obj.size(),0);
    for(size_t oi=0;oi<rt.objects.size();++oi){
        const auto& object=rt.objects[oi];
        if(object.firstTriangle<0||object.triangleCount<=0)continue;
        const size_t begin=size_t(object.firstTriangle);
        const size_t end=std::min(triangleOwner.size(),begin+size_t(object.triangleCount));
        for(size_t tri=begin;tri<end;++tri)triangleOwner[tri]=uint32_t(oi+1);
    }
    std::set<uint32_t> poolWaterReceivers;
    for(const auto& candidate:e::staticCandidates(rt,*req.sceneDatabase,e::Mode::Reflection))
        if(e::waterMaterial(rt.renderScene.mat[candidate.material]))poolWaterReceivers.insert(candidate.object);
    if(poolWaterReceivers.empty()){qCritical()<<"Pool sweep: no authored water receiver";return 48;}
    auto waterSourceObjects=[&](const m3d::EscargotPacketBuild& builtPlan){
        std::set<uint32_t> ids;
        for(const auto& range:builtPlan.projectedRanges){
            if(!poolWaterReceivers.count(range.receiver))continue;
            const size_t begin=range.blockFirst;
            const size_t end=std::min(builtPlan.resident.blocks.size(),begin+size_t(range.blockOpaque)+range.blockTransparent);
            for(size_t block=begin;block<end;++block){
                const uint32_t first=builtPlan.resident.blocks[block].first;
                if(first<triangleOwner.size()&&triangleOwner[first])ids.insert(triangleOwner[first]);
            }
        }
        return ids;
    };
    auto idsToJson=[&](const std::set<uint32_t>& ids){
        QJsonArray out;
        for(uint32_t id:ids)if(id>0&&size_t(id)<=rt.objects.size())out.append(rt.objects[size_t(id-1)].id);
        return out;
    };
    auto poseForLoopStep=[&](int step){
        const int point=step==poolLoopSteps?0:step;
        const float angle=2.f*3.14159265358979323846f*float(point)/float(poolLoopSteps);
        auto pose=*it;
        pose.eye.x=poolCenterX+poolRadiusX*std::cos(angle);
        pose.eye.y=poolEyeY;
        pose.eye.z=poolCenterZ+poolRadiusZ*std::sin(angle);
        pose.target.x=poolCenterX;pose.target.y=poolWaterY;pose.target.z=poolCenterZ;
        return pose;
    };
    auto samePlanContent=[](const m3d::EscargotPacketBuild& a,const m3d::EscargotPacketBuild& b){
        if(a.data!=b.data||a.projectedVertices!=b.projectedVertices||a.projectedRanges.size()!=b.projectedRanges.size()||
           a.resident.enabled!=b.resident.enabled||a.resident.blocks.size()!=b.resident.blocks.size())return false;
        for(size_t i=0;i<a.projectedRanges.size();++i){
            const auto& x=a.projectedRanges[i];const auto& y=b.projectedRanges[i];
            if(x.receiver!=y.receiver||x.first!=y.first||x.opaque!=y.opaque||x.transparent!=y.transparent||
               x.resolutionPercent!=y.resolutionPercent||x.x!=y.x||x.y!=y.y||x.w!=y.w||x.h!=y.h||
               x.blockFirst!=y.blockFirst||x.blockOpaque!=y.blockOpaque||x.blockTransparent!=y.blockTransparent)return false;
        }
        for(size_t i=0;i<a.resident.blocks.size();++i){
            const auto& x=a.resident.blocks[i];const auto& y=b.resident.blocks[i];
            if(x.first!=y.first||x.count!=y.count)return false;
        }
        return true;
    };
    std::vector<uint32_t> firstWaterSources,lastWaterSources;
    std::vector<uint32_t> previousPixels,firstPixels,lastPixels;
    m3d::EscargotPacketBuild firstPlanSnapshot;
    bool returnPlanContentEqual=false;
    uint64_t totalAdded=0,totalRemoved=0,totalChangedPixels=0,totalLockedLost=0,totalBudgetCutoffs=0;
    QJsonArray sweepFrames,cardinalViews;
    e::projected::Session poolSweep(rt,*req.sceneDatabase,true,true);
    if(!poolSweep.valid())return 49;
    _putenv_s("CSE_WARP_ESCARGOT_RESIDENT_007","1");
    _putenv_s("CSE_WARP_ESCARGOT_ADAPTIVE_008","1");
    _putenv_s("CSE_WARP_ESCARGOT_OBJECT_GPU","0");
    _putenv_s("CSE_WARP_ESCARGOT_LEGACY_F16","0");
    _putenv_s("M3D_V17_ZREFLECT","0");
    req.escargot=true;req.nativeHandle=0;req.directPresent=false;
    QDir sweepDir;
    if(app.arguments().size()==3){
        const QDir root(app.arguments().at(2));
        if(!QDir().mkpath(root.filePath("pool-camera-sweep")))return 50;
        sweepDir=QDir(root.filePath("pool-camera-sweep"));
    }
    for(int step=0;step<=poolLoopSteps;++step){
        const auto pose=poseForLoopStep(step);
        const auto view=m3d::v16::makeCamera(pose,req.width,req.height);
        e::projected::Metrics sweepMetrics;
        const auto& planned=poolSweep.build(view,shadow,req.width,req.height,sweepMetrics);
        if(!planned.resident.enabled||planned.projectedRanges.empty()||sweepMetrics.submittedTriangles>e::projected::triangleBudget)return 51;
        const auto selected=waterSourceObjects(planned);
        std::set<uint32_t> added,removed;
        if(step>0)for(uint32_t id:selected)if(!std::binary_search(lastWaterSources.begin(),lastWaterSources.end(),id))added.insert(id);
        if(step>0)for(uint32_t id:lastWaterSources)if(!selected.count(id))removed.insert(id);
        totalAdded+=added.size();totalRemoved+=removed.size();
        totalLockedLost+=sweepMetrics.lockedLost;totalBudgetCutoffs+=sweepMetrics.budgetCutoffs;
        const auto rendered= cse::v17render::renderLumaTrace(req,view,shadow);
        if(!rendered.ok||rendered.stats.zReflectActive||!rendered.renderer.contains(QStringLiteral("module 016"))||rendered.pixels.size()!=A.pixels.size()){
            qCritical()<<"Pool sweep ZE2 module 016 render failed"<<step<<rendered.ok<<rendered.renderer<<rendered.stats.zReflectActive<<QString::fromStdWString(rendered.reason);
            return 52;
        }
        uint64_t changedPixels=0,absoluteDelta=0;
        if(!previousPixels.empty()){
            for(size_t p=0;p<rendered.pixels.size();++p){
                const uint32_t a=previousPixels[p],b=rendered.pixels[p];
                if((a&0xffffffu)!=(b&0xffffffu))++changedPixels;
                for(int shift:{0,8,16})absoluteDelta+=uint64_t(std::abs(int((a>>shift)&255)-int((b>>shift)&255)));
            }
        }
        totalChangedPixels+=changedPixels;
        QString angleLabel=QStringLiteral("orbit");
        if(step==0)angleLabel=QStringLiteral("angle-1-x-plus");
        else if(step==poolLoopSteps/4)angleLabel=QStringLiteral("angle-2-z-plus");
        else if(step==poolLoopSteps/2)angleLabel=QStringLiteral("angle-3-x-minus");
        else if(step==3*poolLoopSteps/4)angleLabel=QStringLiteral("angle-4-z-minus");
        else if(step==poolLoopSteps)angleLabel=QStringLiteral("angle-1-return");
        QJsonObject frame{
            {"step",step},{"angleDegrees",360.0*double(step%poolLoopSteps)/double(poolLoopSteps)},
            {"angleLabel",angleLabel},{"eye",QJsonArray{pose.eye.x,pose.eye.y,pose.eye.z}},
            {"target",QJsonArray{pose.target.x,pose.target.y,pose.target.z}},
            {"waterReceiverCount",int(poolWaterReceivers.size())},{"waterSourceCount",int(selected.size())},
            {"waterSourceIds",idsToJson(selected)},{"addedSourceIds",idsToJson(added)},{"removedSourceIds",idsToJson(removed)},
            {"addedSources",int(added.size())},{"removedSources",int(removed.size())},
            {"receivers",int(sweepMetrics.receivers)},{"waterReceivers",int(sweepMetrics.water)},
            {"sources",int(sweepMetrics.sources)},{"triangles",int(sweepMetrics.triangles)},
            {"submittedTriangles",int(sweepMetrics.submittedTriangles)},{"omitted",int(sweepMetrics.omitted)},
            {"lockedKept",int(sweepMetrics.lockedKept)},{"lockedLost",int(sweepMetrics.lockedLost)},
            {"budgetCutoffs",int(sweepMetrics.budgetCutoffs)},{"distanceExcluded",int(sweepMetrics.distanceExcluded)},
            {"projectedKey",QString::number(qulonglong(planned.projectedKey))},
            {"renderer",rendered.renderer},{"rays",double(rendered.stats.rays)},
            {"renderMs",double(rendered.stats.ms)},{"changedPixelsFromPrevious",double(changedPixels)},
            {"meanAbsRgbDeltaFromPrevious",previousPixels.empty()?0.0:double(absoluteDelta)/(3.0*double(rendered.pixels.size()))}
        };
        sweepFrames.append(frame);
        if(step%16==0||step==poolLoopSteps){
            const int card=step==poolLoopSteps?4:step/16;
            const QString imageName=angleLabel+QStringLiteral(".png");
            if(app.arguments().size()==3){
                const QImage image(reinterpret_cast<const uchar*>(rendered.pixels.data()),req.width,req.height,req.width*4,QImage::Format_RGB32);
                if(!image.save(sweepDir.filePath(imageName)))return 53;
            }
            cardinalViews.append(QJsonObject{{"step",step},{"label",angleLabel},{"image",imageName},
                {"eye",QJsonArray{pose.eye.x,pose.eye.y,pose.eye.z}},{"target",QJsonArray{pose.target.x,pose.target.y,pose.target.z}}});
            qInfo()<<"Pool camera angle"<<card+1<<angleLabel<<"sources"<<selected.size()<<"locked kept/lost"<<sweepMetrics.lockedKept<<sweepMetrics.lockedLost
                   <<"triangles"<<sweepMetrics.submittedTriangles<<"changed pixels"<<changedPixels<<"render"<<rendered.renderer;
        }
        if(step==0){firstWaterSources.assign(selected.begin(),selected.end());firstPlanSnapshot=planned;firstPixels=rendered.pixels;}
        lastWaterSources.assign(selected.begin(),selected.end());
        if(step==poolLoopSteps){returnPlanContentEqual=samePlanContent(firstPlanSnapshot,planned);lastPixels=rendered.pixels;}
        previousPixels=rendered.pixels;
    }
    uint64_t returnChangedPixels=0;
    for(size_t p=0;p<std::min(firstPixels.size(),lastPixels.size());++p)if((firstPixels[p]&0xffffffu)!=(lastPixels[p]&0xffffffu))++returnChangedPixels;
    const bool returnSourcesEqual=firstWaterSources==lastWaterSources;
    const bool returnImageEqual=firstPixels==lastPixels;
    qInfo()<<"Pool 360-degree sweep complete: 64 steps, 4 ground-level angles; return source/plan/image parity"
           <<returnSourcesEqual<<returnPlanContentEqual<<returnImageEqual<<"changed pixels"<<returnChangedPixels
           <<"source additions/removals"<<totalAdded<<totalRemoved<<"lock losses"<<totalLockedLost<<"budget cutoffs"<<totalBudgetCutoffs;
    if(app.arguments().size()==3){
        QJsonObject report{{"sceneRevision","V17.648"},{"pathType","closed elliptical loop around the pool"},
            {"uniquePositions",poolLoopSteps},{"frames",poolLoopSteps+1},{"cardinalAngles",4},
            {"cameraEyeHeightM",1.7},{"waterSurfaceTargetY",0.18},
            {"poolCenter",QJsonArray{poolCenterX,poolWaterY,poolCenterZ}},
            {"pathRadii",QJsonArray{poolRadiusX,poolRadiusZ}},
            {"waterReceiverIds",idsToJson(poolWaterReceivers)},{"cardinalViews",cardinalViews},{"framesDetail",sweepFrames},
            {"returnWaterSourcesEqual",returnSourcesEqual},{"returnPlanContentEqual",returnPlanContentEqual},
            {"returnImageEqual",returnImageEqual},{"returnChangedPixels",double(returnChangedPixels)},
            {"totalSourceAdds",double(totalAdded)},{"totalSourceRemovals",double(totalRemoved)},{"totalInterframeChangedPixels",double(totalChangedPixels)},
            {"totalLockedLost",double(totalLockedLost)},{"totalBudgetCutoffs",double(totalBudgetCutoffs)},
            {"note","HLSL LumaTrace Object 008 is rendered at every path point using software WARP; the JSON records pool-only projected source IDs, selection churn, budget losses and exact return-to-start parity."}};
        QFile reportFile(sweepDir.filePath("pool-camera-sweep.json"));
        if(!reportFile.open(QIODevice::WriteOnly)||reportFile.write(QJsonDocument(report).toJson(QJsonDocument::Indented))<0)return 54;
    }
    qInfo()<<"Native swapchain A / Object007 / moved Object007 / A restored, zero image readback";
    if(app.arguments().size()==3){
        QDir out(app.arguments().at(2));if(!QDir().mkpath(out.absolutePath()))return 19;
        auto save=[&](const auto& r,const QString& name){return QImage(reinterpret_cast<const uchar*>(r.pixels.data()),req.width,req.height,req.width*4,QImage::Format_RGB32).save(out.filePath(name));};
        if(!save(A,"A.png")||!save(F,"F16.png")||!save(G,"Object004.png")||!save(P,"Object007.png")||!save(M,"Object007-moved.png"))return 20;
        QJsonObject report{{"A_ms",double(A.stats.ms)},{"F16_ms",double(F.stats.ms)},{"Object004_ms",double(G.stats.ms)},{"native_A_submit_ms",double(nativeA.stats.ms)},{"native_Object007_submit_ms",double(nativeF.stats.ms)},{"native_readback",int(nativeF.stats.readbackBufferCount)},{"Object007_ms",double(P.stats.ms)},{"Object007_cached_ms",double(again.stats.ms)},{"Object007_moved_ms",double(M.stats.ms)},{"Object007_catalogue",double(pm.catalogue)},{"Object007_patches",double(pm.patches)},{"Object007_visible_patches",double(pm.visible)},{"Object007_water_receivers",double(pm.water)},{"Object007_rays",double(pm.rays)},{"Object007_triangles",double(pm.triangles)},{"Object007_omitted",double(pm.omitted)},{"Object007_signal_pixels",double(projectedSignal)},{"Object007_water_geometry_signal_pixels",double(geometrySignal)},{"water_signal_pixels",double(waterSignal)},{"water_strong_signal_pixels",double(strongSignal)},{"note","Single warm/cold smoke timings on software WARP, not hardware FPS. Pixel output differs from A and F16; movement and A restoration verified, not proof of visual parity."}};
        QFile f(out.filePath("object005-summary.json"));if(!f.open(QIODevice::WriteOnly))return 21;f.write(QJsonDocument(report).toJson());
    }
    return 0;
}


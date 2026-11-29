#include "../moteur3d_v17_render.h"
#include "../telemetry/z_telemetry.h"
#include "../telemetry/frame_snapshot.h"
#include "v17_build_info.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QImage>
#include <QDebug>
#include <QElapsedTimer>
#include <QSysInfo>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <dxgi.h>
#include <windows.h>

using namespace cse::v17render;
namespace {
struct Case { bool lt2,escargot; };
QString adapterLabel(){
    IDXGIFactory1* f=nullptr; IDXGIAdapter1* a=nullptr; QString name;
    if(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&f)))){
        if(SUCCEEDED(f->EnumAdapters1(0,&a))){DXGI_ADAPTER_DESC1 d{};if(SUCCEEDED(a->GetDesc1(&d)))name=QString::fromWCharArray(d.Description);a->Release();}
        f->Release();
    }
    return name;
}
void option(const char* name,const char* value){_putenv_s(name,value);SetEnvironmentVariableA(name,value);}
double percentile(std::vector<double> v,double p){
    if(v.empty())return 0;
    std::sort(v.begin(),v.end());return v[size_t(std::ceil(p*v.size()))-1];
}
bool append(QFile& f,const QJsonObject& d){
    auto line=QJsonDocument(d).toJson(QJsonDocument::Compact);line.append('\n');
    return f.write(line)==line.size()&&f.flush();
}
struct SessionGuard {
    cse::telemetry::Session& s; bool active=false;
    ~SessionGuard(){if(active){s.stop();qInfo()<<"GitHub telemetry files sent:"<<s.uploadPending();}}
};
struct WindowGuard {
    HWND hwnd=nullptr;
    ~WindowGuard(){m3d::releaseDirectX11NativeForCurrentThread();if(hwnd)DestroyWindow(hwnd);}
};
bool pump(){MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){if(msg.message==WM_QUIT)return false;TranslateMessage(&msg);DispatchMessageW(&msg);}return true;}
QJsonObject caseInfo(Case c,const QString& id,float hour,const QString& phase,bool native){
    return {{"lt2_requested",c.lt2},{"escargot_requested",c.escargot},{"camera",id},{"hour",double(hour)},{"phase",phase},{"native",native}};
}
bool renderOne(Request& req,const m3d::ShadowMap& shadow,Case c,const m3d::v16::CameraPreset& pose,Result& result){
    const auto camera=m3d::v16::makeCamera(pose,req.width,req.height);
    QElapsedTimer clock;clock.start();
    auto b=renderLumaTrace(req,camera,shadow);
    result.telemetryWallMs=clock.nsecsElapsed()/1e6;result.milliseconds=b.stats.ms;
    result.telemetryStats=b.stats;result.escargotTelemetry=b.escargotTelemetry;
    result.renderer=b.renderer;result.backendIndex=6;result.telemetryEscargot=c.escargot;
    result.telemetryWidth=req.width;result.telemetryHeight=req.height;result.cameraPose=pose;
    result.telemetryHour=req.renderHour;result.telemetryShadowHour=req.renderHour;
    result.directPresented=req.directPresent&&b.ok&&!b.nativeFallback;
    if(!b.ok||b.nativeFallback||!b.nativeFailure.isEmpty()||b.stats.lumaTrace2Enabled!=c.lt2||
       (c.escargot&&(!b.renderer.contains(QStringLiteral("Object 008"))||b.stats.zReflectActive!=0))||
       (!c.escargot&&(b.stats.zReflectActive!=0||b.stats.zReflectEnabled))||
       (req.directPresent&&b.stats.readbackBufferCount!=0))return false;
    if(!req.directPresent){
        if(b.pixels.size()!=size_t(req.width)*size_t(req.height))return false;
        result.image=QImage(reinterpret_cast<const uchar*>(b.pixels.data()),req.width,req.height,req.width*4,QImage::Format_RGB32).copy();
    }
    return true;
}
bool runCase(Request& req,const m3d::ShadowMap& shadow,Case c,const m3d::v16::CameraPreset& origin,
             const QString& phase,const QString& revision,int warmup,int count,QFile& frames,QFile& summaries,QDir out,
             cse::telemetry::Session& telemetry,bool send){
    m3d::setLumaTrace2Enabled(c.lt2);
    req.escargot=c.escargot;
    std::vector<double> times,reported;unsigned pending=0;uint64_t submitted=0;
    Result result;
    const auto info=caseInfo(c,origin.id,req.renderHour,phase,req.directPresent);
    QJsonObject last;
    for(int i=-warmup;i<count;++i){
        if(!pump())return false;
        auto pose=origin;
        if(phase==QStringLiteral("moving")&&i>=0){
            const float angle=float(.20*std::sin(6.283185307179586*double(i)/std::max(1,count-1)));
            const auto d=pose.target-pose.eye;const float cs=std::cos(angle),sn=std::sin(angle);
            pose.target=pose.eye+m3d::V{cs*d.x+sn*d.z,d.y,-sn*d.x+cs*d.z};
        }
        if(!renderOne(req,shadow,c,pose,result)){
            auto fail=info;fail.insert("type","benchmark_error");fail.insert("frame",i);fail.insert("lt2_actual",result.telemetryStats.lumaTrace2Enabled);
            append(summaries,fail);if(send)telemetry.event("benchmark_error",fail);
            qCritical()<<"LT2 campaign validation failed"<<origin.id<<phase<<i;return false;
        }
        cse::telemetry::SnapshotContext ctx;ctx.sceneValid=true;
        ctx.triangles=req.scene->renderScene.obj.size();ctx.materials=req.scene->renderScene.mat.size();ctx.lights=req.scene->renderScene.lights.size();
        ctx.msaa=1;ctx.textureResolution=0;
        last=cse::telemetry::frameSnapshot(result,revision,ctx);
        for(auto it=info.begin();it!=info.end();++it)last.insert(it.key(),it.value());
        last.insert("type","benchmark_frame");last.insert("frame",i);last.insert("warmup",i<0);
        if(!append(frames,last))return false;
        if(i<0)continue;
        times.push_back(result.telemetryWallMs);reported.push_back(result.milliseconds);
        pending+=result.telemetryStats.lumaTrace2Pending;
        submitted+=result.telemetryStats.lumaTrace2Submitted;
        if(send)telemetry.tick();
    }
    double sum=0;for(double t:times)sum+=t;
    QJsonObject summary=last;summary.insert("type","benchmark_case");summary.insert("frames",count);
    summary.insert("warmup_frames",warmup);summary.insert("mean_wall_ms",sum/count);
    summary.insert("p50_wall_ms",percentile(times,.5));summary.insert("p95_wall_ms",percentile(times,.95));
    summary.insert("p99_wall_ms",percentile(times,.99));summary.insert("max_wall_ms",percentile(times,1.));
    summary.insert("p50_render_ms",percentile(reported,.5));summary.insert("p95_render_ms",percentile(reported,.95));
    summary.insert("throughput_fps",sum>0?1000.*count/sum:0.);summary.insert("pending_frames",int(pending));
    summary.insert("total_submitted",double(submitted));
    if(!result.image.isNull()){
        const QString filename=QStringLiteral("%1_%2_%3_%4_%5.png").arg(origin.id).arg(req.renderHour).arg(c.lt2?2:1).arg(c.escargot?1:0).arg(phase);
        if(!result.image.save(out.filePath(filename)))return false;
        summary.insert("capture",filename);
    }
    if(!append(summaries,summary))return false;
    if(send)telemetry.event("benchmark_case",summary);
    return true;
}
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    QCoreApplication::setApplicationName(QStringLiteral("CSE WARP Beta X V%1").arg(CSE_WARP_PRODUCT_VERSION));
    const auto args=app.arguments();
    if(args.size()<3){qCritical()<<"Usage: v17_lt2_campaign scene.json output [--smoke] [--native] [--upload]";return 2;}
    const bool smoke=args.contains("--smoke"),native=args.contains("--native"),send=args.contains("--upload");
    if(smoke&&native)return 2;
    QDir out(args[2]);if(!QDir().mkpath(out.absolutePath()))return 3;
    QFile frames(out.filePath("frames.jsonl")),summaries(out.filePath("summary.jsonl"));
    if(!frames.open(QIODevice::WriteOnly|QIODevice::NewOnly)||!summaries.open(QIODevice::WriteOnly|QIODevice::NewOnly))return 3;
    QFile sf(args[1]);if(!sf.open(QIODevice::ReadOnly))return 4;
    const QString revision=QJsonDocument::fromJson(sf.readAll()).object().value("revision").toString();sf.close();
    if(revision.isEmpty())return 4;
    const int width=smoke?320:1280,height=smoke?180:720,tex=smoke?256:2048;
    QJsonObject metadata{{"type","benchmark_start"},{"engine",QStringLiteral(CSE_WARP_PRODUCT_VERSION)},
        {"build",QStringLiteral(CSE_WARP_CI_BUILD)},{"commit",QStringLiteral(CSE_WARP_GIT_SHA)},{"lt2_revision","002"},
        {"scene",revision},{"os",QSysInfo::prettyProductName()},{"adapter",adapterLabel()},{"warp_requested",qEnvironmentVariableIntValue("M3D_V16_FORCE_WARP")==1},
        {"native",native},{"width",width},{"height",height},{"texture_resolution",tex},{"smoke",smoke}};
    if(!append(summaries,metadata))return 3;
    auto& telemetry=cse::telemetry::session();SessionGuard session{telemetry};
    if(send){session.active=telemetry.start(metadata);if(!session.active){qCritical()<<"Close the other telemetry-enabled engine before running this campaign.";return 5;}}
    option("M3D_V17_LUMATRACE2_AREA_POLICY","1");option("M3D_V17_LUMATRACE2_BUDGET","512");
    option("CSE_WARP_ESCARGOT_RESIDENT_007","1");option("CSE_WARP_ESCARGOT_ADAPTIVE_008","1");
    option("CSE_WARP_ESCARGOT_OBJECT_GPU","0");option("CSE_WARP_ESCARGOT_LEGACY_F16","0");
    option("M3D_V17_ZREFLECT","0");option("CSE_WARP_ESCARGOT_PROFILE_BASE_OFF","1");
    option("CSE_WARP_ESCARGOT_PROFILE","0");option("CSE_WARP_DX_BENCH_PRESENT_INTERVAL","0");
    option("M3D_V17_STATIC_GEOMETRY_PREP","1");
    auto loaded=m3d::v16::loadScene(args[1]);if(!loaded)return 6;
    auto built=m3d::v16::buildRuntime(loaded.scene,tex);if(!built)return 7;
    Request req;req.scene=std::make_shared<m3d::v16::Runtime>(std::move(built.runtime));
    req.sceneDatabase=std::make_shared<const m3d::v16::SceneDatabase>(loaded.scene);
    req.width=width;req.height=height;req.backend=6;req.directPresent=native;
    if(!prepareEscargotScene(*req.scene))return 8;
    WindowGuard window;
    if(native){
        SetProcessDPIAware();
        window.hwnd=CreateWindowExW(0,L"STATIC",L"CSE WARP LumaTrace 2 benchmark",WS_OVERLAPPEDWINDOW|WS_VISIBLE,0,0,width+16,height+40,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!window.hwnd)return 9;
        req.nativeHandle=reinterpret_cast<quintptr>(window.hwnd);
    }
    m3d::setRasterPeripheralMultiresOverride(0);m3d::setRasterCloudsEnabled(false);
    m3d::setRasterHybridLightingEnabled(true);
    auto quality=m3d::rasterQualityProfile(m3d::RasterQualityProfile::High);quality.msaaSamples=1;quality.dynamicLod=false;
    std::wstring error;if(!m3d::setRasterQualitySettings(quality,error))return 10;
    const QStringList ids=smoke?QStringList{"v7_pool_fresco"}:QStringList{"v7_pool_fresco","v4_face","v7_curtain_wall_detail","v8_stair_first_landing"};
    const std::vector<float> hours=smoke?std::vector<float>{14.75f}:std::vector<float>{14.75f,23.f};
    int completed=0;
    for(float hour:hours){
        req.renderHour=hour;req.shadowHour=hour;m3d::updateLighting(hour);
        m3d::Stats st;auto shadow=m3d::buildShadow(req.scene->renderScene,st);
        for(const auto& id:ids){
            const auto& cameras=req.scene->cameras;
            auto it=std::find_if(cameras.begin(),cameras.end(),[&](const auto& x){return x.id==id;});if(it==cameras.end())return 11;
            for(Case c:{Case{false,false},Case{true,false},Case{false,true},Case{true,true}}){
                for(const auto& phase:(smoke?QStringList{"static"}:QStringList{"static","moving"})){
                    if(!runCase(req,shadow,c,*it,phase,revision,smoke?2:8,smoke?3:32,frames,summaries,out,telemetry,session.active))return 12;
                    ++completed;
                }
            }
        }
    }
    QJsonObject end{{"type","benchmark_end"},{"completed_cases",completed},{"expected_cases",smoke?4:64},{"scene",revision}};
    if(!append(summaries,end))return 13;
    if(session.active)telemetry.event("benchmark_end",end);
    return completed==(smoke?4:64)?0:14;
}

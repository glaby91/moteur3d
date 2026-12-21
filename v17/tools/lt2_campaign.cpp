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
#include <QRegularExpression>
#include <cstdio>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <QImageReader>
#include <dxgi.h>
#include <windows.h>

using namespace cse::v17render;
namespace {
struct Case { bool lt2,escargot; int backend=6; bool screen=false; bool surface=false; };
QString caseName(Case c){if(c.surface)return c.escargot?QStringLiteral("LT25_Escargot_on"):QStringLiteral("LT2_V15");if(c.backend==4)return c.escargot?QStringLiteral("DX11_Escargot_on"):QStringLiteral("DX11");if(c.backend==5)return c.escargot?QStringLiteral("Vulkan_Escargot_on"):QStringLiteral("Vulkan");if(c.screen)return QStringLiteral("LT2010_Escargot_off");return QStringLiteral("LT%1_Escargot_%2").arg(c.lt2?2:1).arg(c.escargot?QStringLiteral("on"):QStringLiteral("off"));}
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
    ~WindowGuard(){m3d::releaseVulkanDirectForCurrentThread();m3d::releaseVulkanPreviewForCurrentThread();m3d::releaseDirectX11NativeForCurrentThread();if(hwnd)DestroyWindow(hwnd);}
};
bool pump(){MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){if(msg.message==WM_QUIT)return false;TranslateMessage(&msg);DispatchMessageW(&msg);}return true;}
QJsonObject caseInfo(Case c,const QString& id,float hour,const QString& phase,bool native){
    return {{"backend",c.backend},{"configuration",caseName(c)},{"lt2_requested",c.lt2},{"lt2_screen_requested",c.screen},{"lt15_requested",c.surface},{"escargot_requested",c.escargot},{"camera",id},{"hour",double(hour)},{"phase",phase},{"native",native}};
}
bool renderOne(Request& req,const m3d::ShadowMap& shadow,Case c,const m3d::v16::CameraPreset& pose,Result& result,int requestedMsaa=1){
    const auto camera=m3d::v16::makeCamera(pose,req.width,req.height);
    QElapsedTimer clock;clock.start();
    auto b=c.backend==4?renderD3D11Raster(req,camera,shadow):c.backend==5?renderVulkanRaster(req,camera,shadow):renderLumaTrace(req,camera,shadow);
    result.telemetryWallMs=clock.nsecsElapsed()/1e6;result.milliseconds=b.stats.ms;
    result.telemetryStats=b.stats;result.escargotTelemetry=b.escargotTelemetry;
    result.renderer=b.renderer;result.backendIndex=c.backend;result.telemetryEscargot=c.escargot;
    result.telemetryWidth=req.width;result.telemetryHeight=req.height;result.cameraPose=pose;
    result.telemetryHour=req.renderHour;result.telemetryShadowHour=req.renderHour;
    result.directPresented=req.directPresent&&b.ok&&!b.nativeFallback;
    // Check the effective path on every frame, including fixed-pose captures.
    const char* opticalRequest=c.escargot?std::getenv("CSE_WARP_ESCARGOT_MODE"):nullptr;
    if(opticalRequest&&b.ok){
        const auto mode=QString::fromLatin1(opticalRequest);
        if((mode==QStringLiteral("ZE2")||mode==QStringLiteral("008C"))&&!b.renderer.contains(mode)){
            qWarning()<<"Optical path mismatch"<<mode<<b.renderer;return false;
        }
    }
    if(!b.ok||!b.stats.gpu||b.nativeFallback||!b.nativeFailure.isEmpty()||b.stats.lumaTrace2Enabled!=c.lt2||b.stats.lumaTrace2ScreenActive!=c.screen||b.stats.lumaTrace15Enabled!=c.surface||
       (c.surface&&(!b.stats.lumaTrace15Charts||!b.stats.lumaTrace15Mapped||b.stats.lumaTrace15VisibilityCells>b.stats.lumaTrace15RayCap))||b.stats.rasterMsaaActual!=requestedMsaa||
       (c.escargot&&(b.featureFallback||!b.escargotTelemetry.available||b.stats.zReflectActive!=0))||
       (c.backend==6&&!c.escargot&&(b.stats.zReflectActive!=0||b.stats.zReflectEnabled))||
       (req.directPresent&&b.stats.readbackBufferCount!=0)){
        qWarning()<<"Renderer rejected:"<<caseName(c)<<"native fallback:"<<b.nativeFallback<<"MSAA requested/actual:"<<requestedMsaa<<b.stats.rasterMsaaActual<<"GPU:"<<b.stats.gpu<<"LT2 requested/actual:"<<c.lt2<<b.stats.lumaTrace2Enabled<<"LT15 requested/actual:"<<c.surface<<b.stats.lumaTrace15Enabled<<"readback buffers:"<<b.stats.readbackBufferCount<<"reason:"<<QString::fromStdWString(b.reason)<<b.nativeFailure<<b.featureFailure;return false;
    }
    if(!req.directPresent){
        if(b.pixels.size()!=size_t(req.width)*size_t(req.height))return false;
        result.image=QImage(reinterpret_cast<const uchar*>(b.pixels.data()),req.width,req.height,req.width*4,QImage::Format_RGB32).copy();
    }
    return true;
}
bool runCase(Request& req,const m3d::ShadowMap& shadow,Case c,const m3d::v16::CameraPreset& origin,
             const QString& phase,const QString& revision,int tex,int anisotropy,int warmup,int count,QFile& frames,QFile& summaries,QDir out,
             cse::telemetry::Session& telemetry,bool send,int durationMs=0,bool signalCapture=false,int sampleMs=0,int requestedMsaa=1){
    option("M3D_V17_LUMATRACE2_V15",c.surface?"1":"0");
    m3d::setLumaTrace2Enabled(c.lt2);
    req.backend=c.backend;req.escargot=c.escargot;
    qInfo().noquote()<<caseName(c)<<origin.id<<req.renderHour<<phase;
    std::vector<double> times,reported,presentTimes,beforePresentTimes,gpuTimes,gpuMainTimes,gpuCopyTimes,gpuComputeTimes,gpuAges,warmupTimes;
    uint32_t maxReceivers=0,maxDeferred=0,maxOpticalTriangles=0;
    std::vector<double> opticalTimes,planTimes;
    double maxComputeMs=0.,maxPresentMs=0.,maxFrameMs=0.;
    int worstFrame=-1;
    unsigned pending=0,stalls=0;uint64_t submitted=0;
    Result result;
    const auto info=caseInfo(c,origin.id,req.renderHour,phase,req.directPresent);
    QJsonObject last;
    QElapsedTimer measured;
    qint64 lastSample=-1;
    for(int i=-warmup;i<count||durationMs>0;++i){
        if(!pump())return false;
        if(i==0){
            if(signalCapture){
                QFile ready(out.filePath("gpu-ready"));
                if(!ready.open(QIODevice::WriteOnly|QIODevice::NewOnly))return false;
                ready.close();
                QElapsedTimer wait;wait.start();
                while(!QFile::exists(out.filePath("gpu-go"))){
                    if(wait.elapsed()>30000||!pump())return false;
                    Sleep(10);
                }
            }
            measured.start();
        }
        if(i>0&&durationMs>0&&measured.elapsed()>=durationMs)break;
        auto pose=origin;
        if(phase==QStringLiteral("moving")&&i>=0){
            const double progress=durationMs>0?std::min(1.0,double(measured.elapsed())/durationMs):double(i)/std::max(1,count-1);
            const float angle=float(.20*std::sin(6.283185307179586*progress));
            const auto d=pose.target-pose.eye;const float cs=std::cos(angle),sn=std::sin(angle);
            pose.target=pose.eye+m3d::V{cs*d.x+sn*d.z,d.y,-sn*d.x+cs*d.z};
        }
        if(!renderOne(req,shadow,c,pose,result,requestedMsaa)){
            auto fail=info;fail.insert("type","benchmark_error");fail.insert("frame",i);fail.insert("lt2_actual",result.telemetryStats.lumaTrace2Enabled);fail.insert("lt2_screen_actual",result.telemetryStats.lumaTrace2ScreenActive);
            append(summaries,fail);if(send)telemetry.event("benchmark_error",fail);
            qCritical()<<"LT2 campaign validation failed"<<origin.id<<phase<<i;return false;
        }
        const bool slowFrame=result.telemetryWallMs>=100.0;
        const bool takeSample=sampleMs==0||i<2||slowFrame||(i>=0&&(lastSample<0||measured.elapsed()-lastSample>=sampleMs));
        if(takeSample){
        cse::telemetry::SnapshotContext ctx;ctx.sceneValid=true;
        ctx.triangles=req.scene->renderScene.obj.size();ctx.materials=req.scene->renderScene.mat.size();ctx.lights=req.scene->renderScene.lights.size();
        ctx.msaa=requestedMsaa;ctx.textureResolution=tex;ctx.anisotropy=anisotropy;
        last=cse::telemetry::frameSnapshot(result,revision,ctx);
        for(auto it=info.begin();it!=info.end();++it)last.insert(it.key(),it.value());
        last.insert("type","benchmark_frame");last.insert("frame",i);last.insert("warmup",i<0);last.insert("slow_frame",slowFrame);
        if(!append(frames,last))return false;
        if(i>=0)lastSample=measured.elapsed();
        }
        if(i<0){warmupTimes.push_back(result.telemetryWallMs);continue;}
        const auto& stats=result.telemetryStats;
        maxReceivers=std::max(maxReceivers,result.escargotTelemetry.receivers);
        maxDeferred=std::max(maxDeferred,result.escargotTelemetry.deferred);
        maxOpticalTriangles=std::max(maxOpticalTriangles,result.escargotTelemetry.submittedTriangles);
        if(c.escargot&&result.escargotTelemetry.available)planTimes.push_back(result.escargotTelemetry.totalMs);
        if(result.telemetryWallMs>maxFrameMs){maxFrameMs=result.telemetryWallMs;worstFrame=i;}
        if(req.directPresent&&c.backend!=5)maxPresentMs=std::max(maxPresentMs,stats.lt2PresentMs);
        if(result.telemetryWallMs>=100.0)++stalls;
        // DXGI durations are CPU-side; GPU timestamps retain their own age and hour.
        if(req.directPresent&&c.backend!=5){presentTimes.push_back(stats.lt2PresentMs);beforePresentTimes.push_back(stats.lt2CpuBeforePresentMs);}
        const auto& gpu=stats.zMemoryGpuTiming;
        if(c.backend==5&&stats.gpuTimingValid){
            gpuTimes.push_back(stats.gpuTotalMs);gpuMainTimes.push_back(stats.gpuDrawMs);gpuCopyTimes.push_back(stats.gpuTransferMs);
        }else if(c.backend!=5&&gpu.valid&&gpu.hour==req.renderHour&&gpu.width==req.width&&gpu.height==req.height){
            maxComputeMs=std::max(maxComputeMs,gpu.computeMs);
            if(c.escargot)opticalTimes.push_back(gpu.opticalMs);
            gpuTimes.push_back(gpu.totalMs);gpuMainTimes.push_back(gpu.mainMs);gpuCopyTimes.push_back(gpu.copyMs);gpuComputeTimes.push_back(gpu.computeMs);gpuAges.push_back(double(gpu.age));
        }
        times.push_back(result.telemetryWallMs);reported.push_back(result.milliseconds);
        pending+=result.telemetryStats.lumaTrace2Pending;
        submitted+=result.telemetryStats.lumaTrace2Submitted;
        if(send)telemetry.tick();
    }
    count=int(times.size());if(count<=0)return false;
    double sum=0;for(double t:times)sum+=t;
    QJsonObject summary=last;summary.insert("type","benchmark_case");summary.insert("frames",count);
    summary.insert("max_escargot_receivers",int(maxReceivers));summary.insert("max_escargot_deferred",int(maxDeferred));
    summary.insert("worst_frame_index",worstFrame);
    if(!presentTimes.empty())summary.insert("max_present_ms",maxPresentMs);
    if(!gpuComputeTimes.empty())summary.insert("max_gpu_compute_ms",maxComputeMs);
    if(!opticalTimes.empty())summary.insert("p50_gpu_optical_ms",percentile(opticalTimes,.5));
    if(!planTimes.empty())summary.insert("p50_optical_plan_ms",percentile(planTimes,.5));
    summary.insert("max_optical_triangles",int(maxOpticalTriangles));
    const QString opticalMode=!c.escargot?QStringLiteral("OFF"):
        result.renderer.contains(QStringLiteral("ZE2"))?QStringLiteral("ZE2"):
        result.renderer.contains(QStringLiteral("008C"))?QStringLiteral("008C"):QStringLiteral("other");
    summary.insert("optical_mode",opticalMode);
    if(c.escargot)summary.insert("optical_module",c.backend==5?QStringLiteral(CSE_WARP_COMPONENT_ESCARGOT_SPIRV):QStringLiteral(CSE_WARP_COMPONENT_ESCARGOT));
    summary.insert("warmup_frames",warmup);summary.insert("mean_wall_ms",sum/count);
    if(durationMs>0){summary.insert("timed_target_ms",durationMs);summary.insert("timed_elapsed_ms",double(measured.elapsed()));}
    summary.insert("p50_wall_ms",percentile(times,.5));summary.insert("p95_wall_ms",percentile(times,.95));
    summary.insert("p99_wall_ms",percentile(times,.99));summary.insert("max_wall_ms",percentile(times,1.));
    summary.insert("p50_render_ms",percentile(reported,.5));summary.insert("p95_render_ms",percentile(reported,.95));
    summary.insert("stalls_ge_100ms",int(stalls));
    if(!warmupTimes.empty()){double warmupSum=0;for(double t:warmupTimes)warmupSum+=t;summary.insert("warmup_wall_ms",warmupSum);summary.insert("warmup_max_ms",percentile(warmupTimes,1.));}
    if(!presentTimes.empty()){summary.insert("p50_present_ms",percentile(presentTimes,.5));summary.insert("p95_present_ms",percentile(presentTimes,.95));summary.insert("p50_cpu_before_present_ms",percentile(beforePresentTimes,.5));}
    summary.insert("native_gpu_samples",int(gpuTimes.size()));
    if(!gpuTimes.empty()){summary.insert("p50_native_gpu_ms",percentile(gpuTimes,.5));summary.insert("p95_native_gpu_ms",percentile(gpuTimes,.95));summary.insert("p50_gpu_main_ms",percentile(gpuMainTimes,.5));summary.insert("p50_gpu_copy_ms",percentile(gpuCopyTimes,.5));if(!gpuComputeTimes.empty())summary.insert("p50_gpu_compute_ms",percentile(gpuComputeTimes,.5));if(!gpuAges.empty())summary.insert("max_gpu_sample_age",percentile(gpuAges,1.));}
    summary.insert("throughput_fps",sum>0?1000.*count/sum:0.);if(durationMs>0)summary.insert("observed_fps",1000.*count/std::max<qint64>(1,measured.elapsed()));summary.insert("pending_frames",int(pending));
    summary.insert("total_submitted",double(submitted));
    if(!result.image.isNull()){
        const QString filename=QStringLiteral("%1_%2_%3_%4.png").arg(origin.id).arg(req.renderHour).arg(caseName(c)).arg(phase);
        if(!result.image.save(out.filePath(filename)))return false;
        summary.insert("capture",filename);
    }
    if(!append(summaries,summary))return false;
    if(send)telemetry.event("benchmark_case",summary);
    return true;
}
}
int main(int argc,char** argv){
    // Qt GUI-less Windows processes can send diagnostics to the debugger rather
    // than redirected stderr. Always persist the real diagnostic in the launcher.
    qInstallMessageHandler([](QtMsgType type,const QMessageLogContext&,const QString& message){
        const QByteArray bytes=message.toUtf8();
        std::fprintf(stderr,"%s\n",bytes.constData());std::fflush(stderr);
        if(type==QtFatalMsg)std::abort();
    });
    try {
    QCoreApplication app(argc,argv);
    QCoreApplication::setApplicationName(QStringLiteral("CSE WARP Beta X V%1").arg(CSE_WARP_PRODUCT_VERSION));
    const auto args=app.arguments();
    if(args.size()==2&&args[1]==QStringLiteral("--photo-capabilities")){
        std::puts("LT2.010 PHOTO-006 protocol 1");return 0;
    }
    if(args.size()==2&&args[1]==QStringLiteral("--crossgpu-capabilities")){std::puts("CROSSGPU QUICK 001");return 0;}
    if(args.size()==2&&args[1]==QStringLiteral("--lt15-capabilities")){std::puts("LT2 V15 A/B protocol 1");return 0;}
    if(args.size()==2&&args[1]==QStringLiteral("--warp-bench-capabilities")){std::puts("WARP BENCH003 dx11 vulkan lt1 lt2 lt25 shared reflets-r" CSE_WARP_COMPONENT_ESCARGOT);return 0;}
    if(args.size()==2&&args[1]==QStringLiteral("--zscene-capabilities")){std::puts("ZSCENE PHOTO 001");return 0;}
    if(args.size()<3){qCritical()<<"Usage: v17_lt2_campaign scene.json output [--smoke] [--native] [--upload] [--photo-six|--photo-all]";return 2;}
    const bool smoke=args.contains("--smoke"),native=args.contains("--native"),send=args.contains("--upload");
    const bool scenePhoto=args.contains(QStringLiteral("--scene-photo"));
    const int warpAt=args.indexOf(QStringLiteral("--warp-bench-case"));
    const bool warpBench=warpAt>=0;
    const bool sharedNative=warpBench&&warpAt+1<args.size()&&args[warpAt+1]==QStringLiteral("shared");
    if(sharedNative&&(!native||smoke))return 2;
    const int modeAt=warpBench?warpAt:args.indexOf(QStringLiteral("--lt2010-case"));
    const bool compare010=modeAt>=0,quick=args.contains(QStringLiteral("--quick"));
    auto intArg=[&](const QString& name,int def,int lo,int hi){int at=args.indexOf(name);if(at<0)return def;bool ok=false;int v=at+1<args.size()?args[at+1].toInt(&ok):0;return ok&&v>=lo&&v<=hi?v:-1;};
    const int benchHeight=intArg("--bench-height",720,180,2160),benchViews=intArg("--bench-views",1,1,6),benchSeconds=intArg("--bench-seconds",5,1,60),benchMsaa=intArg("--bench-msaa",1,1,8),benchSample=intArg("--bench-sample-ms",500,100,10000);
    const bool benchMovingOnly=args.contains("--bench-moving-only");
    const bool reflections=args.contains("--bench-reflections");
    if(reflections&&(!warpBench||!native||smoke||!benchMovingOnly||benchViews!=6||sharedNative))return 2;
    if(warpBench&&(quick||benchHeight<0||benchViews<0||benchSeconds<0||benchSample<0||(benchMsaa!=1&&benchMsaa!=2&&benchMsaa!=4&&benchMsaa!=8)))return 2;
    const bool startupCheck=args.contains(QStringLiteral("--startup-check"));
    if(startupCheck&&(!quick||!native||smoke))return 2;
    if(quick&&(!compare010||(!native&&!smoke)))return 2;
    Case selected010{false,false,4,false};
    QString mode010;
    if(compare010){
        if(modeAt!=3||modeAt+1>=args.size()||scenePhoto||send||args.contains("--photo-six")||args.contains("--photo-all"))return 2;
        mode010=args[modeAt+1];
        if(mode010=="dx11")selected010={false,false,4,false};
        else if(mode010=="vulkan")selected010={false,false,5,false};
        else if(warpBench&&mode010=="dx11-escargot")selected010={false,true,4,false};
        else if(warpBench&&mode010=="vulkan-escargot")selected010={false,true,5,false};
        else if(warpBench&&mode010=="lt2-escargot")selected010={true,true,6,false};
        else if(warpBench&&mode010=="lt25-escargot")selected010={true,true,6,false,true};
        else if(mode010=="lt1")selected010={false,false,6,false};
        else if(warpBench&&mode010=="lt2")selected010={true,false,6,false};
        else if(warpBench&&mode010=="lt25")selected010={true,false,6,false,true};
        else if(sharedNative)selected010={false,false,4,false};
        else if(mode010=="lt2009")selected010={true,false,6,false};
        else if(mode010=="lt2010")selected010={true,false,6,true};
        else if(mode010=="lt15")selected010={true,false,6,false,true};else return 2;
        option("M3D_V17_LUMATRACE2_SCREEN_010",selected010.screen?"1":"0");
        option("M3D_V17_LUMATRACE2_P6","0");option("M3D_V17_LUMATRACE2_KEEP_ACTIVE_REFERENCE","0");
        option("M3D_V17_LUMATRACE2_DISABLE_INCIDENT_CACHE","0");
        option("M3D_V17_LUMA_ADAPTIVE","1");
    }else option("M3D_V17_LUMATRACE2_SCREEN_010","0");
    const bool photoAll=args.contains(QStringLiteral("--photo-all"));
    const bool photo=scenePhoto||photoAll||args.contains(QStringLiteral("--photo-six"));
    int selectedBackend=0,requestedViews=0;bool selectedLt2=false;
    if(scenePhoto){
        if(args.size()!=6||args[3]!=QStringLiteral("--scene-photo")||photoAll||args.contains(QStringLiteral("--photo-six")))return 2;
        const QString backend=args[4].toLower();
        selectedBackend=backend==QStringLiteral("dx11")?4:backend==QStringLiteral("vulkan")?5:
                        (backend==QStringLiteral("lt1")||backend==QStringLiteral("lt2"))?6:0;
        selectedLt2=backend==QStringLiteral("lt2");
        bool ok=false;requestedViews=args[5].toInt(&ok);
        if(!selectedBackend||!ok||requestedViews<1||requestedViews>100)return 2;
    }
    if(photoAll&&args.contains(QStringLiteral("--photo-six")))return 2;
    if((smoke&&native)||(photo&&(smoke||native||send)))return 2;
    QDir out(args[2]);if(!QDir().mkpath(out.absolutePath()))return 3;
    QFile frames(out.filePath("frames.jsonl")),summaries(out.filePath("summary.jsonl"));
    if(!frames.open(QIODevice::WriteOnly|QIODevice::NewOnly)||!summaries.open(QIODevice::WriteOnly|QIODevice::NewOnly))return 3;
    // Real campaigns require an authored scene revision. The small legacy
    // v16 smoke fixture has only name + version, so identify it explicitly
    // without pretending it is the benchmark-civic V17.650 reference.
    auto manifestFailure=[&](const QString& reason){
        qCritical().noquote()<<"Scene manifest error:"<<args[1]<<reason;
        append(summaries,QJsonObject{{"type","benchmark_error"},{"stage","scene_manifest"},{"reason",reason},{"path",args[1]}});
        return 4;
    };
    QFile sf(args[1]);
    if(!sf.open(QIODevice::ReadOnly))return manifestFailure(sf.errorString());
    QJsonParseError parseError;
    const auto manifest=QJsonDocument::fromJson(sf.readAll(),&parseError);
    sf.close();
    if(parseError.error!=QJsonParseError::NoError||!manifest.isObject())
        return manifestFailure(QStringLiteral("Invalid scene JSON: %1").arg(parseError.errorString()));
    const auto sceneManifest=manifest.object();
    QString revision=sceneManifest.value("revision").toString().trimmed();
    QString revisionSource=QStringLiteral("manifest_revision");
    if(revision.isEmpty()){
        const QString name=sceneManifest.value("name").toString().trimmed();
        const int version=sceneManifest.value("version").toInt(-1);
        if(!warpBench||!smoke||sceneManifest.value("format").toString()!=QStringLiteral("m3d-scene-v16")||name.isEmpty()||version<1)
            return manifestFailure(QStringLiteral("Missing authored scene revision (required outside BENCH001 smoke fixtures)"));
        revision=QStringLiteral("fixture:%1:v%2").arg(name).arg(version);
        revisionSource=QStringLiteral("fixture_version");
        qInfo().noquote()<<"BENCH001 legacy smoke fixture:"<<revision;
    }
    const int width=warpBench?(smoke?320:benchHeight*16/9):smoke?320:(scenePhoto||compare010)?1920:photo?960:1280,height=warpBench?(smoke?180:benchHeight):smoke?180:(scenePhoto||compare010)?1080:photo?540:720,tex=smoke?256:(scenePhoto||compare010)?2048:photo?1024:2048;
    const int expected=warpBench?(smoke?1:benchViews*2*(benchMovingOnly?1:2)*(sharedNative?5:1)):quick?2:compare010?(smoke?(selected010.surface?2:1):native?24:12):scenePhoto?requestedViews*2:photoAll?36:photo?12:smoke?5:96;
    QJsonObject metadata{{"type","benchmark_start"},{"engine",QStringLiteral(CSE_WARP_PRODUCT_VERSION)},
        {"build",QStringLiteral(CSE_WARP_CI_BUILD)},{"commit",QStringLiteral(CSE_WARP_GIT_SHA)},{"lt2_revision",selected010.surface?"V15":compare010&&!selected010.screen?"009":"010"},{"lt2010_mode",mode010},{"lt2_screen_requested",selected010.screen},{"campaign_revision",warpBench?"warp-bench003":quick?"crossgpu-quick-001":compare010?"lt2010-ab-001":scenePhoto?"zscene-photo-001":photo?"photo-006":"002"},{"expected_cases",expected},{"shared_native",sharedNative},{"msaa_requested",warpBench?benchMsaa:1},{"anisotropy_requested",8},{"vk_msaa_env",QString::number(warpBench?benchMsaa:1)},{"vk_present_requested","IMMEDIATE"},
        {"scene",revision},{"scene_revision_source",revisionSource},{"os",QSysInfo::prettyProductName()},{"adapter",adapterLabel()},{"warp_requested",qEnvironmentVariableIntValue("M3D_V16_FORCE_WARP")==1},
        {"requested_gpu_vendor",QString::fromUtf8(qgetenv("M3D_BENCH_GPU_VENDOR"))},{"quick",quick},{"native",native},{"width",width},{"height",height},{"texture_resolution",tex},{"smoke",smoke},{"photo_only",photo},{"lt2_work_budget",512},
        {"lt2_p6_requested",qgetenv("M3D_V17_LUMATRACE2_P6")==QByteArray("1")},
        {"lt2_keep_active_reference",qgetenv("M3D_V17_LUMATRACE2_KEEP_ACTIVE_REFERENCE")==QByteArray("1")},
        {"lt2_incident_cache_requested",qgetenv("M3D_V17_LUMATRACE2_DISABLE_INCIDENT_CACHE")!=QByteArray("1")}};
    if(!append(summaries,metadata))return 3;
    QElapsedTimer startupClock;startupClock.start();
    auto stage=[&](const QString& name,const QString& detail=QString(),int code=0){
        qInfo().noquote()<<"STARTUP"<<name<<detail<<"code"<<code;
        append(summaries,QJsonObject{{"type","startup_stage"},{"stage",name},{"detail",detail},{"code",code},{"elapsed_ms",double(startupClock.elapsed())}});
        return code;
    };
    auto& telemetry=cse::telemetry::session();SessionGuard session{telemetry};
    if(send){session.active=telemetry.start(metadata);if(!session.active){qCritical()<<"Close the other telemetry-enabled engine before running this campaign.";return 5;}}
    option("M3D_V17_LUMATRACE2_AREA_POLICY","1");option("M3D_V17_LUMATRACE2_BUDGET","512");
    option("CSE_WARP_ESCARGOT_RESIDENT_007","1");option("CSE_WARP_ESCARGOT_ADAPTIVE_008","1");
    option("CSE_WARP_ESCARGOT_OBJECT_GPU","0");option("CSE_WARP_ESCARGOT_LEGACY_F16","0");
    option("M3D_V17_ZREFLECT","0");option("CSE_WARP_ESCARGOT_PROFILE_BASE_OFF","1");
    option("CSE_WARP_ESCARGOT_PROFILE","0");option("CSE_WARP_DX_BENCH_PRESENT_INTERVAL","0");
    option("M3D_V17_STATIC_GEOMETRY_PREP","1");
    option("CSE_WARP_VK_MSAA",QByteArray::number(warpBench?benchMsaa:1).constData());option("CSE_WARP_VK_BENCH_PRESENT_MODE","IMMEDIATE");
    stage("load_scene",args[1]);
    auto loaded=m3d::v16::loadScene(args[1]);if(!loaded)return stage("load_scene_failed",loaded.error,6);
    stage("scene_loaded",QString::number(loaded.scene.sectors.size()));
    QStringList formats;for(const QByteArray& format:QImageReader::supportedImageFormats())formats<<QString::fromLatin1(format);
    stage("texture_decoders",formats.join(","));
    if(!formats.contains("jpeg")&&!formats.contains("jpg"))return stage("jpeg_decoder_missing",QCoreApplication::libraryPaths().join(";"),7);
    stage("build_runtime",QString::number(tex));
    auto built=m3d::v16::buildRuntime(loaded.scene,tex,[&](int percent,const QString& detail){stage("runtime_progress",QString::number(percent)+"% "+detail);});
    if(!built)return stage("build_runtime_failed",built.error,7);
    stage("runtime_ready",QString::number(built.runtime.renderScene.obj.size()));
    Request req;req.scene=std::make_shared<m3d::v16::Runtime>(std::move(built.runtime));
    req.sceneDatabase=std::make_shared<const m3d::v16::SceneDatabase>(loaded.scene);
    req.width=width;req.height=height;req.backend=6;req.directPresent=native;
    stage("prepare_geometry");
    if(!prepareEscargotScene(*req.scene))return stage("prepare_geometry_failed",{},8);
    stage("geometry_ready");
    WindowGuard window;
    if(native){
        SetProcessDPIAware();
        window.hwnd=CreateWindowExW(0,L"STATIC",L"CSE WARP LumaTrace 2 benchmark",WS_OVERLAPPEDWINDOW|WS_VISIBLE,0,0,width+16,height+40,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!window.hwnd)return stage("native_window_failed",QString::number(GetLastError()),9);
        stage("native_window_ready");
        req.nativeHandle=reinterpret_cast<quintptr>(window.hwnd);
    }
    m3d::setRasterPeripheralMultiresOverride(0);m3d::setRasterCloudsEnabled(false);
    m3d::setRasterHybridLightingEnabled(true);
    auto quality=m3d::rasterQualityProfile(m3d::RasterQualityProfile::High);quality.msaaSamples=warpBench?benchMsaa:1;quality.anisotropy=8;quality.dynamicLod=false;
    std::wstring error;if(!m3d::setRasterQualitySettings(quality,error))return stage("quality_failed",QString::fromStdWString(error),10);
    if(startupCheck)return stage("startup_ready");
    stage("render_begin");
    QStringList ids=smoke?QStringList{"v7_pool_fresco"}:QStringList{"v7_pool_fresco","v4_face","v7_curtain_wall_detail","v8_stair_first_landing"};
    if(reflections){
        // Use the six authored poses on the same V17.650 reference for all profiles.
        ids=QStringList{"v4_face","v7_pool_fresco","v650_zorb_facade","v650_zorb_interieur","v650_zorb_ouest","v4_place"};
        for(const auto& id:ids){
            const auto& cameras=req.scene->cameras;
            if(std::none_of(cameras.begin(),cameras.end(),[&](const auto& cam){return cam.id==id;}))
                return stage("missing_reflection_camera",id,11);
        }
    }else if(warpBench){
        ids.clear();
        // Same authored camera order across every backend; no synthetic scene changes.
        for(const auto& camera:req.scene->cameras){
            if(ids.size()>=(smoke?1:benchViews))break;
            if(!QRegularExpression(QStringLiteral("^[A-Za-z0-9_-]+$")).match(camera.id).hasMatch()||ids.contains(camera.id))continue;
            ids.append(camera.id);
        }
        if(ids.size()!=(smoke?1:benchViews))return stage("insufficient_authored_cameras",QString::number(ids.size()),11);
    }else if(scenePhoto){
        ids.clear();
        // Keep every original author camera before deterministic nearby candidates.
        // Candidate views are not yet certified collision-free; inspect captures.
        const auto base=req.scene->cameras;
        if(base.isEmpty())return 11;
        for(const auto& camera:base){
            if(ids.size()>=requestedViews)break;
            if(!QRegularExpression(QStringLiteral("^[A-Za-z0-9_-]+$")).match(camera.id).hasMatch()||ids.contains(camera.id))return 11;
            ids.append(camera.id);
        }
        for(int round=0;ids.size()<requestedViews;++round){
            for(int i=0;i<base.size()&&ids.size()<requestedViews;++i){
                auto camera=base[i];
                const auto d=camera.target-camera.eye;
                const float norm=std::sqrt(d.x*d.x+d.z*d.z);
                const float offset=(round%2==0?1.f:-1.f)*(.65f+.55f*(round/2));
                const m3d::V delta=norm>1e-5f?m3d::V{d.z/norm*offset,0.f,-d.x/norm*offset}:m3d::V{offset,0.f,0.f};
                camera.eye=camera.eye+delta;camera.target=camera.target+delta;
                camera.id=QStringLiteral("zsc_%1_%2").arg(round).arg(i);
                if(ids.contains(camera.id))return 11;
                req.scene->cameras.append(camera);ids.append(camera.id);
            }
        }
    }else if(quick){ids=QStringList{"v4_place","v7_pool_fresco"};}
    else if(photo||(compare010&&!smoke)){
        ids.prepend(QStringLiteral("v4_place"));
        QString sixth;
        for(const auto& camera:req.scene->cameras){
            if(ids.contains(camera.id)||camera.id.isEmpty())continue;
            if(!QRegularExpression(QStringLiteral("^[A-Za-z0-9_-]+$")).match(camera.id).hasMatch())continue;
            if(sixth.isEmpty())sixth=camera.id;
            if(camera.id.contains(QStringLiteral("spot"),Qt::CaseInsensitive)||
               camera.id.contains(QStringLiteral("pillar"),Qt::CaseInsensitive)||
               camera.id.contains(QStringLiteral("column"),Qt::CaseInsensitive)||
               camera.id.contains(QStringLiteral("floor"),Qt::CaseInsensitive)||
               camera.id.contains(QStringLiteral("monument"),Qt::CaseInsensitive)){
                sixth=camera.id;break;
            }
        }
        if(sixth.isEmpty()){qCritical()<<"PHOTO-006 requires six distinct camera presets";return 11;}
        ids.append(sixth);
        for(const auto& id:ids)if(std::none_of(req.scene->cameras.begin(),req.scene->cameras.end(),[&](const auto& cam){return cam.id==id;})){
            qCritical()<<"Missing photo camera:"<<id;return 11;
        }
        qInfo().noquote()<<"PHOTO-006 cameras:"<<ids.join(", ");
    }
    const std::vector<float> hours=warpBench?(smoke?std::vector<float>{14.75f}:std::vector<float>{14.75f,23.f}):quick?std::vector<float>{14.75f,23.f}:smoke&&!selected010.surface?std::vector<float>{14.75f}:std::vector<float>{14.75f,23.f};
    int completed=0,failed=0;
    // Shared diagnostic: immutable CPU scene is loaded once. Build exactly one
    // shadow map for each hour, reuse the same data across all five renderers,
    // release GPU resources between configurations. This is deliberately separate
    // from isolated single-variable A/B (some shader flags are process-static).
    if(sharedNative){
        const std::vector<Case> sharedCases{{false,false,4},{false,false,5},{false,false,6},{true,false,6},{true,false,6,false,true}};
        for(float hour:hours){
            req.renderHour=hour;req.shadowHour=hour;m3d::updateLighting(hour);
            QElapsedTimer shadowClock;shadowClock.start();m3d::Stats st{};
            const auto shadow=m3d::buildShadow(req.scene->renderScene,st);
            if(!append(summaries,QJsonObject{{"type","shadow_stage"},{"hour",double(hour)},{"elapsed_ms",double(shadowClock.elapsed())},{"shared_configurations",int(sharedCases.size())}}))return 13;
            for(Case config:sharedCases){
                for(const auto& id:ids){
                    const auto& cameras=req.scene->cameras;
                    auto it=std::find_if(cameras.begin(),cameras.end(),[&](const auto& x){return x.id==id;});if(it==cameras.end())return 11;
                    for(const auto& phase:(benchMovingOnly?QStringList{"moving"}:QStringList{"static","moving"})){
                        if(runCase(req,shadow,config,*it,phase,revision,tex,int(quality.anisotropy),2,32,frames,summaries,out,telemetry,false,benchSeconds*1000,false,benchSample,benchMsaa))++completed;
                        else {++failed;return 14;}
                    }
                }
                m3d::releaseVulkanDirectForCurrentThread();m3d::releaseVulkanPreviewForCurrentThread();
                m3d::releaseDirectX11ResourcesForCurrentThread();
            }
        }
        if(!append(summaries,QJsonObject{{"type","benchmark_end"},{"completed_cases",completed},{"failed_cases",failed},{"expected_cases",expected},{"scene",revision}}))return 13;
        return completed==expected&&failed==0?0:14;
    }
    // WARP CI has no guaranteed Vulkan ICD; the hardware campaign includes it.
    const std::vector<int> backends=compare010?std::vector<int>{selected010.backend}:scenePhoto?std::vector<int>{selectedBackend}:photoAll?std::vector<int>{4,5,6}:photo?std::vector<int>{6}:smoke?std::vector<int>{4,6}:std::vector<int>{4,5,6};
    for(int backend:backends){
        const std::vector<Case> configs=compare010?std::vector<Case>{selected010}:scenePhoto?std::vector<Case>{{selectedLt2,false,backend}}:photo?std::vector<Case>{{backend==6,false,backend}}:backend==6?std::vector<Case>{{false,false,6},{false,true,6},{true,false,6},{true,true,6}}:std::vector<Case>{{false,false,backend}};
        // Keep each renderer configuration active across all hours and cameras.
        // In particular do not reset LT2 sample buffers by toggling LT1/LT2 per view.
        for(Case config:configs){
            qInfo().noquote()<<"=== Configuration:"<<caseName(config)<<"===";
            for(float hour:hours){
                req.renderHour=hour;req.shadowHour=hour;m3d::updateLighting(hour);
                QElapsedTimer shadowClock;shadowClock.start();
                m3d::Stats st;auto shadow=m3d::buildShadow(req.scene->renderScene,st);
                if(warpBench)append(summaries,QJsonObject{{"type","shadow_stage"},{"hour",double(hour)},{"elapsed_ms",double(shadowClock.elapsed())}});
                for(const auto& id:ids){
                    if(quick&&id!=(hour<20.f?QStringLiteral("v4_place"):QStringLiteral("v7_pool_fresco")))continue;
                    const auto& cameras=req.scene->cameras;
                    auto it=std::find_if(cameras.begin(),cameras.end(),[&](const auto& x){return x.id==id;});if(it==cameras.end())return 11;
                    for(const auto& phase:(warpBench?(smoke?QStringList{"static"}:benchMovingOnly?QStringList{"moving"}:QStringList{"static","moving"}):quick?QStringList{hour<20.f?QStringLiteral("moving"):QStringLiteral("static")}:(smoke||photo||(compare010&&!native))?QStringList{"static"}:QStringList{"static","moving"})){
                        qInfo()<<"Case"<<completed+failed+1<<"/"<<expected;
                        const int duration=warpBench?benchSeconds*1000:quick?(smoke?150:hour<20.f?4000:22000):0;
                        if(runCase(req,shadow,config,*it,phase,revision,tex,int(quality.anisotropy),warpBench?2:photo?8:smoke?2:8,photo?24:smoke?3:32,frames,summaries,out,telemetry,session.active,duration,quick&&!smoke&&hour>=20.f,warpBench?benchSample:0,warpBench?benchMsaa:1))++completed;
                        else {++failed;qWarning()<<"Failed case; continuing with next configuration.";if(warpBench)return 14;}
                    }
                }
            }
        }
        m3d::releaseVulkanDirectForCurrentThread();m3d::releaseVulkanPreviewForCurrentThread();m3d::releaseDirectX11NativeForCurrentThread();
    }
    if(reflections){
        // Only after *all* native measurements, render stills from the original
        // camera poses. Readback and PNG encoding never enter the FPS sample.
        m3d::releaseVulkanDirectForCurrentThread();
        m3d::releaseDirectX11ResourcesForCurrentThread();
        req.directPresent=false;req.nativeHandle=0;
        for(float hour:hours){
            req.renderHour=hour;req.shadowHour=hour;m3d::updateLighting(hour);
            m3d::Stats st{};const auto shadow=m3d::buildShadow(req.scene->renderScene,st);
            for(const auto& id:ids){
                const auto& cameras=req.scene->cameras;
                const auto it=std::find_if(cameras.begin(),cameras.end(),[&](const auto& x){return x.id==id;});
                if(it==cameras.end())return 11;
                Result still;
                for(int pass=0;pass<3;++pass){
                    if(!pump()||!renderOne(req,shadow,selected010,*it,still,benchMsaa))return stage("capture_render_failed",id,15);
                }
                const QString file=QStringLiteral("%1_%2_static.png").arg(id).arg(hour);
                if(still.image.isNull()||!still.image.save(out.filePath(file)))return stage("capture_write_failed",file,16);
                if(!append(summaries,QJsonObject{{"type","reflection_capture"},{"camera",id},{"hour",double(hour)},
                    {"capture",file},{"native",false},{"receivers",int(still.escargotTelemetry.receivers)},
                    {"triangles",int(still.escargotTelemetry.submittedTriangles)},{"renderer",still.renderer}}))return 13;
            }
        }
    }
    QJsonObject end{{"type","benchmark_end"},{"completed_cases",completed},{"failed_cases",failed},{"expected_cases",expected},{"scene",revision}};
    if(!append(summaries,end))return 13;
    if(session.active)telemetry.event("benchmark_end",end);
    return completed==expected&&failed==0?0:14;
    } catch(const std::exception& e){std::fprintf(stderr,"STARTUP exception: %s\n",e.what());std::fflush(stderr);return 20;}
    catch(...){std::fprintf(stderr,"STARTUP unknown exception\n");std::fflush(stderr);return 21;}
}

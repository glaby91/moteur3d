// CSE WARP V17: one executable, repeatable full-engine benchmark campaign.
// GUI quality is inherited through CLI flags. WARP CI uses --smoke; real
// performance conclusions must come from the target hardware.
#include "m3d_engine.h"
#include "src/m3d_scene_v16.h"
#include "src/m3d_v16_bridge.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QByteArray>
#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSysInfo>
#include <QTextStream>
#include <QThread>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <numeric>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <Psapi.h>
#pragma comment(lib,"Psapi.lib")
#endif

using namespace m3d;
namespace {
using Clock=std::chrono::steady_clock;
double ms(Clock::time_point start){
    return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
}
bool writeJson(const QString& path,const QJsonObject& value) {
    const QByteArray bytes=QJsonDocument(value).toJson(QJsonDocument::Indented);
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly))return false;
    qint64 offset=0;
    while(offset<bytes.size()){
        const qint64 written=file.write(bytes.constData()+offset,bytes.size()-offset);
        if(written<=0){
            file.cancelWriting();
            return false;
        }
        offset+=written;
    }
    return file.commit();
}
bool writeImage(const QString& path,const std::vector<uint32_t>& pixels,int w,int h){
    if(pixels.size()!=size_t(w)*size_t(h))return false;
    QImage image(w,h,QImage::Format_ARGB32);
    for(int y=0;y<h;++y)
        std::memcpy(image.scanLine(y),pixels.data()+size_t(y)*w,size_t(w)*4);
    return image.save(path,"PNG");
}
QString escapeCsv(QString s){
    s.replace('"',QStringLiteral("\"\""));
    return QStringLiteral("\"")+s+QStringLiteral("\"");
}
double mean(const std::vector<double>& x){
    return x.empty()?0.:std::accumulate(x.begin(),x.end(),0.)/double(x.size());
}
double pct(std::vector<double> values,double p){
    if(values.empty())return 0.;
    std::sort(values.begin(),values.end());
    const double at=p*(values.size()-1),a=std::floor(at);
    const size_t i=size_t(a),j=std::min(i+1,values.size()-1);
    return values[i]+(values[j]-values[i])*(at-a);
}
double deviation(const std::vector<double>& x){
    if(x.size()<2)return 0.;
    const double m=mean(x);
    double sum=0.;
    for(double v:x)sum+=(v-m)*(v-m);
    return std::sqrt(sum/double(x.size()-1));
}
struct Memory{
    double workingMiB=-1,peakMiB=-1;
};
Memory memoryUsage(){
    Memory out;
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX info{};
    if(GetProcessMemoryInfo(GetCurrentProcess(),
           reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&info),sizeof(info))){
        out.workingMiB=double(info.WorkingSetSize)/(1024.*1024.);
        out.peakMiB=double(info.PeakWorkingSetSize)/(1024.*1024.);
    }
#endif
    return out;
}
struct Samples {
    QString scene,camera,variant;
    int w=0,h=0,depth=1,requestedMsaa=0,passes=0;
    bool ok=true,parity=true,gpuTimingValid=false,skipped=false;
    QString error,image;
    double coldMs=0,wallMs=0;
    uint64_t submittedTriangles=0,drawCalls=0;
    std::vector<double> latency,gpuDraw,gpuTransfer,gpuTotal,cpuSubmit,cpuWait,cpuSwizzle,blockFps;
    std::vector<uint32_t> baseline;
    void add(const Stats& s){
        latency.push_back(s.ms);
        if(s.gpuTimingValid){gpuTimingValid=true;
            gpuDraw.push_back(s.gpuDrawMs);
            gpuTransfer.push_back(s.gpuTransferMs);
            gpuTotal.push_back(s.gpuTotalMs);
        }
        cpuSubmit.push_back(s.cpuSubmitMs);
        cpuWait.push_back(s.cpuMapWaitMs);
        cpuSwizzle.push_back(s.cpuPixelConvertMs);
        submittedTriangles=s.tests;drawCalls=s.gpuDrawCalls;
    }
    QJsonObject json() const{
        const auto m=memoryUsage();
        QJsonObject out{
            {"scene",scene},{"camera",camera},{"variant",variant},
            {"width",w},{"height",h},{"readbackDepth",depth},
            {"requestedMsaa",requestedMsaa},{"roundsCompleted",passes},
            {"frames",int(latency.size())},{"coldMs",coldMs},
            {"meanMs",mean(latency)},{"medianMs",pct(latency,.5)},
            {"p95Ms",pct(latency,.95)},{"p99Ms",pct(latency,.99)},
            {"stddevMs",deviation(latency)},
            {"cvPercent",mean(latency)>0?100.*deviation(latency)/mean(latency):0.},
            {"blockFpsMedian",pct(blockFps,.5)},
            {"blockFpsMin",blockFps.empty()?0.:*std::min_element(blockFps.begin(),blockFps.end())},
            {"blockFpsMax",blockFps.empty()?0.:*std::max_element(blockFps.begin(),blockFps.end())},
            {"streamFps",wallMs>0?1000.*double(latency.size())/wallMs:0.},
            {"gpuTimingValid",gpuTimingValid},{"gpuDrawMs",mean(gpuDraw)},
            {"gpuTransferMs",mean(gpuTransfer)},{"gpuTotalMs",mean(gpuTotal)},
            {"cpuSubmitMs",mean(cpuSubmit)},{"cpuMapWaitMs",mean(cpuWait)},
            {"cpuPixelConvertMs",mean(cpuSwizzle)},
            {"submittedTriangles",double(submittedTriangles)},
            {"gpuDrawCalls",double(drawCalls)},
            {"pixelIdentical",parity},{"status",skipped?"skipped":(ok?"ok":"failed")},
            {"error",error},{"image",image},
            {"memoryWorkingMiB",m.workingMiB},{"memoryPeakMiB",m.peakMiB}
        };
        return out;
    }
};
struct Config{
    int rounds=6,frames=12,warmup=2;
    bool smoke=false,simulation=false,allScenes=false,includeCpu=false,fullBenchmark=false;
    RasterQualitySettings quality{};
    QString selected,baseDir;
};
bool runRasterBlock(const Scene& scene,const ShadowMap& shadows,const Camera& camera,
                    Samples& result,int round,int frames,int warmup,
                    QTextStream& frameCsv){
    std::vector<uint32_t> pixels;
    Stats stats;std::wstring reason;
    if(result.coldMs==0.){
        const auto start=Clock::now();
        if(!renderDirectX11Preview(scene,shadows,camera,result.w,result.h,pixels,stats,reason)){
            result.ok=false;result.error=QString::fromStdWString(reason);return false;
        }
        result.coldMs=ms(start);
    }
    for(int i=0;i<warmup;++i){
        if(!renderDirectX11Preview(scene,shadows,camera,result.w,result.h,pixels,stats,reason)){
            result.ok=false;result.error=QString::fromStdWString(reason);return false;
        }
    }
    const auto wall=Clock::now();
    int submitted=0,received=0;
    bool ok=true;
    for(int i=0;i<frames;++i){
        reason.clear();
        if(result.depth==1){
            ok=renderDirectX11Preview(scene,shadows,camera,result.w,result.h,pixels,stats,reason);
            ++submitted;
            if(ok){++received;result.add(stats);}
        }else{
            ok=enqueueDirectX11Preview(scene,shadows,camera,result.w,result.h,
                                       unsigned(result.depth),reason);
            if(ok)++submitted;
            if(ok&&submitted-received>=result.depth){
                ok=receiveDirectX11Preview(pixels,stats,reason);
                if(ok){++received;result.add(stats);}
            }
        }
        if(!ok)break;
    }
    // Drain the GPU queue even if a submission failed; future variants must
    // never inherit stale images or incompatible quality settings.
    while(received<submitted&&result.depth>1){
        std::wstring drainError;
        if(!receiveDirectX11Preview(pixels,stats,drainError)){
            ok=false;if(reason.empty())reason=drainError;break;
        }
        ++received;result.add(stats);
    }
    const double wallDuration=ms(wall);
    result.wallMs+=wallDuration;
    if(received){
        result.blockFps.push_back(received*1000./std::max(.001,wallDuration));
        // Frame-level rows are saved even for an interrupted campaign.
        const int first=int(result.latency.size())-received;
        for(int i=first;i<int(result.latency.size());++i){
            frameCsv<<escapeCsv(result.scene)<<','<<escapeCsv(result.camera)<<','
                <<escapeCsv(result.variant)<<','<<result.depth<<','<<round<<','
                <<(i-first)<<','<<result.latency[size_t(i)]<<'\n';
        }
        frameCsv.flush();
        // Every depth, every round, must preserve exact pixel values.
        if(result.baseline.empty())result.baseline=pixels;
        else if(result.baseline!=pixels){result.parity=false;ok=false;
            reason=L"Non-deterministic frame pixels within one configuration";
        }
    }
    if(!ok||received!=frames){
        result.ok=false;
        result.error=reason.empty()?QStringLiteral("Incomplete frame block"):QString::fromStdWString(reason);
        return false;
    }
    ++result.passes;
    return true;
}

template<typename RenderFn>
bool runSynchronousBlock(Samples& result,int round,int frames,int warmup,
                         RenderFn&& render,QTextStream& frameCsv){
    std::vector<uint32_t> pixels;
    Stats stats;std::wstring reason;
    const auto invoke=[&](bool recordLatency){
        reason.clear();
        const auto start=Clock::now();
        if(!render(pixels,stats,reason))return false;
        if(pixels.size()!=size_t(result.w)*size_t(result.h)){
            reason=L"Renderer returned an incomplete image";return false;
        }
        if(recordLatency)stats.ms=ms(start);
        return true;
    };
    if(result.coldMs==0.){
        const auto start=Clock::now();
        if(!invoke(false)){
            result.ok=false;result.error=QString::fromStdWString(reason);return false;
        }
        result.coldMs=ms(start);
    }
    for(int i=0;i<warmup;++i){
        if(!invoke(false)){
            result.ok=false;result.error=QString::fromStdWString(reason);return false;
        }
    }
    const auto wall=Clock::now();
    int received=0;
    for(int i=0;i<frames;++i){
        if(!invoke(true))break;
        result.add(stats);
        ++received;
    }
    const double wallDuration=ms(wall);
    result.wallMs+=wallDuration;
    if(received){
        result.blockFps.push_back(received*1000./std::max(.001,wallDuration));
        const int first=int(result.latency.size())-received;
        for(int i=first;i<int(result.latency.size());++i){
            frameCsv<<escapeCsv(result.scene)<<','<<escapeCsv(result.camera)<<','
                <<escapeCsv(result.variant)<<','<<result.depth<<','<<round<<','
                <<(i-first)<<','<<result.latency[size_t(i)]<<'\n';
        }
        frameCsv.flush();
        if(result.baseline.empty())result.baseline=pixels;
        else if(result.baseline!=pixels){
            result.parity=false;reason=L"Non-deterministic frame pixels within one configuration";
        }
    }
    if(received!=frames||!reason.empty()){
        result.ok=false;
        result.error=reason.empty()?QStringLiteral("Incomplete frame block"):QString::fromStdWString(reason);
        return false;
    }
    ++result.passes;
    return true;
}
bool report(const QJsonObject& system,const std::vector<Samples>& cases,
            const QJsonArray& sideTests,QDir& dir,bool complete){
    QJsonArray rows;
    QFile csv(dir.filePath("campaign_results.csv"));
    if(csv.open(QIODevice::WriteOnly|QIODevice::Text|QIODevice::Truncate)){
        QTextStream stream(&csv);
        stream<<"scene,camera,variant,width,height,readback_depth,rounds,frames,"
              "mean_ms,median_ms,p95_ms,p99_ms,stddev_ms,cv_percent,"
              "stream_fps,block_fps_median,block_fps_min,block_fps_max,"
              "gpu_draw_ms,gpu_transfer_ms,gpu_total_ms,cpu_submit_ms,"
              "cpu_map_wait_ms,cpu_pixel_convert_ms,triangles,draw_calls,"
              "pixel_identical,status,error,image\n";
        for(const auto& c:cases){
            const auto j=c.json();rows.append(j);
            stream<<escapeCsv(c.scene)<<','<<escapeCsv(c.camera)<<','
                <<escapeCsv(c.variant)<<','<<c.w<<','<<c.h<<','<<c.depth<<','
                <<c.passes<<','<<int(c.latency.size())<<','
                <<j.value("meanMs").toDouble()<<','<<j.value("medianMs").toDouble()<<','
                <<j.value("p95Ms").toDouble()<<','<<j.value("p99Ms").toDouble()<<','
                <<j.value("stddevMs").toDouble()<<','<<j.value("cvPercent").toDouble()<<','
                <<j.value("streamFps").toDouble()<<','<<j.value("blockFpsMedian").toDouble()<<','
                <<j.value("blockFpsMin").toDouble()<<','<<j.value("blockFpsMax").toDouble()<<','
                <<j.value("gpuDrawMs").toDouble()<<','<<j.value("gpuTransferMs").toDouble()<<','
                <<j.value("gpuTotalMs").toDouble()<<','<<j.value("cpuSubmitMs").toDouble()<<','
                <<j.value("cpuMapWaitMs").toDouble()<<','<<j.value("cpuPixelConvertMs").toDouble()<<','
                <<j.value("submittedTriangles").toDouble()<<','<<j.value("gpuDrawCalls").toDouble()<<','
                <<(c.parity?"true":"false")<<','<<(c.ok?"ok":"failed")<<','
                <<escapeCsv(c.error)<<','<<escapeCsv(c.image)<<'\n';
        }
    }else{
        for(const auto& c:cases)rows.append(c.json());
    }
    const QJsonObject summary{{"schemaVersion",system.value("fullBenchmark").toBool()?2:1},{"complete",complete},
        {"system",system},{"cases",rows},{"subsystemTests",sideTests},
        {"completedUtc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}};
    if(!writeJson(dir.filePath("summary.json"),summary)){
        return false;
    }
    QFile html(dir.filePath("campaign_report.html"));
    if(html.open(QIODevice::WriteOnly|QIODevice::Text|QIODevice::Truncate)){
        QTextStream out(&html);
        out<<"<!doctype html><html lang=\"fr\"><meta charset=\"utf-8\">"
              "<title>CSE WARP V17 — Full Benchmark</title>"
              "<style>body{font:15px system-ui;max-width:1300px;margin:35px auto;"
              "padding:0 15px;color:#172336}table{border-collapse:collapse;width:100%}"
              "th,td{border-bottom:1px solid #ddd;padding:8px;text-align:right}"
              "td:first-child,th:first-child{text-align:left}th{background:#eaf0f8}"
              "small{color:#596579}</style><h1>CSE WARP V17 — Full Benchmark</h1>"
              "<p>Terminé : "<<(complete?"oui":"non")<<". La campagne compare DX11 Raster, Vulkan Raster, LumaTrace BVH4, DX11 Compute et le CPU PBR + GI unifié, avec des réglages de rebonds distincts sur ce même intégrateur. Les scènes dont la géométrie n’est pas compatible LumaTrace sont marquées « skipped ». Les passes GPU mesurent le rendu hors écran avec lecture des pixels; elles ne mesurent pas la présentation native Qt/WSI.</p>"
              "<table><tr><th>Scène / caméra / variante</th><th>Pixels</th>"
              "<th>Buffers</th><th>Images</th><th>FPS débit</th><th>P50 ms</th>"
              "<th>P95 ms</th><th>Dispersion %</th><th>GPU draw ms</th>"
              "<th>Pixels identiques</th></tr>";
        for(const auto& c:cases){
            auto j=c.json();
            out<<"<tr><td>"<<(c.scene+" / "+c.camera+" / "+c.variant).toHtmlEscaped()
               <<"</td><td>"<<c.w<<"×"<<c.h<<"</td><td>"<<c.depth
               <<"</td><td>"<<c.latency.size()<<"</td><td>"
               <<QString::number(j.value("streamFps").toDouble(),'f',2)
               <<"</td><td>"<<QString::number(j.value("medianMs").toDouble(),'f',2)
               <<"</td><td>"<<QString::number(j.value("p95Ms").toDouble(),'f',2)
               <<"</td><td>"<<QString::number(j.value("cvPercent").toDouble(),'f',1)
               <<"</td><td>"<<QString::number(j.value("gpuDrawMs").toDouble(),'f',2)
               <<"</td><td>"<<(c.parity?"oui":"NON")<<"</td></tr>";
        }
        out<<"</table><p><small>Comparaison valide uniquement à qualité, scène et "
              "résolution égales. P50/P95 mesurent la latence de chaque image; "
              "FPS débit inclut remplissage et vidage du pipeline. Les mesures "
              "de bloc permettent d'identifier la variation thermique.</small></p>"
              "<h2>Autres sous-systèmes</h2><pre>"
           <<QString::fromUtf8(QJsonDocument(sideTests).toJson(QJsonDocument::Indented)).toHtmlEscaped()
           <<"</pre></html>";
    }
    return true;
}
QJsonObject subsystem(QString name,QString variant,double elapsed,bool ok=true,
                      QString note={}){
    return QJsonObject{{"name",name},{"variant",variant},{"elapsedMs",elapsed},
                       {"status",ok?"ok":"skipped"},{"note",note}};
}
} // namespace

int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    QTextStream out(stdout),err(stderr);
    const auto args=app.arguments();
    if(args.size()<3){
        err<<"Usage: moteur3d_v17_campaign scene.json outdir [--full-benchmark] [--rounds 6] "
              "[--frames 12] [--warmup 2] [--all-scenes] [--include-cpu] "
              "[--smoke] [--simulation] [--raster-msaa 1|2|4|8] [--raster-anisotropy 1|2|4|8|16] "
              "[--raster-lod-percent 50..200] [--raster-culling 0|1] "
              "[--raster-lod-enabled 0|1]\n";
        return 2;
    }
    Config cfg;
    cfg.selected=QFileInfo(args[1]).absoluteFilePath();
    cfg.baseDir=args[2];
    cfg.smoke=args.contains("--smoke");
    cfg.simulation=args.contains("--simulation");
    cfg.fullBenchmark=args.contains("--full-benchmark");
    if(cfg.fullBenchmark)setRasterCloudTimeScale(0.f);
    if(cfg.smoke&&cfg.simulation){
        err<<"--smoke and --simulation cannot be combined\n";return 2;
    }
    cfg.allScenes=args.contains("--all-scenes")&&!cfg.smoke;
    cfg.includeCpu=args.contains("--include-cpu")&&!cfg.smoke;
    cfg.quality=rasterQualitySettings();
    const auto parseInt=[&](QString key,int& value,int lo,int hi)->bool{
        int at=args.indexOf(key);
        if(at<0)return true;
        bool ok=false;
        int v=at+1<args.size()?args[at+1].toInt(&ok):0;
        if(!ok||v<lo||v>hi){err<<"Invalid "<<key<<" (expected "<<lo<<".."<<hi<<")\n";return false;}
        value=v;return true;
    };
    if(!parseInt("--rounds",cfg.rounds,1,30)||
       !parseInt("--frames",cfg.frames,2,240)||
       !parseInt("--warmup",cfg.warmup,0,20))return 2;
    if(cfg.smoke){cfg.rounds=2;cfg.frames=2;cfg.warmup=1;}
    // Functional full-scene WARP simulation; the normal full-quality
    // 2048px campaign is unchanged for native machine performance tests.
    if(cfg.simulation){cfg.rounds=2;cfg.frames=2;cfg.warmup=1;}
    int msaa=int(cfg.quality.msaaSamples),aniso=int(cfg.quality.anisotropy),
        lod=int(cfg.quality.lodQualityPercent),
        cull=int(cfg.quality.frustumCulling),dynamic=int(cfg.quality.dynamicLod);
    if(!parseInt("--raster-msaa",msaa,1,8)||
       !parseInt("--raster-anisotropy",aniso,1,16)||
       !parseInt("--raster-lod-percent",lod,50,200)||
       !parseInt("--raster-culling",cull,0,1)||
       !parseInt("--raster-lod-enabled",dynamic,0,1))return 2;
    cfg.quality.msaaSamples=uint32_t(msaa);
    cfg.quality.anisotropy=uint32_t(aniso);
    cfg.quality.lodQualityPercent=uint32_t(lod);
    cfg.quality.frustumCulling=cull!=0;
    cfg.quality.dynamicLod=dynamic!=0;
    std::wstring error;
    if(!setRasterQualitySettings(cfg.quality,error)){
        err<<"Invalid raster settings: "<<QString::fromStdWString(error)<<"\n";return 2;
    }
    const QString stamp=QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz");
    const QString runName=(cfg.fullBenchmark
        ?QStringLiteral("CSE-WARP-V17.%1-FULL-BENCHMARK-%2")
        :QStringLiteral("CSE-WARP-V17.%1-CAMPAGNE-%2"))
        .arg(CSE_WARP_BUILD_NUMBER).arg(stamp);
    if(!QDir(cfg.baseDir).mkpath(runName)){err<<"Cannot create output directory\n";return 3;}
    QDir dir(QDir(cfg.baseDir).filePath(runName));
    dir.mkpath("images");
    QFile raw(dir.filePath("campaign_frames.csv"));
    if(!raw.open(QIODevice::WriteOnly|QIODevice::Text)){err<<"Cannot open frames CSV\n";return 3;}
    QTextStream frameCsv(&raw);
    frameCsv<<"scene,camera,variant,readback_depth,round,frame,latency_ms\n";
    QJsonObject system{
        {"engine",cfg.fullBenchmark?"CSE WARP V17 Full Benchmark":"CSE WARP V17 D3D11 campaign"},
        {"version",QStringLiteral("17.%1").arg(CSE_WARP_BUILD_NUMBER)},
        {"timestampUtc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"os",QSysInfo::prettyProductName()},
        {"architecture",QSysInfo::currentCpuArchitecture()},
        {"cpuThreads",QThread::idealThreadCount()},
        {"qt",QStringLiteral(QT_VERSION_STR)},
        {"rounds",cfg.rounds},{"framesPerRound",cfg.frames},{"warmup",cfg.warmup},
        {"smoke",cfg.smoke},{"simulation",cfg.simulation},
        {"fullBenchmark",cfg.fullBenchmark},{"includeCpuScaling",cfg.includeCpu},
        {"backendMatrix",cfg.fullBenchmark?QJsonArray{QStringLiteral("D3D11 Raster preview/readback"),QStringLiteral("Vulkan Raster preview/readback"),QStringLiteral("LumaTrace BVH4 GPU preview/readback"),QStringLiteral("D3D11 Compute preview/readback at 320x180 or 96x54 simulation"),QStringLiteral("CPU PBR + GI unified — 2 bounces, 1 spp"),QStringLiteral("CPU PBR + GI unified — 4 bounces, 1 spp")}:QJsonArray{}},
        {"allScenes",cfg.allScenes},
        {"textureResolutionLimit",cfg.smoke||cfg.simulation?256:2048},
        {"simulationHardwareNote",cfg.simulation
           ?"WARP software GPU, 256px PBR, 256x144 and 480x270. Functional coverage only, not native FPS."
           :"Normal full-quality benchmark: compare on target GPU hardware."},
        {"quality",QJsonObject{
            {"msaaRequested",msaa},{"anisotropy",aniso},{"lodPercent",lod},
            {"culling",cull!=0},{"lodEnabled",dynamic!=0}
        }},
        {"timings",cfg.fullBenchmark?"D3D11, Vulkan and LumaTrace preview/readback timings at selected camera sizes; Compute and unified CPU PBR + GI use a separate fixed low-resolution workload. These are offscreen renderer timings, not Qt/native swapchain presentation FPS.":"D3D11 GPU timestamp (draw/copy); CPU Map wait and pixel conversion; per-frame and per-block statistics. Not onscreen FPS or vsync."},
        {"limitations","No precise per-shader-stage costs, VRAM usage or Qt presentation timer. D3D11 Compute and CPU GI use a separate fixed low-resolution workload; GPU FPS values include readback and are not swapchain FPS."}
    };
    QFile revision(QCoreApplication::applicationDirPath()+"/REVISION.txt");
    if(revision.open(QIODevice::ReadOnly|QIODevice::Text))
        system["revision"]=QString::fromUtf8(revision.readAll()).trimmed().left(12);
    QJsonArray side;
    std::vector<Samples> cases;
    QStringList scenes{cfg.selected};
    if(cfg.allScenes){
        QDir appDir(QCoreApplication::applicationDirPath());
        for(const QString& item:{
            QStringLiteral("pavillon01/scene.json"),
            QStringLiteral("benchmark-civic/scene.json"),
            QStringLiteral("benchmark-civic/scene-lourd.json"),
            QStringLiteral("benchmark-civic/scene-extreme.json"),
            QStringLiteral("material-lab/scene.json"),
            QStringLiteral("pripyat-photo2scene-proof/scene.json")}){
            const QString p=appDir.absoluteFilePath(item);
            if(QFileInfo::exists(p))scenes.append(p);
        }
    }
    QSet<QString> seen;
    QStringList unique;
    for(const QString& s:scenes){
        const QString canonical=QFileInfo(s).canonicalFilePath();
        if(!canonical.isEmpty()&&!seen.contains(canonical)){
            seen.insert(canonical);unique.append(canonical);
        }
    }
    if(unique.empty()){err<<"No scene found: "<<cfg.selected<<"\n";return 4;}
    system["sceneCount"]=unique.size();
    bool allOk=true, cpuDone=false;
    for(int sceneIndex=0;sceneIndex<unique.size();++sceneIndex){
        const QString& path=unique[sceneIndex];
        const QString sceneName=QFileInfo(path).completeBaseName()+"-"
                                +QString::number(sceneIndex);
        out<<"Scene "<<(sceneIndex+1)<<"/"<<unique.size()<<": "<<path<<"\n";out.flush();
        // The previous full campaign looked stalled for more than a minute
        // while building a small scene. Show actual phase transitions and
        // durations, never invent progress or remaining-time estimates.
        out<<"  [chargement] Analyse des fichiers de scene...\n";out.flush();
        auto tick=Clock::now();
        auto loaded=m3d::v16::loadScene(path);
        const double parseMs=ms(tick);
        side.append(subsystem(sceneName,"scene_parse",parseMs,bool(loaded),loaded.error));
        out<<"  [chargement] "<<parseMs<<" ms, "<<(loaded?"OK":"ERREUR")<<"\n";out.flush();
        if(!loaded){allOk=false;continue;}
        out<<"  [construction] Geometrie et textures PBR...\n";out.flush();
        tick=Clock::now();
        const auto built=m3d::v16::buildRuntime(
            loaded.scene,(cfg.smoke||cfg.simulation)?256:2048);
        const double buildMs=ms(tick);
        side.append(subsystem(sceneName,"geometry_materials_pbr_build",
            buildMs,bool(built),built.error));
        out<<"  [construction] "<<buildMs<<" ms, "<<(built?"OK":"ERREUR")<<"\n";out.flush();
        if(!built){allOk=false;continue;}
        const auto& runtime=built.runtime;
        side.append(subsystem(sceneName,"pbr_mip_generation",runtime.pbrBuildMs));
        side.append(subsystem(sceneName,"geometry_instancing",runtime.geometryBuildMs));
        side.append(subsystem(sceneName,"bvh_build",runtime.bvhBuildMs));
        side.append(subsystem(sceneName,"lumatrace_cpu_prepare",
            runtime.lumaTraceBvhBuildMs,runtime.lumaTraceBvhError.isEmpty(),
            runtime.lumaTraceBvhError));
        out<<"  [detail] PBR "<<runtime.pbrBuildMs<<" ms ; instanciation "
           <<runtime.geometryBuildMs<<" ms ; BVH "<<runtime.bvhBuildMs
           <<" ms ; LumaTrace BVH4 "<<runtime.lumaTraceBvhBuildMs<<" ms"
           <<(runtime.lumaTraceBvhError.isEmpty()?" prêt":" indisponible")<<"\n";
        out.flush();
        updateLighting(runtime.daylightHour);
        out<<"  [ombres] Preparation de la carte CPU...\n";out.flush();
        tick=Clock::now();
        Stats shadowStats;
        const ShadowMap shadows=buildShadow(runtime.renderScene,shadowStats);
        const double shadowMs=ms(tick);
        side.append(subsystem(sceneName,"shadowmap_cpu_build",shadowMs));
        out<<"  [ombres] "<<shadowMs<<" ms\n";out.flush();
        const auto mem=memoryUsage();
        out<<"  [memoire] "<<mem.workingMiB<<" MiB actifs ; pic processus "
           <<mem.peakMiB<<" MiB\n";out.flush();
        side.append(QJsonObject{{"name",sceneName},{"variant","memory_after_scene_build"},
            {"workingMiB",mem.workingMiB},{"peakMiB",mem.peakMiB},
            {"triangles",double(runtime.renderScene.obj.size())},
            {"materialCount",int(runtime.renderScene.mat.size())},
            {"cameraCount",int(runtime.cameras.size())}});
        if(runtime.cameras.empty()){allOk=false;continue;}
        const int cameras=cfg.smoke?1:std::min(2,int(runtime.cameras.size()));
        const QVector<QSize> sizes=cfg.smoke
            ?QVector<QSize>{QSize(320,180)}
            :cfg.simulation
                ?QVector<QSize>{QSize(256,144),QSize(480,270)}
                :QVector<QSize>{QSize(1366,768),QSize(1920,1080)};
        for(int cameraIndex=0;cameraIndex<cameras;++cameraIndex){
            const auto& preset=runtime.cameras[cameraIndex];
            for(const QSize size:sizes){
                const auto camera=m3d::v16::makeCamera(preset,size.width(),size.height());
                const QString variant=QStringLiteral("Raster GPU qualité constante");
                const size_t index=cases.size();
                for(int depth=1;depth<=3;++depth){
                    Samples entry;
                    entry.scene=sceneName;entry.camera=preset.id;entry.variant=variant;
                    entry.w=size.width();entry.h=size.height();
                    entry.depth=depth;entry.requestedMsaa=msaa;
                    cases.push_back(std::move(entry));
                }
                size_t vkIndex=cases.size();
                if(cfg.fullBenchmark){
                    Samples vkCase;
                    vkCase.scene=sceneName;vkCase.camera=preset.id;
                    vkCase.variant=QStringLiteral("Vulkan Raster preview + readback");
                    vkCase.w=size.width();vkCase.h=size.height();vkCase.depth=1;
                    vkCase.requestedMsaa=msaa;
                    cases.push_back(std::move(vkCase));
                }
                const size_t lumaIndex=cases.size();
                if(cfg.fullBenchmark){
                    Samples lumaCase;
                    lumaCase.scene=sceneName;lumaCase.camera=preset.id;
                    lumaCase.variant=QStringLiteral("LumaTrace BVH4 GPU lighting + Raster preview/readback");
                    lumaCase.w=size.width();lumaCase.h=size.height();lumaCase.depth=1;
                    lumaCase.requestedMsaa=msaa;
                    if(runtime.lumaTraceBvh4.nodes.empty()){
                        lumaCase.skipped=true;
                        lumaCase.ok=false;
                        lumaCase.error=runtime.lumaTraceBvhError.isEmpty()
                            ?QStringLiteral("LumaTrace BVH4 unavailable for this scene geometry")
                            :runtime.lumaTraceBvhError;
                    }
                    cases.push_back(std::move(lumaCase));
                }
                const auto renderVulkan=[&](std::vector<uint32_t>& image,Stats& frameStats,
                                            std::wstring& why){
                    auto& entry=cases[vkIndex];
                    return renderVulkanPreview(runtime.renderScene,shadows,camera,
                        entry.w,entry.h,image,frameStats,why);
                };
                const auto renderLumaTrace=[&](std::vector<uint32_t>& image,Stats& frameStats,
                                               std::wstring& why){
                    auto& entry=cases[lumaIndex];
                    if(runtime.lumaTraceBvh4.nodes.empty()){
                        why=runtime.lumaTraceBvhError.isEmpty()
                            ?L"LumaTrace BVH4 is not available for this scene"
                            :runtime.lumaTraceBvhError.toStdWString();
                        return false;
                    }
                    return renderLumaTracePreview(runtime.renderScene,runtime.lumaTraceBvh4,
                        shadows,camera,entry.w,entry.h,image,frameStats,why);
                };
                // Rotate five paths across rounds to avoid measuring the newer
                // GPU backends only after the same raster mode and heat profile.
                const int modeCount=cfg.fullBenchmark?5:3;
                for(int round=0;round<cfg.rounds;++round){
                    for(int order=0;order<modeCount;++order){
                        const int mode=(order+round)%modeCount;
                        if(cfg.fullBenchmark&&(mode==3||mode==4)){
                            const size_t backendIndex=mode==3?vkIndex:lumaIndex;
                            auto& entry=cases[backendIndex];
                            const bool isLumaTrace=mode==4;
                            const auto renderBackend=[&](std::vector<uint32_t>& image,
                                                              Stats& frameStats,
                                                              std::wstring& why){
                                return isLumaTrace
                                    ?renderLumaTrace(image,frameStats,why)
                                    :renderVulkan(image,frameStats,why);
                            };
                            if(entry.ok&&!runSynchronousBlock(entry,round,cfg.frames,
                                                               cfg.warmup,renderBackend,frameCsv)){
                                allOk=false;
                                err<<"FAILED "<<sceneName<<" "
                                   <<(isLumaTrace?"LumaTrace BVH4":"Vulkan Raster")
                                   <<": "<<entry.error<<"\n";
                            }else if(entry.ok){
                                out<<"  "<<preset.id<<" "<<size.width()<<"x"<<size.height()
                                   <<" "<<(isLumaTrace?"LumaTrace BVH4":"Vulkan")
                                   <<" round "<<(round+1)<<"/"<<cfg.rounds
                                   <<" => "<<QString::number(entry.blockFps.back(),'f',2)
                                   <<" renderer FPS (readback)\n";out.flush();
                            }
                        }else{
                            const int depth=mode+1;
                            Samples& entry=cases[index+size_t(depth-1)];
                            if(!entry.ok)continue;
                            if(!runRasterBlock(runtime.renderScene,shadows,camera,entry,
                                               round,cfg.frames,cfg.warmup,frameCsv)){
                                allOk=false;
                                err<<"FAILED "<<sceneName<<" depth "<<depth<<": "<<entry.error<<"\n";
                            }else{
                                out<<"  "<<preset.id<<" "<<size.width()<<"x"<<size.height()
                                   <<" DX11 buffer "<<depth<<" round "<<(round+1)<<"/"<<cfg.rounds
                                   <<" => "<<QString::number(entry.blockFps.back(),'f',2)
                                   <<" pipeline FPS\n";out.flush();
                            }
                        }
                    }
                }
                // Compare the DX11 readback-depth variants independently from
                // repeated-frame determinism. Vulkan is compared within its
                // own backend and is reported as a separate case.
                const auto& reference=cases[index].baseline;
                for(size_t j=index;j<index+3;++j){
                    auto& entry=cases[j];
                    if(reference.empty()||entry.baseline!=reference){
                        entry.parity=false;entry.ok=false;
                        entry.error=QStringLiteral("1/2/3 buffer pixel mismatch");
                        allOk=false;
                    }
                    if(!entry.baseline.empty()){
                        const QString name=QStringLiteral("images/scene%1_cam%2_%3x%4_depth%5.png")
                            .arg(sceneIndex).arg(cameraIndex).arg(entry.w).arg(entry.h).arg(entry.depth);
                        if(writeImage(dir.filePath(name),entry.baseline,entry.w,entry.h))
                            entry.image=name;
                    }
                }
                if(cfg.fullBenchmark){
                    auto& entry=cases[vkIndex];
                    if(!entry.baseline.empty()){
                        const QString name=QStringLiteral("images/full_scene%1_cam%2_%3x%4_vulkan.png")
                            .arg(sceneIndex).arg(cameraIndex).arg(entry.w).arg(entry.h);
                        if(writeImage(dir.filePath(name),entry.baseline,entry.w,entry.h))
                            entry.image=name;
                    }
                }
                if(cfg.fullBenchmark){
                    auto& entry=cases[lumaIndex];
                    if(!entry.baseline.empty()){
                        const QString name=QStringLiteral("images/full_scene%1_cam%2_%3x%4_lumatrace.png")
                            .arg(sceneIndex).arg(cameraIndex).arg(entry.w).arg(entry.h);
                        if(writeImage(dir.filePath(name),entry.baseline,entry.w,entry.h))
                            entry.image=name;
                    }
                }
                report(system,cases,side,dir,false);
            }
        }
        // CPU multi-core and Compute are separate diagnostic workloads, not
        // a misleading FPS comparison with the full-size Raster image.
        // The previous filename-based "sceneName" check never matched
        // pavillon01: scene.json becomes "scene-1". Choose the actual parent
        // directory, then only fall back to the last scene when no pavilion
        // is present in the campaign.
        const bool isPavilion=QFileInfo(path).dir().dirName().compare(
            QStringLiteral("pavillon01"),Qt::CaseInsensitive)==0;
        const bool pavilionPresent=std::any_of(unique.cbegin(),unique.cend(),
            [](const QString& p){return QFileInfo(p).dir().dirName().compare(
                QStringLiteral("pavillon01"),Qt::CaseInsensitive)==0;});
        if((cfg.includeCpu||cfg.fullBenchmark)&&!cpuDone &&
           (!cfg.allScenes || isPavilion ||
            (!pavilionPresent&&sceneIndex+1==unique.size()))){
            cpuDone=true;
            out<<"  [diagnostic CPU/Compute] scene "<<sceneName
               <<" : "<<cfg.rounds<<" series de mesure par nombre de threads\n";
            out.flush();
            const auto& preset=runtime.cameras.first();
            const int cpuW=cfg.simulation?96:320;
            const int cpuH=cfg.simulation?54:180;
            const auto cam=m3d::v16::makeCamera(preset,cpuW,cpuH);
            std::vector<uint32_t> pixels;
            std::atomic<uint64_t> generation{1};
            const int available=std::clamp(QThread::idealThreadCount(),1,32);
            if(cfg.fullBenchmark){
                Samples cpuCase;
                cpuCase.scene=sceneName;cpuCase.camera=preset.id;
                cpuCase.variant=QStringLiteral("CPU PBR + GI unifié (1 spp, 4 rebonds, %1 threads)")
                    .arg(available);
                cpuCase.w=cpuW;cpuCase.h=cpuH;cpuCase.depth=1;
                const size_t cpuIndex=cases.size();
                cases.push_back(std::move(cpuCase));
                auto& entry=cases[cpuIndex];
                const auto renderUnifiedCpu=[&](std::vector<uint32_t>& image,Stats& frameStats,
                                                std::wstring& why){
                    std::vector<V> hdrAccum;
                    frameStats=renderGiAccumulatePass(runtime.renderScene,shadows,cam,
                        cpuW,cpuH,hdrAccum,image,0,1,unsigned(available),generation,1,4);
                    if(image.size()!=size_t(cpuW)*size_t(cpuH)){
                        why=L"CPU PBR + GI renderer returned an incomplete image";return false;
                    }
                    frameStats.ms=0.;
                    frameStats.tests=0; // CPU intersection tests are not submitted triangles.
                    return true;
                };
                const int cpuRounds=std::min(cfg.rounds,3);
                const int cpuFrames=std::min(cfg.frames,6);
                const int cpuWarmup=std::min(cfg.warmup,1);
                tick=Clock::now();
                for(int round=0;round<cpuRounds&&entry.ok;++round){
                    if(!runSynchronousBlock(entry,
                           round,cpuFrames,cpuWarmup,renderUnifiedCpu,frameCsv)){
                        allOk=false;
                        err<<"FAILED "<<sceneName<<" CPU PBR + GI: "<<entry.error<<"\n";
                        break;
                    }
                }
                const double cpuElapsed=ms(tick);
                side.append(subsystem(sceneName,"cpu_pbr_gi_full_benchmark",
                    cpuElapsed,entry.ok,QStringLiteral("%1 spp, %2 threads, %3x%4; %5 rounds x %6 frames")
                    .arg(1).arg(available).arg(cpuW).arg(cpuH).arg(cpuRounds).arg(cpuFrames)));
                if(!entry.baseline.empty()){
                    const QString name=QStringLiteral("images/full_scene%1_cpu_direct_%2x%3.png")
                        .arg(sceneIndex).arg(cpuW).arg(cpuH);
                    if(writeImage(dir.filePath(name),entry.baseline,cpuW,cpuH))
                        entry.image=name;
                }
                report(system,cases,side,dir,false);
            }
            if(cfg.includeCpu)for(int workers:{1,2,4,8,16,32}){
                if(workers>available)continue;
                std::vector<double> times;
                // CPU trend must use the same repeat count as the GPU
                // campaign instead of two noisy timing samples.
                for(int rep=0;rep<cfg.rounds;++rep){
                    tick=Clock::now();
                    std::vector<V> hdrAccum;
                    const Stats result=renderGiAccumulatePass(runtime.renderScene,shadows,cam,
                        cpuW,cpuH,hdrAccum,pixels,0,1,unsigned(workers),generation,1,4);
                    const double wallMs=ms(tick);
                    times.push_back(wallMs);
                    if(rep==0)
                        side.append(QJsonObject{{"name",sceneName},{"variant","cpu_pbr_gi_counters"},
                            {"threads",workers},{"rays",double(result.rays)},
                            {"triangleTests",double(result.tests)}});
                }
                side.append(QJsonObject{{"name",sceneName},{"variant","cpu_pbr_gi_scaling"},
                    {"threads",workers},{"resolution",cfg.simulation?"96x54":"320x180"},
                    {"meanMs",mean(times)},{"medianMs",pct(times,.5)},
                    {"p95Ms",pct(times,.95)},{"stddevMs",deviation(times)},
                    {"cvPercent",mean(times)>0?100.*deviation(times)/mean(times):0.},
                    {"runs",int(times.size())},{"note","No GPU comparison; unified CPU PBR + GI, 1 spp and 4 bounces"}});
                out<<"  CPU "<<workers<<" threads "<<mean(times)
                   <<" ms @"<<cpuW<<"x"<<cpuH<<"\n";out.flush();
            }
            if(cfg.fullBenchmark){
                const auto runAuxiliary=[&](Samples sample,const QString& tag,
                                            auto&& renderFn){
                    const size_t caseIndex=cases.size();
                    cases.push_back(std::move(sample));
                    auto& entry=cases[caseIndex];
                    const int auxiliaryRounds=std::min(cfg.rounds,3);
                    const int auxiliaryFrames=std::min(cfg.frames,6);
                    const int auxiliaryWarmup=std::min(cfg.warmup,1);
                    tick=Clock::now();
                    for(int round=0;round<auxiliaryRounds&&entry.ok;++round){
                        if(!runSynchronousBlock(entry,round,auxiliaryFrames,
                                                auxiliaryWarmup,renderFn,frameCsv)){
                            allOk=false;
                            err<<"FAILED "<<sceneName<<" "<<entry.variant
                               <<": "<<entry.error<<"\n";
                            break;
                        }
                    }
                    const double elapsed=ms(tick);
                    side.append(subsystem(sceneName,tag,elapsed,entry.ok,
                        QStringLiteral("%1x%2; %3 rounds x %4 frames")
                            .arg(entry.w).arg(entry.h).arg(auxiliaryRounds)
                            .arg(auxiliaryFrames)));
                    if(!entry.baseline.empty()){
                        const QString name=QStringLiteral("images/full_scene%1_%2_%3x%4.png")
                            .arg(sceneIndex).arg(tag).arg(entry.w).arg(entry.h);
                        if(writeImage(dir.filePath(name),entry.baseline,entry.w,entry.h))
                            entry.image=name;
                    }
                    report(system,cases,side,dir,false);
                };
                Samples computeCase;
                computeCase.scene=sceneName;computeCase.camera=preset.id;
                computeCase.variant=QStringLiteral("GPU D3D11 Compute — fixed diagnostic workload");
                computeCase.w=cpuW;computeCase.h=cpuH;computeCase.depth=1;
                const auto renderCompute=[&](std::vector<uint32_t>& image,Stats& stats,
                                             std::wstring& why){
                    return renderCompute11Preview(runtime.renderScene,cam,cpuW,cpuH,
                                                   image,stats,why);
                };
                runAuxiliary(std::move(computeCase),
                    cfg.simulation?QStringLiteral("d3d11_compute_96x54")
                                  :QStringLiteral("d3d11_compute_320x180"),
                    renderCompute);

                for(const unsigned bounces:{2u,4u}){
                    Samples giCase;
                    giCase.scene=sceneName;giCase.camera=preset.id;
                    giCase.variant=QStringLiteral("CPU PBR + GI unifié — %1 rebonds, 1 spp")
                        .arg(bounces);
                    giCase.w=cpuW;giCase.h=cpuH;giCase.depth=1;
                    const auto renderGi=[&,bounces](std::vector<uint32_t>& image,
                                                    Stats& stats,std::wstring& why){
                        std::vector<V> accum;
                        stats=renderGiAccumulatePass(runtime.renderScene,shadows,cam,
                            cpuW,cpuH,accum,image,0,1,unsigned(available),
                            generation,1,bounces);
                        if(image.size()!=size_t(cpuW)*size_t(cpuH)){
                            why=L"CPU GI renderer returned an incomplete image";
                            return false;
                        }
                        return true;
                    };
                    runAuxiliary(std::move(giCase),
                        QStringLiteral("cpu_gi_%1_bounces").arg(bounces),renderGi);
                }
            }
            if(cfg.includeCpu&&!cfg.fullBenchmark){
            tick=Clock::now();
            Stats computeStats;
            std::wstring computeError;
            out<<"  [Compute DirectX 11] Initialisation/test "<<cpuW<<"x"
               <<cpuH<<"...\n";out.flush();
            bool gpuOk=renderCompute11Preview(runtime.renderScene,cam,cpuW,cpuH,
                                               pixels,computeStats,computeError);
            side.append(subsystem(sceneName,
                cfg.simulation?"d3d11_compute_96x54":"d3d11_compute_320x180",
                ms(tick),gpuOk,QString::fromStdWString(computeError)));
            if(cfg.simulation&&!gpuOk){
                allOk=false;
                err<<"TOTAL SIMULATION COMPUTE FAILED: "
                   <<QString::fromStdWString(computeError)<<"\n";
                err.flush();
            }
            }
        }
        report(system,cases,side,dir,false);
    }
    if(cfg.fullBenchmark){releaseVulkanPreviewForCurrentThread();setRasterCloudTimeScale(1.f);}
    if(!report(system,cases,side,dir,true)){
        err<<"Cannot write benchmark summary\n";
        return 8;
    }
    out<<"Campaign complete: "<<cases.size()<<" GPU cases, "
       <<side.size()<<" subsystem records; result "<<dir.absolutePath()<<"\n";
    return allOk?0:7;
}

#include "benchmark.h"
#include "benchmark_profile_compare.h"
#include "render_watchdog.h"
#include "benchmark_backend_check.h"
#include "benchmark_image_compare.h"
#include "benchmark_settings.h"
#include "github_store.h"
#include "viewer_scene.h"
#include "render_worker.h"
#include <QCryptographicHash>
#include <QCoreApplication>
#include <vector>
#include <utility>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSysInfo>
#include <QUuid>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <map>
#include <QJsonValue>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dxgi1_2.h>
#endif

namespace cse::warp::viewer {
namespace {
QString progressFile;
QString arg(const QStringList& args,const QString& key,const QString& fallback={}) {
    int i=args.indexOf(key); return i<0 ? fallback : args.value(i+1,fallback);
}
QByteArray digest(const QByteArray& data) {
    return QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex();
}
bool save(const QString& path,const QByteArray& data) {
    QSaveFile f(path); return f.open(QIODevice::WriteOnly) && f.write(data)==data.size() && f.commit();
}
QByteArray read(const QString& path) {
    QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
void progress(const QString& line) {
    if(!progressFile.isEmpty())save(progressFile,line.toUtf8());
}
QJsonArray vector(scene::Vec3 p) { return {p.x,p.y,p.z}; }
QJsonObject cameraJson(const render::CameraView& c) {
    return {{"position",vector(c.position)},{"target",vector(c.target)},{"up",vector(c.up)},
        {"fov",c.fieldOfViewDegrees},{"axis",int(c.fieldOfViewAxis)},
        {"near",c.nearPlane},{"far",c.farPlane}};
}
QJsonObject hardware() {
    QJsonObject h{{"os",QSysInfo::prettyProductName()},{"arch",QSysInfo::currentCpuArchitecture()},
        {"cpu",qEnvironmentVariable("PROCESSOR_IDENTIFIER")}};
    if(h.value("cpu").toString().isEmpty()) {
        const auto info=QString::fromUtf8(read("/proc/cpuinfo")).split('\n');
        for(const auto& l:info) if(l.startsWith("model name")) {h.insert("cpu",l.section(':',1).trimmed());break;}
    }
#ifdef _WIN32
    IDXGIFactory1* factory=nullptr; IDXGIAdapter1* adapter=nullptr;
    if(SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1),reinterpret_cast<void**>(&factory)))) {
        if(SUCCEEDED(factory->EnumAdapters1(0,&adapter))) {
            DXGI_ADAPTER_DESC1 d{};
            if(SUCCEEDED(adapter->GetDesc1(&d))) {
                h.insert("system_adapter",QString::fromWCharArray(d.Description));
                h.insert("vendor",int(d.VendorId)); h.insert("device",int(d.DeviceId));
                h.insert("subsystem",double(d.SubSysId)); h.insert("revision",int(d.Revision));
            }
            adapter->Release();
        }
        factory->Release();
    }
#endif
    return h; // System adapter identity is indicative, not proof of the selected GPU.
}
double percentileSorted(const std::vector<double>& v,double p) {
    if(v.empty())return 0;
    const double x=p*(v.size()-1);
    const size_t a=size_t(x),b=std::min(a+1,v.size()-1);return v[a]+(v[b]-v[a])*(x-a);
}
QJsonObject statistics(const std::vector<double>& v) {
    if(v.empty())return {};
    auto sorted=v;std::sort(sorted.begin(),sorted.end());
    return {{"count",int(v.size())},{"mean_ms",std::accumulate(v.begin(),v.end(),0.)/v.size()},
        {"p50_ms",percentileSorted(sorted,.5)},{"p95_ms",percentileSorted(sorted,.95)},
        {"p99_ms",percentileSorted(sorted,.99)},{"max_ms",sorted.back()}};
}
// GPU timings are included only when the backend reports them.
struct ProfileTotal {
    double exclusive=0,inclusive=0,maximum=0,calls=0;
    int frames=0;
};
using ProfileGroup=std::map<QString,ProfileTotal>;
struct ProfileSummary {
    ProfileGroup main,workers,gpu,handoffs;
    int frames=0,handoffFrames=0;
    double capturedItems=0,baseCopiedItems=0,workerCopiedItems=0;
    void addHandoffs(const QJsonObject& p) {
        if(p.isEmpty())return;
        ++handoffFrames;
        capturedItems+=p.value("captured_items").toDouble();
        baseCopiedItems+=p.value("base_copied_items").toDouble();
        workerCopiedItems+=p.value("worker_copied_items").toDouble();
        for(const auto& v:p.value("stages").toArray()) {
            const auto o=v.toObject();const auto name=o.value("name").toString();
            if(name.isEmpty())continue;
            auto& t=handoffs[name];++t.frames;
            const double ms=o.value("ms").toDouble();
            t.exclusive+=ms;t.inclusive+=ms;t.maximum=std::max(t.maximum,ms);
            t.calls+=o.value("calls").toDouble();
        }
    }
    void add(const QJsonObject& p) {
        if(p.isEmpty())return;
        ++frames;
        auto collect=[](const QJsonArray& rows,ProfileGroup& group,bool isGpu) {
            for(const auto& v:rows) {
                const auto row=v.toObject();const auto name=row.value("name").toString();
                if(name.isEmpty())continue;
                auto& t=group[name];++t.frames;
                const double ms=row.value(isGpu?"ms":"exclusive_ms").toDouble();
                t.exclusive+=ms;
                t.inclusive+=row.value("inclusive_ms").toDouble(ms);
                t.maximum=std::max(t.maximum,row.value("max_ms").toDouble(ms));
                t.calls+=row.value("calls").toDouble(1);
            }
        };
        collect(p.value("main").toArray(),main,false);
        collect(p.value("workers").toArray(),workers,false);
        collect(p.value("gpu").toArray(),gpu,true);
    }
    static QJsonArray json(const ProfileGroup& group) {
        QJsonArray rows;
        for(const auto& entry:group) {
            const auto& t=entry.second;
            rows.append(QJsonObject{{"name",entry.first},{"reported_frames",t.frames},
                {"mean_exclusive_ms",t.exclusive/t.frames},{"mean_inclusive_ms",t.inclusive/t.frames},
                {"max_ms",t.maximum},{"calls",t.calls}});
        }
        return rows;
    }
    QJsonObject toJson() const {
        return {{"reported_frames",frames},{"main",json(main)},{"workers",json(workers)},{"gpu",json(gpu)}};
    }
    QJsonObject handoffsJson() const {
        QJsonArray rows;
        for(const auto& entry:handoffs) {
            const auto& t=entry.second;
            rows.append(QJsonObject{{"name",entry.first},{"reported_frames",t.frames},
                {"mean_ms",t.inclusive/t.frames},{"max_ms",t.maximum},{"calls",t.calls}});
        }
        return {{"reported_frames",handoffFrames},{"stages",rows},
            {"captured_items",capturedItems},{"base_copied_items",baseCopiedItems},
            {"worker_copied_items",workerCopiedItems}};
    }
};
QString csvCell(QString s) { s.replace('"',"\"\""); return '"'+s+'"'; }
QByteArray csvReport(const QJsonArray& results) {
    QString text="scenario,backend,camera,variant,width,height,status,count,mean_ms,p50_ms,p95_ms,p99_ms,max_ms,baseline_p50_ms,speedup\n";
    for(const auto& value:results) {
        const auto r=value.toObject(), s=r.value("wall").toObject(), comparison=r.value("comparison").toObject();
        QStringList cells;
        for(const auto& k:{"key","backend","camera","variant"}) cells<<csvCell(r.value(k).toString());
        cells<<QString::number(r.value("width").toInt())<<QString::number(r.value("height").toInt())
             <<csvCell(r.value("status").toString());
        for(const auto& k:{"count","mean_ms","p50_ms","p95_ms","p99_ms","max_ms"})
            cells<<QString::number(s.value(k).toDouble(),'g',10);
        cells<<QString::number(comparison.value("baseline_p50_ms").toDouble(),'g',10)
             <<QString::number(comparison.value("speedup").toDouble(),'g',10);
        text+=cells.join(',')+'\n';
    }
    return text.toUtf8();
}
QJsonObject compare(const QJsonObject& baseline,const QJsonObject& meta,const QJsonObject& row) {
    if(baseline.isEmpty())return {};
    const auto old=baseline.value("metadata").toObject();
    if(old.value("scene_sha256")!=meta.value("scene_sha256"))return {{"status","scene_mismatch"}};
    if(old.value("scene_resources_sha256").toString().isEmpty())return {{"status","legacy_scene_unverified"}};
    if(old.value("scene_resources_sha256")!=meta.value("scene_resources_sha256"))return {{"status","resources_mismatch"}};
    if(old.value("hardware")!=meta.value("hardware"))return {{"status","hardware_mismatch"}};
    for(const auto& value:baseline.value("results").toArray()) {
        const auto r=value.toObject();
        if(r.value("key")!=row.value("key") || r.value("status")!="ok")continue;
        const double before=r.value("wall").toObject().value("p50_ms").toDouble();
        const double after=row.value("wall").toObject().value("p50_ms").toDouble();
        if(before>0 && after>0) {
            return {{"status","matched"},{"baseline_p50_ms",before},{"speedup",before/after},
                {"change_percent",100*(after-before)/before},
                {"function_profile",compareBenchmarkProfiles(r.value("function_profile").toObject(),
                                                              row.value("function_profile").toObject())},
                {"scene_updates",compareBenchmarkUpdates(r.value("scene_update_stats").toObject(),
                                                          row.value("scene_update_stats").toObject())}};
        }
    }
    return {{"status","scenario_missing"}};
}
}
int runBenchmark(const QStringList& args) {
    const QString folder=arg(args,"--scene",QCoreApplication::applicationDirPath()+"/scene");
    const QString out=arg(args,"--benchmark-dir");
    if(out.isEmpty() || !QDir().mkpath(out)) {
        std::fprintf(stderr,"Benchmark: invalid output directory\n");return 1;
    }
    QDir dir(out);
    progressFile=dir.filePath("benchmark.progress.txt");
    const auto stateFile=dir.filePath("benchmark.state.json");
    const QString eventsFile=dir.filePath("benchmark.events.jsonl");
    {
        QFile f(eventsFile);
        if(!f.open(QIODevice::WriteOnly|QIODevice::Truncate)) {
            std::fprintf(stderr,"Benchmark: cannot create event log\n");return 1;
        }
    }
    auto event=[&](const QString& kind,const QJsonObject& fields) {
        QJsonObject entry=fields;
        entry.insert("event",kind);
        entry.insert("utc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
        QFile f(eventsFile);
        const QByteArray line=QJsonDocument(entry).toJson(QJsonDocument::Compact)+'\n';
        if(!f.open(QIODevice::WriteOnly|QIODevice::Append) || f.write(line)!=line.size() || !f.flush())
            std::fprintf(stderr,"Benchmark: cannot append event log\n");
    };
    auto fatal=[&](const QString& reason) {
        progress("ERROR "+reason);
        event("fatal",{{"reason",reason}});
        std::fprintf(stderr,"Benchmark: %s\n",reason.toUtf8().constData());
        return 1;
    };
    auto state=[&](int done,int total,double fraction,const QString& message) {
        const QJsonObject obj{{"completed",done},{"total",total},{"fraction",fraction},{"message",message}};
        save(stateFile,QJsonDocument(obj).toJson(QJsonDocument::Compact));
    };
    state(0,0,0,"Chargement de la scène…");
    const bool full=arg(args,"--benchmark-mode","quick")=="full";
    const auto durationArg=arg(args,"--benchmark-duration-seconds",full?"14400":"600");
    bool durationOk=false;
    const int duration=durationArg.toInt(&durationOk);
    if(!durationOk || duration<0 || duration>86400) return fatal("Durée invalide");
    const QStringList permitted={"dx11_raster","vulkan","lumatrace","dx11_compute","cpu_gi"};
    const auto backends=arg(args,"--benchmark-backends","dx11_raster,vulkan,lumatrace").split(',',Qt::SkipEmptyParts);
    if(backends.isEmpty()) return fatal("Aucun backend sélectionné");
    for(const auto& b:backends)if(!permitted.contains(b)) return fatal("Backend invalide · "+b);
    BenchmarkSettings configured;
    const QString configPath=arg(args,"--benchmark-config");
    if(!configPath.isEmpty()) {
        QString error;
        if(!loadBenchmarkSettings(configPath,configured,error)) return fatal("Configuration · "+error);
    }
    QJsonObject baseline;
    const auto baselinePath=arg(args,"--benchmark-baseline");
    if(!baselinePath.isEmpty()) {
        baseline=QJsonDocument::fromJson(read(baselinePath)).object();
        if(baseline.value("schema").toInt()!=1) return fatal("Référence incompatible");
    }
    try {
        progress("INFO Chargement de scène");
        auto scene=load(folder);
        if(scene.viewpoints.empty() || !scene.runtime) return fatal("Scène vide");
        const QString sceneHash=scene.manifestSha256;
        if(sceneHash.isEmpty() || scene.resourceFingerprint.isEmpty())return fatal("Empreinte de scène absente");
        QJsonObject meta{{"scene_sha256",sceneHash},{"scene_resources_sha256",scene.resourceFingerprint},
            {"scene_resource_count",scene.resourceCount},{"hardware",hardware()},
            {"build",QStringLiteral(WARP_GIT_FULL_SHA)},{"branch",QStringLiteral(WARP_GIT_BRANCH)},
            {"mode",full ? "full" : "quick"},{"target_seconds",duration},{"created_utc",QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
            {"measurement","offscreen synchronous wall time including host and readback"},
            {"gpu_identity","system adapter 0; actual backend adapter may differ"}};
        QJsonArray results;
        bool anyFailure=false;
        auto writeReport=[&](const QString& name,const QString& status) {
            QJsonObject report{{"schema",1},{"status",status},{"metadata",meta},{"results",results}};
            return save(dir.filePath(name),QJsonDocument(report).toJson(QJsonDocument::Indented));
        };
        std::vector<size_t> preferred;
        for(size_t i=0;i<scene.viewpoints.size();++i)if(scene.viewpoints[i].preview)preferred.push_back(i);
        if(preferred.empty())for(size_t i=0;i<scene.viewpoints.size();++i)preferred.push_back(i);
        const size_t n=std::min<size_t>(full ? 6 : 3,preferred.size());
        std::vector<size_t> views;
        for(size_t i=0;i<n;++i) views.push_back(preferred[i*preferred.size()/n]);
        const int warmup=full?3:1, minimumRepeats=full?12:3;
        size_t caseCount=0;
        for(const auto& b:backends) {
            const bool optical=b=="dx11_raster"||b=="vulkan"||b=="lumatrace";
            caseCount+=views.size()*(configured.variants.empty() ? (optical ? 2 : 1) : configured.variants.size());
        }
        // Persist the entire plan before the first render.
        QJsonArray plan;
        auto variantsFor=[&](const QString& backend) {
            QStringList variants;
            if(!configured.variants.empty()) {
                for(const auto& v:configured.variants)variants<<v.name;
            } else if(backend=="dx11_raster"||backend=="vulkan"||backend=="lumatrace")
                variants={"escargot_off","escargot_on"};
            else variants={"default"};
            return variants;
        };
        for(const auto& backend:backends)for(const auto view:views)
            for(const auto& variant:variantsFor(backend))
                plan.append(QJsonObject{{"index",int(plan.size())},{"backend",backend},
                    {"camera",scene.viewpoints[view].id},{"variant",variant},{"status","pending"}});
        auto savePlan=[&] {
            return save(dir.filePath("benchmark.plan.json"),
                QJsonDocument(QJsonObject{{"schema",1},{"cases",plan}}).toJson(QJsonDocument::Indented));
        };
        auto setCase=[&](int index,const QString& status,const QString& reason=QString()) {
            auto item=plan.at(index).toObject();
            item.insert("status",status);
            if(!reason.isEmpty())item.insert("reason",reason);
            plan.replace(index,item);
            if(!savePlan())event("log_error",{{"reason","Écriture du plan impossible"}});
            event(status,item);
        };
        if(!savePlan())return fatal("Écriture du plan impossible");
        event("plan",{{"total",int(plan.size())}});
        auto stopPlan=[&](int first,const QString& reason) {
            for(int i=first;i<plan.size();++i) {
                auto item=plan.at(i).toObject();
                if(item.value("status")=="pending" || item.value("status")=="running") {
                    item.insert("status","not_run");item.insert("reason",reason);
                    plan.replace(i,item);event("not_run",item);
                }
            }
            savePlan();
        };
        const double secondsPerCase=caseCount ? double(duration)/caseCount : 0.;
        int completedCases=0;
        const QString cancel=arg(args,"--benchmark-cancel-file");
        auto cancelled=[&]{return !cancel.isEmpty() && QFile::exists(cancel);};
        bool timeoutOk=false;
        const int timeout=arg(args,"--benchmark-frame-timeout-seconds","300").toInt(&timeoutOk);
        if(!timeoutOk || timeout<0 || timeout>86400)return fatal("Délai de rendu invalide");
        const bool saveImages=args.contains("--benchmark-save-images");
        const QString imageReference=arg(args,"--benchmark-image-reference");
        if(saveImages && !QDir().mkpath(dir.filePath("images")))return fatal("Dossier d’images inaccessible");
        if(saveImages && !imageReference.isEmpty() &&
           QDir(imageReference).canonicalPath()==QDir(dir.filePath("images")).canonicalPath())
            return fatal("Le dossier des images de référence doit être distinct du dossier de sortie");
        if(!writeReport("benchmark.partial.json","running"))return fatal("Rapport partiel inaccessible");
        RenderWatchdog watchdog(dir.absolutePath(),"benchmark",timeout);
        RenderWorker worker(args.contains("--software"),watchdog.progressHandle());
        uint64_t frameId=0;
        for(const auto& backend:backends) for(const auto view:views) {
            const bool optical=backend=="dx11_raster"||backend=="vulkan"||backend=="lumatrace";
            QStringList variants;
            if(!configured.variants.empty()) {
                for(const auto& v:configured.variants)variants<<v.name;
            } else variants=optical ? QStringList{"escargot_off","escargot_on"} : QStringList{"default"};
            for(const auto& variant:variants) {
                if(cancelled()) {
                    stopPlan(completedCases,"Annulation demandée");
                    writeReport("benchmark.partial.json","cancelled");progress("CANCELLED");return 2;
                }
                setCase(completedCases,"running");
                const bool cpu=backend=="cpu_gi";
                const int width=configured.width ? configured.width : cpu ? 320 : full ? 1366 : 960;
                const int height=configured.height ? configured.height : cpu ? 180 : full ? 768 : 540;
                render::RenderRequest request;
                request.backendId=backend.toStdString(); request.scene=render::makeSceneDrawView(scene.runtime);
                request.camera=scene.viewpoints[view].camera; request.lighting=scene.lighting;
                request.output.extent={uint32_t(width),uint32_t(height)};
                if(!configured.variants.empty()) {
                    for(const auto& v:configured.variants)if(v.name==variant){request.options=v.options;break;}
                } else {
                    request.options.escargot=variant=="escargot_on";
                    request.options.msaaSamples=1; request.options.sampleCount=1;
                    request.options.maximumRayBounces=4; request.options.functionProfiling=true;
                }
                for(const auto& p:scene.viewpoints)if(request.shadowFocusPoints.size()<64)request.shadowFocusPoints.push_back(p.camera.target);
                QJsonObject spec{{"backend",backend},{"camera",scene.viewpoints[view].id},{"pose",cameraJson(request.camera)},
                    {"variant",variant},{"width",width},{"height",height},{"scene_sha256",sceneHash},
                    {"software",args.contains("--software")},{"options",benchmarkOptionsJson(request.options)}};
                const QString key=QString::fromLatin1(digest(QJsonDocument(spec).toJson(QJsonDocument::Compact)));
                QJsonObject row=spec; row.insert("key",key);
                std::vector<double> wall,renderTime; QJsonArray raw; QString failure,version;
                ProfileSummary profile; QJsonObject lastDiagnostics;
                QImage imageSample;
                std::vector<double> transformTimes,refitTimes,visibilityTimes,opticalTimes;
                std::chrono::steady_clock::time_point measuredStart;
                progress("CASE "+backend+" "+scene.viewpoints[view].id+" "+variant);
                const QString caseName=backend+" · "+scene.viewpoints[view].id+" · "+variant;
                state(completedCases,int(caseCount),0,"Préparation · "+caseName);
                auto lastUpdate=std::chrono::steady_clock::now();
                for(int i=-warmup;;++i) {
                    if(i==0)measuredStart=std::chrono::steady_clock::now();
                    if(cancelled()) {
                        stopPlan(completedCases,"Annulation pendant le test");
                        writeReport("benchmark.partial.json","cancelled");progress("CANCELLED");return 2;
                    }
                    request.frameId=++frameId;
                    request.options.weatherSeconds=double(i+warmup)/60.;
                    const auto start=std::chrono::steady_clock::now();
                    auto frame=[&] {
                        RenderWatchdog::Guard guard(watchdog,{{"index",completedCases},{"frame",i},
                            {"backend",backend},{"camera",scene.viewpoints[view].id},{"variant",variant}});
                        return worker.renderSync(request,PipelineHandoffs(true));
                    }();
                    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
                    const auto diag=QJsonDocument::fromJson(frame.diagnostics.toUtf8()).object();
                    version=diag.value("version").toString();
                    const auto backendError=benchmarkBackendError(backend,frame.backend,diag);
                    if(!frame.error.isEmpty() || frame.image.isNull() || !backendError.isEmpty()) {
                        // Keep the backend diagnostics even when the first warmup fails.
                        lastDiagnostics=diag;
                        lastDiagnostics.remove("function_profile");
                        if(!frame.error.isEmpty()) failure=frame.error;
                        else if(!backendError.isEmpty())failure=backendError;
                        else failure="Image absente sans erreur backend";
                        lastDiagnostics.insert("failure_stage",i<0 ? "warmup" : "measurement");
                        lastDiagnostics.insert("image_missing",frame.image.isNull());
                        if(i>=0)row.insert("failed_frame",i);
                        event("render_failure",{{"index",completedCases},{"backend",backend},
                            {"camera",scene.viewpoints[view].id},{"variant",variant},
                            {"phase",i<0?"warmup":"measurement"},{"frame",i},
                            {"reason",failure},{"diagnostics",lastDiagnostics}});
                        break;
                    }
                    if(i>=0) {
                        if(i==0)event("measurement_started",{{"index",completedCases},{"backend",backend},
                            {"camera",scene.viewpoints[view].id},{"variant",variant}});
                        if(i==0 && (saveImages || !imageReference.isEmpty()))imageSample=frame.image;
                        const auto update=diag.value("scene_update").toObject();
                        if(update.value("items").toDouble()>0) {
                            transformTimes.push_back(update.value("transforms_ms").toDouble());
                            refitTimes.push_back(update.value("bvh_refit_ms").toDouble());
                            visibilityTimes.push_back(update.value("visibility_ms").toDouble());
                            opticalTimes.push_back(update.value("optical_catalogue_ms").toDouble());
                        }
                        wall.push_back(ms);renderTime.push_back(frame.milliseconds);
                        profile.add(diag.value("function_profile").toObject());
                        profile.addHandoffs(diag.value("pipeline_handoffs").toObject());
                        lastDiagnostics=diag;lastDiagnostics.remove("function_profile");
                        lastDiagnostics.remove("pipeline_handoffs");
                        if(raw.size()<256)raw.append(QJsonObject{{"wall_ms",ms},{"worker_ms",frame.milliseconds}});
                        const double elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-measuredStart).count();
                        const auto now=std::chrono::steady_clock::now();
                        if (std::chrono::duration<double>(now-lastUpdate).count()>=0.5) {
                            const double byTime=secondsPerCase>0 ? elapsed/secondsPerCase : 1.;
                            const double byCount=double(wall.size())/minimumRepeats;
                            const double fraction=std::min(0.99,std::min(byTime,byCount));
                            state(completedCases,int(caseCount),fraction,
                                QString("%1 · %2 images · %3 s").arg(caseName).arg(int(wall.size())).arg(elapsed,0,'f',1));
                            lastUpdate=now;
                        }
                        if(int(wall.size())>=minimumRepeats && elapsed>=secondsPerCase)break;
                    }
                }
                if(!failure.isEmpty())anyFailure=true;
                row.insert("status",failure.isEmpty() ? "ok" : "failed"); row.insert("error",failure);
                row.insert("backend_version",version); row.insert("warmup",warmup); row.insert("repeats",int(wall.size()));
                row.insert("scene_update_stats",QJsonObject{{"transforms",statistics(transformTimes)},
                    {"bvh_refit",statistics(refitTimes)},{"visibility",statistics(visibilityTimes)},
                    {"optical_catalogue",statistics(opticalTimes)}});
                if(failure.isEmpty() && !imageSample.isNull()) {
                    if(saveImages) {
                        QSaveFile imageFile(dir.filePath("images/"+key+".png"));
                        const bool saved=imageFile.open(QIODevice::WriteOnly) &&
                            imageSample.save(&imageFile,"PNG") && imageFile.commit();
                        row.insert("image_saved",saved);
                        if(!saved){anyFailure=true;event("image_error",{{"index",completedCases},{"reason","Écriture PNG impossible"}});}
                    }
                    if(!imageReference.isEmpty()) {
                        const QString path=QDir(imageReference).filePath(key+".png");
                        row.insert("image_comparison",QFile::exists(path)
                            ? compareBenchmarkImages(imageSample,QImage(path))
                            : QJsonObject{{"status","reference_missing"}});
                    }
                }
                row.insert("raw_samples_limited",wall.size()>256);
                row.insert("backend_diagnostics",lastDiagnostics);
                row.insert("function_profile",profile.toJson());
                row.insert("pipeline_handoffs",profile.handoffsJson());
                row.insert("wall",statistics(wall)); row.insert("worker",statistics(renderTime)); row.insert("samples",raw);
                if(failure.isEmpty()) row.insert("comparison",compare(baseline,meta,row));
                results.append(row);
                setCase(completedCases,failure.isEmpty() ? "ok" : "failed",failure);
                ++completedCases;
                state(completedCases,int(caseCount),0,(failure.isEmpty()?"Terminé · ":"Échec · ")+caseName);
                if(!writeReport("benchmark.partial.json","running")) {progress("ERROR Écriture impossible");return 1;}
            }
        }
        if(!writeReport("benchmark.json",anyFailure ? "completed_with_errors" : "complete") || !save(dir.filePath("benchmark.csv"),csvReport(results))) {
            progress("ERROR Export impossible");return 1;
        }
        QFile::remove(dir.filePath("benchmark.partial.json"));
        state(completedCases,int(caseCount),0,anyFailure ? "Campagne terminée avec erreurs" : "Campagne terminée");
        const auto upload=arg(args,"--benchmark-upload-repo");
        if(!upload.isEmpty()) {
            QString error;
            if(!storeBenchmarkOnGitHub(upload,dir.absolutePath(),error)) {
                progress("UPLOAD_ERROR "+error);return 3;
            }
            progress("UPLOADED "+upload);
        }
        event("complete",{{"total",completedCases},{"has_failures",anyFailure}});
        progress(anyFailure ? "DONE_WITH_ERRORS" : "DONE");return anyFailure ? 4 : 0;
    } catch(const std::exception& e) {return fatal(QString::fromUtf8(e.what()));}
    catch(...) {return fatal("Exception inconnue du laboratoire");}
}
}

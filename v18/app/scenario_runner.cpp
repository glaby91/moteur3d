#include "scenario_runner.h"
#include "motion_benchmark_path.h"
#include "render_watchdog.h"
#include "benchmark_backend_check.h"
#include "benchmark_settings.h"
#include "render_worker.h"
#include "scene_collision.h"
#include "scene_physics.h"
#include "viewer_scene.h"
#include "../../v17/weather/solar_cycle.h"
#include <QDir>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <exception>
#include <numeric>
#include <vector>
#include <functional>
#include <map>
#include <memory>

namespace cse::warp::viewer {
namespace {
QString argument(const QStringList& args,const QString& key) {
    const auto i=args.indexOf(key); return i<0 ? QString() : args.value(i+1);
}
bool saveJson(const QString& path,const QJsonObject& value) {
    QSaveFile file(path);
    const auto data=QJsonDocument(value).toJson();
    return file.open(QIODevice::WriteOnly) && file.write(data)==data.size() && file.commit();
}
bool number(const QJsonObject& obj,const QString& key,double lo,double hi,double& value) {
    const auto v=obj.value(key);
    if (!v.isDouble()) return false;
    value=v.toDouble(); return std::isfinite(value) && value>=lo && value<=hi;
}
bool integer(const QJsonObject& obj,const QString& key,int lo,int hi,int& value) {
    double n=0;
    if (!number(obj,key,lo,hi,n) || std::floor(n)!=n) return false;
    value=int(n); return true;
}
bool vector3(const QJsonValue& value,physics::Vec3& v) {
    const auto a=value.toArray();
    if (a.size()!=3) return false;
    for (const auto& x:a) if (!x.isDouble() || !std::isfinite(x.toDouble()) || std::abs(x.toDouble())>1.e7) return false;
    v={float(a[0].toDouble()),float(a[1].toDouble()),float(a[2].toDouble())}; return true;
}
struct Context {
    Scene scene;
    std::unique_ptr<ScenePhysics> physics;
    std::unique_ptr<SceneCollision> collision;
    std::unique_ptr<RenderWatchdog> watchdog;
    std::unique_ptr<RenderWorker> renderer;
    QString directory,cancelFile;
    int index=0;
    std::uint64_t frame=0;
    bool cancelled() const { return !cancelFile.isEmpty() && QFile::exists(cancelFile); }
};
using Handler=std::function<bool(Context&,const QJsonObject&,QJsonObject&,QString&)>;
bool renderStep(Context& c,const QJsonObject& s,QJsonObject& result,QString& error) {
    const QString backend=s.value("backend").toString();
    if (backend!="dx11_raster" && backend!="vulkan" && backend!="lumatrace" &&
        backend!="dx11_compute" && backend!="cpu_gi") { error="Backend inconnu"; return false; }
    const auto camera=s.value("camera").toString();
    const auto it=std::find_if(c.scene.viewpoints.begin(),c.scene.viewpoints.end(),
        [&](const auto& v){return v.id==camera;});
    if (it==c.scene.viewpoints.end()) { error="Caméra inconnue : "+camera; return false; }
    int w,h,count,warmup=0;
    if (!integer(s,"width",16,7680,w) || !integer(s,"height",16,4320,h) ||
        !integer(s,"repeats",1,10000,count) ||
        (s.contains("warmup") && !integer(s,"warmup",0,1000,warmup))) { error="Résolution ou répétitions invalides"; return false; }
    render::RenderRequest request;
    request.backendId=backend.toStdString(); request.scene=render::makeSceneDrawView(c.scene.runtime);
    request.camera=it->camera; request.lighting=c.scene.lighting;
    // Optional offsets keep benchmark views tied to the authored camera.
    for(const auto& item: {std::pair<const char*,bool>{"eye_offset",true},{"target_offset",false}}){
        const QString key=QString::fromLatin1(item.first);
        if(!s.contains(key))continue;
        physics::Vec3 offset;
        if(!vector3(s.value(key),offset)){error="Décalage de caméra invalide";return false;}
        auto& point=item.second?request.camera.position:request.camera.target;
        point.x+=offset.x;point.y+=offset.y;point.z+=offset.z;
    }
    if(s.contains("hour")){
        double hour=0;
        if(!number(s,"hour",0,23.999,hour)){error="Heure invalide";return false;}
        request.lighting.hourOfDay=hour;
        request.lighting.shadowHour=request.lighting.shadowPrefetchHour=hour;
        if(request.lighting.hasSun){
            const auto motion=cse::weather::solarMotion(float(hour));
            request.lighting.sun.direction={motion.east,motion.up,motion.north};
        }
    }
    request.output.extent={std::uint32_t(w),std::uint32_t(h)};
    request.options.escargot=(backend=="dx11_raster" || backend=="vulkan" || backend=="lumatrace");
    request.options.msaaSamples=1; request.options.sampleCount=1; request.options.maximumRayBounces=4;
    request.options.functionProfiling=true;
    if (s.contains("options") && !s.value("options").isObject()) { error="Options invalides"; return false; }
    if (s.contains("save_image") && !s.value("save_image").isBool()) { error="save_image invalide"; return false; }
    if(s.contains("capture_hash") && !s.value("capture_hash").isBool()){error="capture_hash invalide";return false;}
    QString optionError;
    if (!applyBenchmarkOptions(s.value("options").toObject(),request.options,optionError)) {
        error=optionError; return false;
    }
    for (const auto& v:c.scene.viewpoints)
        if (request.shadowFocusPoints.size()<64) request.shadowFocusPoints.push_back(v.camera.target);
    if (!c.renderer) c.renderer=std::make_unique<RenderWorker>(false,c.watchdog->progressHandle());
    QJsonArray samples; QString lastShadowUpdate; std::vector<double> times; times.reserve(size_t(count));
    for (int i=-warmup;i<count;++i) {
        if (c.cancelled()) { error="Annulé"; return false; }
        request.frameId=++c.frame;
        request.options.weatherSeconds=double(request.frameId-1)/60.;
        const auto frame=[&] {
            RenderWatchdog::Guard guard(*c.watchdog,{{"index",c.index},{"frame",i},
                {"backend",backend},{"camera",camera},{"variant",s.value("name").toString("render")}});
            return c.renderer->renderSync(request);
        }();
        const auto diag=QJsonDocument::fromJson(frame.diagnostics.toUtf8()).object();
        lastShadowUpdate=diag.value("shadow_update").toString();
        const auto backendError=benchmarkBackendError(backend,frame.backend,diag);
        if (!frame.error.isEmpty() || frame.image.isNull() || !backendError.isEmpty()) {
            result.insert("backend_diagnostics",diag);
            result.insert("failed_frame",i);
            error=!frame.error.isEmpty() ? frame.error : !backendError.isEmpty() ? backendError : "Image absente";
            return false;
        }
        if (i<0) continue;
        times.push_back(frame.milliseconds);
        if (samples.size()<256){
            const QJsonObject optics{
                {"reported",diag.value("escargot_reported")},
                {"ssr_active",diag.value("ssr_active")},
                {"local_probes_active",diag.value("local_probes_active")},
                {"local_probe_count",diag.value("local_probe_count")},
                {"probe_bake_cpu_ms",diag.value("probe_bake_cpu_ms")},
                {"probe_baked_this_frame",diag.value("probe_baked_this_frame")},
                {"hybrid_optics_active",diag.value("hybrid_optics_active")},
                {"ssao_active",diag.value("ssao_active")},{"hdr_bloom_active",diag.value("hdr_bloom_active")},
                {"ssr_temporal_active",diag.value("ssr_temporal_active")},
                {"optical_pixel_counts_valid",diag.value("optical_pixel_counts_valid")},
                {"optical_eligible_pixels",diag.value("optical_eligible_pixels")},
                {"optical_screen_hits",diag.value("optical_screen_hits")},
                {"optical_probe_pixels",diag.value("optical_probe_pixels")},
                {"optical_history_accepted",diag.value("optical_history_accepted")},
                {"water_projected_candidates",diag.value("water_projected_candidates")},
                {"water_receivers",diag.value("water_receivers")},
                {"surface_gpu_timing_valid",diag.value("surface_gpu_timing_valid")},
                {"surface_gpu_timing_frame",diag.value("surface_gpu_timing_frame")},
                {"surface_gpu_timing_mask",diag.value("surface_gpu_timing_mask")},
                {"reflections_gpu_ms",diag.value("reflections_gpu_ms")},
                {"ssao_gpu_ms",diag.value("ssao_gpu_ms")},{"bloom_gpu_ms",diag.value("bloom_gpu_ms")},
                {"composite_gpu_ms",diag.value("composite_gpu_ms")},
                {"genesis_mode",diag.value("genesis_mode")},
                {"genesis_stage_valid",diag.value("genesis_stage_valid")},
                {"genesis_visibility_ms",diag.value("genesis_visibility_ms")},
                {"genesis_lighting_ms",diag.value("genesis_lighting_ms")},
                {"genesis_status_valid",diag.value("genesis_status_valid")},
                {"genesis_record_overflow",diag.value("genesis_record_overflow")},
                {"genesis_tile_overflow",diag.value("genesis_tile_overflow")},
                {"protection",diag.value("geode_protection")},
                {"scene_facets",diag.value("geode_scene_facets")},
                {"receivers",diag.value("geode_receivers")},
                {"candidates",diag.value("geode_source_candidates")},
                {"selected",diag.value("geode_source_selected")},
                {"not_selected",diag.value("geode_source_not_selected")},
                {"triangle_limit",diag.value("optical_triangle_limit")},
                {"submitted",diag.value("optical_submitted_triangles")},
                {"gpu_valid",diag.value("gpu_timing_valid")},
                {"gpu_ms",diag.value("gpu_total_ms")}};
            samples.append(QJsonObject{{"worker_ms",frame.milliseconds},{"shadow_update",lastShadowUpdate},
                {"profile",diag.value("function_profile")},{"scene_update",diag.value("scene_update")},
                {"pipeline_handoffs",diag.value("pipeline_handoffs")},{"optics",optics}});
        }
        if(i==count-1 && s.value("capture_hash").toBool()){
            const QImage image=frame.image.convertToFormat(QImage::Format_ARGB32);
            const QByteArray bytes=QByteArray::fromRawData(reinterpret_cast<const char*>(image.constBits()),image.sizeInBytes());
            result.insert("image_sha256",QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()));
        }
        if (i==count-1 && s.value("save_image").toBool()) {
            const QString name=QString("render-%1.png").arg(c.index,4,10,QChar('0'));
            if (!frame.image.save(QDir(c.directory).filePath(name))) { error="Écriture image impossible"; return false; }
            result.insert("image",name);
        }
    }
    std::sort(times.begin(),times.end());
    const auto percentile=[&](double p) {
        const double x=p*double(times.size()-1);
        const size_t a=size_t(x), b=std::min(a+1,times.size()-1);
        return times[a]+(times[b]-times[a])*(x-double(a));
    };
    result.insert("shadow_update",lastShadowUpdate);
    result.insert("samples",samples); result.insert("samples_truncated",count>256);
    result.insert("count",count); result.insert("warmup",warmup);
    result.insert("mean_worker_ms",std::accumulate(times.begin(),times.end(),0.)/times.size());
    result.insert("p50_worker_ms",percentile(.5)); result.insert("p95_worker_ms",percentile(.95));
    return true;
}
struct Distribution {
    std::vector<double> values;
    void add(double v) { if(std::isfinite(v) && v>=0.) values.push_back(v); }
    QJsonObject json() const {
        if(values.empty()) return {{"count",0}};
        auto sorted=values;
        std::sort(sorted.begin(),sorted.end());
        auto pct=[&](double p) {
            const double x=p*double(sorted.size()-1);
            const size_t a=size_t(x), b=std::min(a+1,sorted.size()-1);
            return sorted[a]+(sorted[b]-sorted[a])*(x-double(a));
        };
        return {{"count",double(sorted.size())},{"mean",std::accumulate(sorted.begin(),sorted.end(),0.)/sorted.size()},
            {"p50",pct(.5)},{"p90",pct(.9)},{"p95",pct(.95)},{"p99",pct(.99)},{"max",sorted.back()}};
    }
};
QJsonArray vecJson(scene::Vec3 p) { return {p.x,p.y,p.z}; }
QJsonObject cameraJson(const render::CameraView& v) {
    return {{"position",vecJson(v.position)},{"target",vecJson(v.target)},{"up",vecJson(v.up)},
        {"fov",v.fieldOfViewDegrees},{"near",v.nearPlane},{"far",v.farPlane},
        {"fov_axis",v.fieldOfViewAxis==render::FieldOfViewAxis::Horizontal?"horizontal":"vertical"}};
}
bool motionBenchmark(Context& c,const QJsonObject& s,QJsonObject& result,QString& error) {
    const QString backend=s.value("backend").toString();
    if(backend!="dx11_raster" && backend!="vulkan" && backend!="lumatrace" &&
       backend!="dx11_compute" && backend!="cpu_gi") { error="Backend inconnu";return false; }
    const auto from=s.value("camera_from").toString(), to=s.value("camera_to").toString();
    auto findCamera=[&](const QString& id) {
        return std::find_if(c.scene.viewpoints.begin(),c.scene.viewpoints.end(),
            [&](const auto& v){return v.id==id;});
    };
    const auto a=findCamera(from), b=findCamera(to);
    if(a==c.scene.viewpoints.end() || b==c.scene.viewpoints.end() || a==b) {
        error="Caméras de déplacement invalides";return false;
    }
    int w,h; double duration=0, interval=15;
    if(!integer(s,"width",16,7680,w) || !integer(s,"height",16,4320,h) ||
       !number(s,"duration_seconds",1,3600,duration) || !s.value("physics_enabled").isBool() ||
       (s.contains("snapshot_interval_seconds") && !number(s,"snapshot_interval_seconds",1,3600,interval)) ||
       (s.contains("save_snapshots") && !s.value("save_snapshots").isBool()) ||
       (s.contains("save_frames") && !s.value("save_frames").isBool()) ||
       !s.value("options").isObject()) { error="Paramètres du déplacement invalides";return false; }
    const auto cameraA=motion::horizontal(a->camera,double(w)/h);
    const auto cameraB=motion::horizontal(b->camera,double(w)/h);
    if(!motion::valid(cameraA,cameraB)) { error="Orientation de caméra invalide";return false; }
    const bool physics=s.value("physics_enabled").toBool(), snapshots=s.value("save_snapshots").toBool(true);
    const bool saveFrames=s.value("save_frames").toBool();
    render::RenderRequest request;
    request.backendId=backend.toStdString();
    request.output.extent={std::uint32_t(w),std::uint32_t(h)};
    request.options.maximumRayBounces=4;
    request.options.functionProfiling=true;
    QString optionError;
    if(!applyBenchmarkOptions(s.value("options").toObject(),request.options,optionError)) {
        error=optionError;return false;
    }
    request.options.functionProfiling=true;
    request.lighting=c.scene.lighting;
    const auto sun=cse::weather::solarMotion(14.f);
    request.lighting.hourOfDay=request.lighting.shadowHour=request.lighting.shadowPrefetchHour=14.;
    if(request.lighting.hasSun) request.lighting.sun.direction={sun.east,sun.up,sun.north};
    for(const auto& v:c.scene.viewpoints)
        if(request.shadowFocusPoints.size()<64) request.shadowFocusPoints.push_back(v.camera.target);
    c.physics->setEnabled(physics);
    const auto initial=c.physics->state();
    int sliders=0;
    for(const auto& v:initial) if(v.toObject().value("type").toString()=="prismatic") ++sliders;
    result.insert("initial_physics_state",initial);
    result.insert("physics_enabled",physics); result.insert("prismatic_targets",sliders);
    result.insert("options",benchmarkOptionsJson(request.options));
    result.insert("camera_from",from);result.insert("camera_to",to);
    result.insert("duration_seconds",duration);result.insert("backend",backend);
    result.insert("width",w);result.insert("height",h);
    if(!c.renderer) c.renderer=std::make_unique<RenderWorker>(false,c.watchdog->progressHandle());
    request.scene=render::makeSceneDrawView(c.scene.runtime);
    request.camera=cameraA; request.frameId=++c.frame;
    auto renderOne=[&](int index,const QString& variant) {
        RenderWatchdog::Guard guard(*c.watchdog,{{"index",c.index},{"frame",index},
            {"backend",backend},{"camera",from+" -> "+to},{"variant",variant}});
        return c.renderer->renderSync(request);
    };
    auto warm=renderOne(-1,"warmup");
    auto warmDiag=QJsonDocument::fromJson(warm.diagnostics.toUtf8()).object();
    const auto warmError=benchmarkBackendError(backend,warm.backend,warmDiag);
    result.insert("warmup_worker_ms",warm.milliseconds);
    if(!warm.error.isEmpty() || warm.image.isNull() || !warmError.isEmpty()) {
        result.insert("backend_diagnostics",warmDiag);
        error=!warm.error.isEmpty()?warm.error:!warmError.isEmpty()?warmError:"Image absente";return false;
    }
    warm={};
    const QString stem=QString("motion-%1").arg(c.index,4,10,QChar('0'));
    const QString rawName=stem+"-frames.jsonl";
    QFile raw(QDir(c.directory).filePath(rawName));
    if(!raw.open(QIODevice::WriteOnly|QIODevice::NewOnly)) { error="Création du journal impossible";return false; }
    result.insert("frames_file",rawName);
    Distribution worker,renderWall,physicsTime,intervals,gpu,logging;
    struct Stage { double sum=0,max=0; int frames=0; };
    std::map<QString,Stage> stages;
    std::uint64_t lastTick=0,dropped=0;
    QJsonArray previousState=initial;
    int lastHalf=-1,frames=0,changedFrames=0;
    double lastStart=-1.,nextSnapshot=0.,nextProgress=0.,maxPhase=0.;
    QElapsedTimer clock; clock.start();
    while(frames==0 || double(clock.nsecsElapsed())/1.e9<duration) {
        if(c.cancelled()) { error="Annulé";return false; }
        const double seconds=double(clock.nsecsElapsed())/1.e9;
        const double phase=motion::phase(seconds,duration);
        maxPhase=std::max(maxPhase,phase);
        if(lastStart>=0) intervals.add((seconds-lastStart)*1000.);
        lastStart=seconds;
        QElapsedTimer physTimer;physTimer.start();
        std::uint64_t stepped=0;
        if(physics) {
            const auto batch=motion::ticks(lastTick,motion::tickAt(seconds));
            dropped+=batch.dropped;
            for(auto tick=batch.first;tick<batch.end;++tick) {
                const int half=std::min(1,int((double(tick)/60.)/(duration*.5)));
                if(half!=lastHalf) {
                    for(int j=0;j<sliders;++j) c.physics->setTarget(j,half==0?1.f:0.f);
                    lastHalf=half;
                }
                c.physics->step(1.f/60.f);++stepped;
            }
            lastTick=batch.end;
            std::string detail;
            if(!c.scene.runtime->applyPendingTransforms(detail)) { error=QString::fromStdString(detail);return false; }
        }
        const double physMs=double(physTimer.nsecsElapsed())/1.e6;
        request.camera=motion::cameraAt(cameraA,cameraB,phase);
        request.scene=render::makeSceneDrawView(c.scene.runtime);
        request.frameId=++c.frame;request.options.weatherSeconds=seconds;
        QElapsedTimer renderTimer;renderTimer.start();
        const auto frame=renderOne(frames,"motion");
        const double renderMs=double(renderTimer.nsecsElapsed())/1.e6;
        const auto diag=QJsonDocument::fromJson(frame.diagnostics.toUtf8()).object();
        const auto backendError=benchmarkBackendError(backend,frame.backend,diag);
        if(!frame.error.isEmpty() || frame.image.isNull() || !backendError.isEmpty()) {
            result.insert("failed_frame",frames);result.insert("backend_diagnostics",diag);
            error=!frame.error.isEmpty()?frame.error:!backendError.isEmpty()?backendError:"Image absente";
            return false;
        }
        worker.add(frame.milliseconds);renderWall.add(renderMs);physicsTime.add(physMs);
        if(diag.value("gpu_timing_valid").toBool() && diag.value("gpu_total_ms").isDouble())
            gpu.add(diag.value("gpu_total_ms").toDouble());
        const auto profile=diag.value("function_profile").toObject();
        for(const auto& row:profile.value("main").toArray()) {
            const auto obj=row.toObject();const auto name=obj.value("name").toString();
            if(name.isEmpty() || !obj.value("exclusive_ms").isDouble())continue;
            const double ms=obj.value("exclusive_ms").toDouble();
            auto& stage=stages[name];stage.sum+=ms;stage.max=std::max(stage.max,ms);++stage.frames;
        }
        QString imageName;
        const bool snapshot=snapshots && seconds>=nextSnapshot;
        if(saveFrames || snapshot) {
            imageName=QString("%1-frame-%2.png").arg(stem).arg(frames,7,10,QChar('0'));
            if(!frame.image.save(QDir(c.directory).filePath(imageName))) { error="Écriture PNG impossible";return false; }
            if(snapshot) nextSnapshot=(std::floor(seconds/interval)+1.)*interval;
        }
        QElapsedTimer logTimer;logTimer.start();
        QJsonObject line{{"frame",frames},{"elapsed_seconds",seconds},{"phase",phase},
            {"camera",cameraJson(request.camera)},{"physics_enabled",physics},{"physics_steps",double(stepped)},
            {"physics_ms",physMs},{"worker_ms",frame.milliseconds},{"render_wall_ms",renderMs},
            {"diagnostics",diag}};
        if(frames>0) line.insert("previous_frame_interval_ms",intervals.values.back());
        const auto state=c.physics->state();
        if(state!=previousState) { ++changedFrames;previousState=state; }
        line.insert("physics_state",state);
        if(!imageName.isEmpty()) line.insert("image",imageName);
        const QByteArray data=QJsonDocument(line).toJson(QJsonDocument::Compact)+'\n';
        if(raw.write(data)!=data.size() || !raw.flush()) { error="Écriture du journal impossible";return false; }
        logging.add(double(logTimer.nsecsElapsed())/1.e6);
        ++frames;
        if(seconds>=nextProgress) {
            saveJson(QDir(c.directory).filePath("motion.progress.json"),
                {{"frame",frames},{"elapsed_seconds",seconds},{"duration_seconds",duration},{"phase",phase}});
            nextProgress=seconds+1.;
        }
    }
    QJsonArray rows;
    for(const auto& item:stages) rows.append(QJsonObject{{"name",item.first},{"active_frames",item.second.frames},
        {"mean_exclusive_ms_per_frame",item.second.sum/frames},{"max_exclusive_ms",item.second.max}});
    const double elapsed=double(clock.nsecsElapsed())/1.e9;
    result.insert("frames",frames);result.insert("elapsed_seconds",elapsed);
    result.insert("fps",elapsed>0?frames/elapsed:0.);
    result.insert("worker_ms",worker.json());result.insert("render_wall_ms",renderWall.json());
    result.insert("physics_ms",physicsTime.json());result.insert("frame_interval_ms",intervals.json());
    result.insert("gpu_reported_ms",gpu.json());result.insert("logging_ms",logging.json());
    result.insert("cpu_functions",rows);result.insert("dropped_physics_ticks",double(dropped));
    result.insert("max_phase",maxPhase);result.insert("physics_state_changed_frames",changedFrames);
    result.insert("final_physics_state",c.physics->state());
    return true;
}

bool buildBvh(Context& c,const QJsonObject&,QJsonObject& result,QString& error) {
    c.collision=std::make_unique<SceneCollision>(c.scene.runtime);
    std::string detail;
    if (!c.collision->synchronize(detail)) { error=QString::fromStdString(detail); return false; }
    result.insert("scope","collision_mesh_and_instance_bvh"); return true;
}
bool raycast(Context& c,const QJsonObject& s,QJsonObject& result,QString& error) {
    physics::Vec3 origin,direction;
    double distance; int count;
    if (!c.collision || !vector3(s.value("origin"),origin) || !vector3(s.value("direction"),direction) ||
        !number(s,"max_distance",.0001,1.e7,distance) || !integer(s,"repeats",1,10000000,count)) {
        error="BVH absent ou paramètres de rayon invalides"; return false;
    }
    const float length=std::sqrt(direction.x*direction.x+direction.y*direction.y+direction.z*direction.z);
    if (!(length>0)) { error="Direction nulle"; return false; }
    direction=direction*(1.f/length);
    // Refit moved instances before querying, and exclude refit from query timing.
    QElapsedTimer syncTimer; syncTimer.start();
    std::string detail;
    if (!c.collision->synchronize(detail)) { error=QString::fromStdString(detail); return false; }
    result.insert("sync_ms",double(syncTimer.nsecsElapsed())/1.e6);
    int hits=0; QElapsedTimer timer; timer.start();
    for (int i=0;i<count;++i) {
        if ((i%4096)==0 && c.cancelled()) { error="Annulé"; return false; }
        if (c.collision->world().raycast(origin,direction,float(distance)).hit) ++hits;
    }
    const double ms=double(timer.nsecsElapsed())/1.e6;
    result.insert("hits",hits); result.insert("queries",count);
    result.insert("query_ms",ms); result.insert("mean_query_us",ms*1000./count); return true;
}
bool physicsStep(Context& c,const QJsonObject& s,QJsonObject& result,QString& error) {
    double dt; int count;
    if (!integer(s,"steps",1,100000,count) || !number(s,"dt",.000001,.05,dt)) {
        error="Pas physique invalide"; return false;
    }
    QElapsedTimer stepTimer; stepTimer.start();
    for (int i=0;i<count;++i) {
        if (c.cancelled()) { error="Annulé"; return false; }
        c.physics->step(float(dt));
    }
    result.insert("simulation_ms",double(stepTimer.nsecsElapsed())/1.e6);
    std::string detail;
    QElapsedTimer transformTimer; transformTimer.start();
    if (!c.scene.runtime->applyPendingTransforms(detail)) { error=QString::fromStdString(detail); return false; }
    result.insert("transforms_ms",double(transformTimer.nsecsElapsed())/1.e6);
    result.insert("simulated_seconds",count*dt); result.insert("state",c.physics->state()); return true;
}
bool assertPhysics(Context& c,const QJsonObject& s,QJsonObject& result,QString& error) {
    const auto state=c.physics->state();
    int index; double expected,tolerance;
    if (!integer(s,"joint",0,state.size()-1,index) || !number(s,"offset_m",-1.e7,1.e7,expected) ||
        !number(s,"tolerance_m",0,1.e7,tolerance)) { error="Assertion physique invalide"; return false; }
    const double actual=state[index].toObject().value("offset_m").toDouble();
    result.insert("actual_m",actual); result.insert("expected_m",expected);
    if (std::abs(actual-expected)>tolerance) { error="Position hors tolérance"; return false; }
    return true;
}
bool configurePhysics(Context& c,const QJsonObject& s,QJsonObject& result,QString& error) {
    int index; double speed,force,resistance;
    if (!integer(s,"joint",0,c.physics->state().size()-1,index) ||
        !number(s,"speed_m_s",.000001,10000,speed) || !number(s,"force_n",0,1.e9,force) ||
        !number(s,"resistance_n",0,1.e9,resistance) ||
        !c.physics->configure(index,float(speed),float(force),float(resistance))) {
        error="Paramètres du moteur physique invalides"; return false;
    }
    result.insert("state",c.physics->state()); return true;
}
bool target(Context& c,const QJsonObject& s,QJsonObject& result,QString& error) {
    int index; double fraction;
    if (!integer(s,"joint",0,c.physics->state().size()-1,index) || !number(s,"fraction",0,1,fraction)) {
        error="Articulation ou cible invalide"; return false;
    }
    c.physics->setTarget(index,float(fraction)); result.insert("state",c.physics->state()); return true;
}
}
int runScenario(const QStringList& args) {
    const QString path=argument(args,"--scenario-file"), scenePath=argument(args,"--scene");
    const QString dir=argument(args,"--scenario-dir"), cancel=argument(args,"--scenario-cancel-file");
    auto startupError=[&](const QString& reason) {
        if(!dir.isEmpty() && QDir().mkpath(dir))
            saveJson(QDir(dir).filePath("scenario.report.json"),
                {{"schema",1},{"status","input_error"},{"error",reason}});
        return 1;
    };
    if(path.isEmpty() || scenePath.isEmpty() || dir.isEmpty())return startupError("Arguments du scénario incomplets");
    if(!QDir().mkpath(dir))return 1;
    QFile input(path);
    if(!input.open(QIODevice::ReadOnly))return startupError("Lecture du scénario impossible");
    if(input.size()>4*1024*1024)return startupError("Scénario trop volumineux");
    const auto doc=QJsonDocument::fromJson(input.readAll());
    const auto root=doc.object(); const auto steps=root.value("steps").toArray();
    if(root.value("schema").toInt()!=1 || steps.isEmpty() || steps.size()>10000)
        return startupError("JSON ou schéma du scénario invalide");
    const std::map<QString,Handler> handlers={
        {"render",renderStep},{"motion.benchmark",motionBenchmark},{"bvh.build",buildBvh},{"bvh.raycast",raycast},
        {"physics.target",target},{"physics.step",physicsStep},{"physics.configure",configurePhysics},
        {"physics.assert",assertPhysics},
        {"physics.state",[](Context& c,const QJsonObject&,QJsonObject& r,QString&){
            r.insert("state",c.physics->state()); return true;
        }}
    };
    QJsonArray planned;
    for(int i=0;i<steps.size();++i) {
        const auto step=steps.at(i).toObject();
        planned.append(QJsonObject{{"index",i},{"op",step.value("op")},
            {"name",step.value("name").toString(step.value("op").toString())}});
    }
    if(!saveJson(QDir(dir).filePath("scenario.plan.json"),{{"schema",1},{"steps",planned}}))
        return startupError("Écriture du plan impossible");
    QJsonArray results;
    int nextStep=0,activeStep=-1;
    auto report=[&](const QString& status) {
        QJsonArray remaining;
        const bool terminal=status!="running";
        for(int i=nextStep;terminal && i<steps.size();++i) {
            const auto step=steps.at(i).toObject();
            QJsonObject entry{{"index",i},{"op",step.value("op")},
                {"name",step.value("name").toString(step.value("op").toString())},
                {"status",terminal?"not_run":"pending"}};
            if(terminal)entry.insert("reason","Scénario interrompu · "+status);
            remaining.append(entry);
        }
        QJsonObject report{{"schema",1},{"status",status},{"total_steps",int(steps.size())},
                           {"results",results},{"remaining",remaining}};
        if(activeStep>=0 && activeStep<steps.size()) {
            const auto step=steps.at(activeStep).toObject();
            report.insert("active_step",QJsonObject{{"index",activeStep},{"op",step.value("op")},
                {"name",step.value("name").toString(step.value("op").toString())}});
        }
        return saveJson(QDir(dir).filePath("scenario.report.json"),report);
    };
    try {
        bool timeoutOk=true;
        const auto timeoutArg=argument(args,"--scenario-frame-timeout-seconds");
        const int timeout=timeoutArg.isEmpty() ? 300 : timeoutArg.toInt(&timeoutOk);
        if(!timeoutOk || timeout<0 || timeout>86400)return startupError("Délai de rendu invalide");
        Context c; c.directory=dir; c.cancelFile=cancel;
        c.watchdog=std::make_unique<RenderWatchdog>(dir,"scenario",timeout);
        c.scene=load(scenePath);
        if (!c.scene.runtime) { report("scene_error"); return 1; }
        c.physics=std::make_unique<ScenePhysics>(c.scene.runtime);
        if(!report("running"))return 1;
        for (const auto& value:steps) {
            if (c.cancelled()) { report("cancelled"); return 2; }
            activeStep=nextStep;
            if(!report("running"))return 1;
            const auto s=value.toObject(); const auto op=s.value("op").toString();
            const auto handler=handlers.find(op);
            QJsonObject result{{"index",nextStep},{"op",op},{"name",s.value("name").toString(op)}};
            QString error; QElapsedTimer timer; timer.start();
            const bool ok=handler!=handlers.end() && handler->second(c,s,result,error);
            result.insert("elapsed_ms",double(timer.nsecsElapsed())/1.e6);
            result.insert("status",ok ? "ok" : "failed");
            if (!ok) result.insert("error",error.isEmpty() ? "Opération inconnue" : error);
            results.append(result);
            ++nextStep;activeStep=-1;
            if (!ok) {report("failed");return c.cancelled() ? 2 : 1;}
            ++c.index;
        }
        return report("completed") ? 0 : 1;
    } catch (const std::exception& e) {
        QJsonObject failure{{"status","failed"},{"error",QString::fromUtf8(e.what())}};
        if(activeStep>=0) {
            const auto step=steps.at(activeStep).toObject();
            failure.insert("index",activeStep);failure.insert("op",step.value("op"));
            failure.insert("name",step.value("name").toString(step.value("op").toString()));
            ++nextStep;activeStep=-1;
        }
        results.append(failure);report("failed");return 1;
    } catch (...) { report("failed"); return 1; }
}
}


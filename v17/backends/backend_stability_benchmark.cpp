// Windows benchmark of the actual production request dispatcher and native modules.
#include "../moteur3d_v17_render.h"
#include "../telemetry/frame_snapshot.h"
#include "../telemetry/z_telemetry.h"
#include "../radio_audio.h"
#include <QGuiApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSysInfo>
#include <QThread>
#include <QDebug>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <windows.h>
#include <psapi.h>

using namespace cse::v17render;
namespace {
void option(const char* key,const char* value){_putenv_s(key,value);SetEnvironmentVariableA(key,value);}
bool append(QFile& f,QJsonObject row){auto b=QJsonDocument(row).toJson(QJsonDocument::Compact);b+='\n';return f.write(b)==b.size()&&f.flush();}
QJsonObject memory(){
    PROCESS_MEMORY_COUNTERS_EX p{};p.cb=sizeof(p);
    QJsonObject d;
    if(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&p),sizeof(p))){
        d.insert("working_set_bytes",double(p.WorkingSetSize));
        d.insert("peak_working_set_bytes",double(p.PeakWorkingSetSize));
        d.insert("private_bytes",double(p.PrivateUsage));
    }
    MEMORYSTATUSEX m{};m.dwLength=sizeof(m);
    if(GlobalMemoryStatusEx(&m))d.insert("ram_percent",int(m.dwMemoryLoad));
    return d;
}
struct Guard{
    HWND window=nullptr;
    ~Guard(){m3d::releaseVulkanDirectForCurrentThread();m3d::releaseVulkanPreviewForCurrentThread();
        m3d::releaseDirectX11ResourcesForCurrentThread();m3d::releaseCompute11SceneResources();if(window)DestroyWindow(window);}
};
struct Audio{
    cse::RadioAudio radio;
    bool started=false;
    bool start(const QDir& dir){
        QFile f(dir.filePath("speaker_layout.json"));
        if(!f.open(QIODevice::ReadOnly))return false;
        const auto speakers=QJsonDocument::fromJson(f.readAll()).object().value("loudspeakers").toArray();
        if(speakers.size()!=4)return false;
        std::array<cse::RadioSpeaker,4> layout{};
        for(int i=0;i<4;i++){const auto obj=speakers[i].toObject();const auto p=obj.value("position").toArray(),d=obj.value("front").toArray();
            if(p.size()!=3||d.size()!=3)return false;
            for(int j=0;j<3;j++){layout[i].position[j]=float(p[j].toDouble());layout[i].front[j]=float(d[j].toDouble());}}
        radio.setVolume(.65f);started=radio.start(dir.filePath("pripyat_radio.wav").toStdWString(),layout);
        return started&&radio.playing();
    }
    void update(const m3d::v16::CameraPreset& p){if(started){const float e[]={p.eye.x,p.eye.y,p.eye.z},t[]={p.target.x,p.target.y,p.target.z};radio.update(e,t);}}
};
struct Profile{QString name;int backend;bool lt2=false,esc=false,reflect=false,stress=false,peripheral=false,vulkanLt2=false;};
void apply(const Profile& p){
    auto q=m3d::rasterQualityProfile(p.stress?m3d::RasterQualityProfile::Ultra:m3d::RasterQualityProfile::High);
    q.msaaSamples=p.stress?8:1;q.anisotropy=p.stress?16:8;q.dynamicLod=!p.stress;q.frustumCulling=true;
    std::wstring error;if(!m3d::setRasterQualitySettings(q,error))throw std::runtime_error("raster quality rejected");
    m3d::setLumaTrace2Enabled(p.lt2);m3d::setRasterHybridLightingEnabled(true);
    m3d::setRasterFilmicTonemapEnabled(p.stress);m3d::setRasterColorEnergyBalanceEnabled(true);
    m3d::setRasterCloudsEnabled(p.stress);m3d::setRasterPeripheralMultiresOverride(p.peripheral?1:0);
    option("M3D_V17_ZREFLECT",p.reflect?"1":"0");
    option("M3D_V17_ZATMOSPHERE",p.stress?"1":"0");
    option("M3D_V17_LUMATRACE2_V15",p.lt2&&!p.vulkanLt2?"1":"0");
    option("M3D_V17_LUMATRACE2_VULKAN",p.vulkanLt2?"1":"0");
}
}
int main(int argc,char** argv){
    QGuiApplication app(argc,argv);
    if(argc!=4)return 2;
    QCoreApplication::setOrganizationName("CSE WARP CI");
    QCoreApplication::setApplicationName("Native modular benchmark");
    QDir out(QString::fromLocal8Bit(argv[2]));
    if(!QDir().mkpath(out.absolutePath()))return 3;
    QFile rows(out.filePath("frames.jsonl"));
    if(!rows.open(QIODevice::WriteOnly|QIODevice::Truncate))return 3;
    QFile sceneMetadata(QString::fromLocal8Bit(argv[1]));
    if(!sceneMetadata.open(QIODevice::ReadOnly))return 4;
    const QString sceneRevision=QJsonDocument::fromJson(sceneMetadata.readAll()).object().value("revision").toString();
    if(sceneRevision.isEmpty())return 4;
    auto& telemetry=cse::telemetry::session();
    if(!telemetry.start({{"benchmark","modular-stability-003"},{"scene",sceneRevision}}))return 4;
    struct TelemetryGuard{cse::telemetry::Session& s;~TelemetryGuard(){s.stop();}} tg{telemetry};
    append(rows,{{"type","start"},{"scene",sceneRevision},{"commit",QString::fromUtf8(qgetenv("GITHUB_SHA"))},{"telemetry_root",cse::telemetry::root()},{"os",QSysInfo::prettyProductName()}});
    option("M3D_V17_LT_STARTUP_PROFILE","1");
    option("M3D_V17_STATIC_GEOMETRY_PREP","1");option("CSE_WARP_DX_BENCH_PRESENT_INTERVAL","0");
    option("CSE_WARP_VK_BENCH_PRESENT_MODE","FIFO");option("M3D_V17_LUMATRACE2_AREA_POLICY","1");
    option("M3D_V17_LUMATRACE2_BUDGET","512");option("CSE_WARP_ESCARGOT_RESIDENT_007","1");
    option("CSE_WARP_ESCARGOT_ADAPTIVE_008","1");option("CSE_WARP_ESCARGOT_PROFILE","1");
    QElapsedTimer clock;clock.start();
    auto loaded=m3d::v16::loadScene(QString::fromLocal8Bit(argv[1]));if(!loaded){append(rows,{{"type","error"},{"stage","scene_load"},{"error",loaded.error}});return 5;}
    const double loadMs=clock.nsecsElapsed()/1e6;
    append(rows,{{"type","scene_loaded"},{"load_ms",loadMs},{"memory",memory()}});
    auto built=m3d::v16::buildRuntime(loaded.scene,2048);if(!built){append(rows,{{"type","error"},{"stage","runtime"},{"error",built.error}});return 6;}
    Request r;r.scene=std::make_shared<m3d::v16::Runtime>(std::move(built.runtime));r.sceneDatabase=std::make_shared<const m3d::v16::SceneDatabase>(std::move(loaded.scene));
    r.shadowCache=std::make_shared<CpuShadowCache>();r.serial=std::make_shared<std::atomic<uint64_t>>(0);
    const double sceneMs=clock.nsecsElapsed()/1e6;
    const bool quick=qEnvironmentVariableIntValue("CSE_WARP_BENCH_QUICK")==1;
    clock.restart();const bool escReady=!quick&&prepareEscargotScene(*r.scene);
    append(rows,{{"type","scene_ready"},{"scene_prepare_ms",sceneMs},{"scene_load_ms",loadMs},{"runtime_build_and_ownership_ms",sceneMs-loadMs},{"escargot_prepare_ms",clock.nsecsElapsed()/1e6},{"escargot_ready",escReady},{"escargot_skipped",quick},{"memory",memory()}});
    const QStringList ids=quick?QStringList{"v7_pool_fresco"}:QStringList{"v7_pool_fresco","v4_place","v7_curtain_wall_detail"};
    std::vector<m3d::v16::CameraPreset> poses;
    for(const auto& id:ids){const auto& cams=r.scene->cameras;auto it=std::find_if(cams.begin(),cams.end(),[&](const auto& c){return c.id==id;});
        if(it==cams.end()){append(rows,{{"type","error"},{"stage","camera"},{"camera",id}});return 7;}poses.push_back(*it);}
    Guard guard;guard.window=CreateWindowExW(0,L"STATIC",L"CSE WARP modular benchmark",WS_OVERLAPPEDWINDOW|WS_VISIBLE,0,0,656,400,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!guard.window)return 8;
    r.nativeHandle=reinterpret_cast<quintptr>(guard.window);
    Audio audio;bool audioAvailable=false;unsigned errors=0,frames=0;
    QString lastConfiguration;
    float lastHour=-1.f;
    bool previousFrameOk=false;
    auto draw=[&](const Profile& p,const m3d::v16::CameraPreset& pose,float hour,int index,bool capture,bool forcePreview=false){
        const QString configuration=p.name+QString::number(forcePreview)+QString::number(audio.radio.playing());
        const bool transition=configuration!=lastConfiguration;
        const bool lightingTransition=hour!=lastHour;
        lastConfiguration=configuration;lastHour=hour;
        r.backend=p.backend;r.backendKey=std::string(backendKey(p.backend));r.escargot=p.esc;
        r.width=isRaster(p.backend)?640:160;r.height=isRaster(p.backend)?360:90;
        r.sampleCount=1;r.maxBounces=p.backend==2?2:4;r.progressive=false;r.denoise=p.backend==2||p.backend==3;r.edgeAA=p.backend==0;
        r.renderHour=hour;r.shadowHour=hour;r.cameraPose=pose;r.directPresent=isRaster(p.backend)&&!forcePreview;
        ++r.generation;r.serial->store(r.generation);
        QCoreApplication::processEvents();audio.update(pose);
        auto result=execute(r);
        cse::telemetry::SnapshotContext ctx;ctx.sceneValid=true;ctx.textureResolution=2048;ctx.triangles=r.scene->renderScene.obj.size();ctx.materials=r.scene->renderScene.mat.size();ctx.lights=r.scene->renderScene.lights.size();
        auto q=m3d::rasterQualitySettings();ctx.msaa=int(q.msaaSamples);ctx.anisotropy=int(q.anisotropy);
        auto row=cse::telemetry::frameSnapshot(result,sceneRevision,ctx);
        const bool opticsOk=!p.esc||result.escargotTelemetry.available;
        const bool ltOk=p.vulkanLt2?result.telemetryStats.vulkanLt2Enabled:
            (p.backend!=6||result.telemetryStats.lumaTrace2Enabled==p.lt2);
        const bool ok=opticsOk&&ltOk&&result.error.isEmpty()&&(!isGpu(p.backend)||result.gpu)&&
          (r.directPresent?(result.directPresented&&!result.nativeFallback&&result.telemetryStats.readbackBufferCount==0):
            (!result.image.isNull()&&result.image.width()==r.width&&result.image.height()==r.height));
        row.insert("type","frame");row.insert("profile",p.name);row.insert("camera",pose.id);row.insert("frame",index);
        row.insert("measurement_phase",transition||!previousFrameOk?"configuration_transition":lightingTransition?"lighting_transition":index==0?"pose_first":"pose_repeat");
        previousFrameOk=ok;
        row.insert("render_hour",double(hour));
        row.insert("preview",forcePreview);row.insert("audio_active",audio.radio.playing());row.insert("ok",ok);
        row.insert("lt_mode_matches",ltOk);row.insert("lt2_vulkan_active",result.telemetryStats.vulkanLt2Enabled);row.insert("escargot_active",result.escargotTelemetry.available);
        row.insert("error",result.error);row.insert("native_failure",result.nativeFailure);row.insert("renderer",result.renderer);
        row.insert("memory",memory());row.insert("lt2_requested",p.lt2);row.insert("escargot_requested",p.esc);row.insert("reflect_requested",p.reflect);
        if(capture&&ok&&!result.image.isNull()){
            const auto file=QString("%1_%2_%3.png").arg(p.name,pose.id,QString::number(hour));
            if(result.image.save(out.filePath(file)))row.insert("capture",file);else {row.insert("capture_failed",true);++errors;}}
        if(!append(rows,row))throw std::runtime_error("frame log write failed");
        telemetry.record(result.milliseconds,result.telemetryWallMs,result.telemetryStats.gpuTimingValid,result.telemetryStats.gpuTotalMs,p.backend,sceneRevision,[&]{return row;});
        if(ok)telemetry.presented();telemetry.tick();
        if(!ok){++errors;qWarning().noquote()<<"FAIL"<<p.name<<pose.id<<hour<<result.error<<result.nativeFailure;}else ++frames;
        return ok;
    };
    const std::vector<Profile> base{{"DX11",4},{"Vulkan",5},{"LT2_DX11",6,true},
                                    {"LT2_Vulkan",5,true,false,false,false,false,true}};
    if(quick){
        for(const auto& p:base){
            apply(p);bool healthy=true;int index=0;
            for(float hour:{14.75f,22.f}){
                if(!healthy)break;
                if(!draw(p,poses[0],hour,index++,false))healthy=false;
                // One additional repeated LT2 sample gives exactly five frames
                // for each LT2 profile while keeping the full CI run at 18.
                if(healthy&&p.lt2&&hour==14.75f&&!draw(p,poses[0],hour,index++,false))healthy=false;
                if(healthy)healthy=draw(p,poses[0],hour,0,true,true);
            }
        }
        append(rows,{{"type","end"},{"mode","quick"},{"successful_frames",int(frames)},{"failed_frames",int(errors)},{"audio_validated",false},{"memory",memory()}});
        return errors||frames!=18?1:0;
    }
    for(const auto& p:base){
        apply(p);bool healthy=true;
        for(float hour:{14.75f,22.f}){if(!healthy)break;
            for(const auto& pose:poses){if(!healthy)break;
                for(int i=0;i<3;i++){auto moving=pose;if(i==2){const auto d=pose.target-pose.eye;moving.target=pose.eye+m3d::V{.99875f*d.x+.04998f*d.z,d.y,-.04998f*d.x+.99875f*d.z};}
                    if(!draw(p,moving,hour,i,false)){healthy=false;break;}}
            }
            if(healthy)healthy=draw(p,poses[0],hour,0,true,true);
        }
    }
    for(const auto& p:std::vector<Profile>{{"CPU",0},{"Compute",1},{"CPU_GI",2},{"CPU_GI_extended",3}}){
        apply(p);for(float hour:{14.75f,22.f})if(!draw(p,poses[0],hour,0,true))break;
    }
    // Options are tested in meaningful configurations, never all contradictory switches at once.
    for(const auto& p:std::vector<Profile>{{"DX11_ultra",4,false,false,false,true},{"Vulkan_ultra",5,false,false,false,true},{"LT1",6},{"LT2_reflect",6,true,false,true},{"LT2_escargot",6,true,true},{"DX11_peripheral",4,false,false,false,false,true}}){
        if(p.esc&&!escReady){++errors;append(rows,{{"type","error"},{"profile",p.name},{"error","Escargot scene preparation failed"}});continue;}
        apply(p);for(float hour:{14.75f,22.f})if(!draw(p,poses[0],hour,0,false))break;
    }
    // Exercise local XAudio2 with actual packaged WAV and speaker layout.
    audioAvailable=audio.start(QDir(QString::fromLocal8Bit(argv[3])));
    append(rows,{{"type","audio"},{"started",audioAvailable},{"note",audioAvailable?"Local XAudio2 playback initialized":"No working audio endpoint or local asset; not validated"}});
    if(audioAvailable){
        for(int round=0;round<2;++round)for(const auto& p:base){apply(p);draw(p,poses[round],14.75f,round,false);}
        audio.radio.stop();append(rows,{{"type","audio_stop"},{"playing",audio.radio.playing()}});
        if(audio.radio.playing())++errors;
    }
    // Same-process backend transitions regardless of audio endpoint availability.
    for(const auto& p:std::vector<Profile>{{"DX11",4},{"LT2",6,true},{"Vulkan",5},{"DX11",4}}){apply(p);draw(p,poses[0],14.75f,0,false);}
    append(rows,{{"type","end"},{"successful_frames",int(frames)},{"failed_frames",int(errors)},{"audio_validated",audioAvailable},{"memory",memory()}});
    return errors?1:0;
}

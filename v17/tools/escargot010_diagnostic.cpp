// Diagnostic only. No renderer/planner policy changes.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include "../moteur3d_v17_render.h"
#include "../telemetry/frame_snapshot.h"
#include "../escargot/snail_vision.h"
#include <QGuiApplication>
#include <QJsonArray>
#include "../escargot/ze2_temporal.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QElapsedTimer>
#include <QDebug>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
using namespace cse::v17render;
using Microsoft::WRL::ComPtr;
static void env(const char* k,const char* v){_putenv_s(k,v);SetEnvironmentVariableA(k,v);}
static double ms(QElapsedTimer& t){return t.nsecsElapsed()/1e6;}
static double mib(uint64_t n){return double(n)/1048576.;}
static QJsonObject mem(){
 QJsonObject r; PROCESS_MEMORY_COUNTERS_EX p{};p.cb=sizeof(p);
 if(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&p),sizeof(p))){
 r["private_mib"]=mib(p.PrivateUsage);r["working_mib"]=mib(p.WorkingSetSize);r["peak_working_mib"]=mib(p.PeakWorkingSetSize);}
 MEMORYSTATUSEX m{};m.dwLength=sizeof(m);
 if(GlobalMemoryStatusEx(&m)){r["system_ram_percent"]=int(m.dwMemoryLoad);r["system_available_mib"]=mib(m.ullAvailPhys);r["system_total_mib"]=mib(m.ullTotalPhys);r["system_commit_available_mib"]=mib(m.ullAvailPageFile);}
 FILETIME a{},b{},k{},u{};if(GetProcessTimes(GetCurrentProcess(),&a,&b,&k,&u)){
 ULARGE_INTEGER x{},y{};x.LowPart=k.dwLowDateTime;x.HighPart=k.dwHighDateTime;y.LowPart=u.dwLowDateTime;y.HighPart=u.dwHighDateTime;r["process_cpu_ms"]=double(x.QuadPart+y.QuadPart)/10000.;}
 return r;
}
struct Video {
 ComPtr<IDXGIAdapter3> adapter;QString name;bool software=false;
 Video(){ComPtr<IDXGIFactory1> f;ComPtr<IDXGIAdapter1> a;
 if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&f))))return;
 if(qEnvironmentVariableIntValue("M3D_V16_FORCE_WARP")==1){
 ComPtr<IDXGIFactory4> f4;if(FAILED(f.As(&f4))||FAILED(f4->EnumWarpAdapter(IID_PPV_ARGS(&a))))return;
 }else if(FAILED(f->EnumAdapters1(0,&a)))return;
 DXGI_ADAPTER_DESC1 d{};if(SUCCEEDED(a->GetDesc1(&d))){name=QString::fromWCharArray(d.Description);software=(d.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)!=0;}a.As(&adapter);}
 QJsonObject sample()const{QJsonObject r;if(!adapter)return r;
 for(int i=0;i<2;++i){DXGI_QUERY_VIDEO_MEMORY_INFO info{};if(SUCCEEDED(adapter->QueryVideoMemoryInfo(0,i?DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL:DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info))){
 QString k=i?"nonlocal_":"local_";r[k+"usage_mib"]=mib(info.CurrentUsage);r[k+"budget_mib"]=mib(info.Budget);}}
 return r;}
};
int main(int argc,char** argv){
 QGuiApplication app(argc,argv);auto args=app.arguments();
 if(args.size()<4)return 2;
 const QString mode=args[3];if(mode!="A"&&mode!="B"&&mode!="C"&&mode!="D")return 2;
 const bool esc=mode!="A",snailOn=mode=="C",fixed=mode=="D",smoke=args.contains("--ci-smoke");
 const bool aa8=args.contains("--msaa8");const bool night=args.contains("--night");
 const bool atlas=args.contains("--atlas"),capture=args.contains("--capture");
 bool conversion=false;int tex=256;for(auto a:args)if(a.startsWith("--textures=")){tex=a.mid(11).toInt(&conversion);if(!conversion||tex<128||tex>2048)return 2;}
 QDir out(args[2]);if(!QDir().mkpath(out.absolutePath()))return 3;
 QFile f(out.filePath("frames.jsonl"));if(!f.open(QIODevice::WriteOnly|QIODevice::Truncate))return 3;
 auto log=[&](QJsonObject o){auto b=QJsonDocument(o).toJson(QJsonDocument::Compact);b+='\n';if(f.write(b)!=b.size()||!f.flush())qFatal("diagnostic log write failed");};
 env("CSE_WARP_ESCARGOT_ATLAS_010",atlas?"1":"0");
 env("CSE_WARP_ESCARGOT_PROFILE","1");
 env("M3D_V17_LT_STARTUP_PROFILE","1");env("CSE_WARP_ESCARGOT_ADAPTIVE_008","1");env("CSE_WARP_ESCARGOT_RESIDENT_007","1");
 env("CSE_WARP_ESCARGOT_OBJECT_GPU","0");env("CSE_WARP_ESCARGOT_LEGACY_F16","0");
 env("M3D_V17_ZREFLECT","0");env("CSE_WARP_ESCARGOT_PROFILE_BASE_OFF",esc?"0":"1");
 env("M3D_V17_ZATMOSPHERE","0");env("M3D_V17_LUMATRACE2_V15","1");env("CSE_WARP_DX_BENCH_PRESENT_INTERVAL","0");
 if(smoke)env("M3D_V16_FORCE_WARP","1");
 Video video;log({{"type","start"},{"mode",mode},{"memory",mem()},{"adapter",video.name},{"adapter_software",video.software},{"software_requested",smoke},{"atlas010",atlas},{"texture_resolution",tex},{"msaa",aa8?8:1},{"hour",night?22.:14.75}});
 QElapsedTimer t;t.start();auto loaded=m3d::v16::loadScene(args[1]);if(!loaded){log({{"type","error"},{"stage","load"},{"error",loaded.error}});return 5;}
 const QString revision=loaded.scene.revision;if(revision!="V17.650"){log({{"type","error"},{"stage","revision"},{"revision",revision}});return 5;}
 log({{"type","loaded"},{"ms",ms(t)},{"memory",mem()}});
 t.restart();auto built=m3d::v16::buildRuntime(loaded.scene,tex);if(!built){log({{"type","error"},{"stage","runtime"},{"error",built.error}});return 6;}
 Request r;r.scene=std::make_shared<m3d::v16::Runtime>(std::move(built.runtime));r.sceneDatabase=std::make_shared<const m3d::v16::SceneDatabase>(std::move(loaded.scene));
 r.shadowCache=std::make_shared<CpuShadowCache>();r.serial=std::make_shared<std::atomic<uint64_t>>(0);
 log({{"type","runtime"},{"ms",ms(t)},{"memory",mem()}});
 t.restart();if(esc&&!prepareEscargotScene(*r.scene))return 7;
 log({{"type","ownership"},{"ms",ms(t)},{"memory",mem()}});
 auto q=m3d::rasterQualityProfile(m3d::RasterQualityProfile::Ultra);q.msaaSamples=aa8?8:1;q.anisotropy=16;q.dynamicLod=false;q.frustumCulling=true;
 std::wstring err;if(!m3d::setRasterQualitySettings(q,err))return 8;
 m3d::setLumaTrace2Enabled(true);m3d::setRasterHybridLightingEnabled(true);m3d::setRasterColorEnergyBalanceEnabled(true);
 m3d::setRasterFilmicTonemapEnabled(true);m3d::setRasterColorExposure(.85f);m3d::setRasterPeripheralMultiresOverride(0);m3d::setRasterCloudsEnabled(false);
 const bool fullHd=!smoke&&args.contains("--fullhd");
 r.width=smoke?320:(fullHd?1920:1280);r.height=smoke?180:(fullHd?1080:720);
 log({{"type","resolution"},{"width",r.width},{"height",r.height}});
 HWND hwnd=CreateWindowExW(0,L"STATIC",L"Z Escargot 010 diagnostic",WS_OVERLAPPEDWINDOW|WS_VISIBLE,0,0,r.width+16,r.height+40,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
 if(!hwnd)return 9;
 struct Guard{HWND h;~Guard(){m3d::releaseDirectX11ResourcesForCurrentThread();DestroyWindow(h);}} guard{hwnd};
 r.backend=6;r.backendKey=std::string(backendKey(6));r.escargot=esc;r.snailVision=snailOn;r.directPresent=true;r.nativeHandle=reinterpret_cast<quintptr>(hwnd);
 r.renderHour=r.shadowHour=night?22.f:14.75f;r.sampleCount=1;r.lt2PrepEnabled=false;
 const auto find=[&](QString id)->const m3d::v16::CameraPreset*{for(const auto& c:r.scene->cameras)if(c.id==id)return &c;return nullptr;};
 const auto* ext=find("v650_zorb_facade");const auto* inside=find("v650_zorb_interieur");const auto* pool=find("v7_pool_fresco");
 if(!ext||!inside||!pool){log({{"type","error"},{"stage","camera_missing"}});return 10;}
 QImage overlay;if(snailOn)overlay=QImage(r.width,r.height,QImage::Format_ARGB32_Premultiplied);
 unsigned failures=0,frames=0;
 cse::telemetry::SnapshotContext ctx;ctx.sceneValid=true;ctx.textureResolution=tex;ctx.msaa=q.msaaSamples;ctx.anisotropy=q.anisotropy;ctx.triangles=r.scene->renderScene.obj.size();ctx.materials=r.scene->renderScene.mat.size();ctx.lights=r.scene->renderScene.lights.size();
 auto draw=[&](const m3d::v16::CameraPreset& pose,QString phase,int lap,int i){
  QElapsedTimer frame;frame.start();r.cameraPose=pose;++r.generation;r.serial->store(r.generation);
  QCoreApplication::processEvents();double eventMs=ms(frame);QElapsedTimer ex;ex.start();auto result=execute(r);double executeMs=ms(ex);
  double paintMs=0;if(snailOn){QElapsedTimer paint;paint.start();overlay.fill(Qt::transparent);QPainter painter(&overlay);snail::paintMarkers(painter,overlay.size(),result.snailMarkers);painter.end();paintMs=ms(paint);}
  const double wall=ms(frame);
  bool ok=result.error.isEmpty()&&result.gpu&&result.directPresented&&!result.nativeFallback&&!result.featureFallback&&result.telemetryStats.readbackBufferCount==0&&(!esc||result.escargotTelemetry.available)&&result.telemetryStats.lumaTrace2Enabled;
  auto row=cse::telemetry::frameSnapshot(result,revision,ctx);
  row["type"]="frame";row["mode"]=mode;row["phase"]=phase;row["lap"]=lap;row["frame"]=i;row["ok"]=ok;row["event_ms"]=eventMs;row["execute_ms"]=executeMs;row["wall_ms"]=wall;row["reported_render_ms"]=result.milliseconds;row["reported_wall_ms"]=result.telemetryWallMs;row["overlay_paint_ms"]=paintMs;row["snail_markers"]=double(result.snailMarkers.size());row["memory"]=mem();row["dxgi_memory"]=video.sample();row["renderer"]=result.renderer;row["error"]=result.error;row["native_failure"]=result.nativeFailure;row["feature_failure"]=result.featureFailure;
  log(row);++frames;if(!ok){++failures;const auto msg=QString("phase=%1 error=%2 native=%3 feature=%4").arg(phase,result.error,result.nativeFailure,result.featureFailure).toUtf8();std::fprintf(stderr,"%s\n",msg.constData());std::fflush(stderr);}
  return ok;
 };
 if(args.contains("--lt25-parity")){
  if(!esc||!atlas)return 14;
  const auto* place=find("v4_place");if(!place)return 10;
  r.directPresent=false;r.renderHour=r.shadowHour=night?1.f:14.75f;
  const float offsets[]={0.f,.01f,.01f,.025f,0.f,0.f};
  for(const auto* pose:{place,pool,ext,inside}){
   int step=0;
   for(float dx:offsets){
    r.cameraPose=*pose;r.cameraPose.eye.x+=dx;r.cameraPose.target.x+=dx;
    ++r.generation;r.serial->store(r.generation);
    const auto shot=execute(r);
    const QString name=pose->id+QStringLiteral("-%1.png").arg(step);
    const bool ok=shot.error.isEmpty()&&!shot.featureFallback&&!shot.nativeFallback&&shot.escargotTelemetry.available&&
      shot.image.size()==QSize(r.width,r.height)&&shot.image.save(out.filePath(name));
    log({{"type","lt25_parity"},{"camera",pose->id},{"step",step},{"file",name},{"ok",ok},{"error",shot.error}});
    if(!ok)return 15;
    ++step;
   }
  }
  m3d::releaseDirectX11ResourcesForCurrentThread();
  log({{"type","end"},{"frames",24},{"failed",0}});return 0;
 }
 if(args.contains("--temporal-route")){
  if(!esc||!atlas)return 14;
  r.directPresent=false;
  // Micro-movements, threshold crossings and a return to the start.
  const float offsets[]={0,.01f,.025f,.04f,.055f,.04f,.025f,.01f,0,
                         .04f,.08f,.12f,.16f,.20f,.24f,.28f,.32f,.28f,.24f,.20f,.16f,.12f,.08f,.04f,0};
  for(int route=0;route<3;++route){
   int step=0;
   for(float dx:offsets){
    auto pose=*ext;pose.fov=61.f;
    if(route==0)pose.eye={44.f+dx,1.855f,62.f};
    if(route==1)pose.eye={32.356f+dx,1.855f,41.826f};
    if(route==2)pose.eye={53.927f+dx,1.855f,33.541f};
    pose.target={44.f,4.9555f,26.f};
    r.cameraPose=pose;++r.generation;r.serial->store(r.generation);
    std::vector<m3d::escargot::ze2::PanelRecord> panels;
    m3d::escargot::ze2::audit=&panels;
    auto shot=execute(r);
    m3d::escargot::ze2::audit=nullptr;
    auto e=shot.escargotTelemetry;
    QString file=QStringLiteral("route%1-%2.png").arg(route).arg(step);
    bool ok=shot.error.isEmpty()&&!shot.featureFallback&&!shot.nativeFallback&&e.available&&
      e.rays<=768&&e.submittedTriangles<=120000&&!panels.empty()&&
      shot.image.size()==QSize(r.width,r.height)&&shot.image.save(out.filePath(file));
    QJsonObject ids;int held=0;
    for(const auto& p:panels){
     QJsonArray indices;
     for(auto id:p.blocks)indices.append(double(id));
     ids.insert(QString::number(p.receiver),indices);
     if(p.held)++held;
    }
    log({{"type","motion"},{"route",route},{"step",step},{"dx",dx},{"held",held},{"blocks",ids},
         {"rays",double(e.rays)},{"triangles",double(e.submittedTriangles)},{"plan_ms",e.totalMs},
         {"ok",ok},{"error",shot.error},{"file",file}});
    if(!ok)return 15;
    ++step;
   }
  }
  m3d::releaseDirectX11ResourcesForCurrentThread();
  return 0;
 }
 const int steps=smoke?4:48,laps=smoke?1:3;
 if(!draw(*inside,"cold_start",-1,0))return 12;
 if(fixed){
  // Cold render completed before measuring 30 seconds of steady state.
  QElapsedTimer duration;duration.start();int i=0;
  do{if(!draw(*inside,"interior_fixed",0,i++))break;}while(smoke?i<4:duration.elapsed()<30000);
 }else{
  for(int lap=0;lap<laps&&!failures;++lap){
   for(int i=0;i<steps&&!failures;++i){auto p=*ext;float a=6.283185307f*i/steps;auto d=ext->eye-ext->target;p.eye=ext->target+m3d::V{d.x*std::cos(a)+d.z*std::sin(a),d.y,d.z*std::cos(a)-d.x*std::sin(a)};draw(p,"exterior_orbit",lap,i);}
   for(int i=0;i<steps&&!failures;++i){auto p=*inside;float a=6.283185307f*i/steps;auto d=inside->target-inside->eye;p.target=p.eye+m3d::V{d.x*std::cos(a)+d.z*std::sin(a),d.y,d.z*std::cos(a)-d.x*std::sin(a)};draw(p,"interior_turn",lap,i);}
   if(!failures)draw(*pool,"pool_reference",lap,0);
   if(!failures)draw(*ext,"return_exterior",lap,0);
  }
 }
 if(capture&&!failures){
  r.directPresent=false;
  for(const auto* pose:{ext,inside,pool}){
   r.cameraPose=*pose;++r.generation;r.serial->store(r.generation);
   auto shot=execute(r);
   if(shot.error.isEmpty()&&!shot.image.isNull()&&shot.image.save(out.filePath(pose->id+".png"))){
    log({{"type","capture"},{"camera",pose->id},{"ok",true},{"receivers",double(shot.escargotTelemetry.receivers)}});
   }else{log({{"type","capture"},{"camera",pose->id},{"ok",false},{"error",shot.error}});++failures;}
  }
 }
 // Reproduce the rounded free-camera HUD pose separately from the benchmark.
 if(smoke&&capture&&atlas&&!night&&!failures){
  const float yaw=24.9f*m3d::PI/180.f,pitch=14.1f*m3d::PI/180.f;
  auto pose=*ext;pose.eye={32.356f,1.855f,41.826f};pose.fov=61.f;
  pose.target=pose.eye+m3d::V{std::sin(yaw)*std::cos(pitch),std::sin(pitch),-std::cos(yaw)*std::cos(pitch)};
  r.width=1000;r.height=680;r.cameraPose=pose;r.directPresent=false;
  ++r.generation;r.serial->store(r.generation);
  auto shot=execute(r);
  const bool ok=shot.error.isEmpty()&&!shot.featureFallback&&!shot.nativeFallback&&shot.escargotTelemetry.available&&
      shot.image.size()==QSize(1000,680)&&out.mkpath("qa")&&shot.image.save(out.filePath("qa/free-camera.png"));
  log({{"type","free_camera"},{"ok",ok},{"renderer",shot.renderer},{"error",shot.error},
       {"receivers",double(shot.escargotTelemetry.receivers)}});
  if(!ok)++failures;
 }
 log({{"type","before_release"},{"memory",mem()},{"dxgi_memory",video.sample()}});
 m3d::releaseDirectX11ResourcesForCurrentThread();log({{"type","after_gpu_release"},{"memory",mem()},{"dxgi_memory",video.sample()}});
 log({{"type","end"},{"frames",int(frames)},{"failed",int(failures)},{"memory",mem()}});
 return failures?12:0;
}

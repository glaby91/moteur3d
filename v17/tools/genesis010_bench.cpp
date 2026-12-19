// Real LT2.5 opaque frame benchmark: separate processes per mode, no native raster Draw in Compute modes.
#include "m3d_engine.h"
#include "src/m3d_scene_v16.h"
#include "src/m3d_v16_bridge.h"
#include <QCoreApplication>
#include <QImage>
#include <QString>
#include <chrono>
#include <fstream>
#include <iostream>
#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <iomanip>
int main(int argc,char** argv){
 QCoreApplication app(argc,argv);
 if(argc==4&&std::strcmp(argv[1],"--compare")==0){
  QImage a(QString::fromLocal8Bit(argv[2])),b(QString::fromLocal8Bit(argv[3]));
  if(a.isNull()||b.isNull()||a.size()!=b.size())return 1;
  a=a.convertToFormat(QImage::Format_RGB32);b=b.convertToFormat(QImage::Format_RGB32);
  uint64_t changed=0,absSum=0,sqSum=0;unsigned maxErr=0;uint64_t n=uint64_t(a.width())*a.height();
  for(int y=0;y<a.height();++y){auto pa=reinterpret_cast<const QRgb*>(a.constScanLine(y));auto pb=reinterpret_cast<const QRgb*>(b.constScanLine(y));for(int x=0;x<a.width();++x){changed+=pa[x]!=pb[x];for(int c:{0,8,16}){unsigned e=unsigned(std::abs(int((pa[x]>>c)&255)-int((pb[x]>>c)&255)));absSum+=e;sqSum+=e*e;maxErr=std::max(maxErr,e);}}}
  double mse=double(sqSum)/(3.*n);std::cout<<std::setprecision(10)<<n<<','<<100.*changed/n<<','<<double(absSum)/(3.*n)<<','<<maxErr<<','<<(mse?10.*std::log10(255.*255./mse):999.)<<'\n';return 0;
 }
 if(argc!=8){std::cerr<<"usage: v17_genesis010_bench scene.json output_prefix dx11|hybrid|culled-N|compactp-N|tilelocal-N|tileowned-N|tilehybrid-N|group-N|compactdirect-N|compactadaptive-N|compactboth-N|compactspatial-N|compactspatialwide-N|compactall-N|compactadapt8-N|compactadapt8direct-N|compactprepared-N|compactprepareddirect-N|compactband-N|compactbanddirect-N|compactadapt2-N|compactadapt2direct-N|compactadapt4-N|compactadapt4direct-N (prefix opt- enables GENESIS013) height msaa frames camera_count\n";return 2;}
 const std::string mode=argv[3];const bool optimized=mode.rfind("opt-",0)==0;
 std::string kernel=optimized?mode.substr(4):mode;unsigned lanes=0;
 _putenv_s("CSE_WARP_GENESIS013_OPT",optimized?"1":"0");
 const auto sep=kernel.find('-');if(sep!=std::string::npos){lanes=unsigned(std::atoi(kernel.c_str()+sep+1));kernel=kernel.substr(0,sep);if(!lanes||lanes>64||(lanes&(lanes-1)))return 2;_putenv_s("CSE_WARP_GENESIS010_LANES",std::to_string(lanes).c_str());}
 const int h=std::atoi(argv[4]),msaa=std::atoi(argv[5]),frames=std::atoi(argv[6]),cameras=std::atoi(argv[7]),w=h*16/9;
 if((kernel!="dx11"&&kernel!="scanline"&&kernel!="pineda"&&kernel!="hybrid"&&kernel!="compact"&&kernel!="tile"&&kernel!="fast"&&kernel!="culled"&&kernel!="compactp"&&kernel!="tilelocal"&&kernel!="tileowned"&&kernel!="tilehybrid"&&kernel!="group"&&kernel!="compactdirect"&&kernel!="compactadaptive"&&kernel!="compactboth"&&kernel!="compactspatial"&&kernel!="compactspatialwide"&&kernel!="compactall"&&kernel!="compactadapt8"&&kernel!="compactadapt8direct"&&kernel!="compactprepared"&&kernel!="compactprepareddirect"&&kernel!="compactband"&&kernel!="compactbanddirect"&&kernel!="compactadapt2"&&kernel!="compactadapt2direct"&&kernel!="compactadapt4"&&kernel!="compactadapt4direct")||h<72||h>1080||(msaa!=1&&msaa!=2&&msaa!=4&&msaa!=8)||frames<1||frames>120||cameras<1||cameras>16)return 2;
 _putenv_s("CSE_WARP_GENESIS010_MODE",kernel=="dx11"?"":kernel.c_str());
 _putenv_s("CSE_WARP_GENESIS010_REFERENCE",kernel=="dx11"?"1":"0");
 _putenv_s("M3D_V17_LUMATRACE2","1");_putenv_s("M3D_V17_LUMATRACE2_V15","1");_putenv_s("M3D_V17_ZATMOSPHERE","0");_putenv_s("CSE_WARP_ESCARGOT_PROFILE_BASE_OFF","1");
 _putenv_s("M3D_V17_STATIC_GEOMETRY_PREP","1");_putenv_s("CSE_WARP_ZMEMORY006_TEXTURES","1");_putenv_s("CSE_WARP_LT25_MAIN_012","1");_putenv_s("CSE_WARP_LT2_SHADER_002","1");
 auto loaded=m3d::v16::loadScene(QString::fromLocal8Bit(argv[1]));if(!loaded){std::cerr<<loaded.error.toStdString();return 1;}
 auto built=m3d::v16::buildRuntime(loaded.scene,512);if(!built||built.runtime.cameras.isEmpty()){std::cerr<<"Invalid scene";return 1;}
 auto& rt=built.runtime;auto q=m3d::rasterQualitySettings();q.msaaSamples=uint32_t(msaa);q.anisotropy=16;q.dynamicLod=false;
 std::wstring error;if(!m3d::setRasterQualitySettings(q,error)){std::wcerr<<error;return 1;}
 m3d::setRasterHybridLightingEnabled(true);
 const std::string prefix=argv[2];std::ofstream csv(prefix+".csv");if(!csv)return 1;
 std::ofstream startup(prefix+".startup.tsv");if(!startup)return 1;startup<<"mode\thour\tcamera\twall_ms\tgpu_ms\tgpu_valid\n";
 csv<<"mode,hour,camera,frame,width,height,msaa,draw_calls,gpu_valid,gpu_ms,stage_valid,lt_prepare_gpu_ms,visibility_gpu_ms,lighting_gpu_ms,work_triangles,projected,record_overflow,tile_overflow,status_valid,cpu_submit_ms,wall_ms,hash,triangles,atlas_active\n";
 for(float hour:{14.75f,23.f}){
  m3d::updateLighting(12.f);m3d::updateLighting(hour);m3d::Stats ss{};auto shadow=m3d::buildShadow(rt.renderScene,ss);
  for(int j=0;j<std::min<int>(cameras,int(rt.cameras.size()));++j){
   auto cam=m3d::v16::makeCamera(rt.cameras[j],w,h);
   for(int f=-1;f<frames;++f){
    auto pose=cam;
    if(const char* motion=std::getenv("CSE_WARP_GENESIS011_MOTION");motion&&std::strcmp(motion,"1")==0&&f>=0){pose.eye=cam.eye+cam.r*(.035f*float(f+1))+cam.f*(.02f*float(f+1));}
    std::vector<uint32_t> pixels;m3d::Stats st{};auto t=std::chrono::steady_clock::now();
    if(!m3d::renderLumaTracePreview(rt.renderScene,rt.lumaTraceBvh4,shadow,pose,w,h,pixels,st,error)){std::wcerr<<error;return 1;}
    double wall=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
    if(pixels.size()!=size_t(w)*h||!st.gpu||st.rasterMsaaActual!=uint32_t(msaa)||!st.lumaTrace2Enabled||(kernel!="dx11"&&st.gpuDrawCalls!=0)||(kernel=="dx11"&&st.gpuDrawCalls==0)){std::cerr<<"Incorrect render path/quality";return 1;}
    if((kernel=="compact"||kernel=="tile"||kernel=="fast"||kernel=="culled"||kernel=="compactp"||kernel=="tilelocal"||kernel=="tileowned"||kernel=="tilehybrid"||kernel=="group"||kernel.rfind("compact",0)==0)&&!st.genesis011StatusValid){std::cerr<<"Missing GENESIS011 status";return 1;}
    if(f<0){startup<<mode<<'\t'<<hour<<'\t'<<j<<'\t'<<wall<<'\t'<<st.gpuTotalMs<<'\t'<<st.gpuTimingValid<<'\n';startup.flush();continue;}
    if(std::all_of(pixels.begin(),pixels.end(),[&](uint32_t p){return p==pixels.front();})){std::cerr<<"Blank image";return 1;}
    uint64_t hash=14695981039346656037ull;for(auto p:pixels)hash=(hash^p)*1099511628211ull;
    csv<<mode<<','<<hour<<','<<j<<','<<f<<','<<w<<','<<h<<','<<st.rasterMsaaActual<<','<<st.gpuDrawCalls<<','<<st.gpuTimingValid<<','<<st.gpuTotalMs<<','<<st.genesis010StageTimingValid<<','<<st.genesis010LtPrepareMs<<','<<st.genesis010VisibilityMs<<','<<st.genesis010LightingMs<<','<<st.genesis011WorkTriangles<<','<<st.genesis011Projected<<','<<st.genesis011RecordOverflow<<','<<st.genesis011TileOverflow<<','<<st.genesis011StatusValid<<','<<st.cpuSubmitMs<<','<<wall<<','<<hash<<','<<st.tests<<','<<st.zMemoryAtlasActive<<'\n';csv.flush();
    if(f==0){QImage image(w,h,QImage::Format_RGB32);for(int y=0;y<h;++y)for(int x=0;x<w;++x)image.setPixel(x,y,pixels[size_t(y)*w+x]|0xff000000u);
     if(!image.save(QString::fromStdString(prefix+"-"+std::to_string(int(hour))+"-"+std::to_string(j)+".png")))return 1;}
   }
  }
 }
 return 0;
}


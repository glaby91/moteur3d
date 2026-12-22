// Standalone GPU smoke: no Qt, no full WARP executable, no scene assets.
#include "render_spirv.h"
#include <iostream>
#include <cstdlib>
namespace m3d {
V sun{0,0,-1},skyZenith{70,120,190},skyHorizon{140,180,210},sunTint{255,240,220};
float daylight=1.f,lampFactor=0.f,solarHour=14.f;
}
namespace {
void mode(const char* key,const char* value){
#ifdef _WIN32
 _putenv_s(key,value);
#else
 setenv(key,value,1);
#endif
}
bool run(const m3d::Scene& scene,const m3d::Camera& cam,const std::filesystem::path& shaderDir,
         std::vector<uint32_t>& out,m3d::Stats& stats,unsigned samples){
 std::wstring error;
 if(!m3d::vkcompute::renderSpirv(scene,cam,17,11,out,stats,error,shaderDir,2,samples)){
  std::wcerr<<error<<L'\n';return false;
 }
 if(out.size()!=187||!stats.gpu||!stats.spvComputeActive)return false;
 for(auto p:out)if((p>>24)!=255u||p==0xffff00ffu)return false;
 return true;
}
}
int main(int argc,char** argv){
 if(argc!=2){std::cerr<<"usage: smoke <shader-directory>\n";return 2;}
 using namespace m3d;
 Scene scene;scene.gpuCacheIdentity=1;scene.gpuCacheRevision=1;
 Material mat;mat.colorMip.push_back({1,{0xd04020}});mat.normalMip.push_back({1,{0x841f}});mat.roughnessMip.push_back({1,{0x8410}});scene.mat.push_back(mat);
 Obj obj{};obj.kind=Kind::Triangle;obj.mat=0;obj.a={-1,-1,3};obj.b={0,1,3};obj.c={1,-1,3};obj.n0=obj.n1=obj.n2={0,0,-1};obj.uv0={0,0,0};obj.uv1={.5f,1,0};obj.uv2={1,0,0};scene.obj.push_back(obj);
 m3d::Node node{};node.mn={-1,-1,3};node.mx={1,1,3};node.start=0;node.count=1;scene.node.push_back(node);scene.order.push_back(0);scene.root=0;
 Camera cam{};cam.eye={0,0,0};cam.f={0,0,1};cam.r={1,0,0};cam.u={0,1,0};cam.tanHalf=1.f;cam.aspect=17.f/11.f;
 std::vector<uint32_t> baseline,vis,reuse,quarter;Stats a,b,c,d,e;
 mode("M3D_PRIMARY_RAYS_25","0");mode("CSE_WARP_SPV_VISIBILITY","0");mode("CSE_WARP_SPV_FULL_GI","0");
 if(!run(scene,cam,argv[1],baseline,a,1)||baseline[0]==baseline[5*17+8]||a.primarySamples!=187)return 3;
 mode("CSE_WARP_SPV_VISIBILITY","1");
 if(!run(scene,cam,argv[1],vis,b,1)||vis!=baseline)return 4;
 if(!run(scene,cam,argv[1],reuse,c,1)||reuse!=vis||!c.spvGiReused||!c.spvVisibilityReused)return 5;
 cam.eye.x+=.1f;if(!run(scene,cam,argv[1],reuse,e,1)||e.spvGiReused||e.spvVisibilityReused)return 6;
 mode("M3D_PRIMARY_RAYS_25","1");
 if(!run(scene,cam,argv[1],quarter,d,1)||d.primarySamples!=54)return 7;
 for(int y=0;y<11;++y)for(int x=0;x<17;++x)if(quarter[y*17+x]!=quarter[(y&~1)*17+(x&~1)])return 8;
 std::cout<<"mode,wall_ms,gpu_total_ms,timing_valid,software_device,primary_samples,gi_reused,visibility_reused\n";
 auto line=[](const char* n,const Stats& s){std::cout<<n<<','<<s.ms<<','<<s.gpuTotalMs<<','<<s.spvComputeTimingValid<<','<<s.spvSoftwareDevice<<','<<s.primarySamples<<','<<s.spvGiReused<<','<<s.spvVisibilityReused<<'\n';};
 line("baseline",a);line("visibility",b);line("reused",c);line("moved_camera",e);line("quarter",d);
 vkcompute::releaseSpirv();return 0;
}

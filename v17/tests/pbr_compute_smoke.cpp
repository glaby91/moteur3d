// CSE WARP V17: exact procedural PBR equivalence and heterogeneous-mip Compute.
// Run under Windows Microsoft WARP with the bundled Compute HLSL shader.
#include "m3d_engine.h"
#include "src/m3d_scene_v16.h"
#include "src/m3d_v16_bridge.h"
#include <QCoreApplication>
#include <QDebug>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <cstdlib>
#include <vector>
#include <atomic>

using namespace m3d;

static bool setSerial(bool enabled){
#ifdef _WIN32
    return _putenv_s("M3D_V17_PBR_SERIAL",enabled?"1":"")==0;
#else
    return enabled?setenv("M3D_V17_PBR_SERIAL","1",1)==0:
                   unsetenv("M3D_V17_PBR_SERIAL")==0;
#endif
}
static bool sameTextures(const v16::Runtime& a,const v16::Runtime& b){
    if(a.renderScene.mat.size()!=b.renderScene.mat.size() ||
       a.renderScene.obj.size()!=b.renderScene.obj.size() ||
       a.renderScene.node.size()!=b.renderScene.node.size())return false;
    for(size_t i=0;i<a.renderScene.mat.size();++i){
        const Material& x=a.renderScene.mat[i];
        const Material& y=b.renderScene.mat[i];
        if(x.name!=y.name||x.colorMip.size()!=y.colorMip.size()||
           x.normalMip.size()!=y.normalMip.size()||
           x.roughnessMip.size()!=y.roughnessMip.size())return false;
        for(size_t k=0;k<x.colorMip.size();++k)
            if(x.colorMip[k].size!=y.colorMip[k].size ||
               x.colorMip[k].p!=y.colorMip[k].p)return false;
        for(size_t k=0;k<x.normalMip.size();++k)
            if(x.normalMip[k].size!=y.normalMip[k].size ||
               x.normalMip[k].p!=y.normalMip[k].p)return false;
        for(size_t k=0;k<x.roughnessMip.size();++k)
            if(x.roughnessMip[k].size!=y.roughnessMip[k].size ||
               x.roughnessMip[k].p!=y.roughnessMip[k].p)return false;
    }
    return true;
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    if(argc<2){qCritical()<<"Usage: v17_pbr_compute_smoke.exe scene.json";return 2;}
    const auto loaded=v16::loadScene(QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath());
    if(!loaded){qCritical()<<"Scene loading:"<<loaded.error;return 3;}
    // The serial-vs-parallel comparison must execute both generators rather
    // than accidentally comparing two cached copies.
    if(_putenv_s("M3D_V17_DISABLE_PBR_CACHE","1")!=0){
        qCritical()<<"Cannot bypass PBR cache for generator A/B";return 4;
    }
    if(!setSerial(true)){qCritical()<<"Cannot enable serial PBR path";return 4;}
    QElapsedTimer timer;timer.start();
    const auto original=v16::buildRuntime(loaded.scene,512);
    const qint64 originalMs=timer.elapsed();
    if(!setSerial(false)){qCritical()<<"Cannot disable serial PBR path";return 4;}
    timer.restart();
    const auto parallel=v16::buildRuntime(loaded.scene,512);
    const qint64 parallelMs=timer.elapsed();
    if(!original||!parallel){
        qCritical()<<"PBR preparation failed"<<original.error<<parallel.error;return 5;
    }
    if(!sameTextures(original.runtime,parallel.runtime)){
        qCritical()<<"PBR parallelization changed exact color, normal or roughness mip values";
        return 6;
    }
    qInfo()<<"PBR bit-identical at 512px, serial"<<originalMs
           <<"ms, parallel"<<parallelMs<<"ms, materials"
           <<parallel.runtime.renderScene.mat.size();
    // Cold generation, persistent warm reload, then corruption recovery.
    // Store solely in a temporary directory; CI never pollutes user caches.
    QTemporaryDir cacheRoot;
    if(!cacheRoot.isValid() ||
       _putenv_s("M3D_V17_PBR_CACHE_DIR",cacheRoot.path().toLocal8Bit().constData())!=0 ||
       _putenv_s("M3D_V17_DISABLE_PBR_CACHE","")!=0){
        qCritical()<<"Cannot isolate persistent PBR cache test";return 10;
    }
    const auto cold=v16::buildRuntime(loaded.scene,512);
    if(!cold){qCritical()<<"Cold PBR cache build failed"<<cold.error;return 11;}
    const QStringList cacheFiles=QDir(cacheRoot.path()).entryList(
        {QStringLiteral("*.pbr")},QDir::Files);
    if(cacheFiles.isEmpty()){qCritical()<<"PBR cache files not created";return 12;}
    timer.restart();
    const auto warm=v16::buildRuntime(loaded.scene,512);
    const auto warmMs=timer.elapsed();
    if(!warm||!sameTextures(cold.runtime,warm.runtime)){
        qCritical()<<"Persistent PBR cache changed a single mipmap texel";return 13;
    }
    QFile broken(QDir(cacheRoot.path()).filePath(cacheFiles.first()));
    if(!broken.open(QIODevice::WriteOnly|QIODevice::Truncate) ||
       broken.write("bad",3)!=3){qCritical()<<"Cannot simulate cache corruption";return 14;}
    broken.close();
    const auto repaired=v16::buildRuntime(loaded.scene,512);
    if(!repaired||!sameTextures(cold.runtime,repaired.runtime)){
        qCritical()<<"Corrupt cache was not regenerated pixel-exactly";return 15;
    }
    qInfo()<<"Persistent PBR cache exact for"<<cacheFiles.size()
           <<"materials; warm build"<<warmMs<<"ms; corruption recovered";
    _putenv_s("M3D_V17_DISABLE_PBR_CACHE","1");
    _putenv_s("M3D_V17_PBR_CACHE_DIR","");
    // The broken Compute code required a 512px mip in every material and
    // therefore failed for valid 256px scenes. Deliberately stress that path.
    timer.restart();
    const auto mixed=v16::buildRuntime(loaded.scene,256);
    if(!mixed){qCritical()<<"Low-resolution PBR scene build failed"<<mixed.error;return 7;}
    if(mixed.runtime.cameras.isEmpty()){qCritical()<<"Missing camera";return 8;}
    updateLighting(mixed.runtime.daylightHour);
    const auto camera=v16::makeCamera(mixed.runtime.cameras.first(),96,54);
    std::vector<uint32_t> pixels;
    Stats stats;
    std::wstring error;
    const bool ok=renderCompute11Preview(mixed.runtime.renderScene,camera,96,54,
                                          pixels,stats,error);
    if(!ok||pixels.size()!=size_t(96*54)){
        qCritical()<<"Compute failed with valid 256px PBR mip chains:"
                   <<QString::fromStdWString(error)<<"pixel count"<<pixels.size();
        return 9;
    }
    qInfo()<<"Compute heterogeneous mip atlas OK, 96x54, elapsed"<<timer.elapsed()
           <<"ms, output pixels"<<pixels.size();
    // A/B: same real scene and camera. The primary shader must skip all
    // BVH/PBR work in the 3 unsampled lanes of each 2x2 group.
    if(stats.primarySamples!=uint64_t(96*54)){
        qCritical()<<"Full Compute primary sample count mismatch"<<stats.primarySamples;
        return 16;
    }
    if(_putenv_s("M3D_PRIMARY_RAYS_25","1")!=0){
        qCritical()<<"Cannot enable native quarter ray mode";return 17;
    }
    std::vector<uint32_t> quarterPixels;
    Stats quarterStats;
    error.clear();
    const bool quarterOK=renderCompute11Preview(mixed.runtime.renderScene,camera,96,54,
                                                 quarterPixels,quarterStats,error);
    _putenv_s("M3D_PRIMARY_RAYS_25","");
    if(!quarterOK||quarterPixels.size()!=size_t(96*54)||
       quarterStats.primarySamples!=uint64_t(48*27)){
        qCritical()<<"Quarter Compute failed"<<QString::fromStdWString(error)
                   <<"primary rays"<<quarterStats.primarySamples;
        return 18;
    }
    for(int y=0;y<54;++y)for(int x=0;x<96;++x){
        const size_t pos=size_t(y)*96+x;
        const size_t donor=size_t(y&~1)*96+(x&~1);
        if(quarterPixels[pos]!=quarterPixels[donor]){
            qCritical()<<"Quarter Compute reconstruction mismatch at"<<x<<y;
            return 19;
        }
        if((x&1)==0&&(y&1)==0&&quarterPixels[pos]!=pixels[pos]){
            qCritical()<<"Compute sampled primary changed from full reference at"<<x<<y;
            return 20;
        }
    }
    // Dispatch groups must preserve exact colors, including odd image extents.
    const auto oddCamera=v16::makeCamera(mixed.runtime.cameras.first(),31,19);
    std::vector<uint32_t> groupReference;
    for(const char* shape:{"8x8","16x4","32x2","8x4","16x8"}){
        if(_putenv_s("CSE_WARP_GPC_GROUP_004",shape)!=0)return 24;
        std::vector<uint32_t> full,sparse;
        Stats fullStats,sparseStats;
        error.clear();
        if(!renderCompute11Preview(mixed.runtime.renderScene,oddCamera,31,19,
                                   full,fullStats,error)||full.size()!=589||
           fullStats.primarySamples!=589)return 25;
        if(groupReference.empty())groupReference=full;
        if(full!=groupReference){qCritical()<<"GPC group color regression"<<shape;return 26;}
        if(_putenv_s("M3D_PRIMARY_RAYS_25","1")!=0)return 27;
        const bool ok=renderCompute11Preview(mixed.runtime.renderScene,oddCamera,
                                            31,19,sparse,sparseStats,error);
        _putenv_s("M3D_PRIMARY_RAYS_25","");
        if(!ok||sparse.size()!=589||sparseStats.primarySamples!=160)return 28;
        for(int y=0;y<19;++y)for(int x=0;x<31;++x){
            const auto p=size_t(y)*31+x,donor=size_t(y&~1)*31+(x&~1);
            if(sparse[p]!=full[donor])return 29;
        }
        qInfo()<<"GPC group exact full/quarter odd extent:"<<shape;
    }
    _putenv_s("CSE_WARP_GPC_GROUP_004","");
    // CPU must enforce the same genuine sample budget and leave its donor
    // pixels bit-identical to a full-resolution CPU reference frame.
    m3d::Stats shadowStats;
    const auto shadow=buildShadow(mixed.runtime.renderScene,shadowStats);
    std::atomic<uint64_t> generation{1};
    std::vector<uint32_t> cpuFull,cpuQuarter;
    const Stats cpuFullStats=render(mixed.runtime.renderScene,shadow,camera,96,54,
                                    cpuFull,2,false,generation,1,1,false,false,false,3);
    if(_putenv_s("M3D_PRIMARY_RAYS_25","1")!=0)return 21;
    const Stats cpuQuarterStats=render(mixed.runtime.renderScene,shadow,camera,96,54,
                                       cpuQuarter,2,false,generation,1,1,false,false,false,3);
    _putenv_s("M3D_PRIMARY_RAYS_25","");
    if(cpuFullStats.primarySamples!=uint64_t(96*54)||
       cpuQuarterStats.primarySamples!=uint64_t(48*27)||
       cpuQuarter.size()!=cpuFull.size()){
        qCritical()<<"CPU primary sample budget regression";
        return 22;
    }
    for(int y=0;y<54;++y)for(int x=0;x<96;++x){
        const size_t p=size_t(y)*96+x;
        const size_t donor=size_t(y&~1)*96+(x&~1);
        if(cpuQuarter[p]!=cpuQuarter[donor]||
          (((x&1)==0&&(y&1)==0)&&cpuQuarter[p]!=cpuFull[p])){
            qCritical()<<"CPU sparse ray or reconstruction mismatch at"<<x<<y;
            return 23;
        }
    }
    qInfo()<<"Native quarter ray A/B verified on loaded real scene: CPU and"
           <<" D3D11 Compute primary queries 5184 -> 1296; sampled donors exact"
           <<" CPU ms"<<cpuFullStats.ms<<"->"<<cpuQuarterStats.ms
           <<" Compute ms"<<stats.ms<<"->"<<quarterStats.ms;
    return 0;
}

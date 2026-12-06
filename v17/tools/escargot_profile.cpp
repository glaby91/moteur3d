#include "../moteur3d_v17_render.h"
#include "../escargot/object_projected.h"
#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QDir>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QImage>
#include <chrono>
#include <cmath>
#include <map>
#include <tuple>
#include <set>
#include <algorithm>
#include <limits>
#include <cstdlib>
#include <cstdio>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
namespace e=m3d::escargot;
using Clock=std::chrono::steady_clock;
double ms(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);auto args=app.arguments();if(args.size()<3)return 2;
    qInstallMessageHandler([](QtMsgType,const QMessageLogContext&,const QString& message){
        const auto utf8=message.toUtf8();std::fprintf(stderr,"%s\n",utf8.constData());std::fflush(stderr);
    });
    _putenv_s("CSE_WARP_ESCARGOT_PROFILE","1");
    _putenv_s("CSE_WARP_ESCARGOT_OBJECT_GPU","0");_putenv_s("CSE_WARP_ESCARGOT_LEGACY_F16","0");
    _putenv_s("M3D_V17_ZATMOSPHERE","0");
    _putenv_s("CSE_WARP_DX_BENCH_PRESENT_INTERVAL","0");
    QDir out(args[2]);if(!QDir().mkpath(out.absolutePath()))return 3;
    QFile report(out.filePath("profile-frames.jsonl"));if(!report.open(QIODevice::WriteOnly|QIODevice::Truncate))return 4;
    auto write=[&](QJsonObject o){report.write(QJsonDocument(o).toJson(QJsonDocument::Compact));report.write("\n");report.flush();};
    auto begin=Clock::now();auto loaded=m3d::v16::loadScene(args[1]);if(!loaded){qCritical()<<loaded.error;return 5;}
    auto built=m3d::v16::buildRuntime(loaded.scene,256);if(!built){qCritical()<<built.error;return 6;}
    auto& rt=built.runtime;if(!cse::v17render::prepareEscargotScene(rt))return 7;
    m3d::updateLighting(rt.daylightHour);m3d::Stats shst;auto shadow=m3d::buildShadow(rt.renderScene,shst);
    m3d::setRasterPeripheralMultiresOverride(0);m3d::setRasterCloudsEnabled(false);
    m3d::setRasterHybridLightingEnabled(true);m3d::setRasterColorEnergyBalanceEnabled(true);
    m3d::setRasterFilmicTonemapEnabled(true);m3d::setRasterColorExposure(.85f);
    QJsonArray cameras;for(const auto& c:rt.cameras)cameras.append(QJsonObject{{"id",c.id},{"name",c.name},{"eye_x",c.eye.x},{"eye_y",c.eye.y},{"eye_z",c.eye.z}});
    write({{"type","metadata"},{"scene",loaded.scene.revision},{"force_warp",qEnvironmentVariable("M3D_V16_FORCE_WARP")},{"setup_ms",ms(begin)},{"cameras",cameras}});
    auto find=[&](QString id)->const m3d::v16::CameraPreset*{for(const auto& c:rt.cameras)if(c.id==id)return &c;return nullptr;};
    const auto* pool=find("v7_pool_fresco");const auto* glass=find("v7_curtain_wall_detail");if(!pool||!glass)return 8;
    const m3d::v16::CameraPreset* ext=nullptr;int score=0;
    for(const auto& c:rt.cameras){
        const auto label=(c.id+" "+c.name).toLower();int v=0;
        for(const QString k:{"exterior","extérieur","exterieur","facade","façade","plaza","square","street","parvis","front","outside"})if(label.contains(k))v+=4;
        for(const QString k:{"interior","intérieur","pool","piscine","stair","landing","curtain","verriere","detail","inside"})if(label.contains(k))v-=8;
        if(c.id==QStringLiteral("v600_garden_view"))v+=100;
        if(v>score){score=v;ext=&c;}
    }
    // Do not pretend that an interior preset is an exterior test. If a scene
    // lacks an exterior preset, create an explicitly labelled exterior pose.
    auto synthetic=*glass;
    if(!ext){
        synthetic.id=QStringLiteral("synthetic_exterior_offset");synthetic.name=QStringLiteral("Synthetic exterior from curtain preset");
        const auto dir=m3d::norm(glass->target-glass->eye);
        synthetic.eye=glass->eye-dir*18.f;synthetic.target=glass->target;ext=&synthetic;
    }
    write({{"type","view_selection"},{"pool",pool->id},{"glass",glass->id},{"exterior",ext->id},{"exterior_synthetic",ext==&synthetic}});
    const bool hardware=args.contains("--hardware");
    struct Config{int w,h,aa;};
    const std::array<Config,3> configs=hardware?std::array<Config,3>{{{640,360,1},{1280,720,1},{1280,720,8}}}:std::array<Config,3>{{{320,180,1},{960,540,1},{960,540,8}}};
    HWND hwnd=CreateWindowExW(0,L"STATIC",L"Escargot Object005 profile",WS_OVERLAPPEDWINDOW|WS_VISIBLE,0,0,1300,760,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!hwnd)return 9;
    struct Guard{HWND w;~Guard(){m3d::releaseDirectX11NativeForCurrentThread();DestroyWindow(w);}} guard{hwnd};
    uint32_t failed=0,records=0;const int reps=hardware?16:4;
    if(args.contains("--pool-tour")){
        // Re-run the exact 008C planner and DX11 optical draw for 64 perimeter
        // poses, four quadrants, and a second lap to detect selection drift.
        if(loaded.scene.revision!=QStringLiteral("V17.649")){qCritical()<<"Pool tour requires scene V17.649, got"<<loaded.scene.revision;return 14;}
        auto quality=m3d::rasterQualityProfile(m3d::RasterQualityProfile::Ultra);
        quality.msaaSamples=1;quality.anisotropy=16;quality.dynamicLod=false;
        std::wstring error;
        if(!m3d::setRasterQualitySettings(quality,error)){qCritical()<<QString::fromStdWString(error);return 10;}
        if(_putenv_s("M3D_V17_ZREFLECT","0")!=0||!SetEnvironmentVariableA("M3D_V17_ZREFLECT","0"))return 13;
        float minX=std::numeric_limits<float>::max(),minZ=minX,minY=minX;
        float maxX=-minX,maxZ=-minX,maxY=-minX;uint64_t waterTriangles=0;
        for(const auto& tri:rt.renderScene.obj){
            if(tri.kind!=m3d::Kind::Triangle||tri.mat>=rt.renderScene.mat.size()||!rt.renderScene.mat[tri.mat].waterSurface)continue;
            for(const auto& v:{tri.a,tri.b,tri.c}){
                minX=std::min(minX,v.x);maxX=std::max(maxX,v.x);
                minY=std::min(minY,v.y);maxY=std::max(maxY,v.y);
                minZ=std::min(minZ,v.z);maxZ=std::max(maxZ,v.z);
            }
            ++waterTriangles;
        }
        if(!waterTriangles||minX>=maxX||minZ>=maxZ){qCritical()<<"V17.649 water mesh was not found";return 14;}
        const float cx=(minX+maxX)*.5f,cz=(minZ+maxZ)*.5f,waterY=(minY+maxY)*.5f;
        const float rx=(maxX-minX)*.5f+2.0f,rz=(maxZ-minZ)*.5f+2.0f;
        const int width=640,height=360,samplesPerLap=64,laps=2;
        e::projected::Session planner(rt,loaded.scene,true,true);if(!planner.valid())return 11;
        struct StablePlanHashes{uint64_t selection=0,footprint=0,combined=0;};
        const auto stablePlanHashes=[](const m3d::EscargotPacketBuild& packet){
            using BlockKey=std::tuple<uint32_t,uint32_t,uint32_t>;
            using RangeKey=std::tuple<uint32_t,int32_t,int32_t,int32_t,int32_t,uint32_t,uint32_t,uint32_t>;
            std::vector<BlockKey> blocks;
            std::vector<RangeKey> ranges;
            for(const auto& range:packet.projectedRanges){
                ranges.emplace_back(range.receiver,range.x,range.y,range.w,range.h,
                    range.blockOpaque,range.blockTransparent,range.resolutionPercent);
                const size_t begin=std::min<size_t>(range.blockFirst,packet.resident.blocks.size());
                const size_t count=size_t(range.blockOpaque)+size_t(range.blockTransparent);
                const size_t end=std::min(packet.resident.blocks.size(),begin+count);
                for(size_t i=begin;i<end;++i){
                    const auto& block=packet.resident.blocks[i];
                    blocks.emplace_back(range.receiver,block.first,block.count);
                }
            }
            std::sort(blocks.begin(),blocks.end());std::sort(ranges.begin(),ranges.end());
            auto add32=[](uint64_t& hash,uint32_t value){for(unsigned shift=0;shift<32;shift+=8){hash^=uint8_t(value>>shift);hash*=1099511628211ull;}};
            StablePlanHashes result;result.selection=14695981039346656037ull;
            add32(result.selection,uint32_t(blocks.size()));
            for(const auto& key:blocks)for(uint32_t value:{std::get<0>(key),std::get<1>(key),std::get<2>(key)})add32(result.selection,value);
            result.footprint=14695981039346656037ull;add32(result.footprint,uint32_t(ranges.size()));
            for(const auto& key:ranges)for(uint32_t value:{std::get<0>(key),uint32_t(std::get<1>(key)),uint32_t(std::get<2>(key)),
                uint32_t(std::get<3>(key)),uint32_t(std::get<4>(key)),std::get<5>(key),std::get<6>(key),std::get<7>(key)})add32(result.footprint,value);
            result.combined=14695981039346656037ull;
            for(uint64_t value:{result.selection,result.footprint}){add32(result.combined,uint32_t(value));add32(result.combined,uint32_t(value>>32));}
            return result;
        };
        const auto pixelHash=[](const std::vector<uint32_t>& image){
            uint64_t hash=14695981039346656037ull;
            for(uint32_t pixel:image)for(unsigned shift=0;shift<32;shift+=8){
                hash^=uint8_t(pixel>>shift);hash*=1099511628211ull;
            }
            return hash;
        };
        using BlockKey=std::tuple<uint32_t,uint32_t,uint32_t>;
        const auto selectedBlocks=[](const m3d::EscargotPacketBuild& packet){
            std::set<BlockKey> result;
            for(const auto& range:packet.projectedRanges){
                const size_t begin=std::min<size_t>(range.blockFirst,packet.resident.blocks.size());
                const size_t end=std::min(packet.resident.blocks.size(),begin+size_t(range.blockOpaque)+size_t(range.blockTransparent));
                for(size_t i=begin;i<end;++i){const auto& block=packet.resident.blocks[i];result.emplace(range.receiver,block.first,block.count);}
            }
            return result;
        };
        std::map<int,uint64_t> firstLapRawSignatures,firstLapStableSignatures,firstLapSelectionSignatures,firstLapFootprintSignatures;
        std::map<int,uint64_t> firstLapPreviewHashes;
        uint64_t lockedKeptSum=0,lockedLostSum=0,cutoffSum=0;
        uint32_t maxTriangles=0,maxRays=0,maxSources=0,capViolations=0,signatureMismatches=0;
        uint32_t rawSignatureMismatches=0,selectionMismatches=0,footprintMismatches=0;
        uint32_t pixelCaptureFrames=0,pixelCaptureFailures=0,pixelHashMismatches=0;
        bool allComplete=true;const auto tourStart=Clock::now();
        for(int frame=0;frame<samplesPerLap*laps;++frame){
            const int lap=frame/samplesPerLap,index=frame%samplesPerLap;
            const float theta=float(index)*6.2831853071795864769f/float(samplesPerLap);
            auto pose=*pool;
            pose.eye={cx+rx*std::cos(theta),waterY+1.7f,cz+rz*std::sin(theta)};
            pose.target={cx,waterY,cz};
            const auto cam=m3d::v16::makeCamera(pose,width,height);
            e::projected::Metrics m{};m3d::Stats st{};m3d::EscargotBuildTiming bt{};
            const auto renderStart=Clock::now();error.clear();
            const auto& plan=planner.build(cam,shadow,width,height,m);
            const auto stableHashes=stablePlanHashes(plan);
            const bool ok=m3d::renderLumaTraceEscargotGpuBuiltNative(
                rt.renderScene,rt.lumaTraceBvh4,shadow,cam,width,height,hwnd,plan,st,bt,error);
            const double wall=ms(renderStart);const auto& p=st.escProfile;
            bool complete=ok&&p.completed&&st.readbackBufferCount==0&&!st.zReflectEnabled&&st.zReflectActive==0;
            allComplete=allComplete&&complete;
            if(!complete){++failed;qCritical()<<"pool-tour frame failed"<<frame<<QString::fromStdWString(error)<<"completed"<<p.completed<<"readback"<<st.readbackBufferCount<<"ZReflect"<<st.zReflectEnabled<<st.zReflectActive;}
            const bool capturePixels=(index%16)==0;
            bool previewComplete=true;uint64_t previewHash=0;
            if(capturePixels){
                std::vector<uint32_t> previewPixels;m3d::Stats previewStats{};m3d::EscargotBuildTiming previewTiming{};
                std::wstring previewError;
                const bool previewOk=m3d::renderD3D11EscargotGpuBuiltPreview(
                    rt.renderScene,rt.lumaTraceBvh4,shadow,cam,width,height,plan,
                    previewPixels,previewStats,previewTiming,previewError);
                previewComplete=previewOk&&previewPixels.size()==size_t(width)*size_t(height);
                if(!previewComplete){
                    ++pixelCaptureFailures;++failed;
                    qCritical()<<"pool-tour pixel capture failed"<<frame<<QString::fromStdWString(previewError)<<"pixels"<<previewPixels.size();
                }else{
                    ++pixelCaptureFrames;previewHash=pixelHash(previewPixels);
                    if(lap==0){
                        firstLapPreviewHashes[index]=previewHash;
                        QImage image(reinterpret_cast<const uchar*>(previewPixels.data()),width,height,
                                     width*int(sizeof(uint32_t)),QImage::Format_ARGB32);
                        const QString path=out.filePath(QStringLiteral("pool-tour-dx11-q%1.png").arg(index/16+1));
                        if(!image.copy().save(path)){
                            previewComplete=false;++pixelCaptureFailures;++failed;
                            qCritical()<<"pool-tour diagnostic PNG save failed"<<path;
                        }
                    }else{
                        const auto first=firstLapPreviewHashes.find(index);
                        if(first==firstLapPreviewHashes.end()||first->second!=previewHash)++pixelHashMismatches;
                    }
                }
                complete=complete&&previewComplete;allComplete=allComplete&&previewComplete;
            }
            if(m.submittedTriangles>e::projected::triangleBudget||m.rays>e::projected::rayBudget)++capViolations;
            if(lap==0){
                firstLapRawSignatures[index]=m.residentPlanSignature;
                firstLapStableSignatures[index]=stableHashes.combined;
                firstLapSelectionSignatures[index]=stableHashes.selection;
                firstLapFootprintSignatures[index]=stableHashes.footprint;
            }else{
                if(firstLapRawSignatures[index]!=m.residentPlanSignature)++rawSignatureMismatches;
                if(firstLapSelectionSignatures[index]!=stableHashes.selection)++selectionMismatches;
                if(firstLapFootprintSignatures[index]!=stableHashes.footprint)++footprintMismatches;
                if(firstLapStableSignatures[index]!=stableHashes.combined)++signatureMismatches;
            }
            maxTriangles=std::max(maxTriangles,m.submittedTriangles);maxRays=std::max(maxRays,m.rays);maxSources=std::max(maxSources,m.sources);
            lockedKeptSum+=m.lockedKept;lockedLostSum+=m.lockedLost;cutoffSum+=m.budgetCutoffs;
            write({{"type","pool_tour_frame"},{"scene",loaded.scene.revision},{"frame",frame},{"lap",lap+1},{"pose_index",index},{"quadrant",index/16},{"angle_deg",double(theta)*180.0/3.14159265358979323846},
                {"eye_x",pose.eye.x},{"eye_y",pose.eye.y},{"eye_z",pose.eye.z},{"look_x",pose.target.x},{"look_y",pose.target.y},{"look_z",pose.target.z},
                {"width",width},{"height",height},{"ok",complete},{"wall_ms",wall},{"planner_ms",m.totalMs},{"rays",int(m.rays)},{"ray_budget",int(e::projected::rayBudget)},
                {"receivers",int(m.receivers)},{"sources",int(m.sources)},{"triangles_tested",double(m.testedTriangles)},{"submitted_triangles",int(m.submittedTriangles)},
                {"triangle_budget",int(e::projected::triangleBudget)},{"locked_kept",int(m.lockedKept)},{"locked_lost_budget",int(m.lockedLost)},
                {"budget_cutoffs",int(m.budgetCutoffs)},{"omitted",int(m.omitted)},{"resident_plan_signature",QString::number(static_cast<qulonglong>(m.residentPlanSignature))},
                {"stable_selection_signature",QString::number(static_cast<qulonglong>(stableHashes.selection))},
                {"stable_footprint_signature",QString::number(static_cast<qulonglong>(stableHashes.footprint))},
                {"stable_plan_signature",QString::number(static_cast<qulonglong>(stableHashes.combined))},{"planner_reused",m.reused},{"gpu_valid",p.gpuValid},{"gpu_completed",p.completed},{"native_readback",int(st.readbackBufferCount)},
                {"preview_capture",capturePixels},{"preview_pixels_ok",previewComplete},{"preview_pixel_hash",QString::number(static_cast<qulonglong>(previewHash))},
                {"zreflect_enabled",st.zReflectEnabled},{"zreflect_active",int(st.zReflectActive)}});
            ++records;if(!complete)break;
        }
        uint32_t jitterSamples=0,jitterBlockDrops=0;
        const std::array<float,8> yawJitters={{-.20f,-.10f,0.f,.10f,.20f,0.f,-.10f,0.f}};
        for(int quadrant=0;quadrant<4;++quadrant){
            e::projected::Session jitterPlanner(rt,loaded.scene,true,true);if(!jitterPlanner.valid())return 16;
            const float theta=float(quadrant)*1.5707963267948966192f;
            auto basePose=*pool;basePose.eye={cx+rx*std::cos(theta),waterY+1.7f,cz+rz*std::sin(theta)};basePose.target={cx,waterY,cz};
            const auto baseCamera=m3d::v16::makeCamera(basePose,width,height);
            e::projected::Metrics baseMetrics{};
            const auto& basePlan=jitterPlanner.build(baseCamera,shadow,width,height,baseMetrics);
            auto previousBlocks=selectedBlocks(basePlan);
            const auto forward=basePose.target-basePose.eye;
            for(size_t step=0;step<yawJitters.size();++step){
                auto jitterPose=basePose;
                const float lateral=(step%2==0?1.f:-1.f)*.01f;
                jitterPose.eye=basePose.eye+baseCamera.r*lateral;
                const float angle=yawJitters[step]*.01745329251994329577f;
                auto rotated=forward;const float cs=std::cos(angle),sn=std::sin(angle);
                rotated.x=forward.x*cs+forward.z*sn;rotated.z=-forward.x*sn+forward.z*cs;
                jitterPose.target=jitterPose.eye+rotated;
                const auto jitterCamera=m3d::v16::makeCamera(jitterPose,width,height);
                e::projected::Metrics jitterMetrics{};
                const auto& jitterPlan=jitterPlanner.build(jitterCamera,shadow,width,height,jitterMetrics);
                const auto currentBlocks=selectedBlocks(jitterPlan);
                std::vector<BlockKey> dropped;
                std::set_difference(previousBlocks.begin(),previousBlocks.end(),currentBlocks.begin(),currentBlocks.end(),std::back_inserter(dropped));
                jitterBlockDrops+=uint32_t(dropped.size());++jitterSamples;
                write({{"type","pool_tour_micro_jitter"},{"quadrant",quadrant},{"step",int(step)},{"yaw_deg",yawJitters[step]},{"lateral_m",lateral},{"selected_blocks",int(currentBlocks.size())},{"dropped_blocks",int(dropped.size())}});
                previousBlocks=currentBlocks;
            }
        }
        QJsonObject summary{{"type","pool_tour_summary"},{"scene",loaded.scene.revision},{"algorithm","Z Escargot 008C adaptive planner + hysteresis + native DX11 GPU draw"},
            {"water_surface_triangles",double(waterTriangles)},{"water_bounds",QJsonObject{{"min_x",minX},{"max_x",maxX},{"min_z",minZ},{"max_z",maxZ},{"surface_y",waterY}}},
            {"eye_height_above_water_m",1.7},{"perimeter_offset_m",2.0},{"samples_per_lap",samplesPerLap},{"laps",laps},{"frames",int(records)},
            {"view_quadrants",4},{"resolution",QStringLiteral("%1x%2").arg(width).arg(height)},{"elapsed_ms",ms(tourStart)},
            {"max_submitted_triangles",int(maxTriangles)},{"triangle_budget",int(e::projected::triangleBudget)},{"max_rays",int(maxRays)},
            {"ray_budget",int(e::projected::rayBudget)},{"max_sources",int(maxSources)},{"locked_kept_sum",double(lockedKeptSum)},
            {"locked_lost_budget_sum",double(lockedLostSum)},{"budget_cutoffs_sum",double(cutoffSum)},{"budget_cap_violations",int(capViolations)},
            {"repeat_pose_signature_mismatches",int(signatureMismatches)},{"repeat_pose_raw_hash_mismatches",int(rawSignatureMismatches)},
            {"repeat_pose_selection_mismatches",int(selectionMismatches)},{"repeat_pose_footprint_mismatches",int(footprintMismatches)},
            {"pixel_capture_frames",int(pixelCaptureFrames)},{"pixel_capture_failures",int(pixelCaptureFailures)},
            {"repeat_pose_pixel_hash_mismatches",int(pixelHashMismatches)},
            {"micro_jitter_samples",int(jitterSamples)},{"micro_jitter_block_drops",int(jitterBlockDrops)},
            {"all_frames_complete",allComplete},{"failed_frames",int(failed)},
            {"zreflect_enabled",false},{"scene_build_commit",QString::fromUtf8(qgetenv("GITHUB_SHA"))}};
        QFile summaryFile(out.filePath("pool-tour-summary.json"));
        if(!summaryFile.open(QIODevice::WriteOnly|QIODevice::Truncate))return 15;
        summaryFile.write(QJsonDocument(summary).toJson(QJsonDocument::Indented));summaryFile.close();
        write({{"type","complete"},{"records",int(records)},{"failed",int(failed)}});
        return failed?12:0;
    }
    for(const auto& cfg:configs){
        auto quality=m3d::rasterQualityProfile(m3d::RasterQualityProfile::Ultra);
        quality.msaaSamples=cfg.aa;quality.anisotropy=16;quality.dynamicLod=false;
        std::wstring error;if(!m3d::setRasterQualitySettings(quality,error)){qCritical()<<QString::fromStdWString(error);return 10;}
        for(const auto* preset:{pool,glass,ext})for(int moving=0;moving<2;++moving){
            for(int mode=0;mode<6;++mode){
                const QString name=mode==0?"base-off":mode==1?"ZReflect":mode==2?"006-sky":mode==3?"006-full":mode==4?"007-full":"008-full";
                _putenv_s("M3D_V17_ZREFLECT",mode==1?"1":"0");
                if(!SetEnvironmentVariableA("M3D_V17_ZREFLECT",mode==1?"1":"0")||
                   !SetEnvironmentVariableA("CSE_WARP_ESCARGOT_PROFILE_BASE_OFF",mode==0?"1":"0"))return 13;
                const auto prep=Clock::now();e::projected::Session planner(rt,loaded.scene,mode>=4,mode==5);double prepMs=ms(prep);
                if(!planner.valid())return 11;
                for(int frame=-2;frame<reps;++frame){
                    auto pose=*preset;const float shift=moving?.055f*float(frame+2):0.f;
                    const auto original=m3d::v16::makeCamera(pose,cfg.w,cfg.h);pose.eye=pose.eye+original.r*shift;pose.target=pose.target+original.r*shift;
                    const auto cam=m3d::v16::makeCamera(pose,cfg.w,cfg.h);e::projected::Metrics m;
                    m3d::Stats st;m3d::EscargotBuildTiming bt;
                    const auto start=Clock::now();bool ok=false;
                    if(mode<2)ok=m3d::renderLumaTraceNative(rt.renderScene,rt.lumaTraceBvh4,shadow,cam,cfg.w,cfg.h,hwnd,st,error);
                    else{
                        const auto& plan=planner.build(cam,shadow,cfg.w,cfg.h,m);
                        if(mode==2){
                            m3d::EscargotPacketBuild sky;sky.rasterProjected=true;
                            sky.projectedKey=plan.projectedKey|(uint64_t(1)<<63);
                            sky.data=plan.data;sky.projectedRanges=plan.projectedRanges;
                            for(auto& r:sky.projectedRanges)r.first=r.opaque=r.transparent=0;
                            // No geometry copy and identical cache policy to full.
                            // Planner still runs in both modes; compare GPU-only
                            // and end-to-end timings independently.
                            ok=m3d::renderLumaTraceEscargotGpuBuiltNative(rt.renderScene,rt.lumaTraceBvh4,shadow,cam,cfg.w,cfg.h,hwnd,sky,st,bt,error);
                        }else ok=m3d::renderLumaTraceEscargotGpuBuiltNative(rt.renderScene,rt.lumaTraceBvh4,shadow,cam,cfg.w,cfg.h,hwnd,plan,st,bt,error);
                    }
                    const double wall=ms(start);const auto& p=st.escProfile;
                    if(!ok||!p.completed||st.readbackBufferCount!=0||(mode!=1&&st.zReflectActive!=0)||(mode<2&&st.zReflectEnabled!=(mode==1))){++failed;qCritical()<<preset->id<<name<<frame<<QString::fromStdWString(error)<<"completion"<<p.completed<<"zreflect enabled"<<st.zReflectEnabled<<"active"<<st.zReflectActive<<"readback"<<st.readbackBufferCount;}
                    write({{"type","frame"},{"camera",preset->id},{"width",cfg.w},{"height",cfg.h},{"msaa",cfg.aa},{"moving",bool(moving)},{"mode",name},{"frame",frame},{"warmup",frame<0},{"ok",ok},{"completed",p.completed},{"gpu_valid",p.gpuValid},{"wall_ms",wall},{"planner_init_ms",prepMs},{"planner_ms",m.totalMs},{"receiver_ms",m.receiverMs},{"discover_ms",m.discoverMs},{"rank_ms",m.rankMs},{"cull_ms",m.cullMs},{"sort_ms",m.sortMs},{"emit_ms",m.emitMs},{"objects_tested",double(m.testedObjects)},{"index_visits",int(m.indexVisits)},{"locked_kept",int(m.lockedKept)},{"locked_lost_budget",int(m.lockedLost)},{"distance_excluded_candidates",int(m.distanceExcluded)},{"geometry_budget_cutoffs",int(m.budgetCutoffs)},{"triangles_tested",double(m.testedTriangles)},{"rays",int(m.rays)},{"sources",int(m.sources)},{"triangles",int(m.triangles)},{"planner_submitted_triangles",int(m.submittedTriangles)},{"omitted",int(m.omitted)},{"receivers",int(m.receivers)},{"deferred",int(m.deferred)},{"lighting_samples",int(m.lightingSamples)},{"planner_reused",m.reused},{"gpu_cached",p.cacheHit},{"map_ms",p.mapMs},{"alloc_ms",p.allocationMs},{"upload_ms",p.uploadMs},{"upload_bytes",double(p.uploadBytes)},{"resident_geometry_bytes",double(p.residentGeometryBytes)},{"resident_submitted_vertices",double(p.residentSubmittedVertices)},{"layer_pixels",double(p.layerPixels)},{"scissor_pixels",double(p.scissorPixels)},{"optical_draws",int(p.draws)},{"optical_submit_ms",p.opticalSubmitMs},{"compute_gpu_ms",p.computeGpuMs},{"optical_gpu_ms",p.opticalGpuMs},{"main_gpu_ms",p.mainGpuMs},{"copy_gpu_ms",p.copyGpuMs},{"gpu_total_ms",p.gpuTotalMs},{"wait_ms",p.waitMs},{"native_readback",int(st.readbackBufferCount)},{"zreflect_active",int(st.zReflectActive)},{"zreflect_enabled",st.zReflectEnabled}});
                    ++records;
                }
                qInfo()<<preset->id<<cfg.w<<cfg.aa<<moving<<name<<"profiled";
            }
        }
    }
    write({{"type","complete"},{"records",int(records)},{"failed",int(failed)}});
    return failed?12:0;
}

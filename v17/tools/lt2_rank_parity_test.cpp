#include "../escargot/object_projected.h"
#include <QCoreApplication>
#include <QDebug>
#include <future>
#include <cstring>
#include <random>
#include <set>

int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    if(argc!=2)return 2;
    auto loaded=m3d::v16::loadScene(app.arguments().at(1));
    if(!loaded){qCritical()<<loaded.error;return 3;}
    auto built=m3d::v16::buildRuntime(loaded.scene,256);
    if(!built){qCritical()<<built.error;return 4;}
    auto& rt=built.runtime;
    namespace p=m3d::escargot::projected;
    using m3d::V;
    auto reference=std::make_shared<p::Session>(rt,loaded.scene,true,true);
    auto candidate=std::make_shared<p::Session>(rt,loaded.scene,true,true);
    if(!reference->valid()||!candidate->valid()||rt.cameras.isEmpty())return 5;
    m3d::updateLighting(rt.daylightHour);m3d::ShadowMap unused; // resident planning does not read shadow depth
    constexpr int w=640,h=360;
    uint64_t checked=0,hits=0,receivers=0;
    for(int view=0;view<std::min(5,int(rt.cameras.size()));++view){
        const auto initial=rt.cameras[view];
        for(int step=0;step<12;++step){
            auto pose=initial;const int n=step==11?0:step;
            pose.eye.x+=.08f*n;pose.target.x+=.08f*n;pose.target.z+=.02f*n;
            const auto cam=m3d::v16::makeCamera(pose,w,h);
            const auto provider=candidate->nextRankProvider(candidate,true);
            std::shared_ptr<const m3d::lt2::OpticalResult> ready;
            if(provider){
                auto task=std::async(std::launch::async,[&]{return provider->prepare(cam,w,h);});
                p::Metrics baseline;
                const auto& a=reference->build(cam,unused,w,h,baseline,false);
                ready=task.get();
                // Every fourth view intentionally uses a different camera key.
                if(step%4==3){
                    auto wrong=cam;wrong.eye.x+=.5f;
                    ready=provider->prepare(wrong,w,h);
                }
                p::Metrics actual;const auto& b=candidate->build(cam,unused,w,h,actual,true,ready.get());
                if(step%4==3&&actual.asyncRankHits)return 6;
                if(a.data!=b.data||a.resident.blocks.size()!=b.resident.blocks.size()||
                   baseline.residentPlanSignature!=actual.residentPlanSignature||
                   baseline.triangles!=actual.triangles||baseline.submittedTriangles!=actual.submittedTriangles||
                   baseline.lockedKept!=actual.lockedKept||baseline.lockedLost!=actual.lockedLost||
                   (!a.resident.blocks.empty()&&std::memcmp(a.resident.blocks.data(),b.resident.blocks.data(),a.resident.blocks.size()*sizeof(m3d::EscargotResidentBlock)))){
                    qCritical()<<"LT2 rank parity failed"<<view<<step;return 7;
                }
                hits+=actual.asyncRankHits;receivers+=actual.receivers;++checked;
            }else{
                p::Metrics a,b;const auto& x=reference->build(cam,unused,w,h,a,false);
                const auto& y=candidate->build(cam,unused,w,h,b,true);
                if(x.data!=y.data||a.residentPlanSignature!=b.residentPlanSignature||a.triangles!=b.triangles)return 8;
                receivers+=b.receivers;++checked;
            }
        }
    }
    qInfo()<<"LT2 real catalogue CPU plan parity"<<qulonglong(checked)<<"views"<<qulonglong(hits)<<"async receiver hits"<<qulonglong(receivers)<<"receivers";
    return checked>0&&hits>0&&receivers>0?0:9;
}

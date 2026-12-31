#include "../app/scene_physics.h"
#include "object_scene_json.h"
#include "scene_resources.h"
#include <QCoreApplication>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <cmath>
#include <algorithm>
#include <iostream>
#include <unordered_map>
#include <limits>

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    if (argc!=3) return 1;
    auto scene=cse::warp::scene::loadJsonScene(QString::fromLocal8Bit(argv[1]));
    auto resources=cse::warp::scene::loadResourcePack(QString::fromLocal8Bit(argv[2]));
    if (!scene || !resources) return 2;
    {
    auto scripted=scene.scene;
    QString instance,part;
    for(const auto& entry:scripted.instances) {
        const auto asset=scripted.assets.find(entry.second.asset);
        if(asset==scripted.assets.end())continue;
        for(const auto& ext:asset->second.extensions) {
            if(ext.id!="warp.articulation" || ext.version!="1.0")continue;
            const auto joints=QJsonDocument::fromJson(QByteArray::fromStdString(ext.dataJson)).object().value("joints").toArray();
            for(const auto& value:joints) {
                const auto joint=value.toObject();
                const auto limits=joint.value("limitsMeters").toArray();
                if(joint.value("type").toString()=="prismatic" && limits.size()==2 && limits.at(0).toDouble()<-.0001) {
                    instance=QString::fromStdString(entry.first);part=joint.value("partId").toString();break;
                }
            }
            if(!part.isEmpty())break;
        }
        if(!part.isEmpty())break;
    }
    if(instance.isEmpty() || part.isEmpty())return 11;
    const auto rule=[&](const QString& on,double target) {
        return QJsonObject{{"on",on},{"action","set"},{"instance",instance},{"part",part},{"value",target}};
    };
    auto key=rule("key",1);key.insert("key","O");
    auto hour=rule("hour",0);hour.insert("hour",18);
    auto button=rule("button",1);button.insert("button","Ouvrir");
    auto limit=rule("limit",0);limit.insert("sourceInstance",instance);limit.insert("sourcePart",part);limit.insert("limit","minimum");
    const auto scriptJson=QJsonDocument(QJsonObject{{"rules",QJsonArray{key,hour,button,limit}}}).toJson(QJsonDocument::Compact);
    scripted.extensions.erase(std::remove_if(scripted.extensions.begin(),scripted.extensions.end(),
        [](const auto& e){return e.id=="warp.scene-script" && e.version=="1.0";}),scripted.extensions.end());
    scripted.extensions.push_back({"warp.scene-script","1.0",{},scriptJson.toStdString()});
    auto scriptedRuntime=std::make_shared<cse::warp::scene::Runtime>();
    std::string scriptError;
    if(!scriptedRuntime->initialize(std::move(scripted),resources.catalog,scriptError))return 12;
    cse::warp::viewer::ScenePhysics scripts(scriptedRuntime);
    const auto target=[&]() {
        for(const auto& value:scripts.state()) {
            const auto row=value.toObject();
            if(row.value("id").toString()==instance+"/"+part)return row;
        }
        return QJsonObject{};
    };
    if(!scripts.triggerKey("O"))return 13;
    auto joint=target();
    if(joint.isEmpty() || std::abs(joint.value("target_m").toDouble()-joint.value("min_m").toDouble())>1.e-5)return 14;
    scripts.setSceneHour(17);scripts.setSceneHour(18);
    joint=target();
    if(std::abs(joint.value("target_m").toDouble()-joint.value("max_m").toDouble())>1.e-5)return 15;
    if(!scripts.triggerButton("Ouvrir"))return 16;
    for(int i=0;i<2000 && scripts.moving();++i)scripts.step(.04f);
    joint=target();
    if(scripts.moving() || std::abs(joint.value("offset_m").toDouble()-joint.value("max_m").toDouble())>1.e-4)return 17;
    }
    {
    // The instance is chosen at runtime. Legacy articulations must remain idle
    // when an explicit actor registry is present.
    auto scripted=scene.scene;
    if(scripted.instances.empty())return 20;
    const auto id=QString::fromStdString(scripted.instances.begin()->first);
    scripted.extensions.erase(std::remove_if(scripted.extensions.begin(),scripted.extensions.end(),
        [](const auto& e){return e.id=="warp.scene-script" && e.version=="1.0";}),scripted.extensions.end());
    const QJsonObject actor{{"type","rotation"},{"instance",id},{"axisLocal",QJsonArray{0,1,0}},
        {"amplitudeDegrees",10},{"periodSeconds",4},{"control","Lecture"}};
    const QJsonObject invalid{{"type","rotation"},{"instance","missing.instance"},
        {"axisLocal",QJsonArray{0,1,0}},{"amplitudeDegrees",10},{"periodSeconds",4}};
    const auto json=QJsonDocument(QJsonObject{{"actors",QJsonArray{actor,invalid}}}).toJson(QJsonDocument::Compact);
    scripted.extensions.push_back({"warp.scene-script","1.0",{},json.toStdString()});
    auto runtime=std::make_shared<cse::warp::scene::Runtime>();
    std::string error;
    if(!runtime->initialize(std::move(scripted),resources.catalog,error))return 21;
    cse::warp::viewer::ScenePhysics physics(runtime);
    if(physics.state().size()!=1 || physics.describe().size()!=1 || !physics.jointNames().isEmpty())return 22;
    if(physics.state().at(0).toObject().value("instance").toString()!=id)return 23;
    physics.step(1.f);
    const double angle=physics.state().at(0).toObject().value("angle_deg").toDouble();
    if(std::abs(angle-10.)>1.e-5 || !physics.triggerButton("Lecture"))return 24;
    physics.step(1.f);
    if(std::abs(physics.state().at(0).toObject().value("angle_deg").toDouble()-angle)>1.e-5)return 25;
    if(!physics.triggerButton("Lecture") || !physics.moving())return 26;
    }
    {
    // Check discovery and group controls against the actual installed scene.
    auto runtime=std::make_shared<cse::warp::scene::Runtime>();
    std::string error;
    if (!runtime->initialize(scene.scene,resources.catalog,error)) return 30;
    cse::warp::viewer::ScenePhysics physical(runtime);
    std::unordered_map<std::string,cse::warp::scene::Quaternion> initial;
    for (const auto& value:physical.state()) {
        const auto row=value.toObject();
        if(row.value("type").toString()!="rotation")continue;
        const auto id=row.value("instance").toString().toStdString();
        const auto found=runtime->scene().instances.find(id);
        if(found==runtime->scene().instances.end())return 31;
        initial.emplace(id,found->second.transform.rotation);
    }
    if(initial.size()!=60 || !physical.hasRotationTracks() || physical.jointNames().size()!=2)
        return 32;
    const auto distance=[](const auto& a,const auto& b) {
        return std::abs(a.x-b.x)+std::abs(a.y-b.y)+std::abs(a.z-b.z)+std::abs(a.w-b.w);
    };
    std::uint64_t sequence=0;
    physical.step(1.f,false);
    if(!physical.publishLatest(error,sequence) || sequence==0)return 33;
    std::unordered_map<std::string,cse::warp::scene::Quaternion> moved;
    for(const auto& entry:initial) {
        const auto q=runtime->scene().instances.at(entry.first).transform.rotation;
        if(distance(q,entry.second)<1.e-10)return 34;
        moved.emplace(entry.first,q);
    }
    if(!physical.triggerButton("Sculptures · lecture/pause"))return 35;
    physical.step(1.f,false);
    if(!physical.publishLatest(error,sequence))return 36;
    for(const auto& entry:moved)
        if(distance(runtime->scene().instances.at(entry.first).transform.rotation,entry.second)>1.e-10)
            return 37;
    if(physical.setRotationPlaybackRate(std::numeric_limits<double>::quiet_NaN()) ||
       physical.setRotationPlaybackRate(2.01) || !physical.setRotationPlaybackRate(2.) ||
       !physical.triggerButton("Sculptures · lecture/pause"))return 38;
    physical.step(1.f,false);
    if(!physical.publishLatest(error,sequence))return 39;
    for(const auto& entry:moved)
        if(distance(runtime->scene().instances.at(entry.first).transform.rotation,entry.second)<1.e-10)
            return 40;
    if(!physical.setRotationPlaybackRate(1.))return 41;
    }
    // Test the legacy fallback separately from the explicit scene registry.
    scene.scene.extensions.erase(std::remove_if(scene.scene.extensions.begin(),scene.scene.extensions.end(),
        [](const auto& e){return e.id=="warp.scene-script" && e.version=="1.0";}),scene.scene.extensions.end());
    auto runtime=std::make_shared<cse::warp::scene::Runtime>();
    std::string error;
    if (!runtime->initialize(std::move(scene.scene),resources.catalog,error)) return 3;
    cse::warp::viewer::ScenePhysics physics(runtime);
    if (!physics.available() || physics.jointNames().size()!=2 || physics.scriptDescription().size()<5) return 4;
    const auto initial=physics.state();
    const auto original=initial.at(0).toObject();
    if (physics.configure(-1,1,1,0) || physics.configure(0,0,1,0) ||
        physics.configure(0,1,-1,0) || !physics.configure(0,0.5f,900,0)) return 8;
    const auto state=physics.state();
    if (physics.jointNames().size()!=2 || std::abs(state.at(0).toObject().value("speed_m_s").toDouble()-0.5)>1.e-6 ||
        state.at(0).toObject().value("force_n").toDouble()!=900) return 9;
    // Restore the authored speed before testing the end stops.
    if (!physics.configure(0,float(original.value("speed_m_s").toDouble()),
            float(original.value("force_n").toDouble()),float(original.value("resistance_n").toDouble()))) return 10;
    const auto revision=runtime->revision();
    int limits=0;
    physics.log=[&](const QString& s){ if (s.startsWith("Butée atteinte")) ++limits; };
    physics.toggle();
    for (int i=0;i<1000 && physics.moving();++i) physics.step(.04f);
    if (physics.moving() || limits!=2 || !runtime->applyPendingTransforms(error) ||
        runtime->revision()<=revision) return 5;
    physics.toggle();
    for (int i=0;i<1000 && physics.moving();++i) physics.step(.04f);
    if (physics.moving() || limits!=4 || !runtime->applyPendingTransforms(error)) return 6;
    physics.setTarget(0,.5f);
    for (int i=0;i<1000 && physics.moving();++i) physics.step(.04f);
    if (physics.moving() || !runtime->applyPendingTransforms(error)) return 7;
    std::cout << "V18 articulated scene physics passed\n";
    return 0;
}



#include "../app/scene_physics.h"
#include "object_scene_json.h"
#include "scene_resources.h"
#include <QCoreApplication>
#include <QJsonObject>
#include <cmath>
#include <iostream>

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    if (argc!=3) return 1;
    auto scene=cse::warp::scene::loadJsonScene(QString::fromLocal8Bit(argv[1]));
    auto resources=cse::warp::scene::loadResourcePack(QString::fromLocal8Bit(argv[2]));
    if (!scene || !resources) return 2;
    auto runtime=std::make_shared<cse::warp::scene::Runtime>();
    std::string error;
    if (!runtime->initialize(std::move(scene.scene),resources.catalog,error)) return 3;
    cse::warp::viewer::ScenePhysics physics(runtime);
    if (!physics.available() || physics.describe().size()!=2 || physics.scriptDescription().size()<5) return 4;
    const auto initial=physics.state();
    const auto original=initial.at(0).toObject();
    if (physics.configure(-1,1,1,0) || physics.configure(0,0,1,0) ||
        physics.configure(0,1,-1,0) || !physics.configure(0,0.5f,900,0)) return 8;
    const auto state=physics.state();
    if (state.size()!=2 || std::abs(state.at(0).toObject().value("speed_m_s").toDouble()-0.5)>1.e-6 ||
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


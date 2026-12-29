#include "scene_physics.h"
#include "pipeline_handoffs.h"
#include "../../engine/render/function_profile.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>

namespace cse::warp::viewer {
namespace {
QString eventName(physics::EventType type) {
    switch (type) {
    case physics::EventType::TransformChanged: return "Transformation";
    case physics::EventType::LimitReached: return "Butée atteinte";
    case physics::EventType::Blocked: return "Moteur bloqué";
    case physics::EventType::MotorChanged: return "Moteur";
    }
    return {};
}
}
ScenePhysics::ScenePhysics(std::shared_ptr<scene::Runtime> runtime) : runtime_(std::move(runtime)) {
    cse::warp::profile::Activity timing(cse::warp::profile::ActivityId::PhysicsScript);
    if (!runtime_) return;
    world_.setGravity({0,0,0});
    world_.setEventSink([this](const physics::Event& e) {
        if (log && e.type != physics::EventType::TransformChanged)
            log(eventName(e.type) + " · " + QString::fromStdString(e.objectId) + " · " + QString::number(e.value,'f',2));
    });
    for (const auto& entry : runtime_->scene().instances) {
        const auto asset=runtime_->scene().assets.find(entry.second.asset);
        if (asset == runtime_->scene().assets.end()) continue;
        for (const auto& extension : asset->second.extensions) {
            if (extension.id != "warp.articulation" || extension.version != "1.0") continue;
            const auto data=QJsonDocument::fromJson(QByteArray::fromStdString(extension.dataJson)).object();
            for (const auto& value : data.value("joints").toArray()) {
                const auto j=value.toObject();
                if (j.value("type").toString() != "prismatic") continue;
                const auto part=j.value("partId").toString().toStdString();
                const auto limits=j.value("limitsMeters").toArray(), axis=j.value("axisLocal").toArray();
                if (part.empty() || limits.size()!=2 || axis.size()!=3 ||
                    std::none_of(asset->second.parts.begin(),asset->second.parts.end(),[&](const auto& p){return p.id==part;})) continue;
                const float lo=float(limits[0].toDouble()), hi=float(limits[1].toDouble());
                physics::Vec3 a{float(axis[0].toDouble()),float(axis[1].toDouble()),float(axis[2].toDouble())};
                const float length=std::sqrt(a.x*a.x+a.y*a.y+a.z*a.z);
                if (!std::isfinite(lo) || !std::isfinite(hi) || lo>0 || hi<0 || !std::isfinite(length) || !(length>0)) continue;
                a=a*(1.f/length);
                Joint joint{entry.first,part,entry.first+"/"+part,entry.first+"/"+part+"/rail",a,lo,hi,0};
                if (!world_.addBody({joint.body,{}, {}, {},1200,physics::BodyMode::Kinematic})) continue;
                physics::SliderConstraint slider;
                slider.id=joint.slider; slider.bodyId=joint.body; slider.axis=a;
                slider.minOffset=lo; slider.maxOffset=hi; slider.offset=slider.target=0;
                slider.maxSpeed=std::max(hi-lo,.1f)/30.f; slider.motorForce=800;
                if (world_.addSlider(slider)) {
                    joint.sliderIndex=world_.sliders().size()-1;
                    joints_.push_back(std::move(joint));
                }
            }
        }
    }
    std::sort(joints_.begin(),joints_.end(),[](const auto& a,const auto& b){return a.body<b.body;});
}
bool ScenePhysics::moving() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return movingUnlocked();
}
bool ScenePhysics::movingUnlocked() const {
    if (!enabled_) return false;
    const auto& sliders=world_.sliders();
    for (const auto& j:joints_) if (sliders[j.sliderIndex].motor==physics::MotorState::Enabled) return true;
    return false;
}
void ScenePhysics::setEnabled(bool value) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const bool wasMoving=movingUnlocked();
    enabled_=value;
    if(!wasMoving && movingUnlocked())movementStart_=std::chrono::steady_clock::now();
    movementWake_.notify_all();
}
std::chrono::steady_clock::time_point ScenePhysics::waitForMovement(const std::atomic<bool>& stopping) {
    std::unique_lock<std::recursive_mutex> lock(mutex_);
    movementWake_.wait(lock,[&]{return stopping.load() || movingUnlocked();});
    return movementStart_;
}
void ScenePhysics::wakeRunner() {
    // Synchronize with the wait predicate to avoid a lost shutdown wakeup.
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    movementWake_.notify_all();
}
void ScenePhysics::toggle() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!enabled_) return;
    open_=!open_;
    if (log) log(open_ ? "Script verrière · commande ouvrir" : "Script verrière · commande fermer");
    for (int i=0;i<int(joints_.size());++i) setTarget(i,open_ ? 1.f : 0.f);
}
void ScenePhysics::setTarget(int index, float fraction) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!enabled_ || !std::isfinite(fraction) || index<0 || index>=int(joints_.size())) return;
    const bool wasMoving=movingUnlocked();
    const auto& j=joints_[size_t(index)];
    const float target=j.maximum+(j.minimum-j.maximum)*std::clamp(fraction,0.f,1.f);
    world_.setTarget(j.slider,target); world_.enableMotor(j.slider,true);
    if(!wasMoving && movingUnlocked()) {
        movementStart_=std::chrono::steady_clock::now();
        movementWake_.notify_all();
    }
}
bool ScenePhysics::configure(int index, float speed, float force, float resistance) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (index<0 || index>=int(joints_.size())) return false;
    return world_.configureSlider(joints_[size_t(index)].slider,speed,force,resistance);
}
void ScenePhysics::step(float seconds,bool queueToScene) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    cse::warp::profile::Activity timing(cse::warp::profile::ActivityId::Physics);
    if (!enabled_) return;
    const auto start=profiling_ ? PipelineHandoffs::Clock::now() : PipelineHandoffs::Clock::time_point{};
    world_.step(seconds);
    bool changed=false;
    const auto& sliders=world_.sliders();
    for (auto& j:joints_) {
        const auto& s=sliders[j.sliderIndex];
        if (std::abs(s.offset-j.last)<1.e-6f) continue;
        j.last=s.offset;
        changed=true;
        j.revision=sequence_+1;
        if(queueToScene)runtime_->queuePartOffset(j.instance,j.part,
            {j.axis.x*j.last,j.axis.y*j.last,j.axis.z*j.last});
    }
    if(changed)++sequence_;
    if(profiling_) {
        const double ms=std::chrono::duration<double,std::milli>(PipelineHandoffs::Clock::now()-start).count();
        ++profileSteps_; profileWorkMs_+=ms; profileMaxMs_=std::max(profileMaxMs_,ms);
    }
}
void ScenePhysics::setProfiling(bool enabled) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if(profiling_==enabled)return;
    profiling_=enabled; profileSteps_=0; profileWorkMs_=profileMaxMs_=0;
}
bool ScenePhysics::publishLatest(std::string& error,std::uint64_t& sequence,PipelineHandoffs* trace) {
    std::vector<Joint> poses;
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        sequence=sequence_;
        if(trace && trace->enabled && profiling_) {
            trace->physicsObserved=true; trace->physicsSteps=profileSteps_;
            trace->physicsWorkMs=profileWorkMs_; trace->physicsMaxStepMs=profileMaxMs_;
            profileSteps_=0; profileWorkMs_=profileMaxMs_=0;
        }
        if(sequence!=publishedSequence_)
            for(const auto& joint:joints_)
                if(joint.revision>publishedSequence_)poses.push_back(joint);
    }
    // Scene updates may be expensive. The physics thread does not wait for them.
    if(!runtime_) { error="Scene physique absente";return false; }
    for(const auto& j:poses) {
        if(!runtime_->queuePartOffset(j.instance,j.part,
            {j.axis.x*j.last,j.axis.y*j.last,j.axis.z*j.last})) {
            error="Position physique invalide";return false;
        }
    }
    if(!runtime_->applyPendingTransforms(error))return false;
    publishedSequence_=sequence;
    return true;
}
QJsonArray ScenePhysics::state() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    QJsonArray result;
    for (const auto& j:joints_) {
        const auto* slider=world_.slider(j.slider);
        if (!slider) continue;
        result.append(QJsonObject{{"id",QString::fromStdString(j.body)},
            {"part",QString::fromStdString(j.part)},{"offset_m",slider->offset},
            {"target_m",slider->target},{"min_m",j.minimum},{"max_m",j.maximum},
            {"speed_m_s",slider->maxSpeed},{"force_n",slider->motorForce},{"resistance_n",slider->resistance}});
    }
    return result;
}
QStringList ScenePhysics::describe() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    QStringList rows;
    for (const auto& j:joints_) {
        const auto* s=world_.slider(j.slider);
        if (!s) continue;
        rows << QString("%1 · %2 m · cible %3 m · course [%4, %5]")
            .arg(QString::fromStdString(j.part)).arg(s->offset,0,'f',2).arg(s->target,0,'f',2)
            .arg(j.minimum,0,'f',2).arg(j.maximum,0,'f',2);
    }
    return rows;
}
QStringList ScenePhysics::scriptDescription() const {
    QStringList result;
    if (!runtime_) return result;
    for (const auto& entry:runtime_->scene().assets) for (const auto& ext:entry.second.extensions) {
        if (ext.id!="warp.articulation" || ext.version!="1.0") continue;
        const auto data=QJsonDocument::fromJson(QByteArray::fromStdString(ext.dataJson)).object();
        const auto policy=data.value("actuatorPolicy").toObject();
        result << QString("Commande · %1").arg(policy.value("controlOwner").toString("scene-script"));
        for (const auto& v:data.value("joints").toArray()) {
            const auto joint=v.toObject();
            if (joint.value("type").toString()!="prismatic") continue;
            result << QString("Articulation · %1").arg(joint.value("partId").toString());
            for (const auto& stop:joint.value("endStops").toArray()) {
                const auto o=stop.toObject();
                result << QString("Butée %1 m → %2").arg(o.value("positionMeters").toDouble(),0,'f',2)
                    .arg(o.value("event").toString());
            }
        }
    }
    return result;
}
} // namespace cse::warp::viewer


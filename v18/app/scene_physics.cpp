#include "scene_physics.h"
#include "pipeline_handoffs.h"
#include "../../engine/render/function_profile.h"
#include "../../engine/scene/scene_script.h"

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
    world_.setGravity({0,-9.81f,0});
    world_.setEventSink([this](const physics::Event& e) {
        if(e.type==physics::EventType::LimitReached)pendingLimits_.emplace_back(e.objectId,e.value);
        if (log && e.type != physics::EventType::TransformChanged)
            log(eventName(e.type) + " · " + QString::fromStdString(e.objectId) + " · " + QString::number(e.value,'f',2));
    });
    bool explicitActors=false;
    QJsonArray actors;
    for(const auto& ext:runtime_->scene().extensions) {
        if(ext.id!="warp.scene-script" || ext.version!="1.0")continue;
        const auto data=QJsonDocument::fromJson(QByteArray::fromStdString(ext.dataJson)).object();
        if(!data.contains("actors"))continue;
        const bool duplicate=explicitActors;
        explicitActors=true;
        const auto list=data.value("actors");
        if(!list.isArray() || list.toArray().size()>4096 || duplicate) {
            sceneWarnings_ << "Registre des objets physiques invalide";
            actors=QJsonArray{};
            break;
        }
        actors=list.toArray();
    }
    const auto registerJoint=[&](const std::string& id,const std::string& part,const QJsonObject& j) {
        const auto instance=runtime_->scene().instances.find(id);
        if(instance==runtime_->scene().instances.end() || part.empty())return false;
        const auto asset=runtime_->scene().assets.find(instance->second.asset);
        if(asset==runtime_->scene().assets.end() ||
           std::none_of(asset->second.parts.begin(),asset->second.parts.end(),[&](const auto& p){return p.id==part;}))return false;
        const auto limits=j.value("limitsMeters").toArray(), axis=j.value("axisLocal").toArray();
        if(limits.size()!=2 || axis.size()!=3 || !limits[0].isDouble() || !limits[1].isDouble())return false;
        for(const auto& v:axis)if(!v.isDouble())return false;
        const float lo=float(limits[0].toDouble()),hi=float(limits[1].toDouble());
        physics::Vec3 a{float(axis[0].toDouble()),float(axis[1].toDouble()),float(axis[2].toDouble())};
        const float length=std::sqrt(a.x*a.x+a.y*a.y+a.z*a.z);
        if(!std::isfinite(lo) || !std::isfinite(hi) || lo>0 || hi<0 || !(lo<hi) ||
           !std::isfinite(length) || !(length>1.e-8f))return false;
        if(std::any_of(joints_.begin(),joints_.end(),[&](const auto& q){return q.instance==id && q.part==part;}))return false;
        a=a*(1.f/length);
        Joint joint{id,part,id+"/"+part,id+"/"+part+"/rail",a,lo,hi,0};
        if(!world_.addBody({joint.body,{}, {}, {},1200,physics::BodyMode::Kinematic}))return false;
        physics::SliderConstraint slider;
        slider.id=joint.slider;slider.bodyId=joint.body;slider.axis=a;
        slider.minOffset=lo;slider.maxOffset=hi;slider.offset=slider.target=0;
        slider.maxSpeed=std::max(hi-lo,.1f)/30.f;slider.motorForce=800;
        if(!world_.addSlider(slider))return false;
        joint.sliderIndex=world_.sliders().size()-1;
        joints_.push_back(std::move(joint));
        return true;
    };
    const auto registerRigid=[&](const std::string& id,const QJsonObject& o) {
            const auto instance=runtime_->scene().instances.find(id);
            if(instance==runtime_->scene().instances.end())return false;
            
            bool valid=instance->second.parent.empty();
            const auto number=[&](const char* key,float fallback,float lo,float hi) {
                const auto v=o.value(QLatin1String(key));
                if(v.isUndefined())return fallback;
                const double n=v.toDouble();
                if(!v.isDouble() || !std::isfinite(n) || n<lo || n>hi){valid=false;return fallback;}
                return float(n);
            };
            const auto vector=[&](const char* key,physics::Vec3 fallback) {
                const auto v=o.value(QLatin1String(key));
                if(v.isUndefined())return fallback;
                const auto a=v.toArray();
                if(a.size()!=3){valid=false;return fallback;}
                float out[3]{};
                for(int i=0;i<3;++i) {
                    const double n=a[i].toDouble();
                    if(!a[i].isDouble() || !std::isfinite(n) || std::abs(n)>10000){valid=false;return fallback;}
                    out[i]=float(n);
                }
                return physics::Vec3{out[0],out[1],out[2]};
            };
            physics::Body b;
            b.id="rigid/"+id;
            const auto& t=instance->second.transform;
            b.transform.position={float(t.translation.x),float(t.translation.y),float(t.translation.z)};
            b.orientation={float(t.rotation.x),float(t.rotation.y),float(t.rotation.z),float(t.rotation.w)};
            const auto mode=o.value("mode").toString("static");
            if(mode=="dynamic")b.mode=physics::BodyMode::Dynamic;
            else if(mode=="static")b.mode=physics::BodyMode::Static;
            else valid=false;
            const auto shape=o.value("shape").toString();
            if(shape=="sphere"){b.shape=physics::Shape::Sphere;b.radius=number("radiusMeters",0,0,10000);}
            else if(shape=="plane"){b.shape=physics::Shape::Plane;b.planeNormal=vector("normal",{0,1,0});}
            else valid=false;
            b.mass=number("massKg",1,.001f,1000000);
            b.restitution=number("restitution",.1f,0,1);
            b.friction=number("friction",.5f,0,2);
            b.velocity=vector("velocity",{});b.angularVelocity=vector("angularVelocity",{});
            if(!valid || !world_.addBody(b)) {
                sceneWarnings_ << "Corps invalide · "+QString::fromStdString(id);
                return false;
            }
            rigid_.push_back({b.id,id,t,0,b.mode==physics::BodyMode::Dynamic});
            return true;
    };
    const auto registerRotation=[&](const QJsonObject& o) {
        const auto id=o.value("instance").toString().toStdString();
        const auto it=runtime_->scene().instances.find(id);
        const auto axis=o.value("axisLocal").toArray();
        const auto amp=o.value("amplitudeDegrees"),period=o.value("periodSeconds");
        const auto phase=o.value("phaseDegrees"),control=o.value("control");
        bool valid=it!=runtime_->scene().instances.end() && axis.size()==3 &&
            amp.isDouble() && period.isDouble() &&
            (phase.isUndefined() || phase.isDouble()) &&
            (control.isUndefined() || control.isString());
        for(const auto& a:axis)valid=valid && a.isDouble();
        const auto group=control.toString().toStdString();
        valid=valid && group.size()<=80 &&
            std::none_of(rotationTracks_.begin(),rotationTracks_.end(),
                [&](const auto& t){return t.instance==id;}) &&
            std::none_of(rigid_.begin(),rigid_.end(),[&](const auto& t){return t.instance==id;});
        scene::RotationTrack track;
        if(valid)valid=scene::initializeRotationTrack(track,id,it->second.transform,
            {axis[0].toDouble(),axis[1].toDouble(),axis[2].toDouble()},
            amp.toDouble()*scene::rotationPi/180.,period.toDouble(),
            phase.toDouble(0.)*scene::rotationPi/180.);
        if(!valid)return false;
        track.control=group;rotationTracks_.push_back(std::move(track));return true;
    };
    if(explicitActors) {
        for(const auto& value:actors) {
            const auto actor=value.toObject();
            const auto type=actor.value("type").toString();
            const auto id=actor.value("instance").toString().toStdString();
            bool ok=false;
            if(type=="rotation")ok=registerRotation(actor);
            else if(type=="prismatic")ok=registerJoint(id,actor.value("part").toString().toStdString(),actor);
            else if(type=="rigid") {
                const bool ownsTransform=std::any_of(rotationTracks_.begin(),rotationTracks_.end(),
                    [&](const auto& t){return t.instance==id;});
                ok=!ownsTransform && registerRigid(id,actor);
            }
            if(!ok)sceneWarnings_ << "Objet physique invalide · "+QString::fromStdString(id);
        }
    } else {
        // Compatibility with V18.055 scenes without an explicit registry.
        for(const auto& entry:runtime_->scene().instances) {
            const auto asset=runtime_->scene().assets.find(entry.second.asset);
            if(asset!=runtime_->scene().assets.end())for(const auto& ext:asset->second.extensions) {
                if(ext.id!="warp.articulation" || ext.version!="1.0")continue;
                const auto data=QJsonDocument::fromJson(QByteArray::fromStdString(ext.dataJson)).object();
                for(const auto& v:data.value("joints").toArray()) {
                    const auto j=v.toObject();
                    if(j.value("type").toString()=="prismatic")
                        registerJoint(entry.first,j.value("partId").toString().toStdString(),j);
                }
            }
            for(const auto& ext:entry.second.extensions) {
                if(ext.id!="warp.rigid-body" || ext.version!="1.0")continue;
                registerRigid(entry.first,QJsonDocument::fromJson(QByteArray::fromStdString(ext.dataJson)).object());
            }
        }
        for(const auto& ext:runtime_->scene().extensions) {
            if(ext.id!="warp.scene-script" || ext.version!="1.0")continue;
            const auto data=QJsonDocument::fromJson(QByteArray::fromStdString(ext.dataJson)).object();
            const auto tracks=data.value("rotationTracks").toArray();
            if(tracks.size()>4096)sceneWarnings_ << "Rotation script ignoré · plus de 4096 pistes";
            else for(const auto& v:tracks)if(!registerRotation(v.toObject()))
                sceneWarnings_ << "Piste de rotation invalide";
        }
    }
    legacyToggle_=!explicitActors && !joints_.empty();
    std::sort(joints_.begin(),joints_.end(),[](const auto& a,const auto& b){return a.body<b.body;});
    std::sort(rigid_.begin(),rigid_.end(),[](const auto& a,const auto& b){return a.instance<b.instance;});
    const auto jointIndex=[this](const QString& instance,const QString& part)->size_t {
        for(size_t i=0;i<joints_.size();++i)
            if(joints_[i].instance==instance.toStdString() && joints_[i].part==part.toStdString())return i;
        return joints_.size();
    };
    for(const auto& ext:runtime_->scene().extensions) {
        if(ext.id!="warp.scene-script" || ext.version!="1.0")continue;
        const auto data=QJsonDocument::fromJson(QByteArray::fromStdString(ext.dataJson)).object();
        const auto entries=data.value("rules").toArray();
        if(entries.size()>256){sceneWarnings_ << "Script ignoré · plus de 256 règles";continue;}
        for(const auto& value:entries) {
            const auto o=value.toObject();
            Rule rule;
            rule.target=jointIndex(o.value("instance").toString(),o.value("part").toString());
            bool valid=rule.target<joints_.size();
            const auto on=o.value("on").toString();
            if(on=="start")rule.trigger=Trigger::Start;
            else if(on=="key") {
                rule.trigger=Trigger::Key;
                const auto key=o.value("key").toString().toUpper();
                const auto ch=key.size()==1?key.at(0).unicode():ushort(0);
                valid=valid && ((ch>='A' && ch<='Z') || (ch>='0' && ch<='9')) && !QString("RZQSD").contains(key);
                rule.name=key.toStdString();
            } else if(on=="button") {
                rule.trigger=Trigger::Button;rule.name=o.value("button").toString().toStdString();
                valid=valid && !rule.name.empty() && rule.name.size()<=80;
            } else if(on=="hour") {
                rule.trigger=Trigger::Hour;rule.hour=o.value("hour").toDouble(-1);
                valid=valid && std::isfinite(rule.hour) && rule.hour>=0 && rule.hour<24;
            } else if(on=="limit") {
                rule.trigger=Trigger::Limit;
                rule.source=jointIndex(o.value("sourceInstance").toString(),o.value("sourcePart").toString());
                const auto limit=o.value("limit").toString();
                rule.maximum=limit=="maximum";
                valid=valid && rule.source<joints_.size() && (limit=="minimum" || limit=="maximum");
                if(rule.source<joints_.size())rule.name=joints_[rule.source].body;
            } else valid=false;
            const auto action=o.value("action").toString();
            rule.toggle=action=="toggle";
            rule.fraction=float(o.value("value").toDouble(-1));
            valid=valid && (rule.toggle || (action=="set" && std::isfinite(rule.fraction) &&
                rule.fraction>=0 && rule.fraction<=1));
            if(valid)rules_.push_back(std::move(rule));
            else sceneWarnings_ << "Règle de script invalide";
        }
    }
    if(!rigid_.empty() || !rotationTracks_.empty())movementStart_=std::chrono::steady_clock::now();
    dispatchRules(Trigger::Start);
}
bool ScenePhysics::moving() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return movingUnlocked();
}
bool ScenePhysics::hasRotationTracks() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return !rotationTracks_.empty();
}
bool ScenePhysics::setRotationPlaybackRate(double rate) {
    if(!scene::validRotationPlaybackRate(rate))return false;
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    rotationPlaybackRate_=rate;
    return true;
}
bool ScenePhysics::movingUnlocked() const {
    if (!enabled_) return false;
    if(world_.hasActiveBodies())return true;
    for(const auto& t:rotationTracks_)if(t.playing && t.amplitude!=0.)return true;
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
    if (!enabled_ || !legacyToggle_) return;
    open_=!open_;
    if (log) log(open_ ? "Script verrière · commande ouvrir" : "Script verrière · commande fermer");
    for (int i=0;i<int(joints_.size());++i) setTarget(i,open_ ? 1.f : 0.f);
}
bool ScenePhysics::dispatchRules(Trigger trigger,const std::string& name,double value) {
    if(!enabled_)return false;
    bool matched=false;
    for(const auto& rule:rules_) {
        if(rule.trigger!=trigger)continue;
        if((trigger==Trigger::Key || trigger==Trigger::Button || trigger==Trigger::Limit) && rule.name!=name)continue;
        if(trigger==Trigger::Hour && !scene::crossesHour(lastHour_,value,rule.hour))continue;
        if(trigger==Trigger::Limit) {
            const auto& source=joints_[rule.source];
            const float limit=rule.maximum?source.maximum:source.minimum;
            if(std::abs(value-limit)>1.e-4)continue;
        }
        const auto& joint=joints_[rule.target];
        const auto* slider=world_.slider(joint.slider);
        if(!slider)continue;
        float fraction=rule.fraction;
        if(rule.toggle)fraction=slider->target<(joint.minimum+joint.maximum)*.5f?0.f:1.f;
        setTarget(int(rule.target),fraction);
        matched=true;
    }
    return matched;
}
bool ScenePhysics::triggerKey(const QString& key) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return dispatchRules(Trigger::Key,key.toUpper().toStdString());
}
bool ScenePhysics::triggerButton(const QString& name) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if(!enabled_)return false;
    const bool wasMoving=movingUnlocked();
    const auto group=name.toStdString();
    bool matched=dispatchRules(Trigger::Button,group);
    // A named control pauses and resumes all tracks in the group together.
    bool play=false;
    for(const auto& t:rotationTracks_)if(!group.empty() && t.control==group) {
        play=!t.playing;matched=true;break;
    }
    if(!group.empty())for(auto& t:rotationTracks_)if(t.control==group)t.playing=play;
    if(!wasMoving && movingUnlocked()) {
        movementStart_=std::chrono::steady_clock::now();
        movementWake_.notify_all();
    }
    return matched;
}
QStringList ScenePhysics::scriptKeys() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    QStringList keys;
    for(const auto& r:rules_)if(r.trigger==Trigger::Key && !keys.contains(QString::fromStdString(r.name)))
        keys << QString::fromStdString(r.name);
    return keys;
}
QStringList ScenePhysics::scriptButtons() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    QStringList buttons;
    for(const auto& r:rules_)if(r.trigger==Trigger::Button && !buttons.contains(QString::fromStdString(r.name)))
        buttons << QString::fromStdString(r.name);
    for(const auto& t:rotationTracks_) {
        const auto name=QString::fromStdString(t.control);
        if(!name.isEmpty() && !buttons.contains(name))buttons << name;
    }
    return buttons;
}
void ScenePhysics::setSceneHour(double hour) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if(!std::isfinite(hour) || hour<0 || hour>=24)return;
    if(lastHour_>=0)dispatchRules(Trigger::Hour,{},hour);
    lastHour_=hour;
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
    if (!enabled_ || !std::isfinite(seconds) || seconds<=0.f) return;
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
    const double rotationSeconds=double(seconds)*rotationPlaybackRate_;
    for(auto& track:rotationTracks_) {
        if(!scene::advanceRotationTrack(track,rotationSeconds))continue;
        track.revision=sequence_+1;changed=true;
        if(queueToScene)runtime_->queueTransform(track.instance,track.pose);
    }
    for(auto& binding:rigid_) {
        if(!binding.dynamic)continue;
        const auto* body=world_.body(binding.body);
        if(!body)continue;
        const auto& p=body->transform.position;const auto& q=body->orientation;
        auto& t=binding.pose;
        const double delta=std::abs(t.translation.x-p.x)+std::abs(t.translation.y-p.y)+std::abs(t.translation.z-p.z)+
            std::abs(t.rotation.x-q.x)+std::abs(t.rotation.y-q.y)+std::abs(t.rotation.z-q.z)+std::abs(t.rotation.w-q.w);
        if(delta<1.e-7)continue;
        t.translation={p.x,p.y,p.z};t.rotation={q.x,q.y,q.z,q.w};
        binding.revision=sequence_+1;changed=true;
        if(queueToScene)runtime_->queueTransform(binding.instance,t);
    }
    if(changed)++sequence_;
    auto limits=std::move(pendingLimits_);pendingLimits_.clear();
    for(const auto& event:limits)dispatchRules(Trigger::Limit,event.first,event.second);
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
    std::vector<RigidBinding> rigidPoses;
    std::vector<scene::RotationTrack> rotationPoses;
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
        if(sequence!=publishedSequence_)
            for(const auto& body:rigid_)
                if(body.revision>publishedSequence_)rigidPoses.push_back(body);
        if(sequence!=publishedSequence_)
            for(const auto& track:rotationTracks_)
                if(track.revision>publishedSequence_)rotationPoses.push_back(track);
    }
    // Scene updates may be expensive. The physics thread does not wait for them.
    if(!runtime_) { error="Scene physique absente";return false; }
    for(const auto& j:poses) {
        if(!runtime_->queuePartOffset(j.instance,j.part,
            {j.axis.x*j.last,j.axis.y*j.last,j.axis.z*j.last})) {
            error="Position physique invalide";return false;
        }
    }
    for(const auto& body:rigidPoses)
        if(!runtime_->queueTransform(body.instance,body.pose)){error="Transformation physique invalide";return false;}
    for(const auto& track:rotationPoses)
        if(!runtime_->queueTransform(track.instance,track.pose)){error="Rotation de script invalide";return false;}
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
        result.append(QJsonObject{{"type","prismatic"},{"instance",QString::fromStdString(j.instance)},
            {"id",QString::fromStdString(j.body)},{"part",QString::fromStdString(j.part)},
            {"axisLocal",QJsonArray{j.axis.x,j.axis.y,j.axis.z}},{"offset_m",slider->offset},
            {"target_m",slider->target},{"min_m",j.minimum},{"max_m",j.maximum},
            {"speed_m_s",slider->maxSpeed},{"force_n",slider->motorForce},{"resistance_n",slider->resistance}});
    }
    for(const auto& t:rotationTracks_)
        result.append(QJsonObject{{"type","rotation"},{"instance",QString::fromStdString(t.instance)},
            {"id",QString::fromStdString(t.instance)},{"axisLocal",QJsonArray{t.axis.x,t.axis.y,t.axis.z}},
            {"angle_deg",t.angle*180./scene::rotationPi},{"playing",t.playing},{"period_s",t.period},
            {"playback_rate",rotationPlaybackRate_},
            {"control",QString::fromStdString(t.control)}});
    for(const auto& b:rigid_)
        result.append(QJsonObject{{"type","rigid"},{"instance",QString::fromStdString(b.instance)},
            {"id",QString::fromStdString(b.instance)},
            {"dynamic",b.dynamic},{"position_m",QJsonArray{b.pose.translation.x,b.pose.translation.y,b.pose.translation.z}}});
    return result;
}
QStringList ScenePhysics::jointNames() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    QStringList names;
    for(const auto& j:joints_)names << QString::fromStdString(j.body);
    return names;
}
QStringList ScenePhysics::describe() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    QStringList rows;
    const auto axisText=[](double x,double y,double z) {
        return QString("(%1, %2, %3)").arg(x,0,'g',3).arg(y,0,'g',3).arg(z,0,'g',3);
    };
    for (const auto& j:joints_) {
        const auto* slider=world_.slider(j.slider);
        if (!slider) continue;
        rows << QString("%1 · translation · axe %2 · %3 m · cible %4 m · course [%5, %6]")
            .arg(QString::fromStdString(j.body),axisText(j.axis.x,j.axis.y,j.axis.z))
            .arg(slider->offset,0,'f',2).arg(slider->target,0,'f',2)
            .arg(j.minimum,0,'f',2).arg(j.maximum,0,'f',2);
    }
    for(const auto& t:rotationTracks_)
        rows << QString("%1 · rotation · axe %2 · %3° · %4 s · %5")
            .arg(QString::fromStdString(t.instance),axisText(t.axis.x,t.axis.y,t.axis.z))
            .arg(t.angle*180./scene::rotationPi,0,'f',2).arg(t.period,0,'f',1)
            .arg(t.playing && enabled_ ? "lecture" : "pause");
    for(const auto& b:rigid_)
        rows << QString("%1 · %2 · position (%3, %4, %5) m")
            .arg(QString::fromStdString(b.instance)).arg(b.dynamic ? "corps dynamique" : "corps fixe")
            .arg(b.pose.translation.x,0,'f',2).arg(b.pose.translation.y,0,'f',2)
            .arg(b.pose.translation.z,0,'f',2);
    return rows;
}
QStringList ScenePhysics::scriptDescription() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    QStringList result;
    result << QString("Objets enregistrés · %1").arg(qulonglong(joints_.size()+rotationTracks_.size()+rigid_.size()));
    for(const auto& j:joints_) {
        result << "Articulation · "+QString::fromStdString(j.body);
        result << QString("Course · %1 à %2 m").arg(j.minimum,0,'f',2).arg(j.maximum,0,'f',2);
    }
    for(const auto& t:rotationTracks_)
        result << "Rotation · "+QString::fromStdString(t.instance);
    for(const auto& b:rigid_)
        result << "Corps · "+QString::fromStdString(b.instance);
    if(!rules_.empty())result << QString("Règles de commande · %1").arg(qulonglong(rules_.size()));
    for(const auto& name:scriptButtons())result << "Commande · "+name;
    result.append(sceneWarnings_);
    return result;
}
} // namespace cse::warp::viewer

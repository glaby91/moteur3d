#include "verriere_worker.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace warp::physics {

VerriereWorker::VerriereWorker():thread_([this]{run();}){}

VerriereWorker::~VerriereWorker(){
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_=true;
    }
    wake_.notify_one();
    if(thread_.joinable())thread_.join();
}

bool VerriereWorker::configure(const std::array<std::string,2>& objectIds,
                               const std::array<std::string,2>& sliderIds,
                               const std::array<float,2>& openOffsets){
    std::lock_guard<std::mutex> lock(mutex_);
    configured_=false;
    world_=World{};
    objectIds_=objectIds;
    sliderIds_=sliderIds;
    openOffsets_=openOffsets;
    limitEvents_={{false,false}};
    targetOpen_=false;
    world_.setGravity({0,0,0});
    world_.setEventSink([this](const Event& event){
        if(event.type!=EventType::LimitReached)return;
        for(size_t i=0;i<objectIds_.size();++i)
            if(event.objectId==objectIds_[i])limitEvents_[i]=true;
    });
    for(size_t i=0;i<objectIds_.size();++i){
        const float distance=std::abs(openOffsets_[i]);
        if(objectIds_[i].empty()||sliderIds_[i].empty()||
           !std::isfinite(openOffsets_[i])||distance<.05f)return false;
        if(!world_.addBody({objectIds_[i],{}, {}, {},1200.f,BodyMode::Kinematic})||
           !world_.addSlider({sliderIds_[i],objectIds_[i],{0,0,-1},
                              openOffsets_[i],0.f,0.f,0.f,distance/30.f,
                              800.f,0.f,8.f}))return false;
    }
    configured_=true;
    wake_.notify_one();
    return true;
}

bool VerriereWorker::toggleTarget(){
    std::lock_guard<std::mutex> lock(mutex_);
    if(!configured_||!enabled_)return false;
    targetOpen_=!targetOpen_;
    limitEvents_={{false,false}};
    for(size_t i=0;i<sliderIds_.size();++i){
        const float target=targetOpen_?openOffsets_[i]:0.f;
        if(!world_.setTarget(sliderIds_[i],target)||
           !world_.enableMotor(sliderIds_[i],true))return false;
    }
    wake_.notify_one();
    return true;
}

bool VerriereWorker::setEnabled(bool enabled){
    std::lock_guard<std::mutex> lock(mutex_);
    if(!configured_){enabled_=enabled;return true;}
    enabled_=enabled;
    for(size_t i=0;i<sliderIds_.size();++i){
        const auto* slider=world_.slider(sliderIds_[i]);
        const float target=targetOpen_?openOffsets_[i]:0.f;
        const bool needsMotion=slider&&std::abs(slider->offset-target)>.005f;
        if(!world_.enableMotor(sliderIds_[i],enabled&&needsMotion))return false;
    }
    wake_.notify_one();
    return true;
}

VerriereSnapshot VerriereWorker::snapshot() const{
    std::lock_guard<std::mutex> lock(mutex_);
    VerriereSnapshot out;
    out.configured=configured_;
    out.enabled=enabled_;
    out.targetOpen=targetOpen_;
    for(size_t i=0;i<sliderIds_.size();++i){
        const auto* slider=world_.slider(sliderIds_[i]);
        if(!slider)continue;
        out.offsets[i]=slider->offset;
        out.motors[i]=slider->motor;
        out.atLimit[i]=limitEvents_[i]&&slider->motor==MotorState::AtLimit;
        out.moving=out.moving||slider->motor==MotorState::Enabled;
    }
    return out;
}

void VerriereWorker::run(){
    using clock=std::chrono::steady_clock;
    auto previous=clock::now();
    std::unique_lock<std::mutex> lock(mutex_);
    while(!stopping_){
        wake_.wait_for(lock,std::chrono::milliseconds(16),[this]{return stopping_;});
        if(stopping_)break;
        const auto now=clock::now();
        const float dt=std::clamp(std::chrono::duration<float>(now-previous).count(),0.f,.05f);
        previous=now;
        if(!configured_||!enabled_)continue;
        bool moving=false;
        for(const auto& id:sliderIds_){
            const auto* slider=world_.slider(id);
            moving=moving||(slider&&slider->motor==MotorState::Enabled);
        }
        if(moving)world_.step(dt);
    }
}

} // namespace warp::physics

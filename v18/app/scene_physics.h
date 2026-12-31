#pragma once

#include "../../engine/physics/physics_core.h"
#include "../../engine/scene/object_scene_runtime.h"
#include "../../engine/scene/scene_rotation_script.h"
#include <QJsonArray>
#include <QString>
#include <QStringList>
#include <functional>
#include <cstdint>
#include <cstddef>
#include <mutex>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <vector>

namespace cse::warp::viewer {
struct PipelineHandoffs;

// Discovers scene-script actors and executes their native motion.
class ScenePhysics final {
public:
    explicit ScenePhysics(std::shared_ptr<scene::Runtime> runtime);
    bool available() const { return !joints_.empty() || !rigid_.empty() || !rotationTracks_.empty(); }
    bool legacyToggleAvailable() const { return legacyToggle_; }
    bool hasRotationTracks() const;
    bool setRotationPlaybackRate(double rate);
    bool moving() const;
    bool enabled() const { std::lock_guard<std::recursive_mutex> lock(mutex_); return enabled_; }
    void setEnabled(bool value);
    void toggle();
    bool triggerKey(const QString& key);
    bool triggerButton(const QString& name);
    QStringList scriptKeys() const;
    QStringList scriptButtons() const;
    void setSceneHour(double hour);
    void setTarget(int joint, float fraction);
    bool configure(int joint, float speed, float force, float resistance);
    void step(float seconds,bool queueToScene=true);
    void setProfiling(bool enabled);
    std::chrono::steady_clock::time_point waitForMovement(const std::atomic<bool>& stopping);
    void wakeRunner();
    // Publish a coherent pose and the physics sequence represented by it.
    bool publishLatest(std::string& error,std::uint64_t& sequence,PipelineHandoffs* trace=nullptr);
    QJsonArray state() const;
    QStringList describe() const;
    QStringList jointNames() const;
    QStringList scriptDescription() const;
    std::function<void(const QString&)> log;
private:
    bool movingUnlocked() const;
    enum class Trigger { Start, Key, Button, Hour, Limit };
    struct Rule {
        Trigger trigger=Trigger::Start;
        std::string name;
        double hour=0;
        size_t target=0,source=0;
        bool toggle=false,maximum=false;
        float fraction=0;
    };
    bool dispatchRules(Trigger trigger,const std::string& name={},double value=0);
    struct RigidBinding {
        std::string body,instance;
        scene::Transform pose;
        std::uint64_t revision=0;
        bool dynamic=true;
    };
    struct Joint {
        std::string instance, part, body, slider;
        physics::Vec3 axis;
        float minimum=0, maximum=0, last=0;
        std::uint64_t revision=0;
        std::size_t sliderIndex=0;
    };
    mutable std::recursive_mutex mutex_;
    std::condition_variable_any movementWake_;
    std::chrono::steady_clock::time_point movementStart_{};
    std::shared_ptr<scene::Runtime> runtime_;
    physics::World world_;
    std::vector<Joint> joints_;
    std::vector<RigidBinding> rigid_;
    std::vector<scene::RotationTrack> rotationTracks_;
    std::vector<Rule> rules_;
    std::vector<std::pair<std::string,float>> pendingLimits_;
    QStringList sceneWarnings_;
    double lastHour_=-1;
    double rotationPlaybackRate_=1.;
    bool enabled_=true, open_=false, legacyToggle_=false;
    std::uint64_t sequence_=0;
    // Accessed by the presentation thread only.
    std::uint64_t publishedSequence_=0;
    // Independent physics-thread work since the last presentation snapshot.
    bool profiling_=false;
    std::uint64_t profileSteps_=0;
    double profileWorkMs_=0,profileMaxMs_=0;
};
} // namespace cse::warp::viewer


#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace cse::warp::viewer {
// CPU wall times at the V18 host boundaries. Backend GPU timestamps remain in
// the backend's function profile. Queue wait can overlap other work.
enum class Handoff : std::size_t {
    PhysicsPublish, SceneView, SceneCapture, QueueWait, ApplySnapshot,
    BackendSelect, BackendPrepare, HostEncode, BackendCall, HostResolve,
    Present, Diagnostics, Count
};
inline constexpr const char* handoffNames[] = {
    "Publication physique vers scène", "Vue de scène", "Capture scène vers worker",
    "Attente du worker", "Application du snapshot", "Sélection du backend",
    "Préparation du backend", "Encodage de la requête", "Appel du backend",
    "Résolution de sortie", "Présentation", "Diagnostics"
};
inline constexpr std::size_t handoffCount=static_cast<std::size_t>(Handoff::Count);
static_assert(sizeof(handoffNames)/sizeof(*handoffNames)==handoffCount);

// A job may replace an unconsumed job. Its delta must cover everything since
// the last snapshot actually applied by the worker, or the immutable base.
constexpr std::uint64_t captureFromRevision(std::uint64_t base,std::uint64_t current,
                                            bool sameBase,std::uint64_t acknowledged) {
    return sameBase && acknowledged>=base && acknowledged<=current ? acknowledged : base;
}

struct HandoffSample { double ms=0; std::uint64_t calls=0; };
struct PipelineHandoffs {
    using Clock=std::chrono::steady_clock;
    bool enabled=false;
    std::array<HandoffSample,handoffCount> stages{};
    std::uint64_t sceneItems=0, capturedItems=0, baseCopiedItems=0, workerCopiedItems=0;
    std::uint64_t physicsSteps=0;
    double physicsWorkMs=0, physicsMaxStepMs=0;
    bool physicsObserved=false;
    PipelineHandoffs(bool on=false):enabled(on) {}
    void add(Handoff id,double ms) {
        if(!enabled)return;
        auto& sample=stages[static_cast<std::size_t>(id)];
        sample.ms+=ms; ++sample.calls;
    }
};

class HandoffScope final {
public:
    HandoffScope(PipelineHandoffs* trace,Handoff id):trace_(trace && trace->enabled ? trace : nullptr),id_(id) {
        if(trace_)start_=PipelineHandoffs::Clock::now();
    }
    ~HandoffScope() { finish(); }
    void finish() {
        if(trace_) {
            trace_->add(id_,std::chrono::duration<double,std::milli>(
                PipelineHandoffs::Clock::now()-start_).count());
            trace_=nullptr;
        }
    }
    HandoffScope(const HandoffScope&)=delete;
    HandoffScope& operator=(const HandoffScope&)=delete;
private:
    PipelineHandoffs* trace_;
    Handoff id_;
    PipelineHandoffs::Clock::time_point start_{};
};
}

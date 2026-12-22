#pragma once

#include "physics_core.h"

#include <array>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace warp::physics {

struct VerriereSnapshot {
    std::array<float,2> offsets{{0.f,0.f}};
    std::array<bool,2> atLimit{{false,false}};
    std::array<MotorState,2> motors{{MotorState::Disabled,MotorState::Disabled}};
    bool configured=false;
    bool enabled=true;
    bool targetOpen=false;
    bool moving=false;
};

// Owns the verrière World and advances it on one dedicated physics thread.
// The UI only submits commands and reads immutable snapshots.
class VerriereWorker final {
public:
    VerriereWorker();
    ~VerriereWorker();
    VerriereWorker(const VerriereWorker&)=delete;
    VerriereWorker& operator=(const VerriereWorker&)=delete;

    bool configure(const std::array<std::string,2>& objectIds,
                   const std::array<std::string,2>& sliderIds,
                   const std::array<float,2>& openOffsets);
    bool toggleTarget();
    bool setEnabled(bool enabled);
    VerriereSnapshot snapshot() const;

private:
    void run();

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    World world_;
    std::array<std::string,2> objectIds_{};
    std::array<std::string,2> sliderIds_{};
    std::array<float,2> openOffsets_{};
    std::array<bool,2> limitEvents_{{false,false}};
    bool configured_=false;
    bool enabled_=true;
    bool targetOpen_=false;
    bool stopping_=false;
    std::thread thread_;
};

} // namespace warp::physics

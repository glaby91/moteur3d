#pragma once
#include "nru_composer.h"
#include "../../engine/render/backend_contract.h"
#include <vector>

namespace cse::warp::nru {
struct Instance {
    uint64_t id=0;
    uint32_t master=0;
    std::array<float,16> worldFromMesh{}, meshFromMaster{};
    std::array<float,16> worldFromMaster{};
    std::array<float,9> normalFromMaster{};
    float radiusScale=1;
};
bool setTransform(Instance& instance, const float* worldFromMesh);
CseWarpBackendStatus compose(const Bank&, const std::vector<Instance>&,
    const CseWarpFrameV1&, CseWarpOutputV1&, CseWarpFrameResultV1&);
}

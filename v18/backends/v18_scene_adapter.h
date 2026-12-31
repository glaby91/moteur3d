#pragma once

#include "../../engine/render/backend_contract.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_v16_bridge.h"

#include "scene_refit.h"
#include <memory>
#include <array>
#include <string>
#include <unordered_map>

namespace m3d::zreflect { class RuntimeCatalogue; }

namespace cse::warp::v18backends {

struct AdaptedScene {
    struct ItemRange {
        int first = 0, count = 0;
        std::size_t sourceObject = 0;
        std::array<float, 16> world{};
        std::size_t meshBatch=std::size_t(-1),meshInstance=std::size_t(-1);
        bool opticalCandidate=false;
        bool allowDynamicInstance=false;
    };
    struct TransformTimings {
        double transformsMs=0,refitMs=0,visibilityMs=0,opticalMs=0;
        double workerBusyWallMs=0,taskWallMs=0;
        unsigned cpuLanes=0;
        uint64_t items=0,triangles=0;
    } transformTimings;
    SceneRefitIndex refit;
    // Keep the first and latest bounds per object until shadows are updated.
    using Bounds = std::pair<m3d::V,m3d::V>;
    struct ShadowBounds { Bounds before, after; };
    std::unordered_map<std::size_t,ShadowBounds> shadowDirtyBounds;
    std::shared_ptr<m3d::v16::Runtime> runtime;
    std::shared_ptr<m3d::v16::SceneDatabase> database;
    std::shared_ptr<m3d::zreflect::RuntimeCatalogue> opticalCatalogue;
    std::unordered_map<uint64_t, ItemRange> items;
    std::unordered_map<uint32_t,std::size_t> boxByFirstTriangle;
    std::unordered_map<uint64_t,std::vector<std::size_t>> visibilityGroups;
};

// Consumes the already-converted V18 object/resource snapshot. The V16-shaped
// structures below are private renderer inputs; no V16/V17 loader is called.
bool adaptScene(const CseWarpSceneDescV1& source, AdaptedScene& output,
                std::string& error);
bool updateTransforms(AdaptedScene& scene, const CseWarpSceneDeltaV1& delta, std::string& error);

} // namespace cse::warp::v18backends

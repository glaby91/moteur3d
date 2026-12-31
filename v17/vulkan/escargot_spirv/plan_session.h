#pragma once

// Portable CPU-side adapter for the validated projected 008C planner.
// This file intentionally has no Direct3D, Qt or Vulkan API dependencies.
// The Vulkan renderer owns GPU upload, shaders, synchronization and composition.
#include "../../escargot/object_projected.h"
#include "../../../engine/render/function_profile.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>
#include <limits>
#include <unordered_map>

namespace m3d::vulkan::escargotSpirv {

// The current Vulkan compositor binds four optical layers.
inline constexpr uint32_t receiverCapacity = 4u;
inline constexpr uint32_t submittedTriangleCapacity = 120000u;

struct SourceVertex {
    float position[3];
    float normal[3];
    float uv[2];
    uint32_t material;
    float alpha;
};
static_assert(sizeof(SourceVertex) == 40,
              "Escargot SPIR-V resident vertex ABI must stay 40 bytes");
static_assert(std::is_trivially_copyable<SourceVertex>::value,
              "Escargot SPIR-V source vertices are copied to GPU storage");

template <typename SceneT>
bool buildSourceGeometry(const SceneT& scene,
                         std::vector<SourceVertex>& output,
                         std::string& error) {
    constexpr size_t maxTrianglesBy32BitOffset =
        std::numeric_limits<uint32_t>::max() / (3u * sizeof(SourceVertex));
    if (scene.obj.empty() ||
        scene.obj.size() > maxTrianglesBy32BitOffset ||
        scene.obj.size() > std::numeric_limits<size_t>::max() / 3u ||
        scene.obj.size() * 3u >
            std::numeric_limits<size_t>::max() / sizeof(SourceVertex)) {
        error = "Escargot-SPIR-V: invalid resident geometry size";
        return false;
    }

    std::vector<SourceVertex> packed;
    packed.reserve(scene.obj.size() * 3u);
    for (const auto& triangle : scene.obj) {
        if (triangle.kind != decltype(triangle.kind)::Triangle ||
            uint64_t(triangle.mat) >= uint64_t(scene.mat.size())) {
            error = "Escargot-SPIR-V: resident geometry contains an invalid triangle";
            return false;
        }

        const auto finiteVector = [](const auto& value) {
            return std::isfinite(value.x) && std::isfinite(value.y) &&
                   std::isfinite(value.z);
        };
        if (!finiteVector(triangle.a) || !finiteVector(triangle.b) ||
            !finiteVector(triangle.c) || !finiteVector(triangle.n0) ||
            !finiteVector(triangle.n1) || !finiteVector(triangle.n2) ||
            !finiteVector(triangle.uv0) || !finiteVector(triangle.uv1) ||
            !finiteVector(triangle.uv2)) {
            error = "Escargot-SPIR-V: resident triangle contains non-finite data";
            return false;
        }

        const auto& material = scene.mat[triangle.mat];
        const bool water = material.surfaceAuthored
            ? material.waterSurface
            : (material.waterSurface || material.name == "cse_pool_water");
        const float alpha = water ? 0.f : 1.f - std::clamp(
            float(material.transmissionPercent) / 100.f, 0.f, 1.f);

        const float positions[3][3] = {
            {triangle.a.x, triangle.a.y, triangle.a.z},
            {triangle.b.x, triangle.b.y, triangle.b.z},
            {triangle.c.x, triangle.c.y, triangle.c.z}
        };
        const float normals[3][3] = {
            {triangle.n0.x, triangle.n0.y, triangle.n0.z},
            {triangle.n1.x, triangle.n1.y, triangle.n1.z},
            {triangle.n2.x, triangle.n2.y, triangle.n2.z}
        };
        const float uvs[3][2] = {
            {triangle.uv0.x, triangle.uv0.y},
            {triangle.uv1.x, triangle.uv1.y},
            {triangle.uv2.x, triangle.uv2.y}
        };
        for (size_t vertex = 0; vertex < 3; ++vertex) {
            packed.push_back({
                {positions[vertex][0], positions[vertex][1], positions[vertex][2]},
                {normals[vertex][0], normals[vertex][1], normals[vertex][2]},
                {uvs[vertex][0], uvs[vertex][1]},
                uint32_t(triangle.mat),
                alpha
            });
        }
    }

    output.swap(packed);
    error.clear();
    return true;
}

template <typename SceneT>
bool buildResidentGeometry(const SceneT& scene,
                           const m3d::EscargotPacketBuild& plan,
                           std::vector<SourceVertex>& output,
                           std::vector<m3d::EscargotResidentBlock>& remappedBlocks,
                           std::string& error, bool deduplicate = true) {
    constexpr uint64_t maxResidentTriangles = 120000;
    uint64_t triangleCount = 0;
    for (const auto& block : plan.resident.blocks) {
        const uint64_t end = uint64_t(block.first) + uint64_t(block.count);
        if (!block.count || block.count > 32u || end > scene.obj.size() ||
            triangleCount > maxResidentTriangles - block.count) {
            error = "Escargot-SPIR-V: resident block is outside scene geometry";
            return false;
        }
        triangleCount += block.count;
    }
    if (triangleCount * 3u > std::numeric_limits<uint32_t>::max() ||
        triangleCount * 3u > std::numeric_limits<size_t>::max() / sizeof(SourceVertex)) {
        error = "Escargot-SPIR-V: compact resident geometry size overflow";
        return false;
    }

    std::vector<SourceVertex> packed;
    std::vector<m3d::EscargotResidentBlock> mapped;
    packed.reserve(size_t(triangleCount) * 3u);
    mapped.reserve(plan.resident.blocks.size());
    // Same scene triangle range => byte-identical vertex data. Keep one draw
    // block per occurrence, in the original order; only share its source offset.
    std::unordered_map<uint64_t,uint32_t> offsets;
    if(deduplicate)offsets.reserve(plan.resident.blocks.size());
    for (const auto& block : plan.resident.blocks) {
        const uint64_t key=(uint64_t(block.first)<<32u)|uint64_t(block.count);
        if(deduplicate){
            const auto prior=offsets.find(key);
            if(prior!=offsets.end()){
                mapped.push_back({prior->second,block.count});
                continue;
            }
        }
        const uint64_t first = packed.size() / 3u;
        if (first > std::numeric_limits<uint32_t>::max()) {
            error = "Escargot-SPIR-V: compact block offset overflow";
            return false;
        }
        mapped.push_back({uint32_t(first), block.count});
        if(deduplicate)offsets.emplace(key,uint32_t(first));
        for (uint32_t i = 0; i < block.count; ++i) {
            const auto& triangle = scene.obj[size_t(block.first) + i];
            if (triangle.kind != decltype(triangle.kind)::Triangle ||
                uint64_t(triangle.mat) >= uint64_t(scene.mat.size())) {
                error = "Escargot-SPIR-V: resident source is not a valid triangle";
                return false;
            }
            const auto finiteVector = [](const auto& value) {
                return std::isfinite(value.x) && std::isfinite(value.y) &&
                       std::isfinite(value.z);
            };
            if (!finiteVector(triangle.a) || !finiteVector(triangle.b) ||
                !finiteVector(triangle.c) || !finiteVector(triangle.n0) ||
                !finiteVector(triangle.n1) || !finiteVector(triangle.n2) ||
                !finiteVector(triangle.uv0) || !finiteVector(triangle.uv1) ||
                !finiteVector(triangle.uv2)) {
                error = "Escargot-SPIR-V: resident source contains non-finite data";
                return false;
            }
            const auto& material = scene.mat[triangle.mat];
            const bool water = material.surfaceAuthored
                ? material.waterSurface
                : (material.waterSurface || material.name == "cse_pool_water");
            const float alpha = water ? 0.f : 1.f - std::clamp(
                float(material.transmissionPercent) / 100.f, 0.f, 1.f);
            const float p[3][3] = {
                {triangle.a.x, triangle.a.y, triangle.a.z},
                {triangle.b.x, triangle.b.y, triangle.b.z},
                {triangle.c.x, triangle.c.y, triangle.c.z}
            };
            const float n[3][3] = {
                {triangle.n0.x, triangle.n0.y, triangle.n0.z},
                {triangle.n1.x, triangle.n1.y, triangle.n1.z},
                {triangle.n2.x, triangle.n2.y, triangle.n2.z}
            };
            const float uv[3][2] = {
                {triangle.uv0.x, triangle.uv0.y},
                {triangle.uv1.x, triangle.uv1.y},
                {triangle.uv2.x, triangle.uv2.y}
            };
            for (size_t vertex = 0; vertex < 3; ++vertex)
                packed.push_back({
                    {p[vertex][0], p[vertex][1], p[vertex][2]},
                    {n[vertex][0], n[vertex][1], n[vertex][2]},
                    {uv[vertex][0], uv[vertex][1]},
                    uint32_t(triangle.mat), alpha
                });
        }
    }
    output.swap(packed);
    remappedBlocks.swap(mapped);
    error.clear();
    return true;
}

class PlanSession final {
public:
    using Metrics = m3d::escargot::projected::Metrics;

    PlanSession() = default;
    PlanSession(const PlanSession&) = delete;
    PlanSession& operator=(const PlanSession&) = delete;

    void reset() noexcept {
        planner_.reset();
        runtime_ = nullptr;
        database_ = nullptr;
        sceneRevision_ = 0;
        ze2_ = false;
    }

    bool prepare(const m3d::v16::Runtime& runtime,
                 const m3d::v16::SceneDatabase& database,
                 std::string& error, bool ze2 = true) {
        const auto& scene = runtime.renderScene;
        if (scene.escargotReceiverIds.size() != scene.obj.size()) {
            error = "Escargot-SPIR-V: authored receiver ownership is missing or stale";
            reset();
            return false;
        }

        const uint64_t revision = scene.gpuCacheRevision;
        if (planner_ && runtime_ == &runtime && database_ == &database &&
            sceneRevision_ == revision && ze2_ == ze2) {
            error.clear();
            return true;
        }

        cse::warp::profile::Scope timing(cse::warp::profile::Stage::OpticalCatalogue);
        // A transform-only revision keeps the authored topology. Keep the
        // old immutable catalogue while building an updated snapshot.
        if (planner_ && runtime_ == &runtime && database_ == &database && ze2_ == ze2 &&
            m3d::escargot::projected::Session::canRefresh(*planner_, runtime)) {
            cse::warp::profile::Scope refreshTiming(cse::warp::profile::Stage::OpticalCatalogueRefresh);
            auto refreshed = std::make_unique<m3d::escargot::projected::Session>(*planner_, runtime);
            if (refreshed->valid()) {
                planner_ = std::move(refreshed);
                sceneRevision_ = revision;
                error.clear();
                return true;
            }
        }
        reset();
        runtime_ = &runtime;
        database_ = &database;
        sceneRevision_ = revision;
        ze2_ = ze2;
        // Vulkan uses the same latest ZE2 016 source plan as DX11/LumaTrace.
        // 008C remains available when the explicit atlas opt-out is selected.
        {
            cse::warp::profile::Scope buildTiming(cse::warp::profile::Stage::OpticalCatalogueBuild);
            planner_ = std::make_unique<m3d::escargot::projected::Session>(
                runtime, database, true, true, ze2, ze2, receiverCapacity);
        }
        if (!planner_->valid()) {
            error = "Escargot-SPIR-V: optical source planner could not prepare this scene";
            reset();
            return false;
        }
        error.clear();
        return true;
    }

    const m3d::EscargotPacketBuild* build(const m3d::Camera& camera,
                                           const m3d::ShadowMap& shadow,
                                           int width, int height,
                                           Metrics& metrics,
                                           std::string& error) {
        metrics = Metrics{};
        if (!planner_ || !runtime_) {
            error = "Escargot-SPIR-V: planner is not prepared";
            return nullptr;
        }
        if (runtime_->renderScene.gpuCacheRevision != sceneRevision_) {
            error = "Escargot-SPIR-V: scene revision changed; prepare again";
            return nullptr;
        }
        if (width < 1 || height < 1 || width > 4096 || height > 4096) {
            error = "Escargot-SPIR-V: invalid viewport dimensions";
            return nullptr;
        }

        const auto& plan = planner_->build(camera, shadow, width, height, metrics);
        if (!validate(plan, width, height, metrics,
                      runtime_->objects.size(), runtime_->renderScene.obj.size(), error))
            return nullptr;
        return &plan;
    }

    static bool validate(const m3d::EscargotPacketBuild& plan,
                         int width, int height,
                         const Metrics& metrics,
                         std::size_t sceneObjectCount,
                         std::size_t sceneTriangleCount,
                         std::string& error) {
        constexpr uint64_t maxReceivers = receiverCapacity;
        constexpr uint64_t maxSubmittedTriangles = submittedTriangleCapacity;
        constexpr uint64_t maxResidentBlocks = 120000;
        constexpr uint64_t maxBlockTriangles = 32;

        if (!plan.rasterProjected || !plan.resident.enabled) {
            error = "Escargot-SPIR-V: planner did not produce resident 008C geometry";
            return false;
        }
        if (plan.projectedRanges.size() > maxReceivers ||
            plan.resident.blocks.size() > maxResidentBlocks ||
            metrics.submittedTriangles > maxSubmittedTriangles ||
            metrics.receivers != plan.projectedRanges.size()) {
            error = "Escargot-SPIR-V: optical plan exceeds Vulkan contract"
                " (ranges=" + std::to_string(plan.projectedRanges.size()) +
                "/" + std::to_string(maxReceivers) +
                ", receivers=" + std::to_string(metrics.receivers) +
                ", blocks=" + std::to_string(plan.resident.blocks.size()) +
                "/" + std::to_string(maxResidentBlocks) +
                ", submitted=" + std::to_string(metrics.submittedTriangles) +
                "/" + std::to_string(maxSubmittedTriangles) + ")";
            return false;
        }

        const uint64_t objectCount = sceneObjectCount;
        const uint64_t triangleCount = sceneTriangleCount;
        const uint64_t blockTotal = plan.resident.blocks.size();
        uint64_t nextBlock = 0;
        uint64_t actualTriangles = 0;
        std::array<uint32_t, 4> receiverIds{};
        size_t receiverCount = 0;
        for (const auto& range : plan.projectedRanges) {
            const uint64_t blockBegin = range.blockFirst;
            const uint64_t opaqueBlocks = range.blockOpaque;
            const uint64_t alphaBlocks = range.blockTransparent;
            const uint64_t blockEnd = blockBegin + opaqueBlocks + alphaBlocks;
            const int64_t right = int64_t(range.x) + int64_t(range.w);
            const int64_t bottom = int64_t(range.y) + int64_t(range.h);
            const bool validResolution = range.resolutionPercent == 25u ||
                range.resolutionPercent == 35u || range.resolutionPercent == 50u ||
                range.resolutionPercent == 75u;
            if (!range.receiver || uint64_t(range.receiver) > objectCount ||
                blockBegin != nextBlock || blockEnd > blockTotal || !validResolution ||
                range.x < 0 || range.y < 0 || range.w <= 0 || range.h <= 0 ||
                right > width || bottom > height) {
                error = "Escargot-SPIR-V: invalid 008C receiver range";
                return false;
            }
            for (size_t i = 0; i < receiverCount; ++i) {
                if (receiverIds[i] == range.receiver) {
                    error = "Escargot-SPIR-V: duplicate 008C receiver range";
                    return false;
                }
            }
            receiverIds[receiverCount++] = range.receiver;

            uint64_t opaqueTriangles = 0;
            uint64_t alphaTriangles = 0;
            for (uint64_t i = blockBegin; i < blockEnd; ++i) {
                const auto& block = plan.resident.blocks[size_t(i)];
                const uint64_t sourceEnd = uint64_t(block.first) + block.count;
                const bool alpha = i >= blockBegin + opaqueBlocks;
                if (!block.count || block.count > maxBlockTriangles ||
                    sourceEnd > triangleCount || (alpha && block.count != 1u)) {
                    error = "Escargot-SPIR-V: invalid resident source block";
                    return false;
                }
                (alpha ? alphaTriangles : opaqueTriangles) += block.count;
            }
            if (opaqueTriangles * 3u != uint64_t(range.opaque) ||
                alphaTriangles * 3u != uint64_t(range.transparent)) {
                error = "Escargot-SPIR-V: resident blocks do not match receiver geometry";
                return false;
            }
            actualTriangles += opaqueTriangles + alphaTriangles;
            nextBlock = blockEnd;
        }
        if (nextBlock != blockTotal || actualTriangles != uint64_t(metrics.triangles) ||
            uint64_t(metrics.submittedTriangles) < actualTriangles) {
            error = "Escargot-SPIR-V: resident geometry accounting is inconsistent";
            return false;
        }

        error.clear();
        return true;
    }

private:
    const m3d::v16::Runtime* runtime_ = nullptr;
    const m3d::v16::SceneDatabase* database_ = nullptr;
    uint64_t sceneRevision_ = 0;
    bool ze2_ = false;
    std::unique_ptr<m3d::escargot::projected::Session> planner_;
};

} // namespace m3d::vulkan::escargotSpirv


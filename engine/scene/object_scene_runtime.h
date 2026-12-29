#pragma once

#include "object_scene_model.h"
#include "scene_resource_model.h"
#include "object_visibility.h"

#include <cstdint>
#include <memory>
#include <map>
#include <utility>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cse::warp::scene {

// One backend-visible placement. Mesh and material resources are shared;
// only the instance matrix changes when an object moves.
struct DrawItem {
    std::string instanceId;
    std::string assetId;
    std::string partId;
    std::string meshId;
    std::string materialId;
    const MeshResource* mesh = nullptr;
    const MaterialResource* material = nullptr;
    Matrix4 partTransform;
    Matrix4 worldTransform;
    uint64_t transformRevision = 0;
    ZEscargotPolicy zEscargotPolicy = ZEscargotPolicy::Default;
    Bounds3 worldBounds;
};

struct TransformCommand {
    std::string instanceId;
    Transform localTransform;
};

struct PartOffsetCommand {
    std::string instanceId, partId;
    Vec3 offset; // displacement in asset coordinates from the authored pose
};

// Version-neutral object runtime. Construction and draw-list mutation belong
// to the renderer thread. Other threads may only enqueue transform commands.
// Backends read the stable draw list after applyPendingTransforms().
class Runtime final {
public:
    bool initialize(Scene scene, std::shared_ptr<const ResourceCatalog> resources,
                    std::string& error);
    bool queueTransform(std::string instanceId, Transform localTransform);
    bool queuePartOffset(std::string instanceId, std::string partId, Vec3 offset);
    bool applyPendingTransforms(std::string& error);
    // Called on the scene owner thread. Draw-list storage remains stable.
    bool setZEscargotPolicy(const std::string& instanceId,ZEscargotPolicy policy);

    const std::vector<DrawItem>& drawItems() const noexcept { return drawItems_; }
    std::shared_ptr<const ResourceCatalog> resourceCatalog() const noexcept { return resources_; }
    const std::unordered_map<std::string,Bounds3>& objectBounds() const noexcept { return objectBounds_; }
    // Owner-thread only. Indices remain stable until initialize().
    std::vector<size_t> changedDrawItemsSince(uint64_t revision) const;
    uint64_t revision() const noexcept { return revision_; }
    uint64_t generation() const noexcept { return generation_; }
    const Scene& scene() const noexcept { return scene_; }

private:
    struct InstanceState {
        std::string assetId;
        std::string parentId;
        Transform localTransform;
        Matrix4 worldTransform;
        uint64_t transformRevision = 0;
    };

    bool recomputeSubtree(const std::string& instanceId, std::string& error);
    void markDrawItemChanged(size_t index);
    void updateDrawItems(const std::string& instanceId);
    void updateObjectBounds(const std::string& instanceId);

    Scene scene_;
    std::shared_ptr<const ResourceCatalog> resources_;
    std::unordered_map<std::string, InstanceState> instances_;
    std::unordered_map<std::string, std::vector<std::string>> children_;
    std::unordered_map<std::string, std::vector<size_t>> drawItemsByInstance_;
    std::vector<DrawItem> drawItems_;
    std::vector<size_t> changedDrawItems_;
    std::unordered_set<size_t> changedDrawItemSet_;
    std::unordered_map<const MeshResource*,Bounds3> meshBounds_;
    std::unordered_map<std::string,Bounds3> objectBounds_;
    std::vector<Matrix4> authoredPartTransforms_;
    mutable std::mutex pendingMutex_;
    std::vector<TransformCommand> pending_;
    // Only the latest absolute offset of each part is needed by the renderer.
    std::map<std::pair<std::string,std::string>,Vec3> pendingPartOffsets_;
    uint64_t revision_ = 0, generation_ = 0;
};

} // namespace cse::warp::scene

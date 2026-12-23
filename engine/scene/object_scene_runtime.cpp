#include "object_scene_runtime.h"

#include <algorithm>
#include <unordered_set>

namespace cse::warp::scene {

bool Runtime::initialize(Scene scene, std::string& error) {
    const auto issues = validate(scene);
    if (!issues.empty()) {
        error = issues.front().path + ": " + issues.front().message;
        return false;
    }

    scene_ = std::move(scene);
    instances_.clear();
    children_.clear();
    drawItemsByInstance_.clear();
    drawItems_.clear();
    pending_.clear();
    revision_ = 1;

    std::vector<std::string> instanceIds;
    instanceIds.reserve(scene_.instances.size());
    for (const auto& entry : scene_.instances) instanceIds.push_back(entry.first);
    std::sort(instanceIds.begin(), instanceIds.end());

    for (const std::string& id : instanceIds) {
        const Instance& instance = scene_.instances.at(id);
        InstanceState state;
        state.assetId = instance.asset;
        state.parentId = instance.parent;
        state.localTransform = instance.transform;
        state.transformRevision = revision_;
        instances_.emplace(id, std::move(state));
        if (!instance.parent.empty()) children_[instance.parent].push_back(id);
    }
    for (auto& entry : children_) std::sort(entry.second.begin(), entry.second.end());

    for (const std::string& id : instanceIds) {
        if (!recomputeSubtree(id, error)) return false;
    }

    for (const std::string& id : instanceIds) {
        const Instance& instance = scene_.instances.at(id);
        const Asset& asset = scene_.assets.at(instance.asset);
        const InstanceState& state = instances_.at(id);
        for (const Part& part : asset.parts) {
            std::string materialId;
            if (!materialForInstance(scene_, id, part.materialSlot, materialId)) {
                error = "cannot resolve material slot '" + part.materialSlot +
                        "' for instance '" + id + "'";
                return false;
            }
            DrawItem item;
            item.instanceId = id;
            item.assetId = asset.id;
            item.partId = part.id;
            item.meshId = part.mesh;
            item.materialId = std::move(materialId);
            item.worldTransform = multiplyMatrices(
                state.worldTransform, matrixFromTransform(part.transform));
            item.transformRevision = state.transformRevision;
            drawItemsByInstance_[id].push_back(drawItems_.size());
            drawItems_.push_back(std::move(item));
        }
    }
    return true;
}

bool Runtime::queueTransform(std::string instanceId, Transform localTransform) {
    if (instanceId.empty() || !validTransform(localTransform)) return false;
    std::lock_guard<std::mutex> lock(pendingMutex_);
    pending_.push_back({std::move(instanceId), localTransform});
    return true;
}

bool Runtime::applyPendingTransforms(std::string& error) {
    std::vector<TransformCommand> commands;
    {
        std::lock_guard<std::mutex> lock(pendingMutex_);
        commands.swap(pending_);
    }
    if (commands.empty()) return true;

    std::unordered_map<std::string, Transform> latest;
    for (const auto& command : commands) {
        if (instances_.find(command.instanceId) == instances_.end() ||
            !validTransform(command.localTransform)) {
            error = "queued transform names a missing instance or invalid transform";
            return false;
        }
        latest[command.instanceId] = command.localTransform;
    }

    for (const auto& entry : latest) {
        scene_.instances.at(entry.first).transform = entry.second;
        instances_.at(entry.first).localTransform = entry.second;
    }
    ++revision_;

    std::vector<std::string> roots;
    roots.reserve(latest.size());
    for (const auto& entry : latest) {
        bool hasChangedAncestor = false;
        std::string parent = instances_.at(entry.first).parentId;
        while (!parent.empty()) {
            if (latest.find(parent) != latest.end()) {
                hasChangedAncestor = true;
                break;
            }
            parent = instances_.at(parent).parentId;
        }
        if (!hasChangedAncestor) roots.push_back(entry.first);
    }
    std::sort(roots.begin(), roots.end());

    std::unordered_set<std::string> affected;
    auto collect = [&](auto&& self, const std::string& id) -> void {
        if (!affected.insert(id).second) return;
        const auto children = children_.find(id);
        if (children != children_.end())
            for (const auto& child : children->second) self(self, child);
    };
    for (const auto& root : roots) collect(collect, root);

    for (const auto& root : roots)
        if (!recomputeSubtree(root, error)) return false;
    for (const auto& id : affected) {
        auto& state = instances_.at(id);
        state.transformRevision = revision_;
        updateDrawItems(id);
    }
    return true;
}

bool Runtime::recomputeSubtree(const std::string& instanceId, std::string& error) {
    auto state = instances_.find(instanceId);
    if (state == instances_.end()) {
        error = "instance hierarchy references missing id '" + instanceId + "'";
        return false;
    }
    if (state->second.parentId.empty()) {
        state->second.worldTransform = matrixFromTransform(state->second.localTransform);
    } else {
        const auto parent = instances_.find(state->second.parentId);
        if (parent == instances_.end()) {
            error = "instance hierarchy references missing parent '" +
                    state->second.parentId + "'";
            return false;
        }
        state->second.worldTransform = multiplyMatrices(
            parent->second.worldTransform, matrixFromTransform(state->second.localTransform));
    }

    const auto children = children_.find(instanceId);
    if (children != children_.end())
        for (const auto& child : children->second)
            if (!recomputeSubtree(child, error)) return false;
    return true;
}

void Runtime::updateDrawItems(const std::string& instanceId) {
    const auto range = drawItemsByInstance_.find(instanceId);
    if (range == drawItemsByInstance_.end()) return;
    const InstanceState& state = instances_.at(instanceId);
    for (size_t index : range->second) {
        DrawItem& item = drawItems_[index];
        const Asset& asset = scene_.assets.at(item.assetId);
        const auto part = std::find_if(asset.parts.begin(), asset.parts.end(),
            [&](const Part& candidate) { return candidate.id == item.partId; });
        if (part == asset.parts.end()) continue;
        item.worldTransform = multiplyMatrices(
            state.worldTransform, matrixFromTransform(part->transform));
        item.transformRevision = state.transformRevision;
    }
}

} // namespace cse::warp::scene

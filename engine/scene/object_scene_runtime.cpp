#include "object_scene_runtime.h"

#include <algorithm>
#include <map>
#include <unordered_set>
#include <utility>

namespace cse::warp::scene {
namespace {
ZEscargotPolicy effectiveZEscargotPolicy(const Instance& instance,const Part& part) {
    if(instance.zEscargotPolicy!=ZEscargotPolicy::Default)return instance.zEscargotPolicy;
    if(instance.asset=="v17.653.asset.mirrored-geode") {
        // Only the authored exterior facets receive projected reflections.
        const bool exterior=std::find(part.semantic.begin(),part.semantic.end(),"reflector")!=part.semantic.end();
        return exterior?ZEscargotPolicy::Allowed:ZEscargotPolicy::Disabled;
    }
    return ZEscargotPolicy::Default;
}
}

bool Runtime::initialize(Scene scene, std::shared_ptr<const ResourceCatalog> resources,
                         std::string& error) {
    error.clear();
    if (!resources) {
        error = "scene runtime requires a resource catalog";
        return false;
    }
    if (!resources->sealed()) {
        error = "resource catalog must be sealed before scene publication";
        return false;
    }
    const auto issues = validate(scene);
    if (!issues.empty()) {
        error = issues.front().path + ": " + issues.front().message;
        return false;
    }

    std::vector<std::string> inputInstanceIds;
    inputInstanceIds.reserve(scene.instances.size());
    for (const auto& entry : scene.instances) inputInstanceIds.push_back(entry.first);
    std::sort(inputInstanceIds.begin(), inputInstanceIds.end());
    for (const std::string& instanceId : inputInstanceIds) {
        const Instance& instance = scene.instances.at(instanceId);
        const Asset& asset = scene.assets.at(instance.asset);
        for (const Part& part : asset.parts) {
            if (!resources->mesh(part.mesh)) {
                error = "instance '" + instanceId + "' references missing mesh resource '" +
                        part.mesh + "'";
                return false;
            }
            std::string materialId;
            if (!materialForInstance(scene, instanceId, part.materialSlot, materialId)) {
                error = "cannot resolve material slot '" + part.materialSlot +
                        "' for instance '" + instanceId + "'";
                return false;
            }
            if (!resources->material(materialId)) {
                error = "instance '" + instanceId + "' references missing material resource '" +
                        materialId + "'";
                return false;
            }
        }
    }

    scene_ = std::move(scene);
    resources_ = std::move(resources);
    instances_.clear();
    children_.clear();
    drawItemsByInstance_.clear();
    drawItems_.clear();
    changedDrawItems_.clear();
    changedDrawItemSet_.clear();
    meshBounds_.clear();
    objectBounds_.clear();
    authoredPartTransforms_.clear();
    pending_.clear();
    pendingPartOffsets_.clear();
    revision_ = 1;
    ++generation_;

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
        if (instances_.at(id).parentId.empty() && !recomputeSubtree(id, error)) return false;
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
            item.zEscargotPolicy=effectiveZEscargotPolicy(instance,part);
            item.assetId = asset.id;
            item.partId = part.id;
            item.meshId = part.mesh;
            item.materialId = std::move(materialId);
            item.mesh = resources_->mesh(item.meshId);
            item.material = resources_->material(item.materialId);
            if(meshBounds_.find(item.mesh)==meshBounds_.end())
                meshBounds_.emplace(item.mesh,meshBounds(*item.mesh));
            item.partTransform = matrixFromTransform(part.transform);
            authoredPartTransforms_.push_back(item.partTransform);
            item.worldTransform = multiplyMatrices(state.worldTransform, item.partTransform);
            item.transformRevision = state.transformRevision;
            drawItemsByInstance_[id].push_back(drawItems_.size());
            drawItems_.push_back(std::move(item));
        }
    }
    for(const auto& id:instanceIds) updateObjectBounds(id);
    return true;
}

bool Runtime::setZEscargotPolicy(const std::string& instanceId,ZEscargotPolicy policy) {
    auto instance=scene_.instances.find(instanceId);
    if(instance==scene_.instances.end())return false;
    if(instance->second.zEscargotPolicy==policy)return true;
    instance->second.zEscargotPolicy=policy;
    const auto& parts=scene_.assets.at(instance->second.asset).parts;
    const auto draws=drawItemsByInstance_.find(instanceId);
    ++revision_;
    if(draws!=drawItemsByInstance_.end())
        for(const auto index:draws->second) {
            const auto part=std::find_if(parts.begin(),parts.end(),[&](const Part& p){
                return p.id==drawItems_[index].partId;
            });
            drawItems_[index].zEscargotPolicy=part==parts.end()?policy:effectiveZEscargotPolicy(instance->second,*part);
            drawItems_[index].transformRevision=revision_;
            markDrawItemChanged(index);
        }
    return true;
}

bool Runtime::queueTransform(std::string instanceId, Transform localTransform) {
    if (instanceId.empty() || !validTransform(localTransform)) return false;
    std::lock_guard<std::mutex> lock(pendingMutex_);
    pending_.push_back({std::move(instanceId), localTransform});
    return true;
}

bool Runtime::queuePartOffset(std::string instanceId, std::string partId, Vec3 offset) {
    if (instanceId.empty() || partId.empty() || !finite(offset)) return false;
    std::lock_guard<std::mutex> lock(pendingMutex_);
    pendingPartOffsets_[{std::move(instanceId),std::move(partId)}]=offset;
    return true;
}

bool Runtime::applyPendingTransforms(std::string& error) {
    std::vector<TransformCommand> commands;
    std::map<std::pair<std::string,std::string>,Vec3> offsets;
    {
        std::lock_guard<std::mutex> lock(pendingMutex_);
        commands.swap(pending_);
        offsets.swap(pendingPartOffsets_);
    }
    if (commands.empty() && offsets.empty()) return true;

    // Physics may enqueue several positions for one part before a frame.
    // Apply only its most recent position to avoid repeating scene updates.
    std::vector<std::pair<size_t, Vec3>> partChanges;
    for (const auto& entry : offsets) {
        const auto& instanceId=entry.first.first;
        const auto& partId=entry.first.second;
        const auto range = drawItemsByInstance_.find(instanceId);
        bool found = false;
        if (range != drawItemsByInstance_.end()) {
            for (size_t index : range->second) {
                if (drawItems_[index].partId != partId) continue;
                partChanges.emplace_back(index, entry.second);
                found = true;
                break;
            }
        }
        if (!found) {
            error = "queued part offset names a missing instance or part";
            return false;
        }
    }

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
    std::unordered_set<std::string> boundsChanged=affected;
    for (const auto& change : partChanges) {
        const size_t index = change.first;
        auto& item = drawItems_[index];
        item.partTransform = authoredPartTransforms_[index];
        item.partTransform.values[12] += change.second.x;
        item.partTransform.values[13] += change.second.y;
        item.partTransform.values[14] += change.second.z;
        item.worldTransform = multiplyMatrices(instances_.at(item.instanceId).worldTransform, item.partTransform);
        item.transformRevision = revision_;
        markDrawItemChanged(index);
        boundsChanged.insert(item.instanceId);
    }
    for(const auto& id:boundsChanged) updateObjectBounds(id);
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

void Runtime::markDrawItemChanged(size_t index) {
    if(changedDrawItemSet_.insert(index).second)changedDrawItems_.push_back(index);
}

std::vector<size_t> Runtime::changedDrawItemsSince(uint64_t revision) const {
    std::vector<size_t> result;
    // A stationary scene needs no traversal of the historical changed set.
    if(revision>=revision_)return result;
    for(const size_t index:changedDrawItems_)
        if(drawItems_[index].transformRevision>revision)result.push_back(index);
    return result;
}

void Runtime::updateDrawItems(const std::string& instanceId) {
    const auto range = drawItemsByInstance_.find(instanceId);
    if (range == drawItemsByInstance_.end()) return;
    const InstanceState& state = instances_.at(instanceId);
    for (size_t index : range->second) {
        DrawItem& item = drawItems_[index];
        item.worldTransform = multiplyMatrices(state.worldTransform, item.partTransform);
        item.transformRevision = state.transformRevision;
        markDrawItemChanged(index);
    }
}

void Runtime::updateObjectBounds(const std::string& instanceId) {
    const auto range=drawItemsByInstance_.find(instanceId);
    if(range==drawItemsByInstance_.end())return;
    Bounds3 total;
    for(const auto index:range->second) {
        auto& item=drawItems_[index];
        const auto local=meshBounds_.find(item.mesh);
        if(local==meshBounds_.end()) { item.worldBounds={}; item.worldBounds.uncertain=true; }
        else item.worldBounds=transformBounds(local->second,item.worldTransform);
        total.include(item.worldBounds);
    }
    objectBounds_[instanceId]=total;
}

} // namespace cse::warp::scene

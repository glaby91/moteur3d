#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cse::v17::scene_object {

struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
};

struct Quaternion {
    double x = 0.0, y = 0.0, z = 0.0, w = 1.0;
};

struct Transform {
    Vec3 translation{};
    Quaternion rotation{};
    Vec3 scale{1.0, 1.0, 1.0};
};

struct Extension {
    // Namespaced identifier, e.g. "warp.physics.slider".
    std::string id;
    // Explicit major.minor extension version.
    std::string version;
    std::vector<std::string> dependencies;
    // Kept opaque by the core scene model; the owning extension validates it.
    std::string dataJson = "{}";
};

struct Part {
    std::string id;
    // Stable mesh resource key. Mesh vertices use asset-local coordinates.
    std::string mesh;
    std::string materialSlot;
    Transform transform{}; // Part-local transform inside the asset.
    std::vector<std::string> semantic;
};

struct Asset {
    std::string id;
    std::vector<Part> parts;
    // Maps material-slot IDs to material resource IDs.
    std::unordered_map<std::string, std::string> materials;
    std::vector<std::string> semantic;
    std::vector<Extension> extensions;
};

struct Instance {
    std::string id;
    std::string asset;
    std::string parent;
    Transform transform{};
    // Per-instance material resource overrides, keyed by asset material slot.
    std::unordered_map<std::string, std::string> materialOverrides;
    std::vector<std::string> semantic;
    std::vector<Extension> extensions;
};

struct Scene {
    std::string id;
    std::string revision;
    std::unordered_map<std::string, Asset> assets;
    std::unordered_map<std::string, Instance> instances;
    std::vector<Extension> extensions;
};

struct ValidationIssue {
    std::string path;
    std::string message;
};

inline bool finite(const Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline bool finite(const Quaternion& q) {
    return std::isfinite(q.x) && std::isfinite(q.y) &&
           std::isfinite(q.z) && std::isfinite(q.w);
}

inline bool validTransform(const Transform& t) {
    if (!finite(t.translation) || !finite(t.rotation) || !finite(t.scale))
        return false;
    const double norm2 = t.rotation.x*t.rotation.x + t.rotation.y*t.rotation.y +
                         t.rotation.z*t.rotation.z + t.rotation.w*t.rotation.w;
    return norm2 > 1e-18 && std::abs(t.scale.x) > 1e-12 &&
           std::abs(t.scale.y) > 1e-12 && std::abs(t.scale.z) > 1e-12;
}

inline std::vector<ValidationIssue> validate(const Scene& scene) {
    std::vector<ValidationIssue> issues;
    if (scene.id.empty()) issues.push_back({"scene.id", "scene id is empty"});
    if (scene.revision.empty()) issues.push_back({"scene.revision", "scene revision is empty"});

    for (const auto& [assetId, asset] : scene.assets) {
        const std::string base = "assets." + assetId;
        if (asset.id != assetId) issues.push_back({base, "map key differs from asset id"});
        if (asset.parts.empty()) issues.push_back({base + ".parts", "asset has no mesh parts"});
        std::unordered_set<std::string> partIds;
        for (const auto& part : asset.parts) {
            const std::string path = base + ".parts." + part.id;
            if (part.id.empty() || !partIds.insert(part.id).second)
                issues.push_back({path, "part id is empty or duplicated within asset"});
            if (part.mesh.empty()) issues.push_back({path + ".mesh", "mesh resource id is empty"});
            if (part.materialSlot.empty())
                issues.push_back({path + ".materialSlot", "material slot is empty"});
            else if (asset.materials.find(part.materialSlot) == asset.materials.end())
                issues.push_back({path + ".materialSlot", "material slot has no asset material"});
        }
    }

    for (const auto& [instanceId, instance] : scene.instances) {
        const std::string base = "instances." + instanceId;
        if (instance.id != instanceId) issues.push_back({base, "map key differs from instance id"});
        if (scene.assets.find(instance.asset) == scene.assets.end())
            issues.push_back({base + ".asset", "referenced asset does not exist"});
        if (!validTransform(instance.transform))
            issues.push_back({base + ".transform", "transform is non-finite, singular, or has a zero quaternion"});
        auto assetIt = scene.assets.find(instance.asset);
        if (assetIt != scene.assets.end()) {
            for (const auto& [slot, material] : instance.materialOverrides) {
                if (assetIt->second.materials.find(slot) == assetIt->second.materials.end())
                    issues.push_back({base + ".materialOverrides." + slot,
                                      "override does not name an asset material slot"});
                if (material.empty())
                    issues.push_back({base + ".materialOverrides." + slot,
                                      "override material resource id is empty"});
            }
        }
        if (!instance.parent.empty() && scene.instances.find(instance.parent) == scene.instances.end())
            issues.push_back({base + ".parent", "parent instance does not exist"});
    }

    // Reject hierarchy cycles so transform composition has a finite order.
    enum class Mark { Visiting, Done };
    std::unordered_map<std::string, Mark> marks;
    auto visit = [&](auto&& self, const std::string& id) -> void {
        auto mark = marks.find(id);
        if (mark != marks.end()) {
            if (mark->second == Mark::Visiting)
                issues.push_back({"instances." + id + ".parent", "parent hierarchy contains a cycle"});
            return;
        }
        marks.emplace(id, Mark::Visiting);
        auto it = scene.instances.find(id);
        if (it != scene.instances.end() && !it->second.parent.empty() &&
            scene.instances.find(it->second.parent) != scene.instances.end())
            self(self, it->second.parent);
        marks[id] = Mark::Done;
    };
    for (const auto& [id, _] : scene.instances) visit(visit, id);
    return issues;
}

} // namespace cse::v17::scene_object

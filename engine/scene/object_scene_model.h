#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cse::warp::scene {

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

// Column-major affine matrix used by the object descriptor layer. World
// transforms are composed as parent * local, so nested non-uniform scales and
// rotations retain their exact affine result, including shear.
struct Matrix4 {
    std::array<double, 16> values{{
        1.0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0
    }};
};

inline Matrix4 matrixFromTransform(const Transform& transform) {
    Matrix4 result;
    const auto& q = transform.rotation;
    const double norm = std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w);
    const double x = q.x / norm, y = q.y / norm, z = q.z / norm, w = q.w / norm;
    const double xx = x*x, yy = y*y, zz = z*z;
    const double xy = x*y, xz = x*z, yz = y*z;
    const double xw = x*w, yw = y*w, zw = z*w;
    auto& m = result.values;

    // Rotation columns are scaled to implement T * R * S.
    m[0] = (1.0 - 2.0*(yy + zz)) * transform.scale.x;
    m[1] = (2.0*(xy + zw)) * transform.scale.x;
    m[2] = (2.0*(xz - yw)) * transform.scale.x;
    m[3] = 0.0;
    m[4] = (2.0*(xy - zw)) * transform.scale.y;
    m[5] = (1.0 - 2.0*(xx + zz)) * transform.scale.y;
    m[6] = (2.0*(yz + xw)) * transform.scale.y;
    m[7] = 0.0;
    m[8] = (2.0*(xz + yw)) * transform.scale.z;
    m[9] = (2.0*(yz - xw)) * transform.scale.z;
    m[10] = (1.0 - 2.0*(xx + yy)) * transform.scale.z;
    m[11] = 0.0;
    m[12] = transform.translation.x;
    m[13] = transform.translation.y;
    m[14] = transform.translation.z;
    m[15] = 1.0;
    return result;
}

inline Matrix4 multiplyMatrices(const Matrix4& lhs, const Matrix4& rhs) {
    Matrix4 result;
    for (size_t column = 0; column < 4; ++column) {
        for (size_t row = 0; row < 4; ++row) {
            double value = 0.0;
            for (size_t k = 0; k < 4; ++k)
                value += lhs.values[k*4 + row] * rhs.values[column*4 + k];
            result.values[column*4 + row] = value;
        }
    }
    return result;
}

inline bool transformPoint(const Matrix4& matrix, const Vec3& point, Vec3& result) {
    const auto& m = matrix.values;
    const double x = m[0]*point.x + m[4]*point.y + m[8]*point.z + m[12];
    const double y = m[1]*point.x + m[5]*point.y + m[9]*point.z + m[13];
    const double z = m[2]*point.x + m[6]*point.y + m[10]*point.z + m[14];
    const double w = m[3]*point.x + m[7]*point.y + m[11]*point.z + m[15];
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
        !std::isfinite(w) || std::abs(w) < 1e-15)
        return false;
    result = {x/w, y/w, z/w};
    return std::isfinite(result.x) && std::isfinite(result.y) && std::isfinite(result.z);
}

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
    // Compact original properties object retained for application-specific fields.
    std::string propertiesJson = "{}";
    std::vector<Extension> extensions;
};

// Controls whether this instance may receive projected Z-Escargot reflections.
enum class ZEscargotPolicy : uint8_t { Default, Allowed, Disabled };

struct Instance {
    std::string id;
    std::string asset;
    std::string parent;
    Transform transform{};
    // Per-instance material resource overrides, keyed by asset material slot.
    std::unordered_map<std::string, std::string> materialOverrides;
    std::vector<std::string> semantic;
    // Compact original properties object retained for application-specific fields.
    std::string propertiesJson = "{}";
    ZEscargotPolicy zEscargotPolicy = ZEscargotPolicy::Default;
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
    return std::isfinite(norm2) && norm2 > 1e-18 &&
           std::abs(t.scale.x) > 1e-12 && std::abs(t.scale.y) > 1e-12 &&
           std::abs(t.scale.z) > 1e-12;
}

inline bool worldMatrix(const Scene& scene, const std::string& instanceId, Matrix4& result) {
    std::unordered_set<std::string> visiting;
    auto compose = [&](auto&& self, const std::string& id, Matrix4& world) -> bool {
        const auto it = scene.instances.find(id);
        if (it == scene.instances.end() || !visiting.insert(id).second ||
            !validTransform(it->second.transform))
            return false;
        const Matrix4 local = matrixFromTransform(it->second.transform);
        if (it->second.parent.empty()) {
            world = local;
            visiting.erase(id);
            return true;
        }
        Matrix4 parent;
        if (!self(self, it->second.parent, parent)) {
            visiting.erase(id);
            return false;
        }
        world = multiplyMatrices(parent, local);
        visiting.erase(id);
        return true;
    };
    return compose(compose, instanceId, result);
}

inline bool partWorldMatrix(const Scene& scene, const std::string& instanceId,
                            const std::string& partId, Matrix4& result) {
    const auto instance = scene.instances.find(instanceId);
    if (instance == scene.instances.end()) return false;
    const auto asset = scene.assets.find(instance->second.asset);
    if (asset == scene.assets.end()) return false;
    const auto part = std::find_if(asset->second.parts.begin(), asset->second.parts.end(),
        [&](const Part& value) { return value.id == partId; });
    if (part == asset->second.parts.end() || !validTransform(part->transform)) return false;
    Matrix4 instanceWorld;
    if (!worldMatrix(scene, instanceId, instanceWorld)) return false;
    result = multiplyMatrices(instanceWorld, matrixFromTransform(part->transform));
    return true;
}

inline std::vector<std::string> instancesWithSemantic(const Scene& scene,
                                                           const std::string& semantic) {
    std::vector<std::string> result;
    for (const auto& entry : scene.instances) {
        const Instance& instance = entry.second;
        const auto asset = scene.assets.find(instance.asset);
        const bool instanceMatch = std::find(instance.semantic.begin(), instance.semantic.end(),
                                             semantic) != instance.semantic.end();
        const bool assetMatch = asset != scene.assets.end() &&
            std::find(asset->second.semantic.begin(), asset->second.semantic.end(),
                      semantic) != asset->second.semantic.end();
        if (instanceMatch || assetMatch) result.push_back(entry.first);
    }
    std::sort(result.begin(), result.end());
    return result;
}

inline std::vector<std::string> partsWithSemantic(const Scene& scene,
                                                  const std::string& assetId,
                                                  const std::string& semantic) {
    std::vector<std::string> result;
    const auto asset = scene.assets.find(assetId);
    if (asset == scene.assets.end()) return result;
    for (const Part& part : asset->second.parts)
        if (std::find(part.semantic.begin(), part.semantic.end(), semantic) != part.semantic.end())
            result.push_back(part.id);
    std::sort(result.begin(), result.end());
    return result;
}

inline bool materialForInstance(const Scene& scene, const std::string& instanceId,
                                const std::string& materialSlot, std::string& materialId) {
    const auto instance = scene.instances.find(instanceId);
    if (instance == scene.instances.end()) return false;
    const auto overrideIt = instance->second.materialOverrides.find(materialSlot);
    if (overrideIt != instance->second.materialOverrides.end()) {
        materialId = overrideIt->second;
        return !materialId.empty();
    }
    const auto asset = scene.assets.find(instance->second.asset);
    if (asset == scene.assets.end()) return false;
    const auto materialIt = asset->second.materials.find(materialSlot);
    if (materialIt == asset->second.materials.end()) return false;
    materialId = materialIt->second;
    return !materialId.empty();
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
            if (!validTransform(part.transform))
                issues.push_back({path + ".transform", "part transform is non-finite, singular, or has a zero quaternion"});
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

} // namespace cse::warp::scene

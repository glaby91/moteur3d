#pragma once

#include <QString>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace cse::warp::scene {

struct MeshVertex {
    std::array<float, 3> position{};
    std::array<float, 3> normal{};
    std::array<float, 2> uv{};
};

struct MeshResource {
    std::string id;
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
};

struct MaterialResource {
    std::string id;
    std::array<float, 4> baseColor{{1.f, 1.f, 1.f, 1.f}};
    float metallic = 0.f;
    float roughness = 1.f;
    float transmission = 0.f;
    float refractiveIndex = 1.5f;
    std::array<float, 3> emissionColor{};
    float emissionIntensity = 0.f;
    std::string baseColorTexture;
    std::string normalTexture;
    std::string metallicRoughnessTexture;
    std::string emissionTexture;
};

bool loadMeshResource(const QString& path, MeshResource& out, QString& error);
bool loadMaterialResource(const QString& path, MaterialResource& out, QString& error);

// Immutable after scene publication. Resources are shared by every instance
// that references the same stable resource ID.
class ResourceCatalog final {
public:
    bool addMesh(MeshResource resource, std::string& error);
    bool addMaterial(MaterialResource resource, std::string& error);
    void seal() noexcept { sealed_ = true; }
    bool sealed() const noexcept { return sealed_; }

    const MeshResource* mesh(const std::string& id) const noexcept;
    const MaterialResource* material(const std::string& id) const noexcept;

private:
    bool sealed_ = false;
    std::unordered_map<std::string, MeshResource> meshes_;
    std::unordered_map<std::string, MaterialResource> materials_;
};

} // namespace cse::warp::scene

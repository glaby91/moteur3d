#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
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

// Encoded image bytes are backend-neutral. A backend may decode or upload the
// data using its own graphics API after the resource pack has been validated.
struct TextureResource {
    std::string id;
    std::string uri;
    std::string mimeType;
    std::vector<std::uint8_t> encodedData;
};

enum class AlphaMode : std::uint8_t {
    Opaque,
    Mask,
    Blend
};

struct MaterialResource {
    std::string id;
    std::array<float, 4> baseColor{{1.f, 1.f, 1.f, 1.f}};
    float metallic = 0.f;
    float roughness = 1.f;
    float transmission = 0.f;
    float refractiveIndex = 1.5f;
    AlphaMode alphaMode = AlphaMode::Opaque;
    float alphaCutoff = 0.4f;
    bool doubleSided = false;
    bool opticalMirror = false;
    std::array<float, 3> emissionColor{};
    float emissionIntensity = 0.f;
    std::string baseColorTexture;
    std::string normalTexture;
    std::string metallicRoughnessTexture;
    std::string emissionTexture;
    // Unknown source material fields remain available to adapters without
    // adding renderer-specific fields to the shared material contract.
    std::string sourcePropertiesJson = "{}";
};

// Immutable after scene publication. Resources are shared by every instance
// that references the same stable resource ID.
class ResourceCatalog final {
public:
    bool addMesh(MeshResource resource, std::string& error);
    bool addMaterial(MaterialResource resource, std::string& error);
    bool addTexture(TextureResource resource, std::string& error);
    void seal() noexcept { sealed_ = true; }
    bool sealed() const noexcept { return sealed_; }

    const MeshResource* mesh(const std::string& id) const noexcept;
    const MaterialResource* material(const std::string& id) const noexcept;
    const TextureResource* texture(const std::string& id) const noexcept;

private:
    bool sealed_ = false;
    std::unordered_map<std::string, MeshResource> meshes_;
    std::unordered_map<std::string, MaterialResource> materials_;
    std::unordered_map<std::string, TextureResource> textures_;
};

} // namespace cse::warp::scene

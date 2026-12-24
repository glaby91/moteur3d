#pragma once

#include "scene_resource_model.h"
#include <QString>
#include <functional>

namespace cse::warp::scene {

bool loadMeshResource(const QString& path, MeshResource& out, QString& error);
bool loadMaterialResource(const QString& path, MaterialResource& out, QString& error);
bool loadTextureResource(const QString& path, const std::string& id,
                         const std::string& uri, const std::string& mimeType,
                         TextureResource& out, QString& error);

struct ResourcePackLoadResult {
    std::shared_ptr<const ResourceCatalog> catalog;
    QString error;
    explicit operator bool() const { return bool(catalog) && error.isEmpty(); }
};

// Loads all declared resources from a warp.resource-pack/1 manifest, verifies
// their SHA-256 digests and texture references, then publishes a sealed catalog.
ResourcePackLoadResult loadResourcePack(const QString& manifestPath);
// Called on the loading thread after each resource has been validated.
using ResourceLoadProgress = std::function<void(int completed, int total)>;
ResourcePackLoadResult loadResourcePack(const QString& manifestPath, const ResourceLoadProgress& progress);

} // namespace cse::warp::scene

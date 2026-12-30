#include "scene_resources.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>

#include <cmath>
#include <cstddef>
#include <utility>

namespace cse::warp::scene {
namespace {

std::string utf8(const QString& value) {
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), std::size_t(bytes.size()));
}

bool readJsonObject(const QString& path, QJsonObject& out, QString& error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Cannot open resource %1: %2").arg(path, file.errorString());
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        error = QStringLiteral("Invalid resource JSON %1: %2")
            .arg(path, parseError.errorString());
        return false;
    }
    out = document.object();
    return true;
}

bool readBytes(const QString& path, QByteArray& out, QString& error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Cannot open resource %1: %2").arg(path, file.errorString());
        return false;
    }
    out = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        error = QStringLiteral("Cannot read resource %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

bool resolvePackPath(const QString& baseDirectory, const QJsonObject& record,
                     QString& path, QString& error) {
    const QString uri = record.value(QStringLiteral("uri")).toString();
    if (uri.isEmpty() || uri.contains(QLatin1Char('\\')) || QDir::isAbsolutePath(uri) ||
        uri.contains(QLatin1Char(':'))) {
        error = QStringLiteral("Resource pack contains an invalid relative URI: %1").arg(uri);
        return false;
    }
    const QString cleanUri = QDir::cleanPath(uri);
    if (cleanUri == QStringLiteral("..") || cleanUri.startsWith(QStringLiteral("../")) ||
        cleanUri != uri) {
        error = QStringLiteral("Resource pack URI escapes its directory: %1").arg(uri);
        return false;
    }
    path = QDir(baseDirectory).filePath(cleanUri);
    return true;
}

bool verifySha256(const QByteArray& bytes, const QJsonObject& record,
                  const QString& path, QString& error) {
    const QByteArray expected = record.value(QStringLiteral("sha256")).toString()
        .toLatin1().toLower();
    if (expected.size() != 64) {
        error = QStringLiteral("Resource pack has no valid SHA-256 for %1").arg(path);
        return false;
    }
    const QByteArray actual = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    if (actual != expected) {
        error = QStringLiteral("SHA-256 mismatch for resource %1").arg(path);
        return false;
    }
    return true;
}

bool readFiniteArray(const QJsonValue& value, float* out, int count) {
    if (!value.isArray()) return false;
    const QJsonArray array = value.toArray();
    if (array.size() != count) return false;
    for (int i = 0; i < count; ++i) {
        if (!array[i].isDouble()) return false;
        const double number = array[i].toDouble();
        if (!std::isfinite(number) || std::abs(number) > 1.e8) return false;
        out[i] = float(number);
    }
    return true;
}

} // namespace

bool loadMeshResource(const QString& path, MeshResource& out, QString& error) {
    QJsonObject root;
    if (!readJsonObject(path, root, error)) return false;
    if (root.value(QStringLiteral("schema")).toString() != QStringLiteral("warp.mesh/1")) {
        error = QStringLiteral("Unsupported mesh resource schema in %1").arg(path);
        return false;
    }
    const QString id = root.value(QStringLiteral("id")).toString();
    const QJsonValue verticesValue = root.value(QStringLiteral("vertices"));
    const QJsonValue indicesValue = root.value(QStringLiteral("indices"));
    if (id.isEmpty() || !verticesValue.isArray() || !indicesValue.isArray()) {
        error = QStringLiteral("Mesh resource requires id, vertices and indices: %1").arg(path);
        return false;
    }
    const QJsonArray vertices = verticesValue.toArray();
    const QJsonArray indices = indicesValue.toArray();
    if (vertices.isEmpty() || vertices.size() > 2000000 ||
        indices.isEmpty() || indices.size() > 6000000 || indices.size() % 3 != 0) {
        error = QStringLiteral("Mesh resource size or index count is invalid: %1").arg(path);
        return false;
    }

    MeshResource candidate;
    candidate.id = utf8(id);
    candidate.vertices.reserve(std::size_t(vertices.size()));
    for (const QJsonValue& value : vertices) {
        if (!value.isArray() || value.toArray().size() != 8) {
            error = QStringLiteral("Mesh vertex must be [px,py,pz,nx,ny,nz,u,v]: %1").arg(path);
            return false;
        }
        const QJsonArray array = value.toArray();
        MeshVertex vertex;
        float fields[8]{};
        if (!readFiniteArray(array, fields, 8)) {
            error = QStringLiteral("Mesh vertex contains invalid values: %1").arg(path);
            return false;
        }
        vertex.position = {{fields[0], fields[1], fields[2]}};
        vertex.normal = {{fields[3], fields[4], fields[5]}};
        vertex.uv = {{fields[6], fields[7]}};
        const double normalLength = std::hypot(double(fields[3]), double(fields[4]),
                                               double(fields[5]));
        if (!std::isfinite(normalLength) || normalLength < 1.e-12) {
            error = QStringLiteral("Mesh vertex normal is zero or non-finite: %1").arg(path);
            return false;
        }
        candidate.vertices.push_back(vertex);
    }
    candidate.indices.reserve(std::size_t(indices.size()));
    for (const QJsonValue& value : indices) {
        if (!value.isDouble()) {
            error = QStringLiteral("Mesh index is not numeric: %1").arg(path);
            return false;
        }
        const int index = value.toInt(-1);
        if (index < 0 || index >= candidate.vertices.size() ||
            double(index) != value.toDouble()) {
            error = QStringLiteral("Mesh index is out of range: %1").arg(path);
            return false;
        }
        candidate.indices.push_back(std::uint32_t(index));
    }
    out = std::move(candidate);
    return true;
}

bool loadMaterialResource(const QString& path, MaterialResource& out, QString& error) {
    QJsonObject root;
    if (!readJsonObject(path, root, error)) return false;
    if (root.value(QStringLiteral("schema")).toString() != QStringLiteral("warp.material/1")) {
        error = QStringLiteral("Unsupported material resource schema in %1").arg(path);
        return false;
    }
    const QString id = root.value(QStringLiteral("id")).toString();
    if (id.isEmpty()) {
        error = QStringLiteral("Material resource id is empty: %1").arg(path);
        return false;
    }
    MaterialResource candidate;
    candidate.id = utf8(id);
    const QJsonValue baseColor = root.value(QStringLiteral("baseColor"));
    if (!baseColor.isUndefined() && !readFiniteArray(baseColor, candidate.baseColor.data(), 4)) {
        error = QStringLiteral("Material baseColor must contain four finite values: %1").arg(path);
        return false;
    }
    const QJsonValue emissionColor = root.value(QStringLiteral("emissionColor"));
    if (!emissionColor.isUndefined() &&
        !readFiniteArray(emissionColor, candidate.emissionColor.data(), 3)) {
        error = QStringLiteral("Material emissionColor must contain three finite values: %1").arg(path);
        return false;
    }
    const auto readScalar = [&](const char* key, float& destination, float minimum, float maximum) {
        const QJsonValue value = root.value(QLatin1String(key));
        if (value.isUndefined()) return true;
        if (!value.isDouble()) return false;
        const double number = value.toDouble();
        if (!std::isfinite(number) || number < minimum || number > maximum) return false;
        destination = float(number);
        return true;
    };
    if (!readScalar("metallic", candidate.metallic, 0.f, 1.f) ||
        !readScalar("roughness", candidate.roughness, .01f, 1.f) ||
        !readScalar("transmission", candidate.transmission, 0.f, 1.f) ||
        !readScalar("refractiveIndex", candidate.refractiveIndex, 1.f, 4.f) ||
        !readScalar("emissionIntensity", candidate.emissionIntensity, 0.f, 100.f) ||
        !readScalar("alphaCutoff", candidate.alphaCutoff, 0.f, 1.f)) {
        error = QStringLiteral("Material scalar is outside its supported range: %1").arg(path);
        return false;
    }
    const QString alphaMode = root.value(QStringLiteral("alphaMode")).toString();
    if (!alphaMode.isEmpty()) {
        if (alphaMode == QStringLiteral("opaque")) candidate.alphaMode = AlphaMode::Opaque;
        else if (alphaMode == QStringLiteral("mask")) candidate.alphaMode = AlphaMode::Mask;
        else if (alphaMode == QStringLiteral("blend")) candidate.alphaMode = AlphaMode::Blend;
        else {
            error = QStringLiteral("Material alphaMode must be opaque, mask or blend: %1").arg(path);
            return false;
        }
    } else if (!root.value(QStringLiteral("alphaMode")).isUndefined()) {
        error = QStringLiteral("Material alphaMode must be a string: %1").arg(path);
        return false;
    }
    const QJsonValue doubleSided = root.value(QStringLiteral("doubleSided"));
    if (!doubleSided.isUndefined() && !doubleSided.isBool()) {
        error = QStringLiteral("Material doubleSided must be boolean: %1").arg(path);
        return false;
    }
    candidate.doubleSided = doubleSided.toBool(false);
    const QJsonValue opticalMirror = root.value(QStringLiteral("opticalMirror"));
    if (!opticalMirror.isUndefined() && !opticalMirror.isBool()) {
        error = QStringLiteral("Material opticalMirror must be boolean: %1").arg(path);
        return false;
    }
    candidate.opticalMirror = opticalMirror.toBool(false);
    candidate.baseColorTexture = utf8(root.value(QStringLiteral("baseColorTexture")).toString());
    candidate.normalTexture = utf8(root.value(QStringLiteral("normalTexture")).toString());
    candidate.metallicRoughnessTexture =
        utf8(root.value(QStringLiteral("metallicRoughnessTexture")).toString());
    candidate.emissionTexture = utf8(root.value(QStringLiteral("emissionTexture")).toString());
    const QJsonValue sourceProperties = root.value(QStringLiteral("sourceProperties"));
    QJsonObject sourceObject=sourceProperties.toObject();
    if (!sourceProperties.isUndefined()) {
        if (!sourceProperties.isObject()) {
            error = QStringLiteral("Material sourceProperties must be an object: %1").arg(path);
            return false;
        }
        const QJsonValue sourceMirror = sourceObject.value(QStringLiteral("opticalMirror"));
        if (opticalMirror.isUndefined() && !sourceMirror.isUndefined()) {
            if (!sourceMirror.isBool()) {
                error = QStringLiteral("Material sourceProperties.opticalMirror must be boolean: %1").arg(path);
                return false;
            }
            candidate.opticalMirror = sourceMirror.toBool();
        }
    }
    // Preserve the same optional authored material fields used by the
    // retained raster backend when they are stored at the material root.
    for(const char* key:{"rasterLighting","reflectivity","roughnessScale",
                         "thinWalled","absorption","thickness","planarReflection","textureDetail",
                         "waterSurface","surfaceModel"}){
        const auto value=root.value(QLatin1String(key));
        if(!value.isUndefined())sourceObject.insert(QLatin1String(key),value);
    }
    if(!sourceObject.isEmpty())
        candidate.sourcePropertiesJson=QString::fromUtf8(
            QJsonDocument(sourceObject).toJson(QJsonDocument::Compact)).toStdString();
    out = std::move(candidate);
    return true;
}

bool loadTextureResource(const QString& path, const std::string& id,
                         const std::string& uri, const std::string& mimeType,
                         TextureResource& out, QString& error) {
    if (id.empty() || uri.empty()) {
        error = QStringLiteral("Texture resource requires a non-empty ID and URI");
        return false;
    }
    QByteArray bytes;
    if (!readBytes(path, bytes, error)) return false;
    if (bytes.isEmpty()) {
        error = QStringLiteral("Texture resource is empty: %1").arg(path);
        return false;
    }
    TextureResource candidate;
    candidate.id = id;
    candidate.uri = uri;
    candidate.mimeType = mimeType;
    candidate.encodedData.assign(reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                 reinterpret_cast<const std::uint8_t*>(bytes.constData()) + bytes.size());
    out = std::move(candidate);
    return true;
}

bool ResourceCatalog::addMesh(MeshResource resource, std::string& error) {
    error.clear();
    if (sealed_) {
        error = "resource catalog is sealed";
        return false;
    }
    if (resource.id.empty() || resource.vertices.empty() || resource.indices.empty() ||
        resource.indices.size() % 3 != 0) {
        error = "mesh resource requires an id, vertices and triangle indices";
        return false;
    }
    for (const MeshVertex& vertex : resource.vertices) {
        for (float value : vertex.position)
            if (!std::isfinite(value)) {
                error = "mesh vertex position is non-finite";
                return false;
            }
        for (float value : vertex.normal)
            if (!std::isfinite(value)) {
                error = "mesh vertex normal is non-finite";
                return false;
            }
        for (float value : vertex.uv)
            if (!std::isfinite(value)) {
                error = "mesh vertex UV is non-finite";
                return false;
            }
        if (std::hypot(double(vertex.normal[0]), double(vertex.normal[1]),
                       double(vertex.normal[2])) < 1.e-12) {
            error = "mesh vertex normal is zero";
            return false;
        }
    }
    for (std::uint32_t index : resource.indices) {
        if (index >= resource.vertices.size()) {
            error = "mesh index is outside the vertex array";
            return false;
        }
    }
    const std::string resourceId = resource.id;
    auto [it, inserted] = meshes_.emplace(resourceId, std::move(resource));
    if (!inserted) {
        error = "duplicate mesh resource id '" + it->first + "'";
        return false;
    }
    return true;
}

bool ResourceCatalog::addMaterial(MaterialResource resource, std::string& error) {
    error.clear();
    if (sealed_) {
        error = "resource catalog is sealed";
        return false;
    }
    if (resource.id.empty()) {
        error = "material resource requires an id";
        return false;
    }
    for (float value : resource.baseColor) {
        if (!std::isfinite(value) || value < 0.f || value > 1.f) {
            error = "material base color must be finite and within [0, 1]";
            return false;
        }
    }
    for (float value : resource.emissionColor) {
        if (!std::isfinite(value) || value < 0.f) {
            error = "material emission color must be finite and non-negative";
            return false;
        }
    }
    if (!std::isfinite(resource.metallic) || resource.metallic < 0.f || resource.metallic > 1.f ||
        !std::isfinite(resource.roughness) || resource.roughness < .01f || resource.roughness > 1.f ||
        !std::isfinite(resource.transmission) || resource.transmission < 0.f || resource.transmission > 1.f ||
        !std::isfinite(resource.refractiveIndex) || resource.refractiveIndex < 1.f || resource.refractiveIndex > 4.f ||
        !std::isfinite(resource.emissionIntensity) || resource.emissionIntensity < 0.f || resource.emissionIntensity > 100.f ||
        !std::isfinite(resource.alphaCutoff) || resource.alphaCutoff < 0.f || resource.alphaCutoff > 1.f) {
        error = "material parameter is outside its supported range";
        return false;
    }
    if (static_cast<std::uint8_t>(resource.alphaMode) > static_cast<std::uint8_t>(AlphaMode::Blend)) {
        error = "material alpha mode is invalid";
        return false;
    }
    const std::string resourceId = resource.id;
    auto [it, inserted] = materials_.emplace(resourceId, std::move(resource));
    if (!inserted) {
        error = "duplicate material resource id '" + it->first + "'";
        return false;
    }
    return true;
}

bool ResourceCatalog::addTexture(TextureResource resource, std::string& error) {
    error.clear();
    if (sealed_) {
        error = "resource catalog is sealed";
        return false;
    }
    if (resource.id.empty() || resource.uri.empty() || resource.encodedData.empty()) {
        error = "texture resource requires an ID, URI and encoded image data";
        return false;
    }
    const std::string resourceId = resource.id;
    auto [it, inserted] = textures_.emplace(resourceId, std::move(resource));
    if (!inserted) {
        error = "duplicate texture resource id '" + it->first + "'";
        return false;
    }
    return true;
}

const MeshResource* ResourceCatalog::mesh(const std::string& id) const noexcept {
    const auto found = meshes_.find(id);
    return found == meshes_.end() ? nullptr : &found->second;
}

const MaterialResource* ResourceCatalog::material(const std::string& id) const noexcept {
    const auto found = materials_.find(id);
    return found == materials_.end() ? nullptr : &found->second;
}

const TextureResource* ResourceCatalog::texture(const std::string& id) const noexcept {
    const auto found = textures_.find(id);
    return found == textures_.end() ? nullptr : &found->second;
}

ResourcePackLoadResult loadResourcePack(const QString& manifestPath) {
    return loadResourcePack(manifestPath, {});
}

ResourcePackLoadResult loadResourcePack(const QString& manifestPath, const ResourceLoadProgress& progress) {
    ResourcePackLoadResult result;
    QJsonObject root;
    if (!readJsonObject(manifestPath, root, result.error)) return result;
    if (root.value(QStringLiteral("schema")).toString() != QStringLiteral("warp.resource-pack/1")) {
        result.error = QStringLiteral("Unsupported resource pack schema in %1").arg(manifestPath);
        return result;
    }
    const QJsonObject resources = root.value(QStringLiteral("resources")).toObject();
    const QJsonValue meshesValue = resources.value(QStringLiteral("meshes"));
    const QJsonValue materialsValue = resources.value(QStringLiteral("materials"));
    const QJsonValue texturesValue = resources.value(QStringLiteral("textures"));
    if (!meshesValue.isArray() || !materialsValue.isArray() || !texturesValue.isArray()) {
        result.error = QStringLiteral("Resource pack requires mesh, material and texture arrays");
        return result;
    }

    const QString baseDirectory = QFileInfo(manifestPath).absolutePath();
    const int total = int(meshesValue.toArray().size() + texturesValue.toArray().size() + materialsValue.toArray().size());
    int completed = 0;
    const auto advance = [&] {
        ++completed;
        if (progress && (completed == total || completed % 16 == 0)) progress(completed, total);
    };
    if (progress) progress(0, total);
    auto catalog = std::make_shared<ResourceCatalog>();
    std::vector<std::string> materialIds;
    const auto loadResourceFile = [&](const QJsonObject& record, QByteArray& bytes,
                                      QString& path) -> bool {
        if (!resolvePackPath(baseDirectory, record, path, result.error) ||
            !readBytes(path, bytes, result.error))
            return false;
        return verifySha256(bytes, record, path, result.error);
    };

    for (const QJsonValue& value : meshesValue.toArray()) {
        if (!value.isObject()) {
            result.error = QStringLiteral("Resource pack mesh entry must be an object");
            return result;
        }
        const QJsonObject record = value.toObject();
        QByteArray bytes;
        QString path;
        if (!loadResourceFile(record, bytes, path)) return result;
        MeshResource mesh;
        if (!loadMeshResource(path, mesh, result.error)) return result;
        if (utf8(record.value(QStringLiteral("id")).toString()) != mesh.id) {
            result.error = QStringLiteral("Mesh ID mismatch in resource pack entry %1").arg(path);
            return result;
        }
        std::string addError;
        if (!catalog->addMesh(std::move(mesh), addError)) {
            result.error = QString::fromStdString(addError);
            return result;
        }
        advance();
    }

    for (const QJsonValue& value : texturesValue.toArray()) {
        if (!value.isObject()) {
            result.error = QStringLiteral("Resource pack texture entry must be an object");
            return result;
        }
        const QJsonObject record = value.toObject();
        QByteArray bytes;
        QString path;
        if (!loadResourceFile(record, bytes, path)) return result;
        TextureResource texture;
        const std::string id = utf8(record.value(QStringLiteral("id")).toString());
        const std::string uri = utf8(record.value(QStringLiteral("uri")).toString());
        const std::string mimeType = utf8(record.value(QStringLiteral("mimeType")).toString());
        if (!loadTextureResource(path, id, uri, mimeType, texture, result.error)) return result;
        std::string addError;
        if (!catalog->addTexture(std::move(texture), addError)) {
            result.error = QString::fromStdString(addError);
            return result;
        }
        advance();
    }

    for (const QJsonValue& value : materialsValue.toArray()) {
        if (!value.isObject()) {
            result.error = QStringLiteral("Resource pack material entry must be an object");
            return result;
        }
        const QJsonObject record = value.toObject();
        QByteArray bytes;
        QString path;
        if (!loadResourceFile(record, bytes, path)) return result;
        MaterialResource material;
        if (!loadMaterialResource(path, material, result.error)) return result;
        if (utf8(record.value(QStringLiteral("id")).toString()) != material.id) {
            result.error = QStringLiteral("Material ID mismatch in resource pack entry %1").arg(path);
            return result;
        }
        materialIds.push_back(material.id);
        std::string addError;
        if (!catalog->addMaterial(std::move(material), addError)) {
            result.error = QString::fromStdString(addError);
            return result;
        }
        advance();
    }

    for (const std::string& id : materialIds) {
        const MaterialResource* material = catalog->material(id);
        const std::string* textureIds[] = {&material->baseColorTexture, &material->normalTexture,
                                           &material->metallicRoughnessTexture, &material->emissionTexture};
        for (const std::string* textureId : textureIds) {
            if (!textureId->empty() && !catalog->texture(*textureId)) {
                result.error = QStringLiteral("Material %1 refers to missing texture %2")
                    .arg(QString::fromStdString(id), QString::fromStdString(*textureId));
                return result;
            }
        }
    }
    catalog->seal();
    result.catalog = std::move(catalog);
    return result;
}

} // namespace cse::warp::scene

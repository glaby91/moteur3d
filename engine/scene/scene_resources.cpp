#include "scene_resources.h"

#include <QFile>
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
        !readScalar("emissionIntensity", candidate.emissionIntensity, 0.f, 100.f)) {
        error = QStringLiteral("Material scalar is outside its supported range: %1").arg(path);
        return false;
    }
    candidate.baseColorTexture = utf8(root.value(QStringLiteral("baseColorTexture")).toString());
    candidate.normalTexture = utf8(root.value(QStringLiteral("normalTexture")).toString());
    candidate.metallicRoughnessTexture =
        utf8(root.value(QStringLiteral("metallicRoughnessTexture")).toString());
    candidate.emissionTexture = utf8(root.value(QStringLiteral("emissionTexture")).toString());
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
        !std::isfinite(resource.emissionIntensity) || resource.emissionIntensity < 0.f || resource.emissionIntensity > 100.f) {
        error = "material parameter is outside its supported range";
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

const MeshResource* ResourceCatalog::mesh(const std::string& id) const noexcept {
    const auto found = meshes_.find(id);
    return found == meshes_.end() ? nullptr : &found->second;
}

const MaterialResource* ResourceCatalog::material(const std::string& id) const noexcept {
    const auto found = materials_.find(id);
    return found == materials_.end() ? nullptr : &found->second;
}

} // namespace cse::warp::scene

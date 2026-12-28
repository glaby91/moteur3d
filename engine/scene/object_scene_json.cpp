#include "object_scene_json.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <algorithm>
#include <utility>

namespace cse::warp::scene {
namespace {
std::string utf8(const QString& value) {
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), size_t(bytes.size()));
}

bool readVec3(const QJsonValue& value, Vec3& out) {
    if (!value.isArray()) return false;
    const QJsonArray a = value.toArray();
    if (a.size() != 3) return false;
    for (const auto& v : a) if (!v.isDouble() || !std::isfinite(v.toDouble())) return false;
    out = {a[0].toDouble(), a[1].toDouble(), a[2].toDouble()};
    return true;
}

bool readQuaternion(const QJsonValue& value, Quaternion& out) {
    if (!value.isArray()) return false;
    const QJsonArray a = value.toArray();
    if (a.size() != 4) return false;
    for (const auto& v : a) if (!v.isDouble() || !std::isfinite(v.toDouble())) return false;
    out = {a[0].toDouble(), a[1].toDouble(), a[2].toDouble(), a[3].toDouble()};
    return true;
}

std::vector<std::string> strings(const QJsonValue& value) {
    std::vector<std::string> out;
    if (!value.isArray()) return out;
    for (const auto& item : value.toArray())
        if (item.isString()) out.push_back(utf8(item.toString()));
    return out;
}

bool parseExtensions(const QJsonValue& value, std::vector<Extension>& out, QString& error,
                     const QString& path) {
    if (value.isUndefined()) return true;
    if (!value.isArray()) {
        error = path + QStringLiteral(": expected an array");
        return false;
    }
    for (const auto& item : value.toArray()) {
        if (!item.isObject()) {
            error = path + QStringLiteral(": extension entry is not an object");
            return false;
        }
        const QJsonObject object = item.toObject();
        Extension extension;
        extension.id = utf8(object.value(QStringLiteral("id")).toString());
        extension.version = utf8(object.value(QStringLiteral("version")).toString());
        extension.dependencies = strings(object.value(QStringLiteral("requires")));
        const QJsonValue data = object.value(QStringLiteral("data"));
        if (!data.isObject()) {
            error = path + QStringLiteral(": extension data must be an object");
            return false;
        }
        extension.dataJson = QString::fromUtf8(QJsonDocument(data.toObject()).toJson(QJsonDocument::Compact)).toStdString();
        if (extension.id.empty() || extension.version.empty()) {
            error = path + QStringLiteral(": extension id or version is empty");
            return false;
        }
        out.push_back(std::move(extension));
    }
    return true;
}

bool parseTransform(const QJsonValue& value, Transform& out, QString& error, const QString& path) {
    if (!value.isObject()) {
        error = path + QStringLiteral(": transform must be an object");
        return false;
    }
    const QJsonObject object = value.toObject();
    if (!readVec3(object.value(QStringLiteral("translation")), out.translation) ||
        !readQuaternion(object.value(QStringLiteral("rotation")), out.rotation) ||
        !readVec3(object.value(QStringLiteral("scale")), out.scale) ||
        !validTransform(out)) {
        error = path + QStringLiteral(": invalid translation, quaternion, or scale");
        return false;
    }
    return true;
}

bool parseMaterials(const QJsonValue& value, std::unordered_map<std::string, std::string>& out,
                    QString& error, const QString& path) {
    if (value.isUndefined()) return true;
    if (!value.isObject()) {
        error = path + QStringLiteral(": materials must be an object");
        return false;
    }
    const QJsonObject object = value.toObject();
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (!it.value().isString() || it.value().toString().isEmpty()) {
            error = path + QStringLiteral(": material resource id is empty");
            return false;
        }
        out.emplace(utf8(it.key()), utf8(it.value().toString()));
    }
    return true;
}

bool parseProperties(const QJsonValue& value, std::vector<std::string>& semanticOut,
                     std::string& rawOut, QString& error, const QString& path) {
    if (value.isUndefined()) {
        semanticOut.clear();
        rawOut = "{}";
        return true;
    }
    if (!value.isObject()) {
        error = path + QStringLiteral(": properties must be an object");
        return false;
    }
    const QJsonObject properties = value.toObject();
    const QJsonValue semanticValue = properties.value(QStringLiteral("semantic"));
    if (!semanticValue.isUndefined() && !semanticValue.isArray()) {
        error = path + QStringLiteral(".semantic: expected an array of strings");
        return false;
    }
    semanticOut.clear();
    if (semanticValue.isArray()) {
        for (const QJsonValue& item : semanticValue.toArray()) {
            if (!item.isString()) {
                error = path + QStringLiteral(".semantic: expected an array of strings");
                return false;
            }
            semanticOut.push_back(utf8(item.toString()));
        }
    }
    rawOut = QJsonDocument(properties).toJson(QJsonDocument::Compact).toStdString();
    return true;
}
} // namespace

bool legacySourceBindings(const Scene& scene, std::vector<LegacySourceBinding>& out,
                          QString& error) {
    out.clear();
    const Extension* sourceMap = nullptr;
    for (const auto& extension : scene.extensions) {
        if (extension.id != "warp.legacy-source-map") continue;
        if (extension.version != "1.0" || sourceMap) {
            error = QStringLiteral("extension warp.legacy-source-map absente, dupliquée ou version non prise en charge");
            return false;
        }
        sourceMap = &extension;
    }
    if (!sourceMap) {
        error = QStringLiteral("extension warp.legacy-source-map/1.0 absente");
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(
        QByteArray::fromStdString(sourceMap->dataJson), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        error = QStringLiteral("données warp.legacy-source-map invalides");
        return false;
    }
    const QJsonObject data = document.object();
    const QJsonValue mapValue = data.value(QStringLiteral("instanceToObjectPart"));
    if (!mapValue.isObject()) {
        error = QStringLiteral("instanceToObjectPart doit être un objet");
        return false;
    }
    const QJsonObject map = mapValue.toObject();
    const QJsonValue declaredCount = data.value(QStringLiteral("sourceInstanceCount"));
    if (!declaredCount.isUndefined() &&
        (!declaredCount.isDouble() || declaredCount.toInt(-1) != map.size())) {
        error = QStringLiteral("sourceInstanceCount ne correspond pas à instanceToObjectPart");
        return false;
    }

    out.reserve(size_t(map.size()));
    for (auto it = map.begin(); it != map.end(); ++it) {
        if (it.key().isEmpty() || !it.value().isObject()) {
            error = QStringLiteral("liaison legacy vide ou mal formée");
            out.clear();
            return false;
        }
        const QJsonObject target = it.value().toObject();
        const QString objectId = target.value(QStringLiteral("object")).toString();
        const QString partId = target.value(QStringLiteral("part")).toString();
        if (objectId.isEmpty() || partId.isEmpty()) {
            error = QStringLiteral("liaison legacy sans objet ou pièce : %1").arg(it.key());
            out.clear();
            return false;
        }
        const auto instance = scene.instances.find(utf8(objectId));
        if (instance == scene.instances.end()) {
            error = QStringLiteral("objet de la liaison legacy absent : %1").arg(objectId);
            out.clear();
            return false;
        }
        const auto asset = scene.assets.find(instance->second.asset);
        if (asset == scene.assets.end() ||
            std::none_of(asset->second.parts.begin(), asset->second.parts.end(),
                [&](const Part& value) { return value.id == utf8(partId); })) {
            error = QStringLiteral("pièce de la liaison legacy absente : %1/%2")
                .arg(objectId, partId);
            out.clear();
            return false;
        }
        out.push_back({utf8(it.key()), utf8(objectId), utf8(partId)});
    }
    std::sort(out.begin(), out.end(), [](const auto& lhs, const auto& rhs) {
        return lhs.sourceInstanceId < rhs.sourceInstanceId;
    });
    return true;
}

bool legacySourceIdsForPart(const Scene& scene, const std::string& objectId,
                            const std::string& partId, std::vector<std::string>& out,
                            QString& error) {
    std::vector<LegacySourceBinding> bindings;
    if (!legacySourceBindings(scene, bindings, error)) {
        out.clear();
        return false;
    }
    out.clear();
    for (const auto& binding : bindings)
        if (binding.objectId == objectId && binding.partId == partId)
            out.push_back(binding.sourceInstanceId);
    return true;
}

JsonLoadResult loadJsonScene(const QString& path) {
    JsonLoadResult result;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        result.error = QStringLiteral("Cannot open object scene %1: %2").arg(path, file.errorString());
        return result;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        result.error = QStringLiteral("Invalid object scene JSON: %1").arg(parseError.errorString());
        return result;
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("schema")).toString() != QStringLiteral("warp.object-scene/1")) {
        result.error = QStringLiteral("Unsupported object scene schema");
        return result;
    }
    result.scene.id = utf8(root.value(QStringLiteral("sceneId")).toString());
    result.scene.revision = utf8(root.value(QStringLiteral("revision")).toString());

    const QJsonValue assetsValue = root.value(QStringLiteral("assets"));
    if (!assetsValue.isArray()) {
        result.error = QStringLiteral("Object scene assets must be an array");
        return result;
    }
    for (const auto& value : assetsValue.toArray()) {
        if (!value.isObject()) { result.error = QStringLiteral("Asset entry is not an object"); return result; }
        const QJsonObject object = value.toObject();
        Asset asset;
        asset.id = utf8(object.value(QStringLiteral("id")).toString());
        if (!parseProperties(object.value(QStringLiteral("properties")), asset.semantic,
                             asset.propertiesJson, result.error,
                             QStringLiteral("assets.") + QString::fromStdString(asset.id) +
                                 QStringLiteral(".properties")) ||
            !parseMaterials(object.value(QStringLiteral("materials")), asset.materials,
                            result.error, QStringLiteral("assets.") + QString::fromStdString(asset.id) + QStringLiteral(".materials")) ||
            !parseExtensions(object.value(QStringLiteral("extensions")), asset.extensions,
                             result.error, QStringLiteral("assets.") + QString::fromStdString(asset.id) + QStringLiteral(".extensions")))
            return result;
        const QJsonValue partsValue = object.value(QStringLiteral("parts"));
        if (!partsValue.isArray()) { result.error = QStringLiteral("Asset parts must be an array"); return result; }
        for (const auto& partValue : partsValue.toArray()) {
            if (!partValue.isObject()) { result.error = QStringLiteral("Asset part is not an object"); return result; }
            const QJsonObject partObject = partValue.toObject();
            Part part;
            part.id = utf8(partObject.value(QStringLiteral("id")).toString());
            part.mesh = utf8(partObject.value(QStringLiteral("mesh")).toString());
            part.materialSlot = utf8(partObject.value(QStringLiteral("materialSlot")).toString());
            if (!partObject.value(QStringLiteral("transform")).isUndefined() &&
                !parseTransform(partObject.value(QStringLiteral("transform")), part.transform,
                                result.error, QStringLiteral("asset part transform")))
                return result;
            part.semantic = strings(partObject.value(QStringLiteral("semantic")));
            asset.parts.push_back(std::move(part));
        }
        if (asset.id.empty() || result.scene.assets.find(asset.id) != result.scene.assets.end()) {
            result.error = QStringLiteral("Asset id is empty or duplicated");
            return result;
        }
        result.scene.assets.emplace(asset.id, std::move(asset));
    }

    const QJsonValue instancesValue = root.value(QStringLiteral("instances"));
    if (!instancesValue.isArray()) {
        result.error = QStringLiteral("Object scene instances must be an array");
        return result;
    }
    for (const auto& value : instancesValue.toArray()) {
        if (!value.isObject()) { result.error = QStringLiteral("Instance entry is not an object"); return result; }
        const QJsonObject object = value.toObject();
        Instance instance;
        instance.id = utf8(object.value(QStringLiteral("id")).toString());
        instance.asset = utf8(object.value(QStringLiteral("asset")).toString());
        instance.parent = utf8(object.value(QStringLiteral("parent")).toString());
        if (!parseProperties(object.value(QStringLiteral("properties")), instance.semantic,
                             instance.propertiesJson, result.error,
                             QStringLiteral("instances.") + QString::fromStdString(instance.id) +
                                 QStringLiteral(".properties")) ||
            !parseTransform(object.value(QStringLiteral("transform")), instance.transform,
                            result.error, QStringLiteral("instances.") + QString::fromStdString(instance.id) + QStringLiteral(".transform")) ||
            !parseMaterials(object.value(QStringLiteral("materialOverrides")), instance.materialOverrides,
                            result.error, QStringLiteral("instances.") + QString::fromStdString(instance.id) + QStringLiteral(".materialOverrides")) ||
            !parseExtensions(object.value(QStringLiteral("extensions")), instance.extensions,
                             result.error, QStringLiteral("instances.") + QString::fromStdString(instance.id) + QStringLiteral(".extensions")))
            return result;
        const auto receiver=object.value(QStringLiteral("properties")).toObject()
            .value(QStringLiteral("zEscargotReceiver"));
        if(!receiver.isUndefined()){
            if(!receiver.isBool()){
                result.error=QStringLiteral("zEscargotReceiver must be a boolean: ")+QString::fromStdString(instance.id);
                return result;
            }
            instance.zEscargotPolicy=receiver.toBool()?ZEscargotPolicy::Allowed:ZEscargotPolicy::Disabled;
        }
        if (instance.id.empty() || result.scene.instances.find(instance.id) != result.scene.instances.end()) {
            result.error = QStringLiteral("Instance id is empty or duplicated");
            return result;
        }
        result.scene.instances.emplace(instance.id, std::move(instance));
    }
    if (!parseExtensions(root.value(QStringLiteral("extensions")), result.scene.extensions,
                         result.error, QStringLiteral("extensions")))
        return result;

    const auto issues = validate(result.scene);
    if (!issues.empty()) {
        result.error = QString::fromStdString(issues.front().path + ": " + issues.front().message);
        return result;
    }
    return result;
}

} // namespace cse::warp::scene

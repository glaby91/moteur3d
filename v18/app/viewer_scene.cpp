#include "viewer_scene.h"
#include "object_scene_json.h"
#include "scene_resources.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <cmath>
#include <stdexcept>
#include <utility>

namespace cse::warp::viewer {
namespace {
[[noreturn]] void fail(const QString& message) {
    throw std::runtime_error(message.toStdString());
}

QByteArray read(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) fail(path + " — " + file.errorString());
    const auto bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) fail(path + " — " + file.errorString());
    return bytes;
}

QByteArray verified(const QDir& dir, const QJsonObject& record, const QString& filename) {
    if (record.value("uri").toString() != filename) fail("Référence manquante ou inattendue pour " + filename);
    const auto bytes = read(dir.filePath(filename));
    if (QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() !=
        record.value("sha256").toString().toLatin1())
        fail("Échec du contrôle SHA-256 de " + filename);
    return bytes;
}

scene::Vec3 vector3(const QJsonValue& value) {
    const auto a = value.toArray();
    if (a.size() != 3 || !a[0].isDouble() || !a[1].isDouble() || !a[2].isDouble())
        fail("Coordonnées de scène invalides");
    return {a[0].toDouble(), a[1].toDouble(), a[2].toDouble()};
}
} // namespace

Scene load(const QString& folder) {
    const QDir dir(folder);
    const auto path = dir.filePath("scene-resources.json");
    const auto manifest = QJsonDocument::fromJson(read(path)).object();
    const auto revision = manifest.value("sceneRevision").toString();
    if (manifest.value("schema") != "warp.resource-pack/1" || revision.isEmpty())
        fail("Manifeste de ressources incompatible");

    verified(dir, manifest.value("scene").toObject(), "scene.json");
    auto data = scene::loadJsonScene(dir.filePath("scene.json"));
    if (!data) fail(data.error);
    if (QString::fromStdString(data.scene.revision) != revision)
        fail("La révision de la scène diffère de celle du manifeste");
    const auto pack = scene::loadResourcePack(path);
    if (!pack) fail(pack.error);
    Scene result;
    result.runtime = std::make_shared<scene::Runtime>();
    std::string error;
    if (!result.runtime->initialize(std::move(data.scene), pack.catalog, error))
        throw std::runtime_error(error);

    const auto docs = manifest.value("documents").toObject();
    auto document = [&](const QString& name, const QString& schema) {
        const auto bytes = verified(dir, docs.value(name).toObject(), name + ".json");
        const auto object = QJsonDocument::fromJson(bytes).object();
        if (object.value("sceneRevision").toString() != revision || object.value("schema").toString() != schema)
            fail("Document de scène incompatible — " + name);
        return object;
    };
    const auto cameraSet = document("cameras", "warp.camera-set/1");
    auto cameras = cameraSet.value("cameras").toArray();
    if (cameraSet.contains("openingView")) cameras.prepend(cameraSet.value("openingView"));
    if (cameras.isEmpty()) fail("Aucune caméra dans le fichier de scène");
    QSet<QString> ids;
    for (const auto& value : cameras) {
        const auto obj = value.toObject();
        Viewpoint p;
        p.id = obj.value("id").toString();
        p.title = obj.value("name").toString(p.id);
        p.preview = obj.value("preview").toBool();
        p.camera.position = vector3(obj.value("position"));
        p.camera.target = vector3(obj.value("target"));
        p.camera.verticalFovDegrees = obj.value("fovDegrees").toDouble();
        if (p.id.isEmpty() || ids.contains(p.id) ||
            p.camera.verticalFovDegrees <= 1 || p.camera.verticalFovDegrees >= 179)
            fail("Caméra invalide — " + p.id);
        ids.insert(p.id);
        result.viewpoints.push_back(std::move(p));
    }
    const auto defaults = document("lighting", "warp.scene-lighting/1").value("defaults").toObject();
    const auto ambient = defaults.value("ambient").toObject();
    const auto sun = defaults.value("sun").toObject();
    const auto rgb = vector3(ambient.value("color"));
    result.lighting.ambientColor = {rgb.x, rgb.y, rgb.z};
    result.lighting.ambientIntensity = ambient.value("intensity").toDouble();
    result.lighting.hourOfDay = defaults.value("hour").toDouble();
    result.lighting.hasSun = !sun.isEmpty();
    if (result.lighting.hasSun) {
        result.lighting.sun.direction = vector3(sun.value("direction"));
        result.lighting.sun.intensity = sun.value("intensity").toDouble();
    }
    return result;
}
} // namespace cse::warp::viewer

#include "viewer_scene.h"
#include "../../engine/render/function_profile.h"

#include "object_scene_json.h"
#include "scene_resources.h"
#include "../../v17/weather/solar_cycle.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <cmath>
#include <algorithm>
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

Scene load(const QString& folder) { return load(folder, {}); }

Scene load(const QString& folder, const LoadProgress& progress) {
    cse::warp::profile::Activity timing(cse::warp::profile::ActivityId::SceneLoad);
    const auto report = [&](const QString& stage, int done=0, int total=0) {
        if (progress) progress(stage, done, total);
    };
    report("Vérification du manifeste");
    const QDir dir(folder);
    const auto path = dir.filePath("scene-resources.json");
    const auto manifestBytes=read(path);
    const auto manifest = QJsonDocument::fromJson(manifestBytes).object();
    const auto revision = manifest.value("sceneRevision").toString();
    if (manifest.value("schema") != "warp.resource-pack/1" || revision.isEmpty())
        fail("Manifeste de ressources incompatible");

    verified(dir, manifest.value("scene").toObject(), "scene.json");
    report("Lecture des objets et placements");
    auto data = scene::loadJsonScene(dir.filePath("scene.json"));
    if (!data) fail(data.error);
    if (QString::fromStdString(data.scene.revision) != revision)
        fail("La révision de la scène diffère de celle du manifeste");
    report("Chargement des ressources");
    const auto pack = [&] {
      cse::warp::profile::Activity timing(cse::warp::profile::ActivityId::SceneResources);
      return scene::loadResourcePack(path, [&](int done, int total) {
        report("Validation des maillages, textures et matériaux", done, total);
      });
    }();
    if (!pack) fail(pack.error);
    Scene result;
    result.runtime = std::make_shared<scene::Runtime>();
    std::string error;
    report("Assemblage de la scène");
    {
        cse::warp::profile::Activity timing(cse::warp::profile::ActivityId::ScenePublish);
        if (!result.runtime->initialize(std::move(data.scene), pack.catalog, error))
            throw std::runtime_error(error);
    }

    const auto docs = manifest.value("documents").toObject();
    auto document = [&](const QString& name, const QString& schema) {
        const auto bytes = verified(dir, docs.value(name).toObject(), name + ".json");
        const auto object = QJsonDocument::fromJson(bytes).object();
        if (object.value("sceneRevision").toString() != revision || object.value("schema").toString() != schema)
            fail("Document de scène incompatible — " + name);
        return object;
    };
    report("Chargement des caméras et de l’éclairage");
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
        p.camera.fieldOfViewDegrees = obj.value("fovDegrees").toDouble();
        const auto fovAxis = obj.value("fovAxis").toString();
        if (fovAxis == "horizontal" || (fovAxis.isEmpty() && revision.startsWith("V17.")))
            p.camera.fieldOfViewAxis = render::FieldOfViewAxis::Horizontal;
        else if (fovAxis.isEmpty() || fovAxis == "vertical")
            p.camera.fieldOfViewAxis = render::FieldOfViewAxis::Vertical;
        else
            fail("Axe FOV invalide — " + p.id);
        if (p.id.isEmpty() || ids.contains(p.id) ||
            p.camera.fieldOfViewDegrees <= 1 || p.camera.fieldOfViewDegrees >= 179)
            fail("Caméra invalide — " + p.id);
        ids.insert(p.id);
        result.viewpoints.push_back(std::move(p));
    }
    const auto lightingDocument=document("lighting", "warp.scene-lighting/1");
    const auto defaults = lightingDocument.value("defaults").toObject();
    const auto ambient = defaults.value("ambient").toObject();
    const auto sun = defaults.value("sun").toObject();
    const auto rgb = vector3(ambient.value("color"));
    result.lighting.ambientColor = {rgb.x, rgb.y, rgb.z};
    result.lighting.ambientIntensity = ambient.value("intensity").toDouble();
    result.lighting.hourOfDay = defaults.value("hour").toDouble();
    result.lighting.hasSun = !sun.isEmpty();
    if (result.lighting.hasSun) {
        result.lighting.sun.direction = vector3(sun.value("direction"));
        // V17's renderer evaluates the solar path from the scene hour.
        if (revision.startsWith("V17.") || lightingDocument.value("solarModel").toString()=="legacy-v17") {
            const auto motion=cse::weather::solarMotion(float(result.lighting.hourOfDay));
            result.lighting.sun.direction={motion.east,motion.up,motion.north};
        }
        result.lighting.sun.intensity = sun.value("intensity").toDouble();
    }
    result.lighting.shadowHour=result.lighting.shadowPrefetchHour=result.lighting.hourOfDay;
    for (const auto& value : lightingDocument.value("lights").toArray()) {
        const auto obj=value.toObject();
        if (!obj.contains("position") || !obj.contains("color")) continue;
        render::PointLight light;
        light.id=obj.value("id").toString().toStdString();
        light.position=vector3(obj.value("position"));
        const auto color=vector3(obj.value("color"));
        const double scale=std::max({color.x,color.y,color.z}) > 1.0 ? 255.0 : 1.0;
        auto linear=[scale](double x) { x=std::clamp(x/scale,0.0,1.0); return x<=.04045 ? x/12.92 : std::pow((x+.055)/1.055,2.4); };
        light.color={linear(color.x),linear(color.y),linear(color.z)};
        light.intensity=obj.value("intensity").toDouble(1);
        light.radius=obj.value("radius").toDouble(1);
        light.enabled=obj.value("enabled").toBool(true);
        light.exterior=obj.value("group").toString()=="exterior";
        if (obj.contains("direction") && obj.contains("coneCos")) {
            light.spot=true; light.emissionDirection=vector3(obj.value("direction"));
            light.coneCos=obj.value("coneCos").toDouble(-1);
        }
        if (!light.id.empty() && light.radius>0) result.lighting.localLights.push_back(light);
    }
    // Resource hashes were verified by loadResourcePack, and the scene,
    // camera and lighting hashes by verified(). Sort records for a stable
    // fingerprint independent of resource array order.
    result.manifestSha256=QString::fromLatin1(
        QCryptographicHash::hash(manifestBytes,QCryptographicHash::Sha256).toHex());
    std::vector<std::pair<QString,QJsonObject>> records;
    const auto addRecord=[&](const QString& kind,const QJsonObject& record) {
        records.emplace_back(kind+QStringLiteral("/")+record.value("uri").toString()+
            QStringLiteral("/")+record.value("id").toString(),
            QJsonObject{{"kind",kind},{"record",record}});
    };
    addRecord("scene",manifest.value("scene").toObject());
    addRecord("document",docs.value("cameras").toObject());
    addRecord("document",docs.value("lighting").toObject());
    const auto resources=manifest.value("resources").toObject();
    for(const auto& kind:{QStringLiteral("meshes"),QStringLiteral("materials"),QStringLiteral("textures")})
        for(const auto& entry:resources.value(kind).toArray())addRecord(kind,entry.toObject());
    std::sort(records.begin(),records.end(),[](const auto& a,const auto& b){return a.first<b.first;});
    QJsonArray fingerprintRecords;
    for(const auto& record:records)fingerprintRecords.append(record.second);
    result.resourceCount=int(records.size());
    result.resourceFingerprint=QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(fingerprintRecords).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
    report("Scène chargée", 1, 1);
    return result;
}
} // namespace cse::warp::viewer


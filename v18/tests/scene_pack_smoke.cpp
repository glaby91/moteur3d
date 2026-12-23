#include "object_scene_json.h"
#include "object_scene_runtime.h"
#include "render_request.h"
#include "scene_resources.h"

#include <QCoreApplication>
#include <QString>

#include <iostream>
#include <memory>
#include <string>
#include <utility>

namespace {

int fail(const std::string& message) {
    std::cerr << "V18 scene-pack smoke failed: " << message << '\n';
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (argc != 3) return fail("usage: scene_pack_smoke <scene.json> <scene-resources.json>");

    auto sceneLoad =
        cse::warp::scene::loadJsonScene(QString::fromLocal8Bit(argv[1]));
    if (!sceneLoad) return fail(sceneLoad.error.toStdString());
    if (sceneLoad.scene.revision != "V17.653" || sceneLoad.scene.assets.size() != 249 ||
        sceneLoad.scene.instances.size() != 5108)
        return fail("scene revision or object/placement counts do not match V17.653");

    const cse::warp::scene::ResourcePackLoadResult packLoad =
        cse::warp::scene::loadResourcePack(QString::fromLocal8Bit(argv[2]));
    if (!packLoad) return fail(packLoad.error.toStdString());
    if (!packLoad.catalog->texture("tex_v653_zorb_mural"))
        return fail("geode mural albedo texture is missing from the resource pack");

    auto runtime = std::make_shared<cse::warp::scene::Runtime>();
    std::string runtimeError;
    if (!runtime->initialize(std::move(sceneLoad.scene), packLoad.catalog, runtimeError))
        return fail(runtimeError);
    const auto& instances = runtime->scene().instances;
    const auto left = instances.find("v17.653.geode.left");
    const auto right = instances.find("v17.653.geode.right");
    if (left == instances.end() || right == instances.end() ||
        left->second.asset != right->second.asset)
        return fail("left and right geodes are missing or do not share their asset");
    const auto view = cse::warp::render::makeSceneDrawView(runtime);
    if (!view.items || view.itemCount != 7215 || view.resources != packLoad.catalog)
        return fail("render view does not expose all 7215 parts with the loaded catalog");
    bool leftMural = false;
    bool rightMural = false;
    for (std::size_t i = 0; i < view.itemCount; ++i) {
        const auto& item = view.items[i];
        if (!item.mesh || !item.material)
            return fail("runtime published a draw item with an unresolved resource");
        if (item.material->baseColorTexture == "tex_v653_zorb_mural") {
            if (item.instanceId == left->first) leftMural = true;
            if (item.instanceId == right->first) rightMural = true;
        }
    }
    if (!leftMural || !rightMural)
        return fail("the mural texture must be bound to both geodes");

    std::cout << "V18 scene-pack smoke passed: 249 assets, 5108 placements, "
              << view.itemCount << " resolved draw items, mural on both geodes.\n";
    return 0;
}

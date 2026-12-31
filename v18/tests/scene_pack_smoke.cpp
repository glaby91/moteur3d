#include "object_scene_json.h"
#include "object_scene_runtime.h"
#include "render_request.h"
#include "scene_resources.h"

#include <QCoreApplication>
#include <QString>

#include <algorithm>
#include <cmath>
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
    const bool kinetic = sceneLoad.scene.revision == "SCENE-18.002" ||
                         sceneLoad.scene.revision == "SCENE-18.003";
    const bool legacy = sceneLoad.scene.revision == "V17.653";
    if ((!legacy && !kinetic) || sceneLoad.scene.assets.size() != (kinetic ? 252u : 249u) ||
        sceneLoad.scene.instances.size() != (kinetic ? 5177u : 5114u))
        return fail("scene revision or object/placement counts do not match the civic scene");

    const auto& placements = sceneLoad.scene.instances;
    const auto water = placements.find("v17_000530");
    const auto mosaic = placements.find("inst_v8_pool_floor_tesserae_uv");
    if (water == placements.end() || mosaic == placements.end())
        return fail("pool water or finished floor missing");
    const double waterTop = water->second.transform.translation.y + water->second.transform.scale.y * 0.5;
    const double floorTop = mosaic->second.transform.translation.y;
    if (std::abs((waterTop - floorTop) - 3.0) > 1e-6)
        return fail("pool water depth is not 3 metres");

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
    if (kinetic) {
        const double positions[3][3]={{-19,.1555,43},{1,.045,53},{19,.1555,43}};
        for (int i=0;i<3;++i) {
            const auto id=std::string("kinetic.0")+std::to_string(i+1)+".base";
            const auto base=instances.find(id);
            if (base==instances.end()) return fail("kinetic sculpture base is missing");
            const auto& p=base->second.transform.translation;
            if (std::abs(p.x-positions[i][0])>1e-6 || std::abs(p.y-positions[i][1])>1e-6 ||
                std::abs(p.z-positions[i][2])>1e-6)
                return fail("kinetic sculpture base placement differs from the verified scene");
        }
    }
    const auto view = cse::warp::render::makeSceneDrawView(runtime);
    const std::size_t expectedParts=kinetic ? 7302u : 7221u;
    if (!view.items || view.itemCount != expectedParts || view.resources != packLoad.catalog)
        return fail("render view does not expose all scene parts with the loaded catalog");
    bool leftMural = false;
    bool rightMural = false;
    std::size_t upright = 0;
    for (std::size_t i = 0; i < view.itemCount; ++i) {
        const auto& item = view.items[i];
        if (!item.mesh || !item.material)
            return fail("runtime published a draw item with an unresolved resource");
        const auto& texture = item.material->baseColorTexture;
        if (texture == "tex_v653_zorb_mural") {
            if (item.instanceId == left->first) leftMural = true;
            if (item.instanceId == right->first) rightMural = true;
        }
        // Check the published geometry, independently of the importer's mesh IDs.
        // These particular local meshes all have +Y up, with row 0 at the top.
        if (texture == "tex_cse_energetik_fresco" || texture == "tex_v653_zorb_mural" ||
            texture == "tex_v604_mosaic_panel" || texture == "tex_cse_icecream_side_sign" ||
            texture.rfind("tex_v7_engraving_", 0) == 0 || texture.rfind("tex_v8_swim_number_", 0) == 0) {
            const auto& vertices = item.mesh->vertices;
            const auto [low, high] = std::minmax_element(vertices.begin(), vertices.end(),
                [](const auto& a, const auto& b) { return a.position[1] < b.position[1]; });
            if (vertices.empty() || !(low->uv[1] > high->uv[1]))
                return fail("invalid vertical UV orientation on " + item.instanceId + "/" + item.partId);
            if (texture == "tex_cse_energetik_fresco") {
                const float firstRow = low->position[1] < 1.f ? 0.5f : 0.f;
                if (high->uv[1] != firstRow || low->uv[1] != firstRow + 0.5f)
                    return fail("pool mural panels do not meet at the texture midpoint");
            }
            ++upright;
        }
    }
    if (!leftMural || !rightMural)
        return fail("the mural texture must be bound to both geodes");
    // Two geodes with 310 facets each, 8 mural panels, 8 inscriptions,
    // 10 lane signs, 2 facade mosaics and the 2 sides of the truck.
    if (upright != 650) return fail("unexpected number of oriented surfaces");

    std::cout << "V18 scene-pack smoke passed: " << (kinetic ? "kinetic scene" : "V17.653") << ", "
              << view.itemCount << " resolved draw items, mural on both geodes, "
              << upright << " upright textured parts.\n";
    return 0;
}


# CSE WARP 18

WARP 18 starts from version-neutral scene and resource contracts in the shared
engine modules. The V18 target does not include V16/V17 runtime headers, scene
builders, UI types, or backend dispatch code.

A scene describes reusable assets, their mesh parts, material slots and object
placements. The neutral resource catalog loads meshes, PBR materials and
encoded textures once, with resource-pack SHA-256 checks.
After the catalog is sealed and the scene is published, each runtime draw item
contains the placement matrix plus resolved mesh and material resources. A
backend can instance the same mesh at many placements and apply per-instance
material overrides without rewriting the geometry.

Physics and scene-script threads submit local-transform commands. The render
thread applies each batch at a frame boundary, recomputes only affected
subtrees and updates only those draw-item transforms. It does not rebuild the
mesh resources or the full scene geometry for a moving object.

V16/V17 scene formats remain accepted only by an offline conversion or import
adapter. That adapter must emit the neutral object, mesh and material formats;
the renderer and V18 runtime must not call a V16/V17 scene builder or store a
V16/V17 scene object.

## Windows preview · V18.005

Extract the versioned folder and run **CSE_WARP.exe**. The first view frames the
two geodes. The camera menu also exposes the scene's 45 authored views. Drag with
the left button to look around, use ZQSD/WASD or arrows to fly, Space/Ctrl for
height, Shift for speed and the wheel for field of view. R returns to the
selected view. F11 toggles full screen and F12 saves the DX11 frame as PNG.
The initial window fits the available desktop, including 1366 × 768 displays.
The camera document supplies an optional `openingView` and `preview` flags.
Without them the viewer opens and captures the first authored camera.

The optional `warp_viewer` target uses the public frame contract in
`engine/render/render_request.h`. DX11 uploads local geometry once, groups
opaque placements by material and mesh, and sorts transmissive surfaces by
depth. A new transform revision updates changed instance ranges. A camera
move reuses the geometry, material textures and directional shadow map.
The frame timer includes Present. It is not a GPU benchmark.
Each draw-item mesh has one local axis-aligned box. The DX11 camera pass
transforms its eight corners and skips an instance when the whole box lies
outside one clip plane. Visible instance transforms are compacted by the
existing material and mesh batches. The directional shadow pass still includes
off-camera objects so their cast shadows remain visible. Objects whose boxes
intersect the view are drawn in full. This pass does not resolve occlusion.

The preview uses the scene's ambient and solar defaults, albedo, metallic,
roughness, emission, alpha cutouts and simple transmission. Glossy surfaces
sample an analytic sky and ground. Local lights, true scene reflections,
Vulkan, LumaTrace, physics and scripts are outside this first viewer.

## V17.653 scene conversion

The [official object archive](https://github.com/glaby91/moteur3d-scene/releases/download/scene-reflect-V17.653/V17.653-object-scene-v1.zip)
is maintained in the scene repository. The offline converter writes the
`warp.object-scene/1` descriptor, resource pack, cameras and lighting to a
local directory. It deduplicates 1,080 meshes by content, keeps the transforms
for 5,108 placements, and verifies resource references and SHA-256 digests.
Both geodes share one asset.

The civic archive mixes UV origins. The offline converter normalizes the
bottom-origin mural panels, engravings, lane numbers and far-side truck sign
before hashing the meshes. No per-frame correction or texture copy is needed.
The upright geode and facade mosaics keep their original UVs.

The source-scene sidecar may retain source revision labels for traceability.
Those labels are metadata and do not determine the V18 engine ABI or runtime.

## Quick Windows check

[v18-contracts.yml](../.github/workflows/v18-contracts.yml) verifies the
release archive against the pinned SHA-256, converts it in the runner's
temporary directory and builds the smoke executable with its V18 library.
The job has a 20-minute ceiling. CTest allows 180 seconds for the smoke,
which checks the revision, 249 assets, 5,108 placements, 7,215 resolved
parts, the mural binding on both geodes and the vertical orientation of 650
textured parts, including the seam between the two mural rows. This exercises the render
request's draw view without a GPU or a graphical application.

Pushes on `feature/warp-v18-object-runtime` also build the viewer, deploy Qt
and the converted scene, and run the packaged executable with Microsoft's
software D3D11 driver. The check reads back the opening shot and all 45
authored cameras, rejects uniform frames and retains six PNGs plus a log.
The same runner reuses the scene
conversion and library. A manual run can disable the viewer. The output ZIP
has one versioned directory with the executable, launcher, x64 Visual C++
runtime libraries, scene and build metadata.

To reproduce from the repository root with Qt Core, CMake and Python installed,
place the verified archive in the root and use a fresh output directory.

```sh
python v18/tools/import_legacy_scene.py V17.653-object-scene-v1.zip build-v18/scene
cmake -S v18 -B build-v18 -DBUILD_TESTING=ON -DV18_TEST_SCENE_DIR:PATH="$PWD/build-v18/scene"
cmake --build build-v18 --config Release --target warp_v18_scene_pack_smoke --parallel 4
ctest --test-dir build-v18 -C Release --verbose --no-tests=error -L '^v18$' -L '^quick$'
```

For the viewer add `-DWARP_BUILD_DX11_VIEWER=ON` to the configure command
with Qt Widgets, MSVC 2022 and the Windows SDK installed. Build the target
`warp_viewer` and start `CSE_WARP.exe --scene <converted scene directory>`.
The Windows SDK compiles the shaders into the executable. Use `--software`
to force WARP and `--capture-dir <output directory>` for the six preview views.
Add `--check-all-views` to also check all the other cameras without saving extra PNGs.

## Profilage global V18.010

Le bouton **Profilage** ouvre une fenêtre séparée et active la collecte.
Fermer la fenêtre ou décocher **Mesures actives** arrête la collecte.
`CSE_WARP.exe --profile` l’active dès le chargement de la scène.

- **Image CPU / GPU** affiche les durées exclusives des sections instrumentées
  du thread de rendu, avec parts, durées inclusives, maxima et appels.
  La barre CPU couvre le temps écoulé dans le backend, y compris les attentes.
  Les temps GPU proviennent des horodatages disponibles et peuvent être
  différés. Ils ne s’additionnent pas aux temps CPU.
- **Threads CPU** présente le travail cumulé des threads auxiliaires instrumentés.
  Les temps se chevauchent et peuvent dépasser la durée d’une image.
- **Fonctionnalités** agrège les activités de l’application, dont le chargement,
  les ressources, la préparation des images, les backends, la physique,
  la navigation, l’interface et les démarrages audio. Les totaux peuvent se chevaucher.
- **Exporter JSON** enregistre les 120 derniers profils d’image au maximum et
  les compteurs d’activité. La vue image moyenne les 30 derniers profils.

La collecte est facultative. Une image est demandée toutes les 500 ms pendant
la collecte, en plus des changements de scène ou de caméra. Les sections
instrumentées sont des fonctions et passes choisies. Les boucles par pixel,
triangle et instruction shader ne sont pas chronométrées individuellement.
Les horodatages GPU dépendent du backend et du pilote. Le coût de l’instrumentation
et la précision des mesures restent à vérifier sur la machine cible.

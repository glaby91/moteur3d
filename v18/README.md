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

The current V18 target is still the scene contract/runtime library. Existing
raster and LumaTrace backends have not yet been ported to draw these items, so a
complete WARP renderer is not claimed. The version-neutral frame contract is in
`engine/render/render_request.h`: it carries an object runtime, camera, output
target, scene-script lighting, render options and telemetry. It has no Qt, V16
or V17 public types. The next backend step is a DX11 raster adapter that
consumes the draw list, followed by Vulkan and LumaTrace adapters.

## V17.653 scene conversion

The [official object archive](https://github.com/glaby91/moteur3d-scene/releases/download/scene-reflect-V17.653/V17.653-object-scene-v1.zip)
is maintained in the scene repository. The offline converter writes the
`warp.object-scene/1` descriptor, resource pack, cameras and lighting to a
local directory. It deduplicates 1,080 meshes by content, keeps the transforms
for 5,108 placements, and verifies resource references and SHA-256 digests.
Both geodes share one asset.

The source-scene sidecar may retain source revision labels for traceability.
Those labels are metadata and do not determine the V18 engine ABI or runtime.

## Quick Windows check

[v18-contracts.yml](../.github/workflows/v18-contracts.yml) verifies the
release archive against the pinned SHA-256, converts it in the runner's
temporary directory and builds the smoke executable with its V18 library.
The job has a 20-minute ceiling. CTest allows 180 seconds for the smoke,
which checks the revision, 249 assets, 5,108 placements, 7,215 resolved
parts and the mural binding on both geodes. This exercises the render
request's draw view without a GPU or a graphical application.

To reproduce from the repository root with Qt Core, CMake and Python installed,
place the verified archive in the root and use a fresh output directory.

```sh
python v18/tools/import_legacy_scene.py V17.653-object-scene-v1.zip build-v18/scene
cmake -S v18 -B build-v18 -DBUILD_TESTING=ON -DV18_TEST_SCENE_DIR:PATH="$PWD/build-v18/scene"
cmake --build build-v18 --config Release --target warp_v18_scene_pack_smoke --parallel 4
ctest --test-dir build-v18 -C Release --verbose --no-tests=error -L '^v18$' -L '^quick$'
```

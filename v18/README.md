# CSE WARP 18

WARP 18 starts from version-neutral scene and resource contracts in the shared
engine modules. The V18 target does not include V16/V17 runtime headers, scene
builders, UI types, or backend dispatch code.

A scene describes reusable assets, their mesh parts, material slots and object
placements. The neutral resource catalog loads meshes and PBR materials once.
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
complete WARP renderer is not claimed. The next backend step is a version-neutral
render request and a DX11 raster adapter that consumes the draw list, followed
by Vulkan and LumaTrace adapters.

The source-scene sidecar may retain source revision labels for traceability.
Those labels are metadata and do not determine the V18 engine ABI or runtime.

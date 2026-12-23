# WARP 18 dependency cutover

## Why a new engine boundary

The module registry currently mixes reusable algorithms with V16/V17 scene and
application APIs. The V18 target must select modules by their neutral contracts,
not by relabeling old sources with an engines field. A module only moves to V18
after its public inputs, state and outputs no longer name V16/V17 types.

At the start of this cutover the registry had 49 modules: 47 were tagged for
the existing V16/V17 targets and two were V18 scene-contract modules. With
scene_resources registered, the V18 slice consists of three modules. This is a
deliberately small boundary, not a claim that the renderer has been ported.

## V17.653 scene package boundary

The current V17.653 object sidecar describes 249 reusable asset definitions and
5,108 object placements. It still points to 15 legacy geometry documents by
document-and-mesh key; its source map records 7,215 original scene instances.
The triangle and source-format documents are not themselves neutral
warp.mesh/1 files.

That makes the import boundary explicit: an offline converter must resolve the
old document-and-mesh references, write neutral mesh/material resources, and
preserve object placement and part transforms. The V18 runtime then loads only
the converted files. Counts and image parity must be compared before the old
scene reader is removed.

## What is neutral now

| Module | Contract |
|---|---|
| object_scene_model | Object, asset, part, semantic, transform and material-slot data |
| scene_resources | Shared mesh and PBR material resources; immutable after seal |
| object_scene_runtime | Instance hierarchy, local-transform command queue, world matrices and stable draw items |

The runtime validates every referenced mesh and material before publishing a
scene. Draw items hold resolved resource pointers as well as IDs. Moving an
instance updates matrices in its affected subtree; it leaves mesh data and
materials untouched.

## Where the old dependency remains

| Existing code | Remaining dependency | Cutover boundary |
|---|---|---|
| scene_runtime, d3d11_mesh, lumatrace_cpu, zreflect_optical | The flattened m3d scene and/or V16 runtime | Keep as V16/V17 adapters; create V18 backend input from draw items |
| d3d11_raster, vulkan_raster, lumatrace_gpu_compute, lumatrace2, z_escargot | Backend orchestration consumes existing scene/runtime structures | Port one backend at a time behind the neutral render request |
| v17_ui, scene_profile_manager, native_backend_modules | V17 window, profile and backend ABI | Replace at the V18 application boundary; do not make the object runtime depend on them |
| legacy_scene_reader and V17 scene import/conversion | Source file formats and old scene metadata | Keep in an offline importer; emit neutral object/mesh/material files |

The engines field is a compatibility/build selector. It does not prove that a
module is version-independent. Existing entries stay unchanged until their
source/API has been audited and the corresponding port is usable.

## Migration order

1. Finish the scene/resource/runtime contract and keep it buildable without
   V16/V17 headers.
2. Define a small V18 render request: camera, target extent, exposure, lighting
   inputs and a read-only draw-item span.
3. Port the DirectX 11 raster adapter first because it provides the simplest
   visible placement/parity check; use object instances without flattening
   them into a V16/V17 scene.
4. Port Vulkan raster and LumaTrace through the same request, preserving their
   algorithms behind adapter code while replacing legacy scene access.
5. Keep script and physics worker threads on command queues. Neither thread may
   mutate backend buffers or rebuild the whole world BVH during a frame.
6. Move scene conversion to a tool that reads V17.653 and writes neutral scene
   resources. The runtime package consumes the converted scene only.
7. Only then change a module's engine selector to include V18 and retire old
   adapters when their callers have moved.

## Limits of this checkpoint

No renderer, UI, scene importer, sound script, lighting script or physics
engine has been migrated by the object contract alone. The visible output still
requires a backend port to consume draw items. No compilation or workflow was
started for this checkpoint.

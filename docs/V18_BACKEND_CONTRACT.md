# WARP V18 backend contract

**ABI 1.3 is the V18 host-to-renderer boundary.** It is a render-facing
projection of the V18 scene model, not another scene model and not a V17
runtime dependency. The contract is defined in
`engine/render/backend_contract.h`.

## The three contract layers

1. `object_scene_model.h`, `scene_resource_model.h` and
   `object_scene_runtime.h` define scene meaning: assets, parts, instances,
   resources, hierarchy and transform updates.
2. `render_request.h` is the host-side C++ request used by WARP. It owns the
   selected scene view, camera, lighting, render options and output target.
3. `backend_contract.h` is the stable C ABI used to load renderer DLLs. A host
   adapter maps the C++ request and scene view to this ABI.

V18 owns scene loading, object placement, resources, scripts, physics and the
window. A backend DLL owns its renderer and GPU resources. The ABI contains no
Qt, STL, V17 types, exceptions or cross-module allocations. Existing V17
rendering algorithms and shaders stay inside their backend; the adapter
replaces how scene and frame inputs reach them and how their output returns.

## Compatibility and versioning

The host loads a module and calls `cse_warp_backend_query(requested_major,
requested_minor)`. The returned API and backend-info structures start with
`struct_size`, `abi_major` and `abi_minor`. ABI major must match; a module may
accept an older minor only when it supports every field the host uses. ABI 1.1
adds borrowed source-property JSON and spot/exterior light data to ABI 1.0.
ABI 1.2 adds the raster MSAA extension and capability bit. ABI 1.3 adds scene shadow focus points.
Unknown tail fields are ignored according to `struct_size`. Unsupported versions,
undersized mandatory structures and invalid indices return a status code.

The ABI is a native in-process ABI: host and DLL must target the same
architecture, compiler ABI and platform calling convention. Pointers and
borrowed arrays are valid only for the duration stated below. No backend may
free host memory or return memory that the host must free.

## Scene snapshot and updates

The host builds one `CseWarpSceneDescV1` from the sealed V18 resource catalog
and published `SceneDrawView`:

| V18 source | ABI representation |
| --- | --- |
| Unique mesh resource | `CseWarpMeshV1`: asset-local float position, normal and UV vertices; 32-bit indices |
| Unique texture resource | `CseWarpTextureV1`: resource ID, MIME type and embedded encoded bytes |
| Unique material resource | `CseWarpMaterialV1`: linear values, texture indices, alpha mode/cutoff, material flags and borrowed source properties |
| Drawable part placement | `CseWarpDrawItemV1`: mesh/material indices, stable IDs, semantic IDs, instance properties and world transform |

Resources are deduplicated by stable resource ID. Each draw item is one
drawable part placement; `object_id` is shared by the parts of an object
instance. The draw-item array is the complete renderable scene. Editing
hierarchy, source JSON, filenames and V17 scene records do not cross the ABI.
Matrices are column-major `world_from_local` transforms. V18 double-precision
world matrices are narrowed to float once at the adapter boundary.

Scene arrays and all pointed-to data are borrowed until `create_scene` or
`update_scene` returns. A backend uploads or copies anything it needs to keep;
it must never retain pointers into a V18 catalog or runtime. Texture bytes
remain encoded across the ABI so each backend can preserve its existing image
decode and color-space path.

`resource_revision` changes when meshes, materials or textures change.
`transform_revision` tracks placement separately. A transform-only edit uses
`CseWarpSceneDeltaV1`, with changed item transforms, the matching resource
revision and a strictly increasing transform revision. Resource edits require
a replacement scene handle; they are not sent as transform deltas. Item IDs
remain stable for the lifetime of a scene handle.

Common semantic flags identify reflectors, water, alpha cutouts and two-sided
draws. Additional scene semantics use namespaced ASCII IDs. Unknown semantic
IDs must be ignored safely.

## Frame input

`CseWarpFrameV1` carries camera, lighting, options, time values, extensions,
cancellation and a generation token. `CseWarpOutputV1` carries the requested
target. The frame ID identifies a submission; the generation changes when the
host invalidates work, such as a scene/camera change.

Lights include directional, point and spot kinds. Spot direction, cone cosine
and the exterior flag retain fields consumed by the V17 light path; backends
that do not implement a kind must report the feature limitation rather than
reinterpret it as another light.

Camera FOV is in radians and explicitly marked horizontal or vertical. V17
camera presets are horizontal; V18-authored cameras default to vertical. The
adapter converts the declared axis to the renderer's native convention so the
scene framing does not depend on guessing from the FOV number. Colors are
linear RGB unless `color_encoding` explicitly identifies sRGB-encoded input.
Render hour, shadow hour and shadow-prefetch hour are separate fields to
preserve the V17 timing inputs.

The host cancellation predicate is valid during `render`. The backend checks
it with the supplied generation and returns `CANCELLED` when work is stopped.
It must not retain the callback or its user data after `render` returns.

## Output, progressive frames and fallbacks

The host owns the output structure and pixel buffer. A module writes into the
provided buffer for readback, presents to the provided native target, or does
both when requested. Pixel format, dimensions and row stride are explicit.
Native handles are opaque and meaningful only for the declared graphics API.

`PRESENT`, `READBACK` and `ALLOW_FALLBACK` are request flags. A renderer may
use a readback path when native presentation is unavailable only if fallback
was allowed; it reports `NATIVE_FALLBACK`. A feature degradation reports
`FEATURE_FALLBACK`. These flags describe behavior within the selected module;
the host never silently selects a different renderer. If a requested output
cannot be produced under the supplied policy, return `UNSUPPORTED` with a
bounded message.

Progressive output uses the host callback. Pixel memory passed to that
callback is borrowed for the callback duration only. The result structure
returns status, frame ID, common counters, CPU/GPU timings and an optional
bounded UTF-8 JSON diagnostics payload. `gpu_timing_available` distinguishes
an unavailable measurement from a measured zero.

## Extensions and capabilities

The common ABI carries settings needed by all backends. Renderer-specific
settings use `CseWarpExtensionV1`: a namespaced ID, payload version, payload
size and borrowed bytes. The module advertises supported extension IDs in
`CseWarpBackendInfoV1`; the host sends an extension only to a module that
advertises it. ABI 1.0 defines these payloads:

| Extension ID | Payload | Meaning |
| --- | --- | --- |
| `org.cse.warp.raster.msaa` | `CseWarpRasterMsaaV1` | Raster MSAA sample count, 1, 2, 4 or 8 |
| `org.cse.warp.cpu.gi-profile` | `CseWarpGiProfileOptionsV1` | CPU GI profile: low, premium or high-end |
| `org.cse.warp.compute.gi-profile` | `CseWarpGiProfileOptionsV1` | D3D11 compute GI profile |
| `org.cse.warp.z-escargot` | `CseWarpEscargotOptionsV1` | Enable Z Escargot and optionally diagnostic markers |
| `org.cse.warp.lumatrace.profile` | `CseWarpLumaTraceOptionsV1` | LumaTrace profile, LT2 preparation and direct-denoise options |
| `org.cse.warp.nru.composition` | `CseWarpNruOptionsV1` | NRU composition quality and flags |

The capability bits declare raster, compute, ray tracing, native presentation,
pixel readback, transform updates, progressive output, denoising, reflections,
local lights and object composition. The host checks capabilities and
extensions before offering a backend. Unsupported feature combinations are
reported explicitly, never hidden behind automatic backend substitution.

Per-scene preparation, BVHs, shadow caches, LT2 data and Z Escargot plans
belong to the owning DLL's opaque scene handle. The host passes no V17 cache
pointers or prepared V17 objects across the boundary.

## DLL lifecycle and threading

1. Load a named DLL and query its API version and capabilities.
2. Create one backend instance on the render thread.
3. Create a scene handle from the neutral V18 snapshot.
4. Send scene deltas and frame requests on that same render thread.
5. Destroy scene handles and instances before unloading the DLL.

Calls on one instance are serialized by the host. A backend may use its own
worker threads, but it must join or cancel work before scene/instance
destruction returns. Multiple backend DLLs can be installed and selected
without linking their renderer implementation into the V18 host.

## V17 migration coverage

The V17 external-module set has five DLLs: CPU/GI, D3D11 Compute, D3D11
Raster, Vulkan Raster and LumaTrace. CPU GI profiles share the CPU DLL.
NRU is currently a separate V17 path, not one of those five external DLLs;
it can join as an additional module using object-composition capability.

The upstream V17 render entry points are `renderCpu`,
`renderD3D11Compute`, `renderD3D11Raster`, `renderVulkanRaster` and
`renderLumaTrace`, declared in `v17/moteur3d_v17_render.h` and implemented in
the correspondingly named V17 render files. Their shared `Request` is the
adapter checklist:

| V17 `Request` input | V18 ABI destination |
| --- | --- |
| `scene` and `sceneDatabase` | Backend-owned scene handle built from `CseWarpSceneDescV1`; no V17 loader or database pointer crosses the ABI |
| `cameraPose`, `width`, `height` | `CseWarpFrameV1.camera` and `CseWarpOutputV1` extent; preserve the authored FOV axis |
| `serial`, `generation` | Host cancellation callback and frame generation |
| `renderHour`, `shadowHour`, `shadowPrefetchHour` | The three distinct V18 frame time fields |
| `edgeAA`, `progressive`, `denoise`, `denoiseDirect`, samples and bounces | Common frame flags/counts plus the LumaTrace extension for direct denoise |
| `computeGiProfile`, `lumaProfile`, `escargot`, `snailVision`, LT2 preparation | The corresponding advertised, versioned backend extensions |
| Vulkan instance/surface and DX11 window/native presentation | Opaque target handles and explicit output policy |
| progressive `QImage` callback | V18 progressive pixel callback; callback data is borrowed only while invoked |

The V17 external-module wrappers in `v17/backends` still take the old C++
`Request`, `m3d::Camera` and `m3d::ShadowMap`; their shared scene loader
constructs `scenecompat::Runtime` from a legacy scene path. Those wrappers are
useful as a list of preserved dispatch points, but they are not the V18
adapter. For each DLL, replace that boundary with an adapter that owns a
backend-specific scene built from the V18 snapshot, maps each frame, then
calls the existing renderer entry point. Keep any conversion to private
renderer data inside the DLL. Do not send `scenecompat::Runtime`,
`sceneDatabase`, V17 paths or V17 cache pointers through the V18 ABI.

| V17 path | Common V18 contract | Backend-specific settings |
| --- | --- | --- |
| CPU and CPU/GI | Scene resources, camera/FOV axis, lights, three time values, samples/bounces, pixel output, cancellation, progressive callback, denoise and edge-AA | CPU GI profile |
| D3D11 Compute | Same scene/frame inputs and pixel output | Compute GI profile |
| D3D11 Raster | Draw items, materials/textures, camera, lights, shadows, D3D11 target or readback | Optional Z Escargot mode and diagnostics |
| Vulkan Raster | Same raster scene/frame data and Vulkan target handles | Optional Z Escargot SPIR-V mode and diagnostics |
| LumaTrace | Geometry, materials/textures, reflector semantics, frame inputs, samples/bounces, target, cancellation and metrics | LumaTrace profile and Z Escargot |
| NRU composition | Object/part IDs, transforms, semantics, materials/textures and output | NRU composition options |

This contract defines the V18 boundary, not the DLL ports themselves. The
current V17 experimental ABI cannot be loaded as-is: its scene preparation
path and wrappers depend on legacy V16/V17 runtime structures. Each backend
needs a V18 adapter that maps this contract into its existing internal inputs;
the rendering algorithms and shaders remain inside the backend and are not
rewritten as part of that adaptation.

## V18 implementation

The viewer loads CPU/GI, DX11 raster, DX11 compute, Vulkan and LumaTrace modules
from the adjacent backends directory. The modules retain the V17 rendering
entry points and consume a V18 scene snapshot through the C ABI. The shared
renderer core is packaged as a private runtime library. No V17 executable or
scene loader is needed at runtime.

The persistent render worker owns backend handles and GPU contexts. It keeps
only the newest pending interactive frame. The UI owns scene placement and
physics. A render job copies draw-item placements and retains the immutable
resource catalog for the duration of rendering. Automated captures wait for
their requested frame.

Raster MSAA is passed to the native raster quality settings. For CPU, Compute
and LumaTrace the viewer averages spatially shifted renders for 2×, 4× and 8×.
This is more expensive than a single sample. GPU availability and supported
sample counts depend on the driver. Exposure is passed to the retained raster
color control where supported. The legacy shaders retain their own ambient and
sky model.

The physics inspector interprets the authored `warp.articulation/1.0`
prismatic joints and end-stop policies. It exposes the command and joint events,
with per-joint targets. General-purpose script execution is outside this
implementation. The V17 NRU012 research compositor requires its own V17.650
compiled data and is not included in the V18 module set.

The scene shadow-focus extension transports up to 64 authored camera targets to the retained shadow-map fitting code.

# CSE WARP — Vulkan Compute SPIR-V C011–C018

Experimental implementation on feature/genesis-017-zgpu-integration.
No compilation or benchmark was started for this change.

| Module | Implementation |
|---|---|
| C011 | Vulkan 1.1 instance, physical device, compute queue, allocations and RAII release |
| C012 | Immutable BVH, primitive order, PBR material/light buffers and 512px texture array |
| C013 | Three Vulkan compute pipelines from the existing PBR HLSL source; explicit descriptor bindings and host ABI |
| C014 | Full-size direct/primary pass, normal/roughness maps, lights, shadows, glass and pool reflection using the same HLSL algorithms |
| C015 | Adaptive 2×2 GI with allocated radiance/geometry buffers; generation only after fence completion |
| C016 | Optional exact primary-visibility producer/consumer using the shared shader's own first-hit BVH query |
| C017 | V17 application integration, ARGB32 output, quarter rays, resource switch, timestamps |
| C018 | Manual CI shader validation and odd-resolution synthetic scene smoke test |

C001–C010 remain available. The compact GLSL `trace.comp` is independently compiled by
the build scripts; the full PBR implementation uses HLSL-to-SPIR-V to keep the BRDF,
transparent surface treatment, texture sampling and lighting consistent with D3D11.
It is Vulkan native compute execution, not D3D11, DXR, Vulkan raster or CPU rendering.

## Selection after a future build

Set `CSE_WARP_COMPUTE_SPIRV=1` before starting WARP to label, enable and select the
existing Compute row as Vulkan Compute SPIR-V. The original Compute backend and ID
remain unchanged for other launches. Low/Premium/HighEnd profiles remain 1/1,
2/2 and 3/4 bounces/samples. Experimental CMake option `CSE_WARP_SPV_COMPUTE`
requires a desktop Vulkan SDK and glslangValidator. Not enabled in the separate
native-module build or scene editor. Linux and macOS/MoltenVK are candidates,
not tested. Android is not enabled. The physical device must provide Vulkan 1.1,
nine storage buffers per compute stage and sufficient memory/texture array layers.
No automatic fallback: errors are reported to the UI.

Optional process settings:
- `CSE_WARP_SPV_VISIBILITY=1`: exact primary-ray visibility buffer. Off by default;
  same camera/scene/frame parameters reuse it. This is a new compute producer,
  **not** an integration with the existing Genesys projection/coverage algorithm.
- `CSE_WARP_SPV_FULL_GI=1`: disable adaptive GI for A/B.
- `M3D_PRIMARY_RAYS_25=1`: same even/even donor reconstruction as D3D11.
- `CSE_WARP_SPV_ALLOW_CPU=1`: allow a Vulkan software ICD for explicit validation only.

The PBR atlas preserves the D3D11 texture layout; it uses device-local storage.
Large scenes can exceed storage range/memory limits. Primary visibility uses 16 B
per full-resolution pixel and is optional. Submission and host readback are
synchronous; no assertion of improved FPS. Timings use Vulkan timestamps when
available, not fictitious EU stalls. The standalone smoke emits a small CSV.
Actual integration into the existing Genesys raster coverage producer, GPU counters,
and performance/visual comparisons on HD620 remain future validation work.

The C018 build is linked into the shared core, which owns renderer globals and
the optional Windows Vulkan loader. Its full renderer remains opt-in.
The preflight also compiles GLSL lighting/transport helpers independently;
these are not substituted for the shared HLSL production lighting.
The standalone smoke emits the software-device flag; telemetry reports
per-pass timings only when Vulkan timestamp queries are valid.

Manual workflow: SPV Compute C011-C018 (manual). Consolidated desktop
preflight: WARP GENESIS017 - complete optimization preflight, on the feature
branch only. The audit commit uses skip CI so compilation remains pending.

# Z-Escargot-SPIR-V — isolated Vulkan module plan

Status: the audit, 008B contract, and portable CPU-side planner adapter are recorded. The Vulkan optical-layer pipeline, final composition hook, and independent runtime selection are not implemented yet. The feature is not active. No compilation or runtime test has been run.

## Goal and boundaries

Add a separately selectable `Z-Escargot-SPIR-V` Vulkan feature for Windows, Linux and macOS. It must not replace, rewrite, disable or alter LT2, its existing Z Escargot path, or the DX11 implementation. Enabling or disabling this Vulkan feature must not change LT2 settings or code paths.

“Separate” means independently selectable from LT2 and DX11, with its own sources, shaders, build target, revision and tests. It still needs a Vulkan-capable host to access the scene and GPU. A standalone scene viewer is a separate deliverable and is not implied by this renderer module.

## Audited baseline

- Base: `feature/z-escargot-dx11` at `377dca9956cf6fde766197910635b2cb990f4064`.
- The V17 research record identifies Escargot 008B as active only in the Windows LumaTrace profile. DX11 raster can call a separate D3D11 Escargot overlay; Vulkan raster does not call Escargot.
- Existing optical GPU code in `experiments/.../m3d_escargot_*_d3d11.h` uses D3D11 buffers, views, device/context objects and HLSL-specific shader compilation. It cannot be reused as a Vulkan/SPIR-V renderer by renaming or recompiling files.
- The active projected 008B path creates up to four per-receiver optical layers. The main raster pass checks receiver ownership and plane agreement, samples the projected layer, and applies material Fresnel weighting. The legacy per-pixel BVH/Object004 route is not the 008B port target.
- Vulkan GLSL is compiled to SPIR-V by the V17 CMake rules. The current native swapchain path contains Win32-specific presentation code; the preview/off-screen route is the cross-platform starting point.
- The optional backend loader externalizes whole render wrappers and is experimental. Its Vulkan module is still a wrapper around the full renderer, not a GPU-pass extension interface. Escargot preparation is currently LumaTrace-specific.
- The prior `feature/z-escargot-vulkan` prototype changes the shared Vulkan raster target, mesh inputs and existing raster shaders. It is not the implementation base for an independently selectable module and remains untouched.
- The branch has a portable CPU planner adapter, strict packet validation, a guarded 40-byte source packer, initial resident-layer GLSL sources, and an opt-in Vulkan receiver-ID mesh sidecar; `vulkan_mesh` revision `002`, `z_escargot_spirv` revision `005`. CMake now has a dedicated `v17_z_escargot_spirv_shaders` target that compiles both resident shader stages with the existing Vulkan 1.3 `glslangValidator` rule and packages them for Windows, Linux and macOS/MoltenVK builds when the Vulkan SDK and shader compiler are available. The shaders and sidecar are still not uploaded to GPU resources or called by a Vulkan pipeline, so the feature remains inactive.

## Proposed separation

Create a dedicated source/shader/build unit named `z_escargot_spirv`. It owns its Vulkan pipeline objects, descriptors, buffers, SPIR-V shaders, resource limits and telemetry. A narrow Vulkan extension interface will pass borrowed device/queue/render-target and scene resources from the Vulkan host; ownership and synchronization rules must be defined before GPU integration.

The feature stays off unless explicitly selected. Its composition must happen in the Vulkan path only, with an explicit unsupported/error result if required Vulkan capabilities are missing; it must not silently route into LT2, DX11, or a CPU approximation. LT2 sources and its dispatch remain outside this branch's change set.

## Platform target and current limits

| Platform | Intended route | Current constraint |
| --- | --- | --- |
| Windows | Vulkan with the Vulkan loader/SDK and a compatible Vulkan device; native Win32 presentation or preview | The Vulkan base renderer has a Win32 native-surface path. This module is not implemented yet. |
| Linux | Vulkan with a compatible device; preview/off-screen rendering first | The native presentation path is not currently a portable Linux surface implementation. |
| macOS | Vulkan through a compatible MoltenVK stack; preview/off-screen rendering first | API version, formats, extensions and features must be checked on a real macOS device. |
| Other Vulkan platforms | Enable only when the Vulkan host, shader toolchain and required features are available | SPIR-V portability does not guarantee identical Vulkan feature or presentation support. |

Windows is an explicit target alongside Linux and macOS. The module must not depend on DirectX, and its GPU pass must use Vulkan on all three. Native-window presentation remains dependent on each platform's Vulkan surface integration; the off-screen/preview route is the first shared path to validate.

## Implementation and verification passes

1. **Audit and boundary — complete:** record the stable base, isolated scope, architecture mismatch, and platform limits.
2. **008B contract and CPU adapter — complete as a first code pass:** validate receiver ownership, scene/cache identity, viewport bounds, receiver count, block ranges, source ranges and resident geometry budgets. The adapter has no Direct3D, Qt or Vulkan API dependency.
3. **Isolated Vulkan optical pass — in progress:** add module-owned resources and GLSL/SPIR-V stages without editing LT2 or DX11. The resident vertex/fragment shaders now have a dedicated CMake target and join the Vulkan shader package on Windows, Linux and macOS/MoltenVK when the SDK and `glslangValidator` are available. This only prepares and packages SPIR-V; GPU uploads, pipeline creation and the render call are still missing. Keep the feature unselected by default.
4. **Vulkan host seam and selection — not started:** add the smallest Vulkan-only opt-in hook needed to upload/build layers and compose them into the scene. Prove the disabled route is unchanged and report capability errors explicitly.
5. **Platform validation — not started:** build and exercise Windows, Linux and macOS/MoltenVK separately; verify preview and native presentation where supported, device/resource lifetime, image parity, moving-camera stability, memory use and performance on real GPUs.

No performance, portability or “complete” claim is valid until the corresponding native builds and GPU checks pass. Compilation is intentionally deferred.

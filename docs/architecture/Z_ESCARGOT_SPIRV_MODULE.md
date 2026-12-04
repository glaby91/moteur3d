# Z-Escargot-SPIR-V — isolated Vulkan module plan

Status: the 008B plan now reaches a lazy Vulkan SPIR-V optical-layer pipeline and feature-only raster composition path. Resident and compositor shaders compiled on Windows, Linux and macOS/MoltenVK (Actions run 47233289313). The full `moteur3d_v17` build on all three platforms is in progress (Actions run 47235414833). No GPU runtime image or parity test has been run.

## Goal and boundaries

Add a separately selectable `Z-Escargot-SPIR-V` Vulkan feature for Windows, Linux and macOS. It must not replace, rewrite, disable or alter LT2, its existing Z Escargot path, or the DX11 implementation. Enabling or disabling this Vulkan feature must not change LT2 settings or code paths.

“Separate” means the Vulkan backend uses its own opt-in 008B dispatch and GPU pipelines while LT2 and DX11 keep their existing paths. The current opt-in reuses `Request.escargot` when Vulkan is selected. Its planner, shaders, descriptors, buffers, targets and revision are module-scoped, with the pass hosted inside `VulkanRaster` to share the Vulkan device/frame resources. It still needs a Vulkan-capable host. A standalone scene viewer is a separate deliverable and is not implied by this renderer module.

## Audited baseline

- Base: `feature/z-escargot-dx11` at `377dca9956cf6fde766197910635b2cb990f4064`.
- The V17 research record identifies Escargot 008B as active only in the Windows LumaTrace profile. DX11 raster can call a separate D3D11 Escargot overlay; Vulkan raster does not call Escargot.
- Existing optical GPU code in `experiments/.../m3d_escargot_*_d3d11.h` uses D3D11 buffers, views, device/context objects and HLSL-specific shader compilation. It cannot be reused as a Vulkan/SPIR-V renderer by renaming or recompiling files.
- The active projected 008B path creates up to four per-receiver optical layers. The main raster pass checks receiver ownership and plane agreement, samples the projected layer, and applies material Fresnel weighting. The legacy per-pixel BVH/Object004 route is not the 008B port target.
- Vulkan GLSL is compiled to SPIR-V by the V17 CMake rules. The current native swapchain path contains Win32-specific presentation code; the preview/off-screen route is the cross-platform starting point.
- The optional backend loader externalizes whole render wrappers and is experimental. Its Vulkan module is still a wrapper around the full renderer, not a GPU-pass extension interface. Escargot preparation is currently LumaTrace-specific.
- The prior `feature/z-escargot-vulkan` prototype changes the shared Vulkan raster target, mesh inputs and existing raster shaders. It is not the implementation base for an independently selectable module and remains untouched.
- The branch has a portable planner adapter, strict packet validation, compact 40-byte resident geometry, receiver-ID sidecars, four module-owned color/depth targets, resident and feature-raster pipelines, module descriptors, and explicit standard-raster fallback reporting. The CMake shader target compiles resident stages and both compositor fragment profiles; the engine build includes those shaders. The default Vulkan pipeline is used when the option is off.

## Proposed separation

The `z_escargot_spirv` directory owns the portable planner adapter and resident GLSL sources; CMake creates its shader outputs. The Vulkan host lazily creates module-owned pipelines, descriptors, source/block buffers and optical color/depth targets. It borrows the current frame descriptor, shadow map, scene material textures and device, and serializes module-buffer updates when async frames are enabled.

The feature stays off unless `Request.escargot` is selected on the Vulkan backend. Its composition happens only in Vulkan. If planning, shader loading or resource creation fails, the renderer reports the failure and labels its explicit standard-Vulkan raster fallback. It never routes into LT2, DX11, or CPU rendering. LT2 sources and DX11 implementation files remain outside this branch's change set.

## Platform target and current limits

| Platform | Intended route | Current constraint |
| --- | --- | --- |
| Windows | Vulkan loader/SDK and compatible device; existing native Win32 presentation or preview | Full engine compile in progress; GPU runtime not yet checked. |
| Linux | Vulkan compatible device; preview/off-screen rendering | Native window surface support remains host-dependent; full engine compile in progress. |
| macOS | Vulkan through a compatible MoltenVK stack; preview/off-screen rendering | Full engine compile in progress; a real-device image check is still needed. |
| Other Vulkan platforms | Enable only when the Vulkan host, shader toolchain and required features are available | SPIR-V portability does not guarantee identical Vulkan feature or presentation support. |

Windows is an explicit target alongside Linux and macOS. The module must not depend on DirectX, and its GPU pass must use Vulkan on all three. Native-window presentation remains dependent on each platform's Vulkan surface integration; the off-screen/preview route is the first shared path to validate.

## Implementation and verification passes

1. **Audit and boundary — complete:** record the stable base, isolated scope, architecture mismatch, and platform limits.
2. **008B contract and CPU adapter — complete as a first code pass:** validate receiver ownership, scene/cache identity, viewport bounds, receiver count, block ranges, source ranges and resident geometry budgets. The adapter has no Direct3D, Qt or Vulkan API dependency.
3. **Isolated Vulkan optical pass — code complete, build pending:** module-owned resident geometry, receiver mapping, four optical color/depth targets and the resident SPIR-V pipeline are wired. Per receiver, opaque blocks render before alpha blocks. The allocation uses the planned 75% backing size and each range's resolution percentage selects its viewport.
4. **Vulkan host seam and selection — code complete, build pending:** Vulkan dispatch builds the existing 008B plan, uses the `Request.escargot` opt-in, uploads the compact packet, and composes reflections in feature-only raster shader variants. The normal Vulkan path does not create or bind the module pipeline. Module failures are reported alongside standard-Vulkan fallback.
5. **Build validation — in progress:** the full `moteur3d_v17` target is compiling on Windows, Linux and macOS/MoltenVK in Actions run 47235414833.
6. **GPU visual validation — not started:** exercise the actual preview/runtime on supported devices; check moving-camera stability, orientation, transparency, plane clipping, resource lifetime, memory use and timing. A successful compile alone does not establish a complete visual port.

No performance, portability or “complete” claim is valid until the corresponding native builds and GPU checks pass. Compilation is intentionally deferred.

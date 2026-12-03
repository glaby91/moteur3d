# Z-Escargot-SPIR-V — isolated Vulkan module plan

Status: static audit complete; implementation not started. No compilation or runtime test has been run.

## Goal and boundaries

Add a separately selectable `Z-Escargot-SPIR-V` Vulkan feature for Windows, Linux and macOS. It must not replace, rewrite, disable or alter LT2, its existing Z Escargot path, or the DX11 implementation. Enabling or disabling this Vulkan feature must not change LT2 settings or code paths.

“Separate” means independently selectable from LT2 and DX11, with its own sources, shaders, build target, revision and tests. It still needs a Vulkan-capable host/driver to access the scene and GPU. A standalone scene viewer is a separate deliverable and is not implied by this renderer module.

## Audited baseline

- Base: `feature/z-escargot-dx11` at `377dca9956cf6fde766197910635b2cb990f4064`.
- The V17 research record identifies Escargot 008B as active only in the Windows LumaTrace profile. DX11 raster can call a separate D3D11 Escargot overlay; Vulkan raster does not call Escargot.
- Existing optical GPU code in `experiments/.../m3d_escargot_*_d3d11.h` uses D3D11 buffers, views, device/context objects and HLSL-specific shader compilation. It cannot be reused as a Vulkan/SPIR-V renderer by renaming or recompiling files.
- Vulkan GLSL is compiled to SPIR-V by the V17 CMake rules. The current native swapchain path contains Win32-specific presentation code; the preview route is the relevant cross-platform starting point. Linux/macOS usability must be checked separately from shader compilation.
- The existing optional backend module loader externalizes whole render wrappers and is explicitly experimental. Its Vulkan module is still a wrapper around the full renderer; it is not a GPU-pass extension interface. The loader's Escargot preparation hook is currently LumaTrace-specific.
- The prior `feature/z-escargot-vulkan` prototype changes the shared Vulkan raster target, mesh inputs and existing raster shaders. It is not the right implementation base for an independently selectable module, so it remains untouched as historical work.

## Proposed separation

Create a dedicated source/shader/build unit named `z_escargot_spirv`. It owns its Vulkan pipeline objects, descriptors, buffers, SPIR-V shaders, resource limits and telemetry. A narrow, explicit Vulkan extension interface will pass borrowed device/queue/render-target and scene resources from the Vulkan host; ownership and synchronization rules must be defined before the first GPU integration.

The feature stays off unless explicitly selected. Its composition must happen in the Vulkan path only, with an explicit unsupported/error result if required Vulkan capabilities are missing; it must not silently route into LT2, DX11, or a CPU approximation. LT2 sources and its dispatch remain outside this branch's change set.

## Platform target

- Windows: Vulkan loader/SDK and a compatible Vulkan device; no DirectX dependency in the new module.
- Linux: Vulkan loader/SDK and a compatible Vulkan device; validate the preview path as well as headless module policy.
- macOS: Vulkan through a compatible MoltenVK stack; validate supported API/features and presentation on a real macOS runner/device.
- Other platforms: enable only where the Vulkan host, shader toolchain and required features are present. Do not equate SPIR-V portability with identical Vulkan feature support.

The current V17 renderer's minimum Vulkan API and surface/presentation assumptions must be reconciled with each platform before claiming support. Windows-only native presentation is not sufficient evidence for Linux or macOS support.

## Implementation and verification passes

1. **This pass — audit and boundary:** record baseline, isolated scope, architecture mismatch and platform caveats. No code or compilation.
2. **Shader/data contract:** specify Escargot inputs, receiver eligibility, object/material mapping, precision, limits, overflow behavior, synchronization and output composition. Add host-independent policy tests before GPU code.
3. **Isolated Vulkan unit:** add module-owned Vulkan resources and GLSL/SPIR-V stages without editing LT2 or DX11. Keep it unselected by default.
4. **Vulkan host seam:** add the smallest Vulkan-only opt-in hook needed to provide borrowed scene/device resources and composite the result. Add a test proving the disabled route is unchanged.
5. **Platform validation:** build and exercise Windows, Linux and macOS/MoltenVK separately; verify missing-capability behavior, resource lifetime/device loss, image parity, moving-camera stability, memory use and performance on real GPUs.

No performance, portability or “complete” claim is valid until the corresponding native builds and GPU checks pass. No compilation is requested or performed in this pass.

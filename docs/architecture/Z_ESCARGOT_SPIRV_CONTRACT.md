# Z-Escargot-SPIR-V — 008B data and rendering contract

This note records the source-level contract to preserve when implementing the Vulkan add-on. It is not a shader implementation and does not establish Vulkan parity.

## Active DX11 call path

On the audited branch, `renderD3D11EscargotRaster()` calls `renderEscargotF16(..., rasterBackend=true)`. The validated projected path obtains a per-camera `EscargotPacketBuild` from `e::projected::Session::build()`, then calls the D3D11-specific preview or native renderer. The host planning code is in `v17/escargot/object_projected.h`; the D3D11 GPU resources and shader path are in the `m3d_escargot_*_d3d11.h` files.

The Vulkan port must call its own Vulkan implementation. It must not route Vulkan requests through `renderEscargotF16()` or change the LumaTrace dispatch in `moteur3d_v17_render_lumatrace.cpp`.

## 008B planner invariants

- Authored receiver ownership and the existing candidate catalogue decide which surfaces can receive Escargot.
- At most four receiver patches are admitted per frame.
- The adaptive 008 path builds a reflected camera for each patch, queries the conservative source AABB index, rejects boxes outside the receiver side or padded projected footprint, and sorts eligible receiver/source pairs by squared optical distance with stable receiver/source tie breaks.
- The global padded resident geometry budget is 120,000 triangles. Each complete source is admitted in order; an over-budget source is rolled back and the farther ordered suffix is excluded. It does not impose the legacy 160-source limit.
- Roughness selects the existing 75%, 50%, 35% or 25% optical viewport scale. The full allocation/clear dimensions remain based on the 75% target.
- The `locked_` collection in the planner contributes history telemetry (`lockedKept`/`lockedLost`); it must not change adaptive 008B candidate admission or reuse stale partial blocks.
- Cache validity depends on the camera and lighting/shadow epoch. Reusing an old optical image after the camera or scene changes is invalid.

The Vulkan implementation should reuse the existing CPU planner and `EscargotPacketBuild` where safe. It must translate its data into explicit Vulkan formats; it must not reinterpret a D3D11/HLSL buffer layout as Vulkan `std430`.

## GPU pass invariants

The D3D11 optical fragment path currently:
1. Rejects non-receiver IDs and receiver IDs not in the authored eligibility table.
2. Computes the reflected view direction and Fresnel/specular weight from the receiver material.
3. Traverses the prepared BVH4 from the reflected world-space point, preserving original primitive IDs and explicit hit status. BVH stack/trace failure is an invalid result, not a miss.
4. Traverses up to 16 transparent intersections. It accumulates color by transmittance and only resolves on a miss, an opaque hit, or the remaining-transmittance threshold. Exhausted/invalid paths do not produce a reflection.
5. Shades hits from material albedo/UV, direct lighting, the existing shadow map, optional GI probes and material emission.
6. Composites coverage and Fresnel weight with the receiver's raster material.

The Vulkan shaders need equivalent behavior and explicit descriptor bindings for BVH nodes/order/geometry, object attributes, receiver eligibility, material textures, shadow/GI inputs and camera/light constants. Primitive indexing, layer ordering, alpha behavior, clip/depth conventions and output color space must be written into the module contract before parity is claimed.

## Vulkan host seam requirements

The pass needs the Vulkan host to provide, with documented borrowing and synchronization rules:

- active `VkDevice`, graphics queue family, current frame command buffer and frame/lifetime serial;
- the scene's immutable geometry/BVH and material/texture data, or a versioned upload view owned by the add-on;
- the current color target, depth target and compatible render-pass/dynamic-rendering format information;
- camera, shadow, GI and lighting state corresponding to the same scene revision/frame;
- viewport extent, sample count and a way to composite optical color without reading the full image back to the CPU.

The existing `VulkanRaster` keeps these resources private. A small opt-in Vulkan-only seam is required. Keep its default path byte-for-byte unchanged where practical and prove the Escargot-disabled frame path does not invoke the add-on. The current native swapchain creation is Win32-only; Linux/macOS work must use a supported host surface or the existing offscreen route rather than claiming native-window portability from SPIR-V alone.

## Failure behavior and completion gates

- An absent shader, unsupported descriptor/format/sample-count feature, invalid scene revision, BVH traversal error, or resource allocation failure returns a clear Escargot/Vulkan failure.
- The opt-in Vulkan feature must never fall back to LT2, DX11, Z Reflect or CPU lighting while reporting Escargot success.
- Release every add-on-owned buffer/image/pipeline before the Vulkan device is destroyed; invalidate scene-dependent resources on scene/device revision changes.
- Before a complete-port claim: compile SPIR-V for the declared Vulkan target; verify CPU policy and buffer-bound checks; run the same fixed-pose/day/night scene on Windows, Linux and macOS/MoltenVK; check moving-camera stability, visual parity, alpha, depth, resource lifetime/device loss and GPU timings.

No native compilation, shader compilation, code changes or runtime tests were performed for this contract pass.

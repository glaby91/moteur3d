# Z-Escargot-SPIR-V — 008B data and rendering contract

This note records the source-level contract to preserve when implementing the Vulkan add-on. It is not a shader implementation and does not establish Vulkan parity.

## Active DX11 call path

On the audited branch, `renderD3D11EscargotRaster()` calls `renderEscargotF16(..., rasterBackend=true)`. With the normal configuration (`CSE_WARP_ESCARGOT_OBJECT_GPU` unset and legacy mode unset), the validated path asks `e::projected::Session::build()` for an `EscargotPacketBuild`, then calls the D3D11 projected preview or native renderer. The host planning code is in `v17/escargot/object_projected.h`; the projected GPU pass is in `m3d_escargot_projected_d3d11.h`.

The Vulkan port must call its own Vulkan implementation. It must not route Vulkan requests through `renderEscargotF16()` or change the LumaTrace dispatch in `moteur3d_v17_render_lumatrace.cpp`.

## Keep the 008B path distinct from Object004

The normal 008B path is a projected-geometry reflection. It reflects source triangles about a planar receiver, rasterizes them into a per-receiver optical layer, shades them from material textures and current lighting, and then composites the optical layer at eligible receivers. It does **not** trace a BVH ray through up to 16 transparent intersections for each pixel.

That BVH fragment-tracing path belongs to the optional/legacy Object004 direct-raster route (`CSE_WARP_ESCARGOT_OBJECT_GPU=1`, or a legacy selection). Its `RasterOptics`/`escRasterOptical` code is not the algorithm to use for a Vulkan port of the validated 008B mode.

## 008B planner invariants

- Authored receiver ownership and the existing candidate catalogue decide which surfaces can receive Escargot.
- At most four receiver patches are admitted per frame.
- The adaptive 008 path builds a reflected camera for each patch, queries the conservative source AABB index, rejects boxes outside the receiver side or padded projected footprint, and sorts eligible receiver/source pairs by squared optical distance with stable receiver/source tie breaks.
- The global padded resident geometry budget is 120,000 triangles. Each complete source is admitted in order; an over-budget source is rolled back and the farther ordered suffix is excluded. It does not impose the legacy 160-source limit.
- Roughness selects the existing 75%, 50%, 35% or 25% optical viewport scale. The full allocation/clear dimensions remain based on the 75% target.
- The `locked_` collection in the planner contributes history telemetry (`lockedKept`/`lockedLost`); it must not change adaptive 008B candidate admission or reuse stale partial blocks.
- Cache validity depends on the camera and lighting/shadow epoch. Reusing an old optical image after the camera or scene changes is invalid.

The Vulkan implementation should reuse the existing CPU planner and `EscargotPacketBuild` where safe. It must translate its data into explicit Vulkan formats; it must not reinterpret a D3D11/HLSL buffer layout as Vulkan `std430`.

## 008B GPU pass invariants

- For each receiver, use the planned resident source blocks and reflected camera/plane data to project the source geometry into that receiver's optical layer. Preserve the receiver-side clip rule, reflected-camera basis, perspective/depth conventions and block order.
- Render opaque and transparent blocks with the same ordering and alpha policy. Each receiver needs its own optical depth target; the 75% backing allocation and roughness-selected viewport/scissor are separate values.
- Preserve the projected pass's material UV/albedo lookup, existing shadow contribution, optional GI probe contribution and emission. Do not substitute the Object004 per-pixel BVH tracer.
- The main scene pass needs an explicit receiver/object mapping to sample and composite the correct optical layer. The base Vulkan raster interface only carries material ID. `m3d::vkmesh::build(..., collectReceiverIds=true)` now provides opt-in opaque and transparent receiver-ID sidecars; it disables box/foliage instancing only for that opt-in mesh build. The default build remains unchanged. The sidecar is not yet uploaded or consumed by a GPU pipeline.
- Keep GPU output resident through composition; do not read a full optical image to the CPU between the layer pass and the Vulkan frame.

## Vulkan descriptor and source ABI

The current Vulkan descriptor set uses bindings 0–10: frame uniforms at 0, albedo and surface maps at 1–2, shadow map at 3, preserved albedo/surface at 4–5, GI volumes at 6–7, depth input attachment at 8, shadow edge atlas at 9, and raster parity storage at 10. Therefore the DX11 projected texture slot `t8` cannot be copied to Vulkan binding 8. The initial resident-layer GLSL stages use an additional set 1 with binding 0 for packed source words, binding 1 for resident block pairs and binding 2 for the vertex-stage shadow sampler. The optical layer array, receiver metadata and final composition still need module-owned bindings; the standard Vulkan descriptor layout remains untouched.

The portable CPU adapter now packs each source vertex as a 40-byte record: position (3 floats), normal (3), UV (2), material (uint32) and alpha (float). This matches the validated resident source fields and is guarded by a compile-time size assertion. It rejects non-finite source attributes and bounds source byte offsets to the 32-bit address range before allocation. Resident blocks are pairs of 32-bit integers (8 bytes). Vulkan shader-side reads must use explicitly matched layouts; do not assume that a default GLSL structure has the DX11 byte-address layout. The packer, planner validator and opt-in mesh receiver-ID sidecar are implemented. Initial GLSL source stages are registered, but are not in CMake, compiled or consumed by a Vulkan pipeline yet. The host must preserve sidecar alignment through static-geometry deduplication, transparent sorting, async frame slots and GPU uploads.

## Vulkan host seam requirements

The pass needs the Vulkan host to provide, with documented borrowing and synchronization rules:

- active `VkDevice`, graphics queue family, current frame command buffer and frame/lifetime serial;
- the scene's immutable geometry, resident block plan and material/texture data, or a versioned upload view owned by the add-on;
- current color/depth targets, sample count and compatible render-pass/subpass information;
- camera, receiver planes, shadow, GI and lighting state corresponding to the same scene revision/frame;
- viewport extent and a way to composite optical color without reading the full image back to the CPU.

The existing `VulkanRaster` keeps these resources private. A small opt-in Vulkan-only seam is required. Keep its default path unchanged and prove the Escargot-disabled frame path does not invoke the add-on. The current native swapchain creation is Win32-only; Linux/macOS work must use the supported offscreen/UI route or add and test a platform surface rather than claim native-window portability from SPIR-V alone.

## Failure behavior and completion gates

- An absent shader, unsupported descriptor/format/sample-count feature, invalid scene revision, or resource allocation failure returns a clear Escargot/Vulkan failure.
- The opt-in Vulkan feature must never fall back to LT2, DX11, Z Reflect or CPU lighting while reporting Escargot success.
- Release every add-on-owned buffer/image/pipeline before the Vulkan device is destroyed; invalidate scene-dependent resources on scene/device revision changes. Async frame slots must not share mutable optical targets or upload buffers.
- Before a complete-port claim: compile SPIR-V for the declared Vulkan target; verify CPU policy and buffer-bound checks; run the same fixed-pose/day/night scene on Windows, Linux and macOS/MoltenVK; check moving-camera stability, visual parity, alpha, depth, resource lifetime/device loss and GPU timings.

Compilation is intentionally deferred. The source packer and packet validator are implemented on `feature/z-escargot-spirv-module`; GPU rendering, selection and platform validation remain outstanding.

# Z-Escargot-SPIR-V — 008B data and rendering contract

This note records the 008B contract and the current Vulkan implementation boundary. The runtime wiring is now present on `feature/z-escargot-spirv-module`; the full engine build is still running and GPU image parity has not been validated.

## Active DX11 call path

On the audited branch, `renderD3D11EscargotRaster()` calls `renderEscargotF16(..., rasterBackend=true)`. With the normal configuration (`CSE_WARP_ESCARGOT_OBJECT_GPU` unset and legacy mode unset), the validated path asks `e::projected::Session::build()` for an `EscargotPacketBuild`, then calls the D3D11 projected preview or native renderer. The host planning code is in `v17/escargot/object_projected.h`; the projected GPU pass is in `m3d_escargot_projected_d3d11.h`.

The Vulkan path now builds the same projected 008B packet through its own `PlanSession` and dedicated Vulkan entry points. It does not route through `renderEscargotF16()` or change the LumaTrace dispatch in `moteur3d_v17_render_lumatrace.cpp`.

## Keep the 008B path distinct from Object004

The normal 008B path is a projected-geometry reflection. It reflects source triangles about a planar receiver, rasterizes them into a per-receiver optical layer, shades them from material textures and current lighting, and then composites the optical layer at eligible receivers. It does **not** trace a BVH ray through up to 16 transparent intersections for each pixel.

That BVH fragment-tracing path belongs to the optional/legacy Object004 direct-raster route (`CSE_WARP_ESCARGOT_OBJECT_GPU=1`, or a legacy selection). Its `RasterOptics`/`escRasterOptical` code is not the algorithm to use for a Vulkan port of the validated 008B mode.

## 008B planner invariants

- Authored receiver ownership and the existing candidate catalogue decide which surfaces can receive Escargot.
- At most four receiver patches are admitted per frame.
- The adaptive 008 path builds a reflected camera for each patch, queries the conservative source AABB index, rejects boxes outside the receiver side or padded projected footprint, and sorts eligible receiver/source pairs by squared optical distance with stable receiver/source tie breaks.
- The global padded resident geometry budget is 120,000 triangles. Each complete source is admitted in priority order when it fits; an oversized source is rolled back and the next candidate is still considered. The adaptive path does not impose the legacy 160-source limit.
- Roughness selects the existing 75%, 50%, 35% or 25% optical viewport scale. The full allocation/clear dimensions remain based on the 75% target.
- The planner locks the IDs of sources selected for an active receiver. On later frames, still-visible locked sources retain priority; newly visible sources are admitted afterward by optical-distance order. Locks contain IDs only: source blocks are revalidated and rebuilt from current geometry each frame. A source unlocks when it is no longer eligible, its receiver leaves the active set, or the scene/session is rebuilt.
- If one source exceeds the remaining shared triangle budget, roll back that source and continue testing farther candidates. Never discard the entire remaining priority suffix because of one oversized source.
- Cache validity depends on the camera and lighting/shadow epoch. Reusing an old optical image after the camera or scene changes is invalid.

The Vulkan implementation should reuse the existing CPU planner and `EscargotPacketBuild` where safe. It must translate its data into explicit Vulkan formats; it must not reinterpret a D3D11/HLSL buffer layout as Vulkan `std430`.

## 008B GPU pass invariants

- For each receiver, use the planned resident source blocks and reflected camera/plane data to project the source geometry into that receiver's optical layer. Preserve the receiver-side clip rule, reflected-camera basis, perspective/depth conventions and block order.
- Render opaque and transparent blocks with the same ordering and alpha policy. Each receiver needs its own optical depth target; the 75% backing allocation and roughness-selected viewport/scissor are separate values.
- Preserve the projected pass's material UV/albedo lookup, existing shadow contribution, optional GI probe contribution and emission. Do not substitute the Object004 per-pixel BVH tracer.
- The main scene pass uses the opt-in receiver-ID sidecars from `m3d::vkmesh::build(..., collectReceiverIds=true)`. It disables box/foliage instancing and static-geometry deduplication only for that feature mesh, uploads opaque IDs and sorted transparent IDs, then samples the receiver's optical target in the feature-only raster pipeline. The default mesh and pipeline remain unchanged.
- Optical targets, source blocks, receiver map and plane metadata stay on the GPU/host-visible Vulkan buffers through final composition; no full optical image is read back to the CPU.

## Vulkan descriptor and source ABI

The current Vulkan descriptor set uses bindings 0–10: frame uniforms at 0, albedo and surface maps at 1–2, shadow map at 3, preserved albedo/surface at 4–5, GI volumes at 6–7, depth input attachment at 8, shadow edge atlas at 9, and raster parity storage at 10. Therefore the DX11 projected texture slot `t8` cannot be copied to Vulkan binding 8. The initial resident-layer GLSL stages use an additional set 1 with binding 0 for packed source words, binding 1 for resident block pairs and binding 2 for the vertex-stage shadow sampler. The optical layer array, receiver metadata and final composition still need module-owned bindings; the standard Vulkan descriptor layout remains untouched.

The portable CPU adapter validates the packet and compacts only planned resident triangles into 40-byte vertices; it remaps the planned block offsets to this bounded buffer. Resident block pairs are 8 bytes. GLSL reads the explicitly matched storage-buffer layouts. The module uses an additional descriptor set: bindings 0–2 for source/block/shadow data, 3–6 for four optical targets, and 7–8 for receiver and plane metadata. The feature raster variant reads receiver IDs at vertex location 4. The standard descriptor set and standard raster shaders stay on their original runtime path.

## Vulkan host seam requirements

The Vulkan host provides the current device/queue, frame descriptors, shadow and material resources to its lazy opt-in module pipeline. The feature reuses the same Vulkan thread renderer and:

- active `VkDevice`, graphics queue family, current frame command buffer and frame/lifetime serial;
- the scene's immutable geometry, resident block plan and material/texture data, or a versioned upload view owned by the add-on;
- current color/depth targets, sample count and compatible render-pass/subpass information;
- camera, receiver planes, shadow, GI and lighting state corresponding to the same scene revision/frame;
- viewport extent and a way to composite optical color without reading the full image back to the CPU.

The module is initialized only when the Vulkan request has `Request.escargot` enabled. The ordinary path does not create its pipelines or targets. In async mode, the feature drains pending frames before refreshing shared optical buffers and targets. Cross-platform preview/off-screen rendering is the shared route; native surface support remains whatever the host platform already provides.

## Failure behavior and completion gates

- An absent shader, unsupported descriptor/format/sample-count feature, invalid scene revision, or resource allocation failure returns a clear Escargot/Vulkan failure. The renderer then reports an explicit standard-Vulkan fallback; it never reports the feature as successful.
- The opt-in Vulkan feature must never fall back to LT2, DX11, Z Reflect or CPU lighting while reporting Escargot success.
- Release every add-on-owned buffer/image/pipeline before the Vulkan device is destroyed; invalidate scene-dependent resources on scene/device revision changes. Async frame slots must not share mutable optical targets or upload buffers.
- Before a complete-port claim: compile SPIR-V for the declared Vulkan target; verify CPU policy and buffer-bound checks; run the same fixed-pose/day/night scene on Windows, Linux and macOS/MoltenVK; check moving-camera stability, visual parity, alpha, depth, resource lifetime/device loss and GPU timings.

The resident and compositor shader variants compiled on Windows, Linux and macOS/MoltenVK in Actions run 47233289313. A full `moteur3d_v17` build on all three platforms is now running in Actions run 47235414833. GPU runtime visuals, moving-camera stability, format/device-loss behavior and performance remain unverified.

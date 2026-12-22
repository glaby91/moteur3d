# LT experimental profile — 3dfx Voodoo5 5500 (VSA-100)

Status: study branch, not an implemented renderer or performance claim.
Branch: `experiment/v17-lumatrace-vsa100-voodoo5-5500`
Base: `master`

## Goal

Describe which LumaTrace/Z-Escargot work could be submitted to a Voodoo5 5500 through its documented fixed-function raster pipeline, and which work must stay on the host CPU. Keep LT's request interface backend-neutral: a capability query returns supported, supported through a fixed-function pass, or unsupported, with an explicit reason.

This profile does not claim that VSA-100 can run Vulkan. It cannot be used as a Vulkan device or as a modern programmable compute backend. A real implementation would need a separate Glide/legacy API path or a VSA-100 emulator, plus the required operating-system driver.

## Documented VSA-100/5500 capabilities

The Voodoo5 5500 board has two VSA-100 chips in a scan-line-interleaved configuration. The VSA-100 feature set documented in 3dfx's Voodoo5 5500 Reviewers Guide includes:

- fixed-function triangle setup and rasterization;
- dual pixel pipeline: two pixels per clock for a single texture, or two textures per clock for one pixel;
- depth buffering, 8-bit stencil, alpha blending, chroma key and fog;
- perspective-correct texture mapping, Gouraud shading, texture combines, mipmapping and trilinear filtering;
- single-cycle bump mapping and dynamic environment mapping;
- T-Buffer effects, including multisample full-scene antialiasing and support for effects such as motion blur / depth of field through multi-sample rendering and software support;
- 32-bit color and texture support, and textures up to 2048 x 2048.

The advertised peak rates are not a prediction for LT. Actual throughput depends on the pass mix, driver, host CPU, memory traffic, resolution and synchronization.

## LT/Z-Escargot capability mapping

| LT request / work class | VSA-100 disposition | Notes |
|---|---|---|
| Triangle rasterization and interpolation | Supported in fixed-function hardware | Geometry and per-vertex inputs must be prepared by host code/API. |
| Depth test/write and stencil | Supported | Use the documented Z/stencil pipeline; validate exact compare and precision behavior. |
| Texture sampling, perspective correction, mip/LOD, filtering | Supported with constraints | Legacy formats, texture memory and Glide/API limits apply. |
| Gouraud color, texture combine, alpha blend, fog | Supported in fixed-function hardware | Map only to documented combine/blend modes. |
| Environment/reflection lookup | Partially supported | Environment mapping is documented; arbitrary ray-traced visibility and dynamic multi-bounce results are not. |
| Bump mapping | Supported as fixed-function bump mapping | Does not imply programmable normal-map shader behavior. |
| T-Buffer / multisample effects | Supported through its specific multi-sample pipeline | Some effects need multiple renders or software support; not a general accumulation/compute buffer. |
| Z-Escargot ray generation, traversal, intersection, arbitrary bounce decisions | Not directly supported | No programmable shader/compute stage; host CPU implementation or a redesigned raster-pass approximation required. |
| Arbitrary LT pixel shader / Vulkan SPIR-V | Not supported | Must be expressed using fixed-function state and draws or remain on CPU. |
| Resource setup, scene preparation, command submission | Host CPU/API | Not GPU-compute work. |

“Supported” means an operation class exists in documented hardware. It does not assert that the current LT algorithm has a drop-in mapping or that output will match modern LT.

## Percentage policy

Do not publish a percentage of “LT supported” until the actual LT/Z-Escargot operation graph has been enumerated and weighted. A percentage by operation categories, shader instructions, execution time, or rendered pixels produces different answers. Earlier conversational estimates of 50–60% are hypotheses only and are not measurements.

A defensible first report should separately count:
1. operation nodes directly mapped to VSA-100 fixed-function state;
2. nodes requiring multiple fixed-function passes / host preparation;
3. nodes that remain CPU-only or are unsupported;
4. estimated and then measured time share for each class, when an emulator or real board is available.

## Proposed wrapper response

Each LT request should receive one of:
- `native_fixed_function`: directly representable by documented VSA-100 state;
- `raster_pass_required`: possible only as one or more legacy draw passes;
- `host_cpu_required`: computation remains on CPU;
- `unsupported`: no correct mapping known.

Include a reason and required fallback. Never silently claim a Vulkan, compute-shader, or ray-tracing capability.

## Validation plan

1. Extract the current LT/Z-Escargot stages from the authoritative code branch and map every stage to the table above.
2. Build small exactness probes for triangle/depth/texture/blend and for any proposed reflection or bump mapping pass.
3. Use a VSA-100 emulator for functional experiments where possible; distinguish emulated timing from hardware timing.
4. Only claim Voodoo5 throughput after testing on real VSA-100 hardware with a documented API/driver setup.
5. Keep this experiment isolated from master until a working backend exists.

## References

- 3dfx, *Voodoo5 5500 Reviewers Guide*, Feature Summary for VSA-100: https://www.voodooalert.de/de/files/whitepaper/Voodoo_5_Reviewers_Guide_PC.pdf
- 3dfx VSA-100/Voodoo5 product feature archive: https://www.3dfxzone.it/dir/3dfx/prodotti/voodoo55500pci/
- Voodoo5 5500 board overview and technical feature set: https://www.3dfxzone.it/dir/3dfx/voodoo5/faq/general/

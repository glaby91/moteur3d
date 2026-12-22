# LT experimental backend family — 3dfx

Status: capability study; no hardware backend is implemented.
Branch: `experiment/v17-lumatrace-3dfx-backends`
Base: `master`

## Purpose

Define how LT could ask a 3dfx backend about an operation and receive a truthful capability answer across different 3dfx generations. Do not treat “3dfx” as one GPU: Voodoo Graphics, Voodoo2, Voodoo3, VSA-100/Voodoo4 and Voodoo5 differ in raster features, memory arrangements, APIs and multi-chip behavior.

This backend family is not Vulkan. Legacy cards expose their own fixed-function graphics interfaces and need matching operating-system drivers. The wrapper is an LT-facing abstraction over those interfaces; it does not replace the board driver.

## Wrapper capability results

- `native_fixed_function`: representable in the card's fixed-function pipeline.
- `raster_pass_required`: possible only by composing one or more legacy raster passes.
- `host_cpu_required`: calculation must run on the host CPU.
- `unsupported`: no correct mapping available for that device/API.

Every answer must identify the detected card/generation, API path, reason, and fallback. Capability must be detected per board/profile rather than inferred from the 3dfx brand.

## LT/Z-Escargot work classes

Fixed-function raster operations may include triangle setup and rasterization, depth, texture lookup and interpolation, supported texture combines, fog, blending, and generation-specific effects. The exact set is device-dependent.

Z-Escargot ray traversal, arbitrary intersections, programmable bounce decisions, and general-purpose shader code are not native fixed-function operations on these generations. Keep them on CPU or investigate a specifically correct raster-pass formulation. Never label this as native compute.

## Profiles to study

| Profile | Branch |
|---|---|
| Voodoo 5 5500 / VSA-100 | `experiment/v17-lumatrace-vsa100-voodoo5-5500` |
| Voodoo 2 SLI | `experiment/v17-lumatrace-voodoo2-sli` |

This family branch is the common interface and capability vocabulary. Device-specific behavior belongs in the relevant profile branch.

## Percentage policy

Do not state a supported percentage until the actual LT/Z-Escargot operation graph is mapped. Report counts and time shares separately: direct fixed-function, multi-pass raster, CPU-only, and unsupported. Emulator timing must not be presented as physical-board timing.

## References

- 3dfx Voodoo Graphics programming reference (Glide): https://www.gamers.org/dEngine/xf3D/glide/glideref.htm
- 3dfx Voodoo2 specification: https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf
- 3dfx Voodoo5 5500 Reviewers Guide: https://www.voodooalert.de/de/files/whitepaper/Voodoo_5_Reviewers_Guide_PC.pdf

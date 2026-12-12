# Five WARP optimizations + Snail Vision — 2026-12-12

Source integration only. No native build or hardware FPS validation performed for this change.

- Collision: existing nearest-hit API receives the exact strict side/ceiling query distance. Floor support and jumping unchanged.
- Textures: RGB8 -> linear float32 lookup (256 values); inverse conversion and mip accumulation order unchanged.
- Bilateral denoise: reusable per-pixel luminance (4 bytes/pixel), same neighborhood and accumulation.
- Bloom: horizontal triangular convolution via sliding sums; vertical pass unchanged. No active V17 caller found.
- Escargot experimental visibility: exact KD tree for >=64 observations, stable distance/id tie handling, exhaustive fallback. Not a new LT2 runtime algorithm.
- Snail Vision: F1 while Escargot is enabled (F8). Default off; F1 preserves the selected presentation mode. Native rendering uses a separate transparent input-pass-through overlay, preview uses the existing QImage composition. Actual submitted resident source blocks on DX11/LumaTrace and Vulkan; green selected, blue reused cached plan, label counts submitted source triangles (dedup across receivers). Markers on-screen only; no fabricated rejected or pending source markers, no per-source lock claims. Not supported for legacy/non-resident paths. No geometry, shadows or reflection participation. The native overlay may affect desktop compositor timing; benchmark with F1 off. Captures of the diagnostic QImage include glyphs.

Module revisions only for edited source ownership; V17 engine revision unchanged. CI must later validate C++ compilation, scene traversal/optical parity, Qt key routing and GPU backends before claiming production runtime validation.

## Source-level model checks (no compilation)

Independent Python/NumPy float32 and integer reference models executed locally: 22,299,636 RGB8 decode channel comparisons across mip chains, 60,912 horizontal Bloom channel sums (including width 1 and replicated borders), 1,156,239 bilateral-filter output pixels, 6,000 exact four-neighbor KD-tree queries (including collinear and tie cases), and 10,000 strict collision-distance selection checks. No differences in these models. The collision check models threshold logic only, not the actual BVH/primitive traversal. No physical GPU performance measurement or native C++ execution. Registry preflight: 42 modules, 151 unique sources, no missing/duplicate source or invalid dependency.

Shortcut revision: F1 replaces Ctrl+Alt+E to avoid interfering with crouching and scene interaction. Application-wide hidden action and native exploration key handling; auto-repeat disabled. UI revision 009.

## F1 swapchain hotfix
F1 no longer overrides nativeDirectSelected, reselects backend output, changes generation or restores mouse capture. Native markers are collected from the actual successful resident plan without readback and displayed in an owned transparent, non-activating top-level overlay. The overlay follows viewport bounds and is hidden when disabled, changing backend, on fallback or on F8. Native GPU presentation is never switched by F1. Preview retains QImage markers. Runtime validation on physical Windows hardware remains required.

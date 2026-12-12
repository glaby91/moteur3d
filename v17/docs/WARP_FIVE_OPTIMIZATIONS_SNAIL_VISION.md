# Five WARP optimizations + Snail Vision — 2026-12-12

Source integration only. No native build or hardware FPS validation performed for this change.

- Collision: existing nearest-hit API receives the exact strict side/ceiling query distance. Floor support and jumping unchanged.
- Textures: RGB8 -> linear float32 lookup (256 values); inverse conversion and mip accumulation order unchanged.
- Bilateral denoise: reusable per-pixel luminance (4 bytes/pixel), same neighborhood and accumulation.
- Bloom: horizontal triangular convolution via sliding sums; vertical pass unchanged. No active V17 caller found.
- Escargot experimental visibility: exact KD tree for >=64 observations, stable distance/id tie handling, exhaustive fallback. Not a new LT2 runtime algorithm.
- Snail Vision: F1 while Escargot is enabled (F8). Default off, diagnostic QImage path only, returns to original presentation setting on toggle off. Actual submitted resident source blocks on DX11/LumaTrace and Vulkan; green selected, blue reused cached plan, label counts submitted source triangles (dedup across receivers). Markers on-screen only; no fabricated rejected or pending source markers, no per-source lock claims. Not supported for legacy/non-resident paths. No geometry, shadows or reflection participation. Debug presentation is not representative of normal native FPS. Captures of the diagnostic QImage include glyphs.

Module revisions only for edited source ownership; V17 engine revision unchanged. CI must later validate C++ compilation, scene traversal/optical parity, Qt key routing and GPU backends before claiming production runtime validation.

## Source-level model checks (no compilation)

Independent Python/NumPy float32 and integer reference models executed locally: 22,299,636 RGB8 decode channel comparisons across mip chains, 60,912 horizontal Bloom channel sums (including width 1 and replicated borders), 1,156,239 bilateral-filter output pixels, 6,000 exact four-neighbor KD-tree queries (including collinear and tie cases), and 10,000 strict collision-distance selection checks. No differences in these models. The collision check models threshold logic only, not the actual BVH/primitive traversal. No physical GPU performance measurement or native C++ execution. Registry preflight: 42 modules, 151 unique sources, no missing/duplicate source or invalid dependency.

Shortcut revision: F1 replaces Ctrl+Alt+E to avoid interfering with crouching and scene interaction. Application-wide hidden action and native exploration key handling; auto-repeat disabled. UI revision 009.

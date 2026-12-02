# Modular 003 — CPU surface extraction and preflight
Base 002: 62947457b87a38f245762d64f75c79641f14e902. No renderer build, no merge.
## Implemented
- Common authored emission (namespace-only extraction).
- Shared raster UV material scale and box projection; GPU vertex layouts unchanged (DX11 44 bytes vs Vulkan 36 bytes).
- LumaTrace CPU representative albedo, sRGB conversion, ray transparency extracted without changing formulas or ray-specific behavior. Raster transparency is a distinct contract, not silently replaced.
- Vulkan runtime installation and loader check; benchmark timing classification and scene-load measurement from earlier 003 commits.
## Executed checks
- 7 exact source equivalence checks against 002 (whitespace-normalized function bodies; emission namespace-only comparison).
- 20000 deterministic independent model assertions, 10,000 UV projections including normal ties and 10,000 ray transparency classifications. JavaScript float32 projection model; not native execution or image parity.
## Next gates
- Compile and run same-backend old/new exact image hashes, then DX11/Vulkan cross-backend visual comparisons. No GPU/FPS gain claimed.
- Audit shared immutable geometry descriptors and cache keys (scene identity/revision, material policy, texture settings, lifetime); do not introduce a second full mesh or force common GPU layout. Cache sharing not yet implemented.
- Prioritize DX11/Vulkan. Preserve LT2 shaders and specific algorithms unless measured major gain. No speculative reuse of mutable resources. CPU helper availability is not evidence that all three consume each helper.

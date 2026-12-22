# LT2.5.003 — conservative visibility region prototype

Standalone C++17 prototype, not wired to native rendering. For each bounding sphere, bound the legacy-style frustum expressions over a translation box with fixed camera basis and projection. Classify as always visible, always outside, or uncertain. Reuse only proven decisions within that region; exact predicate on uncertain bounds. A changed orientation, projection or translation outside the region requires a new proof or normal culling. Catalogue identity must be checked by the eventual adapter. Never cache optical selections or rendered pixels here.

The proof bounds the same sequence of rounded float operations, under IEEE round-to-nearest, no contraction or fast math. Native dot, radius, projection and compiler settings must be audited for equivalence before integration. Exceptional inputs, nonfinite bounds and unsupported arithmetic require fallback. This is not a guarantee of native image parity.

## Local execution, 2026-12-15
GCC C++17 -O2 -Wall -Wextra -Werror -pedantic -ffp-contract=off -fno-fast-math: PASS. Separate UBSan build: PASS. Both printed:
```
decisions=13107200 stable=13010080 fallback=97120 proofs=409600 errors=0
```
4096 synthetic spheres, 100 orientations, 32 translations per anchor within +/-0.5 m per axis; explicit near/far/side boundary spheres. Orientation remains fixed within each anchor; no rotation reuse. 99.26% of per-frame decisions reused, 0.74% exact fallback. 409600 initial classifications are additional work. No FPS or net time improvement measured. Scene distribution and pose repetition are synthetic, not HD620 results.

Tested Git blobs (verified against published files):
- visibility_region.h babc601eec4f2bb7383b677b2fc497aba0c2110c
- visibility_region_test.cpp 39846e3f9ebf1e7e15ab95e48f721b268af56fc0

Next: amortization benchmark including proof costs and memory, adversarial boundary and floating point tests, audit native precise arithmetic and camera equivalence, then optional adapter with catalogue lifetime guard and exact fallback. Keep master and existing default render path unchanged. No native build or merge.

# NoRender Ultimate — NRU018–037
Experimental branch `feature/nru018-spherical`, checkpoint 18 December 2026. No merge to master. The offline source is WARP scene V17.650; [immutable scene archive](https://github.com/glaby91/moteur3d-scene/releases/download/scene-z-orb-V17.650/V17-scene.zip), SHA256 `2f5f2990efca10afc66e685f12ac6be2ae5aaaddc6988ac754087f671bd78162`.

## Reusable spherical objects (NRU037)

[Instance catalogue and complete reusable assemblies](README_NRU037.md): 5,265 logical objects, 19,244 physical sphere placements, 7,601 reusable masters (2,862 fewer acquisitions). 644 unique multi-sphere prefabs cover 918 assembly placements. All 620 archived geode masters retained. Real catalogue validated locally; the two-master instanced pilot is tracked by CI. Full scene illumination is not yet complete.

## Current spherical compositor (NRU025–036)

[Current implementation and verified results](README_NRU029.md) · [Exact scene coverage NRU036](SCENE_COVERAGE_NRU036.md) · [Full inventory CSV](coverage036/scene-coverage.csv).

The new free-camera WebGL2 compositor reconstructs ZORB from 620 acquired facet masters without loading source triangles. Of the 6576 authored scene instances, 5956 are missing from direct display, including 19 components of ZORB itself. Contextual HDR reflections are not direct display coverage. NRU033 (intrinsic mask) and NRU034 (local depth correction) are distinct viewer variants. NRU035 higher-definition physical-master pilot (12 assets) completed and preserved.

## Architecture and source index
- Historical NRU012–017: [vector017](../vector017/README.md).
- NRU018: [acquire](acquire.py), [asset](asset.py), [runtime](runtime.py), [spatial](spatial.py), [ViewBank](viewbank.py), [NPM](npm.py), [NPM Hybrid](npm_hybrid.py).
- NRU019: [WARP bake](bake_warp.py), [materials](materials.py), [nearfield](nearfield.py), [reprojection](reproject.py), [scene rendering](render_warp.py).
- Native compute: [HLSL/C++](native/), [packet export](native_export.py), [comparison](native_compare.py).
- NRU020: [SceneToObject](scene_to_objects020.py), [RayLearn](raylearn020.py), [EXR verification](verify_raylearn020.py), [NPM packing](pack_raylearn020.py), [Master planner](master_plan020.py).
- [Optical layers](LAYERS.md), [roadmap](ROADMAP-NRU.md). Tests: test_*.py; benchmarks: bench_*.py.

## Reproducible CI evidence
All linked artifacts are temporary GitHub Actions downloads, not permanent binary storage. Results refer to their original commits and runners; no physical GPU or final artistic certification.

| Campaign | Verified results | Run / artifacts |
|---|---|---|
| NRU018 NPM | 2.715 GB decoded arena; 1000 offset tests; exact frame parity | [run](https://github.com/glaby91/moteur3d/actions/runs/49815297989) · [artifact](https://github.com/glaby91/moteur3d/actions/runs/49815297989/artifacts/17008091684) |
| NPM Hybrid | 128 MiB cache, 355.8 MB compressed+decoded payload, 0.909 s median on measured runner; 86.9% reduction vs decoded arena | [run](https://github.com/glaby91/moteur3d/actions/runs/49847604769) · [artifact](https://github.com/glaby91/moteur3d/actions/runs/49847604769/artifacts/17023747236) |
| Native DX11 | 2 real cameras at 960x540, exact CPU parity; software dispatch+readback 250.5/213.1 ms excluding prep/upload | [run](https://github.com/glaby91/moteur3d/actions/runs/49858062888) · [artifact](https://github.com/glaby91/moteur3d/actions/runs/49858062888/artifacts/17026434423) |
| NRU019 quality | 4712 assets, 15956 placements, 4005 textured; pool/exterior nonblack fractions .971/.595; coverage is not quality | [run](https://github.com/glaby91/moteur3d/actions/runs/49883917043) · [renders](https://github.com/glaby91/moteur3d/actions/runs/49883917043/artifacts/17043724777) · [library](https://github.com/glaby91/moteur3d/actions/runs/49883917043/artifacts/17045181754) |
| NRU020 catalogue | 6576 source instances, 10463 assets, 19244 placements, 517 split parents, area conservation, 1000 randomized triangle/UV tests plus 4 box fixtures | [run](https://github.com/glaby91/moteur3d/actions/runs/49910750467) · [catalogue](https://github.com/glaby91/moteur3d/actions/runs/49910750467/artifacts/17052186414) |
| NRU020 smoke and real asset | 44 float32 channels, lossless EXR ZIP, checksum; full 24-view real-asset smoke derivative, 1000 pack tests and asymmetric fixture; 3 nonempty 640x360 runtime renders | [smoke](https://github.com/glaby91/moteur3d/actions/runs/49910750467/artifacts/17048699568) · [real asset](https://github.com/glaby91/moteur3d/actions/runs/49910750467/artifacts/17052810838) |
| NRU020 Master pilot | 3 views 1024², 4096 samples max, 32 bounces, 1209.54 s, 8.64 MB EXR; 102312 retained and 10007 discarded edge samples | [run](https://github.com/glaby91/moteur3d/actions/runs/49912307718) · [master](https://github.com/glaby91/moteur3d/actions/runs/49912307718/artifacts/17053666435) · [queue](https://github.com/glaby91/moteur3d/actions/runs/49912307718/artifacts/17050808764) |
| Master artistic acquisition | 3 equatorial angles 0/90/180 degrees per selected fragment, parallel jobs; luminaire 109.37 s, ZORB 174.83 s, lift running at checkpoint | [run](https://github.com/glaby91/moteur3d/actions/runs/49931937540) · [luminaire](https://github.com/glaby91/moteur3d/actions/runs/49931937540/artifacts/17060828918) · [ZORB](https://github.com/glaby91/moteur3d/actions/runs/49931937540/artifacts/17060474524) |

## Reproduce
From this directory, install Python dependencies numpy, Pillow, OpenEXR; Blender with Cycles and numpy for offline acquisition. Use the linked workflows for exact CI commands.
```sh
python render_warp.py /path/to/NRU019-library output --camera v4_piscine --width 960
python verify_raylearn020.py /path/to/master 3
blender -b --python-use-system-env --python-exit-code 1 --python raylearn020.py -- --catalogue /path/to/catalogue --texture-root /path/to/benchmark-civic --asset c7d499df800c99a515bb0b0306cb70fdf3ba82bdc3a30626fab6ea0c25f0b5cf --profile master --view-range 512:513 --out fresh-zorb-master
```

## Current limitations and decisions
- Master is immutable 1024² HDR 44 channels. Three-view captures are NOT a full angular library; existing packer requires complete grids. No fabricated views or replacement of old complete banks with incomplete ones. Current HDR masters use isolated studio lighting, not contextual WARP reflections.
- ZORB selection is one mirror facet, luminaire a diffuser fragment, lift a glass door, not whole objects. Porsche identity not confirmed. No full-scene RayLearn composition yet.
- Visual inspection of NRU019 showed low fidelity, fragmented art, pixelated edges, orientation defects and missing sky. No artistic pass declared.
- Depth/alpha boundary losses remain; preserve master and measure exact sample coverage. Need complete angles, proper identity mapping between partition catalogues, correlated edge depth, multi-material groups and contextual illumination before replacement.
- Full plan: 11,383,744 views, 2.10 PB theoretical uncompressed float32, 1,422,968 8-view tasks. No full-scene acquisition launched. Distributed workers, resume/merge, storage budget and deduplication pending.
- NPM advanced, independent sampling and FSAA, dynamic lighting, Z-Deform and DeepLearn are roadmap, not finished. Persistent GPU cache, HD620 physical benchmarks and WARP integration still pending.

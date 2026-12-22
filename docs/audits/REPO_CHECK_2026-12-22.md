# Audit global du dépôt moteur3d — 22 décembre 2026

Référence auditée : `master` à `447da95d0d8710760644f8240a587d30f46e4958`. Références lues via GitHub. Les fonctions de branche ci-dessous sont résumées à partir du sujet du commit de tête et du diff contre `master`; une branche ancienne ou divergente ne doit pas être prise pour une version validée.

## Synthèse

- **317 branches** examinées par comparaison de commit avec `master`: 130 `behind`, 186 `diverged`, 1 `identical`.
- **100 workflows** présents sous `.github/workflows/`; les 100 sont actifs dans Actions au moment du relevé. « Actif » signifie activé, pas que le dernier lancement a réussi.
- Les chantiers couvrent le moteur V17/V16, backends et rendu, scènes et générateurs, outils et éditeurs, physique, plateforme, QA, benchmarks et packaging, ainsi que des travaux QBasic/QEdit historiques.

## Branches : inventaire fonctionnel

Le sujet de commit est le dernier commit propre à la branche tel que fourni par GitHub. Les chemins cités sont des repères du diff complet contre `master`, limités ici aux premiers chemins utiles pour garder le tableau lisible. `behind` n'a aucun fichier unique dans le compare; la branche pointe sur un ancêtre de `master` et son sujet décrit son rôle historique. Les branches `diverged` contiennent des commits de part et d'autre.

| Branche | État vs master | Commits en avance / retard | Tête (7) | Fonction indiquée par le commit de tête | Repères du diff |
|---|---:|---:|---|---|---|
| `archive/master-v9-before-warp-v17-261114` | behind | 0 / 2775 | `c045d50` | Explain missing engine sources when workflow runs on master | — |
| `audit/crossgpu39-startup` | diverged | 68 / 1108 | `73ddfac` | Diagnose build 39 from actual distributed artifact, verify scene refs and path length without rebuilding engine | `undefined`, `undefined`, `undefined`, `undefined` |
| `audit/energetik-photo-geometrie-261108` | diverged | 226 / 2399 | `958099c` | test(pripyat): check photo-guided arcade orientation and building clearances | `undefined`, `undefined`, `undefined`, `undefined` |
| `audit/fix-reflect-default-telemetry` | behind | 0 / 805 | `140bcfb` | Defer Android Vulkan surface acquisition until raster completes | — |
| `audit/v17-core-stability-001` | behind | 0 / 982 | `d2e585f` | CI: run Windows modular stability benchmark with full telemetry and local audio | — |
| `audit/v17-core-stability-002` | behind | 0 / 980 | `6294745` | [skip ci] Record 72 executed CMake evidence-classification cases | — |
| `audit/v17-core-stability-003` | behind | 0 / 949 | `0582b22` | Trigger V17.037 Modular 003 Windows benchmark retry | — |
| `bench/dx11-eu-orbit-remote-001` | diverged | 31 / 862 | `7edafbf` | Harden DX11 EU campaign runner | `undefined`, `undefined`, `undefined`, `undefined` |
| `bench/v17-443-diagnostic-goulots-261113` | diverged | 15 / 1583 | `8450d40` | Compile and smoke-test default, no-shadow, no-material-detail and legacy pixel shader variants with JSON flag checks | `undefined`, `undefined`, `undefined`, `undefined` |
| `bench/v17-443-msaa-resolve-multicam-261113` | diverged | 23 / 1583 | `8fa4fc1` | Package only rebuilt benchmark executable with experimental Stats ABI; eliminate stale GUI and utility binaries to prevent unsafe DLL mismatch | `undefined`, `undefined`, `undefined`, `undefined` |
| `bench/v17-443-warp-mesures-261113` | diverged | 2 / 1583 | `321e7db` | Execute real six-run DX11 WARP 1366x768 benchmark on Windows runner, archive raw JSON CSV and compare MSAA1/2/4 | `undefined`, `undefined` |
| `bench/z-escargot-dx11-gpu-analyzer-001` | diverged | 28 / 862 | `422004b` | Remove typographic apostrophes from DX11 bench script | `undefined`, `undefined`, `undefined`, `undefined` |
| `benchmark/luminosity-audit-v1` | diverged | 79 / 1357 | `900bf11` | Parcours 30 s : activer la préparation des triangles par défaut dans le lanceur Windows | `undefined`, `undefined`, `undefined`, `undefined` |
| `ci/v17-lumatrace-master-package-20261207` | diverged | 1 / 795 | `1a421c8` | Build LumaTrace Windows package from master | `undefined` |
| `ci/v17-lumatrace-qtmultimedia-20261207` | diverged | 1 / 794 | `2bede95` | Install Qt Multimedia for the LumaTrace package | `undefined` |
| `codex/benchmark-luminance-parity` | diverged | 5 / 1208 | `2088ed5` | Fix Windows drawing assembly reference | `undefined`, `undefined`, `undefined`, `undefined` |
| `codex/compute-gi-profiles-20261210` | diverged | 2 / 788 | `c8a32ac` | Include D3D11 compute shader in Windows package | `undefined`, `undefined`, `undefined`, `undefined` |
| `codex/cpu-pbr-gi-unified-build-20261211` | behind | 0 / 785 | `80a06a5` | Enable build on CPU PBR validation branch | — |
| `codex/fix-benchmark-json-write` | diverged | 4 / 1324 | `c3f5cfc` | Write benchmark JSON atomically in v17 | `undefined`, `undefined`, `undefined`, `undefined` |
| `codex/lumatrace-memory-allocation-fix-2026-11-22` | behind | 0 / 1360 | `12462e1` | Advance LumaTrace backend revision to 007 | — |
| `codex/lumatrace-v17-backend-study` | diverged | 1 / 1390 | `e6789e2` | docs: archive LumaTrace V17 backend study | `undefined` |
| `codex/scene-updater-background` | behind | 0 / 1233 | `8231246` | Fix scene updater header compilation | — |
| `codex/v17-001-versioning-scene-604-hud-radio-daynight` | behind | 0 / 1387 | `d50ba67` | Make V17.603 scene packaging steps idempotent | — |
| `codex/v17-engine-benchmarks-readme` | behind | 0 / 1213 | `bd6964f` | Fix campaign report return status and summary write error path | — |
| `codex/v17-full-backend-benchmark-json` | diverged | 7 / 1360 | `f4ed66d` | Mark unsupported LumaTrace scenes as skipped | `undefined`, `undefined`, `undefined`, `undefined` |
| `codex/v17-lighting-culling-shadows-2026-11-22` | behind | 0 / 1345 | `7822ed2` | docs: rewrite project README for V17.003 release candidate | — |
| `codex/v17-lumatrace-backend-test` | behind | 0 / 1360 | `12462e1` | Advance LumaTrace backend revision to 007 | — |
| `codex/v17-scene-reference-release` | diverged | 4 / 1360 | `689cc1f` | Fix assembly for standalone reference scene | `undefined`, `undefined` |
| `codex/v17.521-unified-native-view` | diverged | 1 / 1453 | `d16e431` | V17.521: isolate native render windows by backend | `undefined`, `undefined`, `undefined` |
| `codex/v17.522-vulkan-present-lifetime` | behind | 0 / 1438 | `945f26e` | Ship corrected pool cupola with V17 Windows build | — |
| `codex/v17.523-full-vulkan-shipping` | behind | 0 / 1411 | `7e32ee5` | Clarify GI bake users in renderer controls | — |
| `codex/v17.523-vulkan-optimization-audit` | diverged | 34 / 1451 | `100b2b2` | Document measured day-night scheduling mitigation as unverified | `undefined`, `undefined`, `undefined`, `undefined` |
| `codex/v17.541-pbr-image-maps` | diverged | 5 / 1429 | `fc48d60` | Declare pool water for V17 scene builds | `undefined`, `undefined`, `undefined`, `undefined` |
| `codex/v17.541-pbr-image-maps-ci` | behind | 0 / 1421 | `8e41622` | Document V17.541 PBR image and water fixes | — |
| `codex/v17.600-mega` | behind | 0 / 1395 | `0c84a2e` | docs(v17.600): record Cycles renderer comparison | — |
| `design/z-scene-compiler` | diverged | 1 / 1085 | `0631268` | docs: specify Z Scene Compiler 001 and MASTER/COMPILED/COMPARE [skip ci] | `undefined` |
| `develop` | diverged | 3 / 2 | `c6825f3` | Refit only canopy BVH branches during motion | `undefined`, `undefined` |
| `diagnostic/v17-010-build760-lumatrace` | diverged | 1 / 1192 | `0dcf45e` | diag: instrumenter la build 760 sans modifier le rendu LumaTrace | `undefined`, `undefined`, `undefined`, `undefined` |
| `distribution/v17-316-direct-zip-261111` | diverged | 2 / 1884 | `141fc36` | distribution: publier ZIP original V17.316 en téléchargement direct via pipeline Windows existant | `undefined`, `undefined` |
| `docs/v17-435-dxgi-direct-present-roadmap-261113` | diverged | 1 / 1663 | `b80eddd` | docs(perf): record non-executed DXGI direct-present proposal and A/B protocol for V17.435 | `undefined` |
| `docs/v17-consignes-direct-gpu-et-versioning-261111` | diverged | 1 / 1896 | `e926271` | docs(V17): fixer consignes Direct GPU et versioning de chaque modification | `undefined`, `undefined` |
| `docs/warp-studio-specification` | diverged | 4 / 1110 | `49823fe` | docs(engine): record V17.031 re-audit and reflection-only Escargot scope | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/lt2-async-prepare-001` | behind | 0 / 731 | `d94dcc5` | CI: LT2 Async 002 Windows build gated by 1000-case simulation and real optical plan parity | — |
| `experiment/lt2-experimental-004` | behind | 0 / 700 | `a146e40` | CI: gate Windows compilation on 1250 randomized preflight tests, package complete Experimental 004 benchmark | — |
| `experiment/lt2-geometry-001` | behind | 0 / 710 | `1091f79` | CI: publish complete LT2 Geometry 001 package with native benchmark | — |
| `experiment/lt2-shader-001` | behind | 0 / 728 | `2740f0b` | CI: auto-build LT2 Shader 001 with FXC validation and assembly diagnostics | — |
| `experiment/lt2-shader-002` | behind | 0 / 723 | `b0ec3c0` | CI: auto-build Shader 002 with four independent runtime mode launchers | — |
| `experiment/lt2-shader-003` | behind | 0 / 716 | `d1c4888` | CI: publish complete Shader 003 Windows engine with integrated benchmark and syntax gate | — |
| `experiment/manhattan-silent-hill-2026-10-30` | behind | 0 / 2503 | `f33b18b` | fix: preserve DirectX texture color channels | — |
| `experiment/v9.3-temporal-workers-2026-10-29` | behind | 0 / 2740 | `bb13d1b` | Record third candidate-first N+1 measurement | — |
| `experiment/v17-371-full-pipeline-profiling-261112` | diverged | 3 / 1812 | `586f23f` | experiment(V17.371): 12 controlled pipeline, lighting, MSAA and geometry benchmarks with WARP snapshots | `undefined`, `undefined`, `undefined` |
| `experiment/v17-372-pbr-light-culling-ab-261112` | diverged | 6 / 1812 | `8cdbdcb` | experiment(V17.372): 12 matched WARP full-PBR light-culling A-B comparisons and captured images | `undefined`, `undefined`, `undefined` |
| `experiment/v17-376-cpu-light-frustum-ab-261112` | diverged | 8 / 1812 | `fdaae56` | experiment(V17.376): eight matched camera/MSAA WARP reference-vs-CPU-light-selection benchmarks | `undefined`, `undefined`, `undefined` |
| `experiment/v17-377-cpu-tile-light-masks-261112` | diverged | 11 / 1812 | `3895044` | experiment(V17.377): benchmark 8 full PBR versus CPU-tiled lights runs; compare images and CPU/GPU costs | `undefined`, `undefined`, `undefined` |
| `experiment/v17-378-lightweight-z-prepass-261112` | diverged | 13 / 1812 | `13ad19d` | experiment(V17.378): measure zero-CPU-lighting GPU Z-prepass in 8 matched DirectX WARP runs | `undefined`, `undefined`, `undefined` |
| `experiment/v17-444-peripheral-multires-dx11-261113` | behind | 0 / 1534 | `8ffd3ae` | perf(sky): smooth visible wind drift and skip expensive solar halo outside sun | — |
| `experiment/v17-escargot-001` | diverged | 48 / 1138 | `b2cbbb7` | Escargot G exploration: native DX11 swapchain default, preserve HWND on F8, validate zero image readback | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-escargot-gpu-007` | diverged | 73 / 1138 | `077cd2b` | Launch authorized Object007 Windows integration and profiling build | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-escargot-gpu-008` | diverged | 79 / 1138 | `bc1eb94` | Launch isolated Object008B Windows build after five preflight checks | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-escargot-multilayer-003` | diverged | 58 / 1138 | `bc1feee` | Launch independent multilayer validation and document optical scope | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-escargot-object-002` | diverged | 56 / 1138 | `e5ebc01` | Escargot Object 002: global all-object all-face parity and exact seeded packet traversal | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-escargot-object-005` | diverged | 65 / 1138 | `24e176c` | Object005 use authorized optical patches and slab faces instead of rejecting entire receivers | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-escargot-profile-005` | diverged | 67 / 1138 | `3d22f9f` | Ensure matched cache policy and avoid extra geometry copy in sky-only profiling control | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-escargot-raster-004` | diverged | 61 / 1138 | `1420a17` | Restore Object004 shader after Z-prepass and gate on actual water reflection signal | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-escargot-resident-006` | diverged | 70 / 1138 | `1967b91` | Fix Object006 profiler baseline: isolate water without changing production Z Reflect policy | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lt-memory-001` | diverged | 57 / 1108 | `d74ab5e` | LT MEMORY 001: lossless chart packing, bounded buffers and reduced HD620 memory traffic; authorize isolated Windows CI | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lt-memory-002` | diverged | 58 / 1108 | `00dca14` | LT MEMORY 002 preview: avoid duplicate GI probe read and inactive atlas writes; authorize Windows CI | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lt-memory-003-clean-package` | diverged | 63 / 1108 | `f61fade` | Consolidate Windows package into one launcher; preserve legacy scripts and telemetry | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lt-memory-003` | diverged | 62 / 1108 | `0d05ab9` | Authorize Z MEMORY 003 Windows build and native memory tests plus day/night WARP parity | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lt-memory-004-crossgpu` | diverged | 68 / 1108 | `f9eb380` | CrossGPU startup fix: persistent detailed diagnostics, real process exit codes, failed archive upload and full 2048 native packaged startup gate | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lt-memory-004` | diverged | 66 / 1108 | `ef06d2b` | Authorize MEMORY 004 Windows build, exact day/night pixel parity, active optimization telemetry and single launcher package | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lumatrace2-005` | diverged | 33 / 1108 | `a48115b` | fix(lt2): avoid Win32 near macro in priority scheduling; retry authorized Windows build | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lumatrace2-006` | diverged | 39 / 1108 | `26ff7ab` | ci(lt2): restore PHOTO-006 script and fail fast on PowerShell syntax | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lumatrace2-007` | diverged | 40 / 1108 | `7a3a817` | LT2.007: P4 native matrix, shared corner capacity and level telemetry [skip ci] | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lumatrace2-008` | diverged | 41 / 1108 | `12fe611` | LT2.008: separate cached radiance and P4 display demand; slot telemetry [skip ci] | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lumatrace2-009` | diverged | 46 / 1108 | `7a87d08` | V17.034 LT2.009 ZSCENE001: authorized Windows validation with incident cache A/B | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lumatrace2-010` | diverged | 49 / 1108 | `a3b9a8a` | V17.035 LT2.010 A2: authorized Windows validation and four-mode native benchmark | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lumatrace2-build` | diverged | 39 / 1108 | `66e3bc6` | Build LT2.003 Windows with PHOTO-006 capability and validation gates | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lumatrace2-v15` | diverged | 56 / 1108 | `f23446b` | Authorize V17.036 LT2 V15 Windows compile, native day/night gate and automatic LT1/V15 A/B | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-lumatrace-1v4-bvh4` | diverged | 8 / 1108 | `c79f961` | Benchmark mixed 1/2/3/4 points on real BVH4 with fixed geometric sample order | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-vulkan-hd620-diag-exit-fix-261115` | diverged | 132 / 1525 | `36fd157` | Include GUI and native console diagnostic binaries in Windows artifact and verify both on CI | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-vulkan-hd620-optimized-261115` | diverged | 122 / 1525 | `8e2d668` | Fix benchmark summary for Windows PowerShell 5.1 (.NET Framework lacks Double.IsFinite) | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-vulkan-khronos-bench-261115` | diverged | 92 / 1525 | `eae9862` | Include black-screen offscreen and WSI GPU diagnostic in deliverable Windows package | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-vulkan-raster-backend-261114` | diverged | 70 / 1525 | `d7c2118` | fix(vulkan-wsi): separate display VkSurfaceKHR from PBR texture and define Win32 platform before all headers | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-vulkan-vs-dx11-hd620-261114` | diverged | 13 / 1525 | `18f34d5` | ci: locate and package Windows Vulkan loader from LunarG SDK, gate launch smoke by runtime availability | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/v17-z-telemetry-001` | diverged | 6 / 1090 | `8276683` | [skip ci] Forward all projected Escargot planner metrics and worker timing to telemetry | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/vulkan-khronos-instrumented-261115` | diverged | 2 / 1525 | `f5a25e2` | Document Khronos experiment matrix and integration requirements | `undefined`, `undefined` |
| `experiment/z-gpu-analyzer` | diverged | 19 / 1080 | `259caba` | ZGPU 005: GeForce 930MX/Maxwell target, explicit NVIDIA launcher for hybrid laptops, legacy NVML entry points | `undefined`, `undefined`, `undefined`, `undefined` |
| `experiment/z-scene-compiler-001` | diverged | 43 / 1108 | `9518429` | Authorized V17.033 LT2.007 Z Scene Compiler 001 Windows validation build | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/backend-capability-profiles-001` | diverged | 2 / 935 | `79604cc` | test(v17): report capability simulation decisions | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/cpu-pbr-hdr-denoise-2026-11-05` | diverged | 1 / 2432 | `9a92b47` | Add CPU offline PBR HDR shading and denoising | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/energetik-auditorium-clearheight-116-261110` | diverged | 277 / 2399 | `da96d72` | docs(Energetik): clarify 11.6m interior vs 21m study maximum, avoid double-counting heights | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/energetik-entrance-lattice-261109` | diverged | 266 / 2399 | `072f9da` | docs(Energetik): corrected identification and nonmetric roof-lattice experiment | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/energetik-palace-aerial-survey-261109` | diverged | 273 / 2399 | `66a21e9` | fix(Photo2Scene): canonicalize ROI timestamp keys as float strings | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/genesis-007-hlsl-bench` | behind | 0 / 239 | `1d28671` | GENESIS007 fix Windows NOMINMAX collision and prevent incomplete package publication | — |
| `feature/genesis-008` | behind | 0 / 194 | `9cae090` | GENESIS008: assemble validated standalone A/B benchmark with reference, immutable scene and sweep | — |
| `feature/genesis-009-zmemory007` | behind | 0 / 188 | `1e27129` | V17.041 Z MEMORY 007 persistent spatial CPU layout, conservative GPU light-grid rejection, focused main raster A/B | — |
| `feature/genesis-009` | behind | 0 / 189 | `0379b79` | Build GENESIS visibility parity QA unconditionally outside disabled external backends | — |
| `feature/genesis-010-lt25-compute` | behind | 0 / 186 | `e94a585` | GENESIS010 stage GPU timestamps, image A/B metrics and HLSL identifier audit | — |
| `feature/genesis-011-tiled-lt25` | behind | 0 / 183 | `3d4cc27` | GENESIS011 fix X4026 uniform tile barriers; run standalone GPU parity before production build | — |
| `feature/genesis-012-hardware-first` | behind | 0 / 182 | `ddc8d2f` | GENESIS012 hardware-first ablation: lane sweep, group compaction, per-tile overflow repair and exact parity | — |
| `feature/genesis-013-hlsl-cost-profile` | behind | 0 / 169 | `f80fbcc` | GENESIS013: genesis013-full-warp.yml | — |
| `feature/genesis-014-locality-adaptive` | behind | 0 / 159 | `de7809c` | GENESIS014: genesis014-full-warp.yml | — |
| `feature/genesis-015-setup-replay` | behind | 0 / 149 | `b85882f` | GENESIS015: genesis015-full-warp.yml | — |
| `feature/genesis-016-adaptive-lanes` | behind | 0 / 140 | `dd8bb8e` | GENESIS016: genesis016-full-warp.yml | — |
| `feature/genesis-017-zgpu-integration` | behind | 0 / 50 | `fa00be6` | GENESIS017: make tile hybrid barriers unconditional and gate full build on shader smoke | — |
| `feature/gpu-profiling-and-bvh-261107` | diverged | 218 / 2399 | `a43e864` | Record renderer hardware strategy: DXR priority, D3D11 Compute GPU fallback, CPU reference; no premature backend activation | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/lt2-backend-neutral-core-001` | diverged | 40 / 935 | `9e98944` | Bound LT2 BVH traversal | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/lt3-temporal-vendor-001` | diverged | 6 / 615 | `8eb39cb` | LT3 initial portable temporal history and vendor capability contract | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/lt25-temporal-core-001` | behind | 0 / 243 | `e01fbbd` | Index LT2.5.028 and Z-FLOW work in project documentation; preserve historical releases | — |
| `feature/material-fidelity-001` | diverged | 6 / 676 | `e317da8` | CI: compile full material fidelity branch and run mip regression before packaging | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/moteur3d-gpu-load-benchmark-261107` | diverged | 183 / 2399 | `1eb662f` | Add Aide > À propos: private research engine credits, source links, photo usage distinction | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/no-render-ultimate-001` | diverged | 4 / 676 | `16e0280` | CI: compile NRU, verify integer compositor and learn exact V17.648 scene families | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/norender-017-vector` | diverged | 50 / 615 | `1fd10ae` | Execute 1000 compositor and 1000 dictionary passes plus real pool parity and exterior rendering | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru018-spherical` | diverged | 254 / 615 | `e08946a` | NRU038: record 12 verified new master acquisitions | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru-012-warp` | behind | 0 / 631 | `1fcee06` | Build and validate NRU012 V17.650 dictionary, full WARP beta and production rendering smoke | — |
| `feature/nru-013-adaptive` | behind | 0 / 621 | `e68e35d` | Fix NRU013 CI Python interpreter shadowed by Qt installer; preflight Pillow wheel and publish compiled beta before extended comparison | — |
| `feature/nru-014-sphere-matrix` | behind | 0 / 615 | `c651b75` | Document NRU014 canonical atlas architecture, exact acceptance tests and explicit limitations | — |
| `feature/nru-015-ray360` | diverged | 1 / 615 | `a4178cf` | NRU 015: radial 360 acquisition at 16K 8x8, shared scene banks, lossless archive and candidate OBJ proxies | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru-016-gpu` | diverged | 3 / 615 | `0be2f68` | Clip extended support grid with fine NR15 coverage to restore door edges and add 4K launcher | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru-baseline-002` | diverged | 6 / 676 | `73c7ee6` | Run full scene classical learning with separate training, validation and compression timings | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru-cpu-master-001` | diverged | 8 / 615 | `6c9b547` | Bundle the shared WARP core DLL and verify HDR output in the Windows package | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru-learning-003` | diverged | 15 / 676 | `7993999` | Keep exported synthetic sample lattice identical to C++ fixture and test both platforms independently | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru-scene-004` | diverged | 22 / 676 | `bae7212` | CI: compile master-derived NRU scene and benchmark all camera previews against exact fallback | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru-scene-005` | diverged | 24 / 676 | `df398f7` | CI: compare NRU004 and 005 on same runner and novel views; require identical images; package Windows offline | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru-scene-006` | diverged | 27 / 676 | `2f8c62d` | CI: test every compressed record, isolate geometry speedup, compare identical frames and build portable packages | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru-scene-007` | diverged | 32 / 676 | `225fc1e` | CI: isolate geometry candidates; select only identical and faster variants on fixed and moving views; produce offline 720p benchmark | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru-scene-008` | diverged | 36 / 676 | `2ddd0ce` | CI: evaluate eight hierarchy variants, guard image identity, confirm selection at 720p and package Windows/Linux | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru-scene-009` | diverged | 42 / 676 | `e774fae` | CI: independently benchmark affine primitives and angular pattern interpolation, no temporal frame generation in NRU selection | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru-scene-010` | diverged | 48 / 676 | `42cd05a` | Run full NRU010 learning, exact fidelity and moving 720p comparisons; package Windows/Linux | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/nru-scene-011` | diverged | 53 / 676 | `c0c7c7e` | Validate NRU011 textured mesh learning on independent paths; publish offline Linux and Windows packages | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/offline-photo-cpu-dxr-2026-11-04` | diverged | 1 / 2433 | `8f5ee9d` | Add CPU offline GI mode and DXR startup probe | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/photo2scene-energetik-13poses-valid-261110` | diverged | 279 / 2399 | `bb73aee` | ci(Photo2Scene): validate 13-view camera preparation and forbid user video publication | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/photo2scene-energetik-gaussian-cpu-261110` | diverged | 276 / 2399 | `b73a8cf` | ci(Photo2Scene): validate CPU gaussian PLY/SPLAT exporter without distributing user video | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/photo2scene-energetik-photo-projection-261110` | diverged | 283 / 2399 | `01ecee9` | docs(Photo2Scene): six real image-textured faces, heldout color checks and nonmetric geometry limitations | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/photo2scene-warp-video-261109` | diverged | 7 / 2093 | `3f18494` | data(Photo2Scene): record 2026-11-09 aerial Energetik facade and curved canopy image landmarks | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/physics-core-verriere` | diverged | 18 / 473 | `5fbb904` | Remove duplicate z-orb tag patterns | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/pripyat-arcade-lattice-study-261109` | diverged | 260 / 2399 | `f25a9d1` | feat(scene): add reference modular scene loader and validator | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/pripyat-catalog-assets-261105` | behind | 0 / 2396 | `bc5e501` | Reconstruct central square 100m context: Energetik-Polissya arch, civic frontages, roads and paving | — |
| `feature/pripyat-compute-d3d11-261107` | diverged | 130 / 2399 | `d5b6256` | Fix D3D11 compute camera projection to match CPU and raster; add regression test | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/pripyat-polissya-arcade-261107` | diverged | 260 / 2399 | `f25a9d1` | feat(scene): add reference modular scene loader and validator | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/pripyat-roads-2km-261105` | diverged | 2 / 2399 | `be9ba68` | Extend Pripyat scene with 2 km roads and terrain | `undefined`, `undefined`, `undefined` |
| `feature/pripyat-scene-assemble-scale-1to1-261107` | diverged | 172 / 2399 | `91e1fe4` | CI: export 1:1 Pripyat scene.bin without recompiling Qt or downloading another EXE | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/pripyat-square-survey-measurements-261107` | diverged | 114 / 2399 | `db9d799` | test(pripyat): verify gym window sightline to physically placed ferris wheel | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/pripyat-square-v15-beta2` | behind | 0 / 2388 | `3d123cb` | Document comprehensive no-loss branch audit and unified V15 integration plan | — |
| `feature/pripyat-topography-261105` | diverged | 1 / 2399 | `1d42174` | Add topographic terrain reference to Pripyat map | `undefined` |
| `feature/pripyat-vegetation-3d-261107` | diverged | 202 / 2399 | `b5b018c` | Link actual 500-image Intel HD 620 GPU benchmark from Pripyat project README | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/pripyat-visual-quality-baseline-261107` | diverged | 289 / 2399 | `213907f` | qa: recadrer vues natives sur arcade devant avancée et route latérale Polissya | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/reference-material-textures-261104` | diverged | 7 / 2450 | `fff05f0` | Record seat support and missing-pan components accurately | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/snail-vision-002` | diverged | 58 / 676 | `597e674` | Publish Render 1985 008 planar merge correction and exterior optimization package | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/v16-dell-native-1366x768-fhd-261110` | diverged | 1 / 2058 | `15093a0` | ci(V16): migrate checkout v5 and upload-artifact v6 to Node.js 24, retain Qt installer v4 (node24) | `undefined` |
| `feature/v16-modular-scene-dispatch` | behind | 0 / 2093 | `ce95e5a` | docs(photo2scene-warp): record executable three-camera front-plane reconstruction with holdout metrics, camera ambiguity and OBJ limitations | — |
| `feature/v16-pavillon01-gpu-cpu-lighting-parity-261110` | behind | 0 / 2081 | `0d8d8d2` | ci(V16): A/B compare GPU 0-bounce vs 2-sample bounce against same CPU GI frame | — |
| `feature/v16-raster-first-25ms-feasibility-261110` | diverged | 3 / 2064 | `4d62913` | test(V16): benchmark existing D3D11 raster path on scene using WARP and validate pixels | `undefined`, `undefined`, `undefined` |
| `feature/v17-307-lossless-pbr-shadow-261111` | behind | 0 / 1895 | `546ce26` | perf(V17): lossless persistent PBR mip cache and exact shadow upload reuse | — |
| `feature/v17-308-hybrid-lighting-261111` | behind | 0 / 1893 | `eb90087` | feat(V17): commande Qt d'éclairage hybride, tests WARP et documentation technique | — |
| `feature/v17-310-gi-energy-tone-261111` | behind | 0 / 1891 | `6ab1498` | test(V17): régression GIF/HDR A/B, conformité des pixels et captures réelles WARP | — |
| `feature/v17-311-fps-walk-stairs-261111` | behind | 0 / 1890 | `5f285c7` | feat(V17): marche à 1,70 m, escaliers, sols multi-étages et collisions BVH | — |
| `feature/v17-312-baked-gi-tables-261111` | behind | 0 / 1885 | `d97b514` | bench(V17 GI): simulation répétée à résolution GI complète 864 sondes x 25 heures sur 3 scènes | — |
| `feature/v17-316-color-energy-balance-261111` | behind | 0 / 1884 | `72aad9c` | fix(V17): conserver les couleurs et corriger l'énergie de lumière/les spéculaires béton | — |
| `feature/v17-317-single-palace-olympic-pool-monument-261111` | behind | 0 / 1880 | `0a34a13` | perf(V17.317): fleurs LOD mixtes et plantations visibles depuis la caméra du parvis | — |
| `feature/v17-323-facade-mosaic-hall-stair-261112` | behind | 0 / 1874 | `634f144` | test(V17.326): exporter neuf vues WARP réelles du palais/piscine/entrée/hall/monument | — |
| `feature/v17-344-water-light-material-hall-261112` | behind | 0 / 1822 | `5355e85` | Fix V17 visual QA filenames: accept raster resolution and depth suffix | — |
| `feature/v17-365-gpu-light-msaa-profiler-261112` | diverged | 2 / 1822 | `e71edf0` | ci(V17.365): 16-case MSAA x light-count GPU profiling with CSV metrics and genuine WARP screenshots | `undefined`, `undefined` |
| `feature/v17-365-paysage-monument-sobre-261112` | behind | 0 / 1809 | `fc5574f` | Document one-click scene-only adaptive workflow, local execution and manual scene promotion | — |
| `feature/v17-376-scene-reconstruction-261112` | behind | 0 / 1799 | `01f46fa` | Scene statue V3: slender anatomically proportioned figures, asymmetric posture, finer faces, smaller star | — |
| `feature/v17-378-central-mound-million-tris-261112` | behind | 0 / 1793 | `b4cfa6a` | Refine aerial result: replace scalloped soil pearls with clean 96-tangent elliptical curb, retain inner soil blending | — |
| `feature/v17-380-global-architectural-rebuild-261112` | behind | 0 / 1754 | `424f486` | ci(v17): make experimental Z-prepass A/B manual-only; remove automatic failing checks | — |
| `feature/v17-420-v5-vegetation-pots-paving-water-261112` | behind | 0 / 1748 | `aac1d83` | fix(v5): replace oversized foliage primitives with 332 real fine GLB grass plants; keep 320 flower groups | — |
| `feature/v17-421-v6-monument-marteau-faucille-261112` | behind | 0 / 1742 | `da23ceb` | fix(v17): preserve V6 quality assets; bound 136-material D3D11 atlas RAM | — |
| `feature/v17-428-engraving-clear-scene-261112` | behind | 0 / 1716 | `a40a91e` | docs(v17.428): archive checksum, successful real DX11 renders, changes and remaining hardware limitations | — |
| `feature/v17-429-exploration-x3-261113` | behind | 0 / 1713 | `3f299a8` | docs(v17.429): record exact Shift 3x speed, collision tests, unchanged scene and verified Windows ZIP | — |
| `feature/v17-430-nine-anomalies-261113` | diverged | 1 / 1707 | `0c17081` | docs(v17.430): 9 repairs, 10 DX11 proofs, full portable ZIP checksum and remaining navigation limits | `undefined` |
| `feature/v17-431-warp-12-fhd-261113` | behind | 0 / 1701 | `01b190e` | ci(v17.431): WARP smoke preflight for camera 07; always publish rendered FHD images even on QA failure | — |
| `feature/v17-432-warp-cpu-memory-loop-261113` | behind | 0 / 1694 | `6373e7e` | docs(perf): record measured 37 percent DX11 Z-prepass gain, fidelity hashes and 20-25ms next target | — |
| `feature/v17-433-zprepass-lighting-validation-261113` | behind | 0 / 1688 | `ba4a261` | docs(perf): incremental DX11 plan, guarded local-light experiment, and direct DXGI present roadmap | — |
| `feature/v17-434-camera-anomalies-about-261113` | behind | 0 / 1677 | `22d33f5` | ci(v17.434): wait for WIN32 GUI smoke process and use its actual exit code | — |
| `feature/v17-435-ukrainian-radio-open-audio-261113` | behind | 0 / 1663 | `b0dff76` | Implement automatic test-radio playback and stop/resume control in real V17 Qt console | — |
| `feature/v17-436-audio-speakers-consolidation-261113` | behind | 0 / 1646 | `ee9870d` | Gracefully assemble licensed Ukrainian speech and song when Wikimedia rate-limits third recording | — |
| `feature/v17-437-frame-pacing-benchmark-261113` | behind | 0 / 1637 | `a08d1a4` | CI build V17.437 and run default Z-prepass/AABB benchmark plus Qt pacing regressions | — |
| `feature/v17-438-pool-ladders-interactive-261113` | behind | 0 / 1631 | `97d9a58` | Show pool ladder E interaction in V17 walk controls | — |
| `feature/v17-439-design-mosaique-audit-261113` | behind | 0 / 1624 | `2027b46` | CI build validated V8 scene design with exact fresco/audio hashes, ladder tests and GPU render | — |
| `feature/v17-440-audit-complet-geometrie-rendu-261113` | behind | 0 / 1608 | `dba779f` | Fix exact CMake target moteur3d_v17_gpu_trajectory in V440 audit workflow | — |
| `feature/v17-441-package-propre-261113` | behind | 0 / 1600 | `58f1318` | Align visible scene title with V17.441 release while preserving exact V440 geometry and materials | — |
| `feature/v17-442-corrections-anomalies-261113` | behind | 0 / 1590 | `d5522c2` | ANO-014: add diagonal four-way paving joint regression to Windows CTest, trigger clean V17.442 validation | — |
| `feature/v17-443-menu-validation-anomalies-261113` | behind | 0 / 1583 | `c62044f` | Correct all V17.443 build number and PE FileVersion assertions in Windows release CI | — |
| `feature/v17-493-piscine-enseigne-bassein-261114` | behind | 0 / 1530 | `308c033` | Preserve neon emission without recompiling 493: bind existing red/cyan/gold/pool-light GPU emissive materials to imported rooftop GLB | — |
| `feature/v17-604-lumatrace-one-bounce-cache` | behind | 0 / 1258 | `64f5d0a` | docs(lumatrace): state cache format and light budget | — |
| `feature/v17-616-render-modules` | diverged | 11 / 1313 | `e39a0a5` | refactor(v17): remove obsolete renderer local | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/v17-616-render-modules-exact` | diverged | 13 / 1315 | `edcd416` | Fix GUI setup member wiring | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/v17-csp001-zreflect-r001` | behind | 0 / 1156 | `b794690` | perf(reflect): adopt measured CPU-only clipping default (V17.023) and document HD620 matrix validation | — |
| `feature/v17-diagnostic-dashboard-tab-20261123` | behind | 0 / 1272 | `634d243` | fix(ci): accept published scene revision format | — |
| `feature/v17-dx11-r001` | behind | 0 / 1145 | `f8eebe8` | V17.029: port L01 solar receiver-plane PCF onto V17.028; defer L02 | — |
| `feature/v17-global-g01-g03` | diverged | 4 / 1108 | `9aad3cc` | CI: compile G01-G03 B on Windows, Linux and macOS validation branch | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/v17-internet-radio-fallback-2026-11-23` | diverged | 7 / 1333 | `ecf6846` | perf: suspend spatial audio updates for web radio | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/v17-lightweight-scene-editor` | diverged | 8 / 466 | `fbe5e13` | Package editor files under WARP revision folder | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/v17-linux-vulkan` | diverged | 1 / 1155 | `1bdbd05` | Port V17.024 Vulkan raster to Linux x64, enable real SPIR-V and CI software-ICD smoke | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/v17-opengl-realtime-pavillon01-261110` | diverged | 25 / 2055 | `d6d81aa` | ci(V17 OpenGL): assert version 17 embedded icon and ship ICO in Windows artifact | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/v17-realtime-architecture-roadmap-261110` | behind | 0 / 1896 | `fd5dd5d` | ci(V17): execute total six-scene simulation and archive detailed WARP validation report after one Windows build | — |
| `feature/v17-scene-editor-launcher` | behind | 0 / 798 | `b199ff8` | fix(v17): include toolbar and narrow Qt array index | — |
| `feature/v17-scene-editor-live-preview-material-mesh` | diverged | 1 / 793 | `f675675` | Build an in-editor V17 scene preview with mesh and material editing | `undefined`, `undefined`, `undefined` |
| `feature/v17-v7-corrections-scene-261112` | behind | 0 / 1719 | `e679c86` | docs(v17.427): verified Windows build, corrected defects, comparison evidence and remaining HD620 limitations | — |
| `feature/v17-zmaterial-001` | behind | 0 / 1141 | `a93aca6` | Z Material: native selection and catalogue checks, reproduce benchmark, avoid extra GI math for dielectrics | — |
| `feature/v17.003-scene-startup-update` | diverged | 23 / 1333 | `97b86d2` | Use UTF-8 console for Ukrainian radio metadata | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/warp-017049-realtime` | behind | 0 / 47 | `62c2dee` | WARP V17.049: reduce native DX11/LT/Vulkan frame overhead | — |
| `feature/warp-017050-bench001` | diverged | 3 / 46 | `45cdfba` | BENCH001: support explicit legacy smoke fixture identity without weakening scene revision checks | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/warp-017050-lt1-lt25` | behind | 0 / 12 | `b03f0ac` | Keep Android emulator image suite manual by default | — |
| `feature/warp-architect-001` | diverged | 8 / 475 | `43cd190` | ARCH002: consigner indisponibilite archive officielle lors du test Range | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/z-escargot2-spiral-cluster-001` | behind | 0 / 518 | `a81c1e0` | ZE2 D3D11 avoid redundant atlas target binds and empty-pass state changes | — |
| `feature/z-escargot-009-diagnostic` | diverged | 9 / 676 | `d10de1c` | Relaunch diagnostic build after linker fix and track future diagnostic changes | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/z-escargot-010-mirrors` | behind | 0 / 651 | `3b85b0f` | Expose exact native shader failures directly in CI stderr, retain strict render validation | — |
| `feature/z-escargot-dx11` | behind | 0 / 926 | `377dca9` | ci(dx11): add dedicated Escargot build launcher | — |
| `feature/z-escargot-spirv-module` | behind | 0 / 822 | `730b7dd` | Cache Escargot pose input locks for exact replay | — |
| `feature/z-escargot-vulkan` | diverged | 17 / 926 | `cb27740` | vulkan: add Escargot projected layer pipelines | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/z-gpu-compare-001` | diverged | 9 / 149 | `2414a24` | Z-GPU-Compare 001: z-gpu-compare-001.yml | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/z-gpu-compare-002` | diverged | 20 / 149 | `f3d4b34` | ZGPU002: exercise compact archive in Windows CI | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/z-gpu-compare-003` | diverged | 29 / 149 | `63e4d0d` | Z-GPU Compare 003: z-gpu-compare-003.yml | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/z-gpu-compare-004` | diverged | 30 / 149 | `1c7374f` | ZGPU004 experimental owner early rejection and lane bounds; DX11/Vulkan CI | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/z-gpu-compare-005` | diverged | 31 / 149 | `b5ef688` | ZGPU005 experimental matched-configuration A/B timing comparator | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/z-gpu-compare-006` | diverged | 32 / 149 | `43674f2` | ZGPU006: resolution sweep and Windows/Linux build workflow | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/z-hlsl-bench-001` | diverged | 2 / 182 | `e4d304a` | Use three bounded geometry streams and sample all texture layers on iGPU | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/z-hlsl-bench-002` | diverged | 9 / 182 | `d5e1ba3` | Keep dot product recurrence bounded at full 256-iteration depth | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/z-hlsl-bench-003` | diverged | 16 / 182 | `46ba73a` | Z-HLSL 003: z-hlsl-bench-003.yml | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/z-light-001` | behind | 0 / 1065 | `68b4532` | Launch Z Light 001 fast Windows build with verified V17.637 scene publication gate | — |
| `feature/z-raster-genesis-002` | diverged | 1 / 241 | `aec5911` | GENESIS002B: restore standard ZE2 optical environment in experiment launchers | `undefined`, `undefined`, `undefined` |
| `feature/z-raster-genesis-003-004` | diverged | 6 / 241 | `e555a49` | GENESIS003/004: independent cache and SIMD tests, disable legacy strict aliasing and compare Windows/Linux | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/z-raster-profile-001` | behind | 0 / 242 | `1264237` | Z-RASTER-PROFILE-001: opt-in per-pass DX11 GPU timestamps and pipeline statistics | — |
| `feature/z-render-parity-001` | behind | 0 / 1016 | `f984e37` | Fix Z Render Parity build 51: preserve DX11 reference light telemetry and revalidate | — |
| `feature/z-shadow-001` | behind | 0 / 1056 | `a1bfb04` | Compile experimental Z Shadow 002 Windows fast validation with published scene V17.638 | — |
| `feature/z-shadow-003-light-002` | behind | 0 / 1039 | `9a4e2ee` | Retry Build 48 with corrected V17.639 migration and fail-fast scene dependency | — |
| `feature/z-shadow-004` | behind | 0 / 1033 | `0bdf63a` | Compile Z Shadow 004 Windows fast validation with pinned V17.639 scene | — |
| `feature/z-shadow-005` | behind | 0 / 1012 | `ceb5ca3` | Z Shadow 005 beta: fix shader assembly, run preflight and authorize Windows build | — |
| `feature/z-x86-001` | behind | 0 / 194 | `9cae090` | GENESIS008: assemble validated standalone A/B benchmark with reference, immutable scene and sweep | — |
| `feature/zbuffer-primitives` | diverged | 5 / 2853 | `8cbcfef` | OpenGCSE v0.4: fix declaration placement, add 4x spatial SSAA and frame timing | `undefined`, `undefined`, `undefined` |
| `feature/ze2-lossless-optimization-batch` | behind | 0 / 512 | `c039691` | Fix C2660: pass complete receiver lane mask to shared BVH traversal | — |
| `feature/ze2-radial-002` | diverged | 4 / 241 | `c8d6b62` | Trigger RADIAL002 CI on renderer changes and rebuild corrected backend | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/ze2-stability-001` | diverged | 1 / 241 | `0e06a29` | ZE2 STABILITY001: opt-in stable direct-light dense facet allocation and paired launchers | `undefined`, `undefined`, `undefined`, `undefined` |
| `feature/zgpu004-warp-full-benchmark` | diverged | 1 / 48 | `989f822` | Specify external selectable WARP full-engine diagnostic campaign | `undefined` |
| `fix/android-qa-reliability` | diverged | 2 / 1012 | `7fe1cff` | CI: run Android QA reliability branch | `undefined`, `undefined`, `undefined`, `undefined` |
| `fix/android-scene-offline` | behind | 0 / 1097 | `0ecfc74` | fix(android): separate native core configuration and offline verified scene staging | — |
| `fix/audit-render-fallback-telemetry` | diverged | 4 / 818 | `0e6368d` | Run pool stability check on fix branches | `undefined`, `undefined`, `undefined`, `undefined` |
| `fix/energetik-seat-vinyl-render-261104` | diverged | 7 / 2450 | `fff05f0` | Record seat support and missing-pan components accurately | `undefined`, `undefined`, `undefined`, `undefined` |
| `fix/native-sharpness-diagnostic-261106` | diverged | 21 / 2432 | `fc76211` | Bump engine revision to Moteur3D V15.0 Beta 1 | `undefined`, `undefined`, `undefined`, `undefined` |
| `fix/pripyat-georeference-1to1-261106` | diverged | 3 / 2399 | `fdeea6f` | docs(pripyat): audit georeferencing and metric correction plan | `undefined`, `undefined`, `undefined`, `undefined` |
| `fix/v16-pavillon01-gpu-indirect-noise-glass-water-261110` | behind | 0 / 2077 | `7cadd7e` | fix(test): align CPU GI reference PBR base 512px with GPU WARP before parity scoring | — |
| `fix/v16-pavillon01-persistent-render-time-261110` | behind | 0 / 2064 | `26f56d8` | ci(V16): build the persistent render-time Qt UI fix on Windows | — |
| `fix/v17-011-lumatrace-dxgi-760` | diverged | 1 / 1191 | `8c42c14` | V17.011: fractionner la radiance LumaTrace et diagnostiquer les échecs DXGI de la build 760 | `undefined`, `undefined`, `undefined`, `undefined` |
| `fix/v17-012-restore-lumatrace-probes` | behind | 0 / 1178 | `84cbcf4` | docs: archive V17.016 build 772 full-scene HD620 benchmark and conclusions [skip ci] | — |
| `fix/v17-316-walker-spawn-from-aerial-261111` | behind | 0 / 1885 | `d97b514` | bench(V17 GI): simulation répétée à résolution GI complète 864 sondes x 25 heures sur 3 scènes | — |
| `fix/v17-324-rebased-viewport-mural-light-261112` | behind | 0 / 1854 | `84fdefe` | ci(V17.324): capture corrected hall fresco view at 19h in Windows artifact | — |
| `fix/v17-324-viewport-artwork-lighting-261112` | diverged | 4 / 1877 | `7e05a4b` | test(V17.324): reject tiled UV mapping on both mural materials | `undefined`, `undefined`, `undefined`, `undefined` |
| `fix/v17-380-first-floor-gallery-guardrails-261112` | diverged | 1 / 1789 | `e880cfb` | fix(scene): continuous first-floor guardrails along open galleries, preserve staircase opening | `undefined` |
| `fix/v17-finite-ground-budget-20261207` | diverged | 1 / 796 | `19ec756` | Keep finite-ground fallback within DX11 mesh budget | `undefined` |
| `fix/v17-finite-ground-dx11-20261207` | diverged | 1 / 797 | `5737a9f` | Skip duplicate DX11 ground for finite scene sets | `undefined` |
| `fix/v17-scene-optional-desktop` | behind | 0 / 1107 | `7c22d0d` | fix(build): decouple V17 local build from reference scene; keep CI offline packages strict | — |
| `fix/v17-v5-planters-shrub-height-261117` | diverged | 3 / 1445 | `9a275f4` | Fix Python indentation in V5 planter generator | `undefined`, `undefined` |
| `fix/v17-v6-low-memory-atlas-261112` | diverged | 1 / 1748 | `d3bbf50` | fix(v17): bound DX11 material array memory for dense V6; preserve GLB/CPU texture fidelity | `undefined`, `undefined` |
| `fix/v17-water-transmission-parity-261125` | diverged | 38 / 1357 | `7a13b87` | docs: record provisional water transmission patch approval | `undefined`, `undefined`, `undefined`, `undefined` |
| `fix/v17-zmaterial-marker-001` | behind | 0 / 948 | `c565b4a` | test: align Z Material UI marker with enum backend selection | — |
| `fix/v17.003-radio-package-assets` | diverged | 1 / 1333 | `98f5cd1` | Restore radio assets in V17.003 package | `undefined` |
| `fix/vulkan-lifecycle-zprepass-v17-517` | behind | 0 / 1458 | `4acb613` | V17.517: preserve the validated Vulkan Z prepass default | — |
| `fix/warp-bench002-process-status` | diverged | 5 / 46 | `db842a2` | BENCH: capture warmup and first two frames plus all >=100ms stalls for Present diagnosis | `undefined`, `undefined`, `undefined`, `undefined` |
| `fix/warp-bench003-dxgi-genesis-shared` | diverged | 13 / 46 | `dbae1f8` | Documenter l’architecture de WARP V17.050 et le trajet des reflets ZE2 016 | `undefined`, `undefined`, `undefined`, `undefined` |
| `integration/cpu-pbr-lt2-20261212` | behind | 0 / 686 | `48b9dd5` | Document unified CPU renderer integration and exact module revision scope | — |
| `integration/moteur3d-unified-v15` | behind | 0 / 2347 | `31ac93e` | docs(audit): full V15 engine architecture, Qt Win32, D3D11 Compute, CI risks and action plan | — |
| `integration/v17-009-scene-controls-geometry` | behind | 0 / 1195 | `aebdc2d` | Exercise the packaged controls on the bundled civic scene | — |
| `integration/v17-379-scene-v4-z-prepass-bench-fast-261112` | behind | 0 / 1789 | `328e20b` | fix(distribution): embed real V17.379 Windows EXE version and matching package names in FAST workflow | — |
| `integration/v17-493-complete-vulkan-hd620-261115` | behind | 0 / 1453 | `e9b9641` | V17.520: add continuous standalone Vulkan direct animation test | — |
| `integration/v17-493-skydome-photo-261115` | diverged | 15 / 1506 | `895b6f8` | fix(ui): wire clouds toggle/day-night speed through both Vulkan and DX11 sky paths | `undefined`, `undefined`, `undefined`, `undefined` |
| `integration/v17-main-linux-vulkan` | behind | 0 / 1137 | `1314e1f` | Port current V17.031 master to native Linux Vulkan and add Linux CI | — |
| `integration/v17-memory004-master` | behind | 0 / 1072 | `e62ebf3` | Display LT2, MEMORY and GPU Analyzer revisions in About dialog [skip ci] | — |
| `integration/warp-five-opti-snail-vision-20261212` | behind | 0 / 682 | `b3db8ca` | Document numerical model checks and deduplicate diagnostic source triangles [skip ci] | — |
| `integration/warp-global-opti-006-015-20261212` | behind | 0 / 680 | `a8d6cb8` | Record source equivalence and independent numerical preflight [skip ci] | — |
| `integration/z-pacing-016-20261212` | behind | 0 / 679 | `7987697` | Z Pacing: bounded circular presentation history and chronological export [skip ci] | — |
| `master` | identical | 0 / 0 | `447da95` | Document WARP V17.050 backend screenshots | — |
| `official/v17-lumatrace` | diverged | 26 / 1357 | `842c182` | docs: propose structured V17 diagnostic journal | `undefined`, `undefined`, `undefined`, `undefined` |
| `perf/aabb-early-exit-261103` | behind | 0 / 2512 | `4591831` | perf: reject AABB misses per axis early | — |
| `perf/macos-vulkan-commands-002` | diverged | 3 / 1113 | `06948b7` | CI: run requested full macOS Vulkan command benchmark [full-vulkan-campaign] | `undefined`, `undefined`, `undefined`, `undefined` |
| `perf/simd-sibling-leaves-261103` | behind | 0 / 2509 | `52b47c6` | perf: vectorize triangle sibling leaves without wider BVH leaves | — |
| `perf/simd-triangle-leaves-261103` | behind | 0 / 2510 | `92b54e0` | fix: log SIMD leaf stats after scene setup | — |
| `perf/v16-pavillon01-adaptive-halfres-gi-261110` | behind | 0 / 2067 | `e838bb8` | docs(V16): record final Build 341 passing results and cached WARP measurements | — |
| `perf/v17-static-geometry-prepare-261125` | diverged | 61 / 1357 | `5658aea` | Pin CC0 tree pilot assets to verified snapshot | `undefined`, `undefined`, `undefined`, `undefined` |
| `preflight/v17-lumatrace2-no-build` | diverged | 14 / 1108 | `95e6ccc` | [skip ci] LT2 final overflow pass: numeric fallback, stack boundaries and regression models | `undefined`, `undefined`, `undefined`, `undefined` |
| `preflight/v17-lumatrace2-quad` | diverged | 28 / 1108 | `4725dc6` | ci(lt2): authorized LT2.004 Windows validation build | `undefined`, `undefined`, `undefined`, `undefined` |
| `preflight/v17-lumatrace2-shared-edges` | diverged | 26 / 1108 | `4f19e6d` | fix(lt2): use validated frame bounds in SM4 shader and expose WARP errors | `undefined`, `undefined`, `undefined`, `undefined` |
| `pripiat` | behind | 0 / 2431 | `4aea545` | CPU offline PBR HDR and denoising | — |
| `qbasic-cpc6128-v0.3.2-stable` | diverged | 21 / 2777 | `f3f2235` | docs(qbasic): document v0.3.2 fast scrolling and WinAPE 50-line regression test | `undefined`, `undefined`, `undefined`, `undefined` |
| `qbasic-cpc6128-v0.4.0-beta` | diverged | 28 / 2777 | `b0fcb2e` | ci(qbasic): make v0.4 build repeatable and add token/1500-line static regression checks | `undefined`, `undefined`, `undefined`, `undefined` |
| `qbasic-cpc6128-v0.4.1-tested` | diverged | 34 / 2777 | `282a7ae` | docs(qbasic): explain v0.4.1 WinAPE line counter fix and regression check | `undefined`, `undefined`, `undefined`, `undefined` |
| `qbasic-cpc6128` | diverged | 44 / 2777 | `91693fd` | docs(qedit): track B001 validated navigation, B002 save reset regression and B003 diagnostics | `undefined`, `undefined`, `undefined`, `undefined` |
| `qedit-raster-mode2-demo` | diverged | 38 / 2777 | `0a29177` | ci(qedit): build and package MODE 2 raster demo for WinAPE | `undefined`, `undefined`, `undefined`, `undefined` |
| `qedit-rom-raster-v0.4.2-experimental` | diverged | 48 / 2777 | `b6aecab` | docs(qedit): log CRTC0 reboot and temporary safe raster disable | `undefined`, `undefined`, `undefined`, `undefined` |
| `qedit-save-diagnostic-v0.4.2` | diverged | 51 / 2777 | `5ef7e5b` | fix(qedit): draw viewport cache row instead of absolute document index after jump | `undefined`, `undefined`, `undefined`, `undefined` |
| `qedit-v0.4.1-menu-safe-diagnostic` | diverged | 36 / 2777 | `6ee1974` | ci(qedit): compile safe menu-only ROM from tested baseline | `undefined`, `undefined`, `undefined`, `undefined` |
| `qedit-v0.4.2-b002-save-bridge` | diverged | 53 / 2777 | `e448dbc` | docs(qedit): track B001 validated navigation, B002 save reset regression and B003 diagnostics | `undefined`, `undefined`, `undefined`, `undefined` |
| `qedit-v0.4.2-b003-line-check` | diverged | 58 / 2777 | `8788517` | docs(qbasic): adopt Microsoft BASIC PDS 7.1/QBX language target and staged implementation | `undefined`, `undefined`, `undefined`, `undefined` |
| `qedit-v0.4.2-b004-qbx71-tokens` | diverged | 62 / 2777 | `9390ccd` | docs(qedit): document 128 token QBX B004 status and limits | `undefined`, `undefined`, `undefined`, `undefined` |
| `qedit-v0.4.2-b005-language-profile` | diverged | 74 / 2777 | `c0d779c` | docs(qbasic): document assembled B005 ROM, extended format and verified size | `undefined`, `undefined`, `undefined`, `undefined` |
| `qedit-v0.4.2-navigation-safe` | diverged | 48 / 2777 | `64ee2b1` | fix(qedit): correct row indexing after Ctrl+G and page navigation | `undefined`, `undefined`, `undefined`, `undefined` |
| `qedit-v0.4.2-versioned-rom` | diverged | 51 / 2777 | `22d42ed` | docs(qedit): track B001 validated navigation, B002 save reset regression and B003 diagnostics | `undefined`, `undefined`, `undefined`, `undefined` |
| `raster` | diverged | 48 / 2777 | `98f7360` | build(cpc-rasm): record successful RASM 3.2.4 assembly V0.1/V0.2 and binary sizes | `undefined`, `undefined`, `undefined`, `undefined` |
| `raycasting` | diverged | 10 / 2777 | `3f1adea` | docs(raycasting): pin immutable snapshot and QB64/Z80 source commit references in versioning | `undefined`, `undefined`, `undefined`, `undefined` |
| `reference/escargot-F-023630` | diverged | 36 / 1138 | `741771e` | Escargot F: logical address-independent packet parity and exact GPU shortlist preflight | `undefined`, `undefined`, `undefined`, `undefined` |
| `reference/escargot-bvh4-parity-015004` | diverged | 28 / 1138 | `dbc80d7` | Escargot: reuse corrected ray reciprocals and test adjacent thin interfaces | `undefined`, `undefined`, `undefined`, `undefined` |
| `reference/escargot-resident-E-022104` | diverged | 33 / 1138 | `2acab04` | Escargot resident: exact sqrt preflight and bounded transcript smoke tests | `undefined`, `undefined`, `undefined`, `undefined` |
| `reference/escargot-wavefront-020232` | diverged | 30 / 1138 | `cd1f5d2` | Escargot wavefront: transparent path tests, detailed timing and mismatch diagnostics | `undefined`, `undefined`, `undefined`, `undefined` |
| `release/genesis017-windows-complete` | behind | 0 / 48 | `a5c5bbf` | Windows package: deploy Qt only for Qt applications, retain native Khronos benchmark | — |
| `release/lt2-geometry-validated-004` | behind | 0 / 693 | `2be789b` | Package stable LT2 defaults and G2 rollback on official build | — |
| `release/v17-493-master-candidate-261114` | behind | 0 / 1527 | `d88ac2d` | Promote CSE WARP V17.493 + BASSEIN sign as beta master baseline; preserve V9 workflow and verify delivered scene | — |
| `render/v17-facade-pots-warp-261112` | diverged | 2 / 1754 | `01f9315` | assets(v17): download original CC0 GLB trees, flowers and grasses before scene-only integration | `undefined`, `undefined` |
| `repair/pripiat-build-0009` | behind | 0 / 2474 | `e264df0` | repair(pripiat): restore complete build 0009 source | — |
| `research/lt3-temporal-source-audit-001` | diverged | 4 / 511 | `416b79f` | Document shared LT2/LT3 temporal validation contract and standalone tests | `undefined`, `undefined`, `undefined`, `undefined` |
| `research/warp-x86-64-audit-001` | diverged | 1 / 194 | `2bf620e` | Audit WARP native x86-64 final binaries: baseline, inlining, LTCG, disassembly and export comparison | `undefined`, `undefined`, `undefined`, `undefined` |
| `research/z-foveation-001` | diverged | 1 / 1040 | `165033d` | Archive Z Foveation 001 research and 1000-pass model results only [skip ci] | `undefined`, `undefined` |
| `research/zmemory006-screen-working-set` | behind | 0 / 193 | `fb660ba` | Z MEMORY 006: cache-budgeted CPU working sets and dependency-ready execution prototype | — |
| `test/android-vulkan-arm64` | behind | 0 / 1098 | `7473888` | Retry Android build 10 simulation only on alternate runner with real KVM preflight | — |
| `test/macos-metal-vulkan` | behind | 0 / 1114 | `d511b1f` | Prepare macOS promotion to master: enable native macOS CI and retain optional A/B optimizations | — |

## Workflows : inventaire

Tous les workflows listés ci-dessous étaient activés lors de l'audit. Le nom de workflow et les étapes principales ont été lus dans le YAML; la ligne n'affirme pas que les actions sont récentes, qu'un run est réussi, ni que le runner mesure le matériel physique.

| Fichier | Fonction / étapes principales |
|---|---|
| `benchmark-v17-modular-windows.yml` | CSE WARP Windows modular compile and optional benchmark — Verify Vulkan loader before compilation; Fetch and verify the exact V17.644 scene; Configure and compile only application and benchmark; Run selected modular benchmark |
| `build-android-vulkan.yml` | Android APK build, optional emulator QA — Host shader tools and Android SDK; Install Qt 6.10.3 host tools and Android target from current repository; Verify scene archive and compile original Vulkan shaders; Set landscape in the matching Qt manifest |
| `build-dx11-r001.yml` | CSE WARP V17 — DX11 Z Escargot Windows x64 — Download exact published scene; Install Qt; Install Vulkan SDK for the Windows application; Configure diagnostic and application targets |
| `build-linux-vulkan.yml` | V17 Linux x64 Vulkan — Install Vulkan SDK tools and Linux Qt runtime dependencies; Resolve engine version and pinned V17.653 scene; Download and verify exact scene release; Configure actual Vulkan backend |
| `build-macos-vulkan.yml` | V17 macOS ARM64 Vulkan experimental — Host and tools; Install official Vulkan SDK; Resolve engine version and pinned benchmark scene V17.653; Download and verify exact scene release |
| `build-main-v17.yml` | CSE WARP V17 — Main Windows x64 — Z Render Parity 001 architecture and reference telemetry preflight; Z Shadow 004 packed atlas preflight; Z Shadow 005 coverage and compressed depth preflight; LumaTrace 2 offline model gates |
| `build-moteur3d-v1315-windows.yml` | Build Moteur 3D V13.16 Windows launcher — Checkout; Configure MSVC; Compile Windows launcher with embedded HTML; Upload executable |
| `build-moteur3d-v14-qt.yml` | Moteur3D V16 Pavillon01 Windows — Install Qt6; Validate Pavillon01 JSON resources; Configure MSVC; Build V16 |
| `build-moteur3d-v16.yml` | CSE WARP V16 — multi-scene lighting — Windows x64 — Checkout; Qt6; Configure; Compile |
| `build-moteur3d-v17.yml` | V17 Windows build and essential QA — Download latest V17 scene release; Qt6; Vulkan 1.3 SDK for the shipped native backend; Generate benchmark scenes from reusable Pripyat material library |
| `build-physics-verriere.yml` | WARP PhysicsCore — build verriere — Checkout WARP; Install Qt6; Configure CMake; Build PhysicsCore test |
| `compile-lumatrace-v17.yml` | Compile LumaTrace V17 — Windows x64 — Validate pure C++ functions before Windows build; Install Qt 6.8.3; Install Vulkan 1.3 SDK; Compile real raster HLSL permutations with FXC |
| `escargot-008c-pool-tour.yml` | V17.649 Z Escargot 008C lock stability — Download exact scene V17.649; Install Vulkan SDK for V17 configuration; Configure V17 Escargot profiler; Build current 008C profiler |
| `escargot-resident-006.yml` | CSE WARP — Object008B profiling — Download exact scene V17.634; Install Vulkan SDK for exploration application; Configure Object008 projection build; Compile exploration and integration smoke |
| `export-energetik-seat.yml` | Export Energetik three-seat row preview — Checkout; Set up Node.js; Export three-seat row scene; Package load instructions |
| `genesis007.yml` | GENESIS 007 3D coverage HLSL — GENESIS 007 3D coverage HLSL |
| `genesis008-benchmark-ready.yml` | GENESIS 008 - ready-to-run benchmark bundle — Fetch validated candidate V17.039; Fetch validated reference V17.038; Fetch immutable common scene; Fetch compiled coverage executable |
| `genesis008-engine.yml` | GENESIS 008 — WARP engine integration — Compile and run all LT2.5 standalone tests; GENESIS 002 10000 synthetic cases; Reproduce dynamic Z Depth research; Parse PowerShell campaign scripts before native build |
| `genesis008-full-warp.yml` | GENESIS 008 - full WARP V17.039 — Fetch immutable V17.650 reference for reproducible A/B; Configure and compile all production targets; Test profile policy and cross-process DXBC cache including corruption; Assemble scene-free engine package |
| `genesis008.yml` | GENESIS 008 3D coverage HLSL — GENESIS 008 3D coverage HLSL |
| `genesis009-full-warp.yml` | GENESIS 009 - full WARP V17.041 — Fetch immutable V17.650 reference for reproducible A/B; Configure and compile all production targets; Test profile policy and cross-process DXBC cache including corruption; Assemble scene-free engine package |
| `genesis010-full-warp.yml` | GENESIS 010 - LT2.5 Compute V17.042 — Fetch immutable V17.650 reference for reproducible A/B; Configure and compile all production targets; Test profile policy and cross-process DXBC cache including corruption; Assemble scene-free engine package |
| `genesis011-full-warp.yml` | GENESIS 011 - LT2.5 compact tile V17.043 — Compile standalone GPU parity checker; GPU depth and owner parity on 2386 deterministic cases; Fetch immutable V17.650 reference for reproducible A/B; Configure and compile all production targets |
| `genesis012-full-warp.yml` | GENESIS 012 - hardware-first V17.044 — Compile standalone GPU parity checker; GPU depth and owner parity on 2386 deterministic cases; Fetch immutable V17.650 reference for reproducible A/B; Configure and compile all production targets |
| `genesis013-full-warp.yml` | GENESIS 013 - HLSL cost profile V17.045 — Compile standalone GPU parity checker; GPU depth and owner parity on 2386 deterministic cases; Fetch immutable V17.650 reference for reproducible A/B; Configure and compile all production targets |
| `genesis014-full-warp.yml` | GENESIS 014 - locality adaptive V17.046 — Compile standalone GPU parity checker; GPU depth and owner parity on 2386 deterministic cases; Fetch immutable V17.650 reference for reproducible A/B; Configure and compile all production targets |
| `genesis015-full-warp.yml` | GENESIS 015 - setup replay V17.047 — Compile standalone GPU parity checker; GPU depth and owner parity on 2386 deterministic cases; Fetch immutable V17.650 reference for reproducible A/B; Configure and compile all production targets |
| `genesis016-full-warp.yml` | GENESIS 016 - setup replay V17.048 — Compile standalone GPU parity checker; GPU depth and owner parity on 2386 deterministic cases; Fetch immutable V17.650 reference for reproducible A/B; Configure and compile all production targets |
| `lt25-026-windows.yml` | LT2.5.026 — final residual consolidation — Compile and run all LT2.5 standalone tests; Reproduce dynamic Z Depth research; Parse PowerShell campaign scripts before native build; Check Windows PowerShell process exit codes |
| `lt25-028-windows.yml` | LT2.5.028 — full engine R027 shader specialization — Compile and run all LT2.5 standalone tests; Reproduce dynamic Z Depth research; Parse PowerShell campaign scripts before native build; Check Windows PowerShell process exit codes |
| `lt25-research.yml` | LT2.5 independent research validation — Validate actual prepared hierarchy implementation; Compile real shader variants and compare assembly |
| `lt25-windows.yml` | LT2.5.014 — lean depth benchmark package — Compile and run all LT2.5 standalone tests; Reproduce dynamic Z Depth research; Parse PowerShell campaign scripts before native build; Check Windows PowerShell process exit codes |
| `nru-012-warp.yml` | NRU 012 integrated WARP Windows — Recompile V17.650 and verify all learned data reuse; Fetch and verify immutable V17.650 scene; Configure complete application with Vulkan and bundled scene; Build integrated Windows V17 application |
| `nru-013-adaptive.yml` | NRU 013 Adaptive DX11 - Windows — Validate lossless learning and persistence; Verify explicit Python 3.12 and prebuilt image comparison dependency; Fetch and verify immutable V17.650 scene; Configure complete application with Vulkan and bundled scene |
| `nru-014-sphere-matrix.yml` | NRU 014 Spherical Matrix - independent prototype — Compile independent composer; Validate 72 poses and depth composition; Package portable prototype; Compile standalone Windows composer |
| `package-genesis017-windows.yml` | CSE WARP GENESIS017 - Windows complete offline package — Fetch and verify exact scene and all four offline profiles; Build Windows x64 complete integrated WARP release; Compile and validate Z GPU Analyzer 006; Assemble portable engine, tools, reference and all profile scenes |
| `package-v17-native-windows.yml` | CSE WARP V17 full Vulkan application — Fetch and verify V17.648 pool scene; Configure complete application with Vulkan and bundled scene; Build integrated Windows V17 application; Guard Vulkan Z-Escargot UI routing |
| `photo2scene-geometry.yml` | Photo2Scene WARP — geometry regression tests — Install numerical geometry solvers (no AI inference); Python unit geometry and multiview regression tests; Compute synthetic ground homography and camera FOV; Run Photo2Scene WARP on original Energetik pixel annotations |
| `publish-platform-audit-gallery.yml` | Publish platform audit render gallery (no build) — Verify original PNGs and prepare compact JPEG gallery; Commit only documented render previews |
| `publish-secondary-scenes.yml` | Publish secondary scenes from master — Validate manifests and package scenes independently; Publish versioned secondary-scene release without changing the latest release |
| `qa-android-vulkan.yml` | Android Vulkan emulator QA — Native WSI recovery policy regression; Probe actual KVM virtualization; Verify APK provenance; Install screenshot verification tools |
| `qa-linux-gui.yml` | QA packaged Linux GUI Ubuntu — Prepare Ubuntu desktop and Vulkan; Compile only the Qt QA driver; Run isolated GUI cases with bounded process timeouts |
| `qa-macos-vulkan-crash.yml` | macOS Build 2 Vulkan crash diagnostics — Host and tools; Install official Vulkan SDK; Extract and verify exact Build 2; Compare original shader profiles with isolated processes and LLDB |
| `retry-android-build10-simulation.yml` | Android build 10 - simulation only — Verify unchanged build 10 APK provenance; Probe and initialize KVM with diagnostic evidence; Install screenshot and comparison dependencies; Compare with original build 10 reference |
| `scene-palais-adaptive.yml` | CSE WARP — scene-only adaptive campaign (frozen V17.370) — Python and image metrics; Install Pillow (only image analysis); Download immutable Windows V17.370 package from successful run; Verify fixed motor and scene |
| `scene-palais-v4-million-tris.yml` | CSE WARP — V4 million triangles scene only — Set up Python 3.12; Image analysis dependencies; Generate current V3 scene + validate original assets; Geometric redesign V4 — double centered mound and ~1.1M triangles |
| `scene-reconstruction-v17.yml` | CSE WARP — reconstructed scene only / frozen V17.370 — Node runtime; Generate 3 actual scene profiles and validate geometry; Install Python Pillow for comparing true rendered images; Pillow |
| `spv-compute-c010.yml` | SPV Compute C011-C018 (manual) — Compile GLSL and shared PBR HLSL to SPIR-V; Optional software Vulkan correctness test (not a hardware performance benchmark) |
| `test-macos-metal-vulkan.yml` | macOS Metal Vulkan feasibility — Inspect host and test native Metal; Install official Vulkan SDK; Compile SPIR-V and Vulkan loader probe; Test KosmicKrisp and MoltenVK independently |
| `v17-380-ten-pass-preflight.yml` | V17.380 — Ten-pass architectural preflight (no Qt, no raster) — Generate lightweight civic scene; Validate all ten design modifications without raster renders |
| `v17-428-scene-final.yml` | CSE WARP V17.428 — scene-only engraving correction — Install scene geometry dependencies; Restore verified Windows V17.427 renderer; no C++ recompilation; Regenerate V17.428 scenes and both 512px engraving tile rows |
| `v17-429-exploration-x3.yml` | CSE WARP V17.429 — navigation Shift x3 only — Qt 6 for Windows MSVC 2022 x64; Restore verified V17.428 scene and working portable package unchanged; Configure and build ONLY V17 UI and walker regression; Execute actual collision/stair/Shift x3 deterministic regression |
| `v17-430-nine-anomalies.yml` | CSE WARP V17.430 — 9 anomalies scene repair / DX11 evidence — Install native mosaic and number texture tools; Restore verified V17.429 portable app with Shift x3; Apply exactly nine repairs (never touch V17.429 renderer or fresco); Independent checks — stairs, doors, glass, plot/ladder clearance, mosaic, lights |
| `v17-431-warp-12-fhd.yml` | CSE WARP V17.431 - 12 anomaly proof renders FHD 1920x1080 — Install Qt 6.8.3 Windows MSVC 2022 64-bit; Restore validated V17.430 nine-defect scene and portable DX11 build; Build native 1920x1080-only benchmark on Windows, preserving UI; Add exactly four new camera viewpoints (geometry and mosaics untouched) |
| `v17-432-hd620-single-trajectory.yml` | CSE WARP V17.432 - GPU HD620 trajectory 6 seconds, CPU GPU RAM — Restore validated V17.430 heavy scene; Build ONLY the dedicated hardware GPU profile executable; Assemble ready-to-run benchmark ONLY, full current scene; Windows DX11 four-frame technical smoke only, no full benchmark |
| `v17-433-zprepass-lighting-ci.yml` | CSE WARP V17.433 - GPU HD620 trajectory 6 seconds, CPU GPU RAM — Restore validated V17.430 heavy scene; Build ONLY the dedicated hardware GPU profile executable; Assemble ready-to-run benchmark ONLY, full current scene; Windows DX11 four-frame technical smoke only, no full benchmark |
| `v17-434-camera-anomalies-build.yml` | CSE WARP V17.434 - HUD camera, anomaly screenshot JSON and About — Restore intact V17.430 architectural scene and portable Qt runtime; Build actual V17.434 Windows Qt app, benchmark and camera unit tests; CTest exact pose JSON serialization, HUD and rejection of invalid camera; Update only executable, DLL and provenance |
| `v17-436-audio-speakers.yml` | CSE WARP V17.436 - consolidated audio, architecture, 433/434 regression — Validate speaker source and deterministic packaging; Restore validated architectural baseline V17.430; Add only 4 loudspeakers to final repaired architecture; Compile complete current V17.436 and benchmark tools |
| `v17-437-frame-pacing.yml` | CSE WARP V17.437 - frame pacing and default GPU benchmark — Restore validated V17.436 package including Ukrainian radio; Build Windows V17.437 app, default GPU benchmark and all smoke tests; Run 437 frame pacing statistics, 434 camera, 433 navigation regressions; Three default 433 GPU A/B test modes (real DX11 WARP software in CI) |
| `v17-438-pool-ladders.yml` | CSE WARP V17.438 - climb and descend pool ladders — Restore validated V17.437 with original audio and pool scene; Compile native GUI, frame pacing and four-ladder traversal; Validate up/down on all 4 ladders, wall limits and existing systems; Rebuild portable 438, preserve validated scene and Ukrainian radio |
| `v17-439-design.yml` | CSE WARP V17.439 - mosaïque, couleurs et accès — Restore V17.438 validated pool-ladder portable; Generate custom original mosaic and patch actual V8 resources; Compile 439 GUI and navigation regression targets; Render real revised V8 scene through D3D11 WARP |
| `v17-440-audit.yml` | CSE WARP V17.440 - complete architectural and motion regression audit — Restore genuine tested 439 portable scene, audio and complete PBR; Rebuild larger low-frequency tesserae and repair all verifiable scene anomalies; Build 440 Windows 64-bit UI plus all relevant CPU smoke tests; D3D11 WARP verify actual 440 V8 scene and GUI repeat frames |
| `v17-441-clean-release.yml` | CSE WARP V17.441 - clean release and development archive — Restore approved V17.440 scene, assets and Windows Qt runtime; Compile ALL deliverable executables in same build 17.441; Assemble dependency-closed user package and independent development archive; Validate clean standalone folder with real V8 scene on DirectX 11 WARP |
| `v17-442-corrections.yml` | CSE WARP V17.442 - architectural and walking fixes — Restore approved V17.440 scene, assets and Windows Qt runtime; Apply documented conservative scene corrections ANO-010,011,012; Compile ALL deliverable executables in same build 17.442; Assemble dependency-closed user package and independent development archive |
| `v17-443-anomaly-validation.yml` | CSE WARP V17.443 - anomaly navigation and user validation — Restore approved V17.440 scene, assets and Windows Qt runtime; Apply documented conservative scene corrections ANO-010,011,012; Compile ALL deliverable executables in same build 17.443; Assemble dependency-closed user package and independent development archive |
| `v17-444-gui-approved-scene.yml` | CSE WARP V17.444 - Complete GUI + approved V17.443 scene — Recover validated V17.443 scene and UI assets unchanged; Build new Windows GUI and DX11 engine 17.444; Assemble isolated V17.444 GUI package with approved scene; Prevent re-enabling free flight after anomaly recall (regression) |
| `v17-444-peripheral-multires.yml` | CSE WARP V17.444 - DX11 peripheral multires A/B — Generate identical scene for reference and multires; Compile native DirectX11 renderer and benchmark; Run repeatable baseline versus multires (software WARP only); Assemble optional Dell HD620 A/B benchmark |
| `v17-493-bassein-roof-sign.yml` | V17.493 - Remplacement enseigne toit piscine BASSEIN — Download EXACT original V17.493 package; Install dependencies for approved GLB source geometry; Rebuild approved 112-object roof GLB; Replace only the existing V17.493 rooftop sign |
| `v17-493-vulkan-complete.yml` | CSE WARP V17.006 — diagnostic scène historique V17.523 — Windows HD620 — Qt6; Vulkan 1.3 SDK for hardware backend and SPIR-V compiler; Assert Vulkan is optional at runtime on this GPU-less runner; Generate benchmark scenes from reusable Pripyat material library |
| `v17-ten-trees-pilot.yml` | CSE WARP — 10 actual CC0 tree meshes pilot — Qt6; Acquire verified CC0 Kenney source and convert real GLB triangles; Compile actual updated WARP mesh loader; Render ten-tree scene with actual DirectX11 WARP |
| `v17-v4-z-fast.yml` | V17.380 FAST — architectural reconstruction and Z prepass benchmark — Install Qt6; Generate and validate exact new V4 scene; Architectural scene consistency and lighting count; Configure and compile Windows |
| `v17-v5-closeups.yml` | CSE WARP V17.420 V5 — vues réelles rapprochées — Use already WARP-validated full scene V5 (no new compilation); Add exactly three temporary cameras (do not change geometry); Render three 1366x768 genuine Windows DirectX11 WARP close-ups |
| `v17-v5-dense-flowers-warp.yml` | CSE WARP V5 — validation des fleurs densifiées — Retrieve exact approved V5 with 320 original GLB flowers; Temporary camera positions for front and side flower clusters; Real DX11 WARP native benchmark renders, full scene, 1366x768 |
| `v17-v5-full-scene.yml` | CSE WARP V17 V5 — validation reelle scene complete (arbres/pots/fleurs/sol) — Install Python GLB, PBR and geometry validator libraries; Retrieve already validated V17.417 Windows binaries (DO NOT recompile); Retrieve original CC0 GLB trees, grasses and approved Poly Haven Empodium/Gazania; Recreate EXACT approved 8 base-92cm pots with original generator and source textures |
| `v17-v6-monument-warp.yml` | V17.420 / V6 scene - genuine Windows WARP validation — Install numerical and image dependencies for scene-only modeling; Restore the complete successful V17.420 V5 Windows executable and data; Build V6 geometries and textures from actual V5 (no engine recompile); Validate mesh references, inscription, 5m sculpture, old V5 kept |
| `v17-v7-corrections.yml` | CSE WARP V17.427 — native renderer, corrected scene and WARP — Install Qt6 for native Windows rendering; Install scene geometry dependencies; Restore verified V6 portable Windows package; Apply validated V17.421 memory-corrected Windows renderer |
| `validate-linux-vulkan-pool.yml` | Validate packaged Linux Vulkan pool — Install Vulkan software driver and probe build dependencies; Extract exact validated engine and scene; Build only a diagnostic caller, not the engine; Render actual pool through packaged Vulkan library |
| `validate-v17-native-modules.yml` | V17 Core stability — native modules — Windows Vulkan SDK; Linux Vulkan and runtime; macOS Vulkan SDK; Verify the exact pool scene |
| `warp-optimization-preflight.yml` | WARP GENESIS017 - complete optimization preflight — Fast GENESIS HLSL and parity gate before full build; Configure and build complete desktop engine, shaders and tests; CPU policies, HLSL group reflection and native raster smoke; Coverage depth and owner parity, all 26 GPU modes |
| `z-escargot-010.yml` | Z Escargot 010 atlas and Windows application — Fetch and verify immutable V17.650 scene; Configure complete application with Vulkan and bundled scene; Build integrated Windows V17 application; Validate Escargot mode and telemetry labels |
| `z-escargot-spirv-compile.yml` | Z-Escargot-SPIR-V Vulkan build — Install Vulkan SDK (Windows); Install Vulkan compiler (Linux); Install Vulkan SDK (macOS / MoltenVK); Configure shader target (Windows) |
| `z-gpu-analyzer.yml` | Z GPU Analyzer 005 - automatic GPU calibration — Model and sanitizers; Compile standalone analyzer (no WARP); Compile HLSL and exercise all workload types on D3D11 software adapter; Validate PowerShell syntax |
| `z-raster-genesis-002.yml` | GENESIS 002 — conservative geometry — Compile and run all LT2.5 standalone tests; GENESIS 002 10000 synthetic cases; Reproduce dynamic Z Depth research; Parse PowerShell campaign scripts before native build |
| `z-raster-profile-001.yml` | Z-RASTER-PROFILE-001 — complete Windows engine — Compile and run all LT2.5 standalone tests; Reproduce dynamic Z Depth research; Parse PowerShell campaign scripts before native build; Check Windows PowerShell process exit codes |
| `ze2-camera-check.yml` | ZE2 close camera comparison — Compare close view using a disposable camera preset |
| `ze2-dxbc-019.yml` | ZE2 DXBC 019 — compiler threshold — Generate original-shader variants and build standalone benchmark; Verify raw results and exact overflow recovery on WARP; Inspect compiled DXBC declarations and opcode counts |
| `ze2-independent-blender.yml` | ZE2 independent Blender reference — Install independent renderer; Extract exact authored scene; Render and trace independent geometric reference |
| `ze2-register-017.yml` | ZE2 Z Register 017 — stack experiment — Generate original-shader variants and build standalone benchmark; Verify raw results and exact overflow recovery on WARP |
| `ze2-slm-016.yml` | ZE2 SLM 016 — local memory experiment — Generate original-shader variants and build standalone benchmark; Validate every variant on WARP and retain exact results |
| `ze2-spiral-cluster.yml` | ZE2 Spiral Cluster - internal budget experiment — Compile strict C++17 planner; Internal A B C comparison; Sanitized regression; Build and rasterize actual optical proxy meshes |
| `ze2-stability-check.yml` | ZE2 stability at distance — Compare distant views using a disposable camera preset |
| `ze2-stackless-020.yml` | ZE2 Stackless 020 — traversal experiment — Generate original-shader variants and build standalone benchmark; Verify raw results and exact overflow recovery on WARP; Inspect compiled DXBC declarations and opcode counts |
| `zflow-021.yml` | Z-FLOW 021 — EU latency laboratory — Generate shaders and build micro and real trace benchmarks; Validate microkernels against CPU and real trace against reference |
| `zflow-022.yml` | Z-FLOW 022b — corrected roundtrip A-B — Build standalone quick benchmark; Validate exact results on WARP; Build optional native GPU analyzer |
| `zflow-023.yml` | Z-FLOW 023 — saturation and occupancy — Build native saturation benchmark; Validate exact trace and independent FP32 control on WARP; Build native GPU analyzer |
| `zflow-024.yml` | Z-FLOW 024 — saturation and CPU retirement — Build native saturation benchmark; Validate trace and four queue retirement modes on WARP; Build native GPU analyzer |
| `zflow-025.yml` | Z-FLOW 025 — exact division — Validate portable arithmetic model; Build exact division benchmark; Validate trace and division exactness on WARP |
| `zflow-r027.yml` | Z-FLOW R027 — raster parity gate — Reproduce 500-pass shadow metadata search; Compile real pixel shader and specialized atlas variant; run packed-atlas parity |
| `zmemory006.yml` | Z MEMORY 006 - dependency and working-set prototype — Z MEMORY 006 - dependency and working-set prototype |
| `zreflect-scene-629.yml` | Z-Reflect R001 — scene V17.629-42 — Download exact published scene; Install Qt; Install Vulkan SDK for the Windows application; Configure diagnostic and application targets |

## Lecture des résultats

- Les domaines dominants dans les diffs sont `v17/`, `experiments/`, `docs/`, `.github/` et `tools/`; on retrouve aussi `retro/cpc6128-qbasic/`, `qb64/` et des fichiers BASIC. Le dépôt contient donc des chantiers moteur, des travaux historiques et des outils qui ne sont pas tous livrables dans WARP.
- Le nom de branche est une convention, pas un statut. Avant toute réutilisation, lire les fichiers concernés et comparer la branche au commit de base pertinent; vérifier aussi son workflow, la scène ou le paquet d'entrée et les artefacts.
- La liste de workflows dans le prompt de continuité est volontairement non exhaustive. Ce tableau est l'inventaire du snapshot ci-dessus; le refaire quand le dépôt bouge.

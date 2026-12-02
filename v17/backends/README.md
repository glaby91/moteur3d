# Z Render external backend migration

Status: experimental, not wired into the production render path.

## Contract
- Named modules, never numeric dispatch across the ABI.
- C ABI with explicit version and structure sizes.
- Host owns output buffers; modules own opaque instances and scene handles.
- No exceptions, Qt objects or STL containers may cross the ABI.
- Calls and destruction must be serialized on the owning render thread.
- Scene payload format must be versioned before production migration.
- Direct GPU presentation, cancellation and full telemetry require additional ABI design; shared scene ownership is implemented in ABI 2.
- Keep existing renderer active until equivalent output is verified.

## Migration gates
1. Audit ABI, ownership, platform loader and failure handling.
2. Build an isolated test module; test missing symbols, incompatible versions, malformed frames and repeated unload.
3. Migrate CPU first, preserving GI modes.
4. Migrate DX11 Compute, DX11 Raster, Vulkan and LumaTrace independently.
5. Verify native presentation, scene switching, device loss, memory and output parity.
6. Package platform-specific libraries; no automatic compilation or master merge.

Do not claim performance gains until measured on representative hardware.

## Implemented stage: external preview libraries
Opt-in with `-DCSE_WARP_EXTERNAL_BACKENDS=ON`. Targets CPU, Vulkan and, on Windows, D3D11 Compute, D3D11 Raster and LumaTrace. Each library exposes the named C ABI and compiles only its corresponding V17 frontend render wrapper; all still link the shared historical core. Production UI remains unchanged. CPU GI uses the GI flag and explicit bounce count; CPU progressive updates, Escargot, native swapchain, cancellation and full telemetry are not represented in ABI 2. Scene payload is a versioned absolute UTF-8 scene.json path; modules can own or share a runtime and its shadow cache, with rendering serialized on the same thread. Avoid simultaneously preparing duplicate scene copies on low-RAM machines. Vulkan and hardware availability must still be verified. No portable binary or speed claim before native CI.

Tests: pure ABI policy (1,000 repeated edge-case rounds), fixture loader (100 lifecycle cycles), real scene preview probe with optional CTest using the exact scene.json. No automatic CI or master merge. Test command: `ctest -R '^v17_backend_' --output-on-failure` after building opt-in targets. For headless Linux set QT_QPA_PLATFORM=offscreen. Real GPU probes need the shader assets and a supported driver.

## Named dispatch migration
The canonical seven render modes map to five modules in `backend_catalog.h`. UI requests now carry a stable name; unknown names are rejected and a name overrides a mismatched legacy ID. Numeric rows stay compatible with old settings/telemetry. CPU GI modes share the CPU library. This does not yet move production rendering into the new modules. The legacy core target and physical paths remain unchanged to avoid breaking desktop and Android packaging.

## Packaging and parity gate
V17 targets now link the engine-neutral CMake alias `cse_warp::core`; the original binary name and old directory remain for existing installers and Android packages. Optional modules are real previews, not standalone engine implementations. Vulkan is built only when the original SPIR-V build target is available; shaders and the shared core are staged beside the probes. The exact-pixel parity harness starts the module and original reference in separate processes to avoid simultaneous large scene allocations. It uses the same fixed pose, 640×360 resolution, and day/night parameters. Set `CSE_BACKEND_TEST_SCENE` to the exact V17.639 manifest; CPU modes run by default when configured, GPU tests require `-DCSE_BACKEND_TEST_GPU=ON` and supported hardware. Any mismatching hash or failed process fails the test. These native tests are not yet executed.

## Local isolated policy verification
Exact Git blobs of the ABI, catalog and policy tests were verified locally. GCC C++17 with -Wall -Wextra -Werror -pedantic and ASan/UBSan: policy test 20,000 checks across 1,000 repeated rounds, catalog 28 roundtrip checks plus static assertions. C11 ABI header compilation also passed. The first sanitized catalog compile exposed a constexpr pointer comparison issue; it is corrected by resolving bounded catalog slots before accessing descriptors. These are isolated tests only, not a compilation of the engine, Qt loader or native GPU modules. Full native builds, lifecycle tests and real scene parity remain pending.

## Optimization pass — shadow identity and CPU GI copies
One process-wide saturating immutable shadow serial allocator is exported by the shared core and called only when a fully constructed map is published. Both the original V17 host and the preview modules use it. Mutable global maps still upload on each use; DX11 no longer retains unused fine/edge copies for them. Vulkan's in-flight resource mutation decision now includes shadow precision changes and checks sampled/transfer-destination support for R16. The preview adapter reuses its cancellation-token allocation. CPU GI skips unpublished intermediate image conversion/filtering and borrows the unfiltered pixel vector instead of copying it. No shader or scene changes. 13 source checks and 11192 independent JavaScript policy assertions passed. The model tests decisions, not compiled C++ or GPU timings. Native compilation and actual visual/performance measurements remain pending.

## Z Shadow 005 addressing pass
DX11/LumaTrace and Vulkan now use exact bit addressing for power-of-two packed shadow widths, retaining division/modulo for arbitrary widths. DX11 skips fine PCF if its contribution is zero. Mutable DX11 compact depth reuse also requires the same depth range. No filter tap positions, weights, quantization or texture layout changed. Independent JavaScript model: 1845009 exact address/weight checks, including all 262,144 global cells for seven widths and 10,001 blend cases. HLSL raw literals remain below 16,000 characters. These checks are not shader compilation or measured FPS; GPU parity remains mandatory.

## Resource lifetime and cancellation
The original render worker now releases only the departing GPU family on a family switch. DX11 and LumaTrace keep their shared context when switching between each other. Leaving DX11/LumaTrace releases that worker's context; returning to it may require a cold resource rebuild. Compute releases scene/output buffers but keeps its device and compiled kernels. No release path constructs an unused DX11 context. Stale generations are skipped before lighting or after shadow preparation, without claiming to cancel an already-running driver call. The native transition test is prepared (64,000 cases); 64 independent JavaScript transition cases executed. No measured memory or startup speedup yet.

## Explicit shared-scene ownership (ABI 2)
The opt-in modules now support sharing an explicitly prepared runtime, database, and immutable shadow map with another module on the same render thread. A host-owned opaque handle is reference-counted inside the shared core; preparing a new path still loads a fresh scene, so edits cannot silently reuse stale data. Module unload releases its own reference. The private core interface requires identical compiler/build and is not the public C ABI. CPU and optional GPU previews can attach to one handle; device resources remain backend-specific. ABI version is now 2 (all experimental modules must rebuild together). Real scene shared-lifetime probe is prepared; native execution is pending. Native presentation, complete telemetry, cancellation across ABI and standalone renderer binaries remain migration gates.

## Material preparation and shared module resource lifetime
LumaTrace's CPU primitive-table builder computes material transparency and representative linear albedo once per material instead of once per opaque triangle. Triangle mapping, traversal order and float formulas are unchanged. Shared-scene preview modules now activate a backend family in the common core; detaching an inactive module cannot release the active context. Last release of the active scene releases its GPU family. Production shadow lookup reports reuse and build timing from one mutex transaction instead of two. CPU GI now includes shadow construction in its wall-stage timing. Independent deterministic JavaScript model: 2719184 assertions, 718184 old vs 128922 new material evaluations across synthetic cases; not a measured runtime speedup. Native tests remain pending.

## Final isolated verification — 2026-12-02
The six source files copied from commit 82cc318b054dd5f5c3787124ffee847523a7e11c (ABI header, catalog, policy, policy test, lifecycle header, lifecycle test) were byte-identical to their Git blobs (all six SHA-1 matches). Both actual C++17 isolated tests ran with GCC -Wall -Wextra -Werror -pedantic and ASan/UBSan: 64,000 lifecycle cases (64 unique transitions repeated 1,000 times) and 20,000 ABI policy checks passed. C11 ABI 2 header test compiled and ran successfully. The production GPU dispatcher has been decomposed into dispatch, result collection, presentation description and failure reporting helpers, preserving named renderer selection and no automatic CPU fallback. These are isolated policy checks, not a native engine/Qt/GPU compile. The external modules are experimental; native presentation, full telemetry, cancellation through the public ABI, exact real-scene parity, memory and cold/warm startup benchmarks, and physical removal of historical paths still require validation/migration. Do not merge or claim measured speedups before those gates.

## Native renderer migration (opt-in)
`CSE_WARP_NATIVE_BACKENDS=ON` now builds the real V17 executable with dynamically loaded renderer wrappers. The private same-build native interface uses the original Request, camera, shadow, result, native window/swapchain, cancellation token and telemetry, not a copied public preview frame. A per-configure token rejects mismatched binaries, and validated module code stays resident for process lifetime. Missing/incompatible modules fail visibly without CPU fallback. On non-Windows platforms the original unsupported DirectX/LumaTrace stubs remain local; Vulkan modules require SPIR-V support. Native probes compare the identical original linked reference route to the new loader on the pinned pool scene. This is native wrapper externalization, not full removal of the shared low-level engine. Old build/package routes are unchanged unless enabled. Native compilation, real parity and direct window presentation still require testing.

## Native validation campaign
The real application's opt-in native loader now validates both build-tree and configuration identity. Libraries are staged separately from their build output. The engine's shared target configuration is owned by `engine/CoreTarget.cmake`; the V16 compatibility wrapper retains historical binary/project locations. The required V16 and V17 registry source lists were compared and are identical (36 entries). Module revisions are updated without changing the product version. A dedicated audit workflow compiles only the real application and module tests on Windows, Linux and macOS, downloads only the digest-pinned V17.639 scene, checks CPU/GPU day/night hashes, the shared-scene lifetime, and Windows native DX11/LumaTrace presentation. Logs include cold scene preparation and first/warm frame times. Windows software WARP and Linux lavapipe cannot establish HD620 performance. Android uses its own native frontend and is not included in this desktop module campaign. Physical relocation of legacy low-level files and full GPU implementation separation are still distinct later migration work; no master promotion is authorized by this audit.

## CI attempt 1 follow-up
Windows and macOS both failed compiling backend_native_dispatch.cpp at the Qt keyword macro `slots`. Renamed all three occurrences to moduleRegistry; scanned nine new C++ files for Qt keyword identifiers. Linux attempt 1 had not completed at the time of this patch. Android Build 16's actual emulator crash was diagnosed from artifact 15617744097 (destroyed surface mutex in QueuePresentKHR), not from the missing marker alone. Integrated the Android QA changes and added a lifecycle generation guard before presenting. Real native validation is restarted on the new commit. No master/scene change.

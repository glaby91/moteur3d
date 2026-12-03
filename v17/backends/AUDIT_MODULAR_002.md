# Audit modular 002 — candidate, NO BUILD / NO MERGE
Base d2e585f5308ba980c3b5e784b5eb4f59fa5e8eab; Windows benchmark run 46926305729 remains independent.
Visual baseline V17.037 / V17.639 accepted by user. No shader/scene changes.
## Confirmed from source
- Scene loading: value-copy of SceneDatabase into async outcome, another copy into GUI shared_ptr. Candidate owns one immutable shared database moved after runtime build; all references updated, obsolete load discarded.
- Loader: absent or incompatible native module repeatedly retried by every frame; latch structural failure under mutex until restart, keep transient load errors retryable. Valid module publication stays acquire/release.
- Cancellation: return explicit error and suppress stale result after dispatch; cannot undo already submitted native frame. GUI existing generation checks retained.
- GPU failure preserves available stats, CPU GI accumulates actual pass counters and checks pixels before filters.
- Earlier CMake parity "mismatch" with empty stdout: result file committed by QSaveFile, unique directory per invocation; distinct process/missing/malformed/actual mismatch. Exact hashes only compare same backend old/new, NOT DX11 vs Vulkan.
- Benchmark option checks and LT startup stage logging; failed screenshot increments errors. Native Escargot telemetry checked; actual driver and GPU support pending.
## Optimization work deferred pending actual measurements
- LT scene conversion, CPU preparation, BVH4, shader compile/create, surface atlas and uploads measured separately; existing bytecode cache is bounded 32 MiB and per thread. Preserve device resources across scene revisions only after device identity and memory analysis. No speculative reuse of mutable resources.
- Current single-entry shadow cache serialized under mutex; actual scene revision/hour invalidates. Do not retain multiple full shadow maps blindly; measure misses/memory first.
- Native direct display has no image readback. Preview copies can be optimized only after lifetime and Qt ownership tests; do not use unsafe external-buffer QImage.
- DX11 and LT share raster family; cross-family releases reduce RAM but add cold reinitialization. Investigate with measured switch latency and memory, not unconditional retention.
- No safe recovery from a driver stuck inside native present in same thread; watchdog reports only. Native GPU and audio tests required.
## Evidence
Independent policy simulation: 412 assertions executed in analysis runtime (module state, stale requests, result classification, DB ownership). Source reviewed for exact anchors; no native compilation, shader execution or hardware validation. No FPS/VRAM gain claimed. Candidate must be reconciled with current GitHub run and validated before next compile. 

Additional executed verification: the new CMake parity script ran locally against dummy subprocesses, all 72 combinations of matching/different/missing/malformed/short hashes or nonzero exit, both public and native-host argument modes. All expected classifications and exit statuses passed. No renderer build or execution involved. The original Windows benchmark passed compilation and entered the actual benchmark step while this candidate was prepared; no final benchmark outcome yet.

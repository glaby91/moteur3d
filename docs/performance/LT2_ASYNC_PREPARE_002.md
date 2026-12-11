# LT2 Async Prepare 002 — validation candidate

Based on the actual HD620 A/B data, scene V17.649, 1370x749, MSAA 8x:
exterior rank ~8-9 ms, cull ~9-10 ms, pool rank/cull <1 ms.
Native image readback zero. A 10-11 second shadow rebuild at the night
transition was the major single stall.

- Pure optical rank preparation on the existing CPU worker: immutable
  receiver/source/block catalogues, copied committed locks, exact camera,
  dimensions, owner identity and lock-history match. No GPU calls.
  A miss falls back synchronously; the render thread alone commits the
  reflection plan, selection, budget and lock history. Small plans
  (<256 tested source objects) do not schedule speculative optical rank.
- Precompute the exact padded frustum plane coefficients; replace
  per-source temporary sets by sorted retained prefixes/vectors while
  preserving the selection order and cost ceiling. Vector selection is
  shared by OFF and ON, so compare to 001 for its individual benefit.
- One low-priority, one-CPU-thread exact night/fixed shadow prefetch,
  bounded to one in-flight map and one alternate. Skip at RAM >=90%.
  Consume only an exact scene/hour/revision match; wait only if the
  requested map is already building. Material mutation drains the job.
  No stale shadows, no change to depth resolution or ray count.
- Native LT2 ON skips redundant transparent vertex upload when exact
  sorted indices are unchanged on the same geometry lifetime. Measure
  time inside Present separately from CPU work before Present.
- Benchmark schema 2 records warmup and the first frame of each phase
  instead of hiding day/night reconstruction in the FPS calculation.
  EU Active/Stall are not D3D11 timestamp counters; real Intel MDAPI
  data still requires Z GPU Analyzer on hardware.

Local actual C++17 test: 1000 reproducible random cases, 512000 exact
footprint comparisons, 1000 budget/ordering models, zero divergences.
GCC -O2 -Wall -Wextra -Werror -pedantic PASS. ASan+UBSan rerun PASS.
Local header and test hashes match Git blobs e21de7ef695db246fd5bcd05db4917db40a251fe
and ff942dbbcd4d5ade34d142d933249196b1085879 respectively.
Local synthetic plane-predicate sample: 21.29 vs 16.60 ms (not FPS).
The selection simulation is an isolated model, not a whole-engine
execution. CI additionally builds the real engine, runs the existing
mailbox/visibility checks, 1000-case simulation and real Pavilion
catalogue plan parity test. Windows build, hardware A/B, image parity
and EU analysis must be verified before any master promotion.

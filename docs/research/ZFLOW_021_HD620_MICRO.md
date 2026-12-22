# Z-FLOW 021 — native HD620 micro results (partial campaign)
Directly parsed user ZFLOW_021_MICRO.csv, MICRO.log and REFLECTION.csv. Intel 8086:5916, warp=0. 56 unique valid rows, seven repeats per kernel, all positive timings and validated=1. 32771 invocations, 32 steps, 4 MiB memory working set for non-ALU workloads. 212880416 logical items total (not machine instructions).
Mean GPU ms / median:
alu_serial 0.170856 / 0.170916
alu_interleave 0.133380 / 0.133416
chase_serial 8.314562 / 8.002718
chase_interleave 7.927147 / 7.836719
linear 0.388391 / 0.388332
random 1.517482 / 1.512077
texture 0.729842 / 0.722497
lighting 0.209702 / 0.209582
ALU interleaving reduces mean time 21.934%, wins 7/7 paired repeats; paired median ratio 0.782058. Pointer-chase interleaving reduces mean time 4.659%, wins 7/7; paired median ratio 0.979635 (typical improvement about 2%, larger variance than ALU). Random/linear time ratio 3.9071; dependent serial/linear 21.4077. These compare equal logical read counts but different access/address computation patterns and cache reuse, not isolated physical memory latency or bandwidth. Lighting has one iteration per step rather than four, not comparable throughput directly.
DXBC ALU serial/interleave static instructions 51/21, virtual temps 3/4, dynamic flow 5/2. Chase 47/26, temps 3/3, dynamic flow 5/2. Thus loop fusion and compiler optimization are confounded with independent-chain scheduling; cannot attribute all improvement to latency hiding or EU occupancy. Native ISA and EU counters absent. Integer output exact, lighting CPU tolerance .0005; log X3078 warnings for reused loop variable names, no correctness failure.
Pending: native TRACE.csv and TRACE.log, to assess spatial sorting and independent child fetch A/B on actual ZE2 shader. Include sort/pack overhead and note output reorder not yet timed. Isolated PROFILE analyzer captures needed for EU Active/Stall; benchmark GPU timings alone cannot establish counter changes. No engine FPS improvement demonstrated, no change to LT2.5.88 or production ZE2. No raw user files committed.

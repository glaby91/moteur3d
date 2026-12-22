# Z-FLOW 022 — native HD620 quick benchmark
Source: actual ZFLOW_022-20261216-225929481.zip, direct CSV parse. Intel 8086:5916, warp=0. 140 unique rows, no missing values, all validated=1 and positive GPU/wall times, 925092 timed rays. Exact output in original ray order. No EU capture in ZIP.
## Normal patterns 0–3, 28 paired samples per variant
variant | mean gpu ms | paired median gpu ratio | GPU wins | mean group CPU ms | mean restore CPU ms | paired median wall ratio
reference | .259808 | 1 | - | 0 | 0 | 1
tile | .210654 | .814245 | 28/28 | .369443 | .100996 | 1.011328
direction | .205580 | .788869 | 28/28 | .399975 | .093396 | .998050
cell | .217502 | .793808 | 27/28 | .468629 | .097057 | 1.016579
Direction saves .054228 ms GPU mean, costs .493371 ms CPU grouping+restore, ~9.10x the GPU saving. No net production gain established. Stress ref 5.11824ms; direction 5.00204ms, paired median ratio .980239, 7/7 wins. 
## Timing protocol issue
Wall times median 15.3852ms, quartiles 15.17025/15.626325ms, min4.2429/max18.3634. Even .2ms normal GPU workloads have ~15ms roundtrip. Shared Device::get polls GetData with Sleep(1) before copy/map; Windows timer granularity is a plausible confound, not confirmed by separate measurement. Do not rank wall ratios as sub-ms production gains. Move timestamp retrieval out of measured wall section; copy/map completion before timestamp collection; keep readback wall as diagnostic only. No evidence of EU stall reduction. Next: generation by tile/direction at producer, no per-dispatch sort or inverse permutation when consuming ordered IDs directly; validate actual production query identity and costs. LT2.5.88 and master unchanged. Raw ZIP not committed.

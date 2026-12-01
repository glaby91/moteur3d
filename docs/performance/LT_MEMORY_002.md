# LT MEMORY 002 — preview validation build

Base: d74ab5ec19b28f17322bb3237edf65e6c619bebb (LT MEMORY 001, Windows build 35).
Scope: exact two shader changes from LT2_MEMORY_002_preview.patch. Skip duplicate GI probe sample for LT (same SRV bound twice; baked GI unchanged); skip writes to empty atlas slices (both readers reject k<2; all active slices still fully rewritten).
Local CPU model: 100,000 finite float32 same-probe lerp vectors match; 1,000 randomized atlas activation transitions match all active slices. Not a real GPU or shader compiler test.
Existing Windows CI performs native diagnostics, shader smoke and WARP day/night. Actual hardware and Escargot visual/performance regression validation required. No claim of FPS gain, EU activity gain, reduced DRAM traffic or allocated atlas size.
The spatial light grid, common geometry/cache layout, Escargot buffer sharing and predictive rendering are NOT included. Synthetic 1,000 light-grid configurations are exploration only.
No main merge. Version 17.036 retained; separate MEMORY-002 package.

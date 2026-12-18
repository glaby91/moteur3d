# NRU 029 — ZORB, external masters and free camera

- Source scene: original `scene-z-orb-V17.650` release, 620 authored facets.
- NRU026: independent contextual HDR light shells (6 probes x 620), fixed camera Cycles reference.
- NRU027: six native orthographic intrinsic maps per physical facet (512 per face for the complete prototype bank); separate 16K-wide six-face tiled pilot for one facet, not the entire object.
- NRU028: 3,902,059 surface points derived from the intrinsic EXRs at a regular 1/16 sample ratio. Depth-tested disc composition; local HDR approximation. Camera tested across six views, but the specular appearance is not yet convincing.
- NRU029: 26 native 4096 x 4096 angular HDR captures of the original geode with contextual reflection rays. These are an additional outgoing radiance layer, not a replacement for the intrinsic masters. No triangles are loaded by the viewer.
- Playback selects one native pixel out of each 4x4 capture footprint (factor 16), streams the four nearest angular layers into a WebGL2 texture array, verifies the camera-axis depth per sample, and combines the radiance with the independent local HDR shells. Reflections between anchor directions are approximations, not exact ray tracing.
- The 4K native layers and the 512 intrinsic prototype bank remain distinct. The entire geode has not yet been acquired at 16K/64K. The currently acquired sky is the same as NRU026; source point/spot/area lights have not yet been imported.
- Run 50269703851: corrected native angular acquisition. Run 50269849055: composition and real reference comparison. Synthetic test is explicitly separate from production data.
- No deformation, source triangle mesh, or external scene rendered at playback. No performance guarantee on HD620; the internal CI browser is software WebGL. Use `START_WINDOWS.bat` with Python 3 installed.

## Master persistence

GitHub Actions artifacts expire. A separate draft-release archive workflow preserves the successful master artifacts without regenerating or publishing a production release. The archive is divided into individual ZIP assets, each with a checksum manifest. It preserves original master data, not just runtime derivatives.

## Verified subsequent versions (18 December 2026)

- NRU029 full bank: all 26 native 4K angular captures successful. Five anchor views compared with Cycles; RGB MAE around 3.5–3.9 (0–255). Viewer artifact: run 50269849055 / 17216338015.
- NRU030: 3,902,059 (nominal 1/16), 1,024,267 (1/64), 279,797 (1/256), 80,892 (1/1024) retained real points. At 1/64, three camera tests have silhouette IoU 98.54%, 99.58%, 98.65%. These are image checks, not FPS or HD620 validation. Viewer artifact: run 50270887237 / 17217630737.
- NRU031: one native 16,384 x 16,384 angular HDR master, 16 validated 4096-core tiles with halo. 4K derivative extracted by point selection 1/16. Original tiles and checksums preserved in unpublished archive. This is one directional radiance master; not the entire angular bank at 16K.
- NRU032: three genuinely held-out views. NRU029 baseline mean RGB MAE 17.5185; wider angular-confidence candidate 18.4067. Reject the candidate globally. Arbitrary-angle specular fidelity remains the outstanding problem.
- NRU033: exact intrinsic alpha bitmasks, derived from existing master EXR channels, to constrain growing surfel footprints, reversible switch. Run 50289937289.
- NRU034: separate local depth/radiance capture, radial-depth correction candidate and permanent archive. Runs 50290108358 and 50290256387.
- NRU035: physical texel-pitch target 2 mm. No screen-based grouping: 48 existing 512-face masters reusable, 54 planned 1024-face masters, 518 planned 2048-face masters. Representative 12-master native pilot first, not the entire high-resolution bank. Run 50290446643.

## Completed since the above checkpoint

NRU034: 620 local shells, 3720 HDR+depth probes, 25,115,495 finite-depth samples in the packed atlas; candidate MAE 17.4191 versus 17.5185 on 3 independent views (marginal improvement). Acquisition, validation and draft archive successful. [Viewer](https://github.com/glaby91/moteur3d/actions/runs/50290256387/artifacts/17226080065).

NRU035: 12 native higher-resolution physical masters and the physical plan validated and archived. No claim of full bank acquisition.

NRU036: [exact scene coverage](SCENE_COVERAGE_NRU036.md), using the original catalogue and geode plan, including all 6576 instance IDs and the 78 missing ZORB accessory placements. The direct compositeur covers 620 facettes only; 5956 authored instances remain missing.

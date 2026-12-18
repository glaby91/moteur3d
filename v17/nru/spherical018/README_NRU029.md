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

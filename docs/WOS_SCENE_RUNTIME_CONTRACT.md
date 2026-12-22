# WOS scene runtime

WARP now contains a small scene-bound WOS 0.2 event runtime. It loads only the manifest beside the selected scene, checks the exact scene revision and SHA-256 of every referenced file, then runs its 50 ms scheduler on a dedicated thread.

## Supported scene actions

The WOS runtime currently recognizes:

- `Input.key_pressed(O)` → `verriere.toggle`. The action is queued onto the UI event loop, then PhysicsCore receives the target toggle through its own worker thread.
- `Scene.tick()` → `scene.environment.tick` and `scene.audio.tick`. Time and audio updates are dispatched to the UI/audio bridge; the renderer never executes script rules.

The detachable **Moteur physique** panel now contains simulation controls, the scene-script activation/status control, solar hour, day/night and automatic exterior-light controls. If a scene has no valid WOS bundle, the current built-in day/night and audio paths remain available, and WOS controls report why the bundle did not load.

## Thread and motion ownership

- The WOS scheduler owns a dedicated script thread.
- PhysicsCore owns a separate simulation thread and reports slider travel and end-stop state.
- The UI forwards the WOS action to PhysicsCore without waiting for the render.
- The physics worker advances at 60 Hz. The current render path edits only the moving panel triangles and refits the affected CPU BVH nodes, but publishes geometry at 10 Hz on the render worker. Each publication calls `markGpuGeometryChanged()`, which increments the shared scene cache revision; DirectX 11 uses that revision to invalidate its immutable vertex/index buffers and rebuild scene resources. This is a source-confirmed full-scene rebuild on each published step, so the current path still explains the image pauses and is not the fluid fix.
- The required fix is a per-object transform update with instance-level bounds and incremental GPU data, plus a separate dynamic acceleration structure for LumaTrace and the reflection paths. Do not remove the conservative invalidation until those backends consume the dynamic-object state.

## Scene acoustics

The audio bridge derives the two geode centers from the scene's outer facet objects at scene load. Inside either geode, it smoothly lowers the radio gain and applies a low-pass filter. The audio mixer applies the smoothing on the audio path; the renderer does not wait for it. A semantic scene-object bounds check applies a smaller attenuation/filter inside parents named building, palace, hall or bâtiment. Existing speaker distance falloff continues to attenuate the plaza sound with distance.

## Scene package

## Package and validation status

The official V17.653 release now includes `V17.653-object-scene-v1.zip` alongside the unchanged native `V17-scene.zip`. The companion archive contains `benchmark-civic/object-scene-v1.json` and the WOS runtime bundle. The conversion parity report confirms 7,215 source IDs, 5,108 placements, 249 assets and a maximum sampled position error of 5.69e-14 m.

The engine development branch checks the release one second after the first render request. If the installed scene is older, or if V17.653 is installed without the object descriptor, it downloads the full companion package. Before install it verifies the ZIP digest, native scene revision, package manifest, object descriptor digest and revision, and script files. It extracts into the per-user scene folder and selects the updated scene on the next launch.

The object-scene integration reads the descriptor beside native `scene.json` and keeps the parsed model with the loaded scene. For the cupola, it resolves source panel IDs through `warp.legacy-source-map/1.0`, then validates the one fixed leaf, two prismatic leaves, axes, course limits, end-stop positions/actions, and runtime triangle ranges. A missing sidecar preserves legacy operation; an invalid sidecar disables the cupola motors with a visible status message.

Asset and instance properties survive parsing as compact JSON, semantic/material queries are available, and parent plus part transforms compose in the object model. The current renderer still consumes the legacy triangle scene; this integration does not yet switch geode or cupola drawing to object instances.

The movement path still edits flattened panel triangles and refits the affected BVH nodes on the render worker, publishing geometry at 10 Hz. `markGpuGeometryChanged()` invalidates the shared GPU cache, so DX11 rebuilds scene resources and the image can pause during motion. Per-instance transform rendering and selective dynamic acceleration updates remain to be implemented for smooth movement.

No WARP compilation was run; Windows runtime validation remains pending.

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

The official V17.653 release currently contains the native `V17-scene.zip`, `SCENE_VERSION.json` and diagnostic reports. It does not contain `object-scene-v1.json` or the scene-script bundle. The WOS bundle is staged on a separate scene feature branch; the engine's sibling-file lookup will not see it until a scene package includes it.

The object-scene integration on this engine feature branch reads `benchmark-civic/object-scene-v1.json` beside the native `scene.json`. It validates the descriptor revision and articulation extension, then checks the two declared cupola courses against the legacy panel bounds. A missing sidecar preserves legacy operation; a present but invalid or mismatched sidecar disables cupola motors with a visible status message.

The movement path still edits flattened panel triangles and refits the affected BVH nodes on the render worker, publishing geometry at 10 Hz. This keeps physics integration on its own thread but can still stall the image. Smooth movement requires object transforms and top-level instance bounds in the renderer; the current code does not provide that path yet.

No compilation, tests or GitHub Actions workflow was started for these changes. Runtime behavior and build compatibility still require a later Windows validation run.

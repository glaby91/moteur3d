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
- Triangle updates and BVH refits remain serialized with rendering on the persistent render worker. Geometry publication is capped at 10 Hz; physics integration remains at 60 Hz. This reduces repeated full-scene invalidation while the roof moves.

## Scene acoustics

The audio bridge derives the two geode centers from the scene's outer facet objects at scene load. Inside either geode, it smoothly lowers the radio gain and applies a low-pass filter. The audio mixer applies the smoothing on the audio path; the renderer does not wait for it. A semantic scene-object bounds check applies a smaller attenuation/filter inside parents named building, palace, hall or bâtiment. Existing speaker distance falloff continues to attenuate the plaza sound with distance.

## Scene package

The scene release branch contains `scene-scripts/manifest.json` and `scene-scripts/scene_runtime.wos` for V17.653. The staging helper copies the manifest and all SHA-256-verified files into `benchmark-civic/scripts/`, and archive validation checks their revision and hashes. V17.653 itself is unchanged; this bundle is prepared on the scene feature branch.

No compilation, tests or GitHub Actions workflow was started for these changes. Runtime behavior and build compatibility still require a later Windows validation run.

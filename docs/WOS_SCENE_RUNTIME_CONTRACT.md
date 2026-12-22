# WOS scene runtime: thread and scene-package contract

This is a preparation note. It does not claim that a WOS runtime or the geode environment APIs are implemented, and it does not request or run a build.

## Runtime ownership

- The WOS interpreter/scheduler owns a dedicated script thread.
- PhysicsCore owns a separate physics thread.
- WOS sends physics commands through a thread-safe command queue.
- PhysicsCore publishes motion, limit, blocked and state events through an event queue consumed by WOS.
- Rendering consumes published transforms and scene/environment state. It does not run WOS rules or own physical simulation.
- The detachable Physics panel may expose script activation and status, but it does not execute script logic on the UI thread.

The existing verrière event vocabulary remains the starting contract: TransformChanged, LimitReached, and Blocked. A script command must not synchronously rebuild scene acceleration structures on the input or render thread.

## Scene-bound script package

Scene behavior is authored in WOS files delivered with the scene archive. The engine runtime loads only the scripts referenced by the downloaded scene's script manifest. No engine-wide defaults may silently substitute for missing scene scripts.

The scene bundle under preparation declares these responsibilities:

- Verrière controls and physical stops.
- Time and day/night control.
- Exterior light activation.
- Audio zones for the plaza, building and each geode, including the muffled geode mix.
- Local sound assets and speaker layout needed for offline playback.

Runtime calls for audio zones, environment time, and light groups still need an explicit WOS contract before executable scripts are authored. Do not invent call names in scene scripts.

## Non-blocking behavior

Scene-script ticks must not wait for physics, audio decoding, BVH construction, or a render. Commands are queued; state changes return as events. The transition and status UI can therefore update while the scene continues rendering.

## Delivery gate

Before a scene release is published, the downloadable ZIP must contain the WOS manifest, all referenced .wos files, and all referenced local assets. A package validator must reject missing files and a manifest revision that differs from SCENE_VERSION.json.

This note makes no source-code/runtime claim. It records the interface and packaging work needed before a no-compile review can be considered complete.

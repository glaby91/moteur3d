# WARP object scene contract — draft v1

## Goal
A scene declares object instances and their transforms. Mesh triangles, submeshes, and facet layout belong to reusable object assets and stay internal to the asset definition. Physics and rendering may inspect that geometry, but scene scripts address stable object/part IDs and semantic properties.

## Data ownership
- **Asset**: reusable local-space object definition; contains one or more mesh parts and material slots.
- **Instance**: one placement of an asset; owns world/local transform, parent, optional material overrides, and instance-specific extensions.
- **Part**: an internal mesh/material slot within an asset. A part can expose semantics such as `reflector` or `glass`; it is not independently placed unless it is intentionally articulated.
- **Extension**: namespaced, versioned data owned by an asset, part, instance, or scene. Multiple extensions may coexist. Each extension declares dependencies in `requires`.

## Transform rules
Mesh vertices are authored in asset-local coordinates. Instance transforms map the asset frame to its parent; parent transforms compose to world space. A moving object changes its instance transform. A deforming object changes its own local geometry through a specialized extension. Moving one instance must not move another instance of the same asset.

## Materials and semantics
Assets declare material slots by stable IDs. Instances can override a slot without modifying the shared asset. Semantic queries target asset, part, or instance properties (for example `semantic=reflector`); mirror behavior itself is specified by a reflection extension and material properties.

## Extension rules
Extension IDs are reverse-domain-like namespaces (for example `warp.physics.slider`). Versions are explicit major.minor. An extension defines its own schema and dependencies. A reader must reject unsupported required extensions with a clear error; optional unknown extensions are preserved when rewriting a scene. Extension code runs in its owning subsystem/thread and exchanges state through a versioned scene command/state interface.

## Spatial acceleration
Static asset geometry gets a local-space acceleration structure built once and reusable by every instance. The scene acceleration structure stores instance bounds and references to asset acceleration structures. Transform-only movement updates the instance transform and its top-level bounds; it must not rebuild static world geometry. Deformation invalidates/refits only the affected asset/part acceleration data. Backends may use different acceleration implementations while consuming the same object-scene contract.

## V17.653 implementation status

The object-first sidecar has been generated from the V17.653 scene and passed the world-space geometry parity audit: 7,215 legacy instance IDs map to 5,108 object placements and 249 reusable assets; the two geodes share one 639-part asset, and the pool cupola is a 12-part assembly with one fixed and two prismatic glass leaves. The parity sample covered 1,499,915 vertices, with maximum positional error 5.69e-14 m.

The official V17.653 release now carries the companion asset `V17.653-object-scene-v1.zip`. It contains the unchanged native scene, `benchmark-civic/object-scene-v1.json`, and the revision-bound WOS scripts. The object conversion passed the parity audit: 7,215 legacy IDs map to 5,108 placements and 249 assets; maximum sampled positional error is 5.69e-14 m.

The development branch updater now downloads the companion package when a newer native scene is found, or when V17.653 is already installed without the object sidecar. It verifies the release ZIP digest, package manifest, object descriptor SHA-256, schema, revision, and script files before installing the package into the user data directory. The asynchronous release check is queued one second after the first scene render request; installation is selected on the next launch.

This still does **not** make the verrière animation smooth. The active renderer stores flattened triangles; the physics path changes panel triangles and refits affected BVH nodes, then `markGpuGeometryChanged()` invalidates the shared GPU cache. DX11 rebuilds scene resources on publication, so visible pauses remain. Per-instance transforms and selective dynamic acceleration updates are still required.

The development branch now retains the descriptor's full asset and instance properties, supports semantic/material lookup and affine parent/part transform composition, and validates the legacy source map. The cupola is found by semantic plus articulation extension; physics receives source panel IDs through the map and checks both end stops and the corresponding runtime triangle ranges. These checks do not change triangle ownership or renderer submission.

No WARP compilation or workflow was run for these changes. Runtime behavior and descriptor-to-render parity remain unverified.

## Migration from V17.653
V17.653's native sector archive still stores geode facets as separate scene instances. The generated object-scene sidecar groups them under one reusable geode asset with one root placement per geode, retaining material and facet boundaries as internal parts. The greenhouse/pool and other scene regions must be audited separately before grouping; visual overlap alone does not prove duplicate triangles. Existing sector files remain importable through an adapter until all runtime backends reach parity.

## Compatibility and rollout
1. Add schema validation and a read-only inspector.
2. Import current sector geometry/instance files into the new object/asset model without changing rendering.
3. Add object queries and transform composition.
4. Add transform-only instance updates to one backend, then share the interface with the others.
5. Migrate one test object (geode), then one moving panel.
6. Compare instance transforms, triangle counts, materials, bounds, and images against V17.653.
7. Only then make the new scene format the default. Do not remove the legacy reader until the new package passes scene parity.

## Example
See `object-scene-v1.example.json`.

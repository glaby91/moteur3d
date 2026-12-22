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

## Migration from V17.653
V17.653 currently stores geode facets as separate scene instances. Migration should group them under one geode asset and one root instance per geode, retaining material/facet boundaries as internal parts. Repeated geodes reference the same asset. The greenhouse/pool and other scene regions must be audited separately before grouping; visual overlap alone does not prove duplicate triangles. Existing sector files remain importable through an adapter until parity is established.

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

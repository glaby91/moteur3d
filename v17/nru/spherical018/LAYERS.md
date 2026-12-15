# NRU018 — layered spherical asset contract

One logical spherical map per unique asset, shared by every instance.
Position is the world-space center XYZ; radius is the enclosing radius,
orientation and uniform scale belong to the instance, not the map.

Each angular observation has the same circular footprint and local frame.
The initial implementation uses discrete orthographic views packed in a
single logical angular atlas, not a literal equirectangular surface texture.
It does not reproduce exact perspective close to an object.

## Layers

Required for base rendering:
- albedo: unlit RGB, with declared color space
- coverage: geometric silhouette alpha
- depth: signed relative camera-axis depth, normalized by asset radius

Optional, independently loadable:
- opacity/transmission: material properties, distinct from silhouette
- normal: asset-local unit normal
- bump: scalar height with declared units and scale
- roughness and metalness: scalar material properties
- emission: emitted radiance, linear RGB
- luminance: derived photometric quantity with declared units/reference
- radiance: directional linear RGB, with explicit lighting-state identifier;
  baked incident/exitant illumination is not invariant to moving an object

Layer descriptors must record sampling layout, units, encoding, resolution,
version and validity. All layers share angular coordinates and normalized
spatial coordinates. Mip levels can differ but coverage and depth must be
sampled coherently. Multiple depth layers may be needed for transparency,
concavity and disocclusion. No claim of exact reconstruction from a single
surface texture.

## Runtime
1. Place bounding spheres and reject outside viewport.
2. Reject a fully occluded projected footprint using conservative opaque Z.
3. Select angular observation in object-relative coordinates.
4. Extract only enabled channels.
5. Cache canonical or scaled observations by asset, revision, angle,
   projected size and enabled channels; placement and world depth are separate.
6. Compose with local depth and alpha. Ambience is uniform initially.

No triangles, ray traversal or per-object illumination calculation during
presentation. Offline acquisition can use mesh rendering.

Initial milestone uses albedo, coverage and depth only. Optional channels
are reserved, not yet acquired or rendered. Exact cache reuse applies to
identical sampled views and scaling, not merely identical world rotation.

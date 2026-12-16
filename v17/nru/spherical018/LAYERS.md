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

## NRU018 format contract — draft 0.2

An asset is immutable and identified by a content digest and revision. One
logical map per distinct appearance/geometry asset, not per instance or view.
An instance owns center XYZ (meters), orientation (unit quaternion), and
uniform scale (>0). Nonuniform scale is reserved until depth and view
reprojection are validated. Reference radius encloses all acquired geometry.
A photograph, calibrated multi-view capture, or external offline renderer may
supply observations; a source mesh is never required by runtime.

### Coordinates and layer descriptors
Right-handed local coordinates, +Y up, azimuth atan2(x,z), elevation asin(y).
View direction is from object center toward observer. Each observation declares
its camera basis, normalized image footprint, acquisition projection and
angular sample. Wrap azimuth at 2*pi. The poles need explicit basis conventions.
A circular window is a logical spherical neighborhood, not an ordinary circle
crop in equirectangular pixel coordinates. The discrete view atlas is the
initial implementation; interpolation and near-field correction remain open.
Depth is signed offset from center along the acquisition viewing axis pointing
away from the observer, divided by reference radius; smaller means nearer.
Runtime depth conversion must account for the selected view and camera frame.

Every layer descriptor carries semantic, scalar type, channel count, dimensions,
angular layout id, encoding, units, mip policy, validity mask if needed,
content digest, and format revision. Missing optional layers are explicitly absent.
Suggested encodings (not frozen until measured):

| Semantic | Channels | Candidate encoding | Meaning |
|---|---:|---|---|
| albedo | 3 | RGB8 sRGB | intrinsic unlit color |
| coverage | 1 | UNORM8 | geometric pixel coverage |
| depth | 1+ | float32 reference / 16-bit candidate | signed normalized depth |
| normal | 3 | signed normalized or octahedral 2-channel | local unit normal |
| tangent | 3+sign | signed normalized | material grain direction and handedness |
| bump | 1 | UNORM16 with scale | height in declared local units |
| bump_gradient | 2 | signed normalized | height derivatives in tangent frame |
| opacity | 1 | UNORM8 | material opacity, not silhouette |
| transmission | 1 or 3 | UNORM8/16 | transmitted fraction/color |
| roughness | 1 | UNORM8 | declared roughness convention |
| metalness | 1 | UNORM8 | metallic fraction |
| emission | 3 | float16 | linear emitted radiance |
| luminance | 1 | float16 | photometric luminance, cd/m2 if calibrated |
| radiance | 3+ | float16 | directional linear radiance with lighting-state metadata |

Normal, tangent and bump gradient constitute the material vector table. These
are NOT geometry vertices or transformation matrices. Tangent frame must be
consistent across views; grain direction is transformed by instance rotation.
Radiance requires direction and lighting reference, and cannot be assumed
invariant when lighting/environment changes. Luminance may be derived, avoiding
duplicate data. For Basic, coverage and opacity may be packed into effective
alpha for presentation, but retain distinct source channels when acquired.
Absent optional effects do not change Basic albedo. Multiple depth samples
may be required at transparent surfaces; do not claim first-hit depth suffices.

### Runtime acceptance
- Basic: albedo + coverage/effective alpha + depth; uniform ambient gain 1.
- No triangle traversal, ray tracing or mesh reconstruction in presentation.
- Sphere interval and conservative coverage/depth rejection before map access.
- Cache keyed by asset revision, view, projected dimensions and sampling mode;
  cache layer set included when optional effects become active.
- Direct reuse only for identical sampled transform; instance depth/placement
  remains independent. No rejection based on bounding sphere opacity alone.
- Verify 1000 deterministic differential cases with/without cache and early Z,
  including depth ties, transparency, overlapping bounds, clipping and angle seam.
- Benchmark on actual WARP scenes, report acquisition, memory, projection,
  cache hits, composition and image error separately. No FPS target is assumed met.
- Optional material and lighting layers remain disabled until Basic is validated.

### Open implementation decisions
Physical file container and codec, angular density, layer mip filtering,
near-field perspective approximation, camera roll handling, nonuniform scaling,
multilayer transparency, quality metrics and reference assets remain to validate.
The current runtime is a prototype with discrete orthographic views and yaw-only
instances; it is not a complete implementation of this contract.

## Architectural compositions — design decision
A large architectural wall, floor, ceiling or facade is a composition of bounded elementary blocks, not one indivisible spherical object. Decompose offline, before acquisition, using spatial extent, aspect ratio, material boundaries and openings. Preserve world positions, material UV continuity, silhouettes and depth; do not introduce visible internal faces or cracks at block boundaries. Repeated equivalent blocks share immutable angular maps; parent compositions carry grouping and conservative bounds only, not a renderable giant sprite. Keep distinctive compact objects intact. Block size is adaptive and must be validated against camera distance, memory, visual fidelity and placement cost. Near-plane intersections must not silently discard visible blocks; subdivision reduces but does not eliminate the need for near-field handling. Runtime still uses only patterns, XYZ, depth and 2D composition, never source triangles. Validate pool and exterior images before accepting speed comparisons. This section is a design decision, not an implemented subdivision algorithm.

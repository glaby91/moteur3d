# WARP object scene contract — V17.653 / v1

This note records the seven implementation points for the V17.653 object-scene descriptor. The descriptor is an additive layer alongside the existing scene files.

## 1. Scene objects, reusable assets, and parts

A scene instance identifies a placed object. It references one reusable asset, whose parts reference meshes and material slots. The model preserves these levels separately; a part remains addressable without flattening the object into its triangles.

## 2. Local and world transforms

Instance transforms are local to their parent. The object model now composes parent and child transforms as affine matrices. Part transforms are composed after the instance world transform. Matrix composition preserves the result of nested non-uniform scale and rotation.

## 3. Materials and instance overrides

Asset material slots remain associated with their material resources. Instance overrides are stored by slot and validated against the asset. This allows instances to reuse geometry while selecting different material resources.

## 4. Properties and extensions

Asset and instance `properties` are retained as compact JSON as well as exposing the semantic string list. Application-specific fields such as `legacySourceIds`, `legacyParent`, and `localOrigin` therefore survive parsing.

Extensions keep their namespace, version, dependencies, and opaque data. The core scene loader does not reinterpret or rewrite extension payloads.

## 5. Legacy source-to-object mapping

The `warp.legacy-source-map/1.0` extension is parsed through a dedicated resolver. It checks the declared source count and verifies every target instance and part before returning source bindings. The mapping is read-only and does not change legacy geometry.

## 6. Verrière articulation and physics lookup

The cupola is found by its `pool-cupola` semantic and `warp.articulation/1.0` extension. The runtime derives its fixed and sliding source IDs from the legacy map rather than assuming old triangle-object names.

The loader validates one fixed leaf, two prismatic leaves, axes, travel limits, end-stop positions/actions, and unique source IDs. After the legacy runtime is built, it also verifies that each descriptor source ID resolves to exactly one usable triangle range. Invalid or incomplete descriptor data disables this binding with an error; the legacy no-descriptor fallback remains available.

The existing dedicated physics worker and its end-stop motor behavior remain in place. This change feeds it descriptor-derived panel IDs and travel values.

## 7. Staged renderer integration

The validated descriptor is retained with the loaded scene so later object-driven rendering and editing can use it. The current renderer still builds and draws the legacy triangle scene. No claim is made here that all 5,108 descriptor instances are already submitted as object draws.

The next migration boundary is to compare each descriptor part's mesh/material/transform result with its legacy source range, then switch individual verified objects to object-driven rendering. The legacy scene stays authoritative until parity is established; this avoids silently dropping or duplicating triangles.

## Validation boundary

The edits in this branch were reviewed statically. No compilation or workflow was started, per the current instruction. Runtime behavior and descriptor-to-render parity therefore remain unverified.

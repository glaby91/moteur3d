# CSE WARP 18

WARP 18 starts from the version-neutral scene and object runtime in
`engine/scene`. The V18 target does not include V16/V17 runtime headers,
scene builders, UI types, or backend dispatch code.

`Scene` owns object instances, reusable assets and their parts.
`Runtime` creates stable draw items from instance placements. Each draw item
refers to a shared mesh resource and a resolved material resource, while its
world matrix comes from the instance hierarchy and part transform.

Script and physics threads enqueue local-transform commands. The render thread
applies a batch at a frame boundary, recomputes only affected subtrees and
updates the transforms of those instances' draw items. Mesh resources and
unaffected placements stay untouched.

The current V18 target is the scene contract/runtime library. Existing V16/V17
backends have not yet been ported to consume these draw items, so this target
does not claim to render a complete scene by itself. Backend integration must
consume `DrawItem` placements directly and keep the V16/V17 import path outside
the V18 runtime.

# NPM native compute prototype
Immutable Basic page arena, 32-bit byte offsets, 8x8 tile descriptor lists.
Only selected pattern addresses are submitted per frame. No source geometry.
The HLSL kernel implements nearest observation sampling, opaque Z and sorted transparency.
Near-field face homographies and depth reprojection are not yet represented by this kernel.
DX11 driver placement is not guaranteed zero-copy even on UMA.
The initial smoke harness uses WARP software D3D11 on CI and hardware on demand.

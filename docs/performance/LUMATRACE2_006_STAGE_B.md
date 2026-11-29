# LT2.006 — Stage B (experimental, not compiled)
- LT2 supports up to 256 ordered local light references, matching the DX11 raster bound; LT1 retains 64. Above 256 a debug warning is emitted; this is not unlimited lighting.
- Conservative sphere/AABB group mask, computed on CPU from the same actual lights as the compute shader. Eight 32-bit words per 256-triangle group. At most 512 KiB GPU index. HLSL visits set bits only, in original order.
- Mask cached until light positions/radii or on/off state change; color/intensity updates retain the index, but radiance still invalidates as before. Buffer allocation failure falls back to all selected lights and conservative zero-group mask.
- Shared CPU/HLSL constants 11376 bytes; t9 reserved for the index, t8 stays work buffer; no raster SRV changes. LT2 automatically prepares bounds to use this index.
- Stage A plus B do not implement per-light visibility cache or analytic/tangent interior reconstruction. Shadow-aware local refinement remains pending. No native build or measured gain yet.

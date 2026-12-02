# Z Render external backend migration

Status: experimental, not wired into the production render path.

## Contract
- Named modules, never numeric dispatch across the ABI.
- C ABI with explicit version and structure sizes.
- Host owns output buffers; modules own opaque instances and scene handles.
- No exceptions, Qt objects or STL containers may cross the ABI.
- Calls and destruction must be serialized on the owning render thread.
- Scene payload format must be versioned before production migration.
- Direct GPU presentation, cancellation, telemetry and shared resource ownership require additional ABI design.
- Keep existing renderer active until equivalent output is verified.

## Migration gates
1. Audit ABI, ownership, platform loader and failure handling.
2. Build an isolated test module; test missing symbols, incompatible versions, malformed frames and repeated unload.
3. Migrate CPU first, preserving GI modes.
4. Migrate DX11 Compute, DX11 Raster, Vulkan and LumaTrace independently.
5. Verify native presentation, scene switching, device loss, memory and output parity.
6. Package platform-specific libraries; no automatic compilation or master merge.

Do not claim performance gains until measured on representative hardware.

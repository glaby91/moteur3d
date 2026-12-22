# Voodoo2 — direct control, drivers and SLI reference pack

Status: documentation inventory and implementation notes; no driver or LT renderer implemented.
Branch: `experiment/v17-lumatrace-voodoo2-sli`
Base: `master`

## 1. Primary hardware specification

**3Dfx, Voodoo2 Graphics, revision 1.16 (1 December 1999)** — primary hardware reference:
- PDF mirror: https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf
- Alternate mirror: https://dosdays.co.uk/media/3dfx/voodoo2.pdf
- Archive index with original filename: https://bitsavers.trailing-edge.com/components/3dfx/

This is the key source for direct control. It covers the hardware architecture, PCI configuration and memory map, FBI/PixelFX and TMU/TexelFX registers, initialization, raster pipeline, linear framebuffer and texture access, command FIFO transport, and register packet formats. It is marked proprietary in the original document but is publicly mirrored; check redistribution terms before bundling a copy.

Relevant topics in the spec:
- PCI device and BAR setup; memory-mapped register, framebuffer, texture, and CMDFIFO address regions.
- 32-bit MMIO register access requirements and register/wrap/chip addressing.
- CMDFIFO command transport, packet types, and control registers.
- FBI (Chuck) and TMU (Bruce) configuration, triangle setup, texture mapping, depth, blending, and display timing.
- SLI synchronization signals and master/slave control. The spec documents SLI-related configuration bits and sync-in/sync-out behavior; this is the direct source for any register-level work.

**Direct-control caution:** MMIO and CMDFIFO access require correct PCI resource mapping, register ordering, FIFO management, synchronization, and board-specific initialization. Do not write registers from the LT rendering loop until initialization and ownership are handled by a driver/runtime. Use Glide as the practical first control layer.

## 2. Glide programming API and source

- Glide 2.4 Reference Manual (PDF): https://www.bitsavers.org/components/3dfx/Glide_Reference_Manual_2.4_199707.pdf
- Glide 2 programming reference mirror: https://www.gamers.org/dEngine/xf3D/glide/glideref.htm
- Glide programming guide mirror: https://www.gamers.org/dEngine/xf3D/glide/glidepgm.htm
- Historical Glide source package indexed by Debian Sources: https://sources.debian.org/src/glide/2002.04.10ds1-12/
- Voodoo2 Glide 2.x sources: https://sources.debian.org/src/glide/2002.04.10ds1-12/glide2x/cvg/
- Voodoo2 initialization / board detection source: https://sources.debian.org/src/glide/2002.04.10ds1-12/glide2x/cvg/glide/src/disst.c
- Glide internal FIFO structures/source: https://sources.debian.org/src/glide/2002.04.10ds1-12/glide2x/cvg/glide/src/fxglide.h
- Mesa Glide driver docs/source: https://chromium.googlesource.com/chromium/deps/mesa/+/3a0db227ffe90888ad760c61a63226988c974e00/docs/README.3DFX

Glide is the useful initial LT wrapper target. Its board enumeration/query and selection API treats an SLI pair as one logical Voodoo subsystem. The Glide programming guide describes opening once per subsystem; SLI is represented as one subsystem, so normal rendering commands are issued to the logical pair, not manually split into alternating scanlines by LT.

## 3. SLI behavior and constraints

Voodoo2 SLI means **Scan-Line Interleave**. Two boards cooperate on alternating scanlines and present a combined output through the master board. It is unlike modern AFR frame scheduling and unlike a general independent-GPU compute system. A host/API sends a normal stream to the SLI subsystem; hardware and Glide coordinate the board roles and line distribution.

Primary/technical references:
- Voodoo2 hardware spec above, SLI synchronization and initialization-register sections.
- Glide Reference Manual, board query/select/open sections: https://www.bitsavers.org/components/3dfx/Glide_Reference_Manual_2.4_199707.pdf
- Glide guide statement that an SLI subsystem is treated as one subsystem: https://www.gamers.org/dEngine/xf3D/glide/glidepgm.htm
- Xorg Glide driver manual: https://manpages.debian.org/trixie/xserver-xorg-video-glide/glide.4.en.html

The two boards must be connected and configured as a compatible SLI pair; detect SLI through the driver/Glide hardware configuration rather than assuming it from two PCI devices. Connect display output through the master board. The available sources describe board-level SLI detection and master/slave synchronization; exact compatibility of mixed board revisions, memory sizes, and vendor variants must be confirmed from the specific board and driver documentation before promising support.

Do not claim linear 2x performance. Scanline distribution can nearly double fill capacity in favorable pixel-bound cases, but host CPU, PCI transfer, geometry setup, texture load, memory, synchronization, and the game/API can bottleneck. Published peak fill rate is not an LT benchmark.

## 4. Operating-system driver/runtime references

### Linux / BSD history

- Linux/BSD tdfx memory-access driver manual: https://manpages.ubuntu.com/manpages/trusty/man4/tdfx_linux.4freebsd.html
  - Documents a device interface for Glide or direct device access.
  - Explicitly says that version does **not** handle Voodoo II SLI and can only use each board separately. This is a limitation of that driver implementation, not proof that Voodoo2 hardware SLI is unsupported.
- Xorg Glide driver manual: https://manpages.debian.org/trixie/xserver-xorg-video-glide/glide.4.en.html
  - Says SLI-configured boards are treated as one board by the driver.
- Loki Linux setup guide: https://www.lokigames.com/support/gldrivers/howto-3d-3dfx.html
  - Lists historical Voodoo2 Glide V2.53 and Device3Dfx package setup.
- Cambridge Glide/Linux notes: https://www.cl.cam.ac.uk/research/origami/hw/glide.html
  - Explains Glide, Linux device access and Mesa-on-Glide setup.

These are historical operating-system paths. They are evidence for the architecture and APIs, not a guarantee of modern Linux kernel compatibility. A minimal Ubuntu image would likely need a maintained compatibility layer, a legacy kernel/device interface, or an emulator.

### Windows

- 3dfx Voodoo2 reference-driver archive (driver/manual listings): https://3dfxarchive.com/voodoo2.htm
- 3dfx Windows NT reference driver page (Glide 2.54 / 3.01): https://www.3dfxgamers.com/view.asp?IOID=39
- Windows 2000 beta release notes: https://3dfxarchive.com/info/relnotes-voodoo2-win2k-10000b.htm
  - Notes that the Windows 2000 passthrough limitation prevents Voodoo2 SLI for that beta driver. Treat this as a driver/OS limitation, not a hardware limitation.

For a real board, use a historically supported OS and matching Glide/runtime first. Do not assume modern Windows or Linux can drive the board directly.

## 5. Emulator references

- MAME Voodoo2 device implementation: https://sources.debian.org/src/mame/0.289+dfsg1-1/src/devices/video/voodoo_2.cpp
- MAME Voodoo2 header: https://sources.debian.org/src/mame/0.289+dfsg1-1/src/devices/video/voodoo_2.h
- Bochs Voodoo device implementation overview: https://fossies.org/dox/bochs-3.1/voodoo__func_8h_source.html

Emulators are useful for validating command/register interpretation and functional raster output. Their timing and SLI behavior must be checked independently and must not be used as real-board performance results.

## 6. LT wrapper experiment plan

1. Inventory Glide 2.x calls and Voodoo2-specific board query/SLI flags from the reference manual and source.
2. Build a capability probe that reports board count, detected logical subsystem count, SLI status, FBI/TMU configuration and memory, API/runtime version, and supported formats.
3. Start with one board and a tiny Glide triangle/depth/texture/blend test. Then run the same probe with a detected SLI pair.
4. Keep host-side scene preparation and all unsupported Z-Escargot ray traversal on CPU.
5. Map only supported LT output/composition stages to Glide raster calls. Record each as native, multipass, CPU-only, or unsupported.
6. Compare single-board vs SLI on identical hardware/API settings; report image parity and measured timings separately.
7. Do not use Vulkan for Voodoo2: no Vulkan driver/backend exists for this card. The LT wrapper would be a separate legacy Glide/control backend.

## 7. Source quality notes

Best sources for hardware behavior: original Voodoo2 revision 1.16 specification and original Glide manuals/source.
Best sources for actual API behavior: Glide implementation and Xorg/Linux driver manuals.
Driver compatibility warnings: operating-system release notes and the tdfx manual, which reveal OS-specific limitations.
Forum/user setup notes are useful only as secondary troubleshooting evidence and should not define hardware capability.

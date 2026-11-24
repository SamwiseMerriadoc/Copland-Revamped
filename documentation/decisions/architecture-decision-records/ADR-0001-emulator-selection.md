# ADR-0001: Emulator Selection (DingusPPC over QEMU / SheepShaver)

## Status
Accepted

## Context
Mac OS Copland D11E4 (June 1996) requires an accurate Old World Power Macintosh 7500/8500 (`Bandit` + `GrandCentral` + `Chaos/Control` + `MESH`/`53C94` SCSI + `Open Firmware 1.0.5`) environment running on a PowerPC 601/604/604e/750 CPU.

## Decision
Use **DingusPPC** (`pm7500` and `pmg3dt` machine models) with a minimal 8-file local patchset (`tools/scripts/dingusppc_copland.patch`) for `escc` AF_UNIX serial sockets, `sc53c94`/`scsihd` SCSI edge cases, `ppcexec` CPU options, `amic`, `soundserver_cubeb`, and `display_sdl` `/tmp/frame.bmp` capture.

## Alternatives
- **QEMU (`ppc` / `mac99` / `g3beige`)**: Lacks accurate Old World `pm7500` `Bandit`/`GrandCentral`/`Chaos` ROM handoff required by Copland's `ofpt` loader.
- **SheepShaver**: High-level Mac OS 8/9 ROM emulator; cannot execute Copland `NuKernel` or Open Firmware 1.0.5 boot sequence.

## Rationale
DingusPPC boots the unmodified 1995 Power Mac 7500 Old World ROM (`098b588dbe12...`) through Open Firmware `1.0.5` into Copland `2ldr`, `NuKernel`, and the Platinum desktop.

## Consequences
- **Advantages:** Bit-exact Old World hardware fidelity, live `TLLNub` serial telemetry, deterministic headless framebuffer capture.
- **Trade-offs:** Requires maintaining an 8-file DingusPPC patchset; `pmg3dt` `MeshHeathrow` SCSI currently hits an emulator `COMMAND`-phase abort (`mesh.cpp:178`).

## References
- `tools/scripts/dingusppc_copland.patch`
- `documentation/research/findings/Copland_Alpha_Master_Document_FINAL.md`

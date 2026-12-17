# ADR-0001: Emulator Selection (DingusPPC over QEMU / SheepShaver)

## Status
Accepted. **Confirmed by evidence on 2026-12-17** (update below).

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

## Update (2026-12-17): the alternatives tested

The alternatives above were judged on paper. The [other-emulator study](../../research/findings/Copland_Alternative_Emulators_Study.md) tested them, and the decision stands:

- **QEMU 11.2.0:** offers only `g3beige` and `mac99`. OpenBIOS cannot run Apple's `2ldr`; the real Beige G3 ROM stops early on `g3beige`; no disk or network driver in our images fits QEMU's devices (`VERIFIED`). Support would need a new old-world PCI Power Mac model: weeks to months.
- **SheepShaver 2.5:** a grey screen after the ROM. It emulates no hardware and supplies its own drivers, so it cannot carry NuKernel (`VERIFIED` run, `STRONGLY SUPPORTED` cause).
- **Also tested:** PearPC stops on Apple's Forth boot script. MAME 0.289's PowerPC Macs are marked not working and need Cuda firmware we lack; the owner decided not to pursue them (2026-12-17).
- **DingusPPC without our patch:** mist64's `copland-boot` fork (`8dcac6f`) boots our `pm7500` golden to the Finder. Upstream DingusPPC 1.05 needs three of mist64's commits and a sound-drain fix. The Beige G3 and the 7100 need parts of our patch.

**What changed since the decision:**
- The patch has grown from 8 to 27 files (`tools/scripts/dingusppc_copland.patch`, on mist64's `8dcac6f`).
- The Power Mac 7100 (`pm7100`) joined `pm7500` and `pmg3dt`.
- The Beige G3's MESH abort named under Consequences was fixed (F-16…F-18).
- DingusPPC and QEMU both restrict AI-written contributions, so our emulator changes cannot go upstream as written ([study](../../research/findings/Copland_Alternative_Emulators_Study.md) §5.4, §7).

# Target Hardware Model & Boot Sequence

**Current as of 2026-12-17** (Beta B4). Rewritten in [ADR-0011](../decisions/architecture-decision-records/ADR-0011-documentation-structure.md) phase P5; the 2026-11-22 page is [archived](../archive/architecture/hardware-model_to_2026-12-17.md). The authoritative machine list for test batches is the [CST specification](../testing/CST_Suite_Specification.md) §3.1. How the pieces fit together: [architecture overview](overview.md).

All machines run on our patched DingusPPC. ROMs and disk images are local and never committed.

## Machines: "all current builds"

| `--machine` | Emulated Mac | CPU | Firmware and ROM | Bridge / I/O | Our disk on | Video | Ethernet | RAM in tests |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `pm7500` | Power Macintosh 7500 (PCI) | MPC601; 604, 604e and 750 also verified | Open Firmware 1.0.5; `1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM` | Bandit / Grand Central | 53C94 bus (`--hdd_img`) | Control | MACE | 128 MB |
| `pmg3dt` | Beige Power Macintosh G3 ("Gossamer", PCI) | MPC750 | Open Firmware 2.0f1; `1997-11 - 79D68D63 - Power Mac G3 desktop.ROM` | Grackle / Heathrow | MESH bus (`--hdd_img2`) | ATI Rage (`ATY,mach64_3DU`) | BMac | 128 MB |
| `pm7100` | Power Macintosh 7100/80 (PDM, NuBus) | MPC601 | No Open Firmware; `1995-01 - 9B7A3AAD - Power Mac 7100 (newer).ROM` | HMC / AMIC | 53C94 bus (`--hdd_img`) | On board | MACE (behind AMIC) | 8 MB on the board + 64 or 128 MB in SIMMs |

**Model rows (B4).** These reuse the images above. On 2026-12-11 each passed a full CST run at 128 MB:
- `pm7200` (7200/75), `pm8500` (8500/120) and `pm9500` (9500/120) are Open Firmware 1.0.5 boards and use the `pm7500` golden. The 9500 gets a Mach64 PCI display card.
- `pm6100` (Performa 6110CD) and `pm8100` (8100/80) are PDM boards and use the 7100 golden.

`run_cst.py --model` sets the CPU and its clock for a named Power Macintosh model.

## Boot paths (`VERIFIED`)

```mermaid
flowchart TB
    subgraph A["pm7500 (and 7200 / 8500 / 9500)"]
        A1["Open Firmware 1.0.5<br/>prompt 0 > on the serial port"] --> A2["Host types the boot words<br/>(display address, ofpt_4177 patches, load-base, SCSI boot)"]
        A2 --> A3["Apple's 2ldr from the MacOSPrep partition<br/>(Forth script + loader)"]
    end
    subgraph B["pmg3dt"]
        B1["Open Firmware 2.0f1<br/>prompt 0 >"] --> B2["Host types the Gossamer shim<br/>(tools/boot/gossamer_of20f1_powersurge_shim.fs)"]
        B2 --> B3["Apple's 2ldr"]
    end
    subgraph C["pm7100 (and 6100 / 8100)"]
        C1["PDM ROM, no Open Firmware"] --> C2["SCSI driver partition<br/>(Apple_Driver43)"]
        C2 --> C3["HFS boot blocks → System file"]
    end
    A3 --> L["Mac OS Loader"]
    B3 --> L
    C3 --> L
    L --> K["NuKernel microkernel + servers"]
    K --> F["Finder and Blue Box"]
```

- **`pm7500`:** the launcher starts DingusPPC with three Open Firmware settings (`auto-boot?=false`, input and output on the serial port `ttya`). At the `0 >` prompt the host types the boot words: the `/chaos/control` address property, the `ofpt_4177` token patches, `load-base` and the SCSI boot command. They are generated into `tools/host/copland_play/bootwords.c` from the harness and `tests/fixtures/ofpt/ofpt_4177.txt`. Apple's `2ldr` (4,637 bytes, loaded at `0x100000`) runs a Forth script, then hands over to Mac OS Loader.
- **`pmg3dt`:** the same three settings. The `ofpt` patches are written for Open Firmware 1.0.5's internal tokens, so on 2.0f1 the host types a Forth shim instead. Copland's `PSMotherboard` code accepts the Gossamer board (owner decision Option B, 2026-12-08).
- **`pm7100`:** the ROM boots the disk itself, and the host types nothing. The 7100 builder adds a SCSI driver partition and patches one boot-block check ([`tools/host/pm7100disk`](../../tools/host/pm7100disk/README.md), run by `tools/scripts/build_pm7100.sh`). It also gives `System` the `itlc` and `KCHR` resources the ROM needs, and Mac OS Loader its PDM settings.
- **All machines:** once NuKernel runs, the Low-Level Nub talks on the serial port, and a host answers it (the CST harness or `copland_play`).

## What works and what does not

| Area | State |
| --- | --- |
| Boot to the Finder, disk writes, CST-01…15 | All three machines (CST batch on all current builds, [CST specification](../testing/CST_Suite_Specification.md) §7) |
| Blue Box (68K programs) | System 7.5.5-era programs; open defects in the [failure ledger](../failures/LEDGER.md) (FBB series) |
| USB storage | Published to Block Storage on `pmg3dt` through the emulator's OHCI card ([finding](../research/findings/USB_MSC_Block_Storage_Publication.md)) |
| Ethernet | None: DingusPPC's MACE and BMac have no packet path. Planned for GD1 of Gamma Dev, the stage after Beta ([roadmap](../mvp/roadmap.md)) |
| Running with no debugger host | Freezes on unhandled exceptions; open ([current status](../progress/current-status.md)) |
| Other emulators | None runs Copland; the `pm7500` golden also boots on mist64's DingusPPC without our patch ([study](../research/findings/Copland_Alternative_Emulators_Study.md)) |

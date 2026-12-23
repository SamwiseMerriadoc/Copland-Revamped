# Canonical PEF build inputs

These are **project-built** PowerPC PEF libraries (not Apple code). They are kept in git because the
golden-image fingerprints depend on their exact bytes, and different GCC versions compile the same C
source to different bytes. Owner decision, 2026-12-01.

| File | Source | SHA-256 | Built with |
| --- | --- | --- | --- |
| `68kExceptionVectors.pef` (25,760 B) | `source/copland/system/blue_box_68k_exception_vectors.c` + `config/pef/blue_box_68k_exception_vectors.json` (F-24 R1 + FBB-1…FBB-4, FBB-6 A, GX cleanup, ResEdit resource-fork refNum shim, FBB-11 `MarkReleasedStackForWindows`, FBB-12 per-process exception-exit cleanup (commits `c821ee0` + `3a64c89`); FBB-13 RedrawAll for dead-stack windows after HideApplicationLayer (uncommitted at this edit); FBB-22 completed `_OSDispatch` descriptor, added 2026-12-22, was `aab5f07d…`; updated 2026-12-20, was `fef2a8cd…` (FBB-12) before; `e9faf417…` at the 2026-12-08 promotion) | `6bf3860cba64733db2ea88e1d06b276a3b681280ba859afe0d835327521b5502` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, C99 `tools/host/elf2pef` (what `make pef` has used since 2026-12-11; equivalence to `elf2pef.py` v3.5 is gated by `make toolchain-eq`) |
| `GestaltHardware.pef` (3,808 B) | `source/copland/system/gestalt_hardware.c` + its manifest in `config/pef/` (D12, added 2026-12-06; per-model Gestalt values for the machine-model work, updated 2026-12-07, was `769f19a0…`) | `5fa7367745283bb68dfce6b5fab5eb45c2fe91e71440d3ad643a807ff6127198` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, `elf2pef.py` v3.5 |
| `BlockStorageServer.pef` (37,280 B) | `source/copland/drivers/block_storage_server_d11e4.c` + `config/pef/block_storage_server_d11e4.json` (D11E4-matching rebuild, owner decisions 2026-12-06; 12 review-site fixes, owner decision 2026-12-19, B4 batch 3) | `6432923d6dec8ae44ee3430b4d6ff2bd2b0a1af33ce2ca2fdd5ceaf31ae88bc6` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32 -fno-jump-tables`, `elf2pef.py` v3.5 |
| `DebuggerSwitch.pef` (9,552 B) | `source/copland/system/debugger_switch.c` + `config/pef/debugger_switch.json` (end-user images only: the faceless "Debugger Switch" `appe` in `Mac OS Folder:Extensions`, owner decisions 2026-12-18; [Study C addendum](../../../documentation/research/findings/Study_C_Addendum_Runtime_Nub_Switch_2026-12-18.md) §10). Since 2026-12-18 evening it also keeps the crash log and reads the Power Debugger settings ([Crash Log and Power Debugger](../../../documentation/research/findings/Crash_Log_and_Power_Debugger_2026-12-18.md)); was the 464-byte `5c9fc649…` build. Since 2026-12-22 it waits for the Finder before it ends; was the 9,280-byte `65860c3d…` build. Not used by the golden patcher; the end-user patcher checks this SHA-256 and packages it with `mkcfmapp --type appe --creator CpDS --size-kb 256 --size-flags 0x1480`. This exact file passed start-up tests with the crash log on and off on `pmg3dt` and `pm7100`, and one start on `pm7500` (2026-12-22); CRASH TEST was logged correctly on all three. The other crash-log tests of 2026-12-18 were made with `65860c3d…` and were not repeated. | `692de5594d3804eeb7f19323511b4577e42d18ae9145e15bbe2ff5903f000b04` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, C99 `tools/host/elf2pef` |
| `PowerDebugger.pef` (6,960 B) | `source/copland/system/power_debugger.c` + `config/pef/power_debugger.json` (end-user images only: the "Power Debugger" control panel, an ordinary program in `Mac OS Folder:Control Panels`, owner decisions 2026-12-18; [Crash Log and Power Debugger](../../../documentation/research/findings/Crash_Log_and_Power_Debugger_2026-12-18.md) §4). Not used by the golden patcher; the end-user patcher checks this SHA-256, packages it with `mkcfmapp --creator CpDP` and creates the folder if the image has none. This exact file passed the panel tests on all three builds. | `f9fbac1aa9a275ff9a1821a3abcbeb5ad72476668113b0a84dd839ae563603a8` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, C99 `tools/host/elf2pef` |
| `Power.pef` (13,296 B) | `source/copland/system/power_library.c` + `config/pef/power_library.json` (replaces D11E4's `Power` library; B4 batch 12, golden and end-user images) | `db67cfa7d580761d8d1b971cd69f5a082e08f8b1fe2ec9b5eb20a76ef51ac3f8` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, C99 `tools/host/elf2pef` |
| `PowerServer.pef` (12,632 B) | `source/copland/system/power_server.c` + `config/pef/power_server.json` (replaces D11E4's `PowerServer`; B4 batch 12, golden and end-user images) | `25203678da8df53c61410861b5ff0d485c273bee40654537ef5ecbe26b6c78c5` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, C99 `tools/host/elf2pef` |
| `InputDevices.pef` (2,800 B) | `source/copland/system/input_devices_library.c` + `config/pef/input_devices_library.json` (replaces D11E4's `InputDevices` library; B4 batch 12, golden and end-user images) | `678597bafe1c7b85c01882de2874de2aa224d9f6e81194a35fb86854d1a7f236` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, C99 `tools/host/elf2pef` |
| `AwacsGCPlugIn.pef` (6,168 B) | `source/copland/drivers/awacs_plugin.c` + `config/pef/awacs_plugin.json` (replaces D11E4's `AwacsGCPlugIn`; B4 batch 12, golden and end-user images) | `9026ca44951e5155104f072ba7e37daa56957c9df5129a989e13beba5f81cbed` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, C99 `tools/host/elf2pef` |
| `SoundFPI.pef` (3,968 B) | `source/copland/system/sound_family_interface.c` + `config/pef/sound_family_interface.json` (replaces D11E4's `SoundFPI`; B4 batch 12, golden and end-user images) | `8ea82567560979a970fe18126f24f5d29fca16bd273a27618ceeda395031e2c6` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, C99 `tools/host/elf2pef` |
| `SoundsMonitors.pef` (39,520 B) | `source/copland/system/sounds_monitors.c` + `config/pef/sounds_monitors.json` (the "Sounds & Monitors" control panel; B4 batch 12, golden and end-user images) | `3cb552c9989b18b373acaff557ee98be79fa2116aecb410fe68b38c531acef90` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, C99 `tools/host/elf2pef` |
| `SoundsMonitorsStartup.pef` (4,304 B) | `source/copland/system/sounds_monitors_startup.c` + `config/pef/sounds_monitors_startup.json` (the "Sounds & Monitors Startup" background program; B4 batch 12, golden and end-user images) | `3a1ac98a72c4aa554cd20fdf72dea81705c916cc0ea081b02a15ea3d360239d0` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, C99 `tools/host/elf2pef` |
| `ShutdownHelper.pef` (9,888 B) | `source/copland/system/shutdown_helper.c` + `config/pef/shutdown_helper.json` (F-58: installed as "Shut Down Helper" and "Restart Helper"; B4 batch 13, golden and end-user images) | `a43e606a36cc2c72aea3e06b03bc15ae4f4ebc957e0252c0e9d6fe260192bc81` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, C99 `tools/host/elf2pef` |
| `ResourceDecompressLimits.bin` (4,932 B) | `source/copland/system/resource_decompress_limits.c` + `config/pef/resource_decompress_limits.ld` (F-38, 2026-12-22). Not a PEF: a piece of code that `goldenpatch` writes over the two decompressors in D11E4's Resources library; CMake turns it into a C array. Changing it also changes the F-38 output hash in `stage4b.c`. | `5ff6b2c736b69eb3d76b4947d9d69a74c97a6a9066d0f356a9bead6cb4ed5d4c` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, GNU ld and objcopy |

Measured difference (2026-12-01, for the earlier 1,840-byte build `00148f22…`): Ubuntu 24.04
`powerpc-linux-gnu-gcc` 13.3.0 built the same source to `8ca9eff7b7125e89…`. That build works the same
way, but disk images built with it do not match the project fingerprints. Even with the same compiler,
`elf2pef.py` writes the build time into the PEF header (`dateTimeStamp`, offset `0x10`), so every rebuild
differs from these files in that field. That is why the exact files are tracked.

**Use:** build the B3 golden images with the first three files (the patcher warns if you pass any other file):

```bash
python3 tools/image-analysis/b2s_golden_patcher.py --src copland_b2_outer_banks.img [--gossamer] \
  --finder-menu-title Piedmont --classic-compat \
  --blue-box-68k-vectors config/pef/canonical/68kExceptionVectors.pef \
  --gestalt-hardware config/pef/canonical/GestaltHardware.pef \
  --block-storage-server config/pef/canonical/BlockStorageServer.pef \
  --out assets/disk-images/copland_b3_piedmont_256mb_<pm7500|gossamer>.img
```

`goldenpatch` takes the seven batch-12 files and `ShutdownHelper.pef` from this folder with one option,
`--system-files config/pef/canonical`; it is required to write an image and accepts only these exact files.
The Power Patcher passes it itself.

**Updating:** if a C source changes, run `make pef` and copy the new build from `build/pef/` here
(`68kExceptionVectors.pef`, `GestaltHardware.pef`, or `BlockStorageServer_D11E4.pef` saved as
`BlockStorageServer.pef`). Then update the SHA-256 in this table, the matching `CANONICAL_*_SHA256`
constant in `tools/image-analysis/b2s_golden_patcher.py`, and the image fingerprints in the
documentation. For `DebuggerSwitch.pef` and `PowerDebugger.pef` (end-user images only, no golden
fingerprint depends on them), update the table and the `DEBUGGER_SWITCH_SHA256` /
`POWER_DEBUGGER_SHA256` constants in the end-user patcher prototype
([`gp_core.c`](../../../tools/power-patcher/gp_core.c)), and
re-run its boot tests. For these eight files, update the table, the pinned
hashes in [`stage4b.c`](../../../tools/host/goldenpatch/stage4b.c) and the image fingerprints.

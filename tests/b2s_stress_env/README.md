# Beta B2-S Clean Stress Test Environment

This directory provides a separated, reproducible DingusPPC `pm7500` harness for standardized Mac OS Copland D11E4 stress and crash testing.

## Isolation Guarantees
- **Read-Only Golden Image:** Every session copies the read-only `256 MB` golden image (`copland_b2s_256mb_ram256_tmfix.img`) into a fresh timestamped run directory and removes the scratch image on teardown (`keep_scratch=False`).
- **Isolated NVRAM / PRAM / Serial Socket:** Each run passes `-w <run_dir>` to DingusPPC so `nvram.bin`, `pram.bin`, and `dingussocket` are never shared across runs or with legacy Beta B1/B2 fixtures.
- **Dedicated Display:** Uses Xvfb display `:45` (separate from legacy `:44`).
- **Executable Pass/Fail Assertions (Rule 14):** Separates LLNub `PrintfMsg` / `DebugAssert` (`0x0451`) from task exceptions (`0x044d` TaskHalted; `0x044c` is TaskCreated and is not a fault) and writes a structured `result.json` + PNG screenshots for every run.

## Golden Image Patch Baseline (`copland_b2s_256mb_ram256_tmfix.img`)
Built cleanly from Beta B2 FINAL (`copland_b2_outer_banks_winref_fix.img`) with four verified fixes:
1. **`256 MB` HFS Volume Expansion:** Resolves universal `MemoryTempMem.c:96` `dskFulErr` (`0xF500FFDE`) with `~140.8 MB` free at desktop (blessed `drFndrInfo[5] = drFndrInfo[0]`).
2. **`Mac OS Loader` Permanent Pool (`2 MB`):** Enlarges initial Permanent Pool from `64 KB` to `2 MB`.
3. **`MemAllocatorGlobals` (`4 × 1 MB` BSS) + `MemAllocators` (`1 MB` early chunks):** Eliminates `Dispatcher: No kernel stacks available!` at `128 MB` and `256 MB` RAM.
4. **`TimeManager.c:323` (`RmvTime`):** Bypasses debug-only `tmTaskContextPtr == 0` assert so `StartupOpenTptATBC` runs with `0` faults.

## Local Setup (verified 2026-11-29 on Fedora 45)
The harness looks for local-only, git-ignored inputs inside `copland-os/`:
- **Emulator:** `third_party/dingusppc/build/bin/dingusppc` (e.g. `ln -s ../../dingusppc-copland-src third_party/dingusppc`).
- **ROMs:** `assets/rom/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM` (`pm7500`) and `assets/rom/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM` (`pmg3dt`).
- **Golden images:** build them with `tools/image-analysis/b2s_golden_patcher.py` from `copland_b2_outer_banks.img` (SHA-256 `04057473…`):
  - `pm7500`: `--out assets/disk-images/copland_b2s_256mb_ram256_tm_qd_copy_wm_navfix.img`
  - `pmg3dt`: `--gossamer --out assets/disk-images/copland_b2s_256mb_gossamer.img`, then pass it to the run scripts with `--golden-img`.
- **Beta B3 "Piedmont" golden images:** add `--finder-menu-title Piedmont` and name the outputs `assets/disk-images/copland_b3_piedmont_256mb_pm7500.img` / `copland_b3_piedmont_256mb_gossamer.img`; from source SHA-256 `0405747399943ade…` and with `--classic-compat --blue-box-68k-vectors config/pef/canonical/68kExceptionVectors.pef --gestalt-hardware config/pef/canonical/GestaltHardware.pef --block-storage-server config/pef/canonical/BlockStorageServer.pef` (the tracked, canonical builds of the project's libraries; see `config/pef/canonical/README.md`) they reproduce as `02ecfbb1f60a6238…` (`pm7500`) and `fae4d579852f1426…` (Gossamer) since the FBB-12 promotion of 2026-12-16 (per-process 68K exception-exit cleanup; canonical R1 `68kExceptionVectors.pef` `fef2a8cd…`; previous images kept locally as `*.pre_fbb12.img`); before that, since the Beta B3 closure promotion of 2026-12-08 (FBB-10/FBB-11 fixes, G3 identity Option B, canonical R1 `68kExceptionVectors.pef` `e9faf417…`): `aa291f150bacd51f…` / `055017bcbc8b54b9…` (kept locally as `*.pre_b3c.img`). Earlier on 2026-12-07 night (F-28 sized per image, F-29, per-model GestaltHardware): `83b9a15513a04b0a…` / `38e47c134b4300d7…` (these are the `*.pre_b3c.img` copies). Earlier on 2026-12-07 (FBB-7, FBB-8, F-26/F-27): `cd70858fe15f12c9…` / `ba449fb4df13a678…` (kept locally as `*.pre_f28.img`). 2026-12-06: `af44b0207a9bda23…` / `aa14d2685202fc03…`. Before that: `d9f05ca3fd2b30d1…` / `6d8c77ce5253765e…` (F-24, 2026-12-01; kept locally as `*.pre_g3.img`). Before F-24: `437951418b28c226…` / `178327e838581bc2…`; before F-23: `72ed9f3880f1b380…` / `b22f9fc0dbd4f593…`. Pass them with `--golden-img` until the B3 15-stage suite sets new defaults.
- **`pm7500` NVRAM seed (required):** with an empty NVRAM, DingusPPC logs `Cannot set Open Firmware variable …` and the OF console never reaches ttya. Copy a seeded `nvram.bin` + `pram.bin` (e.g. the Alpha A2 fixture `a2_harness/fixtures/`) to `build/b2s_stress_env/golden/`. RAM-specific seeds (`nvram_<MB>mb.bin`) are used when present; the 32 MB `STRESS-04` run has historically needed one.
- **Display:** DingusPPC is forced onto Xvfb `:45` with `SDL_VIDEODRIVER=x11`. Run from any session; `WAYLAND_DISPLAY` is ignored.

## Usage
```bash
python3 copland-os/tests/b2s_stress_env/smoke_verify_env.py
```

# Changelog

## [beta-b2s-closed] - 2026-11-30 — Beta B2-S Closed by Decision
### Changed
- **Beta B2-S (`M3-S`) closed** per `documentation/decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md` (owner declaration recorded verbatim). Failure F-23 (candidate) deferred to Beta B3 "Piedmont" with evidence in `documentation/testing/evidence/F23_candidate_2026-11-30.json`.
- **Beta B3 "Piedmont" (`M4`) opened.** First deliverable: a standardized 15-stage stress test suite reproducible outside the original environment. Mandatory closure gates: in-guest driver binding, PageAllocator swap, `BSStoreRW` 64-bit argument ABI.
- Roadmap, `AGENTS.md`, `README.md`, current status, blockers, completed work, and the failure ledger updated to match.
- Release verification: GitHub Actions produced no runs (repository-level setting outside project access); the Linux CI jobs were reproduced in clean `ubuntu:24.04` and `fedora:40` containers against commit `c1ba45c` and passed (`make check` incl. 9/9 PEFs; CTest 3/3; lint; 39 Markdown files, 0 broken links).

## [Unreleased] - 2026-11-30
### Added
- `tests/b2s_stress_env/copland_stress_env.py`: closed-loop pointer control (`locate_cursor`, `seek_pointer`, `seek_click`, `menu_select`, edge-clamp `home_pointer`), keyboard-only `open_by_name`, `frame_saturation`, and `hfs_catalog_summary` (MDB counters + Catalog paths of a stopped scratch image).
- `target_exercised` evidence in `STRESS-07` (saturation in Grays vs. Colors), `STRESS-08` (dialog open/close + PDD file in catalog), and `STRESS-12` (catalog/MDB create-and-delete proof).
- `B2S_NdrvInit` NameRegistry probe in `source/copland/drivers/b2s_drivers.c` (PPC builds only) with `NameRegistryLib`/`Debugger` imports in `config/pef/b2s_drivers.json`: verified live that D11E4's CFM loader resolves the imports and `DFMInit` runs `B2S_NdrvInit`; the hard-coded registry-path lookup returns `-2550` (work in progress, see `documentation/progress/blockers.md`).
- Ledger entry for **Failure F-23 (candidate)**: Monitors CP depth change → `WindowNudging.c` asserts → unhandled `kTrapException (0x700)` loop (isolated on `pm7500` and `pmg3dt`).

### Fixed
- Stress environment forced onto Xvfb (`SDL_VIDEODRIVER=x11`, `WAYLAND_DISPLAY` dropped); under Wayland every `xdotool` action was silently lost.
- Blocked serial sends are recorded as `SERIAL_SEND_TIMEOUT` (`0xFFFE`) faults instead of crashing the session.
- `STRESS-07`, `STRESS-08`, `STRESS-12` rewritten so they reach their targets (previously "SURVIVED" without exercising them).

## [Unreleased] - 2026-11-29
### Added
- Added `documentation/decisions/architecture-decision-records/ADR-0007-cfm-entry-thunks.md` and the asset-free `tests/unit/test_elf2pef_cfm_abi.py` (6 synthetic-ELF tests, wired into `make test-unit`; all 6 fail against `elf2pef v3.0`).
- Added `BSUInt64ModUInt32()` to `BlockStorageServer` (host-checked against the C `%` operator over 100 operand pairs in `test_usb_storage_os_integration.c`).
- Added reproducible, Rule 15 non-destructive B2-S & Gossamer golden disk image builder `tools/image-analysis/b2s_golden_patcher.py` (lossless `120 MB -> 256 MB` HFS `4096 B` allocation-block expansion with B-tree node alignment + Catalog-resolved patches for `TimeManager.c:323`, `MemAllocatorGlobals` `4x1 MB`, `MemAllocators` `1 MB`, 11 Beta B2 `Finder` debug-assert guards [`7x List.cp`, `3x FSObject.cp`, `Copy.cp:1463`], optional `Mac OS Loader` `2 MB` permanent pool [`--perm-pool-2mb`, off by default], `F-01`, `F-02`, full `F-04` `0`/`-1`/`IsValid`, `F-05`, `F-06`, and `--gossamer` `F-11..F-21`).
- Added asset-free synthetic APM/HFS fixture tests `tests/unit/test_b2s_golden_patcher.py` wired into `make test-unit` / `make check`.
- Added committed verification summary `documentation/testing/Gossamer_B2S_256MB_Verification_Summary.md` recording reproducible build SHA-256 digests, `/usr/bin/hfsck -v` results, **`11/11` `SURVIVED (0)` on `pmg3dt` (`128 MB`: `STRESS-01..03, 06..13`)**, **`13/14` `SURVIVED (0)` on `pm7500` (`STRESS-01..12` across `32 MB`/`128 MB`/`256 MB` `601`/`604e`/`750`; `STRESS-13` hit `NB TeardownATConfig - gConfigor is not NULL`)**, **`13/13` `PASS` on `run_b2s_ohci_usb_probe.py`**, and **`6/6` `PASS` on `run_b2s_pm7500_ohci_boot.py`**.
- Added Beige G3 (`pmg3dt`) machine support, self-contained `artifacts/` fallbacks, `--auto-continue-llnub`, ImageMagick `import` window snapshot capture, and `WHITE_SCREEN_HALT` detection in `tests/b2s_stress_env/` (`copland_stress_env.py`, `run_b2s_standardized_stress.py`, `run_b2s_phase2_stress.py`, `run_b2s_phase3_stress.py`).
- Executed first live Beige G3 (`pmg3dt`, `64 MB` RAM) B2-S standardized stress runs against a non-destructive F-11..F-21 + F-05 (`0xd91a24`/`0xfcdf04`) scratch copy of `copland_b2_outer_banks.img`: `STRESS-02` (`SURVIVED`, `0` faults) and `STRESS-12` (`SURVIVED`, `0` faults) passed; `STRESS-09` passed folder/alias creation and `Cmd+F` before hitting unpatched `WindowReference.c:328` (`F-04`); `STRESS-01`, `STRESS-06`, `STRESS-07`, `STRESS-10`, and `STRESS-13` hit the `120 MB` volume `MemoryTempMem.c:96` (`dskFulErr`) limit; `STRESS-04` (`32 MB`) hit `WHITE_SCREEN_HALT` due to `gossamer_of20f1_powersurge_shim.fs`'s `0x02000000` (`32 MB`) `mem-bump` start.

### Fixed
- Reconciled audit documentation discrepancies in `documentation/testing/B2S_Standardized_Stress_Failure_Ledger.md` (`F-07` unassigned note, `F-13A` PowerPC `BO=4/BI=1` `bge` label, `F-13B-1` `+0x6f4` raw displacement vs `code+0x15f4` PEF-relative, `LLNub` `"L{LLD}W"` 5-field 22-byte `>IIIQH` mapping, `tools/scripts/dingusppc_copland.patch` path references, and `120 MB` vs `256 MB` catalog-resolved offsets).
- Extended `F-04` (`WindowRefToWindowData`) in `tools/image-analysis/b2s_golden_patcher.py` to also guard `windowRef == 0` (`+0x203cc`) and `windowRef == -1` (`+0x203dc`) prior to `WindowReference.c:328`, clearing `STRESS-08` (`SURVIVED`, `0` faults) live on `pmg3dt`.
- Added auto-detection in `Makefile` for Fedora `powerpc64-linux-gnu-gcc -m32` alongside Debian `powerpc-linux-gnu-gcc`, and updated `source/copland/kernel/page_allocator.c` (`BootUtilities` `vsprintf`/`memset` freestanding declarations) and `source/copland/kernel/pool_allocator.c` (removed unused `<string.h>`) so all `9/9` PowerPC 601 CFM PEFs build natively under `-ffreestanding -Werror` on Fedora 45.
- Verified `9/9` PowerPC 601 CFM PEF cross-compilation (`build/pef/B2S_Drivers.pef` `21,872 B`, `21/21` hash-verified exports; `PageAllocator.pef` `4,768 B`, `64B mema ABI PASS`), PPC32 machine-code execution of `b2s_drivers.ppc.o` OHCI MMIO sector read/write under `/usr/bin/qemu-ppc-static` (`exit 0`), and live HFS injection + Copland CFM load of `PageAllocator.pef` on `pmg3dt` (reaches `DefaultAllocator.c:168`).
- Updated `tests/integration/run_b2s_ohci_usb_probe.py` and `tests/integration/run_b2s_pm7500_ohci_boot.py` to resolve workspace `third_party/dingusppc`, `assets/rom/`, `tests/fixtures/ofpt/`, and `build/` paths automatically with headless `Xvfb` fallback and `dingusppc.log` mount checks.
- Updated `tests/b2s_stress_env/copland_stress_env.py` `_seed_nvram_files()` to also copy a sibling `pram.bin` alongside `--nvram-seed`.
- Synced `tools/scripts/dingusppc_copland.patch` to include the previously missing Beige G3 Heathrow MESH SCSI fixes (`F-15B`, `F-16`, `F-17`, `F-18` in `devices/common/scsi/mesh.cpp`, `scsibusctrl.h`, and `scsibusctrl.cpp`).
- Fixed broken relative Markdown link to `atirage.cpp` in `documentation/research/findings/Copland_Beige_G3_Failure_F19_Deep_Dive.md` so `make docs` passes (`36` Markdown files, `0` broken links).

### Changed
- `tools/binary-analysis/elf2pef.py` v3.1 (ADR-0007, amends ADR-0002):
  - Removed the SysV Saved-LR `(N+4)->(N+8)` rewriter, which overwrote intra-module SysV callers' `8(r1)` locals (e.g. `PageAllocator_NewFixed` after `bl SerialLog`).
  - Every exported and `main`/`init`/`term` TVect now targets a 32-byte CFM entry thunk.
  - Raised the import-trampoline frame from 32 B to the Apple PowerPC minimum of 64 B (LR saved at `56(r1)`).
  - Unmapped imports, unsupported relocations or sections, and stack-argument CFM entries are now build errors; `verify_pef` checks every thunk.
- `config/pef/local_diagnostics.json` maps the compiler-generated `memcpy` to `BootUtilities` (ADR-0006).
- `source/copland/kernel/page_allocator.c` `SerialLog()` passes an Apple-style argument block to `BootUtilities` `vsprintf` instead of a SysV `va_list`.
- `tests/b2s_stress_env/copland_stress_env.py` now forces `SDL_VIDEODRIVER=x11` and drops `WAYLAND_DISPLAY`, so DingusPPC stays on the private Xvfb display. Under a Wayland session the window opened on the host desktop and all `xdotool` input was silently lost.
- `.gitignore`: `third_party/dingusppc` (no trailing slash) so a local symlink to the DingusPPC tree is ignored.
- Documentation status reconciled: B2-S is **in closure**, not complete (`AGENTS.md`, `README.md`, `current-status.md`, `blockers.md`).

### Changed
- Named Beta Milestone B3 (`M4`, 68k Compatibility & System 7.5.5 Apps) with its codename **"Piedmont"** across `documentation/mvp/roadmap.md`, `documentation/progress/current-status.md`, `documentation/research/Copland_Project_Overview_Layman_Guide.md`, `documentation/research/findings/Copland_Alpha_Master_Document_FINAL.md`, and `documentation/research/findings/Copland_Beta_Master_Document_v2.5_Outer_Banks_WIP.md` (naming only; no B3 scope or exit-criteria change).

## [Unreleased] - 2026-11-28
### Fixed
- Cleared Beige G3 (`pmg3dt`, OF `2.0f1`) Failures F-20 (`Emulated68KContext` `Init68KEmulator` `+16 -> +40` offset for Beige G3 ROM `79D68D63`) and F-21 (`PSMotherboard::updateDeviceTree` optional `/platinum` + removal of synthetic `/platinum` from `tools/boot/gossamer_of20f1_powersurge_shim.fs`), reaching Copland's live Finder desktop on ATI Rage (`0x82000000`) with `0` LLNub events and `0` unmapped accesses on `copland_b2_1gb_tester.img`.
- Cleared Beige G3 (`pmg3dt`, OF `2.0f1`) Failure F-19 (`OldDisplay` `-2419`) without ATI binary patches by adding `0 encode-int " AAPL,boot-display" property` and `82000000 encode-int " AAPL,frame-buffer-address" property` to `/bandit/ATY,mach64_3DU` before `open-dev` in `tools/boot/gossamer_of20f1_powersurge_shim.fs` and implementing `ATI_DAC_CNTL` (`0x00C4`) monitor-sense handling in `dingusppc` (`devices/video/atirage.cpp`).

### Changed
- Extended `tools/boot/gossamer_f11_f12_llnub_probe.py` with `--target {b2,winref,1gb}`, `--patch-f20`, `--patch-f21`, and `--patch-all`.

## [Unreleased] - 2026-11-22
### Added
- Initialized `copland-os/` structured repository with CMake (`CMakeLists.txt`, `CMakePresets.json`) and root `Makefile`.
- Migrated all 12 Copland C99 kernel/system/driver source files, 13 headers, 9 PEF JSON manifests, `elf2pef.py v3.0`, HFS injector, Finder binary patchers, and test harnesses.
- Exported DingusPPC local emulator patchset (`tools/scripts/dingusppc_copland.patch`).
- Added Architecture Decision Records (`ADR-0001` through `ADR-0005`), MVP roadmap, progress logs, and platform guides (Debian, Fedora, Windows 11).

### Fixed
- Replaced `NDEBUG`-sensitive `assert()` calls in `tests/unit/test_local_diag_host.c` with a Release-safe `CHECK()` macro so `Release` (`-O3 -DNDEBUG -Werror`) builds and passes CTest cleanly.

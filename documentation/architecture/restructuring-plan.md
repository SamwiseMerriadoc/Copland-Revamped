# Architecture & Restructuring Plan (Phase 2)

> **Historical document, not maintained.** Kept unchanged as a record of its date. For the current state see the [documentation index](../README.md) ([ADR-0011](../decisions/architecture-decision-records/ADR-0011-documentation-structure.md)).

- **Date:** 2026-11-22
- **Status:** Accepted (Phase 2 Blueprint)

## 1. Core Architectural Strategy

The `copland-os/` repository separates **reconstructed Copland OS C99 components**, **PowerPC emulation (`third_party/dingusppc` + local patchset)**, **reverse-engineering & binary-patching tools**, **automated tests & fixtures**, and **evidence-driven documentation**.

### Key Boundaries
1. **Emulator (`third_party/dingusppc` + `config/`):** DingusPPC (C++20, CMake, SDL2) provides the PowerPC (`601`/`604`/`604e`/`750`) and Macintosh (`pm7500`, `pmg3dt`) hardware model. Our 8 local emulator patches are exported cleanly as a reproducible patchset in `tools/scripts/dingusppc_copland.patch` and documented in `ADR-0001`.
2. **Copland OS Target Code (`source/copland/` & `include/copland/`):** Freestanding C99 PowerPC 601/CFM modules (`PageAllocator`, `PoolAllocator`, `ServerMgr`, `ProcessServer`, `BlockStorageServer`, `FrameBufferServer`, `DeviceManagerServer`, `LocalDiagnostics`, `B2S_Drivers`, plus M3 `CodeFragmentServer`, `HFSFileSystem`, `NameRegistryServer`), compiled by `powerpc-linux-gnu-gcc` and converted to Apple PEF via `tools/binary-analysis/elf2pef.py`.
3. **Host Platform Abstraction (`source/platform/` & `include/platform/`):** Host-portable C99 diagnostics and test harnesses compile cleanly on Debian, Fedora, and Windows 11 via CMake.
4. **Build System (`CMakeLists.txt` + `CMakePresets.json` + `Makefile`):** Root `CMakeLists.txt` builds host-portable Copland libraries & unit tests, while `Makefile` provides a unified developer CLI (`help`, `configure`, `build`, `pef`, `debug`, `release`, `test`, `test-unit`, `test-integration`, `test-regression`, `format`, `lint`, `check`, `clean`, `run`, `docs`).
5. **Copyrighted Assets (`assets/` + `.gitignore`):** Apple ROMs, disk images (`*.img`), and proprietary archives are excluded from Git tracking and documented in `assets/README.md` + `SECURITY.md`.

## 2. File Relocation Mapping

| Legacy Source Path | New `copland-os/` Path | Notes |
| --- | --- | --- |
| `artifacts/copland_emu/m3_src/include/copland_m3_types.h` | `include/copland/copland_m3_types.h` | Shared M3 Copland ABI types |
| `artifacts/copland_emu/a3_src/include/a3_common.h` | `include/copland/a3_common.h` | Shared A3 server ABI types |
| `artifacts/copland_emu/a4_diag/copland_local_diag.h` | `include/copland/copland_local_diag.h` | LocalDiagnostics ring-buffer header |
| `artifacts/copland_emu/a3_src/*.h`, `m3_src/*/*.h` | `include/copland/` | Public server/kernel headers |
| `artifacts/copland_emu/m3_src/page_allocator/page_allocator.c` | `source/copland/kernel/page_allocator.c` | PageAllocator PEF source |
| `artifacts/copland_emu/m3_src/pool_allocator/pool_allocator.c` | `source/copland/kernel/pool_allocator.c` | PoolAllocator PEF source |
| `artifacts/copland_emu/m3_src/code_fragment/code_fragment_server.c` | `source/copland/system/code_fragment_server.c` | M3 CodeFragmentServer |
| `artifacts/copland_emu/m3_src/hfs_filesystem/hfs_filesystem.c` | `source/copland/system/hfs_filesystem.c` | M3 HFSFileSystem |
| `artifacts/copland_emu/m3_src/name_registry/name_registry_server.c` | `source/copland/system/name_registry_server.c` | M3 NameRegistryServer |
| `artifacts/copland_emu/a3_src/server_mgr.c`, `process_server.c` | `source/copland/system/` | A3 Core System Servers |
| `artifacts/copland_emu/a3_src/block_storage_server.c`, `framebuffer_server.c`, `device_manager_server.c` | `source/copland/drivers/` | A3 Hardware Servers |
| `artifacts/copland_emu/b2_outer_banks/b2s_drivers.c` | `source/copland/drivers/b2s_drivers.c` | B2-S MACE/USB/Flash skeletons |
| `artifacts/copland_emu/a4_diag/copland_local_diag.c` | `source/copland/kernel/copland_local_diag.c` | Portable C99 ring-buffer diagnostics |
| `artifacts/copland_emu/a1_toolchain/build/*.json`, `a3_src/build/*.json`, `a4_diag/build/*.json` | `config/pef/*.json` | `elf2pef.py` PEF manifests |
| `artifacts/copland_emu/a4_diag/test_local_diag_host.c` | `tests/unit/test_local_diag_host.c` | Host C99 unit test |
| `artifacts/copland_emu/a1_toolchain/elf2pef.py` | `tools/binary-analysis/elf2pef.py` | v3.0 CFM Trampoline ELF->PEF builder |
| `artifacts/copland_emu/a1_toolchain/hfs_inject_pef.py` | `tools/image-analysis/hfs_inject_pef.py` | HFS PEF injector |
| `artifacts/copland_emu/b1_tidewater/patch_*.py`, `b2_outer_banks/patch_*.py` | `tools/reverse-engineering/` | `fmnu` & Finder PEF binary patchers |
| `artifacts/copland_emu/a2_harness/copland_a2_harness.py`, `b1_tidewater/run_*.py`, `b2_outer_banks/run_b2_cpu_matrix.py`, `run_b2_gossamer_boot_test.py` | `tests/integration/` | Live DingusPPC boot & CPU matrix harnesses |
| `artifacts/copland_emu/a4_regression/run_alpha_regression.py`, `a3_stress/run_a3_stress.py`, `a4_stress/run_a4_side_by_side_stress.py`, `b2_outer_banks/run_b2_5x_stress*.py` | `tests/regression/` | Regression & 5x escalating stress suites |
| `artifacts/copland_emu/a2_harness/ofpt/*.txt` | `tests/fixtures/ofpt/` | Open Firmware Forth boot scripts |
| `artifacts/file_generation/ttl=63d/output/Copland_*` | `documentation/research/findings/` | Alpha Final, Beta WIP, Deconstruction index |

## 3. Planned ADRs
- `ADR-0001`: Emulator Selection (DingusPPC over QEMU/SheepShaver for PowerPC 601 + Old World `pm7500`)
- `ADR-0002`: Cross-Compilation & Apple CFM ABI (`elf2pef.py v3.0` 56B Self-Restoring Trampoline)
- `ADR-0003`: Build System Architecture (CMake + Root Makefile + `CMakePresets.json`)
- `ADR-0004`: Host Portability & Platform Isolation (C99 core + DingusPPC SDL2/vcpkg)
- `ADR-0005`: Copyrighted ROM & OS Image Isolation (`.gitignore` exclusion)

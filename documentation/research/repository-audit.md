# Repository Audit (Phase 1)

> **Historical document, not maintained.** Kept unchanged as a record of its date. For the current state see the [documentation index](../README.md) ([ADR-0011](../decisions/architecture-decision-records/ADR-0011-documentation-structure.md)).

- **Audit Date:** 2026-11-22
- **Auditor:** Senior Systems Architect / Reverse Engineer (AI Agent)
- **Source Workspace:** `/working_dir/c_ab79cfe3730618fc/artifacts/copland_emu/` & `artifacts/file_generation/ttl=63d/`
- **Target Repository:** `copland-os/` (isolated, Git-initialized engineering repository; original workspace artifacts preserved intact)

## 1. Existing Directory Structure

The pre-restructuring workspace evolved organically across Pre-Alpha (`M1–M4`), Alpha (`A1–A4` + `A4-Post`), Beta B1 (`Tidewater`), and Beta B2 (`Outer Banks` — IN PROGRESS):

| Legacy Path | Contents | Role |
| --- | --- | --- |
| `artifacts/copland_emu/dingusppc/` | C++20 PowerPC Mac emulator (Git repo with 8 modified files) | Target hardware emulation (`pm7500`, `pmg3dt`, `601/604/604e/750`) |
| `artifacts/copland_emu/m3_src/` | C99 sources for `page_allocator`, `pool_allocator`, `code_fragment`, `hfs_filesystem`, `name_registry` + `copland_m3_types.h` | Early M3 reconstructed Copland kernel/server libraries |
| `artifacts/copland_emu/a1_toolchain/` | `elf2pef.py` (v3.0 56B Self-Restoring CFM Trampoline), `hfs_inject_pef.py`, `Makefile`, `build/*.json`, `test_a1_live.py` | PowerPC 601 ELF-to-PEF cross-toolchain & HFS injector |
| `artifacts/copland_emu/a3_src/` | C99 sources for `ServerMgr`, `ProcessServer`, `BlockStorageServer`, `FrameBufferServer`, `DeviceManagerServer` + `Makefile` | Reconstructed Copland Core & Hardware Servers |
| `artifacts/copland_emu/a3_stress/` | `run_a3_stress.py`, `runs/` | HFS catalog & escalating desktop stress test |
| `artifacts/copland_emu/a4_diag/` | `copland_local_diag.c/h`, `test_local_diag_host.c`, `Makefile`, `build/local_diagnostics.json` | Non-blocking ring-buffer diagnostics (`LocalDiagnostics.pef`) + host C99 unit test |
| `artifacts/copland_emu/a4_regression/` | `run_alpha_regression.py`, `a4_regression_report.json` | 3-gate automated Alpha regression suite |
| `artifacts/copland_emu/a4_stress/` | `run_a4_side_by_side_stress.py`, release builders | Debugger-connected side-by-side crash forensics |
| `artifacts/copland_emu/b1_tidewater/` | `patch_spaz_to_tidewater.py`, `run_b1_tidewater_verify.py`, `copland_b1_tidewater.img` | Beta B1 standalone desktop boot & `fmnu` rebuild |
| `artifacts/copland_emu/b2_outer_banks/` | `b2s_drivers.c`, `patch_spaz_to_outer_banks.py`, `patch_finder_list_loops.py`, `patch_finder_fsobj_save.py`, `run_b2_cpu_matrix.py`, `run_b2_5x_stress*.py`, `run_b2_gossamer_boot_test.py`, disk images, doc builders | Beta B2 4-CPU matrix, 5x stress tests, Finder binary patches, Gossamer G3 boot tests |
| `artifacts/copland_emu/a2_harness/` | `copland_a2_harness.py`, `ofpt/ofpt_1.txt`, `ofpt/ofpt_4177.txt`, `fixtures/`, `runs/` | Open Firmware `ttya` + `TLLNub` AF_UNIX boot harness |
| `artifacts/copland_emu/roms/` & `refs/` | 4 MB Old World ROMs, 6 extracted 1 MB New World BootROMs, 37 official PDFs (`8,719` pp.) | Copyrighted/reference ROMs, BootROMs, and manuals |
| `artifacts/file_generation/ttl=63d/output/` | Alpha Master `FINAL`, Beta Master `v1.0`–`v2.5 WIP`, 15 Deconstruction Volumes (`513` pp.), Unified Code Compendium (`819` blocks) | Historical & active technical documentation |

## 2. Existing Build System & Toolchain Audit

- **Host Environment (Debian 12 x86_64):**
  - Available: `git`, `cmake`, `make`, `gcc`, `g++`, `powerpc-linux-gnu-gcc` (`12.2.0`), `python3`.
  - Missing in current container: `ninja`, `clang`/`clang++`, `pytest`, `clang-format`, `cppcheck`.
- **Emulator (`dingusppc`):** Built with CMake (`CMAKE_CXX_STANDARD 20`), depends on `SDL2` and `Threads` on Linux (and `vcpkg` on Windows). Currently lives outside a unified root `CMakeLists.txt`/`Makefile` and has 8 uncommitted local patches.
- **Copland PEF Cross-Build:** Split across 3 separate Makefiles (`a1_toolchain/Makefile`, `a3_src/Makefile`, `a4_diag/Makefile`) plus ad-hoc commands for `b2s_drivers.c`. Uses `powerpc-linux-gnu-gcc -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 -fno-pic -ffreestanding -O2 -std=c99 -Wall -Wextra -Werror` followed by `elf2pef.py`.
- **Host Unit Tests:** `test_local_diag_host.c` compiled directly via `gcc -std=c99 -Wall -Wextra -Werror -O2` inside `run_alpha_regression.py`.

## 3. Technical Debt & Risks Identified

1. **Fragmented Source & Build Entry Points:** C99 sources are scattered across milestone-named directories (`m3_src/`, `a3_src/`, `a4_diag/`, `b2_outer_banks/`).
2. **Hardcoded Relative Paths:** `run_alpha_regression.py` and Makefiles use `../a1_toolchain/elf2pef.py` and `ROOT / "artifacts/copland_emu/..."`.
3. **Copyrighted Binary Assets:** Disk images (`*.img`, `~126 MB` each), Apple ROMs (`4 MB` / `1 MB`), and Apple PDFs must be strictly excluded from Git version control via `.gitignore`.
4. **Cross-Platform Gaps:** Windows 11 (MSVC/WDK/vcpkg) and Fedora Linux builds have not yet been executed in this Debian 12 environment and must be documented honestly as unverified until tested on those hosts.
5. **Preservation Risk:** Moving files destructively out of `artifacts/copland_emu/` would break active Beta B2 harnesses; therefore `copland-os/` is established cleanly by copying and organizing sources/tools/tests/docs while preserving `artifacts/copland_emu/` intact.

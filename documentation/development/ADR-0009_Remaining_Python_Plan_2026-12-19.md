# ADR-0009: The Remaining Python, Sorted (2026-12-19)

| Field | Value |
| --- | --- |
| Status | **Proposal for the owner.** Nothing is removed or ported by this document. |
| Author | Claude |
| Gate | [ADR-0009](../decisions/architecture-decision-records/ADR-0009-python-deprecation-and-native-tooling.md): B4 cannot close until every Python file in `copland-os/` is ported or pruned (owner, 2026-12-02). Exempt: `.claude/skills/**` (Ghidra and skill scripts). |
| Count | `git ls-files '*.py'` outside `.claude/`: **52 files, 17,279 lines** (`VERIFIED`, 2026-12-19) |
| Method | For each file: its row in the [register](Python_Code_Register.md), the Python files that import it, and the scripts, workflows and Makefile lines that name it (`git grep`, 2026-12-19) |

## 1. Summary

| Group | Files | Lines | What it needs |
| --- | ---: | ---: | --- |
| **A. Prune now** (superseded, closed milestones) | 10 | 2,551 | Removal only. **A2: the owner said yes on 2026-12-19.** (Before: A2 needed the owner's word; her decision 3 of 2026-11-30 kept the B2-S GUI suites until F-23 was dissected; F-23 is cleared). |
| **B. C99 port done; Python reference still imported** | 14 | 7,937 | Cut the last importers, then remove. No new port. |
| **C. Phase 4: the CST harness (`cstd`)** | 7 | 2,800 | Port to C99. `copland_play` already holds the emulator start-up, boot words, the LLNub protocol and the OF console. |
| **D. Phase 5: the driver harnesses** | 6 | 1,818 | Move the checks into Open Firmware Forth and in-guest C. |
| **E. 7.5.5 comparison harness (register: KEEP, GUI automation)** | 9 | 1,614 | **Owner decision (2026-12-19): port to C99.** (The choice was port, or exempt like the Ghidra scripts.) KEEP is neither "ported" nor "pruned", so as written the gate cannot pass with these files present. |
| **F. Small HFS tools (register: PORT)** | 6 | 559 | Short C99 ports on `libcoplandhost` (or POSIX `sh` + hfsutils). Good first tasks. |
| **Total** | **52** | **17,279** | |

So about 61 % of the lines (A + B, 10,488) need no new code at all, only removal in the right order.

## 2. The files

### A. Prune now (2,551 lines)

| File | Lines | Why it can go |
| --- | ---: | --- |
| `build/logs/difftest_probe.py`, `build/logs/difftest_py_driver.py` | 157 | Phase 3 gate evidence (register: RETIRE "with the reference after the Phase 3 gate"; the gate passed 2026-12-16). Remove with `b2s_golden_patcher.py` (B), since they import it. |
| `tests/b2s_stress_env/run_b2s_phase2_stress.py`, `run_b2s_phase3_stress.py`, `run_b2s_standardized_stress.py`, `smoke_verify_env.py` | 1,372 | The B2-S GUI suites. Nothing imports them except each other. Superseded by the CST. **Needs the owner's word.** |
| `tests/regression/run_a3_stress.py`, `run_a4_side_by_side_stress.py`, `run_b2s_pmg3dt_soak.py` | 864 | Alpha and B2-S regressions. `run_a3`/`run_a4` are still imported by `copland_stress_env.py` and the driver harnesses (C, D), so they go after those. |
| `tests/b3_native_reference/run_busprobe_copland.py` | 158 | Its scenarios now run through the comparison harness (E); nothing imports it. |

### B. Python references whose C99 port has passed (7,937 lines)

| File | Lines | C99 replacement | Still imported or named by |
| --- | ---: | --- | --- |
| `tools/image-analysis/b2s_golden_patcher.py` | 3,735 | `goldenpatch`, `enduserpatch` (Phase 3) | `copland_stress_env.py` (C), the gate kit (A), `pef_dump.py`, `patch_finder_menu_title.py`, tests below |
| `tests/unit/test_b2s_golden_patcher.py`, `test_pef_weak_import.py` | 1,915 | The goldenpatch CTests | `make test-unit` |
| `tools/reverse-engineering/patch_finder_fsobj_save.py`, `patch_finder_list_loops.py`, `patch_finder_menu_title.py` + `tests/unit/test_finder_menu_title.py` | 435 | Patch tables inside `goldenpatch` | `b2s_golden_patcher.py` |
| `tools/boot/gossamer_f11_f12_llnub_probe.py` | 231 | `golden_prepatches.c` | `b2s_golden_patcher.py`, `run_b2s_ndrv_autoload.py` (D) |
| `tools/image-analysis/hfs_inject_pef.py` + `tests/unit/test_binary_tools_fixture.py` | 329 | `hfsinject` + its CTest | each other |
| `tools/binary-analysis/elf2pef.py`, `pef_dump.py`, `tools/packaging/make_cfm_app.py` + `tests/unit/test_elf2pef_cfm_abi.py` | 1,292 | `elf2pef`, `pefdump`, `mkcfmapp` (Phase 2) | `make toolchain-eq` (the equivalence reference), `run_cst.py` (C), and the exempt skill script `extract_pef.py`, which must switch to `pefdump` first |

### C. Phase 4: `cstd` (2,800 lines)

`tests/b2s_stress_env/copland_stress_env.py` (1,555), `tests/b3_stress_suite/run_cst.py` (444), `tests/b2s_stress_env/llnub_inspect.py` (204), `tools/screenshots/screenshot_archive.py` (116) and their tests `test_llnub_inspect.py`, `test_cst_host.py`, `test_screenshot_archive.py`.

**Already in C99:** emulator argv and RAM banks, boot words, the TLLNub responder and the OF console (`copland_play`, `libcoplandhost/tllnub.c`, `ofconsole.c`); image building (`hfsinject`, `goldenpatch`).
**To write:** per-run scratch copy and provenance; CST image preparation; the firmware stages CST-01/02; `[CST]` telemetry parsing, verdicts and `cst_report.json`; halt captures (`llnub_inspect`); the CST-15 screen check (frame capture and template match); the screenshot archive. Gate: identical CST verdicts on `pm7500` and `pmg3dt`.

### D. Phase 5: driver harnesses (1,818 lines)

`tests/integration/copland_a2_harness.py` and the five `run_b2s_*` integration harnesses. Today's USB work (2026-12-19) attached `B2S_Drivers` with eight Open Firmware lines from a pre-boot hook, on both `pmg3dt` and `pm7500`; those lines can live in a `.fs` file sent by `copland_play`/`cstd`, and the checks (OHCI probe, MSC node, mount) can be in-guest C like the CST's. This makes Phase 5 smaller than the register expected.

### E. 7.5.5 comparison harness (1,614 lines) — owner decision

`tests/b3_native_reference/compare/machines.py`, `run_compare.py`, `scenarios.py`, `montage_compare.py`; `tools/s755-reference/m68k/mp68.py`, `qmon.py`, `type68.py`; `tools/s755-reference/ppc/macpoint.py`, `menu.py`. They drive three emulators' windows (pointer seeking by template, typing, menu picks) for the A-01…A-10 comparisons and the PPC Testers work. A C99 port is possible (the same `xdotool` and image matching), at roughly the size of `cstd`'s screen code. The alternative is an exemption like the Ghidra scripts.

### F. Small HFS tools (559 lines)

`make_copland_programs_image.py` (161), `import_programs.py` (230), `make_floppy_set.py` (58), `make_update_folder_vol.py` (41), `hfs_thread_check.py` (37), `copy_hfs_tree.py` (32). Each is a short C99 tool on `libcoplandhost`'s HFS reader and writer, or a POSIX `sh` wrapper around hfsutils (the register's own suggestion for `copy_hfs_tree.py`).

## 3. Proposed order

1. **Prune A2 and `run_busprobe_copland.py`** (owner: yes for A2, 2026-12-19).
2. **Port F** (small, independent; Qwen tasks under review).
3. **Phase 4, `cstd`**, in slices with tests: report and telemetry parser first (no emulator), then the session, then the firmware stages, then CST-15's screen check. When its gate passes, remove C, A3 and the importer links in B.
4. **Phase 5**, the driver checks as Forth plus in-guest C; then remove D and `copland_a2_harness.py`.
5. **Remove B**: switch `extract_pef.py` to `pefdump`, end `make toolchain-eq`'s Python comparison (its gate passed 2026-12-11), remove the references and their tests.
6. **E**, as the owner decides.

## 4. Progress

* **2026-12-19, Phase 4 slice 1 (Claude): the verdict.** `libcoplandhost/src/cstverdict.c` ports `run_cst.py`'s `classify()`, `RESULT_RE` and verdict block (pure logic, no I/O). CTest `unit_cstverdict` holds `test_cst_host.py`'s two cases for these functions plus edge cases. Differential check (scratch, `build/b4_defects_20261219/cstd_diff/`) over all **164** past CST runs that kept `result.json` and `cst_report.json`: the classification counts equal the current reference's on **164/164**; results, verdict, missing and failed equal the stored report on **162/164** (`VERIFIED`). The two differences come from older reference code: a 2026-11-30 report written before `firmware_lines` was recorded, and a 2026-12-07 01:20 run from before commit `a51ae01` made an unplanned CST-15 stay SKIP. The Python reference is not removed; the gate for group C is whole CST runs.
* **2026-12-19, Phase 4 slice 2 (Claude): the screenshot archive.** `libcoplandhost/src/shotarchive.c` (POSIX, beside `ofconsole.c`) ports `tools/screenshots/screenshot_archive.py`: same layout, numbering, index columns and CSV quoting, same `flock` on `index.csv` so both can run during the transition. CTest `unit_shotarchive` holds `test_screenshot_archive.py`'s five cases plus quoting and copy checks. Differential check (scratch, `build/b4_defects_20261219/shot_diff/`): 9 cases through both, the returned paths, the file trees and `index.csv` are byte-identical (`VERIFIED`). Not yet wired into a harness; the Python stays until `cstd` captures screenshots itself.

## 5. Decisions for the owner

1. May the B2-S GUI suites (A2) be removed now that F-23 is cleared?
2. The comparison harness (E): port it, or exempt it from the gate?
3. Phase 4 start: this plan's order, with Qwen writing slices under Claude's review?

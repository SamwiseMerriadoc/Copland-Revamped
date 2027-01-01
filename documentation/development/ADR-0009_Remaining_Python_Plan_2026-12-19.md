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
* **2026-12-23, Phase 4 slices 3 and 4 (Claude): the run and the session.** `tools/host/cstd/cstd.c` (POSIX) takes `run_cst.py`'s options and does a whole CST run: run directory, guest build through the existing scripts, image preparation, provenance, firmware stage, boot, telemetry and nub replies, `CST Results` read back, retention, `cst_report.json` and `result.json`. The emulator start-up is now shared with `copland_play` (`libcoplandhost`: `emumachine.c`, pure; `emusession.c`, POSIX); the report writer, JSON writer and Forth and console text handling are `cstreport.c`, `jsonw.c`, `csttext.c`. CTests: `unit_emumachine`, `unit_cstreport`, `unit_cstfiles` and `cstd_*` (whole runs against a fake emulator). Differential checks (scratch, `build/cstd_work/`): DingusPPC command lines equal the Python harness's in 1,152 of 1,152 cases; `copland_play` before and after against the fake emulator gave the same files, bytes typed, replies, log and exit code in all cases; over 264 stored CST runs, rebuilt from `result.json` and fed through the new writers, the differences found are keys older harness versions did not write, what needs slice 5 or `--capture-halts-after` (screen snapshots and the faults and session verdict derived from them, `halt_context`), NUL bytes in 7 result files that the scratch driver could not carry, one hand-reconstructed report and one run from before an unplanned CST-15 stayed SKIP. Live gate (the same day, `pm7500`, `pmg3dt`, `pm7100`): every verdict equalled the last Python run on the same image, except CST-15, which that version did not have. The Python stays.
* **2026-12-23, Phase 4 slice 5 (Claude): the screen.** `cstd` takes the run's screenshots, classifies them (`snapshots`, `fb_faults`, the session classifier's picture verdicts), copies them into `screenshots/` like the Python host and makes the CST-15 alert check (`tools/host/cstd/screenio.c`; `libcoplandhost`: `image.c`, `screen.c`). It uses the same programs as the Python host, `xdotool` and ImageMagick `import`; Pillow is replaced by the C99 PNG and BMP code. `--capture-halts-after` and `--capture-reads` are ported (`nubinspect.c`), because the F-24 and F-25 dissections used them; the expression is a POSIX extended one, not a Python one. CTests: `unit_screen`, `cstd_alert` (a drawn alert in a window on a private Xvfb `:97`), `cstd_capture`. Differential checks (scratch, `build/cstd_work/screen/`): 31,252 stored screenshots give the same size, pixels, class, ratios and alert positions from the C99 code as from Pillow and the Python host; of 17,554 stored snapshot records 17,497 are equal and 57 name a file that a later capture of the same name had overwritten; 72 stored CST-15 records have the same positions and dismissal; 4,000 scripted nub sessions give the same halt context as `llnub_inspect.py`. **Live gate passed 2026-12-23:** full runs with `cstd` on `pm7500`, `pmg3dt` and `pm7100` (`20261223_052559`, `20261223_052602`, `20261223_052637`): all PASS, every one of the 43 results as in the Python host's batch 12 runs, and in CST-15 the alert was found and dismissed on each. Not run live: a halt capture and the F12 path. Open: removing the Python host.
* **2026-12-23, group F done (Claude).** `tools/scripts/hfs_sets.sh` (POSIX `sh` + hfsutils; subcommands `copy-tree`, `programs`, `import`, `floppy-set`, `update-volume`) replaces five of the six files (which stay in the tree until the owner approves their removal); `hfs_thread_check.py` needs no successor, because `hfscheck` already reports file thread records without their file (it reads the first HFS partition only). Differential check on copies of the local images, with the clock held fixed: all five subcommands write images byte-identical to the Python's (`VERIFIED`; the import log differs only in lines for files without type and creator). CTest `unit_hfs_sets` runs on synthetic volumes. No Python file was removed; `make_play_package.sh --testers` no longer needs Python.
* **2026-12-23, group E slices 1 and 2 (Claude): the comparison harness on the Copland machines.** `tools/host/cmprun/` (POSIX) takes `run_compare.py`'s options and runs A-01 to A-10 and the X scenarios on `copland_*` machines, with the same run folders, log lines, exit codes and `result.json` keys; `cmprun montage` replaces `montage_compare.py`. The recipes are data (`tests/b3_native_reference/compare/scenarios.txt`); parser and verdict are pure (`libcoplandhost`: `cmpscen.c`, `cmpverdict.c`). `cstd`'s screen and emulator start-up code moved into the library (`screenio.c`, `emuboot.c`) so both use it. Differential checks (scratch): the expanded step lists equal `scenarios.py`'s, 729 of 729 lines; `--verdict-only` equals `run_compare.py --verdict-only` in lines and exit status on 1,013 of 1,013 stored runs (11 X-1CW and X-2CW runs of 2026-12-19 and 12-20 differ from what their `result.json` holds, in both alike). CTests `cmprun_*` (whole runs against a fake emulator). Not yet run with a real emulator. Not ported: `ref68k` and `refppc` (slice 3), `--copland-overrides`. The Python stays and is still what gate scripts call.
* **2026-12-23, group E slice 3 (Claude): the System 7.5.5 references.** `tools/host/cmprun/ref.c` ports `Ref68K` and `RefPPC` with `mp68.py`, `qmon.py`, `type68.py`, `macpoint.py` and `menu.py` (`cmprun point`, `cmprun menu`). The machines' shell scripts are still used where they call no Python; the 68K keys, screenshots and settling are done in C99 because `k68.sh`, `snap.sh` and `settle.sh` call `qmon.py`. One change: `stop.sh` runs only when the same process ran `boot.sh`, because it would end another run's emulator. CTests `cmpref_*` (made-up scripts and monitor socket; the pointer against a window on a private Xvfb). Not yet run against either reference machine. With all three slices in place the Python harness can be retired after the live gates.
* **2026-12-23, group D planned (Claude).** [Per check](ADR-0009_Phase5_Driver_Checks_Plan_2026-12-23.md); first in-guest check built (`tests/launch_probe/`, not yet run). The six files stay.

## 5. Decisions for the owner

1. May the B2-S GUI suites (A2) be removed now that F-23 is cleared?
2. The comparison harness (E): port it, or exempt it from the gate?
3. Phase 4 start: this plan's order, with Qwen writing slices under Claude's review?

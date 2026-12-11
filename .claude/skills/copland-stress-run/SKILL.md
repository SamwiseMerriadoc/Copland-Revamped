---
name: copland-stress-run
description: Launch and interpret Copland D11E4 emulator test runs on DingusPPC — the B3 Copland Stress Suite (CST-01..15, run_cst.py) and the B2-S stress batteries (STRESS-01..13) — on pm7500 (Power Mac 7500, OF 1.0.5), pmg3dt (Beige G3, OF 2.0f1) and pm7100 (Power Mac 7100/80, no OF) with the correct golden image, then read verdicts, LLNub events and screenshots. Use whenever the user asks to run, re-run, reproduce or verify a test, stress case, CST item or F-series failure on either machine, check whether a fix holds, compare machines, or read a run directory / result.json / cst_report.json — even if they only say "run it on all current builds" (= all three machines), "run it on both machines" or "does it still crash".
---

# Copland stress and CST runs

Runs boot a scratch copy of a golden disk image in DingusPPC on Xvfb `:45`, drive the guest, and
talk to the D11E4 low-level debugger nub (TLLNub) over the emulated serial port. Each run gets its
own directory, NVRAM, socket and scratch image, so runs never contaminate each other or the golden
images (Rule 15: goldens are only ever copied, never written).

Run everything from the workspace root or `copland-os/`; paths below are relative to `copland-os/`.

## Pick the image for the machine

Booting the wrong image is the most common invalid run: the pm7500 image on pmg3dt ends in
`IO System startup failure` (run `20261130_173559`). Use:

| Suite | pm7500 | pmg3dt | pm7100 |
|---|---|---|---|
| B3 CST (`run_cst.py`, defaults built in) | `assets/disk-images/copland_b3_piedmont_256mb_pm7500.img` | `assets/disk-images/copland_b3_piedmont_256mb_gossamer.img` | `assets/disk-images/copland_b3_piedmont_256mb_pm7100.img` |
| B2-S stress (default) | `assets/disk-images/copland_b2s_256mb_ram256_tm_qd_copy_wm_navfix.img` | `assets/disk-images/copland_b2s_256mb_gossamer.img` (auto-selected for pmg3dt since 2026-11-30) | none (B2-S closed before the 7100 was added; untested there) |
| B2-S stress on B3 images | pass the B3 image with `--golden-img` | same | the 7100 image is the default |

If a golden is missing, it is rebuilt with `tools/image-analysis/b2s_golden_patcher.py` (see
`tests/b2s_stress_env/README.md`, "Local Setup") — never patch an existing golden in place.
The pm7100 image is not a patcher output: it is derived from the current pm7500 golden by
`bash build/pm7100_tools/build_pm7100.sh <pm7500 golden> assets/disk-images/copland_b3_piedmont_256mb_pm7100.img`
(local, Apple-derived inputs, never committed). Rebuild it whenever the pm7500 golden is promoted.

**"All current builds" means pm7500, pmg3dt and pm7100.** When the owner asks for a run "on all
current builds", run all three, chained one after another in one background command, and report
each machine separately. The batch passes only if every machine passes. The list lives in
`documentation/testing/CST_Suite_Specification.md` §3.1; machines added there join the batch.

## Commands

```bash
# B3 Copland Stress Suite: CST-01/02 (Open Firmware Forth) + CST-03..15 (CST Runner app)
python3 tests/b3_stress_suite/run_cst.py --machine pm7500
python3 tests/b3_stress_suite/run_cst.py --machine pmg3dt --only 15        # single in-guest test
python3 tests/b3_stress_suite/run_cst.py --machine pm7100   # no Open Firmware: CST-01/02 reported N/A
#   pm7100 --ram-mb is the SIMM total, 64 or 128 (default 128 = 64+64; 8 MB on the board is added)
#   --no-firmware skips CST-01/02; --no-build reuses build/cst/CSTRunner.bin; --timeout (s, 1200)

# B2-S batteries (all share --machine --golden-img --ram-mb --nvram-seed --desktop-wait
#                 --auto-continue-llnub --decline-task-exceptions)
python3 tests/b2s_stress_env/run_b2s_standardized_stress.py --tests 1,3 --machine pm7500   # STRESS-01..06
python3 tests/b2s_stress_env/run_b2s_phase2_stress.py --tests 7 --machine pmg3dt           # STRESS-07..10
python3 tests/b2s_stress_env/run_b2s_phase3_stress.py --tests 11,12,13                     # STRESS-11..13
python3 tests/b2s_stress_env/smoke_verify_env.py                                            # environment check
```

Runs take minutes (a full CST run is ~17 min when CST-15 hangs the runner until timeout). Start
them with `run_in_background` and wait for the completion notification instead of polling.
**Run one emulator session at a time.** Concurrent sessions share Xvfb `:45`, the screenshot
fallback file `/tmp/frame.bmp` (hard-coded in DingusPPC) and second-resolution run-directory names.
On 2026-11-30 this produced two invalid runs: two runs started in the same second shared
`20261130_181429`, and an `import` screenshot hung the X server for about 20 minutes, ending CST
run `20261130_184951` before it wrote `cst_report.json`. To run several, chain them in one
background command (`for m in pm7500 pmg3dt pm7100; do …; done`).

Triage a PrintfMsg/assert to its caller with `--capture-assert-context 'REGEX'` (with
`--auto-continue-llnub`). It reads registers, the back chain and symbols over the nub before
Continue and stores them as `assert_context` on the event (see `tests/b2s_stress_env/llnub_inspect.py`).
Messages already triaged as benign (`KNOWN_BENIGN_PRINTF` in `copland_stress_env.py`) are
recorded with `known_benign` but not counted; `--count-known-benign-asserts` counts them again.

Flags that change semantics — choose deliberately and record which you used:
- `--auto-continue-llnub`: answers `0x0451` PrintfMsg/DebugStr halts with Continue (op 105) so the
  run proceeds past asserts; without it a DebugStr leaves the task halted (strict mode).
- `--decline-task-exceptions`: answers first-chance `0x044d` TaskHalted with a "debugger declined"
  reply so the task's own handler runs. CST always does this. Apple's own debugger instead sends
  op 105 with final W=1 ("Propagate Exception"); the owner decided to switch the harness to that
  during the F-23 harness work — until then, note the mechanism in findings.

## Where results land

`build/b2s_stress_env/runs/<YYYYMMDD_HHMMSS>_<run name>/`:
- `result.json` — `machine`, `cpu`, `ram_mb`, `golden_img`, `provenance`, `verdict`, `fault_count`,
  `faults`, `events` (every TLLNub notification), `snapshots`, `fb_faults`, `probe`.
  In a CST run (since 2026-12-10) `verdict` is the CST verdict (`verdict_source: cst_report.json`);
  the B2-S classifier's own result, which counts the suite's deliberate exceptions as faults, is kept
  as `session_classifier_verdict`. CST runs before 2026-12-10 still show that classifier result
  (often `FATAL_EXCEPTION`) as `verdict`: for them, only `cst_report.json` decides.
- `provenance` (since 2026-12-10; also in `cst_report.json` and the compare harness's `result.json`)
  — SHA-256 of the disk image, ROM, `dingusppc` binary and `dingusppc_copland.patch`, plus git
  commit/branch/dirty. In `cst_report.json`, `source_image_sha256` is the image under test
  (`image_sha256` is the prepared copy with CST Runner installed).
- `cst_report.json` (CST only) — per-test `PASS/FAIL/SKIP` with detail, `missing`, overall
  `verdict`, and the guest's `CST Results` file read back from the scratch image.
- `dingusppc.log`, `screenshots/` (also auto-copied to `screenshots/<date>/<run>_<machine>/` with a
  row in `screenshots/index.csv`).
- Phase summaries: `build/b2s_stress_env/runs/stress_phase*_summary_*.json`.
- Run retention (2026-12-11; `documentation/testing/test-strategy.md` item 7): the post-run disk is deleted on
  PASS and kept as `scratch.img.zst` on FAIL/INVALID (`zstd -d --long=27`; `run_cst.py --keep-disk`,
  `run_compare.py --keep-disks`); source images are deleted (SHA-256 recorded). Older runs: disk images and
  any `dingusppc.log` over 20 MB live in `build/b2s_stress_env/runs_archive/<day>_<kind>.tar.zst` (comparison
  sources: `build/compare/runs_archive/`); the run's `ARCHIVED.txt` lists them with the restore command and
  `<batch>.manifest.tsv` holds their SHA-256. `make pack-runs` packs runs >= 3 days old (not during a run).

## Reading a run (Rule 14)

Keep debug output separate from real faults:

| Notification | Meaning | Counts as |
|---|---|---|
| `0x0451` PrintfMsg | DebugStr / DebugAssert text (`LLDebugStr`) | `DEBUG_ASSERT_HALT` only if nothing worse |
| `0x044d` TaskHalted | task exception (decode type, PC, task) | `FATAL_EXCEPTION` |
| `0x044c` TaskCreated | a task started — **not a fault** | nothing |
| `0xFFFE` (harness) | emulator stopped reading serial | `SERIAL_SEND_TIMEOUT` |

Verdict order: `FATAL_EXCEPTION` > `DEBUG_ASSERT_HALT` > `SERIAL_SEND_TIMEOUT` > framebuffer halts
(`SAD_MAC_HALT`, `BLACK_SCREEN_HALT`, `WHITE_SCREEN_HALT`, `FRAMEBUFFER_FREEZE`,
`NO_MENU_BAR_STALL`) > `SURVIVED`. Always look at the last screenshot too — a "SURVIVED" with a
white screen deserves a second look.

Nub protocol facts that bite (VERIFIED, see
`documentation/research/findings/Power_Mac_Debugger_2.1d13_Host_Protocol.md`): ACK (type 2) each
guest sequence number exactly once on DingusPPC — a duplicate ACK fails the next transaction
(−27130) and shows up as an endless `kTrapException` / `0xC0005D60` loop. That loop is a harness
artifact, not an OS failure.

## Reporting

State machine, image (with SHA-256 prefix), RAM, CPU, flags, run directory name and the exact log
lines or event fields behind each claim. Never infer a pass from a missing failure — "no
`SUITE END`" or a timeout is its own outcome. For failures, hand off to the `f-series-deep-dive`
skill once the failure is dissected or cleared; ask the owner before assigning a new F-number.
Classify claims VERIFIED / STRONGLY SUPPORTED / HYPOTHESIS / UNKNOWN / DISPROVEN.

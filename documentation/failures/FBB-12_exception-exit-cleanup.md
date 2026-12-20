# Copland D11E4 Beta B4 "Appalachia" — Failure FBB-12 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-FBB12-REPORT`  
**Date:** 2026-12-15  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) under DingusPPC, 128 MB (corrected 2026-12-15: every FBB-12 run's `result.json` has `ram_mb` 128; this header said 256 MB). The defect is in machine-independent R1 code (`68kExceptionVectors`), so it is expected on `pmg3dt` and `pm7100` as well (`STRONGLY SUPPORTED`, not run there).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), Blue Box (68K runtime). Evidence image: copies of the B4 programs image `build/compare/b4/copland_b4_programs_pm7500.img` (`a52c94dd…`) with a trace build of `68kExceptionVectors` injected (`hfsinject`); the image itself was not changed.  
**Status:** **FAILURE FBB-12 DISSECTED, FIXED IN SOURCE, AND PROMOTED (`VERIFIED`)** — fix commits `c821ee0` + follow-up `3a64c89` on `feat/f22-b2s-ndrv-live` (pushed to Copland-Revamped); the owner gave the number on 2026-12-15. Promoted 2026-12-16 (owner-delegated decision #3, [`delegated-decisions-2026-12-16.md`](../archive/agent-records/delegated-decisions-2026-12-16.md)): the follow-up build is now the canonical `68kExceptionVectors.pef` (`fef2a8cd…`, 23,072 B; was `e9faf417…`), its hash is updated in both image builders, and the goldens carry the fix: `pm7500` `02ecfbb1…`, Gossamer `fae4d579…`, `pm7100` `db42664a…` (rebuilt from the staged `pm7500`; the local 7100 builder stamps 6 date bytes and is not bit-reproducible). The C `goldenpatch` reproduces the staged `pm7500` and Gossamer byte for byte (`build/logs/promotion_gate_20261216.log`, `GATE_EXIT=0`). Evidence: full CST PASS on all current builds (`20261216_084918`, `20261216_085335`, `20261216_085757`; 0 unexpected), A-05 ×2 PASS (`20261216_090211`), A-01 PASS (`20261216_090715`), post-pin `make check` PASS (`build/logs/make_check_promotion_20261216.log`; 26/26, `EXIT=0`); §4.1. Previous goldens kept as `*.pre_fbb12.img`.

**Failure-series note:** FBB-12 belongs to the FBB sub-series (68K-runtime failures) of the Beta F-Series. It was not found by a failing test: the full code review of 2026-12-15 (`CODE_REVIEW_2026-12-15.md`, a local report outside the repository, finding C1) found it in the source and a trace build confirmed it. It is the first FBB number of Beta B4.

---

## 1. Executive Summary

**Symptom (`VERIFIED`, trace evidence; no user-visible failure observed).** When a classic program dies by a 68K exception, R1's exception exit (`BlueBox68KExceptionExit`) should run four cleanup steps once for that program before ending it:
- `MarkReleasedStackForWindows()` (FBB-11);
- `HideApplicationLayer()` (FBB-6);
- `DisposeProcessGXClients()` (D13);
- `ForgetProcessWindows()` (FBB-4 cache).

In a boot where BusErrProbe crashes twice, the first crash ran all four, but **the second crash ran none of them**: trace line `EXF exc pid 1000c inst 12ebe94 started 1 err 1`, with no `hide` line after it (run `20261215_055458`). The program still ended with the right alert ("…unexpectedly quit, because an error of type 1 occurred") and the Finder stayed up, because `ExitTask` runs either way.

**Cause (`VERIFIED`).** The once-guards were plain statics:
- `static volatile int gExceptionExitStarted` in the exception exit;
- `static volatile int hidden` in `HideApplicationLayer`.

Their comments assumed one library instance per program ("CFM gives every classic application its own instance"). That holds for the ExitToShell hook. It does **not** hold for the exception exit. The 68K exception vectors in shared low memory are installed by the first instance only: the Blue Box's own, kernel process `10004`, the only instance that sees vector 2 = `0xFFFFFFFF` at init. So every program's exception exit runs on that instance's data (`inst 12ebe94` for every exception exit, whatever process crashed). The first exception exit of a boot set both flags for good, and every later exception exit in the same boot skipped its cleanup.

**Fix (`VERIFIED`; committed and promoted 2026-12-16, §4.1).** Both guards became an `ExitProcessSet`: 8 slots of kernel process IDs, oldest reused. `FirstTimeForProcess()` returns 1 the first time a given process asks, and 0 after that. The cleanup and the layer hide now run once per process, whichever instance runs them. A nested exception inside a process's own cleanup still goes straight to `ExitTask`, as before. Re-test: in the same two-crash boot, both exits now show `first 1` followed by `hide` (run `20261215_060351`). Normal quits are unchanged (run `20261215_060842`). `make check` passes.

**Still `UNKNOWN`/open:** the user-visible damage the defect could do to a program that has windows or GX clients and crashes second in a boot (§2.5) was reasoned from the code, not observed; the suggested two-crash test with a program that has windows (§5) is still open. Promotion and the CST on all current builds were done 2026-12-16 (owner-delegated decision #3; §4.1); the fix commits were made at the owner's request on 2026-12-15.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Method: a trace build of R1 (`VERIFIED`)
- **Source:** a scratch copy of `source/copland/system/blue_box_68k_exception_vectors.c` at `HEAD` `8dc6ced` (`build/review_exitflag/bbv_trace.c`). It adds `dprintf(0, fmt, …)` traces, imported from `Debugger` in a scratch manifest (`bbv_trace.json`; the FBB-6 `FBB6_TRACE` method). The traces fire at:
  - library init (`EXF init`: kernel process ID, the address of `&gExceptionExitStarted` as an instance marker, and the bus-error vector at low memory `0x08`);
  - ExitToShell hook install (`EXF hook`);
  - `HideApplicationLayer` after its guard (`EXF hide`, with the old `hidden` value);
  - the exception exit (`EXF exc`, with `started` before the test).
- **Build:** project flags (`-mcpu=601 -O2 -std=c99 -Wall -Wextra -Werror …`) and the C99 `elf2pef`; the trace PEF is 23,088 B (`16a8458c…`). It was injected with `hfsinject` into a copy of the B4 programs image. The copy's original `68kExceptionVectors` data fork is 22,672 B, the canonical size; that it is the canonical `e9faf417…` is `STRONGLY SUPPORTED` (the size matches; its hash was not taken).
- **Runs:** `run_compare.py --machine copland_pm7500`, one emulator at a time, under the memory gate. The nub `PrintfMsg` events are in each stress session's `result.json`.
- **A-05 twice:** the A-05 recipe (BusErrProbe, deliberate bus error) was doubled in memory (scratch driver `a05_twice.py`), giving two crashes in one boot.

### 2.2 Which instance runs what (`VERIFIED`, runs `20261215_055104` and `20261215_055458`)
- Each process that loads the library gets its own instance: `10004` at `12ebe94`, `10008` at `2219e94`, `10009` at `250fe94`, then one per launched program (`1000a`, `1000b`, `1000c`; addresses are reused after a program quits, e.g. `384fe94`).
- Only `10004` sees vector 2 = `ffffffff` at init. Every later instance sees it already pointing into the first instance's data (`12eb754` in the trace build, `12eb734` in the fixed trace build). So the vectors belong to the Blue Box instance.
- The ExitToShell hook is installed in each program's own instance (`EXF hook pid 1000a inst 384fe94 hook 0 …`), so a normal quit runs in the program's own instance.
- Every exception exit runs in the Blue Box instance:

  ```
  116.33 EXF exc pid 1000b inst 12ebe94 started 0 err 1
  116.36 EXF hide pid 1000b inst 12ebe94 hidden 0
  200.56 EXF exc pid 1000c inst 12ebe94 started 1 err 1
  ```
  (run `20261215_055458`, stress session `20261215_055459_cmp_20261215_055458_A-05_copland_pm7500`; times in seconds from boot)

- The second exception exit, from a different process (`1000c`), finds `started 1` and skips its cleanup; no `hide` follows. The exception path's `hidden` flag is the Blue Box instance's too, so it was also already set.

### 2.3 Normal quits are per program (`DISPROVEN` for that path)
The review's first reading was that all of C1 might apply to normal quits as well. A-01 TattleTech (run `20261215_055104`, 0 task halts) shows each quitting process hiding its layer in its own instance, with `hidden 0` each time:
- `1000a` at 86.64 s;
- `1000b` at 137.1 s;
- `1000c` at 188.77 s.

So FBB-12 is limited to the exception exit.

### 2.4 Why the guard existed (`VERIFIED`, source history)
Both plain guards entered the repository in commit `81e4cb4` (2026-12-06), which promoted the FBB-6 work of 2026-12-05:
- `hidden` came with `HideApplicationLayer` (FBB-6 option A);
- `gExceptionExitStarted` came with the GX cleanup at the exception exit (owner, 2026-12-05).

Its purpose, which the fix keeps: if the cleanup itself takes a second 68K exception, the nested exit must go straight to `ExitTask` instead of re-entering the cleanup. FBB-11 (2026-12-08) later added `MarkReleasedStackForWindows()` under the same guard.

Whether any earlier test run had two exception exits in one boot is `UNKNOWN`; none was reported, and no scenario before this one crashed two programs in one boot on purpose.

### 2.5 What a skipped cleanup would do (`STRONGLY SUPPORTED` from the code; not observed)
For a program that crashes after another program has already crashed in the same boot:
- **No `HideApplicationLayer`:** its windows are still shown when D11E4's `TERM_Windows` disposes the layer. That is the FBB-6 TattleTech quit-time crash chain (activation → `ActivatePalette` → `_eLocalToGlobal` through the dying A5).
- **No `MarkReleasedStackForWindows`:** windows whose records live on the dead 68K stack are walked. That is the FBB-11 `−2,418` fault chain.
- **No `DisposeProcessGXClients`:** its QuickDraw GX clients leak ("not disposed").
- **No `ForgetProcessWindows`:** its `gWindowsCache` entry stays until the 8-slot ring reuses it. Whether a stale entry can be hit (kernel process ID reuse) is `UNKNOWN`.

BusErrProbe has no layer of its own on screen and no GX client. The two-crash screenshots are pixel-identical before and after the fix (§4), so this run could not show the damage. A two-crash test with a program that has windows, such as a TattleTech exception exit after a BusErrProbe crash, has not been run.

### 2.6 Hypotheses ruled out
- **"The once-flag is per program, as the comment says" — `DISPROVEN`** for the exception path (§2.2). It is true for the ExitToShell hook (§2.3).
- **"The second crash is not reaching R1 at all" — `DISPROVEN`:** the second `EXF exc` line is there, from `1000c`, and the alert is the R1 exit's type-1 alert.

## 3. Code, Shim, or Patch Changes

All changes are in `source/copland/system/blue_box_68k_exception_vectors.c` (`git diff --stat` against `8dc6ced`: 35 insertions, 13 deletions). There are no binary patches and no manifest change.

| Where (current lines) | Before (`HEAD` `8dc6ced`) | After |
| --- | --- | --- |
| 40 | — | `extern uint32_t CurrentKernelProcessID(void);` moved here from two later declarations (old lines 756 and 1382, removed) |
| 89–115 | `static volatile int gExceptionExitStarted;` (line 91) with a comment saying it is per application | `kExitProcessSlots = 8`, `typedef struct ExitProcessSet { uint32_t process[8]; uint32_t next; }`, `FirstTimeForProcess(volatile ExitProcessSet *)`, `static volatile ExitProcessSet gExceptionExitProcesses;`. The comment records the mechanism and the trace runs. |
| 126 | `if (!gExceptionExitStarted) { gExceptionExitStarted = 1; …` (lines 102–103) | `if (FirstTimeForProcess(&gExceptionExitProcesses)) { …` |
| 1550–1557 | `static volatile int hidden;   /* per context: CFM gives every classic application its own instance */` (line 1531), `if (hidden) return; hidden = 1;` | `static volatile ExitProcessSet hidden; if (!FirstTimeForProcess(&hidden)) return;` with a comment on why |
| 1547–1548 (header comment of `HideApplicationLayer`) | "Once per context" | "Once per process (FBB-12 …)" |

**`FirstTimeForProcess`:**
- It keys on `CurrentKernelProcessID()`. Process ID 0 is stored as `0xFFFFFFFF`, so it can never match a free slot (not seen in practice).
- It scans the 8 slots. If the process is already there, it returns 0. Otherwise it stores the process at `next++ % 8` and returns 1.
- It does not lock. The exception exit runs on the crashing program's task, and two simultaneous exception exits in the single Blue Box are not expected (`HYPOTHESIS`, as for the old flag).

**Why two sets instead of one:** the ExitToShell hook calls `HideApplicationLayer` in the program's own instance. The exception exit calls it in the Blue Box instance. Each instance has its own `hidden` set, which is right: a process takes only one of the two paths.

**Sizes:**
- `68kExceptionVectors` build: 22,672 B (canonical `e9faf417…`; code 9,968 B, data 10,512 B) → 23,040 B (code 10,272 B, data 10,576 B): code +304 B, data +64 B (two 36-byte sets in place of two 4-byte `int`s).
- `make pef` output: `build/pef/68kExceptionVectors.pef` `1772b0c2…`; `elf2pef` embeds a timestamp, so compare code, not hashes.
- The FBB-12 comment-only edits after the re-test do not change the generated code. The `objdump -d` output is identical to the re-tested build (`fbb12.o` vs `fixed.o`).

**Changed at the promotion (2026-12-16, owner-delegated decision #3):**
- the canonical PEF `config/pef/canonical/68kExceptionVectors.pef` was replaced with the follow-up build (`fef2a8cd…`, 23,072 B; was `e9faf417…`);
- `config/pef/canonical/README.md` (the vectors row);
- `CANONICAL_68K_VECTORS_SHA256`, in `tools/image-analysis/b2s_golden_patcher.py:1066` and `tools/host/goldenpatch/goldenpatch.c:196–197`;
- the goldens: `pm7500` `02ecfbb1…`, Gossamer `fae4d579…`, `pm7100` `db42664a…` (previous images kept as `*.pre_fbb12.img`);
- the golden pin of `unit_goldenpatch_partial_cleanup` (`tests/unit/test_goldenpatch_partial_cleanup.c`, `PM7500_GOLDEN_SHA256` → `02ecfbb1…`).

The pin's provenance: the staged build log `build/logs/staging_py_pm7500_20261216.log` records the installed PEF as `pef_sha256: fef2a8cd…` (`VERIFIED`), and the post-pin `make check` toolchain equivalence reports `config/pef/canonical/68kExceptionVectors.pef = C build of config/pef/blue_box_68k_exception_vectors.json (timestamp masked)` (`VERIFIED`; `build/logs/make_check_promotion_20261216.log`).

### 3.1 Follow-up: entries removed once the exit is complete (owner decision, 2026-12-15)

The supervising review of `c821ee0` found that nothing ever removed a process from either set. In the Blue Box instance both sets live for the whole boot. If a later program were given the ID of a process that had already crashed, `FirstTimeForProcess` would return 0 and that program's crash would skip its cleanup: the FBB-12 failure again, only rarer. Whether kernel process IDs are ever reused is `UNKNOWN`. The traces show them rising within one boot (`10004`, `10008`, `10009`, then `1000a`, `1000b`, `1000c` for the launched programs, while instance addresses *were* reused), so reuse in a short session is unlikely (`STRONGLY SUPPORTED`), but nothing rules it out over a long one. The owner chose to close the gap before pushing.

| Lines (follow-up) | Change |
| --- | --- |
| `ExitProcessKey()` (new) | The `0 → 0xFFFFFFFF` key rule, shared by both helpers. |
| `FirstTimeForProcess` | Takes the first free slot before falling back to round-robin reuse, so a freed slot is used first. |
| `ForgetExitProcess()` (new) | Clears the current process's slot in a set. |
| `gHiddenProcesses` (new file-scope set) | Was `HideApplicationLayer`'s function-local `hidden`; it moved to file scope so the exception exit can clear it. Still one set per instance, as before. |
| `BlueBox68KExceptionExit` | After `ForgetProcessWindows()`, the last cleanup step, it calls `ForgetExitProcess` on `gHiddenProcesses` and `gExceptionExitProcesses`, then `ExitTask` as before. |

**Why the removal comes last:** the set's other job is to send a nested exception *during* the cleanup straight to `ExitTask`. Because the entry is removed only after the last cleanup step, a nested exception still finds it. Between the removal and `ExitTask` there is no 68K code left to fault. The compiled order was checked in the `make check` build's object file (`objdump -dr`): `DisposeProcessGXClients`, the inlined `ForgetProcessWindows`, two `ForgetExitProcess` calls, then `ExitTask`.

**The ExitToShell path is not changed.** There the set belongs to the program's own instance, which CFM discards when the program quits, so nothing stale can survive into a later program.

## 4. Verification Matrix

All runs: `pm7500`, 128 MB (`result.json` `ram_mb`; corrected from 256 MB), `run_compare.py`, copy of `copland_b4_programs_pm7500.img` (`a52c94dd…`) with the named R1 build injected, memory gate passed (available ≥ 3 GB before each boot), one emulator at a time. The stress environment's raw session verdicts (`DEBUG_ASSERT_HALT` for A-01 from known asserts, `FATAL_EXCEPTION` for A-05 from the deliberate bus errors) are not the comparison verdict; the comparison verdict is the program verdict below.

| Run (compare / stress session) | R1 build | Scenario | Log signature | Screenshots (`build/compare/runs/<run>/screenshots/`) | Verdict |
| --- | --- | --- | --- | --- | --- |
| `20261215_055104` / `20261215_055104_cmp_…A-01_02…` | trace of `HEAD` (`16a8458c…`) | A-01 TattleTech, launch + quit ×2 | three `EXF hide … hidden 0` (`1000a`, `1000b`, `1000c`), each in its own instance; 0 task halts | `tt_a01_*`, `tt_a02_*` | **PASS**; normal quit per program (§2.3) |
| `20261215_055458` / `20261215_055459_cmp_…A-05…` | trace of `HEAD` | A-05 BusErrProbe ×2 in one boot | `exc pid 1000b … started 0` + `hide`; **`exc pid 1000c … started 1`, no `hide`**; 10 task halts (`0x044d`, deliberate) | `bep_bep_alert.png`, `bep_bep_alert2.png`, `bep_bep_after_ok2.png` | **PASS** (alerts, Finder alive), **defect shown** |
| `20261215_060351` / `20261215_060352_cmp_…A-05…` | trace of the fix (`198ead37…`, 23,296 B) | A-05 BusErrProbe ×2 in one boot | `exc pid 1000b … first 1` + `hide pid 1000b`; **`exc pid 1000c … first 1` + `hide pid 1000c`**; 10 task halts, as before | same six names; each PNG has the same SHA-256 as in `20261215_055458` (`alert2` `7bc1b1a8…`, `after_ok2` `256d73d0…`) | **PASS, fixed** |
| `20261215_060842` / `20261215_060842_cmp_…A-01_02…` | trace of the fix | A-01 TattleTech | `hide pid 1000a`, `hide pid 1000b`, each in its own instance; 0 task halts | `tt_a01_closed.png` shows TattleTech still open (first Cmd-Q did not take) | **PASS**; normal quit unchanged |
| `make check` (log `build/review_exitflag/make_check_fix.log`) | fixed source | build, CTest, toolchain equivalence, link check | `100% tests passed, 0 tests failed out of 17`; `equivalence: 16 identical, 0 different`; `0 broken relative links`; expected `NOTE` that the canonical `68kExceptionVectors.pef` differs from today's build | — | **PASS** |

- **TattleTech quit once in `20261215_060842` (`STRONGLY SUPPORTED`: harness timing, not the fix).** The first Cmd-Q went to TattleTech while its splash screen was up (`tt_a01_launch.png`) and did not quit it; `tt_a01_closed.png` shows the program still open. The second launch step found it running, and the second Cmd-Q quit it (`hide pid 1000b` at 185.41 s). A Cmd-Q that does not take is handled before any quit code runs, so the fix cannot affect it. The pre-fix run quit twice. How often this timing miss happens is `UNKNOWN`. The A-01 regression at promotion will show it again if it recurs.
- **Follow-up (§3.1), `make check` — CORRECTED:** log `build/logs/make_check_fbb12_followup_20261215.log` (25/25 CTest, `MAKE_CHECK_RC=0`). The run used `BUILD_DIR=build/claude_fbb12`, but every `config/pef/*.json` manifest hardcodes `"elf": "build/pef/<name>.ppc.o"`. So `elf2pef` packaged the **stale pre-follow-up object** from `build/pef/`, and that log's `68kExceptionVectors.pef` line (23,040 B) and its toolchain-equivalence result are for `c821ee0`'s code, not the follow-up (`VERIFIED` by Strata three ways: the pre-fix object + the same `elf2pef` gives exactly 23,040 B; a clean `git archive 3a64c89` build gives 23,072 B; the two `elf2pef` binaries are byte-identical). The `objdump -dr` call-order check in §3.1 was run on the correct object (`build/claude_fbb12/pef/…ppc.o`) and stands. **True follow-up build:** 23,072 B (code 10,304 B, 27 HA / 32 LO TOC relocations), sha256 `2cece964…`. The working-tree `make check` of 11:10 (`build/logs/make_check_fileno_fix_20261215.log`, default `build/pef/`) covers the follow-up code: 25/25. Open follow-up: a `BUILD_DIR` override must also redirect the manifests' `elf` paths.
- **Follow-up (§3.1) emulator re-test (Strata, 2026-12-15):** PEF from a clean `git archive 3a64c89` (23,072 B, `2cece964…`), injected with the tree's `hfsinject` into a copy of `copland_b4_programs_pm7500.img` (`a52c94dd…` → `48848d74…`, data fork 22,672 → 23,072 B, resource fork untouched); `pm7500`, 128 MB, memory gate passed (`available 3899 MB` before A-05).
  - `20261215_111140` A-05 BusErrProbe ×2 in one boot: **PASS**; all 7 screenshots byte-identical (SHA-256) to the fixed run `20261215_060351` (`bep_alert2` `7bc1b1a8…`, `bep_after_ok2` `256d73d0…`); probe log sequence identical (addresses differ only as plain vs trace build).
  - `20261215_112948` A-01 TattleTech launch and quit ×2: **PASS**.
  - An earlier A-01_02 session, `20261215_111817`, ran the ClarisWorks and HyperCard steps and has no `result.json`; it is not counted.
- **Not run at fix time (run later, at the promotion):** `pmg3dt`, `pm7100` and the CST — all PASS on the staged images 2026-12-16 (§4.1). **Still not run:** a two-crash test with a program that has windows (§2.5).

### 4.1 Promotion verification (2026-12-16, owner-delegated decision #3)

The owner delegated the promotion decision to the supervisor for 2026-12-16 ([`delegated-decisions-2026-12-16.md`](../archive/agent-records/delegated-decisions-2026-12-16.md), decision #3, with the conditions of decision #2). Every gate below ran on this working tree before the goldens were written.

| Step | Evidence | Verdict |
| --- | --- | --- |
| PIN provenance | `build/logs/staging_py_pm7500_20261216.log` records the installed `68kExceptionVectors` PEF as `pef_sha256: fef2a8cd…` (23,072 B); fix commits `c821ee0` + `3a64c89` are ancestors of `HEAD`; `source/copland/system/blue_box_68k_exception_vectors.c` and its manifest clean | **PASS** |
| Staged-vs-golden diff | `build/logs/staged_vs_golden_hfsdiff_20261216.log`: the staged images differ from the then-goldens only in the `68kExceptionVectors` data fork and its catalog length field | **PASS** |
| C/Python parity gate (decision #2 condition) | `build/logs/promotion_gate_20261216.log`: the C `goldenpatch` (pinned canonical `fef2a8cd…`) rebuilds `pm7500` (`FINAL 02ecfbb1…`) and Gossamer (`FINAL fae4d579…`); both `cmp` equal the staged Python builds; `GATE_EXIT=0` | **PASS** |
| Full CST on all current builds (staged images) | `20261216_084918` (`pm7500`, `02ecfbb1…`), `20261216_085335` (`pmg3dt`, `fae4d579…`), `20261216_085757` (`pm7100`, `db42664a…`): `VERDICT PASS`, 0 unexpected; CST-01/02 N/A on `pm7100` (rule 7) | **PASS** |
| Same-day baseline (pre-promotion images) | `20261216_083018` (`pm7500`, `aa291f15…`), `20261216_083441` (`pmg3dt`, `055017bc…`), `20261216_083803` (`pm7100`, `99ecd214…`): all PASS | **PASS** |
| A-05 ×2 re-test on the staged images | compare run `20261216_090211`, verdict **PASS** (`bep` completed), on the staged programs image `b413136b…`; `bep_bep_alert2` `7bc1b1a8…` and `bep_bep_after_ok2` `256d73d0…` byte-identical (SHA-256) to the fixed trace run `20261215_060351` | **PASS** |
| A-01 re-test on the staged images | compare run `20261216_090715`, verdict **PASS** (TattleTech 2.84 completed) | **PASS** |
| Post-pin `make check` | `build/logs/make_check_promotion_20261216.log`: 26/26 CTest (incl. `unit_goldenpatch_partial_cleanup`, re-pinned to `02ecfbb1…`); `equivalence: 16 identical, 0 different, 0 skipped`, incl. `canonical/68kExceptionVectors.pef = C build … (timestamp masked)`; 81 Markdown files, 0 broken links; `EXIT=0` | **PASS** |
| Golden write | `build/logs/promotion_golden_write_20261216.log`: the three staged images copied into `assets/disk-images/`, sha256-verified; previous images kept as `*.pre_fbb12.img` (`aa291f15…` / `055017bc…` / `99ecd214…`) | **PASS** |

- **`pm7100`:** rebuilt from the staged `pm7500` golden with `build/pm7100_tools/build_pm7100.sh` → `db42664a…` (268,500,992 B). The local 7100 builder is **not bit-reproducible**: it stamps 6 date bytes, so a rebuild on another day gives a different hash. The pre-rebuild `pm7100` (`c617c994…`) is in `build/fallback_2026-12-16/pm7100_pre_3.1_rebuild/`.
- **Fallbacks (supervisor, 2026-12-16):** git tag `backup/2026-12-16/3-fbb12-promotion` = `977870a`; file copies with `SHA256SUMS` in `build/fallback_2026-12-16/3-fbb12-promotion/` (the pre-promotion goldens, the old canonical PEF `e9faf417…`, both builder sources, the frozen new PEF). Revert: copy the images and PEF back, then `git revert` the promotion commit.
- **The two-crash test with a program that has windows (§2.5, §5) was not run at the promotion either.** It stays the open test.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced (fix, 2026-12-15):**
  - Ledger: B3 Native Comparison defect table, FBB-12 row.
  - History: Stage 44.
  - `current-status.md`, `development-log.md` (2026-12-15).
  - Index: `documentation/README.md`.
  - `CHANGELOG.md`.
  - The review report `CODE_REVIEW_2026-12-15.md` (local, outside the repository; in the workspace's agent-records archive since 2026-12-17) holds the review context and the C1 sections.
- **Synced (promotion, 2026-12-16):**
  - This deep dive: status PROMOTED, §4.1.
  - Ledger: the promotion paragraph of 2026-12-16 and the FBB-12 row.
  - `current-status.md`, `development-log.md`, `CHANGELOG.md`, History (Stage appended), `tests/b2s_stress_env/README.md` (golden-hash chain).
  - `config/pef/canonical/README.md`, `documentation/platforms/Beta_B3_Windows_Setup_Guide.md`, `documentation/testing/CST_Suite_Specification.md` (the current golden hashes), `documentation/progress/blockers.md` (the canonical-pin history chain).
- **Owner's decisions:** the promotion, the `pm7100` rebuild and the CST on all current builds were made 2026-12-16 as owner-delegated decision #3 (with decision #2's C-parity condition), §4.1; the fix commits were made at the owner's request on 2026-12-15. Still open for the owner:
  - whether to keep the screenshot rows the two pre-fix trace runs added to `screenshots/index.csv` (`screenshots/2026-12-15/`).
- **Suggested test, still open:** a two-crash boot where the second program has windows, e.g. BusErrProbe, then a TattleTech exception exit. TattleTech's quit exceptions are rare since FBB-8, so a scripted crash is more practical.
- **Done 2026-12-19 (`VERIFIED`, one run per machine):** a scripted two-crash boot. BusErrProbe crashes first. The second crasher is **WinCrash**, a 258-byte 68K test program built like BusErrProbe (scratch, not committed). It opens a window whose `WindowRecord` is on its own stack and one in its heap, draws in them, then takes an unhandled bus error at `0x60000000`. BusErrProbe then crashes a third time. Driver: a scratch scenario (`X-2CW`) on `run_compare.py`, goldens only read.

  | Run | Image | Result |
  | --- | --- | --- |
  | `20261219_141615_X-2CW_copland_pm7500` | `pm7500` golden | All three crashes end with the "unexpectedly quit" alert (error of type 1); the Finder works after each. WinCrash faults at its own load (fault address `0x60000000`, next opcode `A9F4`) with its stack window on screen |
  | `20261219_143239_X-2CW_copland_pmg3dt` | Gossamer golden | The same |
  | `20261219_143801_X-2CW_copland_pm7100` | `pm7100` golden | The same |
  | `20261219_142239_X-2CW_copland_pm7500` | `pm7500` `pre_fbb12` | All three alerts too; WinCrash's windows were already gone at its alert. The damage reasoned in §2.5 did not show in this run |

  **The fix holds for a second crash in a program with windows.** The pre-fix image did not show the reasoned damage either, so this run does not by itself prove that damage exists.
- **New, not this failure:** after the exception exit, the stack window's pixels stay on screen until the Finder redraws that area. That happens on the first crash too (`20261219_142803_X-1CW_copland_pm7500`) and on all three machines. The System 7.5.5 PowerPC reference removes the windows before its alert and leaves nothing (`20261219_144322_X-1CW_refppc`). This is FBB-11's open point (dead stack-resident windows are not repainted); see the [FBB-11 deep dive](FBB-11_macdraw-cancel-stack.md) §5. For the owner to number.
- **Next failure:** none isolated. Other findings of the same review (C2 F-28 resident buffers, C3 `BSReqFinished` NULL dereference) are not FBB failures and have no numbers.

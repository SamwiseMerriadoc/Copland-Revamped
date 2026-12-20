# Study C Addendum: Switching the Nub Off at Run Time (Task 3.2)

| Field | Value |
| --- | --- |
| Document ID | `STUDY-C-ADDENDUM-2026-12-18` |
| Date | 2026-12-16 to 2026-12-18 |
| Adds to | [Study C: Debugger-Free Options](Study_C_Debugger_Free_Options_2026-12-15.md) (option (a), §2.3) |
| Requested by | Owner: task 3.2 of the end-user stability plan; the run matrix approved by Claude on 2026-12-16 (13:35); the last runs on owner requests "Yes, run R4 next", "Yes, run R5" and "Retry SystemProcess first" (2026-12-18) |
| Question | Study C showed that switching the low-level nub off **from boot** fails. Does switching it off **at run time**, from an ordinary program after the system is up, let a crashed program end cleanly instead of freezing the machine? |
| Machines | All three current builds: Power Mac 7500 (`pm7500`, 601), Beige G3 (`pmg3dt`, 750), Power Mac 7100/80 (`pm7100`, 601); 128 MB |
| Images | Scratch copies only; the goldens are unchanged (`pm7500` `02ecfbb1…`, gossamer `fae4d579…`, `pm7100` `db42664a…`) |
| Programs | [`tests/b3_lunub/`](../../../tests/b3_lunub/README.md) (C99, built with the C99 `elf2pef` and `mkcfmapp`) |
| Status | **Adopted.** The owner approved the §8 proposal and chose "Hidden in Extensions" (2026-12-18). Check runs in §9; the shipped program and the patcher change in §10. |

Evidence classes: `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`. Research, not a failure series: no F-numbers.

## 1. Summary

**The run-time switch works for program crashes on all three current builds.** After an ordinary startup program makes the call `KernelDebugUtil(0, {'LNUB', 0, …})`, a program that executes an illegal instruction is ended with the standard alert, *The application "unknown" has unexpectedly quit, because an error of type -2,418 occurred*, and the machine keeps running (`VERIFIED`: R2 `pm7500`, R3 `pmg3dt`, R4 `pm7100`). Without the call, the same crash freezes the machine in the nub (R1, `VERIFIED`).

**It does not replace Study C option (b).** With the Debugger library's traps left live (R5), the switch still handles the crash, but Study C's two menu triggers go wrong. Neither passes through the nub, and neither recovers (`VERIFIED`, 2 runs each):
- choosing **SystemProcess** leaves an empty menu bar and a busy cursor, and the Finder does not come back;
- opening the **Chooser** freezes the machine, while a message from the `Processes` library repeats on screen.

| Row | Machine | Configuration | Crash result | Menu triggers |
| --- | --- | --- | --- | --- |
| R1 | `pm7500` | B, no switch (control) | **Freeze at the nub** | not run |
| R2 | `pm7500` | B + switch | **Program ends, machine runs** | not run |
| R3 | `pmg3dt` | B + switch | **Program ends, machine runs** | not run |
| R4 | `pm7100` | B + switch | **Program ends, machine runs** | not run |
| R5 | `pm7500` | A + switch | **Program ends, machine runs** (7/7 runs) | SystemProcess: interface hang. Chooser: freeze |

Configuration B is the end-user image (`enduserpatch --no-debugger-traps`, Study C option (b)). Configuration A is the image without it, so the Debugger library's 13 `tw` traps are live.

**Proposal (§8), adopted 2026-12-18:** keep option (b) as the end-user base and add the run-time switch beside it, so that a crashing program no longer freezes a user's machine. The owner approved it and chose to install it hidden in Extensions. The check runs (§9) found that under option (b) the Chooser does not open on `pm7500` and `pmg3dt`, with or without the switch. The shipped "Debugger Switch" and its boot tests are in §10.

## 2. Step 0: the call (`VERIFIED`, from our own binaries)

- **Callable from a program:** `Kernel` exports `KernelDebugUtil` as a `tvect` (export 97 of 134), the same kind as its other user-callable exports, and the ordinary library `DebuggerSupport` imports it.
- **What it does** (Study C §2.3): `_scKernelDebugUtil` (`0x1000a6c8`) takes selector 0 and a 24-byte block whose first word is `'LNUB'` (`0x4C4E5542`), calls `ConfigureLowLevelNub(flags)` **before** the privilege checks, and returns 0. `ConfigureLowLevelNub(0)` stores 0 to both nub bytes.
- **What then happens to an exception** (Study C §2.3): an unhandled exception in a task returns error `0xfffff68e` (−2,418) to the task; a non-task exception goes to `FUN_10003d54`, which turns the nub back on and traps.
- **Read-back:** the nub byte cannot be read safely from a program (it sits behind a TOC indirection, and high addresses are not mapped the same way in DingusPPC). So: return code 0 is `VERIFIED` in every run; "nub byte is 0" is `STRONGLY SUPPORTED` by the disassembly and by R2–R4's behaviour.

## 3. Design

**Programs** (all `APPL`/`CSTS`, installed in `Mac OS Folder:Startup Items`; full detail in the [test README](../../../tests/b3_lunub/README.md)):

| Program | Role | Binary |
| --- | --- | --- |
| `LNUB OFF` | Makes the call, then writes the marker `LNUB OFF RC` with the numeric return code | `LNUBOFF.bin`, 2,432 B, `5ccc34e7…` |
| `CRASH TEST` | Writes `CRASH STARTED`, waits for `LNUB OFF RC` (about 60 s), writes and flushes `CRASH NOW`, then executes `.long 0x00000000`. On timeout it writes `LNUB MISSING` and crashes anyway. | `CrashTest.bin`, 2,432 B, `2278b6f7…` |
| `LIVENESS` | Waits for `CRASH NOW`, waits about 12 s more, then writes `LIVENESS OK` | `LIVENESS.bin`, 2,176 B, `79518d55…` |

- **Order by polling, not timing:** each program waits for the previous one's marker, so the order `LNUB OFF RC` → `CRASH STARTED` → `CRASH NOW` → `LIVENESS OK` is enforced by the programs themselves.
- **No debugger calls in the programs:** `CRASH TEST` imports only `InterfaceLib`. A debugger string before the crash would have entered the nub and confounded the test.
- **Deviation from the 2026-12-16 plan, disclosed:** the plan had `LNUB OFF` as a faceless `appe` in Extensions. It was built as an ordinary program in Startup Items instead, with the polling order above; the `appe` helper template is still unbuilt B4 carry-forward work.

**Host side, the same for every row:**
- one serial arrangement across R1–R5: a host is present on the serial socket, acknowledges events and never decides (`auto_continue_llnub` false);
- every boot inside `systemd-run --user --scope -p MemoryMax=3G`, after a `free -m` check of at least 3 GB available, one emulator at a time;
- marker files read back from the kept scratch image after the emulator closes;
- runners are scratch Python in `build/scratch_32/` (not committed; ADR-0009).

**Images:**

| Row | Base | Steps | Image SHA-256 |
| --- | --- | --- | --- |
| R1 | `pm7500` golden | `enduserpatch --no-debugger-traps`, then `CRASH TEST` only (the earlier marker-only build, which crashes after its two markers without polling; no `LNUB OFF` to wait for) | `033d309a…` |
| R2 | `pm7500` golden | `enduserpatch --no-debugger-traps`, then the three programs | `70935545…` |
| R3 | gossamer golden | the same | `184de762…` |
| R4 | `pm7100` golden | the same (13 traps → `nop`, `[ENDUSER OK]`) | `db466934…` |
| R5 | `pm7500` golden | the three programs only; Debugger library stock (`0309ad75…`, trap at `0x304` still `7e810808`) | `a9369df8…` |

## 4. Run matrix

| Row | Run | Verdict | Evidence |
| --- | --- | --- | --- |
| R1 | `20261216_175310_r1_lunub_control_clean` | `FROZEN_AT_NUB` | Both crash markers; one TaskHalted (`0x044d`) at 19.08 s, then 147 s of serial silence; frame static; the probe ignored; no crash alert on screen |
| R2 | `20261216_195142_r2_lunub_off_treatment` | `R2_PASS_NO_FREEZE` | All four markers, `rc=0`; 0 serial events; probe frames `672cb550` → `77854dac` → `78d094c6`; the −2,418 alert over a live desktop |
| R3 | `20261217_110152_r3_lunub_off_treatment` | `R3_PASS_NO_FREEZE` | The same; probe `e3eb0f90` → `d1c2d7e1` → `3612cc61` |
| R4 | `20261218_011026_r4_lunub_off_treatment` | `R4_PASS_NO_FREEZE` | The same; probe `b6d24e24` → `b4f97b60` → `a1aa61e9`; `dingusppc -m pm7100`, 7100 ROM `9B7A3AAD` |
| R5 | `20261218_011844` … `20261218_020048` (7 runs) | crash part `R5_PASS_NO_FREEZE` 7/7 | §6 |

An earlier R1, `20261216_163436_r1_lunub_control`, ran without the memory scope and with an older crash program; it was superseded by the clean R1 and is not counted. Screenshots of every run are in `screenshots/2026-12-16/` to `2026-12-18/`.

## 5. Pass criteria for R2–R4

| Criterion (2026-12-16 plan) | R2 | R3 | R4 |
| --- | --- | --- | --- |
| **P1** The crash program goes away without a freeze; `CRASH STARTED` present | Pass | Pass | Pass |
| **P2** The Finder stays responsive (probe moves the cursor and changes the frame; `LIVENESS OK` written about 12 s after `CRASH NOW`) | Pass | Pass | Pass |
| **P3** A second program runs after the crash (`LIVENESS`) | Pass | Pass | Pass |
| `LNUB OFF` return code 0, no `LNUB MISSING` | Pass | Pass | Pass |

- **The LIVENESS window (part of P2/P3 in the plan) was waived** (Claude, 2026-12-16 20:05): the programs' CFM surface has no Window Manager or QuickDraw calls, and the on-screen alert plus `LIVENESS OK` prove liveness better than a window would.
- **The alert was recorded, not dismissed,** in R2–R4 (the plan's P1 asked for a CST-15-style dismissal). R5 shows that dismissal works on `pm7500` (§6).
- **The static-frame flags** (9 per run in R3 and R4) come from the idle desktop with the alert on it; the probe changed the frame every time.
- **The program name** shows as "unknown" in the alert, on all three machines. The name does not reach the alert; noted, not investigated.

**Classification: `VERIFIED`** on all three current builds, one run each, configuration B with the acknowledging host: after the run-time call, a task's illegal-instruction exception ends that program with error −2,418 and the standard alert instead of freezing the machine in the nub.

## 6. R5: the non-task record (configuration A)

R5 keeps the Debugger library's traps live and adds the run-time switch, then repeats Study C's trigger: choose SystemProcess in the application menu, then open and close the Chooser. Study C's prediction for this case was a freeze through a forced break that turns the nub back on.

**Runs, all disclosed:**

| Run | Crash part | Menu triggers | Counted? |
| --- | --- | --- | --- |
| `20261218_011844` | Pass | Return did not dismiss the crash alert; with it up, the menus are disabled | No |
| `20261218_012412` | Pass | A plain click on OK did not dismiss the alert either | No |
| `20261218_013030` | Pass | Alert dismissed. SystemProcess release landed beside the item. Chooser picked; its window never appeared; only a cursor probe | No (partial) |
| `20261218_013645` | Pass | SystemProcess press landed on a desktop icon. **Chooser picked → freeze** | Chooser |
| `20261218_014317` | Pass | The same | Chooser |
| `20261218_015529` | Pass | **SystemProcess picked → interface hang** (the menu probe could not judge it: no File menu) | SystemProcess |
| `20261218_020048` | Pass | **SystemProcess picked → interface hang**, confirmed by a desktop click | SystemProcess |

How the harness was made to work, for whoever repeats it:
- **The alert:** dismissed the CST-15 way: find the stop icon by template, click OK at a fixed offset (`seek_click`), confirm the icon is gone; the first click after homing the pointer often only activates the alert, the second dismisses it.
- **Proof of each pick:** a screenshot while the menu item is held. A highlighted item at release is the evidence.
- **The far-right application menu:** the harness keeps the host pointer inside the 640×480 window, so a leftward drift makes x ≈ 614 unreachable. Pinning the guest cursor in the top-right corner (host sweep to (0, 479), then to (639, 0)) and walking in 1-pixel steps reaches it (test run `20261218_015320_pick_test_far_right`, on the harness's default B2-S image, released outside the menu).
- **Liveness:** cursor movement alone is weak, because the cursor can move while the system is stuck. Pulling down the File menu and checking that it draws is the stronger probe.

**Results:**
- **Crash part: `VERIFIED`, 7/7.** With the traps live, the switch still ends the crashed program with the −2,418 alert, and `LIVENESS OK` is written after the crash.
- **SystemProcess: interface hang, `VERIFIED` (2/2 counted runs).** The item was highlighted at release. Within 30 s the Finder's menu bar and desktop icons are gone; the menu bar stays empty and the cursor becomes a busy watch. A desktop click does not bring the Finder back (watched for about 40 s; the menu-bar region stays 11 % different from the Finder's). The cursor still moves. Zero serial events, so the nub was not involved. Whether it recovers later is `UNKNOWN`.
- **Chooser: freeze, `VERIFIED` (2/2 counted runs).** The item was highlighted at release, and the Chooser's menu bar (File, Edit, Help) appears, but its window never does (40 s). The cursor stops, the File menu no longer draws, and from 5 s on the screen fills with `SystemProcess: No task to terminate for cooperative interrupt exception for qElemPtr 12ee098`. Zero serial events.
- **Where the message comes from (`VERIFIED`):** its format string, `No task to terminate for cooperative interrupt exception for qElemPtr %x`, is in `Mac OS Folder:System Libraries:Processes` (29,704 B, SHA-256 `f2dd0d06b9c81d6f…`), next to `cooperative interrupt - terminating task`.
- **Mechanism (`HYPOTHESIS`):** an assert trap on each path now ends in Study C §2.3's nub-off branches instead of the nub. In SystemProcess (a task) the error is returned and the switch to SystemProcess is left half done. In the Chooser path the exception arrives as a cooperative (Blue Box side) interrupt exception, which `Processes` cannot attribute to a task, so it reports and repeats.

**Compared with Study C** (`pm7100`, no host): on the unpatched image both triggers froze in the nub; under option (b) both passed. With the run-time switch and live traps (R5, `pm7500`), both still fail, but not in the nub. So the switch changes how the menu triggers fail, not whether they fail.

## 7. Limits and open questions

- **Configuration B plus the switch with the menu triggers:** run on 2026-12-18 after the owner's approval (§9). SystemProcess passes on all three machines; the Chooser does not open on `pm7500` and `pmg3dt`, with or without the switch.
- **The null-serial R2 was skipped** (Claude, 2026-12-16 20:35): `pm7500` Open Firmware 1.0.5 boots over the serial socket, so a run with nothing on the line needs a different boot path. The host cannot have changed R2's outcome: R2 had zero TaskHalted events and zero serial events, so the nub was never entered. `STRONGLY SUPPORTED`, not run.
- **One run per machine** for R2–R4. The R5 crash part adds 7 more passing runs on `pm7500`.
- **R5 ran on `pm7500` with an acknowledging host; Study C's triggers ran on `pm7100` with no host.** The comparison in §6 crosses both differences.
- **Kernel forced breaks** (Study C §5) are untouched: they still turn the nub back on.
- **The program name** in the alert is "unknown" (§5).

## 8. Assessment and proposal for the owner

| | Option (b) alone (the end-user image today) | (b) + run-time switch | Switch alone |
| --- | --- | --- | --- |
| SystemProcess | Pass (Study C; §9 on all three) | **Pass** on all three (§9) | **Fail** (R5) |
| Chooser | Pass on `pm7100` (Study C, §9); **does not open** on `pm7500` and `pmg3dt` (§9) | The same as (b) alone (§9) | **Fail** (R5) |
| A program crash (unhandled exception in a task) | **Freeze** (R1) | **Pass** (R2–R4) | **Pass** (R5) |
| Kernel forced breaks | Freeze | Freeze | Freeze |

**`STRONGLY SUPPORTED` by the matrix:** option (b) plus the run-time switch is the best end-user configuration found so far. (b) handles library asserts; the switch handles crashing programs, which Study C §5 listed as still freezing under (b).

**Proposal (decision is the owner's):** add the switch to the end-user patcher as a companion to `--no-debugger-traps`. That would be a tiny startup program that makes the one call, without the marker files. Before adopting it:
1. Run configuration B plus the switch with SystemProcess and the Chooser on all three current builds. **Done 2026-12-18 (§9): the switch adds no failure.**
2. Choose where the program lives: in Startup Items a user can see and remove it; a faceless `appe` in Extensions would need the B4 helper template.
3. Keep it out of goldens, CST images and play mode, as with (b), so developers keep the nub.

No shipped file changed in this work. The goldens are unchanged.

## 9. Check runs after the owner's approval (2026-12-18)

The owner approved §8 ("You may proceed"). Condition 1 is one run per machine of configuration B plus the switch: the crash, then Study C's two menu triggers. Runner `build/scratch_32/run_bsw.py` (made from `run_r5.py`, same phase 2), on the R2, R3 and R4 images, unchanged. The Chooser did not open on two machines, so I added one control on each of them: configuration B alone (`enduserpatch --no-debugger-traps` on a scratch copy of the golden; no programs, no crash).

| Run | Machine | Image | Crash part | SystemProcess | Chooser |
| --- | --- | --- | --- | --- | --- |
| `20261218_092641_bsw_check_pm7500` | `pm7500` | B + switch (R2 image `70935545…`) | Pass | Pass | **Does not open** (40 s); machine responsive |
| `20261218_093303_bsw_check_pmg3dt` | `pmg3dt` | B + switch (R3 image `184de762…`) | Pass | Pass | **Does not open**; responsive |
| `20261218_093907_bsw_check_pm7100` | `pm7100` | B + switch (R4 image `db466934…`) | Pass | Pass | **Pass**: window within 5 s, GX drivers listed, closed with the close box, Finder responsive |
| `20261218_094515_bsw_control_pm7500` | `pm7500` | B alone (`b6bad42d…`) | (no programs) | Pass | **Does not open**; responsive |
| `20261218_095118_bsw_control_pmg3dt` | `pmg3dt` | B alone (`1842c8b5…`) | (no programs) | Pass | **Does not open**; responsive |

- **Each pick is proven** by a screenshot while the item is held (highlighted at release).
- **SystemProcess passes** in all five: after the pick the Finder's menu bar is back (identical to before the pick), and its File menu draws.
- **"Does not open"** means: in the 8 frames taken every 5 s for 40 s after the pick, only the cursor changes (menu bar 0 %, window area at most 0.1 % of pixels). No Chooser window or menu bar appears; afterwards the Finder's File menu draws. Zero serial events, so the nub is not involved.
- **Machines run are checked** from each run's emulator log: `-m pm7500` with the 7500 ROM, `-m pmg3dt` with the G3 ROM, `-m pm7100` with the 7100 ROM.

**Results:**
- **The switch adds no failure on any machine (`VERIFIED`; one run per machine plus the two controls).** With the switch, each machine behaves like configuration B alone on the menu triggers, and the crash still ends cleanly.
- **New: under option (b) the Chooser does not open on `pm7500` and `pmg3dt` (`VERIFIED`, 2 runs per machine).** The machine stays responsive. It opens on `pm7100` (here and in Study C, which tested (b) only on `pm7100`). This affects end-user images as the patcher builds them today; it is not caused by the switch. On `pm7500` the Chooser opened in the 2026-12-15 menu-bar sweep (no patch, a debugger host that continues), and in R5 (traps live) it got as far as its menu bar.
- **Mechanism: `UNKNOWN`.** `HYPOTHESIS`: on these two machines the Chooser's start passes through one of the 13 patched traps, and the code after it fails quietly. **Later (2026-12-19): `DISPROVEN`.** A fresh copy of the `pm7500` golden, traps live and the host continuing, fails the same way: the Chooser quits because AppleTalk cannot open on these machines in the emulator ([Chooser findings](Chooser_Quits_Without_AppleTalk_2026-12-19.md)). Not run: a wait longer than 40 s; the Chooser on an unpatched image with the acknowledging host.

**Conditions:** 1 is done. 2 (where the program lives) waits on the owner. 3 stands.

## 10. Implementation (2026-12-18)

> **Later the same day:** the Debugger Switch was extended. It now reads the new "Power Debugger" control panel's settings at start-up (the nub stays on only with `nub=1`) and, by default, keeps a crash log. The "one call and returns" build described below (464 bytes, `5c9fc649…`) was the canonical copy until that evening; the end-user patcher now ships the crash-log build (`65860c3d…`) and the panel. See [Crash Log and Power Debugger](Crash_Log_and_Power_Debugger_2026-12-18.md) §5.5.

The owner chose **"Hidden in Extensions"** (condition 2).

**How D11E4 starts it (`VERIFIED`, decompile of `SystemProcess` `LaunchBackgroundApps`, Ghidra `0x1000065c`):** `FindFolder(kOnSystemDisk, 'extn')`, then for every catalog entry in that folder that is a file (`ioFlAttrib` bit 4 clear) of type `'appe'`, `LaunchApplication` with launch flags `0x4800` (continue, don't switch to it). No creator or `SIZE` check; a launch error goes to the system log. D11E4's own `NotificationServer` (`appe`, `SIZE` flags `0x1480`) is started this way.

**The program:**
- **Source:** `source/copland/system/debugger_switch.c`, manifest `config/pef/debugger_switch.json`, built by `make pef`. It makes the one `KernelDebugUtil(0, {'LNUB', 0, …})` call and returns; no markers, no imports but `Kernel`.
- **Binary:** `config/pef/canonical/DebuggerSwitch.pef`, 464 B, SHA-256 `5c9fc649…7e1b`, tracked like the other canonical PEFs because users have no PowerPC cross-compiler and `elf2pef` stamps the build time.
- **Package:** file "Debugger Switch", type `appe`, creator `CpDS`, `SIZE` flags `0x1480` (can background, background only, 32-bit clean, as `NotificationServer`), 256 KB. It never appears in the application menu. Made by `mkcfmapp`, which gained `--size-flags` for this (default unchanged; unit test `unit_mkcfmapp_flags`).

**Boot tests (`VERIFIED`):** golden copy → `enduserpatch --no-debugger-traps` → "Debugger Switch" in `Mac OS Folder:Extensions` → the test programs `CRASH TEST` and `LIVENESS` in Startup Items (no `LNUB OFF`, so `CRASH TEST` waits about 60 s for its marker, writes `LNUB MISSING`, then crashes anyway).

| Run | Machine | Image | Crash | SystemProcess | Chooser |
| --- | --- | --- | --- | --- | --- |
| `20261218_100503_bsw_dsw_pm7500` | `pm7500` | hand-built (`97b0c1a1…`) | **Alert, machine runs** | Pass | Does not open (§9) |
| `20261218_101113_bsw_dsw_pmg3dt` | `pmg3dt` | hand-built (`701bfc15…`) | **Alert, machine runs** | Pass | Does not open (§9) |
| `20261218_101713_bsw_dsw_pm7100` | `pm7100` | hand-built (`911dbabc…`) | **Alert, machine runs** | Pass | Pass |
| `20261218_103053_bsw_gpt_pm7500` | `pm7500` | the end-user patcher's own output (`e803c0dc…`) + test programs | **Alert, machine runs** | Pass | Does not open (§9) |
| `20261218_103654_bsw_gpt_pmg3dt` | `pmg3dt` | the end-user patcher's own output (`bea41552…`) + test programs | **Alert, machine runs** | Pass | Does not open (§9) |

- The alert in every run reads *The application "CRASH TEST" has unexpectedly quit, because an error of type -2,418 occurred.* Without the switch this crash froze the machine (R1). So the switch was started at boot and worked, with no visible program: the application menu lists only SystemProcess and the Finder.
- **One run disclosed as invalid:** `20261218_102448_bsw_gpt_pm7500`. The patcher's fresh images have no Startup Items folder until their first boot, so my test copy wrote the two test programs over each other as a file named "Startup Items"; the crash program never ran. Repeated with the folder created first (`103053`). The patcher's own output was not affected.
- Goldens unchanged.

**The patcher change:** the end-user patcher (the Golden Patcher prototype; local at the time, in the repository since 2026-12-19 as [`tools/golden-patcher-proto`](../../../tools/golden-patcher-proto/README.md)) has a new step 7c. After `--no-debugger-traps` it checks the canonical PEF's SHA-256, packages it with `mkcfmapp`, and adds it to `Mac OS Folder:Extensions` of each finished image through libhfs, with the attributes `hcopy -m` gives. Its build of both images from the original `Copland D11E4.sit` passed (log `build/scratch_32/gp_run_20261218.log`, `EXIT=0`). The `pm7100` image is not built by that patcher yet; its end-user port comes with the 7100 builder at the next promotion.

**Not done:** a run with nothing on the serial line (as §7); a longer soak.

## 11. Evidence index

| Item | Where |
| --- | --- |
| Programs, manifests, run matrix | [`tests/b3_lunub/`](../../../tests/b3_lunub/README.md) |
| Run directories (verdict JSON, screenshots, logs) | `build/b2s_stress_env/runs/<run>/` (local) |
| Screenshots | `screenshots/2026-12-16/`, `2026-12-17/`, `2026-12-18/` |
| Runners and run logs | `build/scratch_32/run_r1_clean.py`, `run_r2.py` … `run_r5.py` (each R5 version kept as `run_r5_v2…` to `_v6…`), `run_bsw.py` (§9), `r*_run*.log`, `bsw_*_run.log`, `bctl_*_run.log`, `test_far_right_pick.py` (local, not committed) |
| Day-by-day record | `AGENT_COORDINATION.md` (workspace), 2026-12-16 13:35 to 2026-12-18 10:05 |

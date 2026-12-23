# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-55 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F55-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`), Beige Power Mac G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC. The code is machine-independent (`SystemProcess`), so the fix ships on all three current builds.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch-11 goldens; `:System Libraries:SystemProcess`, SHA-256 `ced0f8a73da37c33…` (4,444 bytes, the same on all three disks).  
**Status:** **FAILURE F-55 DISSECTED & CLEARED LIVE (`VERIFIED` on all current builds)** — a background program that ended at once during the start made a second copy of the Finder start and crash. Promoted 2026-12-23 02:10 (B4 batch 12).

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in native PowerPC code of the system.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** With a program in the Extensions folder that ends as soon as it starts, the start raises one QuickDraw assertion (`InitMgr.c` line 412), about 500 cursor assertions (`Cursor.cp` line 121), and then an unmapped memory access in the task `MACS`. The desktop still comes up.

**Root cause (`VERIFIED`, disassembly and traces).** When a program dies and no program can be in front, Copland asks `SystemProcess` for a Finder. `SystemProcess` launches one without looking whether a Finder is already starting. The second Finder finds none of its resources and crashes; the first one keeps running.

**Fix.** New `goldenpatch` op `systemprocess_one_finder`: `SystemProcess` remembers the Finder it launched last and launches no other one while that process lives. A Finder that has really ended is started again, as before.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of the library named. Times are guest seconds of the G3 traces.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"It is a G3 and 7100 fault; the 7500 does not show it."** `DISPROVEN`: the 7500 had only not been tried with such a program. With the same empty program it shows the same sequence (run `20261222_222513_f55p75_pm7500`).
- **"The ending program damages something the Finder needs (cursor, QuickDraw globals)."** `DISPROVEN` by the trace: nothing of that kind changes. Its death alone, at that moment, starts the chain.
- **"The assertion at `InitMgr.c` line 412 is the cause."** `DISPROVEN`: it is a harmless sign of the same moment (section 2.4). It is still there after the repair, and the start is clean.

### 2.2 The Chain (`VERIFIED`, disassembly and traces)

| Step | Where | What happens | Time |
|---|---|---|---|
| 1 | `SystemProcess`, `main` | launches the background programs from Extensions, then the Finder | 41.1 to 41.8 s |
| 2 | `ProcessServer` | the empty program ends; its death is announced | 44.45 s |
| 3 | `UserInputServer` | every death runs `SyncApplicationList` in `UserInputPreemptive` | 44.57 s |
| 4 | `UserInputPreemptive`, `SyncApplicationList` (code+0x24AC) | there is no front program, and no program in its list can be in front, because the Finder has not entered itself yet. It sends the Apple event `'sys '` `'fndr'` to `SystemProcess` | 44.57 s |
| 5 | the first Finder | enters itself and becomes the front program | about 48.3 s |
| 6 | `SystemProcess`, `LaunchFinderApp` (code+0xF8) | takes the event from its queue and launches the Finder again. It does not look for a running one | 53.0 s |
| 7 | the second Finder | crashes (section 2.3) | 61.7 s |

**Why a program that stays does no harm (`VERIFIED`, run `20261222_223856_f55t7_pmg3dt`).** A program that waits a few seconds ends after step 5. `SyncApplicationList` then finds a front program and sends nothing.

### 2.3 Why the Second Finder Crashes (`VERIFIED`, traces)

1. `GetResource('acur', 2400)` returns no handle, although the same call worked in the first Finder. `TCursor`'s constructor does not check it and walks a list that is not there: the 514 assertions at `Cursor.cp` line 121. More assertions of the same kind follow.
2. The second Finder's `main` gives up and calls `TApplication::TearDownApplication`. That routine calls a method of the application object, which does not exist yet. The call goes through a null pointer (Finder code+0x17868C): the unmapped memory access.

**Why the resources are missing** is not traced. `HYPOTHESIS`: the first Finder already has the same file open.

### 2.4 The Assertion at Line 412 (`VERIFIED`, disassembly)

`InitMgr.c` line 412 is in QuickDraw's clean-up for an ending program (`TERM_Quickdraw`, code+0x258). It asks which program is in front. During this part of the start there is none, so the call returns "process not found" (−600), the assertion is printed, and the clean-up returns.

### 2.5 Which Side to Repair

- **`SyncApplicationList`** treats "no program can be in front yet" like "the Finder is gone". A change there would cover this sender only.
- **`LaunchFinderApp`** is the one place where a Finder is launched, for every sender. The first Finder is known by then, so a check there is enough. This side was chosen.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `systemprocess_one_finder`** (`tools/host/goldenpatch/stage4b.c`): `SystemProcess` grows from 4,444 to 4,704 bytes (new SHA-256 `102fa6389ffa8b76…`). It gets one new import, `GetProcessInformation` from `Processes`, eight new zero bytes of data, and 48 new instruction words. Two branches lead to them:
  1. **At the start of `LaunchFinderApp` (code+0xF8):** if a process serial number is stored and `GetProcessInformation` still knows it, the routine returns "no error" without launching.
  2. **After `LaunchApplication` (code+0x29C):** if the launch succeeded, the new Finder's serial number is stored.
- **Not changed:** `SyncApplicationList`, the Finder, and what happens when the Finder has ended.
- **Our own part in it:** the Debugger Switch ended at once in one of its two settings. Since 2026-12-22 it waits for the Finder first (`source/copland/system/debugger_switch.c`). With this repair that is only a second safeguard.

## 4. Verification Matrix

**The start with an empty background program in Extensions:**

| Run / Task ID | Target | Image | Log signature | Verdict |
|---|---|---|---|---|
| `20261222_210226_g_e1_pmg3dt` | `pmg3dt` | without this fix | 1 × line 412, about 500 × `Cursor.cp` 121, unmapped access in `MACS` | **FAIL (reproduces)** |
| `20261222_222513_f55p75_pm7500` | `pm7500` | without this fix | the same sequence | **FAIL (reproduces)** |
| `20261222_231709_a_71ctl_pm7100` | `pm7100` | control: the batch-12 candidate with D11E4's own `SystemProcess` | 1,043 debugger messages, unmapped access in `MACS` | **FAIL (reproduces)** |
| `20261222_231213_a_g3_pmg3dt` | `pmg3dt` | with this fix | only line 412; desktop up | **PASS** |
| `20261222_231214_a_75_pm7500` | `pm7500` | with this fix | the same | **PASS** |
| `20261222_231552_a_71_pm7100` | `pm7100` | with this fix | the same | **PASS** |

**The Finder really ends:** a test program tells the running Finder to quit.

| Run / Task ID | Target | Image | Log signature | Verdict |
|---|---|---|---|---|
| `20261222_232014_b_75_pm7500` | `pm7500` | with this fix | the Finder ends and comes back with a new serial number (0x2064, then 0x2077) | **PASS** |
| `20261222_232015_b_75ctl_pm7500` | `pm7500` | control with D11E4's own `SystemProcess` | the same | **PASS** |
| Batch-12 gate (23:43 to 02:06, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261223_020439`, `20261223_004657`, `20261223_001201`); WS-R 126 of 126 on each (`20261222_234335`, `20261222_234556`, `20261222_234502`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 352 of 352; nothing new or changed | **PASS** |

- **The new code by itself (`VERIFIED`, under `qemu-ppc` with stand-in calls):** failed launch, first launch, living Finder, ended Finder, ended Finder whose new launch fails, and a retry.
- **"One Finder" is concluded** from the missing assertions and the missing crash; the processes were not counted.
- **Not tested:** a Finder that crashes instead of quitting; real hardware; the full batch gate.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-55; `CHANGELOG.md`; [documentation index](../README.md) (Failures table).
- **Open:** why the request waits 8.5 seconds in `SystemProcess`'s queue (sent at 44.57 s, handled at 53.0 s), and why the second Finder finds no resources.
- **Next failure:** [F-56](F-56_text-below-256-colours.md).

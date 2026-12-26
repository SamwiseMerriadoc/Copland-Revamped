# Copland D11E4 Beta B4 — All Current Builds Failure F-81 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F81-REPORT`  
**Date:** 2026-12-25  
**Target Platform:** `pm7500` Power Mac 7500, `pmg3dt` Beige G3 and `pm7100` Power Mac 7100/80 (DingusPPC; nothing on real hardware)  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4; seen on batch 20 test disks)  
**Status:** **FAILURE F-81 DISSECTED & REPAIRED, PROMOTED IN B4 BATCH 20 (Apple's Apple Event Manager)** — an Apple event sent a second time with "wait for the reply" never gets one; the sender waits for ever  

The number was assigned by Claude under the owner's delegation of 2026-12-24.

---

## 1. Executive Summary

- **Symptom** (`VERIFIED`, live): on a batch 20 test disk, a change of color depth in "Sounds & Monitors" left the
  screen gray or half drawn and the panel never went on. On `pm7500` the first change by the user hung; on `pmg3dt`
  the first change worked and the second hung. (On `pm7500` the test's own switch to 256 colors, before the
  user's first change, is the first change after the start: `STRONGLY SUPPORTED`.)
- **Cause** (read from Apple's code; the effect of the repair is `VERIFIED` on `pm7500`): the Apple Event Manager
  marks an event when it sends it. When the same event is sent again, it deletes the two attributes that ask for a
  reply, although the send waits for one. The receiver runs its handler and answers nothing.
- **Who meets it:** the Window Manager keeps one such event for each program that has windows and sends it at every
  change of the screen to the owner of the front window. With batch 20 that owner is the menu bar clock of the new
  Control Strip helper, so the second change hung.
- **Repair:** `goldenpatch` operation `appleevents_resend_keeps_reply`. A send that waits for its reply keeps the two
  attributes. In the images from B4 batch 20.

The library is Apple's and no earlier patch touched it (the staged disks' data fork has the same SHA-256 as the
file taken from D11E4, `VERIFIED`), so every earlier image has the fault. No situation that reaches it on an earlier image is
known, and none was looked for on a running system (`UNKNOWN`).

## 2. Diagnostic Investigation & Reverse Engineering Findings

Offsets are from the start of the code section. Everything in 2.1 to 2.3 is **read from the code**
(`STRONGLY SUPPORTED`); a missing reply was not observed directly in a running system.

### 2.1 The sender: the Window Manager (`Windows`, SHA-256 `c22c659532b7…`)

- `NudgeAllWindows` (`0x11870`) takes the front window. If another program owns it,
  `NudgeWindowRangeInOtherContext` (`0x11a10`) sends to that owner and no other.
- The event is stored for each owner (the field at +84) and made once, at `InitWindows`
  (`CreateWindowManagerEvents`, `0x1410`). It is sent with "wait for the reply".
- The send names a time limit of 60 ticks, but the waiter passes a limit of 0 on (`AppleEventsPreemptive`,
  `0x4244`), so the wait never ends by itself.

### 2.2 The fault: `AppleEventsPreemptive` (data fork SHA-256 `5e6c15dd3e80…`)

- `_eAESendEvent` (`0x80D4`) writes the reply address into the event's `'from'` on every send, puts `'repq'`, and
  calls `AESendEventCore` (`0x7DF8`), which puts `'timo'` when a reply is waited for.
- `AESendEventCore` has two callers: `_eAESendEvent` (call at `0x8364`) and `_eAESendEventQueueReply` (call at
  `0x8544`). Its sixth argument, kept in byte 127 of its stack frame, says that the sender waits (`reply != NULL`);
  the queued send passes 0.
- At `0x7F74`–`0x7F88` the core reads bit value 8 of the event's common data. Clear: it sets the bit (`0x7FB8`–
  `0x7FCC`). Set: it deletes `'repq'` and `'timo'` (`0x7F8C`–`0x7FB0`).
- `AEReplyRequested` (`0x4D94`) is true only if one of the two is there. `AEProcessEventAndReplyAfterDispatch` calls
  it (`0x4EBC`) and sends no reply when it is false.
- A received event carries the bit too, so one that a program forwards with "wait for the reply" loses the request
  the first time.
- An independent review of the repair checked offsets, encodings, the container, that `'repq'` and `'timo'` are set
  anew on each send, and the nudge's wait for the reply against the bytes, and found no defect. It ran nothing.
- No place that clears the bit again was found. The search was not exhaustive.

### 2.3 `AESendEventQueueReply`

It has the same weakness, latent and left as it is: its path (`_eAESendEventQueueReply`, `0x83A0`) ends in the same test, and no program or
library on the disk outside the three Apple Event libraries names it, so a program of its own would have to call it,
and on the second send of one event the reply it expects in its queue would never arrive (read from the code, not
run; not patched).

### 2.4 What was observed

- (`VERIFIED`, debugger reads during the hang, runs `20261225_150305_evid_csx_pm7500` and
  `20261225_151834_evid_csx3_pm7500`): the panel waited inside `AESendEvent` for a reply. The window being nudged had
  the port rectangle (0,0,17,67): the clock of the Control Strip helper. The helper's main loop went on running.
- The clock's window lies in the menu bar layer, in front of all program windows (our source).

### 2.5 Disproven explanations

| Explanation | Status | Ruled out by |
|---|---|---|
| Batch 20's new "Sounds & Monitors" panel, or the theme pattern it holds | `DISPROVEN` | `20261225_142329_short_s7old_pm7500`: batch 20 with the earlier panel hung in the same way (the new one: `20261225_141810_short_s7_pm7500`) |
| `InterProcessCall` takes the next queued item as its reply and swallows a request | `DISPROVEN` as the cause | `20261225_150305_evid_csx_pm7500`: the panel waited in `AESendEvent`, not in `InterProcessCall`. That `InterProcessCall` takes any queued item as the reply remains a reading of the code; no failure from it is known |
| The helper disposes of its window while the Window Manager is using it | `DISPROVEN` | A helper that keeps its windows still hung: `20261225_150808_short_keepwin_pm7500`, `20261225_151323_short_keepwin_pmg3dt` |
| The stored event still carries the first sender as its reply address | `DISPROVEN` | The code writes `'from'` anew on every send (2.2); on `pmg3dt` the same panel process got its first reply and not its second (`20261225_151323_short_keepwin_pmg3dt`) |

Without the Control Strip helper on the disk both changes passed (`20261225_142842_short_nostrip_pm7500`,
`20261225_143356_short_nostrip_pmg3dt`): then no other program's window is in front, and nothing is sent.

## 3. Code, Shim, or Patch Changes

### 3.1 The repair (`tools/host/goldenpatch/stage4b.c`, operation `appleevents_resend_keeps_reply`)

- The `beq` at code+`0x7F88` becomes a branch to 32 bytes appended to the code section (code length `0xA254`). The
  routine: event not marked, go on as before; marked and the send waits (byte 127 of the stack frame), go straight to
  delivery (`0x7FD0`) with the attributes kept; marked and no wait, delete them as before.
- Data fork before `5e6c15dd3e80…`, after `e7a785e10eaf…`; both are pinned, ten instruction words are guarded, and
  the fragment's `cfrg` entry is checked. A second run changes nothing.
- `AESendEventQueueReply` behaves as before.
- Host tests `aeresend_*` in `tests/unit/test_goldenpatch_rsrc_guard.c`: the refusals, the expected bytes, and a
  model of the branch that shows the reply lost on the second send before the patch and kept after it.

### 3.2 The clock is no longer nudged

The Control Strip helper's `SIZE` resource now says "Display Manager aware" (`0x1484`), so
`DefaultNudgeWindowHandler` (`Windows`, `0x12B94`) leaves its windows alone: the clock belongs in the menu bar, outside
the desktop, and the helper places it itself. **This does not repair F-81** (`VERIFIED`, run
`20261225_155225_short_clkonly_pm7500`): the sender does not look at that setting and still waits for a reply.

## 4. Verification Matrix

Each run of `short_*`: open "Sounds & Monitors", 256 colors to thousands and back, quit. 7500 runs with 128 MB.

| Run | Machine | Disk (SHA-256 start) | Result |
|---|---|---|---|
| `20261225_141810_short_s7_pm7500` | `pm7500` | batch 20 before the repair (`4aed3dbc3…`) | hung at the first change |
| `20261225_142329_short_s7old_pm7500` | `pm7500` | the same with the earlier panel (`23b77c1120be`) | hung |
| `20261225_142842_short_nostrip_pm7500` | `pm7500` | without the helper (`a333ea0b624a`) | passed |
| `20261225_143356_short_nostrip_pmg3dt` | `pmg3dt` | without the helper (`ee9ea275bef6`) | passed |
| `20261225_150808_short_keepwin_pm7500` | `pm7500` | helper keeps its windows (`5e920f69c575`) | hung at the first change |
| `20261225_151323_short_keepwin_pmg3dt` | `pmg3dt` | helper keeps its windows (`9c115eaafd16`) | first change passed, second hung |
| `20261225_154706_short_aeonly_pm7500` | `pm7500` | repair 3.1 alone (`09097e449cf8`) | **passed**: both changes, panel and desktop complete, quit |
| `20261225_155225_short_clkonly_pm7500` | `pm7500` | setting 3.2 alone (`166f645fa470`) | hung, gray screen |

The harness line "the panel is gone after Quit" also read "ok" on a hung gray screen; the verdicts above come from the
pictures (`3_thousands.png`, `4_back_256.png`, `9_quit.png`).

**Repairs 3.1 and 3.2 together** (disks `614148d1aea2…`, `fa50d26164f2…`, `bf2f2b0ef2df…`, the batch 20 images):

| Run | Machine | Result |
|---|---|---|
| `20261225_160334_short_both_pm7500` | `pm7500` | passed |
| `20261225_155737_short_both_pmg3dt` | `pmg3dt` | passed |
| `20261225_155846_short_both_pm7100` | `pm7100` | passed |

**Longer runs on the same disks** (`VERIFIED`, pictures of each run):

- Ten changes with the Control Strip shown on `pm7500` (`20261225_160132_loop_ten_pm7500`), and four with "Energy"
  opened first and the strip hidden (`20261225_160849_loop_energy_pm7500`): passed.
- Twenty changes with the strip shown and "Energy" and "Memory" opened first: passed on all three
  (`…155941_loop_twenty_pm7500`, `…160245_loop_twenty_pmg3dt`, `…160349_loop_twenty_pm7100`).
- The display depth stress test (STRESS-07), outside the gate: `pmg3dt` survived at the first try
  (`20261225_162158`); `pm7500` and `pm7100` survived at the third try (`…164333`, `…165001`). Their first two
  tries each stopped with "GRAPHICS ERROR: ID = $FFDA", the older QuickDraw GX slide show fault (no number yet).
- In the batch 20 gate, STRESS-07 survived on `pmg3dt` and `pm7100` and stopped at the same GX fault on `pm7500`
  at the first try; see the [development log](../history/development-log/2026-12.md).

**A change of resolution** (640 × 480 to 832 × 624 and back, twice; `20261225_163455_res_both_pm7500`,
`20261225_163807_res_both_pmg3dt`): the Mac did not hang and the panel kept answering on both. It did not work fully:

- `pm7500`: the change to 832 × 624 was made, but the menu bar stayed 640 pixels wide and the clock stayed where it
  was; the change back to 640 × 480 was not kept. The batch 19 image shows the same menu bar and the same failed
  change back (`20261225_163822_res_g19_pm7500`; it has no clock).
- `pmg3dt`: the change to 832 × 624 was not kept. No batch 19 run was made on the G3, so whether it is older than
  batch 20 is `UNKNOWN`.
- Why a size is not kept (the test's click on "Keep", or the time allowed) is `UNKNOWN`. Not run on the `pm7100`.

Host tests: 800 of 800 `goldenpatch` and `control_strip` tests passed; the whole-disk build for `pm7500` gives
`614148d1aea2…`, the same bytes as the test disk with both changes.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line, index link, development log, chronology and status page updated.
- Not explained by this: any other hang after a change of colors. It would need another program's window in front at
  an earlier and at a later change.
- Next failure: none isolated from this one.

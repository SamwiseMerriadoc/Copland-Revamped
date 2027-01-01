# Copland D11E4 Beta B4 — All Current Builds Failure F-82 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F82-REPORT`  
**Date:** 2026-12-25  
**Target Platform:** `pm7500` Power Mac 7500, `pmg3dt` Beige G3 and `pm7100` Power Mac 7100/80 (DingusPPC; nothing on real hardware)  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4; batch 20 test disks, `pm7500` image `614148d1aea2`, `pmg3dt` `fa50d26164f2`, `pm7100` `bf2f2b0ef2df`)  
**Status:** **FAILURE F-82 DISSECTED & REPAIRED LIVE ON THREE MACHINES; PROMOTED IN B4 BATCH 21 (2026-12-29) (Apple's `Synchronization` library, read/write lock)** — the lock's waiter counts can be left raised for ever, and a wake-up can be lost with nobody ended; readers then sleep for ever. The link to the three observed freezes is **not shown**  

The number was given on 2026-12-25 under the owner's standing permission of 2026-12-24.

---

## 1. Executive Summary

- **What was observed** (`VERIFIED`): three freezes on test disks (2026-12-23 21:53 `pm7100`; 2026-12-25 10:21 `pm7100`;
  2026-12-25 19:17 `pmg3dt`), each with the debug message `RequestReadLock: BeginReadLockedSection returned error.`
  What the message proves, and what it does not, is in 2.6. **The three freezes are not shown to be this fault.**
- **What was found and shown live** (`VERIFIED`, `LockProbe`, three machines, 2.4 and 4): the read/write lock of the
  `Synchronization` library has three defects of its own.
  1. A task that is ended while it waits for the lock never runs library code again, so the count of waiters it
     raised stays raised. A stale write-waiter count makes every later reader wait for ever, although nobody holds the lock.
  2. The kernel wakes **one** waiter per `SetEvents`. `EndWrite` wakes one reader, a reader's `EndRead` wakes none; with
     two readers asleep behind one writer the second sleeps until another writer ends. **No task is ended and no race is
     needed.**
  3. With lock option 2, a writer that has to wait calls `SetTaskPriority` with writer id 0 while readers hold; the
     kernel answers -2419 and `BeginWriteLockedSection` returns at once with the write-waiter count raised.
- **Repair:** `goldenpatch` operation `synchronization_waiter_leave` (148 words appended to the library, ten sites
  patched). On all three machines every `LockProbe` scenario that was stuck on the unpatched library is
  acquired; the short stress run (`CST-03` to `CST-06`) passed on all three machines (4).
- **Not repaired, not shown, limits:** see 2.7 and 5. In particular a task ended **while it holds** the lock leaves it held
  (unchanged by the repair), and the repair has not been shown to remove any of the three freezes.

## 2. Diagnostic Investigation & Reverse Engineering Findings

Offsets are from the start of the code section of `Synchronization` (data fork SHA-256 `8a64dbed6e07…`, 12 928 bytes,
code length `0x2520`) unless another fragment is named. The code is Apple's; only names and a few instruction words are quoted.

### 2.1 The lock (`VERIFIED` by code reading and by the `LockProbe` dumps)

The lock is 20 bytes the caller supplies (`CreateReadWriteLock(lock, options)`): `+0` flags (bit `0x2`: raise the holder's
priority), `+2` critical-section waiters, `+4` event group, `+8` writer task id, `+12` write nesting, `+14` **write waiters**,
`+16` **readers**, `+18` **read waiters**.

- `EnterReadLockedSection` (`0xE64`): the gate lets a reader in if `+12 == 0` **and** `+14 == 0`. Else it raises `+18`,
  leaves the critical section and waits in `WaitForEvents` (group `+4`, mask `0x2000`, no time limit). A normal return takes `+18`
  out again (`0xF80`–`0xF88`) and goes to the gate again. A failed wait returns the error (`0xF50`–`0xF54`) **and leaves `+18` raised**.
- `EnterWriteLockedSection` (`0x798`): the gate lets a writer in if `+12 == 0` and `+16 == 0` (it does not look at `+14`). Else it
  raises `+14` (`0x910`–`0x918`) and waits (mask `0x4000`). A normal return takes `+14` out (`0xA5C`–`0xA68`); a failed wait
  returns the error (`0xA0C`) and leaves it raised.
- `EndReadLockedSection` (`0x1094`): when the readers fall to 0 and `+14 != 0` it sends `0x4000`. It never sends `0x2000`.
  `EndWriteLockedSection` (`0xBB4`): at nesting 0 it sends `0x4000` if `+14 != 0` and `0x2000` if `+18 != 0`.
  `ChangeWriteLockToReadLock` (`0x1208`) sends `0x2000` if `+18 != 0`.
- Writers are woken correctly by this chain: each writer that takes the lock sends the next wake when it ends. Readers
  have no such chain (2.3).

### 2.2 What `SetEvents` does (`VERIFIED`, run in an interpreter)

The option the library uses is "any, clear". `SetFlagsAndScan` (`KernelCore`, `0xADC4`) was run in an interpreter on two
queued waiters: two waiters on mask `0x2000` and `SetEvents(0x2000)` wake **only the first** and leave nothing set; with
`0x6000` and masks `0x4000`/`0x2000` both are woken; with `0x6000` and two `0x2000` waiters one wakes and `0x4000` stays set.
A bit nobody waits for stays set, and a waiter that arrives later takes it and goes on. The time limit of `WaitForEvents` is a
Duration (positive: milliseconds); `0x7FFFFFFF` means for ever; a time-out returns -2415; `DeleteEventGroup` wakes its
waiters with -2401 (`KernelCore` `0xB8F4`, `0xB90C`); a task being ended gets -2417 only if it is still *in* the wait (see 2.4).

### 2.3 Defect 2: the lost reader wake, no task ended (`VERIFIED` live; model `VERIFIED`)

Two or more readers wait behind one writer (`+18 = 2`). The writer's `EndWrite` sends one `0x2000`: one reader is woken
and takes the lock; its `EndRead` sends only `0x4000`. The second reader sleeps until another `EndWrite`, possibly for ever.
Live: `h` (two readers) and `H` (three readers) on the unpatched library: **the first reader gets the lock 10–20 ms after
the writer lets go, the others are stuck** on all three machines (`lp_base3_pm7500`, `lp_base3_pmg3dt`, `lp_base3_pm7100`).
The model test finds the same state by exhaustive search: 3316 states from which no end state is reachable, with 3 readers
and 2 writers, nobody ended, no time-out.

### 2.4 Defect 1: counts left by a task that is ended (`VERIFIED` live)

`TerminateTask` on a task that waits in the lock: the task **never returns from the wait**, so no library code of that task
runs again (`lp_base_pm7500`: "B NEVER CAME BACK"). The count it raised stays: a write waiter leaves `+14 = 1`; a later reader
finds `+14 != 0` and waits for ever, although `+12 = +16 = 0` (scenario `a`, `C=STUCK`; `f`: two readers stuck behind the
leak; `i`: the same with a writer arriving every 300 ms). A leaked `+18` only causes spurious wakes (scenario `b`). A writer
that arrives is not held by `+14` and gets the lock.

### 2.5 Defect 3: option 2 (`VERIFIED` live; the kernel's answer `VERIFIED` by a second review)

At `0x91C`–`0x974` a writer of a lock with option `0x2` that must wait calls `SetTaskPriority(+8, …)`. While readers hold,
`+8` is 0; the kernel finds no task with id 0 and returns -2419; the writer returns at `0x98C` with `+14` raised.
Live: `j` on the unpatched library: `B=RETURNED-EARLY -2419`, `+14` stays 1. `DeviceManagerServer` creates its lock with
options 3 (`STRONGLY SUPPORTED`: the call is at `0x5BB8` of that fragment).

### 2.6 What the message proves — and what it does not (`HYPOTHESIS` for any link)

`RequestReadLock: BeginReadLockedSection returned error.` is printed by the File Manager's `RequestReadLock` when
`BeginReadLockedSection` returns a non-zero status (`STRONGLY SUPPORTED`, read from `FSCommon`). A reader gets a non-zero
status in only these ways: the wait returns an error (-2417 task being ended, -2401/-2419 group gone), the critical section
cannot be entered, or the call was a `Try` call that found the lock busy (-2416). **None of these is a count leaked by a task that
is ended while it waits** (that task never returns and prints nothing). So:

- The message proves that one reader got an error from the master lock, nothing about which.
- It does not show a stale count, a lost wake, who was ended, or that the freeze was a lock hang at all.
- The three freezes ran on batch 20 disks; no `LockProbe`-style dump of the lock was taken in any of them.
- **The link between F-82 and the three freezes is not shown (`UNKNOWN`).** Defects 1 and 2 are the best candidates found
  for a reader that waits for ever on the File Manager's lock; whether they were at work is not known.

### 2.7 Disproven and abandoned steps

| Step | Status | Ruled out by |
|---|---|---|
| "`SetEvents` wakes every waiter" (my first model) | `DISPROVEN` | The interpreter run of 2.2; the liveness result of the first model was void and was redone |
| Repair part 1 alone: a wait that returns an error takes its count out | `DISPROVEN` as a cure (kept as a safety net) | `LockProbe` base run: the ended task never returns, so the code never runs (2.4). It covers only a wait that returns an error |
| Heal at the reader's gate by setting `+14` to 0, with writers that wait for ever | `DISPROVEN` | Model: two live writers counted, the heal zeroes `+14`, the first writer ends without waking the second, which sleeps for ever. Needs every wait bounded |
| An epoch bit in the lock flags so that a slow writer cannot take another's count | `DISPROVEN` as needed | Model mutation: with every wait bounded the epoch changes no result; removed |
| A time-out only when `+12 == 0` | `DISPROVEN` as enough | The lost wake of 2.3 happens with `+12 != 0`; every reader wait is now bounded |
| One heal at the first time-out | `DISPROVEN` | Every wake restarts the second: under a writer every 300 ms the reader would never heal; replaced by a count of passes (3.1) |

### 2.8 Limits of the repair (stated, accepted)

- **A task ended while it holds the lock** (reader or writer; `LockProbe` `d`, `e`) leaves it held. Unchanged on both libraries.
- **A task ended while it waits** leaves its count raised. It is healed for readers (stale `+14`) after about a second; a stale
  `+18` stays raised, so each later read acquisition sends one extra, harmless wake.
- **A timer that ran out just before `DeleteEventGroup`** returns -2415, and the repaired code then enters the critical section of a lock that may be freed.
- **`TryBeginReadLockedSection`** returns busy while the count is stale, and heals nothing; a caller that only tries, with no blocking reader anywhere, can spin for ever (`UNKNOWN`: no caller was searched for).
- **Pager or interrupts-off callers** (`UNKNOWN`): the reader path has no interrupt handling; a bounded wait differs from today's unbounded wait only by a kernel timer.
- The killed timed wait leaves no stale timer (`STRONGLY SUPPORTED`: the termination handler of the event group, `KernelCore` `0xAB6C`, cancels the timer; the F-71 hazard class); `LockProbe` `a` kills such a wait on all three machines and the system went on.
- The model's fidelity to the bytes is only through the interpreter that runs the appended words in the test (3.3).

## 3. Code, Shim, or Patch Changes

### 3.1 The repair (`tools/host/goldenpatch/stage4b.c`, operation `synchronization_waiter_leave`; source `tools/host/goldenpatch/synchronization_waiter_leave.S`)

`:System Libraries:Synchronization`; data fork before `8a64dbed6e07…`, after `c340f1f875ae…` (13 520 bytes); the code
section grows by 592 bytes (148 words, nops at the end) and sites are replaced by branches. Both hashes are pinned, 31 words are
guarded, the `cfrg` entry is checked, a second run changes nothing.

1. **Chain wake** (`0xECC`): a reader that has taken the lock and finds `+18 != 0` leaves the critical section and sends `0x2000`.
2. **Every wait is bounded to 1000 ms** (`0xF24` reader, `0x9E0` writer). A time-out (-2415) goes on as after a wake: the count
   is taken out (never below 0) and the task goes to the gate again (`0xA0C`, `0xF50`).
3. **Other errors** (-2417 and the like): the count is taken out in the critical section (a writer disables and enables
   interrupts as its success tail does and wakes a reader if it was the last write waiter) and the error is returned.
   -2401 and -2419 return at once without touching the lock.
4. **Heal** (`0xEB8`): a reader that has passed the wait three times (a time-out counts as three; byte 61 of its frame),
   with `+14 != 0`, `+12 == 0`, `+16 == 0`, sets `+14` to 0 and takes the lock. A live writer so counted out wakes by its own
   time-out and counts itself in again: a wrong heal costs only time.
5. **Zero checks** (`0xA64`, `0xF84`): `+14` and `+18` are not decremented below 0.
6. **Option 2** (`0x96C`): the `SetTaskPriority` call is skipped when the writer id is 0.

The count `175` of operations and the golden hash are **not** pinned yet (5).

### 3.2 LockProbe (`tests/synclock_probe/lockprobe.c`, `lockprobe.json`)

A Startup Items program without window; lines through `LLDebugStr`. Scenarios: `c` control; `a` write waiter ended, then a
reader, then a writer; `b` read waiter ended; `f` two readers behind the leak; `g` a live writer waits 5 s behind a reader while a new reader arrives; `h`/`H` two/three
readers behind one writer, nobody ended; `i` stale count with a writer every 300 ms; `j` option 2; `d`/`e` holder ended.

### 3.3 Host tests (`tests/unit/test_goldenpatch_rsrc_guard.c`, cases `synlock_*`)

Refusals (wrong hash, word, result), the expected bytes, the real library, unit runs of single routines, and an **exhaustive
search of every interleaving** with the appended words run in an interpreter: up to 3 readers and 2 writers, a reader that
only tries, a nesting writer, a downgrading writer, one task ended (waiting, in transit, after its wake), time-outs, deletion
of the event group. Checks: no reader with a writer, no two writers, counts equal the holders, none below 0, every store inside
the critical section, and from every state an end is reachable. With no task ended and **no time-out at all** nothing is stuck
(the time-out is only the safety net). The unpatched library and a repair without the chain wake are shown stuck.

## 4. Verification Matrix

`LockProbe`, 128 MB, one run per line; `RESULT` lines of the log. Machines: `pm7500` (7500), `pmg3dt` (G3), `pm7100` (7100). "Base" = the batch 20 disk, "fix" = the same with the repaired library.

| Run (log) | Machine | Library | Result |
|---|---|---|---|
| `lp_base_pm7500`, `lp_base_pmg3dt`, `lp_base_pm7100` | all three | base | `a`: **C=STUCK**; control `c` and `b` acquired |
| `lp_base2_pm7500` | `pm7500` | base | `a`, `f` (two readers) **STUCK**; `d` D stuck, `e` C and D stuck |
| `lp_base3_pm7500`, `lp_base3_pmg3dt`, `lp_base3_pm7100` | all three | base | `h`, `H`: first reader 10–20 ms, **the others STUCK**; `a`, `f`, `i` **STUCK**; `j` **RETURNED-EARLY -2419**; `g` acquired, counts 0; `d` D stuck, `e` stuck |
| `lp_fix2_pm7500`, `lp_fix2_pmg3dt`, `lp_fix2_pm7100` | all three | intermediate repair (superseded) | `a` and `f` acquired after about 1 s |
| `lp_fix3_pm7500`, `lp_fix3_pmg3dt`, `lp_fix3_pm7100` | all three | repaired | `h`/`H` all readers 10–20 ms; `a` 990–1000 ms; `f` 970–990 ms and the second 0 ms; `i` about 600 ms; `j` **WAITS**, acquired 10–20 ms after the reader lets go; `g` writer then reader, largest `+14` and `+18` both 1, counts 0 at the end; `d`, `e` unchanged (held lock stays held) |

Stress (`run_cst.py`, tests 3 to 6, repaired library, 128 MB):

| Run ID | Machine | Result |
|---|---|---|
| `20261225_201559_cst_pm7500_only_3_4_5_6` | `pm7500` | **PASS** (intermediate repair) |
| `20261225_201702_cst_pmg3dt_only_3_4_5_6` | `pmg3dt` | **PASS** (intermediate repair) |
| `20261225_203357_cst_pm7500_only_3_4_5_6` | `pm7500` | **PASS** (repair of this report) |
| `20261225_203500_cst_pmg3dt_only_3_4_5_6` | `pmg3dt` | **PASS** (repair of this report) |
| `20261225_203558_cst_pm7100_only_3_4_5_6` | `pm7100` | **PASS** (repair of this report) |

Host tests: `synlock_wrong_hash`, `synlock_wrong_word`, `synlock_wrong_result`, `synlock_patch_ok` (about 4 s; states
between 53 thousand and 3.6 million per configuration), `synlock_real_ok` pass. 
Whole unit suite of the worktree (949 tests, one at a time, with the local assets linked in): 947 passed or were skipped
(skipped = a `*_real_ok` case whose local D11E4 file is absent), 2 failed:
`unit_goldenpatch_partial_cleanup` (the success case: 175 `OP` lines as expected, final hash `662d40d0594d…` is not the
pinned `614148d1aea2…`: **expected, the new hash is not pinned**) and `unit_sha256_golden_match` (the linked asset
disk is the batch 19 one, `2ab0ba5cad62…`, not the checksum list's; not caused by this change, `HYPOTHESIS`: not looked into).
`unit_goldenpatch_moved_file` passes with 174/188 operations. The full chain's final hash `662d40d0594d…` equals the
source-image hash of the CST runs of this report (`pm7500` repaired disk: batch 20 plus this one operation), `VERIFIED`.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line and index link added; chronology and status page unchanged (nothing is promoted).
- **Left for promotion:** (a) build the batch 21 disks with the new operation (175 operations; `goldenpatch` prints 175 `OP`
  lines), and with the other batch 21 operations pin the new `pm7500` golden hash (alone with this operation: `662d40d0594d…`) in `test_goldenpatch_partial_cleanup.c` (the success case fails on the hash until then);
  (b) the two operation counts in `test_goldenpatch_moved_file.c` are already set to 174/188; (c) CST and WS-R on the candidate disks,
  full pass on the three machines; (d) the short stress run was only the four tests; (e) re-run `LockProbe` on the promoted disks.
- Next failure: **the link of the three freezes to F-82 is open.** A freeze of this kind should be examined with a dump of the lock's
  words (`+12` to `+18`) before anything is repaired; the `LockProbe` dump shows the format.

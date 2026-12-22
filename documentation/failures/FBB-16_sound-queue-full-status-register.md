# Copland D11E4 Beta B4 "Appalachia" — Blue Box (68K runtime) Failure FBB-16 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-FBB16-REPORT`  
**Date:** 2026-12-21  
**Target Platform:** All three current builds failed the same way on 2026-12-18. Dissected on `pm7500` (Power Mac 7500, Open Firmware 1.0.5, PowerPC 601), 128 MB, under DingusPPC. Both defects are in machine-independent code.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). Blue Box running Speedometer 3.06 (68K; MacBinary `c4cb72bb…`). Evidence images: scratch copies of the `pm7500` golden of 2026-12-21 (`78069901…`) with the test programs installed (`ia_b4b3_pm7500.img`, `ccab15d4…`), and two experiment images (§3). The reference is System 7.5.5 on the PowerPC reference machine. The golden was only read.  
**Status:** **FAILURE FBB-16 DISSECTED, FIXED AND CLEARED; PROMOTED 2026-12-21 in B4 batch 4 (fix A, `stage4b` op `soundbundle_queue_full_interrupts`; `VERIFIED`). The lengthened resource fork behind Speedometer's warning was [FBB-20](FBB-20_resource-file-length-and-date.md), cleared 2026-12-22.** Two D11E4 defects meet here:
1. **Sound Manager crash.** When a sound channel's command queue is full, D11E4's Sound Manager (`SoundBundle`) "restores" the 68K status register to `$0000`. That clears the supervisor bit, the 68K stack pointer becomes 0 and the program dies. A two-word fix on a scratch system removes the crash.
2. **Resource forks lengthened on disk (numbered FBB-20 by the owner, 2026-12-21).** D11E4 lengthens a launched program's resource fork to the next 4 KB boundary and writes that to the catalog. Speedometer measures its own resource fork, finds it changed, and raises its warning dialog, whose alarm sound fills the queue. On System 7.5.5 the check passes and Speedometer opens its about box.

**Failure-series note:** FBB-16 belongs to the FBB sub-series (68K-runtime failures). It was first seen in the PPC Testers sweep of 2026-12-18 ([findings §5](../research/findings/PPC_Testers_2026-12-18.md#5-programs-from-the-internet-archive)) and numbered by the owner on 2026-12-19.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Launching Speedometer 3.06 ends, before any window appears, with `Unhandled task exception at 0x74E085D0, task 'sPd3', type kStackOverflowException (0x300, data access)` and the alert "The application "Speedometer 3.06" has unexpectedly quit, because an error of type −2,418 occurred." In the halt registers A7 (`r1`) is `0xFFFFFFC0`: the 68K stack pointer was 0 when the 68K emulator switched to native code for a trap. The emulator's address moves from boot to boot (`0x74E085D0`, `0x74E145D0`); the 68K addresses repeat when the programs are opened in the same order.

**What happens (`VERIFIED` unless marked).**
1. **The self-check.** Speedometer's CODE 3 `+0x45DC` compares the result of `GetEOF(CurResFile())` with `345667` and `345693`. 345,667 bytes is exactly its resource fork on disk. On D11E4 the result differs. Speedometer then opens DLOG 9999 ("!!!!WARNING!!!! This application has changed since it was created…", buttons STOP! and Go Ahead). It runs `ModalDialog` with a filter procedure (CODE 3 `+0x4706`) that inverts the STOP! outline and calls `SndPlay(chan, 'snd ' 1000, async = true)` on every 16th call.
2. **The queue fills.** Each asynchronous `SndPlay` adds a `bufferCmd` to the channel's queue. At the crash the queue is full: `qLength` 128, `qHead` = `qTail` = 18, all entries `bufferCmd` (run `20261221_100353`).
3. **The queue-full path.** `SndPlay` → `PumpSndResource` → `__SndDoCommand(noWait = false)`, which retries `InsertInQueue` until there is room. `InsertInQueue` starts with `BlockAllInterrupts()`. In D11E4 that function calls `DisableCooperativeInterrupts` and returns 0. The normal path ends with `EnableCooperativeInterrupts`. The queue-full path instead calls `SetStatusRegister(0)`, which runs the 68K routine `_Debugger; move.w d0,sr; rts` (`A9FF 46C0 4E75`) through `CallUniversalProc` with D0 = 0. It also never re-enables cooperative interrupts.
4. **The stack pointer becomes 0.** `move.w #0,sr` leaves supervisor mode, so A7 becomes the user stack pointer, which is 0. The `rts` takes its return address from address 0. The next Mixed Mode switch builds its native frame at A7 − 64 = `0xFFFFFFC0` and faults (§2.4).

**Proof (`VERIFIED`, experiments).**
- **Sound Manager fix.** In a scratch `SoundBundle`, the queue-full path's call was pointed at `EnableCooperativeInterrupts` (two words, §3). Then the unmodified Speedometer shows its warning dialog with no exception and no message (run `20261221_095524`). Whether the dialog then responds is §2.6.
- **Reference.** On System 7.5.5 the unmodified program opens its about box ("Speedometer 3.06 by Scott Berfield"; run `20261221_085929_X-RL_refppc`).

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

| Hypothesis | Disproof |
|---|---|
| The same menu-drawing recursion as FBB-17 | The stack holds no menu frames. A7 is 0, not at the guard page, and the task is `'sPd3'`. |
| Speedometer's own FPU test (`fnop`/`fsave` in CODE 4 `+0x2B2`, the only instruction that loads A7) runs because D11E4 reports `HWCfgFlags` = `$FFFF` | That code belongs to Speedometer's built-in Gestalt replacement. It is used only when `_Gestalt` and `_Unimplemented` share an address, which is not true on D11E4 (FBB-14). The jump table at the crash shows CODE 2, 5, 6 and 7 never loaded, and CODE 6 holds all 162 FPU instructions. D11E4's Gestalt answers `'fpu '` = 0. |
| Synchronous sound would avoid the crash (experiment 1) | Patching Speedometer itself trips its self-check, so that experiment never reached the sound (run `20261221_094222`). |

### 2.2 Where Speedometer is when it dies (`VERIFIED`, halt captures)

- **Reproducible addresses.** Runs `20261221_090913`, `_092724` and `_093355` open SimpleText 1.3 then Speedometer on `ia_b4b3_pm7500.img`. In all three, A5 = `0x03F48B72`, A6 = `0x0364C4A0`, A0 = `0x0364C6D0`, A4 = `0x03ED1E50` and the 68K PC = `0x75166CA2`.
- **Unreadable task.** The nub cannot read the halted `'sPd3'` task (every reply −27,321). The kernel halt that follows can read memory, and all reads below were taken there.
- **Loaded code.** The jump table (A5 + 32 …) shows CODE 1, 3 and 4 loaded. CODE 3 sits at `0x03EC9890` and CODE 4 at `0x03ED0B70` (matched byte for byte against the program's resources).
- **The 68K stack.**
  - **Filter call.** At `0x0364C69C`: return address `0x0364C6D0` (an `FE12` native-return stub, which A0 still points at), then `0x0364C85C` (`&itemHit`), `0x0364C784` (`&theEvent`), `0x03ED1E50` (`theDialog`), then 2 bytes of Boolean result. That is a native `ModalDialog` calling the 68K filter.
  - **The dialog.** A4 = `0x03ED1E50` is a color GrafPort (`portVersion` `$C000`, `portRect` 0, 0, 200, 240).
  - **The sound call.** `0x03ECDFE0` = CODE 3 `+0x4750`, the return from the filter's `_SndPlay`. Native frames from `0x0364C600` down to `0x0364C4A0` chain to the odd switch marker `0x0364C67B`, i.e. the 68K SP at that `_SndPlay`.
- **`PC 0x75166CA2`.** It is 2 bytes into an `FE11` word in TrapTable's data. The toolbox trap table's `$AAFE` (Mixed Mode magic) slot points there: it is how the emulator enters native code from a routine descriptor.

### 2.3 Speedometer's self-check and warning (`VERIFIED`, disassembly of `Speedometer 3.06` `c4cb72bb…`)

```
CODE 3 +45DC  link   a6,#-28 ; movem.l d4-d7/a4,-(sp)
       +45E4  move.l #345667,d7
       +45EA  move.l #345693,d6
       +45F0  jsr    +4764          ; CurResFile ($A994), then GetEOF glue (A5+882 -> CODE 4 +050A: _GetEOF $A011, returns ioMisc)
       +45F6  cmp.l  d5,d7 ; beq ok
       +45FC  cmp.l  d5,d6 ; beq ok
       +4602  GetResource('snd ',1000) ; DetachResource
       +461A  SndNewChannel(&chan, sampledSynth, initMono, NIL)
       +462E  GetNewDialog(9999, NIL, -1) ... ModalDialog(filter) ...
```

- **The filter procedure** (CODE 3 `+0x4706`, jump-table entry A5 + `0xEA`). On every 16th call it calls `GetDialogItem(1)`, then `InverRoundRect`, then `SndPlay(chan, snd, true)` (`+0x474A`). It always returns false.
- **The channel and sound.** `SndNewChannel` passes no callback routine. `'snd '` 1000 is a format-1 sampled sound: one `bufferCmd`, 5,563 bytes at 5.5 kHz.
- **The GetEOF glue.** It stores `ioMisc` whatever the error is.
- **Why the check fails on D11E4.** See §2.5.

### 2.4 The Sound Manager's queue-full path (`VERIFIED`, disassembly of `System Libraries:SoundBundle` `e4bea6d5…`, code section at file `+0x2110`)

| Function | Code offset | What it does |
|---|---|---|
| `__SndPlay` | `+0x4658` | Sends the resource's commands through `PumpSndResource` (`+0x74B0`). If `async` is false, it then spins until the queue is empty. |
| `__SndDoCommand` | `+0x48F4` | `do { full = InsertInQueue(chan, cmd); } while (full && !noWait)`, then `ProcessNextCmd` |
| `BlockAllInterrupts` | `+0xC334` | `DisableCooperativeInterrupts()` (Kernel import), returns **0** |
| `InsertInQueue` | `+0x7290` | `old = BlockAllInterrupts()`. If `qHead == qTail`: `SetStatusRegister(old)` at `+0x72CC` and return 1. Otherwise insert the command, then `EnableCooperativeInterrupts()` at `+0x7368` and return 0. |
| `SetStatusRegister` | `+0xC3A8` | Copies 6 bytes of 68K code to its stack and calls them with `CallUniversalProc(code, 0x1002, sr)` |

- **The procInfo.** `0x1002` is register-based with one 2-byte parameter in D0.
- **The 68K routine.** It comes from data (TOC − `0xB8` → Ghidra `0x10021508`): `A9FF 46C0 4E75`, i.e. `_Debugger`, `move.w d0,sr`, `rts`.
- **What is left over.** D11E4 moved this library's interrupt masking from the 68K status register to cooperative interrupts, but the queue-full path still restores a status register. The value it restores is `BlockAllInterrupts()`'s constant 0. That path also leaves cooperative interrupts disabled.

**Dynamic match (`VERIFIED` / `STRONGLY SUPPORTED`).**
- **Registers (`VERIFIED`).** At the halt D0 = 0 (the SR value), A7 = 0, and r30/r7 = `0x75162F58`. That address is the routine descriptor of `_LayerDispatch` (`$A829`; TrapTable data `+0x4F18`).
- **Address 0 after the crash (`VERIFIED`).** Low-memory word 0 reads `0x75162F5A`, the return address an A-line dispatch of that descriptor pushes. It was pushed at A7 4 → 0.
- **How the PC got there.**
  - **Word 0 (`VERIFIED`).** A probe program read low-memory words 0 and 4 on a scratch copy of the same golden: both hold `0x012EA488`, which points at `02020000 00000000 …` (run `20261221_101249_X-RN_copland_pm7500`).
  - **The path (`HYPOTHESIS`).** The `rts` therefore resumes at `0x012EA488`, in the R1 library's area. That execution ends by entering `_LayerDispatch`'s descriptor; R1's `_LayerDispatch` front end (FBB-4) passes unknown selectors there. The instructions between were not traced.

### 2.5 Why the self-check fails: D11E4 lengthens launched programs' resource forks on disk

**A scratch probe program (`VERIFIED`).** RefNumProbe, built for this, logs what the File Manager reports for its own file. Runs `20261221_101249_X-RN_copland_pm7500`, `20261221_102333_X-RN_copland_pm7500` and `20261221_101910_X-RN_refppc`; logs in each run's `extracted/` folder.

| Value | D11E4 | System 7.5.5 |
|---|---|---|
| `CurResFile` (= `apRefNum`) | 3 | `$10E6` |
| `_GetEOF` on it | noErr, **4,096** | noErr, 2,418 (the true length) |
| `_GetFCBInfo` on it | resource fork, EOF = physical length = `$FFFFFFFF` | resource fork, EOF 2,418, physical 24 KB |
| `_GetFileInfo` resource fork (2nd probe, fork written as 2,982 bytes) | logical **4,096**, physical 4,096 | — |
| `_GetFileInfo` data fork (1,234 bytes) | logical 1,234, physical 4,096 (correct) | — |

- **Data forks** are reported correctly.
- **The resource fork's catalog length** was already 4,096 when the probe first ran, and the post-run disk still shows 4,096.
- **The R1 refNum shim** (FBB-7) is not involved: D11E4 returns no error, so the shim's −51 path never runs.

**Post-run disks (`VERIFIED`, `hls -l` on the disks the harness kept).** Each program that ran had its resource fork lengthened to the next multiple of the volume's 4 KB allocation block, and its modification date set:
- Speedometer 3.06: 345,667 → **348,160** (`20261221_090913…/scratch.img`, `20261221_095524…/scratch.img`);
- SimpleText 1.3: 170,003 → **172,032** (same disks);
- RefNumProbe: 2,982 → **4,096**.

Files the programs did not open (Speedometer's "Machine Records") keep their length. So on D11E4 Speedometer's resource fork really is 348,160 bytes long when it measures it, and its warning is accurate: the system changed it.

**What the added bytes are (`VERIFIED`).** In the 348,160-byte copy, the first 345,667 bytes are identical to the original. The 2,493 added bytes are all zero. The new length, `0x55000`, is the end of the 4 KB page that holds the end of the resource map (map `0x53675`–`0x54643`).

**When the length comes back (`VERIFIED`, run `20261221_111601_cmp_20261221_111314_pm7500_fbb1617_fixA`).** On a disk where the programs quit normally (Speedometer with fix A, BBEdit, SoundApp, Navigator), every resource fork is back at its true length after the run. Speedometer is 345,667 again. Only the modification dates changed. The padded lengths above were left by programs that crashed (FBB-16, FBB-17) or never closed their resource file. So:
- while a program runs, its resource fork reads as page-rounded, and that is what Speedometer measures;
- a normal close trims the fork back;
- a crash leaves the padding on disk;
- the modification date changes on every open. The Finder opening a program's resource fork to draw its icon is enough; in that run the dates changed for programs that had not been launched yet.

**Not caused by our HFS patch (`VERIFIED`, run `20261221_113520_cmp_20261221_113520_pm7500_fbb20_ctl`).** Our op `hfsfs_mapped_append` changes HFSFileSystem's mapped-file paths. With D11E4's original HFSFileSystem (`dae63d58…`) on an otherwise identical image, Speedometer shows the same warning; the frame is pixel-identical to the fix-A run's (`20261221_113115`).

**When it happens (`VERIFIED`, probe EOFProbe, runs `20261221_114651_X-EOF_copland_pm7500` and `20261221_114927_X-EOF_refppc`).** The probe creates files with a 2,982-byte resource fork and logs `_GetEOF` and `_GetFileInfo` after each step:

| Step | D11E4 | System 7.5.5 |
|---|---|---|
| After `OpenRFPerm`, read/write (perm 3) | **4,096** (catalog too) | 2,982 |
| After `OpenRFPerm`, read-only (perm 1) | **4,096** (catalog too) | 2,982 |
| After `Get1Resource` | 4,096 | 2,982 |
| After `CloseResFile` | 2,982 | (not logged) |
| Plain `_OpenRF`, no Resource Manager | 2,982 | 2,982 |
| A fork of exactly 4,096 bytes, perm 3 | 4,096 | 4,096 |

So the length grows the moment the Resource Manager opens the file, read-only or not, and only through the Resource Manager.

**Where it happens (`VERIFIED`, read from the binaries).**
- **The Resource Manager maps the fork.** CoreResources (`94f44b03…`) opens a resource file as a container (`TModernContainer::InitContainerCommon`, code `+0x18DA4`):
  - it reads the fork's length with a stream `GetEOF` and keeps it at `+0x60`;
  - it opens the fork as a mapped file (`FSMappedFileOpenWithConstraints`, a request to the file system server) and maps it as a kernel area of length + 8 KB;
  - it reads the map, at the end of the fork, through that mapping;
  - its destructor (`+0x191AC`) deletes the area and sets the exact length back with `FSMappedFileSetAbsoluteEOF(file, +0x60)`; that is its only call that sets a length on a mapped file.
- **Reading a mapped page grows the fork.** FSCommon (`d77e5afe…`) `DoBackingRead` (code `+0xA124`) serves page-ins of mapped files. After it reads a page, if the mapping has write or extend permission (backing object flags `& 0xC00`) and the page ends past the fork's logical EOF, it sets the logical EOF (fork control block `+0x4C`) to the page's end and marks the fork dirty (code `+0xA600`–`+0xA68C`). Reading the map pulls in the last page, so the fork grows to the page boundary at open. The Resource Manager's mappings carry those permissions even for a read-only open.
- **The date.** Setting a length marks the fork dirty even when the length does not change (`StreamOrMappedFileSetEOF`, HFSFileSystem `+0xBC30`), and `FlushForkFileCB` then stamps the modification date (`GetDateTime`). The destructor's trim therefore changes the date on every Resource Manager open and close.
- **Why removing the growth loses no data (`VERIFIED` code paths).** Past the logical EOF, the cache still reads and writes whole allocated blocks:
  - `ReadInvalidBlocks` and the write-back path (`DoBackingWrite`, `WriteDirtyBuffer`) never test the logical EOF;
  - `ForkMapPosition` (HFSFileSystem) refuses only positions past the physical length;
  - when a page lies past the physical length, `DoBackingRead` still grows the allocation.
  CoreResources reads through the stream path only in `GetForkVersion`, at open, and writes through it only when it creates a new resource file. Everything else goes through the mapping, and the destructor sets the final length.
- Our HFS op is not involved (control run above).

**Scope.** Every 68K program launched on D11E4 has its resource fork's length reported page-rounded while it is open. Any open-close cycle, the Finder's included, changes its modification date, and a crash leaves the padding on disk. This matters beyond Speedometer: self-checking programs, checksum and virus checkers, backup programs that go by dates, and anyone comparing files. The owner numbered this FBB-20 (2026-12-21).

### 2.6 After the Sound Manager fix (`VERIFIED`, run `build/fbb16_probe/runs/20261221_101538_sp306_pm7500`)

- **Setup.** The image is a scratch copy of the experiment 2 image (fixed `SoundBundle`, unmodified Speedometer).
- **The warning dialog.** It was still up and drawn 20 s after launch.
- **Go Ahead.** A click on it closed the dialog. Ten seconds later Speedometer's about box ("Speedometer 3.06 by Scott Berfield", OK and More…) was in front with Speedometer's menus.
- **Nub.** `result.json` holds no `0x0451` and no `0x044d` events.
- **Conclusion.** The fix turns the crash into the 7.5.5 behaviour: `SndPlay` waits for room, and the program carries on.

### 2.7 System 7.5.5 (`VERIFIED`, reference run)

Run `20261221_085929_X-RL_refppc`: the unmodified Speedometer 3.06, installed on a scratch copy of the reference disk, opens its about box ("Speedometer 3.06 by Scott Berfield", OK and More…). Its menus are File, Edit, Tests, Analysis, Utilities and Windows (`sp306_plus10.png`).

## 3. Code, Shim, or Patch Changes

**No change is committed or promoted.** Experiments only, on scratch copies:

| Experiment | Change | Image | Result |
|---|---|---|---|
| 1 | Speedometer CODE 3 `+0x474D` `01` → `00` (synchronous `SndPlay`), file offset `0x622F` | `ia_fbb16_exp1_pm7500.img` `fa24736d…` | The self-check caught the change: warning dialog, no sound path reached |
| 2 | `SoundBundle` `InsertInQueue` `+0x72CC`: `480050DD 60000000` (`bl SetStatusRegister; nop`) → `48015EBD 80410014` (`bl` EnableCooperativeInterrupts glue `+0x1D188`; `lwz r2,20(r1)`), the same pair as the normal path at `+0x7368`. Data fork offset `0x93DC`; resource fork and type/creator unchanged. | `ia_fbb16_exp2_pm7500.img` `442e235f…` | No exception, no message; warning dialog shown |

**Fix options for the owner:**

| Part | Option | What changes |
|---|---|---|
| Sound Manager | **A. Re-enable instead of restoring SR** (experiment 2) | The queue-full path calls `EnableCooperativeInterrupts`, as the normal path does. `SndPlay` then waits for room, as on 7.5.5. |
| Sound Manager | B. Leave it | Any program that fills a sound queue crashes. |
| Resource-fork padding | **C. Trace, then fix at the source** | Trace where the EOF grows during a launch, then make the container keep the fork's true length (CoreResources or the mapped-file layer). The only option that stops D11E4 from changing users' files. |
| Resource-fork padding | D. Report the recorded length to `_GetEOF` | Hides the symptom from programs like Speedometer; files on disk still change. |
| Resource-fork padding | E. Leave it | Speedometer keeps warning; with option A it then plays its alarm and continues when the user clicks Go Ahead (§2.6). |

**Owner's choices (2026-12-21):** A for the Sound Manager. The lengthening is a separate defect that touches every program; the owner numbered it **FBB-20** and chose C, to trace it and fix it at the source. FBB-20 gets its own deep dive when it is cleared.

## 4. Verification Matrix

| Run / Task ID | Machine | Image | RAM | Flags | Log signature | Screenshot | Verdict |
|---|---|---|---|---|---|---|---|
| `20261218_172021_pmg3dt_ia`, `20261218_173958_pm7100_ia` | `pmg3dt`, `pm7100` | `ia_<machine>.img` (12-18 goldens) | 128 MB | `run_ia.py` | task `'sPd3'`, `kStackOverflowException`, −2,418 | [findings §5](../research/findings/PPC_Testers_2026-12-18.md#5-programs-from-the-internet-archive) | **FAIL** (baseline) |
| `20261221_090913_pm7500_fbb16_r1` | `pm7500` | `ia_b4b3_pm7500.img` `ccab15d4…` | 128 MB | `capture_halts_after`; 64 KB of TrapTable data | `… at 0x74E085D0, task 'sPd3', type kStackOverflowException`; A7 = `0xFFFFFFC0`, D0 = 0 | `screenshots/2026-12-21/20261221_090913_cmp_20261221_090913_pm7500_fbb16_r1/cmp_speedometer306_1_launch.png` | **FAIL** (dissection) |
| `20261221_092724_pm7500_fbb16_r2`, `20261221_093355_pm7500_fbb16_r3` | `pm7500` | same | 128 MB | stack, jump table, CODE and low-memory reads | same; `HWCfgFlags` `$FFFF`, Line-F vector `$FFFFFFFF` | — | **FAIL** (dissection) |
| `20261221_100353_pm7500_fbb16_q` | `pm7500` | same | 128 MB | channel read through `CurrentA5 − 12494` | queue full: `qLength` 128, `qHead` = `qTail` = 18 | — | **FAIL** (dissection) |
| `20261221_094222_pm7500_fbb16_exp1` | `pm7500` | experiment 1 `fa24736d…` | 128 MB | — | no exception; warning dialog | `screenshots/2026-12-21/20261221_094222_cmp_20261221_094222_pm7500_fbb16_exp1/cmp_speedometer306_2_plus10s.png` | **INCONCLUSIVE** |
| `20261221_095524_pm7500_fbb16_exp2` | `pm7500` | experiment 2 `442e235f…` | 128 MB | — | no `0x044d`, no `0x0451` for Speedometer; warning dialog | `screenshots/2026-12-21/20261221_095524_cmp_20261221_095524_pm7500_fbb16_exp2/cmp_speedometer306_2_plus10s.png` | **PASS** (no crash; experiment only) |
| `20261221_101249_X-RN_copland_pm7500`, `20261221_102333_X-RN_copland_pm7500` | `pm7500` | scratch copies of the `pm7500` golden + RefNumProbe | 128 MB | scratch driver `X-RN` | `_GetEOF` on own resource fork = 4,096; catalog `ioFlRLgLen` 4,096 (written 2,982) | `build/compare/runs/20261221_102333_X-RN_copland_pm7500/` | **FAIL** (wrong length) |
| `20261221_101910_X-RN_refppc` | 7.5.5 PowerPC reference | scratch copy of the reference disk + RefNumProbe | — | scratch driver `X-RN` | `_GetEOF` = 2,418 (true length) | `build/compare/runs/20261221_101910_X-RN_refppc/` | **PASS** (reference) |
| `build/fbb16_probe/runs/20261221_101538_sp306_pm7500` | `pm7500` | copy of experiment 2 | 128 MB | scratch driver, clicks Go Ahead | warning dialog, then about box; no `0x0451`/`0x044d` | `build/fbb16_probe/runs/20261221_101538_sp306_pm7500/` | **PASS** (experiment only) |
| `20261221_111314_pm7500_fbb1617_fixA` | `pm7500` | `ia_fbb1617_fixA_pm7500.img` (FBB-16 A + FBB-17 A on the batch-3 golden; its `SoundBundle` `0d58394c…` is byte-identical to the promoted golden's) | 128 MB | `run_ia.py` | no `0x044d`, no `0x0451` | `screenshots/2026-12-21/20261221_111314_cmp_20261221_111314_pm7500_fbb1617_fixA/` | **PASS** (fix) |
| `20261221_115134_pm7500_b4b4_ia` | `pm7500` | batch-4 staged image + IA programs (`61557658…`) | 128 MB | `run_ia.py` (gate) | no `0x044d`, no `0x0451`; the warning dialog (FBB-20) | `screenshots/2026-12-21/20261221_115134_cmp_20261221_115134_pm7500_b4b4_ia/` | **PASS** (gate) |
| `20261221_155536_cst_pm7500_all`, `20261221_155731_cst_pmg3dt_all`, `20261221_155921_cst_pm7100_all` | all three | batch-4 staged `460e1f16…` / `77dc4083…` / `940607f8…` | 128 MB (`pm7100` 136) | `run_cst.py --image` | `VERDICT PASS`, 0 unexpected | — | **PASS** (gate) |
| `20261221_160020`, `20261221_160120`, `20261221_160218` (WS-R) | all three | same | same | `wssrsrc` 124 cases | 94 of 124 pass on each, every case's verdict as batch 3 (F-35 to F-38 known) | — | **PASS** (no new or changed failure) |
| Promotion, 2026-12-21 16:37 | all three | goldens now `pm7500` `460e1f162ef2…`, Gossamer `77dc4083b8f7…`, `pm7100` `940607f8d24b…`; `hfscheck` 0 problems on each; previous goldens kept as `*.pre_b4b4.img` | — | — | — | — | **PROMOTED** |
| `20261221_085929_X-RL_refppc` | 7.5.5 PowerPC reference | scratch copy of `s755_reference_programs_v1.img` | — | scratch driver `X-RL` | about box, no alert | `build/compare/runs/20261221_085929_X-RL_refppc/screenshots/sp306_plus10.png` | **PASS** (reference) |

## 5. Synchronized Documentation & Next Failure Isolation

- **Records (2026-12-21, promotion).** The ledger row, the failures index, the status page, the chronology (B4 batch 4) and the CHANGELOG are updated. The fork lengthening is FBB-20 (its own ledger row; part 1 of a fix is built and waits for its probe runs).
- **Related findings.**
  - D11E4 leaves `HWCfgFlags` at `$FFFF` (every hardware bit set, FPU and A/UX included) and the Line-F vector at `$FFFFFFFF` (`VERIFIED`, run `20261221_093355`). Both come from `LowMem`'s `$FF` fill (F-24). Neither is part of this failure, but a program that reads `HWCfgFlags` directly would take wrong paths. They are listed for the owner, not numbered.
  - The project's R1 library installs handlers for vectors 2–9 only.

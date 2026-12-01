# Copland D11E4 Beta B3 "Piedmont" — `pm7500` & Beige G3 (`pmg3dt`) Failure F-23 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-F23-REPORT`  
**Date:** 2026-11-30  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) and Beige Power Mac G3 Desktop (`pmg3dt`, Open Firmware `2.0f1`, PowerPC `750` / Grackle / Heathrow / ATI Rage II+)  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"; `copland_b3_piedmont_256mb_pm7500.img` `43795141…` and `copland_b3_piedmont_256mb_gossamer.img` `178327e8…`, both rebuilt with `F-23a`/`F-23b` from `copland_b2_outer_banks.img` `04057473…`)  
**Status:** **FAILURE F-23 DISSECTED & CLEARED LIVE (`VERIFIED`)** — the `WindowNudging.c` assert cascade (lines `685`, `708`, `397`, `320`, `121`) is gone on both machines; the `kTrapException` loop is `DISPROVEN` as an OS failure (harness defect, fixed earlier); the remaining debug output was traced and triaged as benign (§2.6), and STRESS-07 is `SURVIVED (0)`  

**Failure-series note:** F-23 belongs to the **Beta-stage F-Series** (owner decision 2026-11-30; see AGENTS.md rule 6). It was isolated in Beta B2-S and deferred to Beta B3 by [ADR-0008](../../decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md).

---

## 1. Executive Summary

**Symptoms (`VERIFIED`, 2026-11-30).** `STRESS-07` (GXSlidemaster running, Monitors CP *Grays*/*Colors*/*Options…*) produced, on both machines and on every colour-depth change, the Display Manager DebugStr `0x0451` "about to adjust" followed by the PrintfMsg assert cascade `WindowNudging.c:685` (`exception_DefaultNudgeWindowHandler_GetProcessInformation`) → `:397` (`exception_SendNudgeWindowEvent_AESendEventToSelf`) → `:320` → `:121` → `WindowEvents.c:976` (`!EmptyRgn(rgnToUpdate)`), then `CoreClassicButtons.c:590` (`false`) when *Options…* opened. The original isolation (harness commit `35b419e`, run `20261130_012130`) also showed "Unhandled task exception at `0xC010C348` … `kTrapException`" and an endless "Unhandled non-task exception at `0xC0005D60`" loop.

**Root causes.**
1. **The trap loop was a harness defect, not an OS failure (`DISPROVEN` as OS failure; `VERIFIED`).** The harness ACKed retransmitted LLNub notifications twice; the stale ACK failed the next `DoNubTransaction` (−27130). With ACK-once (runs `20261130_171500` `pm7500`, `20261130_173824` `pmg3dt`) there is no `kTrapException` and no `0xC0005D60` loop.
2. **`F-23a` — uninitialised `ProcessInfoRec` (`VERIFIED`).** `DefaultNudgeWindowHandler` (`System Libraries:Windows:Windows`, code `+0x12b94`) passes a stack `ProcessInfoRec` to `GetProcessInformation` without setting `processInfoLength`, `processName` or `processAppSpec`. The D11E4 `Processes` client returns `paramErr` (−50) unless `processInfoLength == 0x3c`, so the handler fails at line `685` on every nudge. The same library's `SetupContextLayer` initialises the record correctly.
3. **`F-23b` — Apple-event parameter type mismatch (`VERIFIED` in the binary; live effect `VERIFIED`).** Both nudge senders (`SendNudgeWindowEvent`, `NudgeWindowRangeInOtherContext`) put keys `'brgn'` and `'obnd'` as `typeRegionClass` `'rgnc'`. Both receivers (`DefaultNudgeWindowHandler`, `NudgeWindowRangeInContextHandler`) ask `AEGetParamPtr` for `typeType` `'type'`. Once `F-23a` was in, the handler failed at the next check, line `708` (`exception_DefaultNudgeWindowHandler_AEGetParamPtr_kAEBoundingRegion`).

**Fix and status.** Two byte patches in the Windows fragment, applied by [b2s_golden_patcher.py](../../../tools/image-analysis/b2s_golden_patcher.py) (`F-23a`: 56 bytes, all asserts kept; `F-23b`: 4 × 8 bytes). With both, `STRESS-07` on `pm7500` (run `20261130_182119`) and `pmg3dt` (run `20261130_182323`) shows **no `WindowNudging.c` assert at all**; depth changes take effect on screen and the system keeps running. The harness now passes first-chance task exceptions the way Apple's debugger does (op 105 with `W = 1`, §3.2). The three PrintfMsgs that remained ("about to adjust", `WindowEvents.c:976`, `CoreClassicButtons.c:590`) were traced to their callers with a new harness capability and confirmed benign (§2.6). They are now recorded but not counted, so STRESS-07 is `SURVIVED (0)` on the fixed image.

---

## 2. Diagnostic Investigation & Reverse Engineering Findings

Binaries were extracted read-only from `copland_b3_piedmont_256mb_pm7500.img` with `extract_pef.py`, seeded with traceback-table names (`tb_seed.py`) and analysed headless in Ghidra 12.1.4 (`PowerPC:BE:32:default`, code section at `0x10000000`). The Windows fragment is byte-identical in all four golden images used (B2-S `pm7500`/Gossamer and B3 `pm7500`/Gossamer: SHA-256 `2a3cac6ef1dcd816…`), so the B2-S baselines compare directly with the B3 fix runs.

| Fragment | SHA-256 | Code section |
|---|---|---|
| `System Libraries:Windows:Windows` | `2a3cac6ef1dcd81634b0dc7fe160415d6832fd784e230bf407aabd13b4509afa` | file `+0x3020`, 139 636 B, 427 named functions |
| `System Libraries:Processes` | `30f464ce77c5592392794009a03c62797cdc77bf2fd7d330b45333e6ef5cdf07` | file `+0x80`, 18 340 B |
| `Server Libraries:ProcessServer` | `66e3175dbd5dc39aff399430f2b342a79d7dcc80fdaa8fea3ab1c1dd133dcda1` | file `+0x80`, 29 892 B |
| `KernelCore` | `8181a09947a4855cdd8254f39d35e576ada3b3d36e03d2222c48fca14ab80f9d` | file `+0x1370`, 390 116 B |
| `System Libraries:Debugger` | `0309ad75601d87f1661bd65ccf006aad170377a718a2b2f828224275e005e188` | file `+0x300`, 3 424 B |
| `System Libraries:CoreMenusAndControls:CoreClassicButtons` | `1ad85632f8b131a1d486cccfd6c52f1da1b9737f1ff6774a8e4b6c0c8adcab8d` | file `+0x4f0`, 9 768 B |

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

| Hypothesis | Test | Result |
|---|---|---|
| The `0xC010C348` `kTrapException` + `0xC0005D60` loop is an OS crash caused by the depth change | Re-ran `STRESS-07 --auto-continue-llnub` with the ACK-once harness: `20261130_171500` (`pm7500`), `20261130_173824` (`pmg3dt`) | **DISPROVEN** — no `kTrapException`, no `0x044d`, no loop; the `WindowNudging.c` asserts remain. `0xC010C348` is `DebugStr`'s `twle r1,r1` (Debugger code base `0xC010C300` + `0x48`). |
| `GetCurrentProcess` fails (no PSN for the calling context) | Disassembly: its failure branch asserts line `680` (`li r9,0x2a8` at `0x10012c08`) | **DISPROVEN** — line `680` never appears in any run; only `685` does. |
| `GetProcessInformation` fails because the process is unknown to the Process Manager | Client code read (§2.3); fix run `20261130_181459` | **DISPROVEN** — the client rejects the call before any server lookup; initialising the record removes line `685` on both machines. |
| The nudge failure is what produces `WindowEvents.c:976` | Fix runs `20261130_182119` / `20261130_182323` | **DISPROVEN** — `976` still follows every depth change with the nudge path fully working; its caller is `ValidateWindowRgn` (§2.6). |
| The harness's earlier pairing of "about to adjust" with the halt means the Display Manager is at fault | Strict-mode run `20261130_171248` vs `--auto-continue-llnub` | **DISPROVEN** — "about to adjust" is a plain DebugStr (`0x0451`); Power Mac Debugger keeps a task halted after a PrintfMsg until Continue, so strict mode never resumes. |

### 2.2 The Assert Site — `DefaultNudgeWindowHandler` Line 685 (`VERIFIED`)

`DefaultNudgeWindowHandler` = Ghidra `0x10012b94` = code `+0x12b94`. It has no direct callers; its only reference is data at `0x10022858` (consistent with a handler TVector installed with the Apple Event Manager, `HYPOTHESIS`). The calls on entry, from `disassemble_function` (each assert block is `li r3,'?*?*'…; li r9,<line>; bl DebugAssert` followed by `b 0x100131ec`, the epilogue that returns the stored error):

```
10012bc4  addi r3,r1,0x3c          ; &psn
10012bc8  bl   GetCurrentProcess   ; glue 0x10021260
10012bdc  bne  -> line 680 assert  (li r9,0x2a8 @ 0x10012c08)
10012c1c  addi r3,r1,0x3c          ; &psn
10012c20  addi r4,r1,0x48          ; &info  (ProcessInfoRec)
10012c24  bl   GetProcessInformation ; glue 0x10021710 -> import Processes:GetProcessInformation
10012c38  bne  -> line 685 assert  (li r9,0x2ad @ 0x10012c64)
10012c7c  lwz  r4,0x18(r3)         ; info.processMode
10012c80  rlwinm. r4,r4,0,29,29    ; & modeDisplayManagerAware (0x4) -> skip nudge if set
```

Nothing between the prologue and `0x10012c24` writes to `r1+0x48..0x83`. The only stores are the byte flags at `r1+0x38`/`0x39` and `GetCurrentProcess`'s 8-byte PSN at `r1+0x3c`. The record layout matches the D11E4 `Processes.h` `ProcessInfoRec`: `processInfoLength` `+0x00`, `processName` `+0x04`, `processMode` `+0x18`, `processAppSpec` `+0x38`, size `0x3c`. `modeDisplayManagerAware = 0x00000004`.

**Control in the same binary (`VERIFIED`):** `SetupContextLayer` (code `+0xaac`) prepares its record correctly before the only other call to the same glue:

```
10000b8c  li   r5,0x3c ; stw r5,0x44(r1)    ; processInfoLength = sizeof(ProcessInfoRec)
10000b98  li   r6,0x0  ; stw r6,0x4(r4)     ; processName = nil
10000ba0  stw  r6,0x38(r4)                  ; processAppSpec = nil
10000ba8  bl   GetProcessInformation
```

### 2.3 Why `GetProcessInformation` Fails — `Processes` Client (`VERIFIED`)

`_eGetProcessInformation` (`System Libraries:Processes`, code `+0xdf0`):

```
10000e78  lwz  r3,0x108(r1) ; cmpwi r3,0 ; beq -> return -50   ; PSN == nil
10000e84  lwz  r4,0x10c(r1) ; cmpwi cr1,r4,0 ; bne cr1,...     ; info == nil -> -50
10000ea0  lwz  r6,0x0(r5)                                     ; info->processInfoLength
10000ea4  cmplwi cr6,r6,0x3c
10000ea8  beq  cr6,0x10000eb8                                 ; == 0x3c -> SendMessageSync to ProcessServer
10000eac  li   r3,-0x32                                       ; else paramErr
```

Whenever the garbage in `processInfoLength` is not `0x3c`, the call returns `paramErr` (−50) without contacting `ProcessServer`. On the success path the client also copies the name into `info->processName` (`BlockMoveData`, 32 B) and the FSSpec into `info->processAppSpec` (70 B) whenever those pointers are non-nil. An uninitialised record that happened to pass the length check would therefore write through two garbage pointers (`STRONGLY SUPPORTED` from the decompile; it never happened in any run because the length check always failed). The assert text does not carry the error code, so the value −50 is `STRONGLY SUPPORTED` (the only failure the client can return before the server call besides the nil checks, which cannot fire here), and the removal of line `685` by `F-23a` is the live confirmation.

### 2.4 Second Layer — `'brgn'`/`'obnd'` Type Mismatch, Line 708 (`VERIFIED`)

With `F-23a` in (runs `20261130_181459` `pm7500`, `20261130_181702` `pmg3dt`), line `685` disappeared and the cascade began at line `708` (`exception_DefaultNudgeWindowHandler_AEGetParamPtr_kAEBoundingRegion`), then `397` → `320` → `121` → `976`.

| Function (code offset) | Key | Type passed | Line on failure |
|---|---|---|---|
| `SendNudgeWindowEvent` (`+0x12148`, `AEPutParamPtr`; `397` = its `AESendEventToSelf`) | `'kwnd'` | `'wref'` | `374` |
| | `'brgn'` | **`'rgnc'`** (`addis r5,r5,0x7267` @ `0x1001228c`) | `382` |
| | `'obnd'` | **`'rgnc'`** (`@ 0x100122fc`) | `390` |
| `NudgeWindowRangeInOtherContext` (`+0x11a10`, `AEPutParamPtr`) | `'brgn'`, `'obnd'` | **`'rgnc'`** | `170`, `178` |
| `DefaultNudgeWindowHandler` (`AEGetParamPtr`) | `'kwnd'` | `'wref'` (matches) | `698` (never seen) |
| | `'brgn'` | **`'type'`** (`li r5,0x7065; addis r5,r5,0x7479` @ `0x10012d20`) | **`708`** |
| | `'obnd'` | **`'type'`** (`@ 0x10012d98`) | `718` |
| `NudgeWindowRangeInContextHandler` (`+0x11d40`, `AEGetParamPtr`) | `'brgn'`, `'obnd'` | **`'type'`** (`@ 0x10011dec`, `0x10011e64`) | `257`, `267` |

`'rgnc'` is `typeRegionClass` and `'type'` is `typeType` in the D11E4 `AERegistry.h`/`AEDataModel.h`. The nudge keys themselves are private (not in the SDK headers). Asking for a different type than the one stored makes the Apple Event Manager attempt a coercion. No `'rgnc'`→`'type'` coercion exists, so the call fails (`STRONGLY SUPPORTED` as the mechanism; the failure itself is `VERIFIED` by the line-708 assert, and its removal by `F-23b` is the live confirmation). Both values are 4-byte region handles used directly by `SectRgn`/`EqualRgn`, so requesting the stored type changes no data.

### 2.5 LLNub Continue Semantics for the Harness Change (`VERIFIED`)

The owner had decided (2026-11-30) to move the harness from the type-0 "declined" reply to Apple's own mechanism as part of the F-23 harness work. KernelCore (`8181a099…`) was disassembled to confirm the protocol before changing it:

- `TLLNub::Continue` (code `+0x30f8c`) reads the op-105 packet `L{LLD}W`: the task word and `{LLD}` into locals for `SetLLContinue`, and the final `W` into a nub global through TOC slot `0x1005fe84`. `SetLLContinue` (code `+0x3664c`) only pushes a step-stack entry (kind `4`) and never reads the task/process fields, so zeros are valid.
- `LLNubMain` (code `+0x2ff68`), after the continue flag is set: `0x10030108 lwz r5,-0x3f4(r2); lha r6,0(r5); cmpwi cr1,r6,0; beq → LLExit, return 1`; non-zero → the nub's reply call (`bl 0x1005f3b0`, virtual slot `0x2c`, error `0`) and `li r3,0` (`0x10030138`), i.e. **"not handled": the kernel passes the exception to the task's own handler**.
- This matches Power Mac Debugger 2.1d13 ("Propagate Exception" = `TTask::Continue(pc=0, 1)` → op 105, `W = 1`; see [PMD host protocol](Power_Mac_Debugger_2.1d13_Host_Protocol.md)).

### 2.6 Remaining Debug Output — Triaged as Benign (`VERIFIED`, owner-requested triage 2026-11-30)

After the fix, STRESS-07 still logged three PrintfMsg texts. None is in F-23's mechanism. At the owner's request each was triaged to its trigger with a new harness capability, `--capture-assert-context REGEX` ([llnub_inspect.py](../../../tests/b2s_stress_env/llnub_inspect.py)). While the task is halted on the matching `0x0451`, the harness uses the D11E4 nub's own requests to read the halted context, before it sends Continue:
- ReadRegisters `102`.
- CurrentProcess `300`.
- ReadMemory `201`: the PowerPC back chain plus the first 0x80 bytes of each frame.
- FindEmbeddedSymbol `210`: names each return address from traceback tables or exports.

The opcodes were mapped from `TNubClient::HandlePacket` (KernelCore code `+0x456a0`) and the TLLNub vtable; formats are from KernelCore's format strings (`VERIFIED`). Memory reads need the `{LLD}` process ID returned by CurrentProcess (`0x00010009…` on `pm7500`); an all-zero ID returns `0xEE` filler.

| PrintfMsg | Captured chain (run `20261130_185358` / `_185648` / `_190058`, `pm7500`, B3 + F-23) | Code path (`VERIFIED` in the binary) | Effect |
|---|---|---|---|
| **"about to adjust"** (once per depth change) | Monitors CP `.cdScreen` → `.PanelHit` → `.ChangeColorBW+0xd0` → `SetDepth+0x16c` → `DMSetDisplayMode+0x3e4` → `FinishImmediateUpdate` → `DMEndConfigureDisplays` → `EndConfigureDisplays` → **`DM_RedrawAll`**; halted PC = `DM_RedrawAll+0xe4` | `System Libraries:Displays` (fragment at data-fork `+0xee0`, SHA-256 `cfdd428b…`; `DM_RedrawAll` code `+0x1314`): once the Window Manager is up it calls `FrontWindow()`, then `DebugStr(TOC[-0xb0])` at `0x100013f4`, then `AdjustToNewDeviceLayout()`, `DrawMBar()`, `RedrawAll()` | **None.** An unconditional debug trace; no error test guards it |
| **`WindowEvents.c:976`** `!EmptyRgn(rgnToUpdate)` (once per depth change) | Finder/app event loop `WaitNextEvent` → `AEReceive` → `YieldProcess` → `DM_InterProcessCallNotification` → `displayNotificationProc(AEDesc*)+0x1e8` → **`deskAnimUpdatedProperty+0x270`** → `InvalWindowRgn` → `ValidateWindowRgn+0xfc` → `PostUpdateEvent+0x120` | `System Libraries:DesktopAnimationBundle` (fragment at `+0xf800`, `e7cce196…`; `deskAnimUpdatedProperty` code `+0x55a8`): after `UpdateModuleProperty` reports a change it calls `InvalWindowRgn(desktop, DesktopAnimDraw::fDesktopRgn)` (`0x10005814`); the region is empty at that moment. `PostUpdateEvent` (Windows `+0x8e8c`) reports and returns without touching the update region | **None.** Invalidating an empty region is a no-op; the Window Manager's own depth-change repaint redraws the desktop (screenshots `03_grays`, `04_colors`, `06_after_depth_storm`) |
| **`CoreClassicButtons.c:590`** `false` (twice, when *Options…* opens) | Monitors CP `.cdScreen` → `.PanelHit+0x7c8` → `.ConfigureDialog+0x1808` → **`.FlashControl+0x38` / `+0x58`** → `HiliteControl` → `ControlDefinitionDrawWithNewHighlight` → `DrawWithNewHighlight` → `PushButtonDrawAllParts` → `PushButtonGetIndicatorType+0x178` | Monitors CP (`MonitorsCP.ppc`, `62368b3e…`; `.FlashControl` code `+0x20f4`): `HiliteControl(ctl, 1)` (`li r4,0x1` at `0x10002124`), `Delay(8)`, `HiliteControl(ctl, 0)`. Captured frame of `PushButtonGetIndicatorType` (`sp 0x0428763c`, size `0x50`): hilite halfword at `0x38(r1)` = **`0x0001`**. CoreClassicButtons accepts only `0`/`10`/`255` and draws anything else as normal (`0x10000870..0x100008b4`) | **Cosmetic.** The default-button flash is not drawn; the click is handled normally. Classic Toolbox treats any part code 1–253 as highlighted; Copland's CDEF handles only `kControlButtonPart` (10) |

**Disposition (`VERIFIED` live).** The three texts are listed in `KNOWN_BENIGN_PRINTF` ([copland_stress_env.py](../../../tests/b2s_stress_env/copland_stress_env.py)). They are still recorded (event field `known_benign`) and always continued, but they no longer count toward the verdict. `--count-known-benign-asserts` restores the old behaviour. Matching is by message text, so a new caller of the same assert would also match; re-capture after changing the libraries named above. The `WindowNudging.c` asserts are deliberately not on the list (unit-tested). With the list active, STRESS-07 on the B3 + F-23 images is **`SURVIVED (0)`** on `pm7500`, both with `--auto-continue-llnub` (run `20261130_190519`) and in strict mode (run `20261130_190803`), and on `pmg3dt` (runs `20261130_193232`, `20261130_193512`). On `pmg3dt` the "about to adjust" and line-976 chains were captured live and are identical. The line-590 chain was not re-captured because the Options click missed in both pmg3dt runs. It is `STRONGLY SUPPORTED` for pmg3dt: Monitors CP, CoreClassicButtons, DesktopAnimationBundle, Displays and Windows are byte-identical on both images, and the same message and timing appear in pmg3dt runs `20261130_173824` and `20261130_182323`.

None of the three is given an F-number: none is a defect in behaviour, and only the `CoreClassicButtons` one has a visible effect (cosmetic).

---

## 3. Code, Shim, or Patch Changes

### 3.1 Binary patches — `System Libraries:Windows:Windows` (applied by `apply_b2s_patches`)

File: [tools/image-analysis/b2s_golden_patcher.py](../../../tools/image-analysis/b2s_golden_patcher.py). Both patches use the existing verified-unique `patch_file` mechanism (Rule 15: goldens are rebuilt, never patched in place). Fork offset = code offset + `0x3020`. In both B3 images the Windows data fork starts at image byte `0x1F75600`.

**`F-23a-DefaultNudgeWindowHandler-ProcessInfoRec`** — code `+0x12bb4..+0x12beb`, fork `0x15bd4`, image `0x1F8B1D4..0x1F8B20B` (56 B; 41 bytes change):

| Address | Before | After |
|---|---|---|
| `10012bb4` | `li r3,0` | `li r0,1` |
| `10012bb8` | `stb r3,0x38(r1)` | `sth r0,0x38(r1)` *(writes `0x00`,`0x01` to `0x38`,`0x39`: same result as the two old byte stores)* |
| `10012bbc` | `li r4,1` | `li r0,0x3c` |
| `10012bc0` | `stb r4,0x39(r1)` | `stw r0,0x48(r1)` *(processInfoLength = 0x3c)* |
| `10012bc4` | `addi r3,r1,0x3c` | `li r0,0` |
| `10012bc8` | `bl GetCurrentProcess` | `stw r0,0x4c(r1)` *(processName = nil)* |
| `10012bcc` | `lwz r2,0x14(r1)` | `stw r0,0x80(r1)` *(processAppSpec = nil)* |
| `10012bd0` | `stw r3,0x44(r1)` | `addi r3,r1,0x3c` |
| `10012bd4` | `lwz r4,0x44(r1)` | `bl 0x10021260` *(GetCurrentProcess, re-targeted: `4800e68d`)* |
| `10012bd8` | `cmpwi r4,0` | `lwz r2,0x14(r1)` |
| `10012bdc` | `bne 0x10012be4` | `stw r3,0x44(r1)` |
| `10012be0` | `b 0x10012c1c` | `cmpwi r3,0` |
| `10012be4` | `addi r6,r2,0x552c` | `beq 0x10012c1c` |
| `10012be8` | `addic r5,r6,0x7e4` | `addi r5,r2,0x5d10` *(same `r5` for the line-680 assert; `r6` is overwritten two instructions later)* |

`0x10012bec` onward is byte-identical, including the complete line-680 assert block. No other branch targets the rewritten range (checked across the whole function). Patched Windows fragment SHA-256 (both B3 images): `8770c5ad17df…`. Bytes: `386000009861003838800001988100393861003c4800e69980410014 90610044808100442c040000408200084800003c38c2552c30a607e4` → `38000001b00100383800003c90010048380000009001004c90010080 3861003c4800e68d80410014906100442c0300004182003838a25d10`. The new code was decoded independently with `powerpc64-linux-gnu-objdump -m powerpc:common`.

**`F-23b` — four `desiredType` immediates `'type'` → `'rgnc'`** (`li r5,0x7065; addis r5,r5,0x7479` = `38a07065 3ca57479` → `li r5,0x6e63; addis r5,r5,0x7267` = `38a06e63 3ca57267`). Each pattern is made unique by its preceding `addi r9,r1,…; li/addis r4,<key>` bytes:

| Patch ID | Function | Code offset | Image offset |
|---|---|---|---|
| `F-23b-NWRICHandler-brgn` | `NudgeWindowRangeInContextHandler` | `+0x11dec` | `0x1F8A40C` |
| `F-23b-NWRICHandler-obnd` | `NudgeWindowRangeInContextHandler` | `+0x11e64` | `0x1F8A484` |
| `F-23b-DefaultNudge-brgn` | `DefaultNudgeWindowHandler` | `+0x12d20` | `0x1F8B340` |
| `F-23b-DefaultNudge-obnd` | `DefaultNudgeWindowHandler` | `+0x12d98` | `0x1F8B3B8` |

The fifth `'type'` request in the library (code `+0xda04`) is in an unrelated function and is untouched.

**Image deltas (`VERIFIED` with `cmp -l`):** rebuilding from `copland_b2_outer_banks.img` (`0405747399943ade…`) with `--finder-menu-title Piedmont` (and `--gossamer` for `pmg3dt`) gives images that differ from the previous B3 goldens (`72ed9f38…` `pm7500`, `b22f9fc0…` Gossamer) in exactly **57 bytes**, all inside the five patch windows above. New SHA-256: `pm7500` `437951418b28c226857a4955d4dca0c96bbb4d7ca5691ea0d6990893b6e90e2e`; Gossamer `178327e838581bc2d1714fcab6acf21c8a89acf36a0c52b93406d463d63a65a7`.

### 3.2 Harness — op 105 `W = 1` propagation (owner decision 2026-11-30)

- [tests/b2s_stress_env/copland_stress_env.py](../../../tests/b2s_stress_env/copland_stress_env.py): new `LLNUB_CONTINUE_RUN` / `LLNUB_CONTINUE_PROPAGATE` bodies (`>IIIQH`, 22 B, final `W` 0/1). New `StressEnvConfig.task_exception_reply` (default `"propagate"`) and CLI `--task-exception-reply {propagate,decline}`. With `--decline-task-exceptions`, a `0x044d` is now answered with ACK (type 2, its seq) + op 105 `W = 1` (seq + 1). The legacy seq-matched type-0 reply stays selectable as `decline`. Events record `task_exception_reply`.
- [tests/b3_stress_suite/run_cst.py](../../../tests/b3_stress_suite/run_cst.py): `--task-exception-reply` (default `propagate`), recorded in `cst_report.json`.
- Unit tests: [tests/unit/test_cst_host.py](../../../tests/unit/test_cst_host.py) (Continue body layout and default) and [tests/unit/test_b2s_golden_patcher.py](../../../tests/unit/test_b2s_golden_patcher.py) (synthetic fixture now carries the `F-23a`/`F-23b` patterns and checks both are applied). `make check` passes.

### 3.3 Harness — assert triage and known-benign output (owner request 2026-11-30)

- New [tests/b2s_stress_env/llnub_inspect.py](../../../tests/b2s_stress_env/llnub_inspect.py) (`NubInspector`): synchronous nub requests on fresh even sequence numbers (`0x4002`, `0x4004`, …). Covers ReadRegisters, ReadMemory (16-bit length + data; `0xEE` = unreadable), CurrentProcess and FindEmbeddedSymbol, plus a back-chain walk with symbols and frame dumps.
- [copland_stress_env.py](../../../tests/b2s_stress_env/copland_stress_env.py):
  - `--capture-assert-context REGEX` (≤ 8 captures per session, never fatal to a run).
  - `KNOWN_BENIGN_PRINTF` + `known_benign_id()`; `classify_llnub_events(…, count_known_benign=False)`; `--count-known-benign-asserts`.
  - Known-benign messages are always continued, so strict mode no longer halts on them.
  - `import` screenshots now time out after 30 s.
- [tests/unit/test_llnub_inspect.py](../../../tests/unit/test_llnub_inspect.py), added to `make check`.
- Skills: `pef-analysis/scripts/tb_names.py` bounds checks (it crashed on Monitors CP). `copland-stress-run` now says to run sessions one at a time and documents the triage flags.

No emulator, ROM or Open Firmware changes.

---

## 4. Verification Matrix

All runs: DingusPPC (`third_party/dingusppc`), 128 MB, `tests/b2s_stress_env/run_b2s_phase2_stress.py --tests 7 --auto-continue-llnub` unless noted; run directories under `build/b2s_stress_env/runs/`; screenshots archived under `screenshots/2026-11-30/<run>_<machine>/`. Event counts exclude retransmitted duplicates and the nub's even-sequence `0x0000` replies to Continue.

| Run | Machine / CPU | Image (Windows frag.) | Flags / harness | `WindowNudging.c` asserts | Other `0x0451` | `0x044d` / trap loop | Screenshot | Verdict |
|---|---|---|---|---|---|---|---|---|
| `20261130_012130` | `pm7500` / `601` | B2-S `navfix` (`2a3cac6e`) | harness `35b419e` (duplicate ACKs) | 685, 397 (per ledger) | not retained | **`kTrapException` `0xC010C348` + `0xC0005D60` loop** | run dir not retained | `DEBUG_ASSERT_HALT` (98 faults incl. 36 serial-send timeouts, per ledger) — original isolation |
| `20261130_171248` | `pm7500` / `601` | B2-S `navfix` | strict (no auto-continue), ACK-once | — | "about to adjust" | none; `WHITE_SCREEN_HALT` | run dir | halt at first PrintfMsg (strict mode) |
| `20261130_171500` | `pm7500` / `601` | B2-S `navfix` | ACK-once | 685, 397, 320, 121 (×3) | 976 ×3, 590 ×2 | **none** | run dir | `DEBUG_ASSERT_HALT` — baseline |
| `20261130_173824` | `pmg3dt` / `750` | B2-S Gossamer (`2a3cac6e`) | ACK-once | 685, 397, 320, 121 (×2) | 976 ×2, 590 ×2 | **none** | `…173824…_pmg3dt/06_after_depth_storm.png` | `DEBUG_ASSERT_HALT` — baseline |
| `20261130_181429` | `pm7500` | B3 + F-23a | — | — | — | — | — | **INVALID**: parallel launch; two runs shared one run directory (`BLACK_SCREEN_HALT` at 5 s; the `pmg3dt` twin `BOOT_FAILED`) |
| `20261130_181459` | `pm7500` / `601` | B3 + **F-23a** | ACK-once | **708**, 397, 320, 121 (×3) — **685 gone** | 976 ×3, 590 ×2 | none | `…181459…_pm7500/` | `DEBUG_ASSERT_HALT` |
| `20261130_181702` | `pmg3dt` / `750` | B3 Gossamer + **F-23a** | ACK-once | **708**, 397, 320, 121 (×2) — **685 gone** | 976 ×2, 590 ×2 | none | `…181702…_pmg3dt/` | `DEBUG_ASSERT_HALT` |
| `20261130_182119` | `pm7500` / `601` | B3 + **F-23a + F-23b** (`43795141`) | ACK-once | **none** | "about to adjust" ×3, 976 ×3, 590 ×2 | none | `…182119…_pm7500/03_grays.png`, `06_after_depth_storm.png` (grey then colour ramp; Finder, GXSlidemaster and Monitors CP alive) | `DEBUG_ASSERT_HALT` (15 faults) — **F-23 cleared** |
| `20261130_182323` | `pmg3dt` / `750` | B3 Gossamer + **F-23a + F-23b** (`178327e8`) | ACK-once | **none** | "about to adjust" ×2, 976 ×2, 590 ×2 | none | `…182323…_pmg3dt/06_after_depth_storm.png` | `DEBUG_ASSERT_HALT` (11 faults) — **F-23 cleared** |
| `20261130_185042` | `pm7500` | B2-S `navfix` | — | — | — | — | — | **INVALID**: started on the wrong (unpatched B2-S) image and stopped by hand |
| `20261130_185101` | `pm7500` / `601` | B3 + F-23 | `--capture-assert-context` (first try) | none | 976 ×5 captured | none | — | protocol check: registers read; stack reads returned `0xEE` (wrong process ID) |
| `20261130_185358` | `pm7500` / `601` | B3 + F-23 | capture + CurrentProcess ID | none | 976 ×3, full back chains | none | `…185358…/05_options.png` (Options click missed) | 976 chain → `deskAnimUpdatedProperty` |
| `20261130_185648` | `pm7500` / `601` | B3 + F-23 | capture + frame dumps | none | 976 ×3, **590 ×2 captured** | none | `…185648…/05_options.png` | 590 chain → Monitors CP `.FlashControl`, hilite `0x0001` |
| `20261130_190058` | `pm7500` / `601` | B3 + F-23 | capture incl. "about to adjust" | none | about-to-adjust, 976, 590 | none | — | "about to adjust" → `DM_RedrawAll` |
| `20261130_190519` | `pm7500` / `601` | B3 + F-23 (`43795141`) | `--auto-continue-llnub`, `KNOWN_BENIGN_PRINTF` | none | 18 recorded as `known_benign`, not counted | none | `…190519…/06_after_depth_storm.png` | **`SURVIVED (0)`** |
| `20261130_190803` | `pm7500` / `601` | B3 + F-23 | **strict** (no auto-continue), `KNOWN_BENIGN_PRINTF` | none | 18 recorded as `known_benign`, auto-continued | none | `…190803…/06_after_depth_storm.png` | **`SURVIVED (0)`** |
| `20261130_193232` | `pmg3dt` / `750` | B3 Gossamer + F-23 (`178327e8`) | `--auto-continue-llnub`, capture, `KNOWN_BENIGN_PRINTF` | none | 12 `known_benign` (about-to-adjust and 976 chains identical to `pm7500`) | none | `…193232…_pmg3dt/06_after_depth_storm.png` | **`SURVIVED (0)`** |
| `20261130_193512` | `pmg3dt` / `750` | B3 Gossamer + F-23 | capture `CoreClassicButtons` | none | 16 `known_benign` | none | `…193512…_pmg3dt/05_options.png` (Options click missed; 590 not reached) | **`SURVIVED (0)`** |
| `20261130_182806_cst_pm7500_all` | `pm7500` / `601` | B3 + F-23 (`build/f23_golden`, = promoted golden) | `run_cst.py`, **op 105 `W = 1` propagate** | — | — | 132 `0x044d`, **132/132 propagated to the task handler** | `cst_report.json` | CST-01..14 **PASS**; CST-15 missing (**F-24**, `0x6F312E44`) — identical to baseline `20261130_163914` |
| `20261130_184951_cst_pmg3dt_all` | `pmg3dt` / `750` | B3 Gossamer + F-23 | `run_cst.py`, op 105 `W = 1` | — | — | 132/132 propagated | `cst_report.json` (**rebuilt**, see note) | CST-01..14 **PASS**; CST-15 missing (**F-24**, `0x7B2BCE44`) — identical to baseline `20261130_165054` |
| *(process note)* | — | — | — | — | — | — | — | **Process note:** the `pmg3dt` CST run overlapped pm7500 triage runs on the shared Xvfb `:45`; its final `import` screenshot hung for about 20 min and the runner exited in `snapshot("cst_final")` before writing `cst_report.json`. The report was rebuilt from the saved `result.json`, the firmware lines in the run log and the kept `scratch.img`, using `run_cst.classify` / `RESULT_RE` / `read_results_file` unchanged (field `reconstructed`). The harness now times `import` out after 30 s; runs are to be serialised (skill `copland-stress-run`). |

Unit/static: `python3 -m unittest discover -s tests/unit` (now includes [test_llnub_inspect.py](../../../tests/unit/test_llnub_inspect.py): nub request encodings, sequence numbers, back-chain walk against a fake TLLNub, and the known-benign patterns, which must not match any `WindowNudging.c` assert) and `make check`; results in §5.

Note: STRESS-07's own `target_exercised` evidence (frame-saturation thresholds) stayed `false` in every run, the baselines included, although the screenshots show the depth changes. That is a harness evidence-threshold issue to revisit, not an OS failure.

---

## 5. Synchronized Documentation & Next Failure Isolation

Updated in sync (AGENTS.md rule 6):
- [`documentation/testing/B2S_Standardized_Stress_Failure_Ledger.md`](../../testing/B2S_Standardized_Stress_Failure_Ledger.md): F-23 → **DISSECTED & CLEARED LIVE**; F-Series Beta-scope note in the header.
- [`documentation/research/Copland_Project_Chronological_History.md`](../Copland_Project_Chronological_History.md): **Stage 31**.
- [`documentation/progress/current-status.md`](../../progress/current-status.md), [`documentation/progress/development-log.md`](../../progress/development-log.md), [`CHANGELOG.md`](../../../CHANGELOG.md).
- [`documentation/README.md`](../../README.md): index link to this report.
- [`documentation/testing/CST_Suite_Specification.md`](../../testing/CST_Suite_Specification.md) (harness mechanism, results table, open question 2 closed) and [Power Mac Debugger findings](Power_Mac_Debugger_2.1d13_Host_Protocol.md) (follow-up done).
- Checks: `make check` passes (CTest, all Python unit-test files including `test_llnub_inspect.py`, Python lint, CSTRunner PEF, 45 Markdown files with 0 broken links); `check_sync.py F-23` reports all sync points present.

**Next failure isolation.**
- **F-24** (candidate; number confirmed by the owner 2026-11-30, the first B3-era failure): CST-15 68K access fault (`Emulator:RunEmulator+0x43C`) is the next open Beta-stage failure; see the ledger.
- The remaining debug output ("about to adjust", `WindowEvents.c:976`, `CoreClassicButtons.c:590`) has been triaged as benign (§2.6) and given no F-number. `--capture-assert-context` is now available to trace any future assert to its caller in one run.
- **Golden images promoted (owner approval 2026-11-30):** `assets/disk-images/copland_b3_piedmont_256mb_{pm7500,gossamer}.img` are now the F-23 builds (`43795141…`, `178327e8…`); the previous B3 goldens are kept locally as `*.pre_f23.img` (`72ed9f38…`, `b22f9fc0…`).

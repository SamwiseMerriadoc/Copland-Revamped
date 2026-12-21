# Copland D11E4 Beta B4 "Appalachia" — Blue Box (68K runtime) Failure FBB-15 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-FBB15-REPORT`  
**Date:** 2026-12-21  
**Target Platform:** All three current builds crash the same way (12-18 runs, §4). Dissected on `pm7500` Power Mac 7500 (Open Firmware 1.0.5, PowerPC 601), 128 MB, under DingusPPC. The defect is in machine-independent code: D11E4's Communications Toolbox glue (`System Libraries:CommToolbox`) and its five routine-descriptor tables (`CTBUtilities`, `Connections`, `Terminals`, `FileTransfers`, `CommResources`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), Blue Box running GraphicConverter 2.0.6 (68K). Evidence images: scratch copies of the `pm7500` golden of 2026-12-21 (`78069901…`) with the test programs installed (`ia_b4b3_pm7500.img`, `ccab15d4…`) and one experiment image (`67d4d216…`). The golden was only read.  
**Status:** **FAILURE FBB-15 DISSECTED, FIXED AND CLEARED; PROMOTED 2026-12-21 in B4 batch 4 (fix B, `stage4b` op `commtoolbox_c_order_glue`; `VERIFIED`)** — GraphicConverter calls `AppendDITL` through the old Communications Toolbox glue. D11E4's CommToolbox glue copies the program's parameters in Pascal order, but every CTB routine descriptor declares C order, so `AppendDITL` receives `0x000203F1` as its dialog and faults reading it. Changing that one descriptor to Pascal order on a scratch image lets GraphicConverter launch (§4). The same mismatch covers all 166 CTB descriptors (105 with more than one parameter).

**Failure-series note:** FBB-15 belongs to the FBB sub-series (68K-runtime failures). It was first seen in the PPC Testers sweep of 2026-12-18 ([findings §5](../research/findings/PPC_Testers_2026-12-18.md#5-programs-from-the-internet-archive)); the owner numbered it on 2026-12-19 and set the B4 order on 2026-12-21 ("5, 2, 4, 1, 6, 3"; group 2 is the open failures).

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Launching GraphicConverter 2.0.6 ends at once with `Unhandled task exception at 0x7479C3DC, task 'GKON', type kUnmappedMemoryException (0x300, data access)` (TLLNub `0x0451`, after the `0x044d` first-chance halt) and the alert "The application "GraphicConverter" has unexpectedly quit, because an error of type -2,418 occurred." (run `20261221_073938`, frame `cmp_graphicconverter206_2_plus10s.png`). It happened on all three builds on 2026-12-18 and is unchanged on the goldens of 2026-12-21.

**Root cause (`VERIFIED`).**
- **The call.** GraphicConverter uses the System 6-era Communications Toolbox glue for `AppendDITL` (`CODE 1` +`0xC0A`). The glue pushes selector `$0402` above the Pascal-pushed parameters, points A0 at that block, and calls `_CommToolboxDispatch` (`$A08B`). The block is `[selector][method:2][handle:4][dialog:4]`. Results come back in D0, and the program removes the block itself.
- **D11E4's glue.** It copies the parameter bytes unchanged onto the stack: `[method][handle][dialog]`, Pascal order. It then `JSR`s to the routine descriptor from `CTBUtilities`' `CTBRoutineDescriptors` table.
- **The descriptor.** For `$0402` it has procInfo `0x00000BC1`: convention 1, `kCStackBased` (Pascal is 0), parameters (4, 4, 2). Mixed Mode therefore reads the first parameter, the dialog, from just above the return address. That word holds the method (`0x0002`) and the top half of the handle (`0x03F1`): `0x000203F1`.
- **The fault.** `GetRealDialog` does not find `0x000203F1` in its table, so it returns the value unchanged. `AppendDialogItemsCommon` then loads from it (`lwz r3,0(r4)`, `r4 = 0x000203F1`) and takes the data-access exception.

**Proof (`VERIFIED`, experiment).** On a scratch image, one byte was changed: that descriptor's convention, C to Pascal (`0x0BC1` → `0x0BC0`, `CTBUtilities` file offset `0x3FD`). GraphicConverter then launches with no task exception and no messages, and shows its menu bar and its registration dialog. That dialog is the one built with `AppendDITL` (run `20261221_081547`). On System 7.5.5 the unmodified program shows the same dialog (run `20261221_085929_X-RL_refppc`).

**Scope and UNKNOWN.**
- **Every CTB manager has the same mismatch (`VERIFIED`).** All five CTB descriptor tables reached through the one glue use the C convention: 166 descriptors, 105 of them with two or more parameters. Every 68K call to one of those 105 passes its arguments in the wrong order. Calls with one parameter or none read their argument correctly.
- **A second suspected defect (`HYPOTHESIS`, not run).** After the call, the glue adds its byte counter to SP to drop the copied parameters. The counter is already 0 at that point, so it drops nothing. Under C rules the caller drops the arguments, so `movem.l (sp)+,d2-d7` would restore the program's D2–D7 from the copied parameters. Whether Copland's Mixed Mode pops 68K arguments for C descriptors is `UNKNOWN`.
- **The fix is the owner's choice (§3).**

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

| Hypothesis | Disproof |
|---|---|
| The FBB-14 case: the program installs its own trap, which D11E4 never installs (12-19 note) | No `TrapAddress.c` assert precedes the crash (12-18 runs), and the faulting chain is `AppendDITL` reached through `$A08B` (§2.2), not a trap the program installs. |
| GraphicConverter passes a bad dialog | Its glue passes the `DialogPtr` it got back, Pascal-pushed (§2.3). The bad value is the method word joined to the handle's high half, which only a reader working in the wrong order produces. The experiment, which changes nothing in the program, removes the crash. |
| A Dialog Manager bug in `AppendDITL` itself | `_eAppendDITL` and `AppendDialogItemsCommon` work once they receive the right dialog (experiment, §4). |

### 2.2 The fault (`VERIFIED`, halt capture)

Run `20261221_074852_pm7500_fbb_r2` (compare run `20261221_074852_cmp_20261221_074852_pm7500_fbb_r2`), `ia_b4b3_pm7500.img` `ccab15d4…`, 128 MB. The capture was armed by the preceding SimpleText message, so the context is read before the halt is answered:
- **Registers:** `PC 0x7479C3DC`, `LR 0x7479C3D4`, `r1 0x0368E330`, `r4 0x000203F1`.
- **Back chain:** `AppendDialogItemsCommon+32` ← `_eAppendDITL+56` ← Mixed Mode's 68K-to-native switch (`TurnOnWriteHits-260`, code with no traceback names).
- **Code at the PC:** the captured window is the start of `AppendDialogItemsCommon`:

```
7c0802a6  mflr r0
...
90610078  stw  r3,120(r1)       ; first argument
...
4800a33d  bl   …                ; GetPort glue
80410014  lwz  r2,20(r1)
80810078  lwz  r4,120(r1)       ; r4 = first argument
80640000  lwz  r3,0(r4)         ; <- PC 0x7479C3DC, r4 = 0x000203F1
```

`System Libraries:Dialogs` (`6aac4709…`, code section at file `+0x1CA0`) has these functions:
- `_eAppendDITL` at code `+0x62F0`;
- `AppendDialogItemsCommon` at `+0x6714`;
- `GetRealDialog` at `+0xD150`. `GetRealDialog` looks the dialog up with `GetHashedItem`. When the dialog is not found, it returns its argument unchanged, so the bad value reaches `AppendDialogItemsCommon` unchecked.

### 2.3 The path from the program to the descriptor (`VERIFIED`, disassembly)

**GraphicConverter 2.0.6** (`CODE 1`, MacBinary in the corpus) has three CTB glue stubs, for selectors `$0402`, `$0403` and `$0404` (`AppendDITL`, `CountDITL`, `ShortenDITL`). Each one has this form:

```
+C0A  201F          move.l (sp)+,d0        ; return address
+C0C  3F3C 0402     move.w #$0402,-(sp)    ; selector above the Pascal parameters
+C10  204F          movea.l sp,a0          ; A0 -> [sel][method][handle][dialog]
+C12  2F00          move.l d0,-(sp)
+C14  A08B          _CommToolboxDispatch
+C16  205F          movea.l (sp)+,a0
+C18  4FEF 000C     lea 12(sp),sp          ; the program removes selector + 10 bytes
+C1C  4ED0          jmp (a0)
```

For `CountDITL` the stub ends `addq.w #6,sp; move.w d0,(sp)`: the result comes back in D0.

**D11E4's `$A08B` glue.** This is 68K code in the data section of `System Libraries:CommToolbox` (`71aa7e42…`), exported as `CommToolbox_TrapTableGlue`, with its entry at data `+0x14`. What it does, step by step:
1. `move.w (a0)+,d7`: takes the selector.
2. Picks the library from the selector's high byte (`$04` → `CTBUtilities`).
3. Calls `GetSharedLibrary` and `FindSymbol` for the table (`CTBRoutineDescriptors`).
4. Walks the table: a count, then 40-byte entries `[selector:4][block size:4][routine descriptor:32]`.
5. Copies the parameter block with `move.w -(a0),-(sp)`, `size/2` times. This keeps the block's layout.
6. `jsr (a1)` to the descriptor.

```
+10A  B87C 0000     cmp.w #0,d4
+10E  6706          beq.s +116
+110  3F20          move.w -(a0),-(sp)     ; copy the block, same layout (Pascal)
+112  5544          subq.w #2,d4
+114  60F4          bra.s +10A
+116  4E91          jsr (a1)               ; routine descriptor
+118  220F          move.l sp,d1
+11A  D244          add.w d4,d1            ; d4 is 0 here
+11C  2E41          movea.l d1,sp
+11E  4CDF 00FC     movem.l (sp)+,d2-d7
```

**`CTBUtilities`** (`bd430145…`) imports `AppendDITL`, `CountDITL` and `ShortenDITL` from `Dialogs`, and exports `CTBRoutineDescriptors`, the table the glue looks up.
- **Layout.** Each D11E4 routine descriptor (version 7) has a 12-byte header: `AAFE`, version, flags, a 4-byte reserved field and the routine count. Its routine record follows, beginning with the procInfo. In the unpacked data section, the `$0402` entry is at `+0x118`, its procInfo at `+0x12C`, and the byte to change is at packed file offset `0x3FD`.
- **The entries.** `$0402` `AppendDITL`: block 10 B, procInfo `0x0BC1`. `$0403` `CountDITL`: 4 B, `0x00E1`. `$0404` `ShortenDITL`: 6 B, `0x02C1`. All are convention 1, `kCStackBased`. The 2-bit size fields read (4, 4, 2), (4) and (4, 2), the C declarations' order.

**The other four tables (`VERIFIED`).** Each is named in the glue's own string table (`CMRoutineDescriptors`, `TMRoutineDescriptors`, `FTRoutineDescriptors`, `CRMRoutineDescriptors`):

| Library | SHA-256 | Descriptors | C convention | Two or more parameters |
|---|---|---|---|---|
| `Connections` | `c16139cb…` | 50 | 50 | 35 |
| `Terminals` | `f07bada7…` | 50 | 50 | 33 |
| `FileTransfers` | `d82e4ff9…` | 34 | 34 | 21 |
| `CommResources` | `3ffb1fc2…` | 25 | 25 | 12 |
| `CTBUtilities` | `bd430145…` | 7 | 7 | 4 |

The block sizes match Pascal blocks: a 1-byte parameter counts as 2 bytes. For example, `Terminals` `$0315` has parameters (4, 2, 1) and an 8-byte block.

### 2.4 Mixed Mode (`STRONGLY SUPPORTED`)

The switch code near the call site (`68kEnv:MixedMode`, code `+0x1B5C`) chooses its argument handler from a table indexed by the procInfo's convention field (`rlwinm r27,r28,2,26,29`), then calls the native routine at `+0x1BA0`. So the descriptor's convention alone decides the argument order. It was not read how the C handler places arguments smaller than 4 bytes, nor whether it pops the 68K arguments. Both are `UNKNOWN` and matter for fix B (§3).

## 3. Code, Shim, or Patch Changes

**No change is committed or promoted.** The only change so far is the experiment: one byte in a copy of `CTBUtilities` (packed data at file offset `0x3FD`: `0xC1` → `0xC0`). It was injected into a scratch image with `hfsinject` (`67d4d216…`). Decoding the patched fragment shows exactly one changed byte in the unpacked data, procInfo `0x0BC1` → `0x0BC0`.

**Fix options for the owner** (the fix would be a `goldenpatch` op and a batch like the others):

| Option | What changes | Covers | Risk |
|---|---|---|---|
| **A. Pascal descriptors, with results through D0** | All 166 descriptors change to convention 0. The glue reserves space for a result and returns it in D0. | Every CTB routine | Larger: five tables, plus new glue code |
| **B. Correct the glue, keep the C descriptors** | The glue lays the parameters out in C order from each descriptor's procInfo and pops them after the call. | Every CTB routine, in one place | Depends on how Copland's Mixed Mode reads C arguments smaller than 4 bytes (§2.4); to be measured first |
| **C. Pascal only where it is exact** | Convention 0 for the CTB routines with no result and two or more parameters, as in the experiment. | GraphicConverter now; routines with no result | Routines with a result and two or more parameters stay wrong |

## 4. Verification Matrix

| Run / Task ID | Machine | Image | RAM | Flags | Log signature | Screenshot | Verdict |
|---|---|---|---|---|---|---|---|
| `20261218_170103_pm7500_ia`, `20261218_172021_pmg3dt_ia`, `20261218_173958_pm7100_ia` | all three | `ia_<machine>.img` (12-18 goldens) | 128 MB | `run_ia.py` | task `GKON`, `kUnmappedMemoryException`, alert −2,418 | [findings §5](../research/findings/PPC_Testers_2026-12-18.md#5-programs-from-the-internet-archive) | **FAIL** (baseline) |
| `20261221_073938_pm7500_fbb15_17` | `pm7500` | `ia_b4b3_pm7500.img` `ccab15d4…` (golden `78069901…`) | 128 MB | `--overrides capture_halts_after` | `Unhandled task exception at 0x747A83DC, task 'GKON', type kUnmappedMemoryException` | `screenshots/2026-12-21/20261221_073938_cmp_20261221_073938_pm7500_fbb15_17/cmp_graphicconverter206_2_plus10s.png` | **FAIL** |
| `20261221_074852_pm7500_fbb_r2` | `pm7500` | same | 128 MB | capture + low-memory reads + PC window | `… at 0x7479C3DC …`; `r4 = 0x000203F1`; chain `AppendDialogItemsCommon+32` ← `_eAppendDITL+56` | `screenshots/2026-12-21/20261221_074852_cmp_20261221_074852_pm7500_fbb_r2/cmp_graphicconverter206_2_plus10s.png` | **FAIL** (dissection) |
| `20261221_081547_pm7500_fbb15_exp1` | `pm7500` | experiment `67d4d216…` (`CTBUtilities` `$0402` → Pascal) | 128 MB | capture armed, none needed | no `0x044d`, no `0x0451`; GraphicConverter in front | `screenshots/2026-12-21/20261221_081547_cmp_20261221_081547_pm7500_fbb15_exp1/cmp_graphicconverter206_2_plus10s.png` | **PASS** (launch; experiment only) |

| `20261221_112532_pm7500_fbb15_fixB` | `pm7500` | `ia_fbb15_fixB_pm7500.img` (fix B on the batch-3 golden) | 128 MB | `run_ia.py` | no `0x044d`, no `0x0451`; the registration dialog stays up | `screenshots/2026-12-21/20261221_112532_cmp_20261221_112532_pm7500_fbb15_fixB/` | **PASS** (fix) |
| `20261221_115134_pm7500_b4b4_ia` | `pm7500` | batch-4 staged image + IA programs (`ia_staged_pm7500.img` `61557658…`) | 128 MB | `run_ia.py` (gate) | no `0x044d`, no `0x0451`; the registration dialog | `screenshots/2026-12-21/20261221_115134_cmp_20261221_115134_pm7500_b4b4_ia/` | **PASS** (gate) |
| `20261221_155536_cst_pm7500_all`, `20261221_155731_cst_pmg3dt_all`, `20261221_155921_cst_pm7100_all` | all three | batch-4 staged `460e1f16…` / `77dc4083…` / `940607f8…` | 128 MB (`pm7100` 136) | `run_cst.py --image` | `VERDICT PASS`, 0 unexpected | — | **PASS** (gate) |
| `20261221_160020`, `20261221_160120`, `20261221_160218` (WS-R) | all three | same | same | `wssrsrc` 124 cases | 94 of 124 pass on each, every case's verdict as batch 3 (F-35 to F-38 known) | — | **PASS** (no new or changed failure) |
| Promotion, 2026-12-21 16:37 | all three | goldens now `pm7500` `460e1f162ef2…`, Gossamer `77dc4083b8f7…`, `pm7100` `940607f8d24b…`; `hfscheck` 0 problems on each; previous goldens kept as `*.pre_b4b4.img` | — | — | — | — | **PROMOTED** |
| `20261221_085929_X-RL_refppc` | 7.5.5 PowerPC reference | scratch copy of `s755_reference_programs_v1.img` | — | scratch driver `X-RL` | no alert; the registration dialog | `build/compare/runs/20261221_085929_X-RL_refppc/screenshots/gc206_plus10.png` | **PASS** (reference) |

The experiment run's "alive False" in `results.json` means only that the Finder was no longer in front: GraphicConverter's registration dialog stayed up.

## 5. Synchronized Documentation & Next Failure Isolation

- **Records (2026-12-21, promotion).** The ledger row, the failures index, the status page, the chronology (B4 batch 4) and the CHANGELOG are updated.
- **Done.** The owner chose fix B. It was checked with GraphicConverter's `AppendDITL` (runs above). A CTB call that returns a value (`CountDITL`) has not been exercised by a program yet (`UNKNOWN`); a probe for it is a candidate for the WS suite.
- **FBB-16 and FBB-17** (Speedometer 3.06 and SimpleText 1.3) are unrelated to the CTB.
  - Both are stack overflows: native code calls back into 68K code, which calls the Toolbox again.
  - SimpleText's 32 KB stack capture (`20261221_080441`) shows the same cycle about 80 times. Each cycle runs through `_eDrawMenuBar+24` (`Menus_pm7500golden.pef` code `+0xED7C`).
  - Speedometer's crash LR (`0x74E084B8`) is one of that cycle's return addresses in the same boot.
  - They are dissected separately.

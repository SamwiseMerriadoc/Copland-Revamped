# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-40 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F40-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware 1.0.5, PowerPC 601) under DingusPPC, 128 MB, for the dissection and the probes; PowerPC System 7.5.5 reference machine for the native answer. The code is machine-independent (`AppleEventsLib`), so the fix ships on all three current builds (`pm7500`, `pmg3dt`, `pm7100`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). `AppleEventsLib` in the batch-6 goldens is `53df6ca667e07512…` (D11E4 plus the earlier op `aelib_coercion_fix`), 42,822 bytes, code section at file offset `0x80`.  
**Status:** **FAILURE F-40 DISSECTED & CLEARED LIVE (`VERIFIED`)** — `AECreateAppleEvent` refuses a target address that is still empty; System 7.5.5 accepts it. The classic glue now builds a proper empty descriptor of the caller's type. **Promoted 2026-12-22 02:19 (B4 batch 7).**

**Failure-series note:** numbered on 2026-12-21 under the owner's standing word to number this failure once it was dissected. It is an F-series failure because the defect is in a native PowerPC library.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Some programs create an Apple event before they know which program will receive it, and fill in the address later. They pass an address descriptor with no data (`dataHandle` = `NULL`). On Copland `AECreateAppleEvent` returns an error and no event. A side session's program tests found it: a document's launch stopped there, before any launch call was made.

**Root cause (`VERIFIED`, disassembly and probe).** The classic entry in `AppleEventsLib` converts the caller's descriptor for the native Apple Event data model. For an empty one it only clears the output and copies the type, so the native library receives a descriptor without a data record. `AEDataModel` cannot copy such a record and refuses it.

**Fix (`VERIFIED`).** New `goldenpatch` op `appleeventslib_null_target`: when the converted target has no data, the glue makes a real empty descriptor of the caller's type with `AECreateDesc` and passes that on. All four empty-address cases then give System 7.5.5's results.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `AppleEventsLib`.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The missing `PBHGetDirAccess` stops the launch" ([F-39](F-39_getdiraccess-not-implemented.md)).** `DISPROVEN`: with F-39 fixed the message is gone and the launch still stops at the same place.
- **"The error comes from `AEPutDesc` with a hand-built alias descriptor."** `DISPROVEN` by a run with a trap on each of six Apple event calls: the first failing call is `AECreateAppleEvent`.
- **"The guard added for [F-32](F-32_aedatamodel-descriptor-check.md) caused this."** `DISPROVEN` by the probe on the last image without that guard (run `20261221_230349_X-F40_copland_pm7500_slot2`): the same three cases already fail there, with −108 and three assertion messages. F-32 only turned that into a quiet −1704.

### 2.2 The Path of an Empty Address (`VERIFIED`)

`_eCAECreateAppleEvent` (code+0x4E78) calls `CAEConvertClassicToDesc` (code+0x1A9C) on the target, then the native `AECreateAppleEvent`, then converts the event back. The converter handles an empty descriptor in a branch of its own:

```
code+0x1ABC  80A40004  lwz    r5,4(r4)       ; the caller's dataHandle
code+0x1AC0  28050000  cmplwi r5,0
code+0x1AC4  40820028  bne    code+0x1AEC
code+0x1ACC  48005879  bl     AEClearDesc    ; output cleared
code+0x1AE0  90A60000  stw    r5,0(r6)       ; only the type is copied
code+0x1AE4  38600000  li     r3,0           ; and it reports success
```

The native library then receives {caller's type, no record}. Before F-32, `AEDataModel` read low memory as if it were the record; its assertions `descInfo != 0` (twice) and `addressNode != 0` fire and the call returns −108. Since F-32 its check returns −1704 (`errAENotAEDesc`).

### 2.3 What System 7.5.5 Answers (`VERIFIED`)

The same probe program ran on System 7.5.5 (run `20261221_233245_X-F40_refppc`). `AECreateAppleEvent` succeeds in every case:

| Case | Target passed | System 7.5.5 | Copland before F-32 | Copland since F-32 | With this fix |
|---|---|---|---|---|---|
| 1 | a process serial number (control) | 0 | 0 | 0 | 0 |
| 2 | type 0, no data | 0 | −108 | −1704 | 0 |
| 3 | type `null`, no data | 0 | −108 | −1704 | 0 |
| 4 | `null` made by `AECreateDesc` | 0 | 0 | 0 | 0 |
| 5 | type `psn `, no data | 0 | −108 | −1704 | 0 |

In cases 2, 3 and 5 the event's address attribute keeps the caller's type and has size 0. It can be replaced later with `AEPutAttributeDesc`, and the finished event can be coerced to launch parameters (`'appa'`).

## 3. Code, Shim, or Patch Changes

**One binary patch, in the image builder; no change to our C99 OS modules.**

- **`goldenpatch` op `appleeventslib_null_target`** (op 61, `tools/host/goldenpatch/stage4b.c`), after `aelib_coercion_fix`. It rewrites 32 words of `_eCAECreateAppleEvent` in place, code+0x4EE8 to +0x4F64. The function reloads several values it already holds in registers; dropping those reloads makes room, so the library does not grow.
- **The added step:** if the converted target has no `dataHandle`, call `AECreateDesc(caller's type, NULL, 0, &target)`. The function already disposes of this descriptor on its way out. If `AECreateDesc` fails, the descriptor stays empty and the caller gets −1704 as before.
- **Checks:** the input hash, all 32 old words and the output hash (`53df6ca6…` → `d7018bb1dbd3999e…`).
- **F-32's guard is unchanged.**
- **Unit tests:** four refusal cases (wrong hash, wrong first word, wrong last word, wrong result), one synthetic pass, and one pass on the real fork, skipped where the fork is absent.

## 4. Verification Matrix

All Copland runs: DingusPPC `pm7500`, 128 MB. The probe is one small scratch program that logs every call and its result.

| Run / Task ID | Machine | Image | Log signature | Verdict |
|---|---|---|---|---|
| `20261221_230349_X-F40_copland_pm7500_slot2` | `pm7500` | last image before F-32 | cases 2, 3, 5: `err=FF94`; three assertions | **FAIL (reproduces)** |
| `20261221_230847_X-F40_copland_pm7500_slot2` | `pm7500` | batch-6 image `6c128f5b…` | cases 2, 3, 5: `err=F958`; no assertion | **FAIL (reproduces)** |
| `20261221_233245_X-F40_refppc` | System 7.5.5 | reference disk | all cases `err=0000` | reference answer |
| `20261221_234315_X-F40_copland_pm7500_slot1` | `pm7500` | batch-7 candidate `6f0e4e59…` | all cases `err=0000`; 95 of 96 log lines identical to System 7.5.5 | **PASS** |
| `20261222_005800_X-F40_copland_pm7500_slot3` | `pm7500` | batch-7 staged image `6f0e4e59…` (gate) | log identical to the candidate run | **PASS** (gate) |

- The one line that differs from System 7.5.5 is older than this fix: `AECreateDesc('null', NULL, 0)` returns a descriptor with a handle on Copland and without one on 7.5.5. Every later step gives the same result.
- **Batch-7 gate (2026-12-21 23:53 to 2026-12-22 01:26, images `6f0e4e59…` / `2c73e4a1…` / `eabd3a12…`, three machines at once; `VERIFIED`):** CST 15/15 on `pm7500` (`20261222_010608_cst_pm7500_all`), 15/15 on `pmg3dt` (`20261222_005511_cst_pmg3dt_all`) and 13/13 on `pm7100` (`20261222_011127_cst_pm7100_all`); 72 of 72 task halts answered on each. WS-R gives 94 of 124 on each machine, with the same verdict, fault kind and stage as batch 6 in every case. A-01, A-03, A-10 and X-HCM pass on all three machines, A-05 and X-MDPC on `pm7500`, with no debugger message that batch 6 does not have. PowerPC programs on `pm7500`: SoundApp PPC and Navigator did not open in the gate's own run (`20261222_011050_pm7500_b4b7_ia`), most likely because the test's open keystroke was lost (`STRONGLY SUPPORTED`, screenshots), and the test did not notice. The test now checks each launch and tries up to three times. Repeated on batch 7 and on the batch-6 golden side by side (`20261222_015803_pm7500_b4b7_iav_b7`, `20261222_015809_pm7500_b4b7_iav_b6`), all six programs open on both, with identical debugger messages; the one difference is Speedometer, which starts and quits normally on batch 7.
- **End users** get this fix only with a new Power Patcher release, which needs the owner's approval.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-40; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); [chronology](../history/chronology.md); the December [development log](../history/development-log/2026-12.md).
- **Known limits:** the probe is a PowerPC program, so the 68K path into the same library is not tested separately (`UNKNOWN`). `AEPutParamDesc` and `AEPutAttributeDesc` with an empty descriptor use the same converter and were not measured (`UNKNOWN`).
- **Next failure:** [FBB-14](LEDGER.md) (a program's own trap that D11E4 never installs), FBB-21 (SimpleText hangs) and F-35 to F-38 (damaged resource files) stay open; capture runs for them follow this promotion. Three further defects found behind F-40 wait for the owner's numbers.

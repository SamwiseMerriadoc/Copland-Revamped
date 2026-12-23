# Copland D11E4 Beta B4 "Appalachia" — Power Mac G3 Failure F-50 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F50-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac G3 Desktop (`pmg3dt`, Beige, ATI Rage on the logic board) under DingusPPC, 128 MB. The driver file is on all three current builds; only a Mac with an ATI Rage uses it.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). `FBufATIPlugin` in the batch-11 goldens is `ac55bfafd8827b86…`, unchanged from D11E4.  
**Status:** **FAILURE F-50 DISSECTED & CLEARED LIVE (`VERIFIED`)** — the display of a Beige G3 never goes dark: the driver accepts the request and does nothing. Promoted 2026-12-23 02:10 (B4 batch 12).

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in a native PowerPC driver.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** When the display is told to save power, the driver answers "done" for standby, suspend and off, and the picture stays. D11E4 itself never sends this request; it became visible with the project's new power server.

**Root cause (`VERIFIED`, disassembly).** The routine behind the request only programs an external colour chip that older ATI cards have. The Rage in the G3 has none, and the routine never touches the chip's own display register.

**Fix (`VERIFIED`).** New `goldenpatch` op `fbufati_setsyncs_crtc`: the routine first switches the two sync signals and the picture in the Rage's own register, then does what it did before.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `FBufATIPlugin`.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The power server does not reach the display."** `DISPROVEN`: the same server darkens the 7500 and the 7100, and on the G3 the driver accepts all three steps.

### 2.2 The Routine That Does Nothing (`VERIFIED`, disassembly)

`HALSetSyncs` (code+0x3308) gets the wanted state: bit 0 = horizontal sync off, bit 1 = vertical sync off, bit 2 = composite sync. It passes fixed values to `DAC_Programming` (code+0x3494), which serves the external colour chip, and returns. The routine is also called after every change of resolution.

### 2.3 The Register That Should Change (`VERIFIED`)

The Rage's `CRTC_GEN_CNTL` (register 0x1C) has one bit for each: horizontal sync off (bit 2), vertical sync off (bit 3) and display off (bit 6).

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `fbufati_setsyncs_crtc`** (`tools/host/goldenpatch/stage4b.c`): the 15 words of the old routine at code+0x3308 to +0x3340. The low byte of `CRTC_GEN_CNTL` gets bits 2 and 3 from the state, and bit 6 when either is set. Then it continues in `DAC_Programming` with the old values. Composite sync is ignored.
- **Checks:** the input hash, all old words and the output hash (`91fd04ce24ad7685…`).
- **Unit tests:** refusals for a wrong hash and wrong words, a second run, and a pass on the real file, skipped where the file is absent.

## 4. Verification Matrix

A small test program sets the display time to 60 seconds and then only waits. A key is pressed from outside while the display is dark. "BLANK" lines come from the emulated Rage.

| Run / Task ID | Machine | Image | Log signature | Verdict |
|---|---|---|---|---|
| `20261222_182639_pmg3dt` | `pmg3dt` | batch-12 power candidate, without the fix | no `BLANK` line in 258 seconds of waiting; the picture stays | **FAIL (reproduces)** |
| `20261222_184215_pmg3dt` | `pmg3dt` | the same with the fix, `3623d97c…` | dark at 113.1 s; key at 133.8 s; picture back at 134.2 s; dark again at 193.5 s | **PASS** |
| Batch-12 gate (23:43 to 02:06, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261223_020439`, `20261223_004657`, `20261223_001201`); WS-R 126 of 126 on each (`20261222_234335`, `20261222_234556`, `20261222_234502`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 352 of 352; nothing new or changed | **PASS** |

- **Not tested:** real hardware. Whether a monitor really goes to sleep depends on the sync signals, which the emulator does not show.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-50; `CHANGELOG.md`; [documentation index](../README.md) (Failures table).
- **Note:** the 7100's display driver refuses standby and suspend and accepts only off. That is an honest answer, not a failure; the power server steps on to off.
- **Next failure:** [F-51](F-51_beige-g3-settings-memory.md).

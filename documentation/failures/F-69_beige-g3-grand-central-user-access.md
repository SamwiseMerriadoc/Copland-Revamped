# Copland D11E4 Beta 4 — Beige G3 Failure F-69 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F69-REPORT`  
**Date:** 2026-12-24  
**Target Platform:** `pmg3dt` Beige G3 (OF 2.0f1, PowerPC 750 / Grackle / Heathrow)  
**Operating System:** Apple Mac OS Copland D11E4 (Beta 4; finding on the golden `bbb12662`, repair tried on the scratch disk `afc559d9`)  
**Status:** **FAILURE F-69 DISSECTED & CLEARED ON THE EMULATOR (`VERIFIED`)** — a program in user mode could reach Grand Central's registers; the one-bit repair is in the goldens since 2026-12-24 05:17 (B4 batch 16).

---

## 1. Executive Summary

- **Symptom (`VERIFIED`):** the isolation suite (ISO-1 at rest, ISO-6 under load) read `6D000000-6D03FFFF` from a user-mode task although `CheckUserAccess` refuses the range. The Power Mac 7500 does not show it; on the Power Mac 7100 the suite has not been run.
- **Cause (`VERIFIED`):** F-22's repair loads `DBAT3U` with `gGrandCentralBase | 7`: 256 KB, `Vs=1`, `Vp=1`. The BAT comes before the page tables, so their "no user access" did not apply.
- **Repair:** `gGrandCentralBase | 6` (`Vp=0`). On the emulated G3 the six isolation tests pass and sound still plays. **Promoted 2026-12-24.** `UNKNOWN`: whether any other D11E4 code reaches the block from user mode; none showed in the runs.

---

## 2. Diagnostic Investigation & Reverse Engineering Findings

The ISO Runner named below is the isolation test program of B4 ([`tests/iso_suite`](../../tests/iso_suite/README.md)); its results are also in [ISO Suite Results](../testing/ISO_Suite_Results.md). Run directories are local (`build/pyport_wt/build/b2s_stress_env/runs/`, `build/snd/probe/runs/`).

### 2.1 The block (`VERIFIED` for the register value; `STRONGLY SUPPORTED` for the base)

`PSMotherboard` after F-22 and the identity change, code offset `0x60E0`:

```
lwz  r3,-40(r2)      ; globals
lwz  r3,8(r3)        ; gGrandCentralBase
ori  r3,r3,7         ; BL = 1 (256 KB), Vs, Vp
mtdbatu 3,r3
```

The only readable refused range is exactly 256 KB and disappears with `Vp=0`, so `gGrandCentralBase` was `0x6D000000` on these 128 MB builds. The value itself was not read; the [F-22](F-22_beige-g3-ram-above-128mb.md) and [F-25](F-25_gossamer-256mb-dbat3.md) reports give `0x71000000 + RAM` for the builds of their date. The F-22 report's "512 KB" was wrong.

### 2.2 Who reaches the block

- `PSMotherboard` sets a Grand Central node's `AAPL,address` to the base plus its `reg` offset (`updateGrandCentralNode`) (`STRONGLY SUPPORTED`, disassembly). So the codec (`+0x14000`) and the sound DMA channels (`+0x8800`, `+0x8900`) are inside; NVRAM (`+0x60000`) is outside and unaffected.
- The sound plug-in (`awacs_plugin.c`) reads and writes the codec through that address. On the 7500, which has no such BAT and no user access there (ISO), it does so at every start; on the G3 with `Vp=0` the start raised no exception. It therefore runs in supervisor mode (`STRONGLY SUPPORTED`; its MSR was not read).
- Interrupt enable and disable in `PSMotherboard` run at interrupt level (supervisor).
- With `Vp=0` the sound run of section 4 played through the same plug-in, interrupts and DMA included.
- `UNKNOWN`: whether any other D11E4 code reaches the block from user mode on the G3.

## 3. Code, Shim, or Patch Changes

`tools/host/goldenpatch/stage4b.c`, operation `psmotherboard_gc_bat_supervisor` (last in the table, Beige G3 only). File `:Hardware Support:PSMotherboard`, code `+0x60F0` (file `0x66B0`): `60630007` -> `60630006`.

- Input SHA-256 `2dcd9578de70d9c5697f7ea3e89b82b26318bd660570b926027a8745524fdd53`
- Output SHA-256 `787db759f337387985400bdb66244d707b7622e697d703f6ec7c25b21b0d7949`

Wrong input and a second run are refused. F-22's prepatch is not changed. Tests: `gcbat_*` in `tests/unit/test_goldenpatch_rsrc_guard.c`; gossamer operation count 130 when the repair was made (in B4 batch 16: 141 `OP` lines, moved-file count 140).

## 4. Verification Matrix

| Run | Machine | Disk (source SHA-256) | RAM | ISO Runner | Result |
|---|---|---|---|---|---|
| `20261223_132251_cst_pmg3dt_only_1` | `pmg3dt` | `bbb12662` | 128 MB | `b2d0d1eb` | ISO-1 FAIL: `6d000000-6d03ffff` readable although `CheckUserAccess` refuses |
| `20261223_132515_cst_pmg3dt_only_2_3_4_5_6` | `pmg3dt` | `bbb12662` | 128 MB | `b2d0d1eb` | ISO-6 FAIL, same range |
| `20261223_141302_cst_pmg3dt_only_1` | `pmg3dt` | `afc559d9` | 128 MB | `71287dc2` | ISO-1 PASS |
| `20261223_142021_cst_pmg3dt_only_2_3_4_5_6` | `pmg3dt` | `afc559d9` | 128 MB | `71287dc2` | ISO-2 to ISO-5 PASS; merged with the run above by `isoreport`, ISO-6 PASS |
| `20261223_185821_cst_pmg3dt_only_1_2_6` | `pmg3dt` | `afc559d9` | 128 MB | `1889a87f` | ISO-1, ISO-2 and ISO-6 PASS in one start |
| `20261223_184427_pmg3dt` (sound) | `pmg3dt` | not recorded in the log | 128 MB | a sound test program | all 25 separator marks of its test sounds in the recording, every call answered 0, no nub events |

- **Run verdicts:** the harness's own verdict is not the isolation result. It marks `132515`, `142021` and `185821` `FAIL` because result lines of the CST numbering it expects (`CST-03` to `CST-06`) are absent from a partial plan, and `132251` `PASS` although its ISO-1 line says `FAIL`. No run had an unexpected exception. The results above are the ISO Runner's own lines.
- **The sound run's disk** is taken to be the `Vp=0` disk (`STRONGLY SUPPORTED`): it is tagged `vp0` and was made for this question, but its log prints no disk hash. It carries the sound plug-in of B4 batch 15; the later plug-in of batch 16 ran with `Vp=0` in that batch's gate (below).
- **Disk:** `afc559d9…` is byte for byte what the operation makes from the scratch disk `7682aa67…` of B4 batch 15; they differ in one byte.
- **Host:** `make check` 511/511 and `make docs` for the operation and its tests. No screenshot is cited.

**Batch 16 gate (2026-12-24, the images that became the goldens):** on `pmg3dt` the sound runs and the recording from a tone file (`20261224_032808`, PowerPC and 68K) passed with the batch 16 sound plug-in and `Vp=0`; CST PASS (`20261224_030519_cst_pmg3dt_all`). The isolation suite was not run on the new golden.

---

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-69; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); development log; a dated correction in the F-22 report.
- **Open:** the operation has not run through the end-user builders (`--gossamer-identity`, the Power Patcher) on a G3 disk.
- **Next failure:** none isolated here.

# Copland D11E4 Beta B4 "Appalachia" — 68K Runtime Failure FBB-23 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-FBB23-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware 1.0.5, PowerPC 601) under DingusPPC, 128 MB, for the dissection; the fix is tested on all three current builds (`pm7500`, `pmg3dt`, `pm7100`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch-8 and batch-9 goldens. Library `Emulator` (folder `68kEnvironment`) there is `6e0541ab…`; on `pmg3dt` it is `d1b73308…`, one byte different because of F-20.  
**Status:** **FAILURE FBB-23 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a program that asked for a trap address with an unusual but valid form of the call ended in a Mixed Mode fatal error. All 16 forms now work as on System 7.5.5. Promoted 2026-12-22 13:20 (B4 batch 10).

**Failure-series note:** found on 2026-12-22 behind FBB-14, with the QuickTime 2.5 installer. Numbered by the owner the same day.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** The QuickTime 2.5 installer (Apple Installer 4.0.3) uses `$A546` to ask for a trap address. On Copland this ends in Mixed Mode error 28, which is fatal.

**Root cause (`VERIFIED`, disassembly and table).** `_GetTrapAddress` and `_SetTrapAddress` are families of trap words. Three bits of the word choose the trap table and say whether register A0 is restored, which gives eight forms of each call. System 7.5.5 accepts all 16. Copland treats the trap word as a selector and looks it up in a list with six entries. Any other form is "unknown".

**Fix (`VERIFIED`).** Before Copland raises the error for such a call, a short routine now replaces the form by the listed one that 7.5.5 treats the same, and searches once more. It runs only where the result today is a fatal error.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"An unlisted *set* call chooses its table by the trap number, as the *get* call `$A546` does."** `DISPROVEN` by the same run: `$A447` and `$A547` always use the OS table.
- **"Rewriting the call in the program is a fair test."** `DISPROVEN`. With `$A546` replaced by `$A146` on a scratch disk, the installer compared two addresses that differ on 7.5.5 and refused the system version. That run says nothing about Copland.

### 2.2 The Forms (`VERIFIED`, run `20261222_053204_X-SPELL_refppc` on System 7.5.5)

| Get | 7.5.5 | Copland before |
|---|---|---|
| `$A146` | old numbering | listed |
| `$A346` | OS table | listed |
| `$A746` | Toolbox table | listed |
| `$A546` | bit 11 of the number: set = Toolbox, clear = OS | **fatal** |
| `$A046 $A246 $A446 $A646` | the call returns, A0 unchanged | **fatal** (from the list; not run singly) |

| Set | 7.5.5 | Copland before |
|---|---|---|
| `$A047` / `$A147` | old numbering | listed / **fatal** |
| `$A247` / `$A347` | OS table | listed / **fatal** |
| `$A647` / `$A747` | Toolbox table | listed / **fatal** |
| `$A447` / `$A547` | OS table, whatever the number | **fatal** |

### 2.3 The Search (`VERIFIED`, disassembly)

The search in `Emulator` runs from code+0xE2C to +0x116C. When no record fits and there is no default record, code+0x116C branches to +0xF68, which raises error 28.

### 2.4 Who Uses the Other Forms

- Apple Installer 4.0.3: `$A546` twice and `$A447` once, in a compressed resource.
- Copland's own `Printing` file has the same calls in a start-up resource. Whether Copland ever runs it is `UNKNOWN`; no such error has been seen at start-up.
- No other program on our test disks has a likely call. Compressed resources were not searched.

## 3. Code, Shim, or Patch Changes

**One binary patch in the image builder; no change to our C99 OS modules.** It is op `emulator_ostrap_spelling_retry` in `tools/host/goldenpatch/stage4b.c`.

- code+0x116C: `b +0xF68` (`4BFFFDFC`) → `b +0x13E0` (`48000274`).
- 26 instructions are appended at code+0x13E0, padded to 0x70 bytes. They act only when the selector is an OS trap word (`selectorInfo` `0x8B`), and then:
  1. for `$A447` and `$A547`, use `$A247`; for `$A446` and `$A546`, use `$A746` or `$A346`, chosen by bit 11 of the number in D0; for every other form, the same form with bit 8 changed (on 7.5.5 this bit only decides whether A0 is restored);
  2. search the list once more;
  3. if there is still no record, go to +0xF68 with the original form, so an unknown call gives the same error as before.
- The library grows from 5,872 to 5,984 bytes inside its disk allocation. Results: `5b6b968497ec05bd…` (`pm7500`, `pm7100`) and `3464f97c5496848f…` (`pmg3dt`).
- The op checks the length, the hash, the section headers and 26 words of the code before it changes anything, and the hash of the result. Unit tests cover eight refusals, a synthetic pass and a real-file pass.

## 4. Verification Matrix

| Run / Task ID | Machine | Disk | Result |
|---|---|---|---|
| `20261222_053204_X-SPELL_refppc_slot1` | System 7.5.5, PowerPC | reference disk + probe `TrapSpell` | the reference: 104 cases, no crash |
| `20261222_054430_X-SPELL_copland_pm7500_slot3` | `pm7500` | batch 8 + the fix + probe | **PASS**: 104 cases, each uses the same table as 7.5.5 |
| `pre_spell` runs, 2026-12-22 09:57 to 10:05 (first run `20261222_095737_X-SPELL_copland_pmg3dt`) | `pmg3dt`, `pm7100`, `pm7500` | the first batch-10 images | **PASS** on each, 108 of 108 result lines |
| `20261222_054430_qt25_vreffix` | `pm7500` | batch 8 + QuickTime 2.5 + the fix | no fatal error; the installer draws its menu bar (§5) |
| Probe `TrapSpell`, `20261222_113230_X-SPELL`, `20261222_113233_X-SPELL` | `pm7500`, `pmg3dt` | the promoted images | **PASS**, 108 of 108 result lines, none different |
| Gate of batch 10, second pass | all current builds | the promoted images | **PASS**: CST PASS on all three (`20261222_125354`, `20261222_113508`, `20261222_113503`); WS-R 112 of 125 on each, only the 13 F-38 cases failing; comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 205 of 205, one of them for work that is not committed yet |

**One difference from 7.5.5 stays (`VERIFIED`):** after the call, D0 holds the trap number instead of 0. That is also so for the forms Copland already accepted.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synchronized:** the failure ledger, the change log, the documentation index, the chronology and the current status.
- **The QuickTime 2.5 installer still does not install.** Two differences are left:
  - **D10:** it looks up its own open file by number in the file table. On Copland, resource files are not in that table, and it stops with "A disk error has occurred".
  - **Error −608**, only when it is started from its document: it reads the "open document" event with an old call that finds nothing on Copland.

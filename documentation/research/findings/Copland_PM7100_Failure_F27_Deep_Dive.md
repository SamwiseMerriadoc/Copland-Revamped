# Copland D11E4 Beta B3 — Power Macintosh 7100 (`pm7100`) Failure F-27 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-F27-REPORT`  
**Date:** 2026-12-06  
**Target Platform:** Power Macintosh 7100/80 (`pm7100`, PDM board, PowerPC 601), ROM `9B7A3AAD`, 136 MB; comparison on Power Mac 7500 (`pm7500`, OF 1.0.5, PowerPC 601)  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"; local 7100 variant of the promoted golden `copland_b3_piedmont_256mb_pm7500.img` `af44b020…`; that golden unmodified on `pm7500`)  
**Status:** **FAILURE F-27 DISSECTED & CLEARED LIVE (`VERIFIED`)** — Get Info on a disk crashes the Finder on the 7100. D11E4's Device Manager treats refNum 0 as "look the driver up by name" for every call type, and the Finder's "Where" Control call has refNum 0 and no name. With refNum 0 answered as "bad unit" (−21), as on System 7.5.5, the Info window opens on the 7100 exactly as on the 7500  

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** On the 7100 variant with F-26 fixed, selecting Copland HD and choosing Get Info crashes the Finder. This happens both from the File menu (run `20261206_230328_pm7100_v3build`) and with Command-I (run `20261206_231023_pm7100_gi1`):
- TLLNub `0x044d` (`len=186`), vector `0x0300`, PC `0xC02593E0`;
- then `0x0451` `Unhandled task exception at 0xC02593E0, task 'MACS', type kUnmappedMemoryException (0x300, data access)`;
- then GX heap asserts (`graphics client not disposed`, `invalid heap`), the Resource Manager assert `!(file->attributes & mapReadOnly)` (`ResourceFile.c` line 542), and a loop of `MACS` faults at `0x54FBE298` / `0xC01902AC` (`kExcludedMemoryException`).
- Counts: run `gi1` had 63 `0x044d` and 72 `0x0451` in 18.6 s; run `v3build` had 390 nub events. The screen is left half-drawn with the watch cursor (`b_getinfo_10s.png`).
- On the 7500 the same action on the unmodified golden opens the Info window with no nub events (run `20261206_232102_pm7500_getinfo`). The stress batteries also use Cmd-I on both the 7500 and the G3.

**Root cause (`VERIFIED`).**
1. For the "Where" line, the Finder (`TDisk::MakeString`, case `0x121A`) sends Control call 21 to the disk's driver:
   - `ioCRefNum` = the volume's `vcbDRefNum`;
   - `ioNamePtr` is never set.
2. D11E4's `Files:VCBCreate` sets `vcbDRefNum` to 0 for every volume, so `ioCRefNum` = 0.
3. D11E4's `Devices:Lookup_Driver`, used by `Io_Common` for Read, Write, Control and Status, treats refNum 0 as "search the unit table by `ioNamePtr`".
4. It calls `EqualString(driver name, ioNamePtr)` for each driver. The fault is the read of the second string's length byte: `lbz r6,0(r7)` with `r7 = ioNamePtr = 0xF98C0154`, leftover stack data.

The classic Device Manager searches by name only for Open; Read, Write, Control and Status with refNum 0 return `badUnitErr` (−21). That is `STRONGLY SUPPORTED`, from the System 7 Device Manager design; it was not traced on the 7.5.5 reference machine.

**Why only the 7100 (`STRONGLY SUPPORTED`).** The defect is in shared code and is reached on every machine. On the 7500 the leftover pointer is readable, no driver name matches, and `Lookup_Driver` returns −21, so the Finder shows its fallback "unknown drive". That is also what the 7500 shows. On the 7100 the leftover value is an unmapped address.

**Fix (`VERIFIED`, local 7100 image only so far).**
- Ten instructions in `Devices:Io_Common` (code `0x69C4..0x69E8`), within the function's own code.
- Behaviour: `ioRefNum` 0 returns −21 through D11E4's existing "driver not found" exit, which also sets `ioResult`. Every other refNum calls `Lookup_Driver` as before. Open is not routed through `Io_Common` and is untouched.
- The 7100 image builder applies it (step 7).
- Image `pm7100_b3_v4.img` (`d16d5426…`, run `20261206_231831_pm7100_gi2`): the Copland HD Info window opens with "Where: Copland HD, unknown drive", 0 nub events. Identical to the unpatched 7500.

**Owner decision (2026-12-06, "follow through in the manner and order you presented").** Like F-26 (option 1): the fix stays in the 7100 builder now. At the next promotion it goes into the golden patcher for `pm7500` and `pmg3dt`, tested with the full CST first.

---

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

1. **"A menu-tracking or input problem left over from F-26" — `DISPROVEN`.** Command-I with no menu involved reproduces the same first fault (run `gi1`, seq 5, PC `0xC02593E0`).
2. **"A bad driver entry in the unit table (e.g. a ROM-loaded 68K SCSI driver left over from the PDM ROM boot)" — `DISPROVEN`.**
   - The first string compared is at `0x014FDDAA` and was read without fault (`r6`; driver at `0x014FDD98`).
   - The faulting read is the **second** argument, which `Lookup_Driver` loads from the request block: `lwz r4,18(r8)` with `r8` = request block = `ioNamePtr`.
3. **"7100-specific Finder or Files behaviour" — `DISPROVEN`.**
   - `vcbDRefNum = 0` is set unconditionally in `VCBCreate`, the same code on every machine.
   - The 7500 reaches the same Control call and shows the same fallback text (§4).

### 2.2 The Fault (`VERIFIED`)

Halt capture by the local nub bridge (`NUBHALTS=2`) on the first `0x044d` (run `20261206_231023_pm7100_gi1`, seq 5):

| Item | Value | Note |
|---|---|---|
| PC (SPR `0x20`) | `0xC02593E0` | `_eEqualString` (`0xC02593A8..0xC0259414`) `+0x38`: `lbz r6,0(r7)` |
| LR (SPR `0x21`) | `0x54B13664` | `Lookup_Driver` `+0xE0` (code `0x5814`, after `bl EqualString`) |
| `r3` / `r4` | `0x014FDDAB` / `0xF98C0155` | string pointers + 1 |
| `r6` | `0x014FDDAA` | first string = driver name (`dCtlDriver + 0x12`) |
| `r7` | **`0xF98C0154`** | second string = `ioNamePtr` (unmapped) |
| `r8` | `0x01584D08` | the request block, inside the Finder's `TDisk::MakeString` frame |

Code at the PC, from the captured window (`EqualString` keeps its arguments at `88(r1)` / `92(r1)`):
```
c02593d4  lwz r6,88(r1)   ; first string
c02593d8  lbz r5,0(r6)    ; its length byte (read OK)
c02593dc  lwz r7,92(r1)   ; second string
c02593e0  lbz r6,0(r7)    ; <- kUnmappedMemoryException
```

Back chain (symbols from the nub):
- `Lookup_Driver` ← `Io_Common` ← `_ePBControlSync`;
- ← **`TDisk::MakeString(TString*, unsigned short)`** (return `0x558CD554`);
- ← `TIcon::GetString` ← `TFSObject::GetString` ← `TFolder::GetString` ← `TDisk::GetString` ← `TDisk::MakeString` ← …

### 2.3 Finder: the "Where" Control Call (`VERIFIED`)

Fragment `Mac OS Folder:Finder`:
- 1,714,873 B, SHA-256 `96ec7d7b9afd09b4…`;
- code at file `+0x5A20`, 5,013 traceback functions;
- `TDisk::MakeString` code `0x44910..0x44F30`; runtime start `0x558CD330`, so the return address is at code `0x44B34`.

For string selector `0x121A` ("Where"), unless the disk is ejected, the function builds a request block on its stack:

| Field | Offset | Value |
|---|---|---|
| `ioVRefNum` | `+0x16` | `TDisk::RealDriveNumber()` |
| `ioCRefNum` | `+0x18` | `TDisk::RealDriverRefnum()` |
| `csCode` | `+0x1A` | `0x15` (21) |
| `csParam` | `+0x1C` | `1` |
| `ioNamePtr` | `+0x12` | **not written** |

It calls `PBControlSync`. If that fails, it repeats the call with `csCode` `0x17`. If that also fails, it picks a fallback string from `STR#` `0x11F8` according to the refNum: −5 and −2 have their own strings, anything else gets item `0x17`, "unknown drive".

`TDisk::RealDriverRefnum` reads `vcbDRefNum`: the VCB pointer at `TDisk+0x1B8`, half-word at `+0x4A`. `RealDriveNumber` reads `vcbDrvNum` at `+0x48`.

### 2.4 Files: `vcbDRefNum` Is Always 0 (`VERIFIED`)

Fragment `System Libraries:Files` from the promoted golden:
- 202,776 B, SHA-256 `d9800073f66313e6…`; code at file `+0x3130`;
- `VCBCreate` code `0x22754..0x229F4`. An identical function body is also in the copy `bc05eb4b…` that was analysed first.

```
2283c  neg  r12,r12        ; -vRefNum
22844  sth  r12,72(r3)     ; vcbDrvNum  = -vRefNum
2284c  sth  r4,74(r5)      ; vcbDRefNum = 0   (r4 = 0)
```

These are the only half-word stores to offsets 72/74 in `Files`. The word stores at offset 72 (`GetVInfoComn`, `CatInfo…AssignTo…PB`, `FInfoPropertiesAssignToPB`, `VCBWritePropertiesToVolume`) fill parameter blocks or property buffers; that they do not target the VCB is `STRONGLY SUPPORTED`.

### 2.5 Devices: refNum 0 Means "By Name" for Every Call (`VERIFIED`)

Fragment `System Libraries:Devices`:
- 44,672 B, SHA-256 `226117a9a88f0798…`; code at file `+0xE50`;
- runtime code base `0x54B0DE50` (`Lookup_Driver` at `0x54B13584` = code `0x5734`).

`Lookup_Driver` (code `0x5734..0x592C`):
- If `ioRefNum` (`lha 24(PB)`) is 0, it walks the unit table (`LMGetUnitNtryCnt` / `LMGetUTableBase`). For each entry whose DCE has a driver, it calls `EqualString(driver + 0x12, *(PB + 0x12), false, false)`: code `0x57F4..0x5810`, `lwz r4,18(r8)` with `r8` = PB.
- With no match it returns −21 (`0x5854..0x5868`).
- Otherwise it indexes the unit table with `~ioRefNum`.

Callers: `Io_Open`, `_ePBOpenSync` (which first clears `ioRefNum`), `Io_Close`, `Io_Common`, `Io_Status` (csCode 1 only), `Kill_Io`, `Finish_Io_Request`, `IOShimCommandIsComplete`.

`Io_Common` (code `0x69A8..0x6C64`) is called by `_ePBRead…`, `_ePBWrite…` and `_ePBControl…` (Sync, Async, Immed) and by `Io_Status` for other csCodes. Open never goes through it.

**Classic semantics (`STRONGLY SUPPORTED`):** the System 7 Device Manager resolves a driver by name only in `_Open`. For `_Read`, `_Write`, `_Control`, `_Status` and `_KillIO` it indexes the unit table with `~ioRefNum`; refNum 0 (`~0 = 0xFFFF`) fails the `UnitNtryCnt` bound and returns `badUnitErr` (−21). This was not traced on the 7.5.5 reference machine.

### 2.6 Why the Discriminator Is in `Io_Common`, Not `Lookup_Driver` (`VERIFIED`)

Restricting the name search inside `Lookup_Driver` by `ioTrap` was considered and rejected:
- `Io_Open` calls `Lookup_Driver` before it writes `ioTrap` (`0xA000`);
- the native `_ePBOpenSync` never writes `ioTrap`;
- so an Open could carry a stale trap word.

Patching `Io_Common` covers exactly Read, Write, Control and Status, and leaves Open untouched.

---

## 3. Code, Shim, or Patch Changes

**Binary patch** (`Devices:Io_Common`, 10 instruction words, fragment file offset `0x7814` = code `0x69C4`). Applied by the local 7100 image builder (step 7, `build/pm7100_tools/build_pm7100.sh`, not committed). The builder finds the 40-byte original sequence, asserts that it occurs exactly once, and is idempotent. Image offset in the 7100 variant: `0xAA5E14`.

| Code | Original | Patched | Patched meaning |
|---|---|---|---|
| `0x69C4` | `8061007C` `lwz r3,124(r1)` | `B0830006` | `sth r4,6(r3)`: `ioTrap` = trap (as before; `r4` still holds it) |
| `0x69C8` | `80810078` `lwz r4,120(r1)` | `A8030018` | `lha r0,24(r3)`: `ioRefNum` |
| `0x69CC` | `B0640006` `sth r3,6(r4)` | `3860FFEB` | `li r3,-21` |
| `0x69D0` | `80610078` `lwz r3,120(r1)` | `2C000000` | `cmpwi r0,0` |
| `0x69D4` | `38810038` `addi r4,r1,56` | `41820010` | `beq 0x69E4`: refNum 0 → status −21 |
| `0x69D8` | `4BFFED5D` `bl Lookup_Driver` | `80610078` | `lwz r3,120(r1)`: PB |
| `0x69DC` | `60000000` `nop` | `38810038` | `addi r4,r1,56` |
| `0x69E0` | `B061003C` `sth r3,60(r1)` | `4BFFED55` | `bl Lookup_Driver` (unchanged target `0x5734`) |
| `0x69E4` | `A881003C` `lha r4,60(r1)` | `B061003C` | `sth r3,60(r1)` |
| `0x69E8` | `2C040000` `cmpwi r4,0` | `2C030000` | `cmpwi r3,0`, then the original `bne 0x6C44` |

- `0x6C44` is D11E4's existing error exit: `ioResult` = status, return status. It is the path a failed `Lookup_Driver` already took, so the refNum-0 result is the same −21 a failed name search returned on the 7500, now reached without the search.
- `Lookup_Driver` returns its status sign-extended (`extsh`), so `cmpwi r3,0` is equivalent to the original reload and compare.
- `r4` is next written before use (`0x6A2C`).
- The `nop` after a same-fragment `bl` needs no TOC restore.

**Local tooling** (git-ignored, `build/pm7100_tools/`): `gi7100.sh` (boot, select Copland HD, Command-I), `nubbridge2.py` (`NUBHALTS=n` captures the first n `0x044d` contexts with registers, back chain, frames and the code window at the PC), `gi7500.py` (the same Get Info check on `pm7500` through the stress harness).

No C source in `copland-os` changed for F-27.

---

## 4. Verification Matrix

7100 runs: DingusPPC `-m pm7100` (permanent emulator build), ROM `9B7A3AAD`, 64+64 MB, nub answered like the harness; scratch copies of local 7100 variants. The 7500 run: stress harness (`CoplandStressSession`, `auto_continue_llnub`, `decline_task_exceptions`), scratch copy of the promoted golden.

| Run | Machine | Image | Signature | Screenshot (`screenshots/2026-12-06/<run>/`) | Verdict |
|---|---|---|---|---|---|
| `20261206_230328_pm7100_v3build` | `pm7100` | `pm7100_b3_v3.img` (`843956ac…`, F-26 only) | File menu → Get Info: `0x044d` seq 5, `0x0451` seq 7 `Unhandled task exception at 0xC02593E0, task 'MACS', type kUnmappedMemoryException (0x300, data access)`, then GX and `mapReadOnly` asserts and a fault loop (390 events) | `b_drag_held.png`, `b_drag_released.png`, `b_getinfo_10s.png` | **FAIL (first seen)** |
| `20261206_231023_pm7100_gi1` | `pm7100` | `pm7100_b3_v3.img` | Command-I: same seq 5 / seq 7; halt capture §2.2; 63 `0x044d` + 72 `0x0451` in 18.6 s | `g_info3.png`, `g_info10.png` | **FAIL (reproduced, dissected)** |
| `20261206_231831_pm7100_gi2` | `pm7100` | `pm7100_b3_v4.img` (`d16d5426…`, F-26 + F-27) | Command-I: Info window "Copland HD Info", Kind disk, Size 113.3 MB, **Where: Copland HD, unknown drive**, Created, Modified; **0 nub events** | `g_info10.png` | **PASS** |
| `20261206_232102_pm7500_getinfo` | `pm7500` | promoted golden `af44b020…` (unpatched) | same window, **Where: Copland HD, unknown drive**; no `0x044d`/`0x0451` | `gi_info.png` | **PASS (comparison: identical outcome)** |

Builder check: `build/pm7100_tools/build_pm7100.sh` rebuilt v4 from the golden twice. The outputs differ from `pm7100_b3_v4.img` in 4 bytes, the HFS modification date written by `hcopy`; the patch bytes are identical.

Regression scope: only the 7100 variant carries the patch so far. No CST was run (paused by the owner). The `pm7500`/`pmg3dt` goldens are unchanged, and adoption goes through the full CST at the next promotion.

---

## 5. Synchronized Documentation & Next Failure Isolation

- [`documentation/testing/B2S_Standardized_Stress_Failure_Ledger.md`](../../testing/B2S_Standardized_Stress_Failure_Ledger.md): added **Failure F-27** (DISSECTED & CLEARED LIVE, 2026-12-06).
- [`documentation/research/Copland_Project_Chronological_History.md`](../Copland_Project_Chronological_History.md): **Stage 36** (with F-26).
- [`documentation/progress/current-status.md`](../../progress/current-status.md), [`documentation/progress/development-log.md`](../../progress/development-log.md), [`documentation/README.md`](../../README.md), `CHANGELOG.md`.
- Related: [F-26 Deep Dive](Copland_PM7100_Failure_F26_Deep_Dive.md) (input-server race, same image line).
- **Next failure:** none isolated. Open observations on the 7100, not numbered:
  - hover without the button over an open menu does not highlight items (`UNKNOWN` on the 7500);
  - about 5,000 reads of unmapped physical `0x40408000` while the loader runs (the boot is not affected).

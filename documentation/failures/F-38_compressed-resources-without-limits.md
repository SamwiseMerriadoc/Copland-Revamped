# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-38 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F38-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** all current builds (`pm7500`, `pmg3dt`, `pm7100`) under DingusPPC. The code is machine-independent.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). `Resources` in the batch-10 goldens is `5103af733b0e8674…`; the fix is applied after F-42's (`e5e9c18c…`).  
**Status:** **FAILURE F-38 DISSECTED & CLEARED LIVE (`VERIFIED`)** — opening damaged compressed resources overwrote memory and could bring the system down. The two decompression routines now have limits. **Promoted 2026-12-22 17:04 (B4 batch 11).**

**Failure-series note:** numbered by the owner on 2026-12-20 after the first WS-R runs; on 2026-12-22 the owner chose fix A, limits in both routines.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Seven damaged version-8 compressed resources fault while they load, on every build. Others seem to load, but they leave damaged memory behind. Later files then fail too, the known-good control file no longer reads back, and in one run the whole system died (`pm7500`, first WS-R runs, case `cmp8-random`).

**Root cause (`VERIFIED`, disassembly).** The Resource Manager's two decompressors, `DonnDecompress` (version 8) and `GreggyDecompress` (the other versions), follow the compressed data without any limit on what they read, write or remember. Before that, both callers place the compressed bytes at the end of the new block without checking that they fit, so a wrong size in the header makes the read start *before* the block.

**Fix (`VERIFIED`).** New `goldenpatch` op `resources_decompress_limits`: our own C99 decompressors, with limits everywhere, stand in the place of the two old routines, and the sizes are checked before the data is read. A damaged resource is refused with −186 (`CantDecompress`), System 7's own error for this. Well-formed resources expand to the same bytes as before.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `Resources` (file offset = code + 0x80).

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"Each failing file is a fault of its own."** `DISPROVEN`: run on a fresh system, most of the later compressed cases pass (`pm7500` run `101400` of the [first WS-R runs](../research/findings/WSS_WS-R_First_Runs_2026-12-20.md)). They fail in the full suite because earlier files have already damaged the heap.

### 2.2 The Read That Starts Before the Block (`VERIFIED`)

`RsrcDir_GetSize` allocates H bytes: the expanded size plus the overrun, both from the resource's own header. `DecompressDonnResource` (code+0x63F8) and `DecompressGreggyResource` (code+0x610C) then read the compressed bytes to `block + H − length`. If the header is damaged, the length can be larger than H, and the read overwrites whatever lies in front of the block. That is the heap damage that builds up from file to file.

### 2.3 Decompressors Without Limits (`VERIFIED`)

- `DonnDecompress` (code+0xFD08) and `GreggyDecompress` (code+0x10BB8) stop only at the data's own end mark. Nothing limits the source, the output or the table of remembered strings.
- Both callers finish by setting the block to the expanded size, even if that is more than H.
- A work buffer of 2 bytes, which a header may ask for, is written with 4 bytes at once.

## 3. Code, Shim, or Patch Changes

- **New C99 module:** `source/copland/system/resource_decompress_limits.c` (443 lines) and `include/copland/resource_decompress_limits.h`. It is written for this project from the observed behaviour of the two routines. Its PowerPC build is the tracked `config/pef/canonical/ResourceDecompressLimits.bin` (4,932 bytes; Makefile rule and linker script `config/pef/resource_decompress_limits.ld`).
- **`goldenpatch` op `resources_decompress_limits`** (`tools/host/goldenpatch/stage4b.c`), after `resources_rejoin_chain_priority` ([F-42](F-42_resource-map-put-back.md)). It writes the module over the two old routines (code+0xFD08 and code+0x10BB8). The library does not grow. Two calls, at code+0x65F4 and code+0x61A4, go through small stubs that compare the length and the expanded size with H first.
- **Hashes:** `e5e9c18c…` → `ecaec6d5…`.
- **Left in place:** D11E4's `RememberData` and `GetEncodedValue` stay in the library without a caller.
- **Not covered:** a decompressor that a program brings along (a `'dcmp'` resource) has no limits, as on System 7.5.5.

## 4. Verification Matrix

| Run | Machine | Image | Result | Verdict |
|---|---|---|---|---|
| WS-R in the batch-10 gate | all three | batch 10 | 13 of 125 files fail, and WSR-02 and WSR-03 (the control file) fail | **FAIL (reproduces)** |
| WS-R, 2026-12-22 14:08 to 14:11 | all three | batch-11 candidates | 125 of 125 files pass, WSR-01 to WSR-03 pass; `cmp8-random` left out | **PASS** |
| WS-R in the batch-11 gate (`20261222_143421`, `20261222_143050`, `20261222_143117`) | all three | the promoted images | 126 of 126 files pass, `cmp8-random` included; WSR-01 to WSR-03 pass | **PASS** |
| Gate of batch 11 (14:30 to 17:01, restarted at 15:45 for its last 21 jobs, three emulators at once) | all three | the promoted images | CST PASS on all three (`20261222_170004`, `20261222_145744`, `20261222_145710`); WS-R 126 of 126 on each (`20261222_143421`, `20261222_143050`, `20261222_143117`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 252 of 252 | **PASS** |

- **No good resource is refused.** 6,174 real compressed resources from the goldens, the System 7.5.5 disks and the program disks expand to the same bytes with the old and the new code.
- **Random damage:** 1.5 million altered inputs under the address and undefined-behaviour sanitizers, without a finding.
- **The PowerPC bytes themselves:** 10,041 cases under `qemu-ppc` give the same results as the host build.
- **Unit tests:** `tests/unit/test_resource_decompress_limits.c` (synthetic resources, no Apple data) and the op's refusal and pass cases in `test_goldenpatch_rsrc_guard.c`.
- **Not tested:** real hardware.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-38; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); the December [development log](../history/development-log/2026-12.md).
- **WS-R** has no known failing file any more, so from batch 11 on the gate runs all 126 files and accepts no failure.
- **Next failure:** none isolated here.

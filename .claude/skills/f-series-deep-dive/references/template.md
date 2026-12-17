# Deep-dive template (F-19 calibre)

Copy into `documentation/failures/F-<NN>_<slug>.md` (FBB sub-series: `FBB-<NN>_<slug>.md`), where
`<slug>` is a few lowercase hyphenated words naming the failure, e.g. `F-26_pm7100-input-registry-race.md`
(naming rule: ADR-0011 D4). Replace every `<…>`. Delete guidance lines in *italics*.

```markdown
# Copland D11E4 Beta <milestone> — <platform> Failure F-<NN> Comprehensive Technical Report

**Document ID:** `COPLAND-<MILESTONE>-F<NN>-REPORT`  
**Date:** <YYYY-MM-DD>  
**Target Platform:** <machine(s): `pm7500` Power Mac 7500 (OF 1.0.5, PowerPC 601) and/or `pmg3dt` Beige G3 (OF 2.0f1, PowerPC 750 / Grackle / Heathrow / ATI Rage II+)>  
**Operating System:** Apple Mac OS Copland D11E4 (Beta <milestone> / `<golden image>` <SHA-256 prefix>)  
**Status:** **FAILURE F-<NN> <DISSECTED | DISSECTED & CLEARED LIVE> (`<class>`)** — <one-line outcome>  

---

## 1. Executive Summary

*Three short paragraphs or bullets: (a) symptoms exactly as observed (verdict, notification
types, PC/addresses, assert text, screen state); (b) root cause(s) with their evidence class;
(c) the fix or current status, and what is still UNKNOWN.*

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)
*Each ruled-out idea, the test that ruled it out, run/task ID.*

### 2.2 <Mechanism, e.g. call chain / protocol trace> (`VERIFIED`)
*PEF fragment path + SHA-256, code-section offset, Ghidra/runtime address, disassembly excerpt
(a few lines), register values, TLLNub event fields, log lines with timestamps. Disk/virtual/
physical offsets where patches are involved.*

### 2.3 <Further findings> (`<class>`)

## 3. Code, Shim, or Patch Changes

*For each change set: exact file path (repo-relative), line range or byte offset, before → after,
and why. Binary patches: fragment, offset, original bytes, new bytes, instruction meaning. Say
explicitly when there were zero binary patches.*

## 4. Verification Matrix

| Run / Task ID | Machine | Image | RAM | Flags | Log signature | Screenshot | Verdict |
|---|---|---|---|---|---|---|---|
| `<YYYYMMDD_HHMMSS_name>` | `pm7500` | `<img>` | `<MB>` | `<--auto-continue-llnub …>` | `<exact line/event>` | `screenshots/<date>/<run>/<file>.png` | **<PASS/FAIL/SURVIVED…>** |

*Include failing baselines as well as passing fixes, both machines when the failure is
cross-machine, and any regression runs (CST, stress batteries, unit tests).*

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line and index link added (list them); chronology and current-status only if the stage or overall state changed.
- Next failure: <F-ID or "none isolated">, with the evidence that isolates it.
```

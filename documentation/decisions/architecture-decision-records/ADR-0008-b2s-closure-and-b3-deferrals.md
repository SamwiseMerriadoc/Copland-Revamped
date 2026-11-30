# ADR-0008: Beta B2-S Closure and Deferrals to Beta B3 "Piedmont"

## Status
Accepted (2026-11-30) by the project owner.

## Decision (owner declaration, verbatim)
The owner chose the "close by decision" path in full and declared that while:

> B2-S has not been completed to the most intense standard possible, the standard was intense enough that it has been determined that Failure F-23 may be deferred to Beta B3 "Piedmont," and this stage may therefore be declared closed. While B2-S has to this point used a 13-Stage Stress Test Suite, B3 will begin with the production of a standardized 15-Stage Stress Test Suite meant to be reproducible by any tester outside of the initial environment. Furthermore, in-guest driver binding, the PageAllocator swap and BSStoreRW are all to be moved to Beta B3 "Piedmont," and are required to be completed/solved before the stage can be determined to be closed.

## Context
The 2026-11-30 closure review found the hardware bring-up and emulation work of Beta B2-S strong, and the in-guest driver work and closure discipline incomplete:

- **Met (`VERIFIED`):** live Finder desktop on `pm7500` and Beige G3 (`pmg3dt`, 32–256 MB); full 13-test standardized stress matrix crash-free on current-HEAD golden images (`pm7500` 14/14 runs, `pmg3dt` 12/12 runs, `SURVIVED (0)`), with `STRESS-08` and `STRESS-12` now proving target coverage on both machines; `elf2pef v3.1` (ADR-0007); byte-for-byte reproducible golden images; DingusPPC `OhciUsb` controller and patch reproducible from source.
- **Open at closure:**
  1. **Failure F-23 (candidate):** a Monitors CP colour-depth change crashes D11E4 on both machines (`WindowNudging.c:685/397` asserts → unhandled `kTrapException (0x700)` loop). Isolated, not dissected. Evidence: [failure ledger](../../testing/B2S_Standardized_Stress_Failure_Ledger.md), [`F23_candidate_2026-11-30.json`](../../testing/evidence/F23_candidate_2026-11-30.json).
  2. **In-guest driver binding:** `B2S_Drivers.pef` is loaded and `B2S_NdrvInit` runs under D11E4, but the device lookup returns `-2550`; no `"AAPL,address"` mapping; `BlockStorageServer` USB-MSC registration untested in-guest.
  3. **PageAllocator swap:** an injected reconstructed `PageAllocator.pef` stops at `DefaultAllocator.c:168` (cause `UNKNOWN`; the elf2pef LR clobber is `DISPROVEN` as the cause).
  4. **`BSStoreRW`:** exported with a `uint64_t` argument that SysV PPC32 and Apple PowerPC pass in different GPRs (not bridged by the CFM entry thunk).

## Consequences
- **Beta B2-S (`M3-S`) is CLOSED as of 2026-11-30** (annotated git tag `beta-b2s-closed`).
- **Beta B3 "Piedmont" (`M4`) opens with, as its first deliverable,** a standardized **15-stage** stress test suite that a tester outside the original environment can reproduce (documented assets, emulator build, NVRAM seeding, display/input requirements, and machine-checkable pass/fail plus `target_exercised` evidence for every stage).
- **Beta B3 "Piedmont" closure gates** (all must be completed/solved before B3 can be declared closed):
  1. In-guest driver binding (`B2S_Drivers.pef` binds to its device inside D11E4 and performs I/O).
  2. PageAllocator swap (a reconstructed `PageAllocator.pef` replaces Apple's at boot without `DefaultAllocator.c:168`).
  3. `BSStoreRW` (the 64-bit argument ABI mismatch is resolved).
- **Failure F-23 is deferred to Beta B3 "Piedmont".** Its Rule 22 / `AGENTS-6` deep-dive report becomes due when it is dissected or cleared.
- B3's existing scope (68k compatibility and System 7.5.5 applications) is unchanged.

## Carried Forward (recorded for completeness; not closure gates under this decision)
- Windows 11 CI parity and GitHub Actions execution (no Actions run has been observed for this repository; see `documentation/progress/blockers.md`).
- Symptom-suppressing binary patches whose root causes are unexplained (`BASE-OpenTptATalk-TeardownATConfig`, `BASE-TimeManager-323`).
- Missing F-series deep dives for F-20/F-21 (cleared before Rule 22 existed) and the un-numbered TeardownATConfig / `pmg3dt` 32 MB fixes.

## References
- [ADR-0006](ADR-0006-cfm-import-table-ground-truth.md), [ADR-0007](ADR-0007-cfm-entry-thunks.md)
- `documentation/mvp/roadmap.md`, `documentation/progress/blockers.md`

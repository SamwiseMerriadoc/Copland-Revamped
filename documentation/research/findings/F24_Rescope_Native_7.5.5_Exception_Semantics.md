# F-24 Re-Scope: Native System 7.5.5 68K Exception Semantics

* **Document ID:** `F24-RESCOPE-01`
* **Date:** 2026-12-01
* **Target platform:** Copland D11E4 Beta B3 (`pm7500` 601, `pmg3dt` G3), compared with two native System 7.5.5 references.
* **Status:** **APPROVED by the owner (2026-12-01): re-scope (R1/R2), CST-15 revision (§4), and R3 = yes (the Blue Box reports System 7.5.5 to 68K programs).** No code has been changed yet. It replaces the "full routing (kernel + Emulator)" direction chosen on 2026-11-30, as the owner asked on 2026-11-30: "if we need to change direction on the fix for F-24 in order to meet the agnostic criteria then that needs to be scoped out."
* **Related:**
  * F-24 dissection: [ledger](../../testing/B2S_Standardized_Stress_Failure_Ledger.md), § "F-24 Dissection".
  * Measurements: [comparison plan §4](../../testing/B3_Native_7.5.5_Comparison_Plan.md).
  * Background: [rationale](../B3_68K_Side_By_Side_Reference_Rationale.md).

## 1. Summary

A three-way measurement with the same 68K program (BusErrProbe) on a native 68K Mac, on a native PowerPC Mac, and on Copland shows the following:

1. **Copland's Blue Box already delivers 68K bus errors correctly**, provided vector `0x8` holds a valid handler (`VERIFIED`).
   * The program's handler receives every fault.
   * The frame is well-formed: format $B, the same as Apple's 68K emulator on the native PowerPC reference.
   * The program resumes normally.
2. **The defect is only the system's default handlers.**
   * Copland's 68K vectors 2 and 3 hold the unmapped address `0x000A0000`, and vectors 4–9 hold `0xFFFFFFFF`.
   * On both native machines these vectors point to System 7.5.5's exception stub table. The dispatcher behind it quits only the faulting application, with the alert "…unexpectedly quit, because an error of type *n* occurred", and the system continues.
   * In Copland, an unhandled 68K fault instead becomes the emulator's double-fault trap. The application dies without an alert.
3. Therefore **no new kernel behaviour is needed.** The re-scoped fix restores the missing 68K system exception handlers so that unhandled 68K exceptions follow the native 7.5.5 path.

   The original direction, routing 68K faults to a native Copland task handler, would be a change to the D11E4 kernel contract (ledger: `RunExceptionHandler` does not chain). It would also make a 68K program's fault visible in a way no 7.5.5 program can expect. The agnostic criterion rules it out.

## 2. Evidence (all `VERIFIED` unless marked)

**BusErrProbe test sequence.** T1 reads the vectors. T2 performs handled loads with the program's own handler at `0x8`. T3 performs a handled store. T4 performs an unhandled load. Source: `tests/b3_native_reference/busprobe/BusErrProbe.s`.

| | 68K reference (Quadra 800, 68040) | PPC reference (Power Mac 7500, Apple 68K emulator) | Copland B3 `pm7500` (run `20261201_131409`) |
| --- | --- | --- | --- |
| Vector 2 (`0x8`) / 3 (`0xC`) | `000304D6` / `000304D8` | `0006FA76` / `0006FA78` | **`000A0000` / `000A0000`** |
| CPUFlag / SysVersion | `04` / `0755` | `02` / `0755` | `02` / **`0800`** |
| T2 handled loads | fault → handler, format **7**, SR `2000`, resumed | fault → handler, format **$B**, SR `0004`, resumed (`60000000`; DingusPPC does not fault `FC000000`/`F9000000`) | fault → handler, format **$B**, SR `2000`, resumed (all three addresses) |
| T3 handled store | fault → handler, resumed | fault → handler, resumed | fault → handler, resumed |
| T4 unhandled load | alert "…unexpectedly quit… error of type 1"; system continues | same | recursive `kIllegalInstructionException` at `RunEmulator+0x43C`; "Unhandled task exception … task 'BEPr'"; **no alert**; system continues |

**The native system handler.** Disassembled live on the 68K reference through the QEMU monitor:

1. The vectors point into a table of `bsr.s` stubs at `0x000304D6…`, which all call a dispatcher at `0x00030484`.
2. The dispatcher computes the exception ID from the stub's return address: bus error = 1, address error = 2, and so on. It stores the ID in low-memory `DSErrCode` (`0x0AF0`).
3. When the Process Manager is active and the faulting context is an application, it takes the per-application path at `0x000304F4`. That path produces the "unexpectedly quit" alert and terminates only that application.
4. Otherwise it chains to a debugger's saved vector if one is installed (MacsBug).
5. Failing both, it calls `_SysError` (`0xA9C9`), the bomb box.

The PowerPC reference's vectors point into an equivalent stub area at `0x0006FA76`; it was not disassembled.

**Copland's vector contents** were read live in the F-24 dissection (ledger): vectors 2–3 = `0x000A0000`, 4–9 = `0xFFFFFFFF`, Line-A valid. Who writes `0x000A0000` is `UNKNOWN`.

## 3. Re-scoped fix direction (proposal)

**R1. Valid system handlers for the 68K exception vectors (vectors 2–9 at least: bus, address, illegal, zero-divide, CHK, TRAPV, privilege, trace).**

They must reproduce the native dispatcher's behaviour:
* record the ID in `DSErrCode`;
* if the faulting 68K context is an application, terminate only that application with the native "unexpectedly quit… error of type *n*" behaviour, and have the system continue;
* chain to an installed 68K debugger if one exists;
* otherwise fall back to `SysError`.

Implementation options, to be chosen after reverse engineering (RE). Each is `HYPOTHESIS` until checked:

* **(a) Find what D11E4 meant to place at `0x000A0000`.** It could be a 68K exception page that the Blue Box or Emulator was supposed to map. If D11E4 contains that code and only the mapping or initialisation is missing, enabling it is the most faithful fix.

  RE targets:
  * the `Emulator` fragment's vector-table initialisation;
  * Blue Box / Process Manager start-up;
  * any 68K resource (`'ptch'`, `'PTCH'`, `'lpch'`, `'boot'`) holding a `bsr.s` stub table.
* **(b) Locate D11E4's own 68K `SysError` / Process Manager "application died" path** and point the vectors at a stub table that reaches it. This is the same structure as 7.5.5, using D11E4's code.
* **(c) If D11E4 has neither,** install a project-written stub table and dispatcher, written as 68K code in a patched resource (the patcher route used for F-23). It would terminate the faulting Blue Box process through D11E4's process-termination call and show the native alert text.

**R2. No kernel change and no native routing of 68K faults.**
* The 2026-11-30 "full routing (kernel + Emulator)" direction is withdrawn.
* The Emulator's double-fault trap (`'Dbl '`) stays as it is. It is then reached only for real double faults, as intended.

**R3. Process identity.** Copland reports `SysVersion = 0x0800` to 68K programs, where a native machine reports 7.5.5. That is observable. Whether the Blue Box should present 7.5.5 to 68K programs is an **owner decision**; it is not part of the F-24 fix.

## 4. Consequences for CST-15 (owner approval needed: the CST standard changes)

CST-15 currently expects that "every protected access faults; protected data unchanged; 68K calls still exact afterwards". It relies on CST Runner's **native** task exception handler to recover a 68K fault. Under the agnostic criterion, that expectation cannot be met by design: a 68K fault belongs to the 68K world.

Proposed revision of CST-15's 68K protection probes:

* **(i)** The 68K routine installs its own bus-error handler at `0x8`, as native programs such as BusErrProbe do, and expects:
  * every protected access to be delivered to that handler, with a format-$B frame and the correct fault address;
  * protected data to be unchanged;
  * Mixed Mode to still be exact afterwards.
* **(ii)** A new, last sub-probe performs an unhandled 68K fault in a separate helper application. It expects that application to be terminated with the native alert behaviour, CST Runner to continue, and the system to survive.

Evidence that (i) already passes on Copland is BusErrProbe T2/T3: delivery works today. Probe (ii) fails until R1 is done.

## 5. Verification plan (after implementation)

1. BusErrProbe on Copland, both machines: T1 shows valid vectors; T2/T3 are unchanged; T4 produces the "unexpectedly quit… error of type 1" behaviour and the system continues. Run with `tests/b3_native_reference/run_busprobe_copland.py`.
2. Revised CST-15 PASS on `pm7500` and `pmg3dt`, with CST-01..14 unchanged (full suite runs).
3. Regression: STRESS-07 and the B2-S batteries, plus comparison-plan scenario A-10 (another program works after an unexpected quit).
4. Then the F-19-calibre F-24 Deep Dive and the synchronized ledger/history/status updates (AGENTS.md rule 6).

## 6. Owner decisions (2026-12-01: all approved)

1. Approve the re-scope: R1/R2 replace "full routing (kernel + Emulator)".
2. Approve the CST-15 revision (§4). It changes the standardized suite.
3. R3: should the Blue Box report System 7.5.5 (`SysVersion`/Gestalt) to 68K programs? **Yes**: added to the B3 work alongside R1.

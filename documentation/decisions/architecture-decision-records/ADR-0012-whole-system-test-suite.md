# ADR-0012: Adopt the Whole-System Test Suite (WSS)

## Status
**Accepted (2026-12-19).** The owner accepted all eight open recommendations of the [design](../../testing/B4_Whole_System_Test_Suite_Design.md) on 2026-12-19, and the same evening asked for the suite to be adopted. Nothing in it is built yet. This ADR records what adoption means and the build plan.

## Context
- On 2026-12-19 the CST passed on all three current builds, and on the same day ten failures were numbered (F-30 … F-34, FBB-13 … FBB-17). All of them came from real programs, and none from a CST result ([design](../../testing/B4_Whole_System_Test_Suite_Design.md) §1, `VERIFIED` in the ledger and the run reports).
- The CST tests the kernel, memory protection, two Toolbox managers and the 68K path, with inputs the project wrote. The failures came from inputs other people wrote: programs, their resources, their arguments.
- The owner asked whether a new, more strenuous standard suite was prudent. Claude (Fable) designed one; Claude (Opus) reviewed it against the evidence.

## Decision
**The Whole-System Suite (WSS) is the project's second standing test suite, beside the CST.** It is built in the order the design sets (§5.1) and runs in three tiers (§5.2). The CST stays as it is: the two-minute gate.

The owner's decisions (design §7), all accepted on 2026-12-19:

| # | Decision |
| --- | --- |
| 1 | A separate suite, named WSS, with test IDs `WS-<family>-<nn>`. The CST is unchanged. |
| 2 | **Promotion gate:** WS-R (resource fuzzing on open) and WS-A (API conformance probes) join the gate as each is built; the full tier T1 (adding the WS-P smoke set on the staged image and one end-user image) once WS-P at depth P0 has run cleanly for a week. |
| 3 | A **known-failure list** keyed to ledger numbers. Only a new failure, or a known one that changes, blocks a promotion. A fix removes its entry in the same batch. |
| 4 | The GUI driver (ADR-0009 group E) is ported to C99 (decided earlier that evening). The families that need no pointer come first. |
| 5 | The emulator patch may gain a **RAM fill-pattern option** for WS-U, defaulting to today's zero fill. No executed-address bitmap. |
| 6 | A crash caused by garbage input gets an F or FBB number only when a real program triggers it or the 7.5.5 references survive the same input; otherwise it goes on an unnumbered hardening list. Anything that stops a server or the Finder is always numbered. |
| 7 | The **corpus manifest** is committed: program names, versions and SHA-256 hashes, never the programs. It starts with the 33 programs already named in the findings plus the image's bundled programs; the owner adds the rest, and each new download source still needs her approval. |
| 8 | The 7.5.5 reference results are committed as **text only**; no screenshots of the references. |
| 9 | **Tier T2 runs every night**, unattended, one machine per night in rotation, yielding to any session that needs the emulator and to the soak. |

**Build order** (design §5.1): 0. desk work (corpus manifest, WS-L link closure, the survey of resource types parsed on open) → 1. WS-R → 2. WS-P at P0 → 3. WS-A → 4. WS-F → 5. WS-D → 6. WS-P at P1/P2 and WS-G → 7. WS-K and WS-B → 8. WS-U.

**Rules for every WSS part:**
- No new Python (ADR-0009). Committed parts are C99, POSIX `sh`, Forth, or in-guest C99 and 68K assembly. In-guest parts follow `HWProbe` and `MTProbe` (an `sh` wrapper that takes the CST runner's place for one session) until `cstd` takes them over.
- Asset-free generators and their unit tests (Rule 17). Programs, reference images and Apple binaries are never committed; the manifest refers to local copies by hash.
- Every run follows Rule 14 (structured `result.json`, screenshots, `0x0451` kept apart from `0x044d`) and Rule 15 (a fresh copy of the image per run).
- A GUI step whose precondition fails is `INVALID`, never PASS or FAIL.

## Consequences
- **The promotion gate changes in steps.** Today it is `make check` plus a full CST on all current builds ([AGENTS.md](../../../AGENTS.md) rule 7). When WS-R, then WS-A, has run once on all current builds, AGENTS.md rule 7 and the owner's standing approval ("CST ×3 PASS → promote, commit, push") gain that family. Each step is recorded in the changelog when it happens.
- **Emulator time grows.** The T1 gate adds about 25–30 minutes per machine (estimate, design §2 and §5.2). One emulator at a time and the 3 GB memory gate still apply.
- **`cstd` (ADR-0009 Phase 4) gains three small additions** (design §5.3): a generic result-file verdict, crash-log read-back in every `result.json`, and resume after a system death.
- **Failures found by WSS** are numbered by the owner as before; the known-failure list keeps them from blocking unrelated promotions.
- **Rule 21** at each milestone close includes the WSS steps of design §5.2 (a case for every failure numbered since the last close, and the coverage figures of §6).

## References
- [WSS design](../../testing/B4_Whole_System_Test_Suite_Design.md) (`WSS-DESIGN-2026-12-19`)
- [CST specification](../../testing/CST_Suite_Specification.md); [isolation and soak design](../../testing/B4_Isolation_and_Soak_Design.md) (a separate suite, unchanged)
- [ADR-0009 remaining-Python plan](../../development/ADR-0009_Remaining_Python_Plan_2026-12-19.md)

---
name: f-series-deep-dive
description: Produce the documentation AGENTS.md rule 6 requires after any Copland F-series failure (F-XX) or FBB failure is dissected or cleared — the F-19-calibre Comprehensive Technical Deep-Dive Report in documentation/failures/, one row in the failure ledger (documentation/failures/LEDGER.md), one CHANGELOG line and the documentation/README.md index link — and verify nothing was missed. Use whenever a failure such as F-23 or F-24 has been root-caused, fixed, cleared, re-classified or closed, when the user asks to "write up", "document" or "close out" a failure, or when a dissection session is ending with new findings, even if the user does not mention AGENTS.md.
---

# F-series deep dive and sync

AGENTS.md makes this mandatory: after every F-series failure is dissected and/or cleared, write a
deep dive of the same type, structure and calibre as F-19
(`documentation/failures/F-19_beige-g3-display.md`; F-22's is a recent good example), add one
ledger row and one CHANGELOG line, and link it from the index (rule 6 as changed by ADR-0011 D3,
2026-12-17). The FBB sub-series follows the same rule. The reason is continuity: these documents
are how the next session (or person) picks up a failure without redoing hours of
reverse-engineering, so every number in them must be traceable to a run, log or binary.

## Before writing

1. **Confirm the trigger.** "Dissected" means the mechanism is established with evidence;
   "cleared" means a fix is verified live. A candidate with an UNKNOWN root cause gets a ledger
   note, not a deep dive — say so rather than writing one prematurely.
2. **Confirm the number.** F-IDs are one global sequence (F-07 was never assigned); FBB-IDs are
   their own sequence. Never
   assign or change an F-number on your own; provisional numbers need the owner's confirmation.
3. **Collect evidence first**, into a scratch notes file, each item with its source:
   - Run directories `build/b2s_stress_env/runs/<id>/` — `result.json` (`verdict`, `events`,
     `faults`), `cst_report.json`, `dingusppc.log`.
   - Screenshots — `screenshots/<date>/<run>_<machine>/…` and `screenshots/index.csv`.
   - Binary evidence — fragment path + SHA-256, code-section offset, Ghidra address,
     disassembly (see the `pef-analysis` skill).
   - Changes — `git diff` / commit IDs for code, exact offsets and bytes for patches.
   - Ruled-out hypotheses and the run that ruled each out.

## Writing the deep dive

Use `references/template.md`. Header block fields are required: `Document ID`, `Date`,
`Target Platform`, `Operating System`, `Status`. Required sections, in order: Executive Summary;
Diagnostic Investigation & Reverse Engineering Findings (offsets, disassembly/register evidence,
protocol traces, empirical disproofs); Code, Shim, or Patch Changes (paths, line ranges/offsets,
rationale); Verification Matrix (run IDs, RAM/image configuration, exact log signatures,
screenshot evidence, pass/fail); Synchronized Documentation & Next Failure Isolation.

Evidence discipline — this is the point of the document:
- Tag claims `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN` or `DISPROVEN`.
- Never fabricate a run ID, offset, hash, timing or screenshot name. If a value isn't in hand,
  go get it or write UNKNOWN.
- Keep 0x0451 PrintfMsg/DebugStr separate from 0x044d task exceptions (Rule 14); 0x044c is
  TaskCreated, not a fault.
- Quote Apple code minimally (short disassembly excerpts and names); never paste whole decompiled
  functions — Apple binaries and their derivatives are not committed.

## The other documents (three, plus the index)

Match each document's existing style — read the latest entry first and mirror it.

| Document | What to add |
|---|---|
| `documentation/failures/LEDGER.md` | One row: `\| <ID> \| <failure> \| <machine> \| <stage> \| <status> \| [deep dive](<ID>_<slug>.md) \|`. Update the row when the status changes. |
| `CHANGELOG.md` (repository root) | One line at the top of the current month, linking the deep dive. |
| `documentation/README.md` | A row in the "Failures" table: `\| [<ID>](failures/<ID>_<slug>.md) \| <machine> \| <subject> \| <status> \|`. |

Only when the stage or the overall state changes (a promotion, a stage closing), also update
`progress/current-status.md` (one page, rewritten, never appended) and add a Stage to
`history/chronology.md` (one row per stage, linking where the detail is).

Then run the checker and fix every miss:
```bash
python3 .claude/skills/f-series-deep-dive/scripts/check_sync.py F-<NN>
```
It verifies the deep dive's header fields, section headings and evidence classes, the README link,
the ledger row and the CHANGELOG line. It takes F-<NN> or FBB-<NN>.

Also update the project memory note for the failure if one exists. Do not commit or push — the
owner approves every commit; list the changed files for them instead.

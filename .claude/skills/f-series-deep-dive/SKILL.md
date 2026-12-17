---
name: f-series-deep-dive
description: Produce the documentation AGENTS.md requires after any Copland F-series failure (F-XX) is dissected or cleared — the F-19-calibre Comprehensive Technical Deep-Dive Report in documentation/research/findings/ plus synchronized updates to the stress failure ledger, chronological history (new Stage), current-status, development-log and documentation/README.md index — and verify nothing was missed. Use whenever a failure such as F-23 or F-24 has been root-caused, fixed, cleared, re-classified or closed, when the user asks to "write up", "document" or "close out" a failure, or when a dissection session is ending with new findings, even if the user does not mention AGENTS.md.
---

# F-series deep dive and sync

AGENTS.md makes this mandatory: after every F-series failure is dissected and/or cleared, write a
deep dive of the same type, structure and calibre as F-19
(`documentation/research/findings/Copland_Beige_G3_Failure_F19_Deep_Dive.md`; F-22's is the most
recent good example) and update five other documents. The reason is continuity: these documents
are how the next session (or person) picks up a failure without redoing hours of
reverse-engineering, so every number in them must be traceable to a run, log or binary.

## Before writing

1. **Confirm the trigger.** "Dissected" means the mechanism is established with evidence;
   "cleared" means a fix is verified live. A candidate with an UNKNOWN root cause gets a ledger
   note, not a deep dive — say so rather than writing one prematurely.
2. **Confirm the number.** F-IDs are one global sequence (F-07 is deliberately unused). Never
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

## Synchronized updates (all five, plus CHANGELOG)

Match each document's existing style — read the latest entry first and mirror it.

| Document (under `documentation/`) | What to add |
|---|---|
| `testing/B2S_Standardized_Stress_Failure_Ledger.md` | Update/add the `#### Failure F-<NN> — …` entry: Status, Debug Codes & Signals, Dissection & Disproven Hypotheses, Fix & Verification, link to the deep dive. Update the summary table row if the test's verdict changed. |
| `research/Copland_Project_Chronological_History.md` | Append `## Stage <next>: <title> (<date>)` with VERIFIED-tagged bullets and a **Next:** line. |
| `progress/current-status.md` | One page, rewritten not appended (ADR-0011): update the lines the failure changes (Failures line, Open work table, golden images if promoted). |
| `progress/development-log.md` | New top bullet `- **<date> (<title>):** …` with links. |
| `README.md` | Add a row to the "Failures" table: `| [F-<NN>](research/findings/<file>.md) \| <machine> \| <subject> \| <status> \|` (index layout: ADR-0011). |
| `CHANGELOG.md` (repo root, if the change touched code/tools) | Entry under Unreleased. |

Then run the checker and fix every miss:
```bash
python3 .claude/skills/f-series-deep-dive/scripts/check_sync.py F-<NN>
```
It verifies the deep dive's header fields, section headings and evidence classes, the README link,
and that the F-ID appears in the four synced documents.

Also update the project memory note for the failure if one exists. Do not commit or push — the
owner approves every commit; list the changed files for them instead.

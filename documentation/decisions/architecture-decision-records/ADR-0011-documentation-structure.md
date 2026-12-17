# ADR-0011: Documentation Structure — One Home per Fact

## Status
**Accepted (2026-12-17).** The owner answered all seven decisions (D1–D7) on 2026-12-17. This ADR records them and the work plan. Phase P1 (quick fixes, no file moves) is done in the same change. P2–P7 follow, one commit each.

## Context
A survey of all 98 tracked documentation files (1.6 MB) on 2026-12-17 found these problems (`VERIFIED` by script and by reading the files):

- **The same story is told five times.**
  - The overlapping records: `CHANGELOG.md` (77 KB), `progress/development-log.md` (104 KB), `research/Copland_Project_Chronological_History.md` (125 KB, 45 stages), `testing/B2S_Standardized_Stress_Failure_Ledger.md` (283 KB) and `progress/current-status.md` (36 KB).
  - The scale: FBB-12 is described in 14 documents, F-28 in 12 and ADR-0009 in 18.
  - The cause: [AGENTS.md](../../../AGENTS.md) rule 6 requires five documents to be updated for every failure.
- **The largest files are hard to read.**
  - The development log has one heading and paragraphs up to 4,484 characters on a single line.
  - The ledger has a single line of 22,561 characters.
  - `current-status.md` has become a log of "latest verified state" bullets.
- **Some content is stale.**
  - Status lines still say "not pushed" for commits that are on Copland-Revamped.
  - The architecture overview and hardware model describe the project as of 2026-11-22.
  - One-off phase reports from 2026-11-22/24 are listed as if current.
- **Documents are hard to find.**
  - The index was nine bullets, one of them a single line with 31 links.
  - The failure ledger was not in the index.
  - 14 documents had no inbound link.
- **Deep-dive file names are inconsistent** (`Beige_G3`, `B3`, `PCI`, `PM7100`). Rule 6's pattern (`Copland_Beige_G3_Failure_F<XX>…`) has not been followed since F-23.
- **Rules live in three places.** `copland-os/AGENTS.md`, a workspace copy of its rules 6–7, and a stale 2026-11-29 rules summary outside the repository.

## Decision
**Every fact has one home; every other document links to it instead of re-telling it.**

| # | Owner decision (2026-12-17) |
| --- | --- |
| D1 | Adopt the target layout below and record it in this ADR. |
| D2 | Keep the development log, split by month (`2026-11`, `2026-12`), with dated headings and reflowed paragraphs. |
| D3 | Rule 6 changes from five documents to three. Each failure gets **its deep dive, one ledger row and one CHANGELOG line**, plus the index link. The chronology and the status page change only when the stage or the overall state changes. |
| D4 | Deep dives are renamed `failures/F-XX_<slug>.md` and `failures/FBB-XX_<slug>.md`. Every old path keeps a one-line redirect stub, so outside links (Discord posts, bookmarks) keep working. Rule 6's naming pattern is updated to match. |
| D5 | Delegated-decision logs stay public. They move to `archive/agent-records/`, and future logs are committed there. Done 2026-12-17 for all four records, including the 12-16 log and the 12-06 afternoon report (owner, 2026-12-17); the old paths redirect. |
| D6 | Agent records outside the repository (coordination file, handoffs, worklogs) are archived by month. This is local only; nothing changes in this repository. |
| D7 | [AGENTS.md](../../../AGENTS.md) is the only rules file. Copies elsewhere become pointers. |

Target layout:

```
documentation/
  README.md          the index: one table per section, one line per document, with its status
  status/            STATUS.md (current truth only, rewritten, never appended), roadmap.md, blockers.md (open items only)
  history/           chronology.md (one short entry per stage), development-log/2026-11.md, 2026-12.md
  failures/          LEDGER.md (index table: ID, title, machine, status, date, link) + one deep dive per failure
  research/ testing/ development/ platforms/ architecture/ decisions/   (as now, refreshed)
  archive/           historical documents, unchanged except for a "not maintained" banner
```

Nothing is deleted. Text that has no other home moves to `archive/` **verbatim**.

## Work plan

| Phase | Work |
| --- | --- |
| **P1** (done 2026-12-17, with this ADR) | New index listing every document with its status. Orphan documents linked. Stale "not pushed" claims corrected. Historical and outdated documents get a banner. No file moves. |
| **P2** (done 2026-12-17) | Rewrite the status page as one current page; fold `completed.md` into the roadmap; reduce blockers to open items. |
| **P3** (done 2026-12-17) | Split the ledger into an index table plus the deep dives; move unmatched dossier text verbatim to `archive/`; rename the deep dives (D4); change rule 6 (D3) and the `f-series-deep-dive` skill and its sync checker together. |
| **P4** (done 2026-12-17) | Split the development log by month (D2); shorten the chronology and CHANGELOG entries to links. |
| **P5** (done 2026-12-17) | Refresh the architecture overview and hardware model; merge the three platform stubs; update ADR-0001 after the alternative-emulator study. |
| **P6** (done 2026-12-17) | Update `.github/workflows/discord-docs.yml` (it triggers on 10 document paths), script references and skills for every moved path. Extend `make docs` to the new layout. |
| **P7** (done 2026-12-17) | Local only: D6 and D7 outside the repository. One repository change, by owner decision on 2026-12-17: the rules that lived only in the retired workspace `COPLAND_PROJECT_RULES.md` (Rules 14–17 and 21, SYS-01–03, and parts of rules 2 and 3) were carried into [AGENTS.md](../../../AGENTS.md) with their text unchanged (§4–§5). |

## Consequences
- **Guards on every phase:**
  - a word-level comparison before and after shows that no text was lost, only moved;
  - `make check` (which includes the Markdown link check) and `make debug` pass;
  - one commit per phase, so each can be reverted on its own.
- **Moving a file the Discord workflow watches silently stops its posts.** P6 is therefore done together with each move, not afterwards.
- **Until P3 lands, rule 6 stays as written.** Failures documented before then still update all five documents.
- **History is never rewritten.** Dated records (development log, chronology, decision logs) keep what was true when they were written.

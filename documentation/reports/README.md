# Nightly Technical Reports

A technical report on each day's development, as a PDF: what changed, how it was checked, the state of the code and the
project, estimates for the remaining work, and the risks. Written for a technical reader; nothing is simplified.

- **File name:** `Copland_Technical_Review_<YYYY-MM-DD>.pdf`. The date is the last day the report covers.
- **When:** every night, if development took place since the previous report. A missing date means there was none, or that
  the next report covers it; each report states its evidence window on the first page.
- **How far to trust a statement:** every claim carries one of five words: `VERIFIED`, `STRONGLY SUPPORTED`,
  `HYPOTHESIS`, `UNKNOWN` or `DISPROVEN` ([AGENTS.md](../../AGENTS.md), rule 2). Effort estimates are judgement unless a
  measured basis is given.
- **A report is a record of its date.** It is not corrected later. For what is true now, read the
  [current status](../progress/current-status.md).
- **Typeface:** Apple's Chicago, the typeface of the Macintosh menu bar. Each PDF carries the characters it uses
  ([ADR-0013](../decisions/architecture-decision-records/ADR-0013-author-chosen-materials.md)).
- **Who writes them:** an AI model (Claude), from the repository, the test logs and the project's records.

The rule behind them is [AGENTS.md](../../AGENTS.md), rule 13. New reports are also posted to the project's Discord
channel for PDF documents.

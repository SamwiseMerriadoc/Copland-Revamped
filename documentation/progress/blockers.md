# Outstanding Blockers

> **Open items only** ([ADR-0011](../decisions/architecture-decision-records/ADR-0011-documentation-structure.md)). A closed item leaves this page and its story stays in the [chronological history](../history/chronology.md). **Numbering:** item numbers are kept from the earlier list, which other documents cite (for example "`blockers.md` item 2"). Items 1–7 are closed, and their full text is archived verbatim in [archive/progress/blockers_to_2026-12-17.md](../archive/progress/blockers_to_2026-12-17.md).

**As of 2026-12-19.**

8. **[Beta B4 exit gate, owner decision 2026-12-02] Python removal ([ADR-0009](../decisions/architecture-decision-records/ADR-0009-python-deprecation-and-native-tooling.md)):**
   - **The gate:** B4 cannot close until every Python file in `copland-os/` is either ported (C99 host tools on `libcoplandhost`, in-guest tests or POSIX `sh`) or pruned, following the [Python Code Register](../development/Python_Code_Register.md). Each port must pass its equivalence gate before its Python reference is removed.
   - **Exempt for now** (owner, 2026-12-02): Ghidra scripts and the Claude skill scripts in `.claude/skills/`.
   - **Done** (`VERIFIED`, register §4):
     - Phase 1, prune (2026-12-11);
     - Phase 2, the C99 toolchain `elf2pef`, `mkcfmapp` and `pefdump` (2026-12-11);
     - Phase 3, the images: `goldenpatch` and `hfsinject` (complete 2026-12-16).
   - **Remaining:**
     - Phase 4: the CST harness in C99 (`cstd`), with identical CST verdicts on `pm7500` and `pmg3dt`. Started 2026-12-19, not yet committed: the run verdict and the screenshot archive in `libcoplandhost`, each checked against its Python reference;
     - Phase 5: the driver checks in Forth and in-guest C.
   - **Size, measured 2026-12-17 and again 2026-12-19:** 52 tracked Python files remain outside the exempt scripts, 17,279 lines in all; [sorted into six groups with an order of work](../development/ADR-0009_Remaining_Python_Plan_2026-12-19.md) (2026-12-19). At the decision there were 67 files and 13,942 lines. Why the line count grew has not been checked (`UNKNOWN`).

**Closed on 2026-12-17:** item 4 (CI parity). GitHub Actions now runs on every push to Copland-Revamped, and all four workflows passed for commit `b7723da`: Linux (Ubuntu and Fedora), Windows Server 2022 MSVC, lint plus documentation, and the Discord post (`VERIFIED`, `gh run list`). The Windows MSVC job, never run before, now passes.

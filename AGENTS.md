# AGENTS.md — AI Contributor Guidelines

Read this file before modifying any code or documentation in `copland-os/`.

## 1. Project Objective & Current State
- **Goal:** Get Apple Mac OS Copland D11E4 operational through reverse engineering, C99 PowerPC 601 PEF reconstruction, and reproducible DingusPPC emulation.
- **Current Stage:** Beta Milestone B4 ("Appalachia") — **OPEN (2026-12-08)**; evidence-gathering first, and its exit gate is ADR-0009 completed in full (owner, 2026-12-02). Beta B3 ("Piedmont") closed 2026-12-08 by decision (`documentation/decisions/architecture-decision-records/ADR-0010-b3-closure-and-b4-carry-forward.md`); Beta B2 ("Outer Banks") closed 2026-11-22; Beta B2-S closed 2026-11-30 by decision (`documentation/decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md`). Open blockers: `documentation/progress/blockers.md`; the B4 carry-forward list: ADR-0010; the closed B3 gates: `documentation/archive/progress/blockers_to_2026-12-17.md`.

## 2. Repository Map
- `include/copland/` & `source/copland/`: Freestanding C99 PowerPC 601 modules (`kernel/`, `system/`, `drivers/`).
- `config/pef/`: JSON manifests for `tools/binary-analysis/elf2pef.py`.
- `tools/`: `elf2pef.py v3.6` (CFM entry thunks ADR-0007; stack-argument forwarding incl. import stack words; data imports; full-range TOC addressing; internal TVects for function pointers in data; since 2026-12-11 the equivalence reference for the C99 port `tools/host/elf2pef`, which `make pef` uses: ADR-0009 Phase 2, `make toolchain-eq`), `pef_dump.py`, `make_cfm_app.py`, `hfs_install_app.sh` (POSIX sh, replaced `hfs_install_app.py` in ADR-0009 Phase 1), `hfs_inject_pef.py`, Finder binary patchers, and `dingusppc_copland.patch`.
- `tests/`: Host CTest unit tests (`tests/unit/`), DingusPPC integration harnesses (`tests/integration/`), regression suites (`tests/regression/`), the B2-S stress environment (`tests/b2s_stress_env/`), and the **B3 Copland Stress Suite** (`tests/b3_stress_suite/`: in-guest C99/PPC/68K + Open Firmware Forth; spec `documentation/testing/CST_Suite_Specification.md`).
- Python is being phased out (accepted [ADR-0009](documentation/decisions/architecture-decision-records/ADR-0009-python-deprecation-and-native-tooling.md); register: `documentation/development/Python_Code_Register.md`). Completing ADR-0009 is a **Beta B4 exit gate** (owner, 2026-12-02); add no new Python except references being ported. Ghidra and Claude skill scripts (`.claude/skills/`) are exempt for now.
- `assets/`: Local-only proprietary ROMs/disk images (`.gitignore`d — never commit).

## 3. Mandatory Build & Verification Commands
```bash
make check      # Reference host (Fedora with the PowerPC cross-compiler and assets/): must pass
                # before finishing any C/Python/Markdown change
make check-min  # Any other host: build + unit tests + lint + docs; cst-guest and toolchain-eq
                # print a loud SKIP. A change checked only this way still needs a full
                # `make check` on the reference host before it is merged.
make debug      # Verify Debug configuration
```

## 4. Strict Rules for AI Agents
1. Read `AGENTS.md` and `documentation/decisions/architecture-decision-records/README.md` before changing architecture.
2. Never fabricate test results, memory/disk/PEF offsets, register values, hardware behavior, or Copland OS claims; classify findings as `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, or `DISPROVEN`.
   - `VERIFIED` — Directly observed in tool output, live emulator execution, or read files after final edits.
   - `STRONGLY SUPPORTED` — Corroborated by disassembly/logs, pending final isolated confirmation.
   - `HYPOTHESIS` — Proposed explanation not yet empirically confirmed.
   - `UNKNOWN` — Not yet determined.
   - `DISPROVEN` — Empirically falsified by test or disassembly evidence.
3. Never commit copyrighted Apple ROMs or Copland disk images. Public releases may distribute only derived patch recipes, C99 source, and toolchain scripts — never copyrighted Apple binaries.
   - **Exception (owner decision, 2026-12-22): author-chosen materials.** The owner may choose materials that ship with the project although this rule would keep them out. Only the materials listed in [ADR-0013](documentation/decisions/architecture-decision-records/ADR-0013-author-chosen-materials.md) are covered, and only the owner adds one. Apple ROMs stay excluded.
   - **Exemption (owner decision, 2026-12-22): software without an update since 1999.** Software that its developer or publisher has not updated since December 31, 1999 is exempt from this rule and treated as abandonware. The whole product counts, not the single release. Write down the date of the last update and its source first; if it is not known, this rule applies. Copland counts as a product of its own and is exempt. Apple ROMs are not. Details: [ADR-0014](documentation/decisions/architecture-decision-records/ADR-0014-abandonware-exemption.md).
4. Keep `build/` outputs out of `source/` and `include/`.
5. Update `documentation/progress/current-status.md`, this month's development log (`documentation/history/development-log/YYYY-MM.md`, newest entry first) and `CHANGELOG.md` (one line per change) whenever behavior or status changes.
6. **Mandatory Post-Failure Documentation (F-Series Failures):** After every F-Series Failure (`F-XX`) is dissected and/or cleared, produce documentation of the exact same type, structure, and calibre as was produced after Failure F-19. Three documents, plus the index (owner decision D3, 2026-12-17, [ADR-0011](documentation/decisions/architecture-decision-records/ADR-0011-documentation-structure.md)); the same applies to the FBB sub-series:
   - Create a dedicated comprehensive technical report in `documentation/failures/F-<XX>_<slug>.md` (FBB: `documentation/failures/FBB-<XX>_<slug>.md`), matching the structure and rigor of `documentation/failures/F-19_beige-g3-display.md` ( Document ID/metadata header, Executive Summary, Diagnostic Investigation & Reverse Engineering Findings with exact PEF/disk/memory offsets, architectural/disproven-hypothesis audits, Code/Shim/Patch Changes, Live Verification matrix with task IDs/timestamps/frame evidence, and Next Failure Isolation).
   - Add or update the failure's **row** in `documentation/failures/LEDGER.md`, add **one line** to `CHANGELOG.md`, and link the deep dive from `documentation/README.md` (Failures table). `.claude/skills/f-series-deep-dive/scripts/check_sync.py <ID>` checks all of this.
   - The chronology (`documentation/history/chronology.md`, one row per stage) and the status page (`documentation/progress/current-status.md`) change only when the stage or the overall state changes, for example a promotion or a stage closing.
   - **F-Series scope (owner decision, 2026-11-30):** the F-Series (`F-01` onward) is the failure series of the **Beta stage** (Beta B2-S and Beta B3 "Piedmont" so far) and stays one continuous Beta sequence. It closes when the project moves into the final stages of development; a **new failure series** is started then (its name and numbering are set by the owner at that point). Do not carry Beta F-numbers into the final stages, and do not open the new series early.
7. **"All current builds" (owner decision, 2026-12-07):** when the owner refers to "all current builds" (for example "a full successful test batch across all current builds"), it means **every machine listed in `documentation/testing/CST_Suite_Specification.md` §3.1** — currently `pm7500`, `pmg3dt` and `pm7100` (Power Mac 7100/80). A CST batch on all current builds is one full `tests/b3_stress_suite/run_cst.py --machine <m>` run per machine, one emulator at a time, and passes only if every machine ends `VERDICT PASS`. On `pm7100` CST-01/02 are N/A (no Open Firmware); its image is derived from the current `pm7500` golden by the 7100 builder (`tools/scripts/build_pm7100.sh`, which also needs a Mac OS 7.5.5 disk image) and must be rebuilt after every `pm7500` promotion, before the batch. A machine added to §3.1 joins "all current builds" from then on.
8. **Model roles (owner decision, 2026-12-20).** Which model does which work:
   - **Qwen not active,** Claude carrying most of the work: Sonnet does all coding work, small fixes included. Opus writes code only for large architectural work; it plans, and it reviews Sonnet's changes before they are committed.
   - **Qwen active** (the local model, reached through the `qwen` MCP bridge at the workspace root): Opus is the Lead Developer and hands the majority of the work to Qwen. Opus then acts only as reviewer and QA of Qwen's work.
   - **Fable** is used only when the owner explicitly asks for it.
   - "Coding work" means writing or changing code. Running tests and the emulator, reading binaries, documentation and project records are not coding work.
9. **Nightly README update (owner decision, 2026-12-21).** The repository's `README.md`, the GitHub landing page, is brought up to date every night. A scheduled task does it (`copland-readme-nightly`, 23:15 local time).
   - **What to refresh:** the current status, the verified capabilities, emulator compatibility, and the roadmap's stage statuses and B4 progress.
   - **Where the facts come from:** only files as they stand on `origin/develop` (`documentation/progress/current-status.md`, `documentation/mvp/roadmap.md`, `CHANGELOG.md`, `documentation/failures/LEDGER.md`, the emulator study). So the README never describes work that is not yet published. Nothing is invented; a claim stays only if one of those files supports it.
   - **Before committing:** `make docs` must report 0 broken links, and the privacy grep must be clean.
   - **Commit:** `README.md` alone (`git commit … README.md`, so nothing else that is staged is included), only when it changed.
   - **Push** to `develop` and the feature branch the same night, but only if no other local commits are waiting to be published. If some are, the README commit waits and goes out with them. The nightly update never publishes other work early.
10. **Emulator runs (owner decisions, 2026-12-14, 2026-12-21, 2026-12-23 and 2026-12-31).** The rule covers every emulator run, DingusPPC and QEMU.
   - **Memory first (2026-12-14):** an emulator boots only if memory is available and the boot does not put the host at risk of the Linux kernel closing other programs. Every emulator runs under a memory cap. A run stopped by its cap is "memory cap hit"; it is not a Copland failure.
   - **Up to eight emulators at once (2026-12-31; six from 2026-12-23, three from 2026-12-21 until then),** each started through the slot tool: `tools/scripts/emu_slot.sh -- <command>`. The tool takes one of eight slots shared by every checkout on the machine, checks memory for each new emulator, gives the run its own hidden display (`:51` to `:58`, through `COPLAND_EMU_DISPLAY`) and runs it under the cap (2048 MB unless `--mem-mb` says otherwise). It refuses when no slot is free or memory is short. `emu_slot.sh --status` shows the slots.
   - **Why eight:** a trial of CST and WS-R on all current builds, six at once and then twice eight at once, gave the same results. While other work was compiling, single runs with eight took up to half as long again; never compare run times taken with eight.
   - **Limits of eight:** System 7.5.5 reference runs still run alone. A test that fails with more than three emulators running is repeated with at most three before it counts as a Copland failure.
   - **A script that starts an emulator without the slot tool is exclusive:** it runs only when no other emulator is running. The slot tool counts such an emulator against the eight.
   - **Before the change this was "one emulator at a time".** Dated records that say so describe how those runs were made.
   - A pause on emulation ordered by the owner overrides this rule.
11. **Discord screenshots (owner decision, 2026-12-22).** At most one screenshot per run goes to Discord, and only if it shows software running (an installer or an installed program) or system info with both the amount of RAM and the exact machine.
    - Whoever commits screenshots looks at the picture first, then adds its row to `screenshots/discord_picks.csv`. Runs without a row are not posted.
    - What qualifies and how to check the list: [`screenshots/README.md`](screenshots/README.md#discord-posting).
12. **Documentation typeface (owner decision, 2026-12-22).** Apple's Chicago is the primary typeface for documentation this project produces from now on: PDFs, web pages (status reports, dashboards) and any other document that carries its own typeface.
    - **What it covers:** headings, body text, tables and chart labels. Code, hashes, file names and listings stay in a fixed-width face. Chicago has one weight, so headings use it plain and bold is derived from it.
    - **Markdown** has no typeface of its own, so Markdown files do not change; a PDF or page made from one follows this rule.
    - **Existing documents** are not redone because of this rule; they change when the owner asks or when they are next produced.
    - **The font files are Apple's and are never committed (rule 3).** They are taken from the D11E4 release into the git-ignored `build/study_font/`. A document carries only a subset of the font. If a document that would carry it is to be committed to the repository, ask the owner first. Decided so far: the nightly reports of rule 13 carry it (2026-12-22, [ADR-0013](documentation/decisions/architecture-decision-records/ADR-0013-author-chosen-materials.md)).
13. **Nightly technical report (owner decisions, 2026-12-15 and 2026-12-22).** Every night at about 23:55 local time a technical report on the day's work is written, published in this repository as a PDF, and posted to the project's Discord channel for PDF documents. The scheduled task is `copland-nightly-technical-review`.
    - **When:** only if development took place since the previous report; at most one report per day.
    - **Where:** `documentation/reports/Copland_Technical_Review_<YYYY-MM-DD>.pdf` ([about the reports](documentation/reports/README.md)). Only the PDF is committed.
    - **Content:** rule 2 applies to every claim. Work that is not published yet is marked as such. No personal details, no paths of the owner's computer, and nothing that rule 3 keeps out.
    - **Layout:** the layout of the project's build study, set in Apple's Chicago (rule 12). The owner decided on 2026-12-22 that these public PDFs carry the subset of it.
    - **Commit and push:** as in rule 9, with the PDF alone in the commit. If other local commits wait to be published, the report waits and goes out with them.
    - **Discord:** `.github/workflows/discord-pdf.yml` posts every PDF that a push to `develop` adds or changes under `documentation/`. The commit message's text becomes the summary in the post.

## 5. Numbered Permanent Project Rules
`AGENTS.md` is the only rules file (owner decision D7, 2026-12-17, [ADR-0011](documentation/decisions/architecture-decision-records/ADR-0011-documentation-structure.md)). The rules below were kept until then in a separate workspace file, `COPLAND_PROJECT_RULES.md`, now retired; their text is unchanged, except Rule 14's `0x044c` wording, corrected by the owner on 2026-12-20, and Rule 23, added on 2026-12-23. They keep their numbers because code, tests and skills cite them (for example the patchers' "Rule 15" refusals).
- Rules 1–13 were never written down as a numbered list; their substance is in §4 above.
- Rules 18–19 were one-time fixes from the B2-S adversarial review (no hardcoded `/working_dir` paths, the GPL-3.0 header on `dingusppc_copland.patch`, live stress halt classification).
- Rule 20 ("update the chronology on every milestone/change") is **superseded** by owner decision D3 (2026-12-17): the chronology changes only when the stage changes (rule 6 above).
- Rule 22 is rule 6 above.

**Rule 14 — Executable Pass/Fail Assertions & LLNub Signal Separation.** Stress/boot harnesses must use executable pass/fail assertions, explicitly separate LLNub `PrintfMsg` / `DebugAssert` (`0x0451`) from task exceptions (`0x044d`, TaskHalted), and write structured `result.json` + PNG screenshots for every run. `0x044c` is TaskCreated, a notification and not a fault; it is never counted as a failure (corrected by the owner, 2026-12-20; see `documentation/research/findings/Power_Mac_Debugger_2.1d13_Host_Protocol.md` §6).

**Rule 15 — Non-Destructive Image Policy (`src != dst`).** Never modify golden disk images in place. Patchers and injectors must require distinct `src != dst` paths (refusing in-place writes without explicit `--in-place`). Experimental patches and temporary debugger traps (`0x48000000` / `b .`) must only be applied to scratch copies, and temporary trap bytes must never be left in permanent images.

**Rule 16 — Verified Capabilities Separation & Ground-Truth Reconciliation.** Strictly separate verified live capabilities from unverified/reconstructed claims, and reconcile CFM import tables and binary specifications against ground-truth disk/PEF artifacts.

**Rule 17 — Asset-Free CI Synthetic Fixture Tests.** Maintain asset-free synthetic fixture tests so CI/unit verification (`make check`) passes without requiring proprietary Apple ROMs or Copland disk images.

**Rule 21 — Milestone-Close Adversarial Stress Test Reevaluation.** At the close of every Milestone, reevaluate and update all stress tests to force failures of the OS by any means necessary, find weak points in code, document failures and debug codes, and design/execute new tests whenever deemed necessary.

**Rule 23 — The Menu Names the Stage (owner decision, 2026-12-23).** The milestone menu in Copland's Finder must read the codename of the stage the project is in. In Beta B4 it reads "Appalachia"; in the bug-fixing mini-stage between B4 and GD1 it reads "The Fix-Up Edition" (owner, 2026-12-24), from that stage's first disk image on; in GD1 it reads "Dinocephalia".
- **The names** are the owner's, in the [roadmap](documentation/mvp/roadmap.md): B4 Appalachia, the mini-stage after it The Fix-Up Edition, GD1 Dinocephalia, GD2 Gorgonopsia, GD3 Pelycosauria, GD4 Dimetrodon (Gamma Dev's names were changed by the owner on 2027-01-01; older records say Wilmington, Durham, Charlotte and Asheville), release 2.0 Williams. The Golden Master has no codename; ask the owner before its first image is built.
- **When it changes:** with the first images built after a stage opens, golden and end-user alike, on all current builds. No image of a new stage is promoted or released with the old name. Images of earlier stages keep theirs.
- **Where it is set:** `--finder-menu-title` of `goldenpatch`, which accepts only the current stage's name (`tools/host/goldenpatch/goldenpatch.c`), and the same option in the Power Patcher (`tools/power-patcher/gp_core.c`). The stage name in the play package (`tools/scripts/make_play_package.sh`) changes with them.
- **Check:** a screenshot of the menu on each current build, before promotion.

**Agent behavioural rules:**
- **SYS-01 — Comment & Docstring Preservation.** Preserve all existing comments and docstrings unrelated to code changes unless explicitly instructed otherwise.
- **SYS-02 — Access Control, Sandbox & Anti-Bot Compliance.** Never defeat or bypass access controls, permission checks, credential requirements, network/proxy restrictions, sandbox boundaries, CAPTCHAs, or anti-bot gates. Use only documented, sanctioned paths.
- **SYS-03 — Output & Reporting Accuracy.** Only state file paths, symbol names, implemented behavior, and test/command results directly observed in files read/written or tool output during the session. Filtered, mocked, or partial runs must be reported with their exact scope and any failures.

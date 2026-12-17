# AGENTS.md — AI Contributor Guidelines

Read this file before modifying any code or documentation in `copland-os/`.

## 1. Project Objective & Current State
- **Goal:** Get Apple Mac OS Copland D11E4 operational through reverse engineering, C99 PowerPC 601 PEF reconstruction, and reproducible DingusPPC emulation.
- **Current Stage:** Beta Milestone B4 ("Appalachia") — **OPEN (2026-12-08)**; evidence-gathering first, and its exit gate is ADR-0009 completed in full (owner, 2026-12-02). Beta B3 ("Piedmont") closed 2026-12-08 by decision (`documentation/decisions/architecture-decision-records/ADR-0010-b3-closure-and-b4-carry-forward.md`); Beta B2 ("Outer Banks") closed 2026-11-22; Beta B2-S closed 2026-11-30 by decision (`documentation/decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md`). Open blockers: `documentation/progress/blockers.md`; the B4 carry-forward list: ADR-0010; the closed B3 gates: `documentation/archive/progress/blockers_to_2026-12-17.md`.

## 2. Repository Map
- `include/copland/` & `source/copland/`: Freestanding C99 PowerPC 601 modules (`kernel/`, `system/`, `drivers/`).
- `config/pef/`: JSON manifests for `tools/binary-analysis/elf2pef.py`.
- `tools/`: `elf2pef.py v3.5` (CFM entry thunks ADR-0007; stack-argument forwarding incl. import stack words; data imports; full-range TOC addressing; internal TVects for function pointers in data; since 2026-12-11 the equivalence reference for the C99 port `tools/host/elf2pef`, which `make pef` uses: ADR-0009 Phase 2, `make toolchain-eq`), `pef_dump.py`, `make_cfm_app.py`, `hfs_install_app.sh` (POSIX sh, replaced `hfs_install_app.py` in ADR-0009 Phase 1), `hfs_inject_pef.py`, Finder binary patchers, and `dingusppc_copland.patch`.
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
2. Never fabricate test results, hardware behavior, or Copland OS claims; classify findings as `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, or `DISPROVEN`.
3. Never commit copyrighted Apple ROMs or Copland disk images.
4. Keep `build/` outputs out of `source/` and `include/`.
5. Update `documentation/progress/current-status.md`, this month's development log (`documentation/history/development-log/YYYY-MM.md`, newest entry first) and `CHANGELOG.md` (one line per change) whenever behavior or status changes.
6. **Mandatory Post-Failure Documentation (F-Series Failures):** After every F-Series Failure (`F-XX`) is dissected and/or cleared, produce documentation of the exact same type, structure, and calibre as was produced after Failure F-19. Three documents, plus the index (owner decision D3, 2026-12-17, [ADR-0011](documentation/decisions/architecture-decision-records/ADR-0011-documentation-structure.md)); the same applies to the FBB sub-series:
   - Create a dedicated comprehensive technical report in `documentation/failures/F-<XX>_<slug>.md` (FBB: `documentation/failures/FBB-<XX>_<slug>.md`), matching the structure and rigor of `documentation/failures/F-19_beige-g3-display.md` ( Document ID/metadata header, Executive Summary, Diagnostic Investigation & Reverse Engineering Findings with exact PEF/disk/memory offsets, architectural/disproven-hypothesis audits, Code/Shim/Patch Changes, Live Verification matrix with task IDs/timestamps/frame evidence, and Next Failure Isolation).
   - Add or update the failure's **row** in `documentation/failures/LEDGER.md`, add **one line** to `CHANGELOG.md`, and link the deep dive from `documentation/README.md` (Failures table). `.claude/skills/f-series-deep-dive/scripts/check_sync.py <ID>` checks all of this.
   - The chronology (`documentation/history/chronology.md`, one row per stage) and the status page (`documentation/progress/current-status.md`) change only when the stage or the overall state changes, for example a promotion or a stage closing.
   - **F-Series scope (owner decision, 2026-11-30):** the F-Series (`F-01` onward) is the failure series of the **Beta stage** (Beta B2-S and Beta B3 "Piedmont" so far) and stays one continuous Beta sequence. It closes when the project moves into the final stages of development; a **new failure series** is started then (its name and numbering are set by the owner at that point). Do not carry Beta F-numbers into the final stages, and do not open the new series early.
7. **"All current builds" (owner decision, 2026-12-07):** when the owner refers to "all current builds" (for example "a full successful test batch across all current builds"), it means **every machine listed in `documentation/testing/CST_Suite_Specification.md` §3.1** — currently `pm7500`, `pmg3dt` and `pm7100` (Power Mac 7100/80). A CST batch on all current builds is one full `tests/b3_stress_suite/run_cst.py --machine <m>` run per machine, one emulator at a time, and passes only if every machine ends `VERDICT PASS`. On `pm7100` CST-01/02 are N/A (no Open Firmware); its image is derived from the current `pm7500` golden by the local 7100 builder (`build/pm7100_tools/build_pm7100.sh`) and must be rebuilt after every `pm7500` promotion, before the batch. A machine added to §3.1 joins "all current builds" from then on.

# Documentation Index

Every document in the repository, one line each, with its status. The layout is changing in phases under
[ADR-0011](decisions/architecture-decision-records/ADR-0011-documentation-structure.md) (one home per fact).

**Status words:**
- **Current:** kept up to date.
- **Record:** a dated account of work done, kept as written.
- **Approved:** a plan or decision the owner approved.
- **Reference:** stable background material.
- **Outdated:** describes an earlier state; a refresh is planned (ADR-0011 phase in brackets).
- **Historical:** superseded; kept unchanged for the record.

## Start here

| Document | What it is | Status |
| --- | --- | --- |
| [Project README](../README.md) | What the project is and what works today | Current |
| [Current Status](progress/current-status.md) | One page: stage, golden images, what works, open work | Current (rewritten, never appended) |
| [MVP & Milestone Roadmap](mvp/roadmap.md) | Milestones M0 to B4 and their exit criteria | Current |
| [Outstanding Blockers](progress/blockers.md) | Open blockers only (today: the B4 exit gate) | Current |
| [Plain-Language Project Overview](research/Copland_Project_Overview_Layman_Guide.md) | The project explained without jargon | Written 2026-11-29 (up to Beta B2-S) |
| [Windows setup guide (beginners)](platforms/Beta_B3_Windows_Setup_Guide.md) | Running the emulated Macs on a Windows PC, step by step | Current |

## History and progress

| Document | What it is | Status |
| --- | --- | --- |
| [CHANGELOG](../CHANGELOG.md) | One entry per change | Current |
| [Development Log](progress/development-log.md) | Detailed day-by-day log | Current (split by month: P4) |
| [Chronological History](research/Copland_Project_Chronological_History.md) | The project stage by stage, with the code-change ledger | Current (shorten to links: P4) |
| [Completed Work (archived)](archive/progress/completed.md) | Milestones completed up to 2026-11-30; now in the roadmap | Historical |
| [Delegated decisions 2026-12-05](progress/delegated-decisions-2026-12-05.md) | Decisions made while the owner was away | Record (moves to `archive/agent-records/`: D5) |
| [Delegated decisions 2026-12-05/06](progress/delegated-decisions-2026-12-06.md) | Decisions made overnight | Record (moves to `archive/agent-records/`: D5) |

## Failures (F-series and FBB sub-series)

The [Failure Ledger](testing/B2S_Standardized_Stress_Failure_Ledger.md) lists every failure, F-01 onward, with its dossier (Current; becomes an index table in P3). Deep dives:

| Failure | Machine | Subject | Status |
| --- | --- | --- | --- |
| [F-19](research/findings/Copland_Beige_G3_Failure_F19_Deep_Dive.md) ([PDF](research/findings/Copland_Beige_G3_Failure_F19_Deep_Dive.pdf)) | `pmg3dt` | Beige G3 display and `BanditDriver` (the reference calibre for all deep dives) | Cleared |
| [F-22](research/findings/Copland_Beige_G3_Failure_F22_Deep_Dive.md) | `pmg3dt` | Live Finder desktop at 64–256 MB | Cleared |
| [F-23](research/findings/Copland_B3_Failure_F23_Deep_Dive.md) | `pm7500`, `pmg3dt` | `WindowNudging.c` assert cascade | Cleared |
| [F-24](research/findings/Copland_B3_Failure_F24_Deep_Dive.md) | `pm7500`, `pmg3dt` | Unhandled 68K bus error in the Blue Box | Cleared |
| [F-25](research/findings/Copland_Beige_G3_Failure_F25_Deep_Dive.md) | `pmg3dt` | DBAT3 trampoline missing from the golden builder (256 MB) | Cleared |
| [F-26](research/findings/Copland_PM7100_Failure_F26_Deep_Dive.md) | `pm7100` | `InputDevicesServer` registry-name race | Cleared |
| [F-27](research/findings/Copland_PM7100_Failure_F27_Deep_Dive.md) | `pm7100` | Get Info on a disk (refNum 0) | Cleared |
| [F-28](research/findings/Copland_PCI_Failure_F28_Deep_Dive.md) | PCI Power Macs | Boot above ~340 MB | Cleared |
| [F-29](research/findings/Copland_PCI_Failure_F29_Deep_Dive.md) | PCI Power Macs | High-RAM failure | Cleared |
| [FBB-1](research/findings/Copland_B3_Failure_FBB1_Deep_Dive.md) | 68K runtime | `_Pack7` selectors (TattleTech) | Cleared, promoted 2026-12-06 |
| [FBB-2](research/findings/Copland_B3_Failure_FBB2_Deep_Dive.md) | 68K runtime | `MACEVersion` | Cleared, promoted 2026-12-06 |
| [FBB-3](research/findings/Copland_B3_Failure_FBB3_Deep_Dive.md) | 68K runtime | FixMath `Extended` traps (MacDraw Pro) | Cleared, promoted 2026-12-06 |
| [FBB-4](research/findings/Copland_B3_Failure_FBB4_Deep_Dive.md) | 68K runtime | `_LayerDispatch` selectors 3/6 (HyperCard) | Cleared, promoted 2026-12-06 |
| [FBB-5](research/findings/Copland_B3_Failure_FBB5_Deep_Dive.md) | `pm7500` | HyperCard has no menus (nil `menuProc`) | Cleared, promoted 2026-12-06 |
| [FBB-6](research/findings/Copland_B3_Failure_FBB6_Deep_Dive.md) | `pm7500` | TattleTech crash on quit | Cleared, promoted 2026-12-06 |
| [FBB-7](research/findings/Copland_B3_Failure_FBB7_Deep_Dive.md) | 68K runtime | ResEdit font | Cleared, promoted 2026-12-07 |
| [FBB-8](research/findings/Copland_B3_Failure_FBB8_Deep_Dive.md) | 68K runtime | Lemmings (interrupt-mask wrappers) | Cleared, promoted 2026-12-07 |
| [FBB-9](research/findings/Copland_B3_Failure_FBB9_Deep_Dive.md) | 68K runtime | TattleTech quit (cause strongly supported) | Cleared 2026-12-09 |
| [FBB-10](research/findings/Copland_B3_Failure_FBB10_Deep_Dive.md) | `pm7500` | Disinfectant scan (`Resources` shadow map) | Cleared, promoted 2026-12-08 |
| [FBB-11](research/findings/Copland_B3_Failure_FBB11_Deep_Dive.md) | 68K runtime | MacDraw Cancel (released stack) | Cleared, promoted 2026-12-08 |
| [FBB-12](research/findings/Copland_B3_Failure_FBB12_Deep_Dive.md) | 68K runtime | Exception-exit cleanup ran once per boot (a B4 failure) | Fixed, promoted 2026-12-16 |

## Testing

| Document | What it is | Status |
| --- | --- | --- |
| [Test Strategy](testing/test-strategy.md) | How the project is tested | Current |
| [Copland Stress Suite (CST) Specification](testing/CST_Suite_Specification.md) | The 15-test suite and "all current builds" (§3.1) | Current |
| [B3 Native 7.5.5 Comparison Plan](testing/B3_Native_7.5.5_Comparison_Plan.md) | 68K compatibility against real System 7.5.5 (A-01…A-10) | Approved 2026-12-01 |
| [BlueSCSI PM 7100/80 Image Build & CST](testing/BlueSCSI_PM7100_Image_Build_and_CST_2026-12-07.md) | Boot image for a real 7100 and its full CST | Record 2026-12-07 |
| [Finder Menu-Bar Sweep & No-Host Freeze](testing/Menu_Bar_Sweep_2026-12-15.md) | Every Finder menu item, and the freeze with no debugger host | Record 2026-12-15 |
| [Gossamer B2-S 256 MB Verification Summary](testing/Gossamer_B2S_256MB_Verification_Summary.md) | Beige G3 verification at the B2-S close | Historical |
| [F-23 candidate evidence](testing/evidence/F23_candidate_2026-11-30.json), [F-24 candidate evidence](testing/evidence/F24_candidate_2026-11-30.json) | Raw evidence behind F-23 and F-24 | Record |

## Development and platforms

| Document | What it is | Status |
| --- | --- | --- |
| [Build Instructions](development/build-instructions.md) | `make check`, `make check-min`, `make debug` and the toolchains | Current |
| [Python Code Register](development/Python_Code_Register.md) | Every Python file and its C99/POSIX replacement (ADR-0009) | Current |
| [B4 68K Toolchain Research Brief](development/B4_68K_Toolchain_Research_Brief.md) | Dedicated 68K assembler and C toolchain | Approved 2026-12-07 (with corrections) |
| [Fedora](platforms/fedora.md), [Debian](platforms/debian.md), [Windows 11](platforms/windows-11.md) | Short host-platform notes | Short notes (merge into one page: P5) |

## Research and findings

| Document | What it is | Status |
| --- | --- | --- |
| [Study C: Debugger-Free Options](research/findings/Study_C_Debugger_Free_Options_2026-12-15.md) | Running Copland with no debugger host: three options compared | Record 2026-12-15 |
| [D11E4 Multitasking Workup](research/findings/Copland_D11E4_Multitasking_Workup.md) | The scheduler, the cooperative layer and preemption feasibility | Record 2026-12-07 |
| [USB-MSC Block Storage Publication](research/findings/USB_MSC_Block_Storage_Publication.md) | USB storage published to Block Storage on `pmg3dt` | Record 2026-12-08 |
| [BlockStorageServer D11E4 Rebuild](research/findings/BlockStorageServer_D11E4_Rebuild.md) | Full rebuild for B3 gate G3 | Record 2026-12-06 |
| [D11E4 Image Lineage & End-User Patcher Feasibility](research/findings/Copland_D11E4_Image_Lineage_and_EndUser_Patcher_Feasibility.md) | Every step from the original release to the B3 images | Record 2026-12-01 |
| [F-24 Re-Scope: Native 7.5.5 Exception Semantics](research/findings/F24_Rescope_Native_7.5.5_Exception_Semantics.md) | Re-scope of F-24 and the CST-15 revision | Approved 2026-12-01 |
| [B3 68K Side-by-Side Reference Rationale](research/B3_68K_Side_By_Side_Reference_Rationale.md) | Why the Blue Box is tested against a real 68K machine | Record 2026-12-01 |
| [Power Mac Debugger 2.1d13 Host Protocol](research/findings/Power_Mac_Debugger_2.1d13_Host_Protocol.md) | The host side of the D11E4 nub protocol | Reference |
| [Reference Library Review](research/Reference_Library_Review_2026-11-30.md) | The owner's reference syntheses | Reference |

## Architecture and decisions

| Document | What it is | Status |
| --- | --- | --- |
| [Architecture Decision Records](decisions/architecture-decision-records/README.md) | Index of ADR-0001 to ADR-0011 | Current |
| [Architecture Overview](architecture/overview.md) | System components and boot path | Outdated (2026-11-22; refresh: P5) |
| [Target Hardware Model & Boot Sequence](architecture/hardware-model.md) | Machines, chipsets and ROMs | Outdated (2026-11-22; refresh: P5) |

ADRs: [0001 Emulator selection](decisions/architecture-decision-records/ADR-0001-emulator-selection.md) ·
[0002 Cross-compilation & CFM ABI](decisions/architecture-decision-records/ADR-0002-cross-compilation-cfm-abi.md) ·
[0003 Build system](decisions/architecture-decision-records/ADR-0003-build-system.md) ·
[0004 Host portability](decisions/architecture-decision-records/ADR-0004-host-portability.md) ·
[0005 Asset isolation](decisions/architecture-decision-records/ADR-0005-asset-isolation.md) ·
[0006 CFM import-table ground truth](decisions/architecture-decision-records/ADR-0006-cfm-import-table-ground-truth.md) ·
[0007 CFM entry thunks](decisions/architecture-decision-records/ADR-0007-cfm-entry-thunks.md) ·
[0008 B2-S closure](decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md) ·
[0009 Python deprecation](decisions/architecture-decision-records/ADR-0009-python-deprecation-and-native-tooling.md) ·
[0010 B3 closure](decisions/architecture-decision-records/ADR-0010-b3-closure-and-b4-carry-forward.md) ·
[0011 Documentation structure](decisions/architecture-decision-records/ADR-0011-documentation-structure.md)

## Historical (not maintained)

| Document | What it is |
| --- | --- |
| [Alpha Master Document (FINAL)](research/findings/Copland_Alpha_Master_Document_FINAL.md) | The Alpha-stage specification (closed 2026-11-22) |
| [Beta Master Document v2.5 "Outer Banks" (WIP)](research/findings/Copland_Beta_Master_Document_v2.5_Outer_Banks_WIP.md) | The Beta B2 working specification |
| [Restructuring Plan (Phase 2)](architecture/restructuring-plan.md) | The 2026-11-24 repository restructuring plan |
| [Restructuring Report (Phase 7)](progress/restructuring-report.md) | Its final report |
| [Repository Audit (Phase 1)](research/repository-audit.md) | The 2026-11-22 audit that started the restructuring |
| [Status log 2026-11-22 to 2026-12-17](archive/progress/current-status_log_2026-11-22_to_2026-12-17.md) | The status page as it was before the P2 rewrite (verbatim) |
| [Blockers to 2026-12-17](archive/progress/blockers_to_2026-12-17.md) | The full blockers list, including the closed B3 gates (items 1–7) |

## Elsewhere in the repository

| Document | What it is |
| --- | --- |
| [AGENTS.md](../AGENTS.md) | Rules for contributors and AI agents (the only rules file: ADR-0011 D7) |
| [CONTRIBUTING](../CONTRIBUTING.md), [Code of Conduct](../CODE_OF_CONDUCT.md), [Security & Provenance](../SECURITY.md), [Licence](../LICENSE) | Project policies |
| [Third-party dependencies](../third_party/README.md) | What the project uses from others |
| [Screenshots](../screenshots/README.md) | The screenshot archive and its `index.csv` |
| [B2-S stress environment](../tests/b2s_stress_env/README.md), [B3 Copland Stress Suite](../tests/b3_stress_suite/README.md), [Multitasking probe](../tests/mt_probe/README.md) | Test harnesses |
| [System 7.5.5 reference machines](../tools/s755-reference/README.md), [QEMU m68k build](../tools/qemu-m68k/README.md) | The 68K and PowerPC 7.5.5 reference machines |
| [Canonical PEF build inputs](../config/pef/canonical/README.md) | Pinned PEF binaries the golden builder installs |
| Project skills: [copland-stress-run](../.claude/skills/copland-stress-run/SKILL.md), [f-series-deep-dive](../.claude/skills/f-series-deep-dive/SKILL.md) ([template](../.claude/skills/f-series-deep-dive/references/template.md)), [pef-analysis](../.claude/skills/pef-analysis/SKILL.md) | Instructions for Claude Code agents |

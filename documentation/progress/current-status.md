# Current Project Status

> **One page, current truth only: rewritten when the state changes, never appended to** ([ADR-0011](../decisions/architecture-decision-records/ADR-0011-documentation-structure.md)). What happened and when is in the [CHANGELOG](../../CHANGELOG.md), the [development log](development-log.md) and the [chronological history](../history/chronology.md). The log this page used to be (2026-11-22 to 2026-12-17) is archived verbatim at [archive/progress/current-status_log_2026-11-22_to_2026-12-17.md](../archive/progress/current-status_log_2026-11-22_to_2026-12-17.md).

**As of 2026-12-17.**

## Stage

**Beta B4 "Appalachia": open since 2026-12-08.** Evidence-gathering first. **Exit gate:** [ADR-0009](../decisions/architecture-decision-records/ADR-0009-python-deprecation-and-native-tooling.md) completed in full, meaning all Python in the repository ported or pruned (owner, 2026-12-02). Earlier milestones are all closed; see the [roadmap](../mvp/roadmap.md):
- Beta B3 "Piedmont": 2026-12-08 ([ADR-0010](../decisions/architecture-decision-records/ADR-0010-b3-closure-and-b4-carry-forward.md)).
- Beta B2-S: 2026-11-30 ([ADR-0008](../decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md)).

## Golden images

Promoted 2026-12-16 (FBB-12). Local only, never committed (`assets/disk-images/`).

| Machine | Image | SHA-256 |
| --- | --- | --- |
| Power Mac 7500 (`pm7500`) | `copland_b3_piedmont_256mb_pm7500.img` | `02ecfbb1…` |
| Beige Power Mac G3 (`pmg3dt`) | `copland_b3_piedmont_256mb_gossamer.img` | `fae4d579…` |
| Power Mac 7100/80 (`pm7100`) | `copland_b3_piedmont_256mb_pm7100.img`, built from the `pm7500` image by the local 7100 builder | `db42664a…` |

- **Reproducible:** the C99 `goldenpatch` rebuilds the `pm7500` and Gossamer images byte for byte from the tracked [canonical PEFs](../../config/pef/canonical/README.md), and `make check` checks the `pm7500` result on every run. The 7100 builder is not bit-reproducible: 6 date bytes differ.
- **Latest gate:** full CST PASS on all current builds, 0 unexpected (runs `20261216_084918`, `20261216_085335`, `20261216_085757`).

## What works (`VERIFIED`)

- **Boot:** Copland D11E4 boots unattended to the Finder on all three current builds.
  - **CPUs:** `pm7500` runs on 601, 604, 604e and 750.
  - **Boards** (A-01 PASS, 2026-12-11): Performa 6110CD, 8100/80, 7200/75, 8500/120 and 9500/120.
  - **RAM:** 32 MB minimum (F-03). The 7500 boots at 32–1024 MB and the 9500 at 1280 MB, the measured ceiling (F-28/F-29).
- **68K programs (Blue Box):** the owner's System 7.5.5 programs pass the native side-by-side comparison A-01…A-10 on the B3 final images. The programs are TattleTech, HyperCard, ClarisWorks, MacDraw Pro, ResEdit, Lemmings and Disinfectant. An unhandled 68K exception ends only the faulting program, with the native "unexpectedly quit" alert. The cleanup now runs on every crash, not only the first of a boot (FBB-12).
- **Failures:** every numbered failure through F-29 and FBB-12 is cleared, except **F-03**, which stays isolated: 16 MB of RAM halts with a Sad Mac, and 32 MB is the documented floor. F-07 was never assigned ([failure ledger](../failures/LEDGER.md)).
- **Host tools (C99):**
  - `elf2pef`, `mkcfmapp` and `pefdump` replace their Python references (ADR-0009 Phase 2);
  - `goldenpatch` and `hfsinject` build the images (Phase 3, complete 2026-12-16);
  - `copland_play` boots any current build for hands-on play.
- **CI:** GitHub Actions runs on every push to Copland-Revamped: Linux (Ubuntu and Fedora), Windows Server 2022 MSVC, and lint plus documentation. All passed on 2026-12-17.

## Open work

| Item | State |
| --- | --- |
| **ADR-0009 Phases 4–5** (B4 exit gate) | Phase 4: the CST harness in C99. Phase 5: the driver checks in Forth and in-guest C. 52 Python files (17,279 lines) remain outside the exempt skill scripts ([register](../development/Python_Code_Register.md)). |
| **Running with no debugger host** | The Finder freezes when no debugger host answers ([menu-bar sweep](../testing/Menu_Bar_Sweep_2026-12-15.md), [Study C](../research/findings/Study_C_Debugger_Free_Options_2026-12-15.md)). A run-time switch that turns the low-level nub off passes on all three current builds: R2 on `pm7500`, R3 on `pmg3dt` and R4 on `pm7100` (2026-12-16 to 12-18, not yet committed). R5 (2026-12-18): the crash part passes with the traps live too; choosing SystemProcess leaves an empty menu bar and a busy cursor with the Finder gone, and opening the Chooser freezes the machine (a loop in SystemProcess); neither goes through the nub. Write-up: [Study C addendum](../research/findings/Study_C_Addendum_Runtime_Nub_Switch_2026-12-18.md), Adopted 2026-12-18: end-user images get a hidden "Debugger Switch" in Extensions beside `--no-debugger-traps`, so a crashing program quits instead of freezing the machine (boot-tested on all three builds and on the end-user patcher's own output; addendum §10). Open: with `--no-debugger-traps` the Chooser does not open on `pm7500` and `pmg3dt` (machine stays responsive), with or without the switch (addendum §9). 2026-12-18: the Debugger Switch also keeps a crash log (program, exception, address) and reads the new "Power Debugger" control panel's settings at start-up; tested on all three builds, and with real crashing programs on end-user images; the end-user patcher installs both and its `pm7500`, Beige G3 and `pm7100` images passed the boot tests ([findings](../research/findings/Crash_Log_and_Power_Debugger_2026-12-18.md)). The patcher prototype is in the repository since 2026-12-19 ([tools/golden-patcher-proto](../../tools/golden-patcher-proto/README.md), GPL-2.0-or-later); it is checked on Fedora 45 and Ubuntu 24.04; its window and download also run on Mac OS X and Windows (checked on GitHub's machines only). Since 2026-12-19 its patch step is the C99 `goldenpatch` (end-user mode), so it needs no Python or hfsutils, and since the same day it reads the `.sit` with its own StuffIt reader, so it needs no `unar` either: Windows can build images (checked under Wine on Fedora: the image started up to the Finder; not yet on Windows itself). Downloads for Windows, Mac OS X and Linux are public since 2026-12-19 as the release "Golden Patcher 0.2 (preview)" (`patcher-v0.2`), linked from the landing page. Native-program survey: [PPC Testers](../research/findings/PPC_Testers_2026-12-18.md). |
| **Carbon (roadmap LT-3, long-term)** | Owner decision 2026-12-18. A proof-of-concept `CarbonLib` plus `Apple;Carbon;Networking` runs StuffIt Expander 6 (byte-exact decode with the StuffIt Engine) and DropStuff 6 on all three current builds. Not committed, not in any image ([findings](../research/findings/Carbon_Proof_of_Concept_2026-12-18.md)). |
| **FBB-12 follow-ups** | The two-crash test with a program that has windows ([deep dive](../failures/FBB-12_exception-exit-cleanup.md) §2.5). |
| **B4 carry-forwards** (ADR-0010) | F-28 on a future 9500 image; the option-3 dead-stack gap. The Beige G3 motherboard expert (Option D) is a side project, pursued only if resources allow (owner, 2026-12-09). |
| **Other emulators** | Study complete (2026-12-17, [study](../research/findings/Copland_Alternative_Emulators_Study.md)): only DingusPPC runs our Copland, so no second emulator for the Golden Master. Networking for the GM first leg is scoped and on the [roadmap](../mvp/roadmap.md) (owner, 2026-12-17). |
| **Documentation** | [ADR-0011](../decisions/architecture-decision-records/ADR-0011-documentation-structure.md) phases: all seven done (2026-12-17): status page, blockers, [failure ledger](../failures/LEDGER.md), [chronology](../history/chronology.md), [CHANGELOG](../../CHANGELOG.md) and the [development log](../history/development-log/2026-12.md) (by month) consolidated; [architecture overview](../architecture/overview.md), [hardware model](../architecture/hardware-model.md) and [host platforms](../platforms/host-platforms.md) rewritten (P5); `make docs` checks every Markdown link and `#anchor` with the C99 `mdlinkcheck` and guards the Discord watch list (P6); [AGENTS.md](../../AGENTS.md) is the only rules file, with the numbered permanent rules in its §5 (P7). |

Open blockers in detail: [blockers.md](blockers.md).

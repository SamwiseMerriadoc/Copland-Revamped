# Current Project Status

> **One page, current truth only: rewritten when the state changes, never appended to** ([ADR-0011](../decisions/architecture-decision-records/ADR-0011-documentation-structure.md)). What happened and when is in the [CHANGELOG](../../CHANGELOG.md), the [development log](development-log.md) and the [chronological history](../history/chronology.md). The log this page used to be (2026-11-22 to 2026-12-17) is archived verbatim at [archive/progress/current-status_log_2026-11-22_to_2026-12-17.md](../archive/progress/current-status_log_2026-11-22_to_2026-12-17.md).

**As of 2026-12-19.**

## Stage

**Beta B4 "Appalachia": open since 2026-12-08.** Evidence-gathering first. **Exit gate:** [ADR-0009](../decisions/architecture-decision-records/ADR-0009-python-deprecation-and-native-tooling.md) completed in full, meaning all Python in the repository ported or pruned (owner, 2026-12-02). Earlier milestones are all closed; see the [roadmap](../mvp/roadmap.md):
- Beta B3 "Piedmont": 2026-12-08 ([ADR-0010](../decisions/architecture-decision-records/ADR-0010-b3-closure-and-b4-carry-forward.md)).
- Beta B2-S: 2026-11-30 ([ADR-0008](../decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md)).

## Golden images

Promoted 2026-12-19 (B4 batch 1: F-31, F-33; batch 2a: F-34). Local only, never committed (`assets/disk-images/`).

| Machine | Image | SHA-256 |
| --- | --- | --- |
| Power Mac 7500 (`pm7500`) | `copland_b3_piedmont_256mb_pm7500.img` | `86635e03…` |
| Beige Power Mac G3 (`pmg3dt`) | `copland_b3_piedmont_256mb_gossamer.img` | `1b058230…` |
| Power Mac 7100/80 (`pm7100`) | `copland_b3_piedmont_256mb_pm7100.img`, built from the `pm7500` image by the local 7100 builder | `20ca8604…` |

- **Reproducible:** the C99 `goldenpatch` rebuilds the `pm7500` and Gossamer images byte for byte from the tracked [canonical PEFs](../../config/pef/canonical/README.md), and `make check` checks the `pm7500` result on every run. The 7100 builder is not bit-reproducible: 6 date bytes differ.
- **Latest gate:** full CST PASS on all current builds, 0 unexpected (runs `20261219_231506`, `20261219_231701`, `20261219_231851`). The previous goldens are kept as `*.pre_b4b2a.img` (batch 1) and `*.pre_b4b1.img`.

## What works (`VERIFIED`)

- **Boot:** Copland D11E4 boots unattended to the Finder on all three current builds.
  - **CPUs:** `pm7500` runs on 601, 604, 604e and 750.
  - **Boards** (A-01 PASS, 2026-12-11): Performa 6110CD, 8100/80, 7200/75, 8500/120 and 9500/120.
  - **RAM:** 32 MB minimum (F-03). The 7500 boots at 32–1024 MB and the 9500 at 1280 MB, the measured ceiling (F-28/F-29). All 14 model setups (6100, Performa 611x, 7100, 8100, 7200, 7500, 8500, 9500) boot at their smallest and largest memory and report it exactly; 1536 MB on the 9500 does not boot, as F-28 found ([record](../testing/Model_RAM_Limits_2026-12-19.md), 2026-12-19).
- **68K programs (Blue Box):** the owner's System 7.5.5 programs pass the native side-by-side comparison A-01…A-10 on the B3 final images. The programs are TattleTech, HyperCard, ClarisWorks, MacDraw Pro, ResEdit, Lemmings and Disinfectant. An unhandled 68K exception ends only the faulting program, with the native "unexpectedly quit" alert. The cleanup now runs on every crash, not only the first of a boot (FBB-12).
- **Failures:** every numbered failure through F-29 and FBB-12 is cleared, and F-31, F-33 and F-34 too (2026-12-19), except **F-03**, which stays isolated: 16 MB of RAM halts with a Sad Mac, and 32 MB is the documented floor. F-07 was never assigned. Open: F-30, F-32 and FBB-13 to FBB-17, numbered by the owner on 2026-12-19 ([failure ledger](../failures/LEDGER.md)).
- **Host tools (C99):**
  - `elf2pef`, `mkcfmapp` and `pefdump` replace their Python references (ADR-0009 Phase 2);
  - `goldenpatch` and `hfsinject` build the images (Phase 3, complete 2026-12-16);
  - `copland_play` boots any current build for hands-on play.
- **CI:** GitHub Actions runs on every push to Copland-Revamped: Linux (Ubuntu and Fedora), Windows Server 2022 MSVC, and lint plus documentation. All passed for `c9d38a9` (2026-12-19).

## Open work

| Item | State |
| --- | --- |
| **ADR-0009 Phases 4–5** (B4 exit gate) | Phase 4: the CST harness in C99. Phase 5: the driver checks in Forth and in-guest C. 52 Python files (17,279 lines) remain outside the exempt skill scripts, sorted on 2026-12-19 into six groups with an order of work; about 61 % of the lines need removal only ([plan](../development/ADR-0009_Remaining_Python_Plan_2026-12-19.md), [register](../development/Python_Code_Register.md)). Phase 4 started 2026-12-19, not yet committed: the CST verdict and the screenshot archive in C99 (`libcoplandhost`), each checked against its Python reference. Owner, 2026-12-19: the B2-S GUI suites are removed and the comparison harness is ported to C99. |
| **Whole-System Suite (WSS)** | Adopted 2026-12-19 ([ADR-0012](../decisions/architecture-decision-records/ADR-0012-whole-system-test-suite.md), [design](../testing/B4_Whole_System_Test_Suite_Design.md)): a second standing suite beside the CST, ten families in three tiers. Being built in the design's order, starting with step 0 (corpus manifest, link closure, survey of resource types parsed on open); WS-R and WS-A join the promotion gate as each is built. Nothing runs yet. |
| **Running with no debugger host** | The Finder freezes when no debugger host answers ([menu-bar sweep](../testing/Menu_Bar_Sweep_2026-12-15.md), [Study C](../research/findings/Study_C_Debugger_Free_Options_2026-12-15.md)). In place since 2026-12-18: end-user images get a hidden "Debugger Switch" in Extensions beside `--no-debugger-traps`, so a crashing program quits instead of freezing the machine; it also keeps a crash log (program, exception, address) and reads the "Power Debugger" control panel's settings. Boot-tested on all three builds and on the end-user patcher's own images ([addendum](../research/findings/Study_C_Addendum_Runtime_Nub_Switch_2026-12-18.md), [crash log](../research/findings/Crash_Log_and_Power_Debugger_2026-12-18.md)). Left: with the traps live, choosing SystemProcess leaves an empty menu bar; the owner chose to close it (2026-12-19). The Chooser problem below is not caused by the switch (2026-12-19). |
| **End-user patcher** | In the repository since 2026-12-19 ([tools/golden-patcher-proto](../../tools/golden-patcher-proto/README.md), GPL-2.0-or-later). Its patch step is the C99 `goldenpatch` and it reads the `.sit` with its own StuffIt reader, so it needs no Python, hfsutils or `unar`. Checked on Fedora 45 and Ubuntu 24.04; its window and download also run on Mac OS X and Windows (GitHub's machines only); a Windows image build is checked under Wine only. Downloads for Windows, Mac OS X and Linux are public since 2026-12-19 as "Golden Patcher 0.2 (preview)" (`patcher-v0.2`), linked from the landing page. |
| **Native PowerPC programs** | Survey: [PPC Testers](../research/findings/PPC_Testers_2026-12-18.md). Traced 2026-12-19 and numbered by the owner, who also chose the fixes. **Fixed and promoted:** F-31 Disk Copy 6 on `pm7100` ([deep dive](../failures/F-31_pm7100-disk-copy-dctl-range.md)) and F-33 Apple Printer Utility ([deep dive](../failures/F-33_printer-utility-lang-resource.md)); F-34 MacBench, a private `FOND` record ([deep dive](../failures/F-34_macbench-fond-registration.md)). **Open:** F-32, the Photoshop installers and the Finder's alias crash, one path in `AEDataModel` (§7.2); FBB-14, the QuickTime 2.5 installer's own trap (§7.3), whose first fix did not take effect and which is traced again. MacBench, once open, shows a resource-server panic message that stops nothing (not yet traced, not numbered). |
| **Carbon (roadmap LT-3, long-term)** | Owner decision 2026-12-18. A proof-of-concept `CarbonLib` plus `Apple;Carbon;Networking` runs StuffIt Expander 6 (byte-exact decode with the StuffIt Engine) and DropStuff 6 on all three current builds. Not committed, not in any image ([findings](../research/findings/Carbon_Proof_of_Concept_2026-12-18.md)). |
| **End-user stability checks** (2026-12-19, findings only) | About This Macintosh works when one Finder word is changed; options for the owner ([options](../research/findings/About_This_Macintosh_Options_2026-12-19.md)). Play disks survive forced stops; Copland never marks a volume clean again after mounting it ([forced stops](../testing/Play_Disk_Forced_Stops_2026-12-19.md)). The goldens' only `fsck_hfs` complaint comes from hfsutils' start-block fields ([catalog](../research/findings/Disk_Catalog_Hygiene_2026-12-19.md)). On the 7100, Shut Down and AppleTalk Setup work; after Restart the ROM finds no startup disk ([recheck](../testing/PM7100_Shut_Down_Restart_Recheck_2026-12-19.md)). The 13 BlockStorageServer review sites are faithful D11E4 code ([check](../research/findings/BlockStorageServer_Fidelity_Check_2026-12-19.md)); no 53C94 timing fault seen ([timing](../research/findings/PM7100_53C94_Interrupt_Timing_2026-12-19.md)). |
| **FBB-12 follow-ups** | The two-crash test with a program that has windows passed on all three builds (2026-12-19). Left: a crashed program's stack-resident window stays drawn (7.5.5 clears it), now FBB-13; the owner chose to repaint the area ([deep dive](../failures/FBB-12_exception-exit-cleanup.md)). |
| **Chooser on `pm7500` and the G3** | F-30: quits at start because AppleTalk cannot open, these machines having no working network port in the emulator; the owner chose to let the Chooser run without AppleTalk (2026-12-19) ([findings](../research/findings/Chooser_Quits_Without_AppleTalk_2026-12-19.md)). |
| **USB storage** | Open, copy and Put Away pass on the G3 and the 7500 (2026-12-19). Not in the images; hot-plug and removable media remain ([findings](../research/findings/USB_MSC_Block_Storage_Publication.md)). |
| **Developer templates, 68K toolchain** | Templates for a control-panel program and a background helper in `templates/`; 68K toolchain Phases 1–2 started (2026-12-19, [brief](../development/B4_68K_Toolchain_Research_Brief.md)): the `gPack7Stub` pilot is assembled from `.s` at build time (generated header under `build/`, owner decision 2026-12-19), byte-identical; the host needs `binutils-m68k-linux-gnu`. |
| **B4 carry-forwards** (ADR-0010) | F-28 on a future 9500 image; the option-3 dead-stack gap. The Beige G3 motherboard expert (Option D) is a side project, pursued only if resources allow (owner, 2026-12-09). |
| **Other emulators** | Study complete (2026-12-17, [study](../research/findings/Copland_Alternative_Emulators_Study.md)): only DingusPPC runs our Copland, so no second emulator for the Golden Master. Networking for the GM first leg is scoped and on the [roadmap](../mvp/roadmap.md) (owner, 2026-12-17). |
| **Documentation** | [ADR-0011](../decisions/architecture-decision-records/ADR-0011-documentation-structure.md) phases: all seven done (2026-12-17): status page, blockers, [failure ledger](../failures/LEDGER.md), [chronology](../history/chronology.md), [CHANGELOG](../../CHANGELOG.md) and the [development log](../history/development-log/2026-12.md) (by month) consolidated; [architecture overview](../architecture/overview.md), [hardware model](../architecture/hardware-model.md) and [host platforms](../platforms/host-platforms.md) rewritten (P5); `make docs` checks every Markdown link and `#anchor` with the C99 `mdlinkcheck` and guards the Discord watch list (P6); [AGENTS.md](../../AGENTS.md) is the only rules file, with the numbered permanent rules in its §5 (P7). |

Open blockers in detail: [blockers.md](blockers.md).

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
| [Patched code as readable source](../tools/host/goldenpatch/patch_source/README.md) | The assembly behind every code patch of `goldenpatch`, with a table of every operation and its source | Current |
| [Power Macintosh 7100 disk image](../tools/host/pm7100disk/README.md) | What the 7100 needs beyond the `pm7500` image, and the builder | Current |
| [Current Status](progress/current-status.md) | One page: stage, golden images, what works, open work | Current (rewritten, never appended) |
| [MVP & Milestone Roadmap](mvp/roadmap.md) | Milestones M0 to B4 and their exit criteria | Current |
| [Theming Studio mini-roadmap](mvp/theming-studio-roadmap.md) | From recoloring to a full theming studio, stages TM-0 to TM-5 | 2026-12-24; TM-0 and TM-1 built; on the disks from B4 batch 20 |
| [Outstanding Blockers](progress/blockers.md) | Open blockers only (today: the B4 exit gate) | Current |
| [Plain-Language Project Overview](research/Copland_Project_Overview_Layman_Guide.md) | The project explained without jargon | Written 2026-11-29 (up to Beta B2-S) |
| [Windows setup guide (beginners)](platforms/Beta_B3_Windows_Setup_Guide.md) | Running the emulated Macs on a Windows PC, step by step | Current |

## History and progress

| Document | What it is | Status |
| --- | --- | --- |
| [CHANGELOG](../CHANGELOG.md) | One line per change, linking the detail; full entries to 2026-12-17 [archived](archive/history/CHANGELOG_to_2026-12-17.md) | Current |
| Development Log: [January 2027](history/development-log/2027-01.md) · [December 2026](history/development-log/2026-12.md) · [November 2026](history/development-log/2026-11.md) | Detailed day-by-day log, one file per month ([month list](progress/development-log.md)) | Current |
| [Nightly Technical Reports](reports/README.md) | One PDF per day of development: changes, checks, code and project state, estimates, risks | Record |
| [Chronology](history/chronology.md) | The project stage by stage, one row each; full text to 2026-12-17 [archived](archive/history/Copland_Project_Chronological_History_to_2026-12-17.md) | Current |
| [Completed Work (archived)](archive/progress/completed.md) | Milestones completed up to 2026-11-30; now in the roadmap | Historical |
| Delegated decisions: [2026-12-05](archive/agent-records/delegated-decisions-2026-12-05.md) · [2026-12-05/06](archive/agent-records/delegated-decisions-2026-12-06.md) · [2026-12-16](archive/agent-records/delegated-decisions-2026-12-16.md) · [report, 2026-12-06 afternoon](archive/agent-records/report-2026-12-06-afternoon.md) | Decisions Claude made while the owner was away, and the report on them; future logs go in [`archive/agent-records/`](archive/agent-records/) (owner decision D5) | Record |

## Failures (F-series and FBB sub-series)

The [Failure Ledger](failures/LEDGER.md) is the index of every numbered failure, one row each, with links to its deep dive or its dossier in the [archived ledger](archive/testing/B2S_Standardized_Stress_Failure_Ledger_to_2026-12-17.md). Deep dives (all in `failures/`; the old paths keep one-line redirect stubs):

| Failure | Machine | Subject | Status |
| --- | --- | --- | --- |
| [F-19](failures/F-19_beige-g3-display.md) ([PDF](research/findings/Copland_Beige_G3_Failure_F19_Deep_Dive.pdf)) | `pmg3dt` | Beige G3 display and `BanditDriver` (the reference calibre for all deep dives) | Cleared |
| [F-22](failures/F-22_beige-g3-ram-above-128mb.md) | `pmg3dt` | Live Finder desktop at 64–256 MB | Cleared |
| [F-23](failures/F-23_windownudging-assert-cascade.md) | `pm7500`, `pmg3dt` | `WindowNudging.c` assert cascade | Cleared |
| [F-24](failures/F-24_blue-box-68k-bus-error.md) | `pm7500`, `pmg3dt` | Unhandled 68K bus error in the Blue Box | Cleared |
| [F-25](failures/F-25_gossamer-256mb-dbat3.md) | `pmg3dt` | DBAT3 trampoline missing from the golden builder (256 MB) | Cleared |
| [F-26](failures/F-26_pm7100-input-registry-race.md) | `pm7100` | `InputDevicesServer` registry-name race | Cleared |
| [F-27](failures/F-27_pm7100-get-info-refnum-0.md) | `pm7100` | Get Info on a disk (refNum 0) | Cleared |
| [F-28](failures/F-28_pci-boot-above-340mb.md) | PCI Power Macs | Boot above ~340 MB | Cleared |
| [F-29](failures/F-29_pci-high-ram-lock-ids.md) | PCI Power Macs | High-RAM failure | Cleared |
| [F-30](failures/F-30_chooser-quits-without-appletalk.md) | `pm7500`, `pmg3dt` | Chooser quits at start without AppleTalk (a B4 failure) | Cleared, promoted 2026-12-20 |
| [F-31](failures/F-31_pm7100-disk-copy-dctl-range.md) | `pm7100` | Disk Copy 6: `GetDCtlEntry(0)` reads before the unit table (a B4 failure) | Cleared, promoted 2026-12-19 |
| [F-32](failures/F-32_aedatamodel-descriptor-check.md) | All current builds | VISE installers and the Finder's alias crash: `AEDataModel` takes a descriptor that is not its own (a B4 failure) | Cleared, promoted 2026-12-20 |
| [F-33](failures/F-33_printer-utility-lang-resource.md) | All current builds | Apple Printer Utility: a program's own `'lang'` resource stops the resource server (a B4 failure) | Cleared, promoted 2026-12-19 |
| [F-34](failures/F-34_macbench-fond-registration.md) | All current builds | MacBench: font registration follows a private `FOND` offset and the Finder dies; D11E4 also frees the record's copy too early (a B4 failure) | Cleared, promoted 2026-12-19 |
| [F-35](failures/F-35_lang-resource-past-the-first-check.md) | all current builds | A damaged `'lang'` resource gets past F-33's check and brings the system down (a B4 failure) | Cleared, promoted 2026-12-22 (batch 8) |
| [F-36](failures/F-36_resource-map-offsets.md) | all current builds | Damaged resource maps make the resource server panic (a B4 failure) | Cleared, promoted 2026-12-22 (batch 8) |
| [F-37](failures/F-37_sfnt-table-directory.md) | all current builds | One damaged TrueType font stops every later font call (a B4 failure) | Cleared, promoted 2026-12-22 (batch 8) |
| [F-38](failures/F-38_compressed-resources-without-limits.md) | all current builds | Damaged compressed resources overwrite memory and can bring the system down (a B4 failure) | Cleared, promoted 2026-12-22 (batch 11) |
| [F-39](failures/F-39_getdiraccess-not-implemented.md) | all current builds | `PBHGetDirAccess` refuses with a debugger message; System 7.5.5 gives the same refusal silently (a B4 failure) | Cleared, promoted 2026-12-22 (batch 10; first fix batch 6) |
| [F-40](failures/F-40_apple-event-empty-target.md) | all current builds | An Apple event cannot be created while its target address is still empty (a B4 failure) | Cleared, promoted 2026-12-22 (batch 7) |
| [F-41](failures/F-41_window-layer-unusual-type.md) | all current builds | A program of an unusual file type cannot open a window (a B4 failure) | Cleared, promoted 2026-12-22 (batch 11) |
| [F-42](failures/F-42_resource-map-put-back.md) | all current builds | A resource file put back on the search chain by hand is not searched (a B4 failure) | Cleared, promoted 2026-12-22 (batch 11) |
| [F-43](failures/F-43_fragregisterfilelibs-export.md) | all current builds | `FragRegisterFileLibs` is missing from `PrivateInterfaceLib` (a B4 failure) | Cleared, promoted 2026-12-22 (batch 11) |
| [F-44](failures/F-44_copied-apple-event-shares-block.md) | all current builds | A copied Apple event shares a memory block with the original (a B4 failure) | Cleared, promoted 2026-12-22 (batch 11) |
| [F-45](failures/F-45_floating-palette-greys-menus.md) | all current builds | A floating palette greys its program's menus (a B4 failure) | Cleared, promoted 2026-12-22 (batch 11) |
| [F-46](failures/F-46_pm7100-second-start.md) | `pm7100` | The second start in a row stops at the blinking floppy (a B4 failure) | Cleared, promoted 2026-12-22 (batch 11) |
| [F-48](failures/F-48_quickdraw-gx-error-recovery.md) | all current builds | The second QuickDraw GX error in a program crashes it (a B4 failure) | Cleared, promoted 2026-12-23 (batch 12) |
| [F-49](failures/F-49_menu-title-memory.md) | all current builds | Deleted menu items keep their titles in memory (a B4 failure) | Cleared, promoted 2026-12-23 (batch 12) |
| [F-50](failures/F-50_beige-g3-display-dimming.md) | `pmg3dt` | The display never goes dark (a B4 failure) | Cleared, promoted 2026-12-23 (batch 12) |
| [F-51](failures/F-51_beige-g3-settings-memory.md) | `pmg3dt` | Saving a setting hangs the program (a B4 failure) | Cleared, promoted 2026-12-23 (batch 12) |
| [F-52](failures/F-52_background-file-call-memory.md) | all current builds | Background file calls never give back their records (a B4 failure) | Cleared, promoted 2026-12-23 (batch 12) |
| [F-53](failures/F-53_saved-display-settings.md) | all current builds | Saved display settings are not used at the next start (a B4 failure) | Cleared, promoted 2026-12-23 (batch 12) |
| [F-54](failures/F-54_unclean-mark-at-shut-down.md) | all current builds | The start-up disk is not marked as cleanly closed at Shut Down and Restart (a B4 failure) | Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15) |
| [F-55](failures/F-55_second-finder-at-start.md) | all current builds | A background program that ends at once during the start makes a second Finder start and crash (a B4 failure) | Cleared, promoted 2026-12-23 (batch 12) |
| [F-56](failures/F-56_text-below-256-colours.md) | all current builds | Text is garbled at 4 and 16 colours (a B4 failure) | Cleared, promoted 2026-12-23 (batch 12) |
| [F-57](failures/F-57_controls-below-256-colours.md) | all current builds | Buttons and frames are missing below 256 colours (a B4 failure) | Cleared, promoted 2026-12-23 (batch 12) |
| [F-58](failures/F-58_shut-down-asks-to-save.md) | all current builds | Shut Down and Restart do not ask programs to save (a B4 failure) | Cleared, promoted 2026-12-23 (batch 13) |
| [F-59](failures/F-59_clipped-picture-row-end.md) | all current builds | White bars beside desktop icons below 256 colours (a B4 failure) | Cleared, promoted 2026-12-23 (batch 13) |
| [F-60](failures/F-60_lost-cuda-interrupt.md) | emulator, all machines | Keyboard and mouse stop, or the Mac does not switch off (a B4 failure) | Cleared, promoted 2026-12-23 (batch 13) |
| [F-61](failures/F-61_picture-through-a-gap.md) | all current builds | A 16-bit picture drawn into 32 bits through a mask changes the dots the mask leaves out (a B4 failure) | Cleared, promoted 2026-12-23 (batch 13); checked again in batches 14 and 15 |
| [F-62](failures/F-62_shared-sound-output.md) | all current builds | A program crashes on its sound after another program with sound has quit (a B4 failure) | Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15) |
| [F-63](failures/F-63_component-connection-list.md) | all current builds | A program that quit stays on a component's list and the next program calls its code (a B4 failure) | Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15) |
| [F-64](failures/F-64_allocate-no-space.md) | all current builds | `Allocate` reports "disk full" although the space was given; BBEdit cannot save (a B4 failure) | Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15) |
| [F-65](failures/F-65_user-activity-never-returns.md) | all current builds | A call of our own power library, `UpdateSystemActivity`, never returns (a B4 failure) | Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15) |
| [F-66](failures/F-66_resources-map-changed.md) | all current builds | ResEdit saves without asking: the Resource Manager never sets `mapChanged` (a B4 failure) | Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15) |
| [F-67](failures/F-67_create-new-resource-empty-file.md) | all current builds | ResEdit's Create New Resource does nothing in an empty file (a B4 failure) | Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15) |
| [F-68](failures/F-68_resource-id-rename-not-saved.md) | all current builds | A new resource ID given with SetResInfo is never saved (a B4 failure) | Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15) |
| [F-69](failures/F-69_beige-g3-grand-central-user-access.md) | `pmg3dt` | Programs could reach Grand Central's registers through F-22's BAT (a B4 failure) | Cleared and promoted 2026-12-24 |
| [F-70](failures/F-70_apple-menu-open-does-nothing.md) | all current builds | Apple menu items (control panels, folder aliases, documents) open nothing: list coercion, a stub `Resolve` in the Finder and a silent drop in the menu (a B4 failure) | Cleared and promoted 2026-12-24 |
| [F-71](failures/F-71_stale-sync-timer-on-process-delete.md) | all current builds | A deleted process's task in a timed message wait leaves its sync timer queued; the kernel faults later in its timer path (a B4 failure) | Cleared and promoted 2026-12-24 |
| [F-72](failures/F-72_gx-stale-window-clip.md) | all current builds | A QuickDraw GX program paints over windows in front of it: it never hears that its window's visible region changed (a B4 failure) | Cleared; repaired in B4 batch 19 (gate: 6 slide show runs on the three machines, 10 of 10 pictures right each) |
| [F-74](failures/F-74_palettes-locked-color-table.md) | `pm7100` | 16 or 4 colors back to 256 scrambles the screen: the Palettes library leaves the color table locked (a B4 failure) | Cleared; repaired in B4 batch 19 (gate: the display depth test passed on `pm7100`; a longer run met an older QuickDraw GX fault) |
| [F-75](failures/F-75_component-table-moved.md) | all current builds | Gray screen at the start: the Component Manager writes to the old place of a table that has moved (a B4 failure) | Cleared; in the images from B4 batch 19 (gate: every job started on the images) |
| [F-76](failures/F-76_exchange-stale-cache.md) | all current builds | Exchanged files read the other content from the disk cache (a B4 failure) | Repaired in B4 batch 19; builds up to batch 18 have the fault |
| [F-77](failures/F-77_exchange-overflow-extents.md) | all current builds | Exchanging fragmented files damages both on the disk (a B4 failure) | Repaired in B4 batch 19; builds up to batch 18 have the fault; a short power-cut window remains |
| [F-78](failures/F-78_stream-close-never-sent.md) | all current builds | A closed Open Transport endpoint leaves its stream open (a B4 failure) | Repaired; promoted in B4 batch 20 |
| [F-73](failures/F-73_server-requests-used-unchecked.md) | all current builds | System servers use fields of a request before they check them (a B4 failure) | Dissected; repaired in B4 batch 20, verified live in part |
| [F-79](failures/F-79_shutdown-waits-open-panel.md) | all current builds | "Shut Down" never finishes while certain control panels are open (a B4 failure) | Repaired; promoted in B4 batch 20 |
| [F-81](failures/F-81_resent-appleevent-loses-reply.md) | all current builds | An Apple event sent again with "wait for the reply" never gets one; a change of color depth hung (a B4 failure) | Repaired; promoted in B4 batch 20 |
| [F-80](failures/F-80_ethernet-driver-second-open.md) | `pm7500` | The Ethernet driver cannot be opened a second time; Apple's Open Transport crashes in its cleanup (a B4 failure) | Repaired; promoted with B4 batch 22 (2027-01-02) |
| [F-82](failures/F-82_sync-lock-waiter-counts.md) | all current builds | Read/write lock of the `Synchronization` library: stale waiter counts, a lost reader wake, option 2 (readers sleep for ever; the link to three observed freezes is not shown) | Repaired; live on three machines; promoted in B4 batch 21 (2026-12-29) |
| [F-83](failures/F-83_finder-restores-closed-window-port.md) | `pm7500` | The Finder puts a closed window's port back as current: task exception in `BitsToMap` | Repaired; live on three machines; promoted in B4 batch 21 (2026-12-29) |
| [F-85](failures/F-85_kernel-stack-list-race.md) | `pm7500` | The kernel's stack free list: a stack deleted or reused between two reads stops the whole system (a B4 failure) | Repaired and promoted with B4 batch 22 (2027-01-02); the rare event itself cannot be shown gone |
| [FBB-1](failures/FBB-1_pack7-selectors.md) | 68K runtime | `_Pack7` selectors (TattleTech) | Cleared, promoted 2026-12-06 |
| [FBB-2](failures/FBB-2_maceversion.md) | 68K runtime | `MACEVersion` | Cleared, promoted 2026-12-06 |
| [FBB-3](failures/FBB-3_fixmath-extended.md) | 68K runtime | FixMath `Extended` traps (MacDraw Pro) | Cleared, promoted 2026-12-06 |
| [FBB-4](failures/FBB-4_layerdispatch-selectors.md) | 68K runtime | `_LayerDispatch` selectors 3/6 (HyperCard) | Cleared, promoted 2026-12-06 |
| [FBB-5](failures/FBB-5_hypercard-no-menus.md) | `pm7500` | HyperCard has no menus (nil `menuProc`) | Cleared, promoted 2026-12-06 |
| [FBB-6](failures/FBB-6_tattletech-quit-crash.md) | `pm7500` | TattleTech crash on quit | Cleared, promoted 2026-12-06 |
| [FBB-7](failures/FBB-7_resedit-font.md) | 68K runtime | ResEdit font | Cleared, promoted 2026-12-07 |
| [FBB-8](failures/FBB-8_lemmings-interrupt-mask.md) | 68K runtime | Lemmings (interrupt-mask wrappers) | Cleared, promoted 2026-12-07 |
| [FBB-9](failures/FBB-9_tattletech-quit.md) | 68K runtime | TattleTech quit (cause strongly supported) | Cleared 2026-12-09 |
| [FBB-10](failures/FBB-10_disinfectant-shadow-map.md) | `pm7500` | Disinfectant scan (`Resources` shadow map) | Cleared, promoted 2026-12-08 |
| [FBB-11](failures/FBB-11_macdraw-cancel-stack.md) | 68K runtime | MacDraw Cancel (released stack) | Cleared, promoted 2026-12-08 |
| [FBB-12](failures/FBB-12_exception-exit-cleanup.md) | 68K runtime | Exception-exit cleanup ran once per boot (a B4 failure) | Fixed, promoted 2026-12-16 |
| [FBB-13](failures/FBB-13_dead-stack-window-stays-drawn.md) | 68K runtime | A crashed program's stack-resident window stays drawn (a B4 failure) | Cleared, promoted 2026-12-20 |
| [FBB-14](failures/FBB-14_quicktime-installer-aux-test.md) | 68K runtime | The QuickTime 2.5 installer takes Copland for A/UX and makes a system call that does not exist here (a B4 failure) | Cleared, promoted 2026-12-22 (batch 8) |
| [FBB-15](failures/FBB-15_ctb-argument-order.md) | 68K runtime | GraphicConverter crashes at launch: Communications Toolbox arguments reach the Toolbox in the wrong order (a B4 failure) | Cleared, promoted 2026-12-21 (B4 batch 4) |
| [FBB-16](failures/FBB-16_sound-queue-full-status-register.md) | 68K runtime | Speedometer crashes: the Sound Manager's queue-full path sets SR to 0; resource forks lengthened on disk (a B4 failure) | Cleared, promoted 2026-12-21 (B4 batch 4); FBB-20 split off, cleared 2026-12-22 |
| [FBB-17](failures/FBB-17_drawmenubar-showwindow-recursion.md) | 68K runtime | SimpleText crashes at launch: DrawMenuBar and its add-on's ShowWindow patch call each other (a B4 failure) | Cleared, promoted 2026-12-21 (B4 batch 4); next: FBB-21, cleared 2026-12-22 |
| [FBB-18](failures/FBB-18_hypercard-menu-dividers.md) | 68K runtime | HyperCard's menu dividers drawn as grey "-1", "-2", "-3" (a B4 failure) | Cleared, promoted 2026-12-21 |
| [FBB-19](failures/FBB-19_memory-purge-debugger-break.md) | 68K runtime | MacDraw Pro sometimes quits after Save: a Memory Manager `Debugger()` diagnostic that nothing continues (a B4 failure) | Cleared; promoted 2026-12-21 (batch 5) |
| [FBB-20](failures/FBB-20_resource-file-length-and-date.md) | 68K runtime | Open resource files grow to a full 4 KB page and get a new date although nothing changed (a B4 failure) | Cleared, promoted 2026-12-22 (batch 7) |
| [FBB-21](failures/FBB-21_simpletext-not-handled-sign.md) | 68K runtime | SimpleText opens no window and answers nothing: "not handled" loses its sign, so its events are thrown away (a B4 failure) | Cleared, promoted 2026-12-22 (batch 9) |
| [FBB-22](failures/FBB-22_osdispatch-selectors.md) | 68K runtime | Four `_OSDispatch` calls that System 7.5.5 answers end in a fatal error (a B4 failure) | Cleared, promoted 2026-12-22 (batch 10) |
| [FBB-23](failures/FBB-23_ostrap-call-spellings.md) | 68K runtime | Trap addresses asked for with an unusual but valid form of the call end in a fatal error (a B4 failure) | Cleared, promoted 2026-12-22 (batch 10) |
| [FBB-24](failures/FBB-24_struct-results-68k.md) | 68K runtime | 68K calls that return a structure (`LLastClick`, `TEGetPoint`, `FindScriptRun`) write the result to the wrong place (a B4 failure) | Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15) |

## Testing

| Document | What it is | Status |
| --- | --- | --- |
| [Test Strategy](testing/test-strategy.md) | How the project is tested | Current |
| [Copland Stress Suite (CST) Specification](testing/CST_Suite_Specification.md) | The 15-test suite and "all current builds" (§3.1) | Current |
| [B3 Native 7.5.5 Comparison Plan](testing/B3_Native_7.5.5_Comparison_Plan.md) | 68K compatibility against real System 7.5.5 (A-01…A-10) | Approved 2026-12-01 |
| [BlueSCSI PM 7100/80 Image Build & CST](testing/BlueSCSI_PM7100_Image_Build_and_CST_2026-12-07.md) | Boot image for a real 7100 and its full CST | Record 2026-12-07 |
| [B4 Isolation Proof and Soak: Test Design](testing/B4_Isolation_and_Soak_Design.md) | Draft design for the B4 isolation proof (ISO-1…6) and leak-free soak | Draft 2026-12-19 |
| [ISO Suite Results](testing/ISO_Suite_Results.md) | Memory isolation proof: results per machine and test | pm7500 passed; G3 passed with the F-69 repair; 7100 not run (2026-12-24) |
| [B4 Whole-System Test Suite: Design](testing/B4_Whole_System_Test_Suite_Design.md) | Whole-System Suite (WSS): ten test families in three tiers beside the CST (resource fuzzing, program corpus, API probes, 7.5.5 differential, fault injection, GUI, kernel stress, boot matrix, memory patterns) | Adopted 2026-12-19 (ADR-0012); step 0 built 2026-12-20 |
| [WSS: suite README and corpus manifest](../tests/wss/README.md) | What is built of the WSS; the 38 programs it uses (names, versions, fork hashes, expected results, open ledger entries), the local corpus, `make wss-corpus` and WS-L (`make wss-links`) | Current (2026-12-20) |
| [Model Boots at Minimum and Maximum RAM](testing/Model_RAM_Limits_2026-12-19.md) | All 14 model setups at their smallest and largest memory, read back by the hardware probe | Record 2026-12-19 |
| [Play Disks After Forced Stops](testing/Play_Disk_Forced_Stops_2026-12-19.md) | One pm7500 play disk through five forced stops: every boot reached the desktop, `fsck_hfs` found no new damage; Copland never checks a dirty volume | Record 2026-12-19 |
| [Power Mac 7100: Shut Down, Restart, AppleTalk Setup Rechecked](testing/PM7100_Shut_Down_Restart_Recheck_2026-12-19.md) | The 12-15 `pm7100` hangs rechecked: Shut Down powers off in four configurations, Restart resets but the ROM then finds no startup disk, AppleTalk Setup draws | Record 2026-12-19 |
| [Finder Menu-Bar Sweep & No-Host Freeze](testing/Menu_Bar_Sweep_2026-12-15.md) | Every Finder menu item, and the freeze with no debugger host | Record 2026-12-15 |
| [Gossamer B2-S 256 MB Verification Summary](testing/Gossamer_B2S_256MB_Verification_Summary.md) | Beige G3 verification at the B2-S close | Historical |
| [F-23 candidate evidence](testing/evidence/F23_candidate_2026-11-30.json), [F-24 candidate evidence](testing/evidence/F24_candidate_2026-11-30.json) | Raw evidence behind F-23 and F-24 | Record |
| [Build and test logs (evidence)](testing/evidence/build-logs/README.md) | 21 logs from the B4 host-tool work, moved from `build/logs/` on 2026-12-19 | Record |

## Development and platforms

| Document | What it is | Status |
| --- | --- | --- |
| [Build Instructions](development/build-instructions.md) | `make check`, `make check-min`, `make debug` and the toolchains | Current |
| [Python Code Register](development/Python_Code_Register.md) | Every Python file and its C99/POSIX replacement (ADR-0009) | Current |
| [ADR-0009: the Remaining Python, Sorted](development/ADR-0009_Remaining_Python_Plan_2026-12-19.md) | The 52 files left, in six groups, with the order of work for the B4 exit gate | Proposal 2026-12-19 |
| [ADR-0009 Phase 5: the driver checks](development/ADR-0009_Phase5_Driver_Checks_Plan_2026-12-23.md) | What becomes of each check of the six integration harnesses | Plan 2026-12-23 |
| [B4 68K Toolchain Research Brief](development/B4_68K_Toolchain_Research_Brief.md) | Dedicated 68K assembler and C toolchain | Approved 2026-12-07 (with corrections) |
| [Host platforms](platforms/host-platforms.md) | Fedora, Debian/Ubuntu and Windows 11: what is verified, prerequisites, limits | Current (2026-12-17) |

## Research and findings

| Document | What it is | Status |
| --- | --- | --- |
| [Copland on Other Emulators](research/findings/Copland_Alternative_Emulators_Study.md) | Our images on unpatched DingusPPC (done), QEMU, SheepShaver and others; which second emulator to support | Complete; roadmap wording approved (2026-12-17) |
| [Study C: Debugger-Free Options](research/findings/Study_C_Debugger_Free_Options_2026-12-15.md) | Running Copland with no debugger host: three options compared | Record 2026-12-15 |
| [PPC Testers](research/findings/PPC_Testers_2026-12-18.md) | Native PowerPC programs from the owner's archive, the Internet Archive, the Apple SDK and the Mac OS 9.2.1 CD on all three builds: what runs, what fails to load and why, the installer pass, open items (2026-12-18) |
| [Survey: Other Copland Releases](research/findings/Copland_Other_Releases_Survey_2026-12-20.md) | What the owner's D7E1, D9 Tools Edition and "8.0b5" archives hold and what is of use: Copland D9 (debug and non-debug) for comparison, Apple's no-debugger fragments, D9's preemptive-call list, MacsBug for Copland; "8.0b5" is Mac OS 8, not Copland | Record 2026-12-20 |
| [Review: The Debugger Link Across All Sources](research/findings/Debugger_Link_Documentation_Review_2026-12-20.md) | What the project's record, Apple's held documents and the D7E1/D9 releases say about the nub-to-host debugger link: no Apple wire documentation exists; D9's debug kernel names the whole nub; leads for the open protocol questions | Record 2026-12-20 |
| [The LLNub Protocol from D9's Named Kernel](research/findings/LLNub_Protocol_From_D9_Kernel_2026-12-20.md) | The target side of the debugger link read from D9's named kernel and checked in D11E4: packet layout (a result word), the 0x044d record field by field, every opcode with its handler, transport errors and retry limits, 57,600 baud 8N1 on the modem port, the no-host wait by design | Record 2026-12-20 |
| [WSS WS-R: First Runs](research/findings/WSS_WS-R_First_Runs_2026-12-20.md) | WS-R, resource fuzzing on file open, on all three builds: two system-killing cases (`'lang'` past F-33's check; compressed resources), four groups of failures, F-35 to F-38 (`'lang'`, resource maps, `'sfnt'`, compressed) | Record 2026-12-20 |
| [QuickTime in D11E4](research/findings/QuickTime_in_D11E4_2026-12-23.md) | The installed QuickTimeLib is a placeholder; the release's "Optional Pieces" hold the complete native one. With it, movies play on all three builds, native and 68K, with sound, also at 32 MB (item L14) | Tried on scratch disks 2026-12-23; not promoted |
| [Modern File Systems: Study](research/findings/Modern_File_Systems_Study_2026-12-21.md) | Desk study with a host test-bed (Fable): how D11E4 mounts volumes (classic HFS on Apple-partitioned disks only), its two plug-in points, each modern format against Copland's file model (HFS+, APFS, FAT, exFAT, NTFS, ext4; MBR and GPT), shipping options, and the boot chain (both loaders read classic HFS only). Nothing run in the emulator; decisions 1 to 10 are the owner's | Study 2026-12-21 |
| [HFS+ System Volume: Plan](research/findings/HFSPlus_System_Volume_Plan_2026-12-21.md) | Plan for Gamma Dev GD2 (GD1 until 2026-12-23): an HFS+ volume inside a small classic HFS wrapper, a project file-system plug-in in front of Apple's HFS plug-in, nine gated stages; nothing built or booted; decisions P2 to P8 are the owner's | Plan 2026-12-21 |
| [Universal Motherboard Expert: Feasibility](research/findings/Universal_Motherboard_Expert_Feasibility_2026-12-20.md) | Desk study (Fable, reviewed): one engine + interrupt-controller back ends + editable board descriptions compiled in; feasible, Beige G3 first, about 4 to 7 weeks; corrects the 2026-12-09 Option D design; New World and G4 out of an expert's reach; decisions U1 to U9 are the owner's |
| [Universal Motherboard Expert: Phase 0](research/findings/Universal_Motherboard_Expert_Phase0_2026-12-20.md) | Evidence step: a new expert file is picked up and the higher version wins (G3 boots); DFM's start contract; the interrupt calls; only `/pci` → `bandit` must stay in the shim; the expert must keep Apple's `grc-` suffix; a possible latent MACE interrupt defect (unnumbered). No finding stops the design |
| [WSS Step 0c: Link Closure](research/findings/WSS_Step0c_Link_Closure_2026-12-20.md) | WS-L: each corpus program's PowerPC imports against the three goldens; the loader's result predicted (all seven loader stops of earlier runs, two word for word), the model and its limits, M3 = 2,483 of 27,153 exports | Record 2026-12-20 |
| [WSS Step 0a: Resource Types Parsed on Open](research/findings/WSS_Step0a_Resource_Types_Parsed_On_Open_2026-12-20.md) | Which resource types D11E4 reads by content when a file is opened (`'lang'`, the map, `'FOND'`/`'FONT'`/`'sfnt'`, compressed data, the Finder's bundle types): the input list for WS-R | Record 2026-12-20 |
| [Crash Log and Power Debugger](research/findings/Crash_Log_and_Power_Debugger_2026-12-18.md) | The crash log (D11E4's debugger hook, a kernel-task logger in the Debugger Switch) and the "Power Debugger" control panel: design, tests on all three builds | Record 2026-12-18 |
| [Chooser Quits Without AppleTalk](research/findings/Chooser_Quits_Without_AppleTalk_2026-12-19.md) | Why the Chooser ends at once on the 7500 and the Beige G3: AppleTalk cannot open in the emulator; fix options | Open, 2026-12-19 |
| [OpenCarbon Proof of Concept](research/findings/OpenCarbon_Proof_of_Concept_2026-12-18.md) | OpenCarbon, a clean-room Carbon library for D11E4 (GM-3 in release 2.0 "Williams", was LT-3): survey, design, tests on all three builds | Record 2026-12-18 |
| [Study C Addendum: Run-Time Nub Switch](research/findings/Study_C_Addendum_Runtime_Nub_Switch_2026-12-18.md) | Task 3.2: switching the nub off at run time, R1–R5 on all three builds; proposal for the owner | Record 2026-12-18 |
| [D11E4 Multitasking Workup](research/findings/Copland_D11E4_Multitasking_Workup.md) | The scheduler, the cooperative layer and preemption feasibility | Record 2026-12-07 |
| [QuickDraw GX and OpenDoc in D11E4](research/findings/GX_and_OpenDoc_in_D11E4_2026-12-19.md) | B4 survey: GX ships as native libraries; OpenDoc is absent (SOM only) | Record 2026-12-19 |
| [Shipped-Code Review Sites Checked Against D11E4](research/findings/BlockStorageServer_Fidelity_Check_2026-12-19.md) | BlockStorageServer: 13 review sites, all faithful copies of D11E4 defects (fix candidates for the owner); `Dec2Str`: MathLib bounds its own output | Findings 2026-12-19 |
| [Power Mac 7100: 53C94 Interrupt Timing](research/findings/PM7100_53C94_Interrupt_Timing_2026-12-19.md) | The emulator raises some SCSI interrupts inside the command write; 10 boots with mouse motion gave no fault | Findings 2026-12-19 |
| [About This Macintosh: Test of the One-Word Fix, and the Options](research/findings/About_This_Macintosh_Options_2026-12-19.md) | One Finder word makes the About box work (unpatched control: nothing); options A, A+, B, C for the owner | Findings 2026-12-19 |
| [Disk-Catalog Hygiene: Start-Block Fields and the `CatalogMoveRename` Lead](research/findings/Disk_Catalog_Hygiene_2026-12-19.md) | hfsutils writes stale start-block fields, the only thing `fsck_hfs` finds wrong with the goldens; the 12-01 rename message came from Finder renames and does not recur | Findings 2026-12-19 |
| [USB-MSC Block Storage Publication](research/findings/USB_MSC_Block_Storage_Publication.md) | USB storage published to Block Storage; open, copy and Put Away on `pmg3dt` and `pm7500` | Record 2026-12-08, updated 2026-12-19 |
| [ProcessServer Request Checks](research/findings/ProcessServer_Request_Checks_2026-12-24.md) | Size and value checks on ProcessServer requests, and who sends what | Record 2026-12-24 |
| [BlockStorageServer D11E4 Rebuild](research/findings/BlockStorageServer_D11E4_Rebuild.md) | Full rebuild for B3 gate G3 | Record 2026-12-06 |
| [D11E4 Image Lineage & End-User Patcher Feasibility](research/findings/Copland_D11E4_Image_Lineage_and_EndUser_Patcher_Feasibility.md) | Every step from the original release to the B3 images | Record 2026-12-01 |
| [F-24 Re-Scope: Native 7.5.5 Exception Semantics](research/findings/F24_Rescope_Native_7.5.5_Exception_Semantics.md) | Re-scope of F-24 and the CST-15 revision | Approved 2026-12-01 |
| [B3 68K Side-by-Side Reference Rationale](research/B3_68K_Side_By_Side_Reference_Rationale.md) | Why the Blue Box is tested against a real 68K machine | Record 2026-12-01 |
| [Sound Request Checks](research/findings/Sound_Request_Checks_2026-12-24.md) | The sound servers check a request before using its fields (in the images from B4 batch 20) | Current |
| [Power Mac Debugger 2.1d13 Host Protocol](research/findings/Power_Mac_Debugger_2.1d13_Host_Protocol.md) | The host side of the D11E4 nub protocol | Reference |
| [Reference Library Review](research/Reference_Library_Review_2026-11-30.md) | The owner's reference syntheses | Reference |

## Architecture and decisions

| Document | What it is | Status |
| --- | --- | --- |
| [Architecture Decision Records](decisions/architecture-decision-records/README.md) | Index of ADR-0001 to ADR-0011 | Current |
| [Architecture Overview](architecture/overview.md) | Components, image pipeline, emulator, guest and test tooling | Current (2026-12-17) |
| [Target Hardware Model & Boot Sequence](architecture/hardware-model.md) | Machines, chipsets, ROMs and boot paths | Current (2026-12-17) |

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
| [Failure ledger to 2026-12-17](archive/testing/B2S_Standardized_Stress_Failure_Ledger_to_2026-12-17.md) | The full ledger before the P3 split (verbatim): every dossier, the stress-test matrix and the B3 native comparison |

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

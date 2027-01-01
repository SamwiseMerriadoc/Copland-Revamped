# ADR-0009 Phase 5: what becomes of each driver-harness check

Written 2026-12-23. It covers the six Python files left in `tests/integration/` (group D of the
[remaining-Python plan](ADR-0009_Remaining_Python_Plan_2026-12-19.md)). Each check gets one of: an Open
Firmware Forth file or lines sent by `cstd`, in-guest C, dropped with a reason, or "goes with
`B2S_Drivers`' USB part" (a new USB family replaces it, so it is not ported).

## Goes with `B2S_Drivers`' USB part

| Check | Harness |
| --- | --- |
| OHCI controller found at `pci1045,c861`, class `0x000C0310`, BAR0 mapped | `run_b2s_ohci_usb_probe.py`, `run_b2s_pm7500_ohci_boot.py` |
| Host-backed USB mass storage image mounted; sector written by the guest persists | `run_b2s_ohci_usb_probe.py`, `run_b2s_pef_ohci_live.py`, `run_b2s_pm7500_ohci_boot.py` |
| `B2S_Drivers.pef` relocated by hand and called from a PowerPC stub over BAR0 | `run_b2s_pef_ohci_live.py` |
| `B2S_Drivers` attached as `driver,AAPL,MacOS,PowerPC`; `DoDriverIO` called; mass storage node published | `run_b2s_ndrv_autoload.py` |

The whole of those four files is USB. The Ethernet (MACE) and flash-block parts of `B2S_Drivers` had no
live check in any of them. The way `run_b2s_ndrv_autoload.py` attaches a driver (eight Open Firmware lines
before the boot words) is what the new USB family's check should send from a Forth file; `cstd` has no
option for an extra Forth file yet.

## The other checks

| Check | Harness | Becomes |
| --- | --- | --- |
| Open Firmware brought up on ttya with a seeded NVRAM | `copland_a2_harness.py` | Dropped: `cstd` and `copland_play` do it (`emusession.c`) |
| `/chaos/control` address reorder, on or off | `copland_a2_harness.py` | Forth, already typed on every run (`bootwords.c`); the "off" side of the comparison is dropped, the question it answered is closed |
| Nub frames parsed, checked and acknowledged | `copland_a2_harness.py` | Dropped: `tllnub.c`, CTest `unit_tllnub` and the `cstd_*` runs |
| No task halt or debug assert during the boot | `run_b2s_pm7500_ohci_boot.py` | Dropped: the CST verdict |
| A desktop picture after 40 s | `run_b2s_pm7500_ohci_boot.py` | Dropped: `cstd` classifies its screenshots |
| The boot volume's catalog is not smaller after the run (and the MDB write counts) | `run_b2s_pm7500_ohci_boot.py`, `copland_a2_harness.py` | **Built 2026-12-23:** `cstd` and `cmprun` run the `hfscheck` comparison (post-run disk against the source image) before a disk can be deleted; a new problem fails the run and keeps the disk. This checks consistency, not the catalog count or the MDB write counts |
| Eight menu-bar menus open without a fault | `run_b2s_gui_menu_app_audit.py` | **`cmprun` recipe `X-MENUS`** (one session, eight pictures). Run 2026-12-23 on all three machines: PASS |
| Seven menu commands (About, AppleTalk, Chooser, Show Clipboard, Show Balloons, Get Info, Find) | `run_b2s_gui_menu_app_audit.py` | **`cmprun` recipe `X-MENUCMD`** (one fresh boot per command). Run 2026-12-23 on all three machines: six commands pass, Find fails with a Stop alert |
| Six native programs start (GXSlidemaster, Sounds & Monitors in place of the retired MonitorsCP, StartupOpenTptATBC, Chooser, AppleTalk Setup, PDDMaker GX) | `run_b2s_gui_menu_app_audit.py` | **In-guest C: `tests/launch_probe/` (the pattern)** for the five programs, which passed on all three machines on 2026-12-23. PDDMaker GX is a desktop printer and not a program (launched as a file its driver asserted), so it is the `cmprun` recipe `X-PDD` |

## The pattern (`tests/launch_probe/`)

A check written as in-guest C replaces `cst_suite.c` in the CST runtime, as `tests/hw_probe/` does: one
`.c` file with its test table, one manifest, a build script and a run script that hands the program to
`cstd --runner`. The golden image and the CST runner are not touched. The host reads the `[CST] LPR-0n`
lines, task exceptions and asserts as for any CST run, and judges the run against the tests that ran.

Differences from the Python check: the programs are started with `LaunchApplication` and not by Finder
selection and Command-O; all five run in one boot and stay open, where the audit booted once per program; a
program counts as started if the Process Manager lists it after 10 s.

## Order

1. Done 2026-12-23: the launch probe passed on all three machines; `X-MENUS` and `X-MENUCMD` ran on all three (above).
2. Look into the Stop alert of Find, and run `cmprun --scenario X-PDD` on the three Copland machines.
3. Remove the six files; `copland_a2_harness.py` goes last.

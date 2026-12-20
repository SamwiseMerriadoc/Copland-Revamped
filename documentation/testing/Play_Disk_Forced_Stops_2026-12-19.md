# Play Disks After Forced Stops (2026-12-19)

| Field | Value |
| --- | --- |
| Status | **Five forced stops in a row did no damage.** Each next boot reached the desktop; Apple's `fsck_hfs` found nothing new after any of them. Copland clears the volume's "unmounted cleanly" bit when it mounts the disk and never sets it again, not even after a proper Shut Down, and it does not check the disk at start. |
| Author | Claude |
| Asked by | End-user stability plan (2026-12-16) §3.6; B4 list row 4.5 |
| Machine | `pm7500`, one play disk (a scratch copy of the golden, SHA-256 prefix `02ecfbb1`) carried from boot to boot |

## 1. Method

- The harness boots a copy of the disk it is given (`<run>/scratch.img`). After each forced stop that copy, the disk as the stop left it, became the next boot's disk (`build/b4_defects_20261219/hardstop/hardstop.sh`, scratch).
- Each cycle: boot to the desktop, open `Copland HD ▸ Mac OS 8 Applications`, wait 10 s, then `SIGKILL` the emulator. Nothing is flushed or unmounted.
- Between cycles, read only: the volume header's attribute word (`drAtrb`; bit 8 means "unmounted cleanly"), and `fsck.hfs -n -f` on the HFS partition cut out of the disk (`dd skip=128 count=524160`).
- The golden itself already draws 487 complaints from `fsck_hfs`, all "Reserved fields in the catalog record have incorrect data" (stale start-block fields written by hfsutils; see [Disk-Catalog Hygiene](../research/findings/Disk_Catalog_Hygiene_2026-12-19.md)). Anything beyond those would be damage.

## 2. Results (`VERIFIED`)

| Check | Run (`build/ppc_testers_20261218/drive_runs/`) | Boot | Unmounted cleanly | `fsck_hfs` beyond the 487 known lines |
| --- | --- | --- | --- | --- |
| Start (golden copy) | — | — | yes | none |
| Cycle 1, then kill | `20261219_173200_hardstop_1` | desktop, no fatal event | **no** | none |
| Cycle 2, then kill | `20261219_173358_hardstop_2` | desktop, no fatal event | no | none |
| Cycle 3, then kill | `20261219_173556_hardstop_3` | desktop, no fatal event | no | none |
| Cycle 4, then kill | `20261219_173754_hardstop_4` | desktop, no fatal event | no | none |
| Cycle 5, then kill | `20261219_173951_hardstop_5` | desktop, no fatal event | no | none |
| Cycle 6 (boot only) | `20261219_174149_hardstop_6` | desktop, no fatal event | — | — |
| Separate disk (golden copy): boot, then **Piedmont ▸ Shut Down** | `20261219_180544_shutdown_pm7500` | desktop; Shut Down powered the machine off through Cuda ("Cuda: system shutdown", 96.4 s) | **no** | none |

- Every forced stop left the "unmounted cleanly" bit clear, and so did the proper Shut Down: Copland clears the bit when it mounts the volume and does not set it again when it shuts down. The volume's modify date (`drLsMod`) also stayed at the golden's value through all six boots and the Shut Down. (One earlier disk, the template test's first boot, kept the bit set after its run was stopped; why is `UNKNOWN`.)
- So the bit cannot tell a forced stop from a clean Shut Down on a Copland disk. Another Mac OS reading the disk (a BlueSCSI image taken to System 7.5.5, for example) would treat every Copland disk as not shut down properly (`HYPOTHESIS`; not tried).
- At the next start Copland showed no alert and ran no check: the desktop came up as usual (screenshot `00_booted.png` of cycle 5).
- The forced stops came at a quiet moment (10 s after opening a folder). A stop in the middle of a write was not tried.

## 3. What this means for play mode

On this evidence, `copland_play` does not need a last-good copy or a repair step for ordinary forced stops. Because Copland never checks a disk marked "not unmounted cleanly", damage from a stop during a write would go unnoticed. A host-side check before each play session (the cut-out and `fsck_hfs` run above: 1.9 s on this host, exit status 8 for the golden's known complaints, so it would need to compare against the known list) would catch it; that is an option for the owner, not a need shown here.

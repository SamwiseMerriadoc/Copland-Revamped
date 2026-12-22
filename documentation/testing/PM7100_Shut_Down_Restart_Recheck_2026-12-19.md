# Power Mac 7100: Shut Down, Restart and AppleTalk Setup Rechecked (2026-12-19)

| Field | Value |
| --- | --- |
| Document ID | `PM7100-SHUTDOWN-RECHECK-2026-12-19` |
| Date | 2026-12-19 |
| Requested by | B4 remaining-work list, row 4.3 (end-user stability item 3.5); worked under the owner's order of 2026-12-19 ("3, 2, 1, 5, 4") |
| Machines | `pm7100` (Power Mac 7100/80, ROM `9B7A3AAD`, 128 MB of SIMMs as two 64 MB banks plus 8 MB on the board); `pm7500` for comparison |
| Images | Scratch copies of the current `pm7100` golden (`db42664a…`) and of the 2026-12-15 golden (`c617c994…`, from `build/fallback_2026-12-16/pm7100_pre_3.1_rebuild/`). Goldens untouched |
| Status | Findings only. Nothing changed in shipped code, no failure numbered |
| Later result | 2026-12-22: the Restart finding is [F-46](../failures/F-46_pm7100-second-start.md) (see section 4) |

## 1. Summary

The 2026-12-15 menu-bar sweep ([Menu_Bar_Sweep_2026-12-15.md](Menu_Bar_Sweep_2026-12-15.md)) recorded three
`pm7100` problems. Today's recheck:

| 2026-12-15 observation | 2026-12-19 result |
| --- | --- |
| Shut Down hangs (seen with nothing on serial) | **Not reproduced.** Shut Down powered the machine off in all four configurations tried: both images, with the serial port on a socket and on DingusPPC's null backend (`VERIFIED`). Why it hung on 12-15 is `UNKNOWN`. |
| Restart hangs | **Not reproduced as a hang.** The machine resets: Cuda's restart reaches DingusPPC, which rebuilds the machine. The 7100 ROM then shows the "no startup disk" icon (a floppy with a question mark) and does not boot (`VERIFIED`, one run). Cause `UNKNOWN`. |
| AppleTalk Setup's window stays blank | **Not reproduced.** The window draws in full ("Connect Via: Printer Port") at 20 s and at 45 s (`VERIFIED`, one run). |

The sweep's hypothesis that DingusPPC's PDM model does not handle Cuda's reset and power-off commands is `DISPROVEN`:
both are handled ("Cuda: system shutdown" in every Shut Down run; a machine rebuild after Restart).

## 2. Shut Down matrix

Every run booted the image to the desktop, chose **Piedmont ▸ Shut Down**, and waited 60 seconds.

| Run (`build/ppc_testers_20261218/drive_runs/`) | Image | Serial port | Result |
| --- | --- | --- | --- |
| `20261219_180958_shutdown_dbg_pm7100` | current `db42664a…` | socket, harness answers | Powered off ("Cuda: system shutdown" at 91.4 s) |
| `20261219_182650_sd_old_pm7100` | 12-15 `c617c994…` | socket, harness answers | Powered off (83.6 s) |
| `20261219_183118_nohost_sd_pm7100` | current | socket, every host reply dropped from before the click | Powered off (83.6 s) |
| `20261219_184458_nullser_sd_pm7100` | current | null backend (as in the 12-15 run) | Powered off (92.0 s) |
| `20261219_184825_nullser_old_pm7100` | 12-15 | null backend | Powered off (78.7 s) |

- In the "replies dropped" run, a logging wrapper recorded every byte the guest sent on the serial socket. **The guest
  sent nothing** during boot or Shut Down. The logger was checked on a socket pair first. So the debugger nub plays no
  part in a normal Shut Down.
- The 12-15 hang run (`c1d_pm7100_152530`, from the 12-15 archive) differs from these runs only in how input was
  driven (its own pointer walker and a liveness probe that opens the Apple menu first) and in timing: it chose
  Shut Down about four minutes after launch, against about 1.5 minutes here. Its RAM banks, ROM, serial backend and
  image are covered by the matrix. Whether either difference matters is `UNKNOWN`.
- Run `20261219_183430_nullser_sd_pm7100` is `INVALID`: the wrapper failed before the boot finished (a socket path
  too long), and its emulator was stopped by PID.

## 3. Restart

| Run | Machine | Result |
| --- | --- | --- |
| `20261219_181324_restart_dbg_pm7100` | `pm7100`, current image | DingusPPC logs "Restarting..." and rebuilds the machine at 83.6 s. The ROM runs (SCSI bus reset, MACE reset), then shows the "no startup disk" icon at 45 s and at 65 s. No nub events. |
| `20261219_182054_restart_pm7500` | `pm7500`, current image | The machine is rebuilt at 88 s and the display never comes back. The emulator re-creates its serial socket (`socket listen`), and nothing connects to it again (`socket accept` appears only once, at first start). The harness types the Open Firmware boot words only once, like play mode (see the 12-15 sweep). Harness limitation (`STRONGLY SUPPORTED`), not a guest result. |

- The `pm7100` PRAM file saved at the restart is identical to the one saved after a clean Shut Down. Neither has a
  default startup device set (bytes `0x78`–`0x7B` are zero). PRAM gives no lead.
- DingusPPC registers its settings, including the disk image path, once at program start and keeps them across the
  rebuild (`main.cpp`, `machinefactory.cpp`). A lost disk setting is therefore not the explanation.

## 4. What this leaves

- **Shut Down:** nothing to fix on the evidence. If the hang is seen again, the run should keep the emulator's
  debugger reachable (the scratch wrapper `drive_server_dbg.py`) so the halted code can be dumped and identified.
- **Restart on the 7100:** the machine does not boot again after a guest Restart. Whether this is DingusPPC's rebuild
  of the PDM machine or something Copland leaves behind is `UNKNOWN`. For an end user it means Restart ends the
  session on a 7100; Shut Down and a fresh start work. Digging further is the owner's call.
  **Answered on 2026-12-22 ([F-46](../failures/F-46_pm7100-second-start.md)):** Copland leaves it behind. The Finder
  erases the start folder number that the 7100's ROM reads, so every second start fails, and a Restart is one. On the
  batch-10 image the same menu command ends at the same icon (`20261222_145759_cmp_20261222_145759_restart_b10control`);
  with F-46's fix the Finder comes back (`20261222_144755_cmp_20261222_144755_restart_b11`). That the run of 2026-12-19
  failed for this reason is `STRONGLY SUPPORTED`: its disk's folder numbers were not read.
- **AppleTalk Setup:** nothing to do.

## 5. Scratch tools

Kept in `build/ppc_testers_20261218/` (git-ignored, not shipped):

- `drive_server_dbg.py`: the emulator's stdin becomes a FIFO, so its built-in debugger can be used after `SIGTERM`.
- `drive_server_serlog.py`: logs every byte the guest sends on the serial socket. With `NOHOST=1`, it drops every
  host reply once the file `nohost.on` exists.
- `drive_server_nullser.py`: starts the emulator with the serial port on the null backend, and gives the harness a
  dummy socket to connect to (`pm7100` only).

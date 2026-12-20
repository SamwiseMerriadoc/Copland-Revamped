# Power Mac 7100: 53C94 Interrupt Timing (2026-12-19)

| Field | Value |
| --- | --- |
| Status | **Lead not reproduced.** The emulator does raise some 53C94 interrupts inside the register write that starts the command (`VERIFIED`, source), but 10 boots with continuous mouse motion during disk activity gave no fault (0 of 10). No emulator change proposed. |
| Author | Claude |
| Asked by | End-user stability plan (2026-12-16) §3.8; B4 list row 4.7 |
| Lead | From an external project's notes (kept local, not in this repository): Copland's 53C94 driver re-reads a request pointer two instructions after testing it; an interrupt that arrives at once can clear it in between, faulting at DAR `0xC`; host mouse motion could make it more likely. Our own runs had never recorded such a fault. |

## 1. When the emulator raises the 53C94 interrupt (`VERIFIED`, source)

DingusPPC as patched for Copland (`devices/common/scsi/sc53c94.cpp`, `devices/ioctrl/amic.cpp`, source tree at `8dcac6fb`):

| Command written to the command register | When `INTR` rises |
| --- | --- |
| Select (with or without ATN, with ATN and stop) | Later: the sequencer steps through bus-free, arbitration and selection on timers of 0.8–2.4 µs each |
| Transfer Information, programmed I/O, data or message phase | **Inside the register write**: the bytes move and `XFER_END` sets the interrupt before the store instruction completes |
| Transfer Information with DMA, when the AMIC DMA channel is already running | **Inside the register write**: `xfer_retry()` moves the whole transfer at once, then `XFER_END` |
| Initiator Command Complete Steps | **Inside the register write** (status and message bytes, then `CMD_COMPLETE`) |
| Reset (when not disabled), invalid command | Inside the register write |

On the 7100 the AMIC passes the chip's interrupt on through its pseudo-VIA2 (`ack_via2_int`), and `ppc_assert_int()` takes the external interrupt at the next instruction when `MSR[EE]` is set. A real 53C94 needs at least the bus handshakes for the bytes it moves, so on hardware these interrupts arrive microseconds later. The emulator's timing is therefore not the hardware's, as the lead says.

On the Copland side, D11E4's driver for this machine is `Mac OS Folder:Hardware Support:SCSIPDM53c94Plugin` (data fork SHA-256 `828e512166b078de…`). Its primary interrupt handler, `HardwareInterruptService` (code `+0x3358`), only tests the chip's interrupt bit, records time and queues a secondary interrupt handler; it does not complete requests itself. Whether that secondary handler can run between the test and the re-read in the lead depends on the level `HardwareStartRequest` (`+0x3578`) runs at. That was not traced (`UNKNOWN`).

## 2. Test: 10 boots with continuous mouse motion (`VERIFIED`)

- **Machine and image:** `pm7100`, each boot from a fresh scratch copy of the 7100 golden (`copland_b3_piedmont_256mb_pm7100.img`, never opened in place). One emulator at a time, memory gate held.
- **Motion:** from the moment the emulator started until the desktop was up, the mouse moved by ±15/±9 pixels every 30 ms (`xdotool mousemove_relative`). Booting is the disk-heavy part.
- **Disk activity after boot:** the driver opened `Copland HD ▸ Mac OS Folder ▸ Extensions` (motion paused, since clicks seek the cursor). Then 30 s more motion.
- **Result:** every boot reached the desktop and opened the folder. No fatal event (`0x044c`/`0x044d`) and no page fault in any of the 10. Six boots logged a non-fatal assert, `exception_GlobalMouseHandler_FindWindow_Fail` (`DefaultWindowEventHandlers.c` lines 182 and 238), which shows the motion was reaching Copland's mouse handler.

| Boot | Run (`build/ppc_testers_20261218/drive_runs/`) | Fatal events | Mouse asserts |
| --- | --- | --- | --- |
| 1 | `20261219_165514_m71_wiggle_1` | 0 | 3 |
| 2 | `20261219_165800_m71_wiggle_2` | 0 | 3 |
| 3 | `20261219_170025_m71_wiggle_3` | 0 | 0 |
| 4 | `20261219_170308_m71_wiggle_4` | 0 | 0 |
| 5 | `20261219_170530_m71_wiggle_5` | 0 | 3 |
| 6 | `20261219_170838_m71_wiggle_6` | 0 | 3 |
| 7 | `20261219_171112_m71_wiggle_7` | 0 | 0 |
| 8 | `20261219_171337_m71_wiggle_8` | 0 | 0 |
| 9 | `20261219_171602_m71_wiggle_9` | 0 | 3 |
| 10 | `20261219_171824_m71_wiggle_10` | 0 | 3 |

## 3. Conclusion

The emulator's instant interrupts are real, but the fault the lead describes did not appear in 10 boots under the conditions most likely to cause it. The lead stays a `HYPOTHESIS` for us. Delaying the interrupt in the DingusPPC patch would make the emulator closer to hardware, but with no failure to fix it would be an unmotivated change to every machine's SCSI timing; it is left as an option for the owner if the fault is ever seen.

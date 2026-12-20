# Finder Menu-Bar Sweep and No-Host Freeze Study (2026-12-15)

| Field | Value |
| --- | --- |
| Document ID | `MENU-SWEEP-2026-12-15` |
| Date | 2026-12-15 |
| Requested by | Owner, 2026-12-15 ~14:20 EST: "run a test by clicking through each menu item on the menu bar" |
| Machines | `pm7100` (Power Mac 7100/80, ROM `9B7A3AAD`, 128 MB) and `pm7500` (Power Mac 7500, ROM `9630C68B`, 128 MB). `pmg3dt` was not swept: its play mode does not boot (open defect, see the development log for 2026-12-15). |
| Operating system | Copland D11E4, Beta B3 "Piedmont" goldens (fresh copies; goldens untouched) |
| Status | Findings only. **No fixes made and no failure numbers assigned**; numbering is the owner's call. The `pm7100` Shut Down, Restart and AppleTalk Setup results were rechecked on 2026-12-19: [PM7100_Shut_Down_Restart_Recheck_2026-12-19.md](PM7100_Shut_Down_Restart_Recheck_2026-12-19.md). |

## 1. Executive summary

- Most Finder menu items work on both machines.
- Three problems turned up:
  1. **Two menu actions raise Copland debug asserts.**
     - Application menu ▸ **SystemProcess** raises `Assertion failed # CommandTable.cp: 894` on both machines.
     - **Closing the Chooser** raises `Assertion failed # AbstractApplication.cp: 1219` (logged on `pm7500`).
     - With the debugger-nub responder attached (`copland_play`), the assert is continued and the system carries on.
     - **With nothing on the serial port, the whole machine freezes** (VERIFIED on `pm7100`, twice).
     - At the freeze, the CPU is polling the serial line in the kernel's low-level debugger nub (`LLNubDriver_WaitForByte`).
     - This is the freeze the owner hit at 14:18 by choosing SystemProcess.
  2. **Restart and Shut Down hang `pm7100`.**
     - The Piedmont menu title stays highlighted and the machine neither resets nor powers off.
     - No nub event is logged.
     - Cause UNKNOWN.
  3. **On `pm7100`, the AppleTalk Setup window's contents never draw.** On `pm7500` it draws correctly ("Connect Via: Printer Port").
- On `pm7500`, Restart does reset the machine: Open Firmware re-probes PCI. The screen then stays black, because play mode types the Open Firmware boot words only once per session. That is a play-mode limitation, not a guest defect (STRONGLY SUPPORTED).
- For the debugger-free play mode (Study C), the first finding has the most weight. Any Copland assert, not only these two, freezes a machine that has no host on serial.

## 2. Method

- Runs were made on hidden X displays. The owner's desktop was not used.
- **Nub responder attached:**
  - `copland_play --machine <m> --fresh` under the memory gate (`systemd-run --user --scope -p MemoryMax=3G`).
  - Runs: `build/scratch_studyc/sweep_pm7100_142128/` and `sweep_pm7500_150055/`.
- **Nothing on serial:**
  - DingusPPC started directly with no `--serial_backend`, so its default is `null` (Study C1).
  - Its stdin was a FIFO, so the built-in debugger could be driven after SIGTERM (`regs`).
  - Runs: `build/scratch_studyc/c1b_pm7100_145528/`, `c1c_pm7100_151953/` and `c1d_pm7100_152530/`.
- **Input:**
  - ADB mouse input is relative. The cursor was pinned at 0,0 and then walked in 2-pixel steps.
  - Copland's menus are sticky: click the title, then click the item.
- **Liveness probe after every item:**
  - Click the desktop, click the Apple menu, and compare the crop against a known-good frame (ImageMagick AE).
  - Cursor movement alone is not used as a test, because the cursor keeps moving while the menu system is stuck.

## 3. Finder menus and results

Every row is VERIFIED from screenshots plus the probe, unless marked otherwise.

| Menu ▸ item | pm7100 | pm7500 |
| --- | --- | --- |
| Apple ▸ About This Macintosh… | Disabled (cause known: Strata item 4) | Disabled |
| Apple ▸ AppleTalk Setup | Opens, but **the window stays blank** | Opens and draws correctly |
| Apple ▸ Chooser (open) | Opens; GX drivers listed | Opens; logs `PrintfMsg` "NB TeardownATConfig - gConfigor is not NULL" (AppleTalk Setup was running) |
| Chooser closed (File ▸ Close or Cmd-W) | With responder: "NB TeardownATConfig…" logged, system carries on. **With no host: whole machine freezes** in `LLNubDriver_WaitForByte` | **Assert `AbstractApplication.cp: 1219`**, continued by the responder |
| File ▸ New ▸ Folder | Works | Works |
| File ▸ Label ▸ | Opens (all colours disabled with nothing selected) | not exercised |
| File ▸ Find… | Stop alert: "Find is disabled because it is not scheduled to appear in DR1…". Apple's own gate, not a defect. Escape does not dismiss it; OK does. | Same |
| File ▸ Page Setup… / Print Desktop… | GX dialogs open; Cancel works | Same |
| Edit ▸ Select All / Show Clipboard / Finder Preferences… | Work. Escape does not close the Clipboard or Preferences windows; Cmd-W does. | Select All works |
| View ▸ as Icons / as Small Icons / as Buttons | Work | Work |
| View ▸ Clean Up Desktop ▸ by Grid | Works (the icons blank briefly, then redraw) | Works |
| Piedmont ▸ Eject Disk | Correct alert: the startup disk cannot be removed | Same |
| **Piedmont ▸ Restart** | **Hang**: the title stays highlighted, the cursor freezes, no reset in more than 3 minutes, no nub event | Machine resets (OF PCI re-probe logged); then a black screen because play mode does not re-type the boot words |
| **Piedmont ▸ Shut Down** | **Hang** (no host): the title stays highlighted, no power-off in 90 s; PC `C0306404` (outside KernelCore, fragment UNKNOWN) | not run |
| Keyboard ▸ About Keyboard Menu… | No window seen within 6 s; system responsive | Same |
| Keyboard ▸ English-US / Japanese (Kotoeri) | Both switch; the Kotoeri palette appears | Same |
| Help ▸ Show Balloons / Experts / Tips | All disabled | All disabled |
| **Application menu ▸ SystemProcess** | **Assert `CommandTable.cp: 894`**. With the responder: continued. **With no host: whole machine freezes** (owner 14:18; reproduced 14:59) | **Assert `CommandTable.cp: 894`**, continued by the responder |
| Application menu ▸ Finder / other program | Switches the front program | Same |
| AppleTalk Setup ▸ File ▸ Quit | Quits cleanly | not exercised |

## 4. The no-host freeze (VERIFIED)

KernelCore (D11E4, SHA-256 prefix `c254b84dc28ff712`) loads with its code section at runtime address `0xC0002000`.

**How the base was established.** The traceback name `SynchronizeNubDriverIO` sits at code offset `0x6B02`, and the debugger dump shows its bytes at `C0008B02`. Ghidra address = runtime − `0xC0002000` + `0x10000000`.

| Run | Trigger | PC | LR / CTR | Function |
| --- | --- | --- | --- | --- |
| Owner, 14:18 | SystemProcess | `C0055BD8` | — | `LLNubDriver_WaitForByte+0x40` |
| `c1b_pm7100_145528` | SystemProcess | `C0008AEC` (`blr` of `SynchronizeNubDriverIO`) | LR `C0055BE4` = `LLNubDriver_WaitForByte+0x4C`; CTR `C00461C4` = `LLNubIOPrimitives::WaitForByte` | the nub's serial wait loop |
| `c1c_pm7100_151953` | Closing the Chooser | `C0055C08` = `LLNubDriver_WaitForByte+0x70` | LR `C0055BE4`; CTR `C00461C4` | the same loop |

Reading of the code (STRONGLY SUPPORTED, from the static work for Study C):

- The debugger nub is always enabled at boot (`InitLLNubExceptionHandling`).
- A `tw` assert trap enters it.
- `TNubPacket::WaitForRequest` times out, but `LLNubMain` retries forever.

With no host to answer, the machine never leaves the nub. The responder in `copland_play` and the CST harness acknowledges and continues, which is why these asserts were invisible in every harness run.

**Consequence for Study C (debugger-free play).** Removing the host is not enough on its own. Any D11E4 assert reached during normal use stops the machine dead. The switch options in the Study C interim note are the candidate remedies:

- (a) a `KernelDebugUtil` 'LNUB' call to turn the nub off;
- (b) neutralise the assert traps;
- (c) let `LLNubMain` continue after a timeout.

All three are owner decisions.

## 5. Open questions (UNKNOWN)

- Why Restart and Shut Down hang on `pm7100`.
  - HYPOTHESIS: the Cuda reset and power-off commands are not handled by DingusPPC's PDM machine model.
  - The `pm7500` (Cuda on a TNT board) does reset.
- Which fragment holds `C0306404`.
- Why the AppleTalk Setup window is blank on `pm7100` only.
- Whether "NB TeardownATConfig…" (a `PrintfMsg`, not an assert) blocks without a host. On the no-host `pm7100` run, opening the Chooser did not freeze; closing it did.
- `pmg3dt` not swept (play-mode defect).

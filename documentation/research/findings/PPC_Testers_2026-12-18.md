# PPC Testers: Native PowerPC Programs on D11E4

| Field | Value |
| --- | --- |
| Document ID | `PPC-TESTERS-2026-12-18` |
| Date | 2026-12-18 |
| Requested by | Owner: install the archived PPC-only programs in "PPC Testers" on all three test images and monitor the results; glean useful programs from the internal Apple SDK and the Mac OS 9 install image |
| Machines | `pm7500`, `pmg3dt`, `pm7100` |
| Images | Scratch copies of the golden images with a `PPC Testers` folder added. The goldens are unchanged. No Apple, Adobe, Aladdin, Microsoft or Netscape file and no downloaded program is committed. |
| Scratch | `build/ppc_testers_20261218/` (git-ignored): runners, driver, images and run folders |
| Runner | `run_ppc.py`: open each program by path, screenshot at launch and +10 s, Return, quit, then an OCR probe (Finder in front, Apple menu opens and closes). A program that fails the probe triggers a reboot before the next one. |

## 1. Launch results (batch 2, OCR probe)

pm7500 run `20261218_131259_pm7500_batch2`, pmg3dt run `20261218_133943_pmg3dt_batch2`, pm7100 run `20261218_140441_pm7100_batch2`.
The three machines show the same screens program for program (VERIFIED, contact sheets), with one exception: Disk Copy 6 on pm7100.

| Program | Result | Evidence |
| --- | --- | --- |
| Graphing Calculator (1993) | Starts; its window and menus work | +10 s screenshot |
| Graphing Calculator (2001) | Starts; recommends QuickDraw 3D | its own alert |
| Disk Copy 6 (6.3.3) | pm7500, pmg3dt: starts and shows its licence, after warnings "Evil client is changing a dialog item type on the fly" / "Item 6 … invalid item type (12). Crash imminent." and a `ContextG…` port assert. **pm7100: crashes** at launch: "Unhandled task exception at 0x55DA9A48, task 'ddsk', type kExcludedMemoryException (0x300, data access)"; alert −2,418; the system survives. 3 of 3 on pm7100 (runs `140441_pm7100_batch2` at 0x55DA9A48, `152710_pm7100_dcrepeat` at 0x55D7BA48, and session `183817_eureal2_pm7100` on an end-user image at 0x55DA6A48, §7); cause UNKNOWN | debug messages, screenshots |
| HyperCard Player | Starts; Home stack | its own window |
| Netscape Communicator 4 | Starts; New Profile wizard, page 1 of 10 | its own window |
| Outlook Express 5 | Starts, then stops: "requires Mac OS 8.1" | its own alert |
| StuffIt Expander 6, DropStuff 6 | Do not load: `CarbonLib` missing (−2804) | loader message; see the Carbon proof of concept |
| WorldText | Does not load: `ATSUnicodeLib` missing (−2804) | loader message |
| WhatRoute 1.7 | Does not load: `OTInetClientLib` missing (−2804) | loader message |
| Sherlock 2 | Does not load: `AppearanceLib` missing (−2804) | loader message |
| Apple Printer Utility | Batch 2 INVALID (type-to-select opened its Read Me). Re-run with the program renamed (`fix2` runs `145207_pm7500`, `150016_pmg3dt`, `150819_pm7100`): the program itself is selected and opened, and the **system crashes the same way as with the Read Me** (§3), 3 of 3 | screenshots, debug messages |
| Internet Explorer 5.1.7 | Batch 2 INVALID (opened an item in the next folder). Re-run with the folder renamed (same `fix2` runs): does not load, −2804 "Can't load OTInetClientLib, from RadioStream, from MacIE (Release)", 3 of 3 | loader message |
| Internet Explorer 5.1.7 + Mac OS 9 `OTInetClientLib` | pm7500, run `20261218_152431_pm7500_ieos9a`: gets past `OTInetClientLib`, then −2807 "Can't resolve NewGestaltValue from InterfaceLib". **D11E4's `InterfaceLib` lacks `NewGestaltValue`** (System 7.5 Gestalt call; VERIFIED in the export survey) | loader message |

The loader names only the first library it cannot find. §2 lists everything each program needs.

## 2. Mac OS 9.2.1 libraries for the missing ones

Owner: "Try the Mac OS 9 libraries for the missing ones."

All missing libraries are on the owner's Mac OS 9.2.1 CD: `OTInetClientLib` in the `Open Transport` file, the
rest as members of the `System` file's `cfrg`. Carved with `os9libs.py` / `os9deps.py` (scratch), packaged one
library per file with `mkcfmapp --library`, installed in `System Libraries` on scratch images only.

Static closure (VERIFIED, from the binaries against the 664 D11E4 fragments' exports):

| Program | Needs from Mac OS 9 | Still missing after that (required imports) |
| --- | --- | --- |
| WhatRoute | `OTInetClientLib` (4,576 B; resolves fully against D11E4) | `OTClientUtilLib:OTExitPatchPriv` |
| Sherlock 2 | `AppearanceLib`, `ControlsLib`, `WindowsLib`, `MacDialogsLib`, `ToolboxUtils`, `IconServicesLib` + 20 more OS 9 fragments | `InterfaceLib:PBXGetVolInfoSync`; the OS 9 fragments need `PrivateInterfaceLib` calls D11E4 lacks |
| WorldText | `ATSUnicodeLib`, `Textension`, `NavigationLib` + the same Toolbox set | `InterfaceLib:OpenADefaultComponent`, `Languages:LNGLanguageToScript`, `UnicodeConverter:ConvertFromUnicodeToText`; the OS 9 font fragments need newer `FontObjects`/`LayoutCore` calls |

Runs (one per program per machine; the machine stayed up every time; each run also logged the usual `Errors.c` line 112 assert):

| Image | Runs | Loader result on all three machines (VERIFIED, on-screen loader message) |
| --- | --- | --- |
| `os9a` (+ `OTInetClientLib`) | `143145_pm7500_os9a`, `143423_pmg3dt_os9a`, `143659_pm7100_os9a` | WhatRoute gets past `OTInetClientLib`, then error −2807: "Can't resolve OTExitPatchPriv from OTClientUtilLib", as predicted |
| `os9b` (+ 27 libraries) | `143931_pm7500_os9b`, `144346_pmg3dt_os9b`, `144758_pm7100_os9b` | WorldText: −2804 "Can't load QuickdrawLib, from NQD, from WindowsLib". Sherlock 2: −2804 "Can't load QuickdrawLib, from NQD, from AppearanceLib". Both as predicted: Mac OS 9's Toolbox libraries sit on Mac OS 9's own QuickDraw (`NQD` → `QuickdrawLib`, `NQDResidentCursor`), which is in no separate file on the CD and has no D11E4 counterpart |

**Conclusion (VERIFIED):** Mac OS 9.2.1's libraries do not make these three programs load on D11E4. WhatRoute is one call short
(`OTExitPatchPriv`), but this D11E4 build has no TCP/IP stack, so it could not trace a route even if it loaded. Sherlock 2
and WorldText need the Mac OS 8–9 Toolbox (Appearance Manager generation), which cannot be borrowed from Mac OS 9 without
its QuickDraw. Running them would take a compatibility layer of our own, of the same kind as the Carbon proof of concept
(roadmap decision for the owner; not started).

## 3. Apple Printer Utility-PPC: system crash

Opening "Apple Printer Utility Read Me" (SimpleText read-only, `ttro/ttxt`) ended with a CoreResources panic
("Unhandled Exception in TCoreServer::HandleRequest", `TCoreServer.cp` line 359), then a stack overflow in the
`MACS` task, `DeviceManagerServer.c` line 1111 and "Page fault at unsuitable execution level". Seen 5 of 5 times in the launch batches (pm7500 and pmg3dt in batches 1 and 2, pm7100 in batch 2) and 3 of 3 on a
fresh boot as the first item opened (`fix2` runs). **Opening the program "Apple Printer Utility-PPC" ends the same way**
(3 of 3, same messages, same counts). Each time the Finder stays in front with its File menu title highlighted.
Resource forks checked (VERIFIED): no compressed resources in either file; the program has two `BNDL` and three `FREF`
resources, `kind` and `open` resources. Isolation on pm7500, run `20261218_151728_pm7500_rmtest` (one boot, the crash run last):

| Opened | Result |
| --- | --- |
| WhatRoute's README (`TEXT/ttxt`, SimpleText absent) | Normal Finder alert: "could not be opened, because the application program that created it could not be found"; no crash |
| The Read Me, moved alone to another folder | The same normal alert; no crash |
| The program, alone in its folder | **Crash**, same messages as before |

**VERIFIED:** the trigger is the program file "Apple Printer Utility-PPC"; the Read Me only crashed the system while
it shared a folder with the program. **HYPOTHESIS:** when the Finder opens anything in that folder it reads the
program's bundle resources through CoreResources, and one of them makes the resource server fault. Next step:
remove resource types from a copy of the program until the crash stops.

## 4. Installer pass

Interactive driver (`drive_server.py`, scratch), one fresh copy of the installer image per session, screenshot
archiving off. Installer images: A = Photoshop 4.0.1 (23 install-disk folders), QuickTime 2.5, Netscape 7.02,
QuickTime 5.0.5; B = Photoshop 5.0, Photoshop 5.0.2 Update. The Photoshop 4.0.1 serial was never needed: every
installer stopped before its personalization screen, so it was not typed anywhere.

pm7500 (interactive; runs under `drive_runs/20261218_15*`):

| Installer | Kind | Result |
| --- | --- | --- |
| Photoshop 4.0.1 | Installer VISE (`VIS3`) | Splash and Easy Install screens work. **Asks for a volume named "Program Disk"**; moving every disk's files next to the installer (image A2) does not satisfy it (VERIFIED, 2 runs). After **Skip** it shows "restart recommended … Continue to automatically quit all other running applications"; **Continue → crash**: "Unhandled task exception at 0xC007A2F0, task 'VIS3', type kExcludedMemoryException", alert −2,418; the Finder survives. 2 of 2 |
| Photoshop 5.0.2 Update | Installer VISE | Licence and update screens work; its "No other applications can be running … Continue" → **the same crash at the same address 0xC007A2F0**, task `VIS3` (kUnmappedMemoryException). 1 of 1 |
| Photoshop 5.0 | Installer VISE (upgrade) | Runs; its ownership check searches the disk and finds no Photoshop 4.0.1 or earlier ("Verification Error"), as expected after the 4.0.1 failure. After Quit, **its dialog stays drawn on the desktop** (not repainted) |
| QuickTime 2.5 | Apple Installer 4.0 (`kajr`, 1994) | "Mixed Mode fatal error: bad calling convention, E->N", "0xABF9/0x0 is unimplemented", then **"SysError (-2526) not yet implemented" about 36 times a second**; the menu bar goes blank and the session is lost. 2 of 2 (the script, and the Installer opened directly by mistake, disclosed) |
| QuickTime 5.0.5 | Self-mounting image (`.smi`) | Shows "Mounting "QuickTime Installer"…", then the **same Mixed Mode fatal error E->N**, "0xA88F/0x40 is turned off" and the same SysError (−2526) flood. 1 of 1 |
| Netscape 7.02 | Native PPC installer (`NSIn`) | Control creation asserts (`MapDefProcReference`), then a call through an unresolved weak import (illegal instruction at `0x12EA468`), alert −2,418. 1 of 1 |

**Common causes (STRONGLY SUPPORTED, not dissected):** both VISE installers die at the same system address when they
ask the system to quit the other programs; both QuickTime installers die in Mixed Mode with the same message.

pmg3dt and pm7100: scripted repeat (`inst_seq.sh`, the same keystrokes and clicks as on pm7500, four sessions per
machine; runs `drive_runs/20261218_155531_seqA1_pmg3dt` … `20261218_161713_seqB_pm7100`, log `inst_seq.log`). The
results are **the same on all three machines** (VERIFIED, screenshots and debug messages of every step):

| Installer | pmg3dt | pm7100 |
| --- | --- | --- |
| Photoshop 4.0.1 | "Program Disk" request; after Skip + Continue, crash at `0xC007A2F0`, task `VIS3` (kExcludedMemoryException) | Same; crash at `0xC007A2F0`, `VIS3` (kUnmappedMemoryException) |
| Photoshop 5.0.2 Update | Same crash at `0xC007A2F0`, `VIS3` (kUnmappedMemoryException); its main window stays drawn on the desktop | Same |
| Photoshop 5.0 | Verification Error (no earlier Photoshop) | Same |
| QuickTime 2.5 | Mixed Mode fatal error E->N, `0xABF9` unimplemented, SysError (−2526) flood (840 debug messages) | Same (824) |
| QuickTime 5.0.5 | Same Mixed Mode error, `0xA88F/0x40` turned off, flood (853) | Same (842) |
| Netscape 7.02 | Control asserts, then the unresolved weak import at `0x12EA468`, task `NSIn` | Same |

The exception kind at `0xC007A2F0` varies between runs (excluded vs unmapped memory) while the address does not:
the instruction is the same; what the address it reads points at differs.

## 5. Programs from the Internet Archive

Macintosh Garden refused connections (not worked around). The owner approved the Internet Archive's classic Mac collections instead. Eight items were downloaded into `build/ia_downloads/`, each with an MD5 that matches the Archive's (VERIFIED, `downloads.json`). They are never committed. ClarisWorks 4.0SC is a Simplified Chinese installer and was not run.

Images `ia_<machine>.img` are golden copies with an `IA Testers` folder. Runner `run_ia.py` (the same launch-and-probe procedure as §1). Runs `20261218_170103_pm7500_ia`, `20261218_172021_pmg3dt_ia` and `20261218_173958_pm7100_ia`.

| Program | Kind | Result (the same on all three machines unless noted) |
| --- | --- | --- |
| BBEdit 4.0.4 | FAT | **Runs.** "Internet Config is not installed" warning. Eleven "Files: Unexpected error code in OSStatusToOSErr" messages and two `CoreClassicButtons.c` line 590 asserts. Quits normally |
| Netscape Navigator 3.01 | PPC | **Runs.** "Java cannot be initialized" (no `java_30` file), the licence screen, then "unable to create a network socket connection" (no networking in D11E4 yet). Debug messages: "HoldMemory is being called", "GetDefaultUser is not implemented, yet" |
| SoundApp PPC 2.6.1 | PPC | **Does not load:** −2807, "Can't resolve TEGetHiliteRgn from DragLib" (the loader writes the message on the screen), plus an `Errors.c` line 112 assert |
| GraphicConverter 2.0.6 | 68K | Crash at launch: task `GKON`, kUnmappedMemoryException, alert −2,418 |
| Speedometer 3.06 | 68K | Crash: task `sPd3`, kStackOverflowException, −2,418 |
| SimpleText 1.3 | 68K | Crash: task `ttxt`, kStackOverflowException at `0xC01D3AF8`, −2,418 (pmg3dt and pm7100; the pm7500 test was not clean, because Navigator was still in front) |
| MacBench 5.0 | PPC | Draws its first tests, then the **Finder** (task `MACS`) crashes (kUnmappedMemoryException), after "GXGraphics - graphics client not disposed" and a read-only resource-map assert. pm7100 also shows a CoreResources panic. The machine does not recover (probe fails) |

**Reading:** two native programs (BBEdit 4.0.4, Navigator 3.01) run usable. SoundApp needs one missing DragLib call (`TEGetHiliteRgn`). The three 68K programs crash in the 68K environment, so they belong with the FBB work. MacBench takes the Finder down. None of these is dissected or numbered.

## 6. What the SDK and the Mac OS 9 CD gave

- Macintosh on RISC SDK (Dec 1993): its only native program, Graphing Calculator, is byte-identical to the
  "GraphCalc 1993" already tested (VERIFIED, SHA-256 of both forks). Its other programs are 68K tools (MPW Shell
  3.3, ToolServer, SourceBug, ResEdit 2.1.2b5) or disk/ROM tools that are never run (Flasher, Apple HD SC Setup).
- Mac OS 9.2.1 CD: the StuffIt Engine (Carbon proof of concept), the QuickTime installers, and the libraries in §2.

## 7. Open items

None of these is numbered: the owner numbers failures.

| Item | What is known | Next step |
| --- | --- | --- |
| VISE installers crash at `0xC007A2F0` (task `VIS3`) | Same address on all three builds and in both Photoshop installers, when they ask the system to quit the other programs (STRONGLY SUPPORTED). Crash log on an end-user `pm7100` image: LR `0xC00752E8`, data address `0x61657674` (`'aevt'` as ASCII) | Map the address to a fragment (pef-analysis) and capture registers (driver `arm`) |
| Mixed Mode "bad calling convention, E->N" in both QuickTime installers | Followed by a SysError (−2526) flood that ends the session | Find the caller of the failing Mixed Mode call |
| Apple Printer Utility-PPC crashes the system | The program file is the trigger (VERIFIED); CoreResources panic in the Finder's bundle read (HYPOTHESIS) | Strip resource types from a copy until the crash stops |
| Disk Copy 6 crashes on `pm7100` only | 3 of 3; `ddsk`, kExcludedMemoryException. Every PC ends in `…A48`. Crash log on an end-user image: PC `0x55DA6A48`, LR `0x55DA6A24`, data address `0x73616D42` (`'samB'` as ASCII) | Map the PC to Disk Copy's code; capture registers |
| `NewGestaltValue` missing from D11E4's InterfaceLib | Stops Internet Explorer 5.1.7 after `OTInetClientLib` | Owner's call: add it in our own layer (as CarbonLib does) |
| Mac OS 8.5–9 Toolbox (`AppearanceLib`, `WindowsLib`, `NQD`/`QuickdrawLib`) | Sherlock 2 and WorldText stop there; the libraries do not load on D11E4 | Roadmap decision for the owner, like LT-3 |
| `TEGetHiliteRgn` not in D11E4's `DragLib` | Stops SoundApp PPC 2.6.1 at load (−2807). D11E4 has the call, but in its fragment `Drag` (40 exports), not in `DragLib` (39 exports, no `TE…` call) (VERIFIED, export survey) | Owner's call: a `DragLib` entry that forwards to `Drag`'s |
| MacBench 5.0 takes the Finder down | All three builds; Finder kUnmappedMemoryException after a GX assert; `pm7100` also a CoreResources panic | Repeat on an end-user image with the crash log |
| 68K programs crash at launch (GraphicConverter 2.0.6, Speedometer 3.06, SimpleText 1.3) | All three builds; unmapped memory or stack overflow | Belongs with the Blue Box (FBB) work; the owner numbers |

The crash log ([Crash_Log_and_Power_Debugger_2026-12-18.md](Crash_Log_and_Power_Debugger_2026-12-18.md)) now records the program, exception and address of each such crash on a machine with no debugger host. Its §5.3 has the end-user-image runs quoted above.

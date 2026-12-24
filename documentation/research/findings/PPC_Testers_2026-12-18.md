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
| StuffIt Expander 6, DropStuff 6 | Do not load: `CarbonLib` missing (−2804) | loader message; see the OpenCarbon proof of concept |
| WorldText | Does not load: `ATSUnicodeLib` missing (−2804) | loader message |
| WhatRoute 1.7 | Does not load: `OTInetClientLib` missing (−2804) | loader message |
| Sherlock 2 | Does not load: `AppearanceLib` missing (−2804) | loader message |
| Apple Printer Utility | Batch 2 INVALID (type-to-select opened its Read Me). Re-run with the program renamed (`fix2` runs `145207_pm7500`, `150016_pmg3dt`, `150819_pm7100`): the program itself is selected and opened, and the **system crashes the same way as with the Read Me** (§3), 3 of 3 | screenshots, debug messages |
| Internet Explorer 5.1.7 | Batch 2 INVALID (opened an item in the next folder). Re-run with the folder renamed (same `fix2` runs): does not load, −2804 "Can't load OTInetClientLib, from RadioStream, from MacIE (Release)", 3 of 3 | loader message |
| Internet Explorer 5.1.7 + Mac OS 9 `OTInetClientLib` | pm7500, run `20261218_152431_pm7500_ieos9a`: gets past `OTInetClientLib`, then −2807 "Can't resolve NewGestaltValue from InterfaceLib". **D11E4's `InterfaceLib` lacks `NewGestaltValue`** (System 7.5 Gestalt call; VERIFIED in the export survey). **B4 batch 3 (promoted 2026-12-21):** `InterfaceLib` now re-exports `Gestalt`'s `NewGestaltValue`; the call resolves, and IE stops at the next missing name, −2807 "Can't resolve OTExitPatchPriv from OTClientUtilLib for RadioStream" (an Open Transport private call; runs `20261220_203521_pm7500_ieos9a_before2` → `20261220_203800_pm7500_ieos9a_after`) | loader message |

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
its QuickDraw. Running them would take a compatibility layer of our own, of the same kind as the OpenCarbon proof of concept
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

**Bisect, 2026-12-19 (pm7500, VERIFIED).** The first three removal runs of 12-19 were INVALID (type-to-select fell
into a rename field, so the program was never opened). They were redone through the interactive driver: each run boots
a fresh copy of the pm7500 golden with one variant of the program copied in, opens it, and counts `TCoreServer` lines.

| Variant (resources removed) | Run | Panic |
| --- | --- | --- |
| None (12-18 image; rebuilt copy) | `20261219_162604`, `20261219_162835` | Yes, yes |
| `open` + `kind`; second `BNDL` | `20261219_163058`, `20261219_163323` | Yes, yes |
| 21 types (`aedt` … `CNTL`, including every other preloaded resource) | `20261219_164046` | Yes |
| 11 types (`hdlg` … `STR `) | `20261219_164310` | No |
| `hdlg`, `lang`, `POST`, `PREC`, `apu ` | `20261219_164532` | No |
| `hdlg`, `lang` | `20261219_164754` | No |
| `hdlg` | `20261219_165016` | Yes |
| **`lang` only** | `20261219_165238` | **No** |

Removing the single resource `'lang'` 128 stops the panic, and with it removed the program starts and shows its own
correct alert ("AppleTalk is currently off…"). That resource (105 bytes) lists a Japanese printer font table
("Japanese", "Japanese Printer Font", `pgfonts/Ryumin-Light…`) and carries the attributes `0x24`, purgeable and
preload. (A first search for code building the `'lang'` constant found none; it had missed MrC's `lis`/`addic` form,
and the statement that D11E4 does not treat the type specially is `DISPROVEN` below.)

Three further variants of the same resource (pm7500, each from a fresh golden copy):

| `'lang'` 128 changed to | Run | Panic |
| --- | --- | --- |
| Preload bit cleared (attributes `0x20`) | `20261219_174400` | **Yes** |
| Same bytes, type renamed `lanX` | `20261219_175429` | No (normal AppleTalk alert, pixel-identical to the run without the resource) |
| Type `lang` kept, its 105 bytes zeroed | `20261219_175651` | No (the same alert) |

So the preload is not the trigger, and neither the type alone nor the bytes alone are: something looks the resource up
by type `'lang'` and then reads its contents.

**Root cause (`VERIFIED`: register capture plus D11E4 code).** Run `20261219_175926_apu_cap_pm7500` armed the
halt capture before opening the program. The halted task is D11E4's resource server; its stack, from the bottom:
`CallInContext` → `ServerAcceptRunner` → `TServer::ProcessMessage` → `TCoreServer::HandleRequest` →
`TCoreServer::HandleContainerCall` → `OpenResFileCommon` → `LocalizeContainerRef` → `EstablishLocalization` →
`TLangContainer::InitLangContainerCommon` → `TLangContainer::InitLangResourceData` → `LNGCreateResourceIterator` →
`MemDbgNewFixed`, with the PC in `LNGRestartResourceIterator`. CoreResources' code base in that boot was `0xC00DD2A0`
(`EstablishLocalization` at code offset `0xAF7C` = `0xC00E821C`, as captured).

- `DetermineLocalization` (CoreResources, D11E4, code offset `0xB164`) counts the opened file's resources of type
  `'lang'` (`lis r4,0x6C61` / `addic r4,r4,0x6E67` at `+0xB1AC`, `+0xB248`, `+0xB4E8`) and reads each one as a
  Copland language descriptor (`LNGLanguageDescriptor`). Every resource file is put through this when it is opened.
- `LNGRestartResourceIterator` (in `LanguagesBoot`, whose code is the second PEF container in that file's data fork,
  at `0xE0`) walks offsets read from the descriptor (`+0x2C`, then `+4`, `+0x18`, `+0x1A`) with no bounds check.
- The printer utility's `'lang'` 128 is the program's own Japanese font table, not a Copland descriptor, so the server
  follows offsets taken from ASCII text and fails; the exception is not caught in `HandleRequest`, hence the panic.

So this is a D11E4 incompatibility: Copland gave the resource type `'lang'` a system meaning that older programs had
used for their own data. Other programs with a private `'lang'` resource would likely fail the same way
(`HYPOTHESIS`; only this one was tested). The `MACS` stack overflow that follows is taken to be a consequence (not traced). Fix options, for the owner (each changes shipped code and needs a full CST and a
promotion): (a) patch `DetermineLocalization` to reject a `'lang'` resource that is not a valid descriptor (size and
offsets inside the resource), so the file is treated as unlocalized; (b) catch the exception in the localization path
instead and treat the file as unlocalized; (c) leave it, and list the incompatibility.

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
| SoundApp PPC 2.6.1 | PPC | **Did not load:** −2807, "Can't resolve TEGetHiliteRgn from DragLib" (the loader writes the message on the screen), plus an `Errors.c` line 112 assert. **Runs since B4 batch 3 (promoted 2026-12-21):** it opens its first-run Information window with its own menus (`20261220_203230_pm7500_ia_before` → `20261220_204039_pm7500_ia_after`) |
| GraphicConverter 2.0.6 | 68K | Crash at launch: task `GKON`, kUnmappedMemoryException, alert −2,418 |
| Speedometer 3.06 | 68K | Crash: task `sPd3`, kStackOverflowException, −2,418 |
| SimpleText 1.3 | 68K | Crash: task `ttxt`, kStackOverflowException at `0xC01D3AF8`, −2,418 (pmg3dt and pm7100; the pm7500 test was not clean, because Navigator was still in front) |
| MacBench 5.0 | PPC | Draws its first tests, then the **Finder** (task `MACS`) crashes (kUnmappedMemoryException), after "GXGraphics - graphics client not disposed" and a read-only resource-map assert. pm7100 also shows a CoreResources panic. The machine does not recover (probe fails) |

**Reading:** two native programs (BBEdit 4.0.4, Navigator 3.01) run usable. SoundApp needs one missing DragLib call (`TEGetHiliteRgn`). The three 68K programs crash in the 68K environment, so they belong with the FBB work. MacBench takes the Finder down. None of these is dissected or numbered.

## 6. What the SDK and the Mac OS 9 CD gave

- Macintosh on RISC SDK (Dec 1993): its only native program, Graphing Calculator, is byte-identical to the
  "GraphCalc 1993" already tested (VERIFIED, SHA-256 of both forks). Its other programs are 68K tools (MPW Shell
  3.3, ToolServer, SourceBug, ResEdit 2.1.2b5) or disk/ROM tools that are never run (Flasher, Apple HD SC Setup).
- Mac OS 9.2.1 CD: the StuffIt Engine (OpenCarbon proof of concept), the QuickTime installers, and the libraries in §2.

## 7. Open items

Numbered by the owner on 2026-12-19, who also chose the fixes ([failure ledger](../../failures/LEDGER.md)). F-31 and F-33 are fixed and promoted (2026-12-19); the rows below keep the state they had when traced.

| Item | What is known | Next step |
| --- | --- | --- |
| **F-32.** VISE installers crash at `0xC007A2F0` (task `VIS3`) | Same address on all three builds and in both Photoshop installers, when they ask the system to quit the other programs (STRONGLY SUPPORTED). Crash log on an end-user `pm7100` image: LR `0xC00752E8`, data address `0x61657674` (`'aevt'` as ASCII) | Map the address to a fragment (pef-analysis) and capture registers (driver `arm`) |
| **FBB-14, fixed 2026-12-22, and this row corrected** ([deep dive](../../failures/FBB-14_quicktime-installer-aux-test.md)). Mixed Mode "bad calling convention, E->N" in both QuickTime installers | QuickTime 2.5 traced (§7.3, VERIFIED): the installer calls its own trap `$ABF9`; D11E4 never installs a program's handler on an unimplemented trap, so the call reaches the unimplemented marker and is fatal. QuickTime 5.0.5 (`0xA88F/0x40`) related, not traced | Owner: number; fix (accept handlers on unimplemented traps) or leave |
| **F-33, fixed** ([deep dive](../../failures/F-33_printer-utility-lang-resource.md)). Apple Printer Utility-PPC crashes the system | D11E4's resource server parses every file's `'lang'` resources as Copland language descriptors without checks; the program's own `'lang'` 128 breaks it (VERIFIED, 12-19) | Owner: number; fix option (a) validate, (b) catch, (c) leave |
| **F-31, fixed** ([deep dive](../../failures/F-31_pm7100-disk-copy-dctl-range.md)). Disk Copy 6 crashes on `pm7100` only | 3 of 3; `ddsk`, kExcludedMemoryException. Every PC ends in `…A48`. Crash log on an end-user image: PC `0x55DA6A48`, LR `0x55DA6A24`, data address `0x73616D42` (`'samB'` as ASCII) | Map the PC to Disk Copy's code; capture registers |
| `NewGestaltValue` missing from D11E4's InterfaceLib | Stops Internet Explorer 5.1.7 after `OTInetClientLib` | Owner's call: add it in our own layer (as OpenCarbon does). **Done, B4 batch 3:** goldenpatch op `interfacelib_newgestaltvalue` (a re-export of `Gestalt`'s) |
| Mac OS 8.5–9 Toolbox (`AppearanceLib`, `WindowsLib`, `NQD`/`QuickdrawLib`) | Sherlock 2 and WorldText stop there; the libraries do not load on D11E4 | **Decided:** part of B4 (owner, 2026-12-19), as an experimental feature named OpenCarbon Server, for Mac OS 8.5–9.2; full release in 2.0 "Williams" (owner, 2026-12-23) |
| `TEGetHiliteRgn` not in D11E4's `DragLib` | Stops SoundApp PPC 2.6.1 at load (−2807). D11E4 has the call, but in its fragment `Drag` (40 exports), not in `DragLib` (39 exports, no `TE…` call) (VERIFIED, export survey) | Owner's call: a `DragLib` entry that forwards to `Drag`'s. **Done, B4 batch 3:** goldenpatch op `draglib_tegethiliteregion`. `Drag`'s own entry re-exports `TextEdit`'s (section −3, VERIFIED), so `DragLib` imports it from `TextEdit` directly: the same code, one step shorter |
| **F-34.** MacBench 5.0 takes the Finder down | Traced (§7.4, VERIFIED): D11E4 registers the fonts of every file it opens; `CountUniqueStyles` follows an unchecked offset in one of two private `FOND` records in MacBench. Same crash on an end-user image (crash log). The `pm7100` CoreResources panic not re-traced | Owner: number; fix (check `FOND` offsets) or leave |
| **FBB-15, FBB-16, FBB-17.** 68K programs crash at launch (GraphicConverter 2.0.6, Speedometer 3.06, SimpleText 1.3) | All three builds; unmapped memory or stack overflow. 12-19: no `TrapAddress.c` assert before the crash in the 12-18 runs, so not the §7.3 case | Belongs with the Blue Box (FBB) work; the owner numbers |

### 7.1 Disk Copy 6 on `pm7100`: the crash mapped (2026-12-19)

From the program file (`Disk Copy` 6.3.3 PEF, SHA-256 `a4cd07541dc23c6d…`; no traceback names; code section at file+0x80). The crash PCs end in `…A48` on every run, so the code is mapped page-aligned and the offsets below are certain up to the page:
- **PC `…A48` = code+0x4a9c8, `lwz r7,0(r6)`** (`VERIFIED`, disassembly). It dereferences the handle that the call just before returned; the data address `0x73616D42` is that handle's value.
- **LR `…A24` follows `bl` at code+0x4a9a0 to the import `GetDCtlEntry`** (TOC slot data+0x240; main TOC data+0x12a4; `VERIFIED`).
- The next instructions read `dCtlFlags` (offset 4) and test `0x40` (`dRAMBased`), so the code is looking up a driver from its control entry (`STRONGLY SUPPORTED`).
- The refNum comes from Disk Copy's routine at code+0x4a7a4. It calls `PBHGetVInfoSync` on a volume and returns `ioVDRefNum` (offset 68) only when `ioVDrvInfo` (offset 66) is above 0; otherwise the value stays 0 (`VERIFIED`).
- **Volume probe (2026-12-19, scratch `VolProbe`, the same golden on both machines, 128 MB; runs `20261219_160940_cst_pm7100_only_3` and `20261219_161031_cst_pm7500_only_3`, `VERIFIED`):**

  | | `pm7100` | `pm7500` |
  | --- | --- | --- |
  | Mounted volumes | 1: "Copland HD", vRefNum −1 | the same |
  | `ioVDrvInfo` / `ioVDRefNum` | **1 / 0** | **1 / 0** |
  | `UnitNtryCnt` | 128 | 128 |
  | `GetDCtlEntry(0)` | **`0x73616D42`** (`'samB'`) | **0** |
  | Word just before the unit table | `0x73616D42` | 0 |
  | Drive queue | drives 8–15, refNums −33…−40, each inside the unit table with a driver | the same |

- **The crash, end to end (`VERIFIED`):** the boot volume sits on drive 1, which is not in the drive queue and reports driver refNum 0. Disk Copy sees `ioVDrvInfo` 1 (above 0), takes `ioVDRefNum` 0 and calls `GetDCtlEntry(0)`. `GetDCtlEntry` does not check the range: refNum 0 is index −1, so it returns the word just before the unit table. On `pm7100` that word is `'samB'`, the exact data address of the fault. On `pm7500` it is 0, so Disk Copy gets NIL and goes on. The difference between the machines is what happens to lie in memory before the table.
- **Two places a fix could go (owner's call; not numbered):** (a) the volume reports the refNum of a real driver for drive 1, as a 7.5.5 boot volume does; (b) `GetDCtlEntry` returns NIL for a refNum outside the unit table. (b) is smaller and protects every program. What 7.5.5's own `GetDCtlEntry` does with refNum 0 is `UNKNOWN`; on 7.5.5 the boot volume never reports 0.

### 7.2 The VISE installer crash and the Finder alias crash: one Apple Event path (2026-12-19)

Capture: the Photoshop 4.0.1 installer on a `pm7500` golden copy, registers and stack read over the nub at the halt (scratch driver run `20261219_161132_vise_cap_pm7500`). Library: `System Libraries:AEDataModel` (PEF SHA-256 `81046974f7b90bd5…`, traceback names). Its code is loaded at `0xC006C080`: three runtime symbols sit at their file offsets plus that base (`VERIFIED`).

| Frame | Function (offset in AEDataModel) | What it does |
| --- | --- | --- |
| PC `0xC007A2F0` | `_eAEGetSubDescBasicType` +0x1C, `lwz r6,0(r5)` | reads the type of the descriptor's root node; `r5` = `0x61657674` (`'aevt'`), the fault address |
| LR `0xC00752E8` | `AEPutDescCommon` | first step: turn the target descriptor into a sub-descriptor, then check its type is `'reco'` or `'aevt'` |
| `0xC0071C10` | `_eAEPutAttributeDesc`, keyword `'from'`, data type `'psn '` | the sender's address attribute |
| `0x7410C4E8` | `_eAESendEventQueueReply` | |
| `0x75157874` | `_eCAESend` | the installer's `AESend` |

- **How Copland's AEDataModel reads a descriptor (`VERIFIED`, decompiled):** `dataHandle` is not a Mac OS handle here but a pointer to Copland's own descriptor record. `AEGetDescNodeTreeRoot` returns `*(dataHandle + 8)`, the root node, and `_eAEGetSubDescBasicType` then reads the node's first word, its type.
- **The installer's event (`VERIFIED`, stack words):** the event descriptor `AESend` was given is `{'aevt', 0x03830C40}`. Copland read its root at `0x03830C48` and found the type code `'aevt'` there instead of a node pointer, so the next read faults. The exception kind varies between runs (excluded or unmapped memory) because the address `0x61657674` is the type code read as a pointer.
- **Correction (2026-12-20):** at the fault, `r3 = 0x035C53AC` is `sp + 0x6C` in `AEPutDescCommon`'s 0x120-byte frame, the sub-descriptor of the call's **value** (the `'psn '` value of the `'from'` attribute), not of the target event (`sp + 0x3C`). So the descriptor that faults is that value. The event's root reading above stays as recorded. See the [F-32 deep dive](../../failures/F-32_aedatamodel-descriptor-check.md).
- **The Finder's alias crash is the same path (`VERIFIED`):** `Finder … kUnmappedMemoryException at 0xC0073F8C LR 0xC0079D30, data address 0x009A000A` (crash log, run `20261218_183151_eualias_enduser_pm7500`). `0xC0073F8C` is `AEGetDescNodeTreeRoot` +0x60, `lwz r3,0x8(r4)`, reading `dataHandle + 8`; LR is the same return into `_eAEConvertDescToSubDesc` as above. There the descriptor's `dataHandle` was `0x009A0002`, which is not a descriptor record at all, so it faults one step earlier.
- **What is not known (`UNKNOWN`):** how each descriptor came to hold a `dataHandle` that is not a Copland record: built by hand with a 7.5-style handle, disposed and reused, or passed through a glue layer that converts descriptors. On 7.5 a descriptor's `dataHandle` is an ordinary handle, which programs could read or fill themselves.
- **Next step:** at the same halt, read 32 bytes at the event's `dataHandle`, and log the installer's `AECreateAppleEvent`, `AECreateDesc` and `AEDisposeDesc` calls up to `AESend`.
- **Where a fix could go (owner's call; not numbered):** AEDataModel could check that `dataHandle` points to one of its own records (the library has an `AEValidateAllocator` routine; whether it can do this check is not yet read) before using it, and return `errAENotAEDesc` instead of faulting. **Correction (2026-12-20):** `errAENotAEDesc` is −1704; −1739 is `errAEDescIsNull` (D11E4 `Errors.h`). The owner chose −1704 on 2026-12-20. That turns both crashes into errors the programs can handle; whether the installer then works is not known.

### 7.3 The QuickTime 2.5 installer: a program's own trap that D11E4 never installs (2026-12-19)

> **Corrected 2026-12-22.** The explanation below is wrong in its main point: the installer has no trap of its own. It takes Copland for A/UX because a hardware word in low memory is never set, and `$ABF9` is an A/UX system call. The flag read as "`'cith'` succeeded" is set by that A/UX test. The readings themselves (registers, descriptor, trap table) stand. See the [FBB-14 deep dive](../../failures/FBB-14_quicktime-installer-aux-test.md).

Capture: the QuickTime 2.5 installer (Apple Installer 4.0.3, `kajr`) on installer image A, `pm7500`. The harness read
registers and memory over the nub when the Mixed Mode message arrived (`capture_assert_context`; scratch driver runs
`20261219_185736_qt25cap2` … `20261219_191736_qt25cap5_pm7500`; the first run, `185436`, had no capture command).
Libraries: `68kEnvironment:MixedMode` (PEF SHA-256 `76d299be8556c8b2…`) and `68kEnvironment:TrapTable`
(`90993e6eabaf3d6f…`).

- **Where the message comes from (`VERIFIED`, disassembly).** MixedMode's 68K→native entry `M68kToPowerPCEntry`
  (code `+0x1A60`) checks the routine descriptor's version, then takes the calling convention from the low four bits of
  `procInfo` and branches through a table. Conventions it does not handle go to the error stub at `+0x1970`, code 2:
  "bad calling convention, E->N from". The stub calls `ErrorHandler`, whose message the nub reports.
- **The descriptor (`VERIFIED`, registers and memory).** `r30` = the descriptor, `r28` = its `procInfo` = `0x00000006`,
  and its 32 bytes read back as `AAFE 07 …`, `procInfo` 6, flags `0x002C`, `procDescriptor` index 1, trap word
  `0xABF9`. That is trap `$ABF9`'s own entry in D11E4's toolbox trap table (`TrapTable` data `+0x18050`). The glue's
  index lookup put TrapTable's `Unimplemented` TVector in `r18`, at the address the same data base gives.
- **Convention 6 is D11E4's marker for traps it does not implement (`VERIFIED`).** It is not a calling convention in
  D11E4's own `MixedMode.h` (0, 1, 2, 5, 8, 9, 12, 14, 15). TrapTable has 528 descriptors with it: 493 use handler index 1
  (`Unimplemented`), 26 index 0 and 9 index 2 (by export order `TurnedOff` and `Excluded`; not checked). `Unimplemented(trap, selector)` prints
  "0x%X/0x%X is unimplemented" and returns. Calling such a trap therefore gives that message, then the Mixed Mode fatal
  error, then the SysError (−2526) flood that ends the session. That is D11E4's counterpart of System Error 12 for an
  unimplemented trap on 7.5.5.
- **The installer's call (`VERIFIED`, 68K code read at the return address).** In the Installer's 68K code (the
  selector also occurs in its compressed `CODE` 2): `Gestalt('cith')`; if that succeeds (the flag it keeps at −$D20(A5) read `01`), push a long result, the word
  `$0019` and a long 0, then `_ABF9`. Its Gestalt glue (read through its jump table) uses its own table only when `_Gestalt` and
  `_Unimplemented` have the same address, which is not the case on D11E4.
- **`'cith'` is not D11E4's (`VERIFIED`).** A scratch GestaltProbe asking `'cith'` and a made-up `'zqzq'` got
  `gestaltUndefSelectorErr` for both (run `20261219_191443_gpcith_pm7500`). Neither the golden's files nor any
  PowerPC code on it contain the selector. So, inside the installer, something registered `'cith'` at run time
  (`STRONGLY SUPPORTED`). The Installer's `trp#` resource lists `_GetTrapAddress` and `_SetTrapAddress`.
- **D11E4 refuses a program's own handler on an unimplemented trap (`VERIFIED`).** A 25-line scratch 68K program
  installs a handler on `$ABF9` with `_SetToolTrapAddress`, then executes `_ABF9` (run
  `20261219_192134_trapprobe_pm7500`). D11E4 asserts at the install (`TrapAddress.c` line 825, `false`), and the
  call ends exactly like the installer's: "0xABF9/0x0 is unimplemented", the Mixed Mode fatal error, the SysError
  flood. On System 7.5.5 a program may install a routine on an unused trap number; that is the Trap Manager's
  documented behaviour, not re-run on the reference here.

What remains `UNKNOWN`: which code registers `'cith'` and how the installer tries to install `$ABF9`. No
`TrapAddress.c` assert appears in the installer's runs, so it may use another route (the older `_SetTrapAddress`
form, for example). The QuickTime 5.0.5 installer asks `'cith'` too, but then calls its own routine, and its
message names `0xA88F/0x40` ("turned off"), so it is a related case, not yet traced.

Where a fix could go (owner's call; not numbered): D11E4's trap-address code could accept a handler on a trap that
is unimplemented or turned off, replacing the marker entry with an ordinary one, as 7.5.5 does. That changes shipped
code (the trap-address path), so it needs a full CST and a promotion. Leaving it means programs that add their own
traps stop at that call.

### 7.4 MacBench 5.0 takes the Finder down: font registration reads a private `FOND` (2026-12-19)

- **End-user image (`VERIFIED`).** The patcher's 12-18 `pm7500` image (`13c76be3…`, no debugger traps, nub off)
  plus the MacBench folder (run `20261219_192601_eumacbench_pm7500`). After the launch the menu bar disappears, a
  textured area stays at the top left, and the screen does not change for two minutes (liveness probe: no menu bar). Crash log:
  `Finder (task 'MACS') kUnmappedMemoryException at 0x6E6D2A04 LR 0x6E6D2E70 data address 0x83D9971A`.
- **The code (`VERIFIED`, halt capture with symbols).** The same program on the golden-based test image, with the
  capture armed (run `20261219_192949_mbcap_pm7500`). Crash at `0x741D2A04` (same page offsets as above), in
  `FontObjectsBundle` (PEF SHA-256 `3695f54e541f056a…`). Call chain from the Finder:
  `TFile` constructor → `InstallFinderInfo` → `CheckInstallBundle` → `InstallBundle` → `OpenResourceFile` →
  `HOpenResFile` → `OpenResFileCommon` → `ModernOpenResFileCommon` → `RsrcFile_Open` → `FMRegisterFontsInFile` →
  `FORegisterFontsInFile` → `AddFONDFontObjects` → `CountUniqueStyles`. Before it the nub reported
  "GXGraphics - graphics client not disposed" and the `ResourceFile.c` line 542 assert
  (`!(file->attributes & mapReadOnly)`).
- **What fails (`VERIFIED`, decompiled and from the program's file).** Every resource file D11E4 opens has its fonts
  registered. For each `FOND`, `CountUniqueStyles` reads 48 bytes at the `FOND` plus its `ffStylOff` field plus 10,
  without checking that this lies inside the resource. MacBench's resource fork has 14 `FOND`s. Two of them,
  `.AldusFont` (ID −128) and `.CtrlFont` (ID −2), are 60-byte private records whose fields are not a font family
  (`ffVersion` 41568, `ffStylOff` `0x13F6F310`). The crash's data address minus that offset minus 10 is `0x6FE2A400`,
  a plausible address for the record itself.
- **Same pattern as the printer utility (§3).** D11E4's resource-file open reads a resource type (`'lang'` there,
  `FOND` here) in every file it opens and trusts its contents. Older programs keep private data under these types.

Where a fix could go (owner's call; not numbered): `FontObjectsBundle` could check the `FOND`'s offsets
(`ffWTabOff`, `ffKernOff`, `ffStylOff`) against the resource's size and skip a family that does not fit. That
changes shipped code, so it needs a full CST and a promotion. Leaving it means a program with such a record can take
the Finder down whenever the Finder reads its bundle.

**Update (2026-12-19 night):** numbered F-34 by the owner and cleared live: D11E4 also frees its copy of the record right
after storing it, a second reader (`FOND_GetNameTable`) follows the same offset, and the registration loop ignores
errors, so the fix refuses a bad record and skips it. See the [F-34 deep dive](../../failures/F-34_macbench-fond-registration.md).

The crash log ([Crash_Log_and_Power_Debugger_2026-12-18.md](Crash_Log_and_Power_Debugger_2026-12-18.md)) now records the program, exception and address of each such crash on a machine with no debugger host. Its §5.3 has the end-user-image runs quoted above.

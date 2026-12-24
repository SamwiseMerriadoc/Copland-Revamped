# OpenCarbon: Proof of Concept of a Clean-Room Carbon Library for D11E4

| Field | Value |
| --- | --- |
| Document ID | `CARBON-POC-2026-12-18` |
| Date | 2026-12-18 |
| Requested by | Owner, answering the Carbon feasibility question: "Yes, long-term item with the proof-of-concept being written and tested now." |
| Roadmap | **GM-3: Carbon compatibility layer**, after GM-2, both in the planned release 2.0 "Williams" ([roadmap](../../mvp/roadmap.md#release-20-williams)); they were LT-3 and LT-2 when this was written |
| Question | Can D11E4 run Carbon programs written for Mac OS 8.6–9 through a small clean-room Carbon library, and how much of Carbon does that take? |
| Test programs | StuffIt Expander 6 and DropStuff 6 (Aladdin Systems, 2000), the only two Carbon programs among the 13 in the owner's "PPC Testers" archive; the StuffIt Engine they load, from the owner's Mac OS 9.2.1 CD |
| Machines | All three current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`), Power Mac 7100/80 (`pm7100`) |
| Images | Scratch copies of the PPC Testers images only. The goldens are unchanged. The libraries are in no image, and neither patcher adds them. |
| Status | **Proof of concept works.** In the repository since 2026-12-18; in no image. |

> **Name (owner, 2026-12-23): this library is called OpenCarbon.** Until then it was called `CarbonLib`, or "the Carbon proof of concept". In this record, **OpenCarbon** and **OpenCarbonNetworking** are the project's two libraries. **`CarbonLib`** and **`Apple;Carbon;Networking`** are the names Carbon programs ask the system for. They stay as the libraries' internal lookup names (their code fragment names), because no Carbon program would find them otherwise. OpenCarbon is the Carbon part of **OpenCarbon Server**, the owner's name for the whole Mac OS 8.5–9.2 Toolbox layer. The tests below ran on 2026-12-18 with the files' old names; run folders and hashes are given as they were recorded.

Evidence classes: `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`. Research, not a failure series: no F-numbers.

## 1. Summary

**Two small libraries were enough for both test programs:**
- **OpenCarbon** (39,712 bytes; answers to the name `CarbonLib`): 602 names, 482 of them re-exports;
- **OpenCarbonNetworking** (2,528 bytes; answers to the name `Apple;Carbon;Networking`): 34 names, 25 of them re-exports.

Most of what the Aladdin programs import from `CarbonLib` already exists in D11E4 under the same name. A PEF library can re-export another library's function without any code of its own, so 482 of the 602 names are re-exports. The other 120 are implemented in 655 lines of C99. About 50 of those answer "not available" for Carbon areas D11E4 does not have.

**End-to-end result on all three current builds:**
1. Opening a MacBinary file in the Finder launches StuffIt Expander 6.
2. Expander decodes the file with the StuffIt Engine's Carbon fragments.
3. The Finder is back in front. Whether Expander quits by itself or stays in the background was not checked.
4. The decoded file has type `TEXT`/`ttxt` and exactly the original bytes. This was checked on the emulator's disk after shutdown.

DropStuff 6 runs to its registration dialog, takes "Not Yet" and quits back to the Finder. No exception on any machine (§5).

| Machine | Decoded file, bytes match | Finder in front after the decode | DropStuff "Not Yet" | DropStuff quits to Finder |
| --- | --- | --- | --- | --- |
| `pm7500` | **Pass** | Pass | Pass | Pass |
| `pmg3dt` | **Pass** | Pass | Pass | Pass |
| `pm7100` | **Pass** | Pass | Pass | Pass |

**What this says about GM-3:** a Carbon program that sticks to the classic calls Carbon kept can run in D11E4 with a thin layer, in days rather than months. Full Carbon cannot. A program written for Mac OS X first needs Core Foundation, Carbon Events, ATSUI, Navigation Services, `FSRef` and Carbon Printing, and D11E4 has none of them. The Aladdin programs touch all of these areas but tolerate "not available". That is why full Carbon stays a long-term item after GM-2 (§7).

## 2. Survey: what the programs need (`VERIFIED`, from the binaries)

- **Which programs are Carbon:** of the 13 programs in "PPC Testers", only StuffIt Expander 6 and DropStuff 6 import `CarbonLib`.
  - Netscape 7.02 (from the installer images) is classic: it imports `InterfaceLib` and the Mac OS 8.5–9 libraries.
- **Baseline:** without `CarbonLib`, DropStuff stops at launch. The message is "`CFragPrepareFragment` for DropStuff: error = -2804 (Can't load CarbonLib …)", from `ProcessInit.c` line 400 (run `20261218_105734_pm7500`).
- **The two programs:** together they import 474 names from `CarbonLib`.
  - 381 exist in D11E4 under the same name.
  - Of the 93 that do not, only 2 are required (`GetDialogItemAsControl`, `StandardAlert`); the rest are optional.
- **The StuffIt Engine** ("StuffIt Engine™", `shlb`/`SITe`, 5,095,871 bytes, SHA-256 `477961d5…` as MacBinary):
  - it holds 54 code fragments;
  - its 26 classic fragments import `InterfaceLib` and its relatives;
  - its 28 Carbon fragments (`StuffItEngineLibCarbon`, `SitEng*`) import `CarbonLib` and `Apple;Carbon;Networking`.
- **All 30 Carbon fragments together** (2 programs plus 28 Engine fragments) import:
  - **602 names from `CarbonLib`**: 471 required by at least one fragment, 131 optional everywhere;
  - **34 names from `Apple;Carbon;Networking`**: all optional.
- **Where D11E4 has them:** `InterfaceLib` is itself made only of re-exports (2,477 of them, from `Dialogs`, `Windows`, `Controls`, `Menus`, `Files` and the other libraries). D11E4's Code Fragment Manager therefore follows chains of re-exports.
- **What D11E4 has no names for:** no Core Foundation, Carbon Events, ATSUI or Navigation Services.
- **The version check:** both programs check `Gestalt('cbon')`, the CarbonLib version, and refuse anything below 1.0.4. In StuffIt Expander this is at code+`0x1A78` (`cmpwi r0,260`; alert 215 otherwise).

## 3. Design

### 3.1 Two libraries, mostly re-exports

A PEF export can point at an **imported** symbol instead of the library's own code: export section index −3, value = the import's index. The Code Fragment Manager resolves such an export to whatever the named library exports. So OpenCarbon exports `NewWindow` by importing it from `InterfaceLib` and re-exporting it. No glue code and no copy are involved, and the call goes straight to D11E4's own routine.

| Library | Source | Names | Re-exported | Implemented | Imports |
| --- | --- | --- | --- | --- | --- |
| OpenCarbon | `source/copland/system/opencarbon.c` (655 lines on 2026-12-18) + `config/pef/opencarbon.json` | 602 | 482, from 18 D11E4 libraries (`InterfaceLib` 421, `ThreadsLib` 13, `MathLib` 12, …) | 120 | 48 |
| OpenCarbonNetworking | `source/copland/system/opencarbon_networking.c` (64 lines on 2026-12-18) + `config/pef/opencarbon_networking.json` | 34 | 25, from `OTClientLib` and `OTClientUtilLib` | 9 | 2 |

Each library provides exactly the names the 30 fragments import from it, no more and none missing (`VERIFIED`, checked against `pefdump` of all 30). Both are clean room: public Inside Macintosh and Universal Interfaces signatures and the classic record layouts only, no Apple code.

**Why optional imports cannot be left out (`VERIFIED`, first test).** The Code Fragment Manager sets an unresolved optional import to 0. Both programs call `NewIOCompletionUPP` without checking that it exists, so the call jumps through a null transition vector. The result is an illegal instruction at `*(0)` = `0x012EA468` with r12 = 0. The return address matched that one call in each program (StuffIt Expander code+`0x3E524`, 1 page-offset match of 127 candidate call sites; DropStuff code+`0x21740`, 1 of 92). So every name a fragment imports is provided, even where the answer is "not available".

### 3.2 What OpenCarbon implements

- **Initialization:** Carbon programs do not call `InitGraf`, `InitFonts`, `InitWindows`, `InitMenus`, `TEInit` or `InitDialogs`, because Carbon dropped them. OpenCarbon's initialization routine calls them for each program that loads it, with QuickDraw globals in the library's per-process data.
- **Version:** it registers `Gestalt('cbon')` = `0x0104`. That is the minimum the programs accept; it does not mean all of CarbonLib 1.0.4 is implemented.
- **Accessors** that Carbon added for opaque structures, read from the classic layouts:
  - ports: bounds, visible region, text font/face/mode/size, pixel map;
  - regions: bounds;
  - dialogs: port, TextEdit handle, window;
  - controls: bounds, pop-up menu handle;
  - windows: whether an update is pending;
  - QuickDraw globals: the random seed.
- **Carbon replacements for classic calls:**
  - `EnableMenuItem`/`DisableMenuItem`;
  - `GetDialogItemAsControl`;
  - `GetCurrentKeyModifiers`;
  - `GetTopResourceFile`;
  - `DateString`/`TimeString`;
  - `ActivateControl`/`DeactivateControl`/`IsControlActive`, on the classic control record;
  - `SetPortDialogPort`.
- **`StandardAlert`:** builds a classic dialog item list (up to three buttons, the two texts and the icon) and runs it with `ModalDialog`.
- **Routine descriptors** for the callback types (`New…UPP`), built with D11E4's `NewRoutineDescriptor`.
  - **Exception (`VERIFIED`, third test):** the Thread Manager callbacks stay plain procedure pointers. D11E4's `ThreadsLib` calls them as transition vectors. When `NewThreadEntryUPP` returned a routine descriptor, StuffIt Expander jumped to `0xAAFE0700`, the descriptor's first word.
- **Theme calls:** `SetThemeBackground` and `GetThemeBrushAsColor` use white for every theme brush. The theme drawing state calls save and restore nothing.

### 3.3 What answers "not available"

About 50 of the 120 implemented names return `unimpErr` (−4), or the Carbon area's own "absent" value (`NavServicesCanRun` false, a null pointer, an empty result). They cover:
- Navigation Services;
- Carbon Printing (all 16 `PM…` calls);
- Internet Config;
- Unicode conversion;
- custom list and control definitions (`CreateCustomList`, `RegisterControlDefinition`);
- the Carbon Scrap Manager;
- HFS Plus `FSRef` calls (GM-2);
- menu command IDs (no-ops);
- the root control and keyboard focus (no embedding hierarchy).

Core Foundation is reduced to the six calls the Engine makes. It uses `CFBundle` only to reach Mac OS X frameworks, so here no bundle is ever found, and a constant string is its C string.

OpenCarbonNetworking provides the Open Transport notifier routine descriptors. Its "InContext" setup and `OTInet…` calls answer "not available": D11E4 has no TCP/IP client library (`OTInetClientLib`), and TCP/IP is planned for Gamma Dev. A Carbon program here therefore runs without networking.

### 3.4 Tool changes

| Tool | Change | Tests |
| --- | --- | --- |
| C99 `elf2pef` | New manifest key `"reexports": {"Symbol": "Library"}`: emits an import and a section −3 export, and verifies each one after writing (hash entry, class `TVect`, section `0xFFFD`, import index, name, owning library). Re-export-only imports get no glue. A name may not be both exported and re-exported, nor imported from one library and re-exported from another. Import relocation runs are now split at 512, the instruction's limit (OpenCarbon has 501 imports). | `unit_elf2pef_synthetic`: 3 new cases (re-exports, the two conflicts, 600 re-exports split into two runs) |
| `mkcfmapp` | `--library`: writes a `cfrg` member of usage 0 (import library) with no stack size and no `SIZE` resource. Default type `shlb`. | `unit_mkcfmapp_flags`: new case E |
| `check_toolchain_equivalence.sh` | Skips manifests that use `reexports`, which the Python reference `elf2pef.py` (frozen under ADR-0009) does not know, and says so | `make check`: 17 identical, 0 different, 2 skipped |
| `Makefile` | `make pef` builds `OpenCarbon.pef` and `OpenCarbonNetworking.pef` | — |

`make check` passes with these changes (`EXIT=0`, 27 of 27 unit tests). A rebuild of either library differs from the tested file only in the PEF header's build time (offsets `0x12`–`0x13`).

## 4. Test iterations on `pm7500`

Each row is one boot, launching the two programs with the libraries then current. Run folders are under `build/ppc_testers_20261218/runs/` (scratch, git-ignored).

| Run | What was new | Result | Fix that followed |
| --- | --- | --- | --- |
| `114927_pm7500_carbon` | First OpenCarbon (only the names the programs need, optional ones left out) | Both programs load it and get a task; both crash at `0x12EA468` (null transition vector, §3.1). The machine survives (−2,418 alert). | Provide every imported name |
| `120007_pm7500_carbon2` | All names provided | Both programs run their own code and show their own alert: "requires CarbonLib 1.0.4 or later" | Register `Gestalt('cbon')` = `0x0104` |
| `120727_pm7500_carbon3` | `'cbon'` registered | **DropStuff passes its checks** and shows its own alert: it needs the StuffIt Engine (error −43, not installed). **StuffIt Expander** crashes at `0xAAFE0700` (a routine descriptor called as code, §3.2). | Thread callbacks as plain pointers; install the Engine |
| `121625_pm7500_carbon4` | Thread fix; still no Engine or networking library | No crash at `0xAAFE0700`. A new null-vector crash at `0x12EA468`, whose return address matches one call site: `OTInetGetInterfaceInfo` (code+`0x34860`, 1 of 50), an optional `Apple;Carbon;Networking` import called without a check. | `Apple;Carbon;Networking`; the Engine's 28 Carbon fragments mapped and covered |
| `122125_pm7500_carbon5` | Engine (in Extensions), its preference file, networking library | **No crash.** StuffIt Expander starts and quits. DropStuff shows its registration dialog. | End-to-end test (§5) |

**Disclosed test-harness errors** (the programs were not at fault):
- `122929_pm7500_carbonpoc` is invalid. The Finder's type-to-select, given "Carbon Test Note.bin", selected "License Agreement", which has no creator program. The test file was renamed `CarbonNote`.
- In the three runs `123340`, `123810` and `124552` the decode passed on every machine, with the 40,864-byte build that still carried the networking names. But the fixed "Not Yet" click hit another button: DropStuff shuffles its four buttons between launches ("Buy Online" on `pm7500`, "Order Info" on `pmg3dt` and `pm7100`). The test now finds "Not Yet" by OCR (§5).

## 5. End-to-end test on all three current builds

**Script:** `carbon_poc_test.py` (scratch, `build/ppc_testers_20261218/`), on images made by `make_carbon_images.sh`. Each image is the PPC Testers image with these additions:
- OpenCarbon and OpenCarbonNetworking (then under their old names) in `System Libraries`;
- the StuffIt Engine in `Extensions` and its preference file in `Preferences`, as Aladdin's installer places them;
- `CarbonNote` in the StuffIt Expander folder: a MacBinary (`BINA`/`SITx`) of a 2,260-byte text file `Carbon Test Note` (`TEXT`/`ttxt`, SHA-256 `add9d192…`).

**Steps:**
1. Open `CarbonNote` in the Finder. StuffIt Expander launches and decodes it.
2. Press Cmd-Q, which reaches Expander if it is still in front. OCR of the menu bar checks that the Finder's menu is back: "View" or "Piedmont" in the left 200 pixels. Expander's own menu bar is "File iSupport".
3. Open DropStuff. OCR finds "Not Yet" in the registration dialog; the script clicks it and checks the dialog is gone.
4. Quit DropStuff and check that the Finder is in front again.
5. After shutdown, read the emulator's own disk with `hfsutils`. The decoded `Carbon Test Note` must be there, with type `TEXT`/`ttxt` and exactly the original bytes.

**Files under test (old names):** `CarbonLib.pef` 39,712 bytes, SHA-256 `b8a5b311…`; `CarbonNetworking.pef` 2,528 bytes, SHA-256 `e53e3d12…`. Copies are in `build/carbon_poc/tested_20261218/`.

| Machine | Run | Decoded, bytes match | Finder in front after the decode | DropStuff "Not Yet" (found at) | DropStuff quits to Finder | Exceptions (`0x044d`) | Debug messages (`0x0451`) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `pm7500` | `20261218_125212_pm7500_carbonpoc` | **Pass** | Pass | Pass (469, 351) | Pass | 0 | 26 |
| `pmg3dt` | `20261218_125638_pmg3dt_carbonpoc` | **Pass** | Pass | Pass (469, 351) | Pass ¹ | 0 | 26 |
| `pm7100` | `20261218_130429_pm7100_carbonpoc` | **Pass** | Pass | Pass (469, 351) | Pass ¹ | 0 | 26 |

¹ **The in-run check said False here; the frames show the Finder.** On the full menu-bar width, tesseract read no words at all in these two frames. The check now reads the left 200 pixels. Re-run on every saved frame of the three runs (`recheck.json` in each run folder), it reads:
- True for all four frames where the Finder is in front;
- False for both frames where DropStuff is in front.

The 26 debug messages are the same on all three machines, and all are items in §6:
- **15 in StuffIt Expander:** one Folder Manager −35 pair, the `_ePBHGetDirAccessSync` message and 13 Control Manager asserts;
- **11 in DropStuff:** four Folder Manager −35 pairs and three `CoreClassicButtons.c` asserts.

One boot per machine, one emulator at a time, memory gate each time; goldens unchanged.

**Renamed files, 2026-12-23 (`pm7500` only):** run `20261223_110032_pm7500_carbonpoc`, on the same test disk with only the two libraries swapped for `OpenCarbon` and `OpenCarbonNetworking`: PASS on every step, 0 exceptions, 26 debug messages, as above. D11E4 finds a library by its fragment name, whatever its file is called.

## 6. Open items and limits

The debug log shows these messages. None of them stopped a test.

1. **Folder Manager error −35** ("no such volume"; `FolderMgr.c` lines 776 and 2877, `CantMakeRootObj`), at every Carbon launch.
   - **Cause (`VERIFIED`, from the code):** both programs pass the Carbon domain constants to `FindFolder` as the volume, as well as the classic −32768 (system disk). D11E4's Folder Manager takes these values as volume numbers. Expander's arguments are −32763 (user) twice, −32764 (network), −32765 (local), −32766 (system) and −32768 six times.
   - **Fix (not done):** an OpenCarbon `FindFolder` that maps the domains to the system disk. It needs either an `elf2pef` way to export a wrapper under the name it imports, or a run-time symbol lookup.
2. **One control StuffIt Expander creates is rejected** by D11E4's Control Manager. The asserts are `Controls.c` line 942, "`exception_NewControlRefWithProcID_MapDefProcReference_Fail`", followed by a series of `ControlAccessors.c` asserts on the missing control.
   - `VERIFIED`: Expander imports `RegisterControlDefinition` (answered "not available" here), and its custom `CDEF` resources 137 and 160 are 68K code.
   - `HYPOTHESIS`: the rejected control is one of these custom controls, and a real `RegisterControlDefinition` would fix it.
3. **DropStuff:** three or four `CoreClassicButtons.c` line 590 asserts per launch (cause `UNKNOWN`).
4. **StuffIt Expander:** "`_ePBHGetDirAccessSync: Not implemented`", from D11E4's `Files` (an AppleShare access-rights call).
5. **Observed once:** Cmd-Q with DropStuff's registration dialog open typed "q" into the Name field (`122125_pm7500_carbon5`). Whether Mac OS 9 does the same is `UNKNOWN`.
6. **Not covered:**
   - the areas in §3.3;
   - any Carbon program other than the two Aladdin programs;
   - archiving (DropStuff only reached its dialog);
   - StuffIt Expander's own windows and preferences.
7. **Not shipped:**
   - the libraries are in no image, and neither patcher adds them;
   - the StuffIt Engine is Aladdin software from the owner's CD and is never committed;
   - users would install it themselves, the same way.
8. **Harness:** the PPC Testers launch runner's "alive" heuristic reported False for runs where the Finder recovered. The end-to-end test checks the Finder's menu with OCR instead.

## 7. Assessment for GM-3 (was LT-3)

- **Within reach:** Carbon programs from 1999–2001 that were built to run on Mac OS 8.6/9 with CarbonLib and use the classic calls Carbon kept. For these, most of the work is the re-export table, which a script derives from the programs' own import lists. The rest is a few dozen accessors and "not available" answers. Each new program needs a survey (§2) and a few boots.
- **Long-term:** Carbon programs that depend on Mac OS X-era services: Carbon Events, Core Foundation beyond stubs, ATSUI, Navigation Services dialogs, `FSRef`, Carbon Printing, the HIToolbox. These overlap GM-2's Appearance, Navigation, HFS Plus and TCP/IP work. That is why the owner placed GM-3 after GM-2.
- **Next steps, if the work continues:**
  1. the `FindFolder` domain mapping;
  2. a real `RegisterControlDefinition`;
  3. survey more Carbon programs from the period to grow the re-export table;
  4. decide with the owner whether and how OpenCarbon reaches the images (probably the end-user patcher, like the Debugger Switch).

## 8. Reproduction

From `copland-os/` on the reference host:

```bash
make build/pef/OpenCarbon.pef build/pef/OpenCarbonNetworking.pef
build/Release/tools/host/mkcfmapp build/pef/OpenCarbon.pef --name CarbonLib --file-name OpenCarbon --library --creator CpCL --out build/opencarbon/OpenCarbon.bin
build/Release/tools/host/mkcfmapp build/pef/OpenCarbonNetworking.pef --name "Apple;Carbon;Networking" --file-name OpenCarbonNetworking --library --creator CpCL --out build/opencarbon/OpenCarbonNetworking.bin
```

`--name` is the lookup name and must stay as it is; `--file-name` is the name of the file on the disk. Create `build/opencarbon/` first.

Then copy both files into `Mac OS Folder:System Libraries` on a scratch copy of an image (never a golden), with `hcopy -m`. The test images, the Engine extraction and the end-to-end script are scratch tools in `build/ppc_testers_20261218/`:
- `make_carbon_images.sh`;
- `carbon_poc_test.py`;
- the import mapping `carbon_map.py`, from which `build/carbon_poc/gen_manifest.py` wrote the manifest, now `config/pef/opencarbon.json`.

They read the owner's archives and are not part of the repository.

## 9. Evidence index

| Claim | Class | Source |
| --- | --- | --- |
| Only 2 of 13 PPC Testers programs import `CarbonLib` | `VERIFIED` | `pefdump` of the 13 code fragments |
| D11E4's `InterfaceLib` is 2,477 re-exports | `VERIFIED` | `pefdump` of D11E4 `InterfaceLib` |
| Baseline: DropStuff stops with −2804 "Can't load CarbonLib" | `VERIFIED` | run `20261218_105734_pm7500`, frame `dropstuff6_1_launch` |
| Unresolved optional import = null transition vector, `NewIOCompletionUPP` | `VERIFIED` | run `114927`, `0x044d` frame, call-site match in both programs |
| Version check `Gestalt('cbon')` ≥ `0x104` | `VERIFIED` | StuffIt Expander code+`0x1A78`; run `120007` alerts |
| Thread callbacks must stay plain pointers | `VERIFIED` | run `120727` (crash at `0xAAFE0700`), run `121625` (gone) |
| `OTInetGetInterfaceInfo` called without a check | `VERIFIED` | run `121625`, call-site match code+`0x34860` |
| Each library provides exactly the imported names | `VERIFIED` | `pefdump` of both libraries against all 30 fragments |
| End-to-end result on three builds: byte-exact decode, DropStuff to its dialog and back, no exception | `VERIFIED` | §5 runs `125212`, `125638`, `130429`; frames and `results.json`/`recheck.json` |
| `FindFolder` receives Carbon domain constants | `VERIFIED` | `li r3` values before each call to its glue, both programs |
| The rejected control is a custom `CDEF` | `HYPOTHESIS` | §6 item 2 |

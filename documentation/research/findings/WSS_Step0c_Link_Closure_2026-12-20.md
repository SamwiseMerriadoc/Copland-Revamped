# WSS Step 0c: Link Closure (WS-L) of the Corpus Against the Three Goldens

| Field | Value |
| --- | --- |
| Date | 2026-12-20 |
| Author | Claude (Opus) |
| For | [Whole-System Suite](../../testing/B4_Whole_System_Test_Suite_Design.md) family WS-L (design §4.1), build step 0 ([ADR-0012](../../decisions/architecture-decision-records/ADR-0012-whole-system-test-suite.md)) |
| Method | Static, no emulator: `wsscorpus links` (C99, `tools/host/wsscorpus/links.c`) follows each corpus program's PowerPC imports through its own folder and the golden's `Mac OS Folder`, and predicts the loader's result. `make wss-links` runs it on every current golden. |
| Images | pm7500 `86635e03…`, Gossamer `1b058230…`, pm7100 `20ca8604…` (the goldens promoted 2026-12-19), read-only; hashes the same after the runs |
| Status | Done. WS-L passes on all three goldens: 34 rows agree with the manifest, 4 rows have no expected result yet, none differs. |

## 1. Short answer

WS-L predicts, without booting, which corpus programs stop at the Code Fragment Manager and with which message. Every prediction that can be checked against an earlier run is right:

| Program | Predicted by WS-L | Seen on screen (earlier runs) | Match |
| --- | --- | --- | --- |
| Internet Explorer 5.1.7 | −2804 Can't load OTInetClientLib, from RadioStream, from MacIE (Release) | −2804 "Can't load OTInetClientLib, from RadioStream, from MacIE (Release)" ([PPC Testers](PPC_Testers_2026-12-18.md) §1, `fix2` runs, 3 of 3) | Word for word |
| SoundApp PPC 2.6.1 | −2807 Can't resolve TEGetHiliteRgn from DragLib | −2807 "Can't resolve TEGetHiliteRgn from DragLib" (§5, runs `20261218_170103_pm7500_ia` and the two others) | Word for word |
| StuffIt Expander 6 | −2804 Can't load CarbonLib, from StuffIt Expander.int | −2804, `CarbonLib` missing (§1) | Library and code |
| DropStuff 6 | −2804 Can't load CarbonLib, from DropStuff | −2804, `CarbonLib` missing (§1) | Library and code |
| WorldText | −2804 Can't load ATSUnicodeLib, from WorldText | −2804, `ATSUnicodeLib` missing (§1) | Library and code |
| WhatRoute 1.7 | −2804 Can't load OTInetClientLib, from WhatRoute 1.7 | −2804, `OTInetClientLib` missing (§1) | Library and code |
| Sherlock 2 | −2804 Can't load AppearanceLib, from Sherlock 2 | −2804, `AppearanceLib` missing (§1) | Library and code |

All 7 programs that stopped at the loader are predicted to stop there, with the right library (`VERIFIED`). All 12 PowerPC programs that started in earlier runs (one of them the Netscape 7.02 installer), and the Chooser, are predicted to load (`VERIFIED`). The other 14 rows have no PowerPC code: the nine 68K programs and five of the six installers. WS-L reports them as 68K and checks only that the manifest agrees.

The four bundled programs that have never been run as corpus programs are predicted to load: AppleTalk Setup, GXSlidemaster, MonitorsCP.ppc and StartupOpenTptATBC. That is a prediction, not a result, until WS-P runs them.

The results are the same on the three goldens, line for line.

## 2. The model

What `links` does, and how sure each part is:

| Rule | Evidence |
| --- | --- |
| A library is found by its fragment name: the member name in a `'cfrg'` 0 resource | `VERIFIED`: the loader messages name fragments ("MacIE (Release)", "RadioStream"), not file names |
| Only PowerPC members whose usage is import library, stub library or weak stub library can be imported; only data-fork members are read | Inside Macintosh's `'cfrg'` format. No member of another kind turned up: all 658 importable fragments on each golden are data-fork members and all are readable |
| Search order: the application itself, then the files in the program's own folder (not its subfolders), then every file under `Mac OS Folder` | `STRONGLY SUPPORTED`. The 7 loader messages and 13 loads above all come out right with this order. Copland's actual search list is `UNKNOWN`: the rule may be wider than the program's folder, or narrower than all of `Mac OS Folder`, without changing any result here |
| A library can import from its own program | `VERIFIED` by Netscape Communicator 4: its `NSPR` imports from "NetscapeCommunicator", the program itself. Without this rule WS-L wrongly predicted a −2804; with it, Netscape loads, as it did in the earlier runs |
| Libraries are prepared depth first in import order, before any symbol is resolved; a library's symbols are resolved before its importer's | `STRONGLY SUPPORTED`: Internet Explorer's chain message comes out exactly as the loader writes it. With every library present, the order among several missing symbols is a `HYPOTHESIS`: no corpus program has more than one |
| A required import is one that is neither a weak symbol nor in a weak library; anything weak and missing is counted, not reported as a stop | Inside Macintosh's PEF flags (`kPEFWeakImportLibMask`, `kPEFWeakImportSymMask`). Whether a symbol missing from a weak library that *is* present counts as weak is a `HYPOTHESIS`; no corpus program has that case |
| Version numbers are not checked (`oldImpVersion` and `currentVersion` against the `'cfrg'` versions) | A −2817 or −2818 version error would be missed. None was seen in any run |

## 3. What else the run found

- **QuickDraw 3D is installed twice.** Its three libraries are present twice in `System Libraries`, once under short names (`QuickDraw3D`, `RAVE`, `Viewer`) and once under the names with the garbled "™" that the image lineage findings already record ([Image Lineage](Copland_D11E4_Image_Lineage_and_EndUser_Patcher_Feasibility.md), line 77). Each pair has the same imports and exports (`VERIFIED`, `pefdump` listings identical), so which copy the loader picks does not matter here.
- **`MaxsBug` is imported weakly by a system library and is absent.** Every program shows "weak unresolved: 2 imports (1 libraries)" because of it. This is harmless (a debugger hook).
- **The Netscape 7.02 installer imports three Mac OS 8 libraries weakly:** `NavigationLib`, `AppearanceLib` and `IconServicesLib`, none of which D11E4 has. This fits its recorded failure, a call through an unresolved weak import (PPC Testers §4, illegal instruction at `0x12EA468`). Which of the 13 weak imports it calls is `UNKNOWN`.
- **Graphing Calculator 1.0b13 (1993 SDK) has a bad `'cfrg'`.** Its only member's `memberSize` is `0x6B7E` and its name is empty. D11E4 starts it anyway, so the loader does not use the last member's size. `ch_cfrg_read` accepts a bad size on the last member only.
- **Osaka's resource fork cannot be read.** The 114 bytes where its resource map should be are random. This agrees with the known D11 entry ("damaged in Apple's own D11E4 archive; not a defect", [ADR-0010](../../decisions/architecture-decision-records/ADR-0010-b3-closure-and-b4-carry-forward.md)). It is the only file under `Mac OS Folder` whose resource fork the reader refuses.

## 4. Numbers

| Count | Value (each golden) |
| --- | --- |
| Files under `Mac OS Folder` with a `'cfrg'` 0 | 425 |
| Importable PowerPC fragments | 658, all readable; 3 names appear twice (QuickDraw 3D) |
| Exports of those fragments (each fragment's own count, summed) | 27,153 |
| **M3** (design §6): exports that a corpus program imports | **2,483 of 27,153 (9.1 %)** |
| Libraries a native program reaches, counting what its libraries import | 225 (GXSlidemaster) to 282 (Netscape Communicator 4) |

The design's "664 fragments" was the earlier hand survey's count of **distinct fragment names of every kind** under `Mac OS Folder`, programs and plug-ins included (`build/ppc_testers_20261218/carbon_survey.py`, scratch, never committed; 15,644 distinct export names). The two counts measure different things.

M3 counts only imports made by a corpus program or by a library it ships with, not imports between system libraries.

## 5. How to run it

```bash
make wss-links                                  # all current goldens present; a missing one is a loud SKIP
build/Release/tools/host/wsscorpus links tests/wss/corpus/manifest.tsv \
    --golden assets/disk-images/copland_b3_piedmont_256mb_pm7500.img --verbose   # every missing import
```

`--fragments` lists the system's fragments with their export counts, and any resource fork that could not be read. The test `unit_wslinks` covers the model with synthetic fragments, asset-free (Rule 17).

## 6. Limits and next steps

- **WS-L says whether a program loads, not whether it runs.** Outlook Express and the Printer Utility load and then stop at their own alerts; that is WS-P's work.
- **Which library is missing is not yet compared.** A program expected at the loader passes as long as some required import is missing. To make a changed loader message a failure (decision 3: changed failures block), the manifest could later record the expected message.
- **Version checks** (§2) are the next refinement if a −2817 or −2818 ever appears.
- **WS-R** is the next WSS step.

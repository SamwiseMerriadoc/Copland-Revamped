# The Chooser quits at once on the 7500 and the Beige G3 (2026-12-19)

**Status:** dissected, not numbered (the owner numbers failures), not fixed. Fix options in §5.
**Machines:** `pm7500`, `pmg3dt` (fails); `pm7100` (works).
**Binary:** `Mac OS Folder:Apple Menu Items:Chooser`, data fork 100,707 B, SHA-256 `a957b03260a28ac1…`, code section at file offset `0x14d0` (offsets below are code-section offsets; Ghidra adds `0x10000000`).

## 1. Summary

Choosing the Chooser on `pm7500` or `pmg3dt` starts the program, which ends within about a second, with no window, no menu bar and no alert. The cause:
1. The Chooser's start-up (`ChooserApp::Initialize`) needs AppleTalk.
2. Open Transport's `OTAsyncOpenAppleTalkServices` on AppleTalk's default path returns **−3201 (`kOTNotFoundErr`)** on these machines.
3. On both, AppleTalk Setup offers only "Printer Port" (LocalTalk), and AppleTalk does not come up on that port in the emulator.
4. On `pm7100`, AppleTalk opens over the built-in Ethernet when the Chooser starts, and the Chooser works.

**The end-user debugger patch does not cause this** (`VERIFIED`). A fresh copy of the `pm7500` golden fails the same way, with the Debugger library's traps live and a host that answers them. The Study C addendum (§9) recorded the failure only under option (b), because it had not tested the golden.

## 2. What was run (`VERIFIED`)

Each run boots a fresh copy of the image (`chooser_trace.py`, git-ignored scratch runner on the stress environment). The host acknowledges and continues every debugger message and captures the registers and call chain of each one. The run then picks Apple menu ▸ Chooser, waits 40 s with a screenshot every 5 s, and presses Cmd-W.

| Run | Machine, image | Result |
| --- | --- | --- |
| `20261219_134229_chooser_golden_pm7500` | `pm7500`, golden copy | No Chooser window in 40 s. One message, at the pick (t = 82.45 s): "NB TeardownATConfig - gConfigor is not NULL", from the Chooser's process being torn down: `TaskStart` → `DoExecCFrag` → `InitializeProcess` → `StartApplication` → `CFragReleaseProcess` → … → `TerminateOneConnection` → AppleTalk's termination routine |
| `20261219_134548_chooser_golden_pm7100` | `pm7100`, golden copy | **The Chooser opens** (GX printers listed). At launch the emulator logs the MACE Ethernet being reset and its DMA started (t = 82.48 s). The same AppleTalk message comes **at Cmd-W** (t = 121.66 s), through the same call chain |
| `20261219_135115_chooser_appmenu_pm7500` | `pm7500`, golden copy | After the pick the application menu lists only SystemProcess and Finder: **no Chooser process** |
| `20261219_135338_chooser_atfirst2_pm7500` | `pm7500`, AppleTalk Setup opened first | Same as above |
| `20261219_135846_chooser_atswitch_pm7500` | `pm7500` | AppleTalk Setup's "Connect Via" pop-up holds **only "Printer Port"** |
| `20261219_140328_chooser_trapinit_pm7500` | `pm7500`, scratch copy with `Initialize`'s failure join (`0x2070`, `mr r3,r29`) changed to `tweqi r29,0` | Trap at `0x2070`; LR = `0x1f70`, the return from `SetupZoneScanner`; r3 = −3 |
| `20261219_140657_chooser_trapscan_pm7500` | `pm7500`, scratch copy, `ScanForZones`'s failure-only instruction (`0xa030`) changed to `trap` | Trap at `0xa030`; **r3 = r29 = `0xfffff37f` = −3201 (`kOTNotFoundErr`)**, the result of `OTAsyncOpenAppleTalkServices` |
| `20261219_140935_chooser_atswitch_pmg3dt` | `pmg3dt`, golden copy | Pop-up holds only "Printer Port"; no Chooser process after the pick (application menu); the same AppleTalk message at the pick |

The patched copies were scratch files under `build/`; the goldens were only read.

## 3. The path in the Chooser (read from the binary, `VERIFIED`)

- `ChooserApp::Run` (`0x1d74`) calls `Initialize` and returns at once if it fails. There is no alert on that path.
- `ChooserApp::Initialize` (`0x1e7c`) runs, in order: `SetupMenus`, `SetupWindow`, `SetupIconList`, **`SetupZoneScanner`**, `SetupEntityList`, `OTCreateNBPEntitiesEnumerator`, `SetupButtons`, `SetupDDPEventsNotifier`. Any failure jumps to `0x2070`, which returns 0.
- `SetupZoneScanner` (`0x27b0`) calls `OTCreateZonesEnumerator(0, 0, 0, &enumerator)` and turns any failure into −3.
- `OTCreateZonesEnumerator` (`0xaabc`) is linked into the Chooser itself. With no port given it uses the configuration `-3` (AppleTalk's default services path). It builds a `TZoneList` and calls `ScanForZones`, and returns −3201 if that fails.
- `TZoneList::ScanForZones` (`0x9fe0`) calls `OTAsyncOpenAppleTalkServices(config, 0, notifier, list)`. Here it returns −3201.
- `Run` would next poll `OTGetZonesCount` until AppleTalk answers. A Chooser that skips the zone scan would need that loop skipped too.

## 4. Why AppleTalk has no working port

- **`pm7500`:** the image carries Apple's Grand Central/MACE Ethernet driver (`Hardware Support:EthernetPCIBuiltIn`). DingusPPC's MACE model (`mace.cpp`) has no frame path (other-emulator study §6.3), and AppleTalk Setup offers no Ethernet port (`VERIFIED`). Why the Ethernet port is not offered is `UNKNOWN`; the driver failing against the minimal MACE model is the leading `HYPOTHESIS` (the boot log shows `MACE: unsupported transceiver interface 0x6 in PLSCC`).
- **`pmg3dt`:** the image has no driver for the G3's BMac Ethernet (study §6.1).
- **Printer Port (LocalTalk):** AppleTalk does not come up on it in DingusPPC. The emulator's printer port (ESCC channel B) has no back end attached; the debugger link uses channel A. Why the open fails there is `UNKNOWN`.
- **`pm7100`:** AppleTalk opens over the MACE behind AMIC (emulator log at the Chooser's launch), with no network attached.
- **On real hardware** a 7500 has working Ethernet and LocalTalk, so this is probably emulator-only on the 7500 (`HYPOTHESIS`; no real machine tested). A real Beige G3 would still lack the BMac driver, but LocalTalk on its printer port should open (`HYPOTHESIS`).

**The 12-15 menu sweep** recorded the Chooser opening on `pm7500` (a persistent play disk, after AppleTalk Setup had run). That was not reproduced on fresh copies, with or without AppleTalk Setup opened first. Why that session differed is `UNKNOWN`.

## 5. Fix options (the owner's choice)

| Option | What | Cost | Covers |
| --- | --- | --- | --- |
| A | **Patch the Chooser** so it runs without AppleTalk: skip the zone scan, the zone poll and the NBP entity list when AppleTalk cannot open, as a classic Chooser does with AppleTalk inactive. It still lists GX printers (PDFMaker GX, LaserWriter GX…) | Small: a few instruction changes in Apple's binary, marked `DEVIATION`; a goldens change, so a full CST on all current builds before promotion | All machines, emulator and real hardware |
| B | **Make the emulator's 7500 Ethernet work** well enough for Apple's driver (the MACE frame path from the Golden Master networking leg) | 2–4 weeks (study §6) | `pm7500` only; the G3 also needs a BMac driver |
| C | **LocalTalk in the emulator** (the printer port) | Large, and no use beyond AppleTalk | `pm7500`, `pmg3dt` |
| D | **Accept it** as an emulator limitation and document it | None | — |

Recommendation: A now, B with the networking leg.

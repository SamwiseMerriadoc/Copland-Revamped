# Survey: Other Copland Releases (D7E1, D9 Tools Edition, "8.0b5")

| Field | Value |
| --- | --- |
| Date | 2026-12-20 |
| Author | Claude (Opus) |
| Asked by | Owner, 2026-12-20: scan the archives in the new workspace folder `Copland (Other Releases)` and say whether anything in them is of use |
| Method | Read-only. Each archive unpacked into its own new folder under `build/other_releases/` (git-ignored); the CD image read with hfsutils (the image file is read-only); fragments listed with `pefdump`, `wsscorpus links` (`--fragments`, `--system`) and the pef-analysis skill's `tb_names.py`. Nothing from the archives was run. |
| Rule | These are Apple binaries and third-party downloads: **never committed** (AGENTS.md §4 rule 3). This note describes them; it quotes no more than names. |

## 1. What the three archives are

| Archive (SHA-256 prefix) | What it really is | Verdict |
| --- | --- | --- |
| `…Copland'' 8.0.D7E1 A).7z` (`394d87b1`) | **Copland D7E1**, June 1995: a "ScarecrowVolume" (Finder8, CFrags, applications, Apple's startup tests) and a "NonScarecrowVolume" boot folder (`ModernOS`: Kernel, CoreResources, CodeFragmentServer, file systems, `ModernOSLoader`) | Some use (§3) |
| `CoplandD9_ToolsEdition.zip` (`15955bbf`) | **"Copland Developer Release: Tools Edition"** CD (CDRM-1356420, © 1995; volume "Copland DR-Tools", made 1 November 1995; ISO MD5 matches the zip's `md5.txt`). Copland **D9** in debug and non-debug builds, MPW, Universal Interfaces 3.0, debuggers, documentation, a System 7.5 installer | **The useful one** (§2) |
| `…Copland'' 8.0.B5).7z` (`4b6820bf`) | **Not Copland.** A StuffIt archive of "Mac OS 8" beta 5 (May 1997, the shipping Mac OS 8 "Tempo"): an Apple Installer tome. WinWorld's title is wrong | No use (§4) |

The project had none of the D7E1 or D9 software before (`VERIFIED`, workspace search), only the D9 documents from Bitsavers.

## 2. The D9 Tools Edition CD

| Item | Use to us | Evidence |
| --- | --- | --- |
| **Copland D9 itself** (Oct 1995), debug and non-debug: `ModernOS` (42 files), the Copland volume's CFrags, BlueCFrags, servers and applications: 263 distinct program and library names in the debug build, 196 of which are also names of D11E4 library files | **High, for reverse engineering.** A second build of the same code, eight months older than D11E4, with names in its traceback tables (D9's debug `CoreResources`: 564 named functions; SHA-256 `9929c561…`). Where a D11E4 function fails, the D9 version shows what changed. D9 also has a PDM motherboard expert and `PDMVideo` (it ran only on the 6100/7100/8100), a second reference for the 7100 work | `VERIFIED` (listing, `tb_names.py`) |
| **"No Debugger" fragments** (Extras): Apple's own replacements that remove every `Debugger()` and `DebugStr()` call from the system | **Medium-high, for the end-user (debugger-free) mode.** They keep the same exports and empty the code: `Debugger` 8,096 → 4,496 B, `InstrumentationBundle` 45,728 → 2,800 B with one import left, `BootUtilities` 10,656 → 6,656 B and `NuLibraries` 55,536 → 36,448 B, each with the same exports as its debug version. D9's `Debugger` has 4 exports and D11E4's has 18, so the files cannot be reused, but the design can: a D11E4 `Debugger` library of our own, same 18 exports, bodies that return. The read-me also names four fragments, not one: debugger calls live in more than one library | `VERIFIED` (`pefdump` of both versions) |
| **`PreemptiveLib.stub` and `CooperativeLib.stub`** (Universal Interfaces 3.0 Libraries) | **Medium, for WS-A and WS-K.** Apple's D9 list of what a preemptive task may call: 22 libraries and 875 exports, against 120 libraries and 7,056 exports for cooperative (application) code. The WSS design leaves "may Toolbox calls be made from preemptive tasks" `UNKNOWN` (§8); this answers it for D9. For D11E4 it is a cross-check of the headers' API classes, not proof | `VERIFIED` (`wsscorpus links --system --fragments`) |
| **MacsBug for Copland** and its library **`MaxsBug`** | **Medium, for the 68K (FBB) failures, if it runs.** The read-me says it debugs emulated (68K) code only: A-trap breaks, entered at each context creation. D11E4's `MixedMode` still imports `MaxsBug` and `UnimplementedATrapHandler` from a weak library `MaxsBug` (every WS-L run reports it missing), and D9's `MaxsBug` exports both. All of `MaxsBug`'s own imports exist in D11E4 under the same library names except one: `PoolAllocateDefault`, which D9 takes from `NuLibraries` and D11E4 exports from `Pools` | Names `VERIFIED`; that it works on D11E4 is a `HYPOTHESIS` (no boot test) |
| **KernelView** (Extras): CPU use per task and disk I/O | Low-medium: a ready-made task monitor. WS-L predicts −2804 "Can't load NuLibraries, from KernelView". Of its 22 `NuLibraries` calls, 21 exist in D11E4 (in `Kernel`, `Synchronization`, `Pools`, `Timing`, `DriverServicesLib`); `LookupService` does not. Every other import resolves. The structures it reads (task information) may differ between D9 and D11E4 | `VERIFIED` (WS-L); behaviour `UNKNOWN` |
| **Universal Interfaces 3.0 (D9)** | Medium, for reverse engineering: 14 headers the project's D11E4 set lacks, among them `Pools.h` (D11E4 has a `Pools` library and no header), `FileSystems.h`, `FileSystemsTypes.h`, `HFSFileSystem.h`, `BackingObjectProviders.h`, `Workspaces.h`, `Agents.h`. Older than the D11E4 set (194 headers against 351), so a guide, not ground truth | `VERIFIED` (name comparison) |
| **Release notes**: Apple's known-bug list for D9 | Low-medium: leads for WSS cases. Some sit next to failures we have had: one asks for separate trap-table glue entry points for two TextUtils calls (FBB-14 is about the trap table), another reports a crash on Get Info of a font suitcase (fonts: F-34) | `VERIFIED` (read) |
| **MPW** with MrC, MrCpp, PPCLink, PPCAsm, MakePEF, DumpPEF, DumpXCOFF, SC, Asm, Rez | Low. Apple's own toolchain of the time (MrC built D11E4). It runs only on a Mac (the 68K tools on the q800 reference), so it can never be part of our build (ADR-0009); at most a cross-check of `pefdump` against DumpPEF, or of our code generation against MrC's | `VERIFIED` (listing) |
| Documentation (10 PDFs) | Low. Nine have exactly the same text as the Bitsavers copies already in `assets/reference/copland_bitsavers/D9_19950530/` (word-for-word comparison). The tenth, "Installing & working w/Copland" (18 pages), is new: D9 installation, the "No Copland Mount" file, and the two-machine Power Mac Debugger setup over the modem port | `VERIFIED` |
| Power Mac Debugger 2.1d8 | Low: older than the 2.1d13 the project already has ([host protocol](Power_Mac_Debugger_2.1d13_Host_Protocol.md)) | `VERIFIED` |
| DbgExt (`RMCDUMP`, `SNSCONSUMERS`, `SNSDISTRIBUTORS`, `TTRACEDUMP`), sample code (Sprocket, TESample), a System 7.5 installer, Acrobat Reader 2.1 | Low | — |

## 3. D7E1 (June 1995)

- **Use: low to medium, for code archaeology.** A third data point, older than D9: the same `ModernOS` components under the same names, an early Finder (`Finder8`), early `AppearanceCP`.
- **Apple's own startup tests.** `Startup Tests` holds six test programs: `CoreResStartupTest` (and a "Full" variant), `SampleTest`, `SampleVtxTest`, `ScriptTests` and `SysLogTest`. Their other folders are empty. The D9 CD's file list has no such folder, and the D11E4 fragments already extracted for analysis (`build/ghidra/bin/`) do not contain the string, so the mechanism looks D7E1-only (`STRONGLY SUPPORTED`; D11E4 was not searched in full). The resource-manager test is the one worth a look for WS-R's case list.
- `Debugger`, `Debugger NOOP` and `Debugger no NOOP` in its CFrags show the no-debugger idea already existed in mid-1995.

## 4. "8.0b5"

Mac OS 8 beta 5 (May 1997): an Installer tome (48 MB unpacked) of the shipping Mac OS 8, not Copland. Its libraries (Appearance Manager and others) are built for the classic system; the Mac OS 9 libraries failed on D11E4 because they sit on Mac OS 9's own QuickDraw ([PPC Testers](PPC_Testers_2026-12-18.md) §2), and these most likely would for the same kind of reason (`HYPOTHESIS`). Not unpacked further.

## 5. One shared piece of work

KernelView and MacsBug for Copland both stop only at the library name `NuLibraries`, D9's name for calls that D11E4 spreads over five libraries. A small library of our own named `NuLibraries` (C99, built with our toolchain; about 22 forwarding entry points and a stub for `LookupService`) would let both load. Whether they then *work* on D11E4 needs a boot test on a scratch image (`HYPOTHESIS`).

## 6. Where the files are

- The archives: workspace root, `Copland (Other Releases)/`, as given.
- Unpacked: `copland-os/build/other_releases/` (git-ignored): `d9/` (the CD image), `d7e1/`, `b5/`, the CD's listing `d9_list.txt`, the PDFs `d9_pdf/`, read-me files `d9_txt/`, fragments copied for analysis `d9_frag/`, and a D11E4 export index `d11e4_exports.tsv` (21,846 rows).

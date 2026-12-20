# WSS Step 0a: Resource Types D11E4 Parses When a File Is Opened

| Field | Value |
| --- | --- |
| Date | 2026-12-20 |
| Author | Claude (Opus) |
| For | [Whole-System Suite](../../testing/B4_Whole_System_Test_Suite_Design.md) family WS-R (resource fuzzing on open), build step 0 ([ADR-0012](../../decisions/architecture-decision-records/ADR-0012-whole-system-test-suite.md)) |
| Method | Static: a call-graph walk from each open entry point over direct calls (`bl`) in four D11E4 fragments, listing every four-character code each reachable function builds. A scratch script, `build/wss_step0/fourcc_reach.py`, never committed (ADR-0009). No emulator run. |
| Status | First survey. A lower bound: indirect calls (C++ virtual calls, function pointers) are not followed. |

## 1. Short answer

When D11E4 opens a resource file, five places read resource **contents** that the file's author wrote. WS-R must fuzz at least these types, and the resource map itself:

| # | Where (fragment, function) | When | Types read by content | Known failure |
| --- | --- | --- | --- | --- |
| 1 | `CoreResources`, `DetermineLocalization` (server side) | Every open | `'lang'` | [F-33](../../failures/F-33_printer-utility-lang-resource.md) |
| 2 | `Resources`, `RsrcFile_Open` → `LoadDirectory` (client side) | Every open | The resource map: type list, reference lists, names | FBB-10 (the shadow map) is near this |
| 3 | `FontObjectsBundle`, `_eFORegisterFontsInFile` | Files that hold at least one `'FOND'` | `'FOND'`, `'FONT'`, `'sfnt'` | [F-34](../../failures/F-34_macbench-fond-registration.md) (`'FOND'`) |
| 4 | `Resources`, `RsrcDir_LoadData` → `RsrcDir_LoadCompressedData` → `DecompressDonnResource` / `DecompressGreggyResource` | When a compressed resource is loaded | Compressed resource data (two formats) | — |
| 5 | Finder, `TDisk::InstallBundle` and `TBundle` | The first time the Finder meets a program | `'BNDL'`, `'FREF'`, `'ICN#'`, `'ics#'`, `'icl8'`, `'icl4'`, `'ics8'`, `'ics4'` | F-33 and F-34 both came in by this path |

The design's guesses `SIZE`, `vers` and `cfrg` (design §4.2, `HYPOTHESIS`) were **not** found on the open path. They are read at launch or by Get Info, so they belong to WS-P and WS-G, not to WS-R.

## 2. Evidence

Fragments: the D11E4 originals extracted for analysis (`build/ghidra/bin/`, local only). Offsets are into each fragment's code section. All `VERIFIED` by disassembly unless marked.

| Fragment | SHA-256 (prefix) | Size |
| --- | --- | --- |
| `CoreResources` | `cb7c28c4faa4d5e1…` | 164,800 B |
| `Resources` | `de4ebde40db00fe3…` | 90,082 B |
| `FontObjectsBundle` | `3695f54e541f056a…` | 69,568 B |
| `Finder` | `96ec7d7b9afd09b4…` | 1,714,873 B |

### 2.1 Server side, every open

From `OpenResFileCommon`, `_eRMCOpenResFile` and `_eRMCOpenResFileGivenBackingID` (depth 6, 55 functions reached), the only resource type built is `'lang'`, in `DetermineLocalization` at +0xB1B0, +0xB24C and +0xB4EC: the three sites F-33 found. The other codes on that path are allocator tags (`'rmcs'`, `'aloc'`) and File Manager property names (`'frk#'`, `'fmgr'`, `'onam'`, `'valu'`). This cross-check is why the scan is trusted for the rest.

### 2.2 Client side, every open

From `RsrcFile_Open` and `ModernOpenResFileCommon` (depth 6, 49 functions):
- `RsrcFile_Open` +0x9D3C–0x9D44 calls `RsrcDir_TypeExists` with `'FOND'`. Only when a `'FOND'` exists does it call `_eFMRegisterFontsInFile` (+0x9D58) and store the result in the file record (+48). So font registration runs only for files with at least one `'FOND'`.
- `LoadDirectory` (+0x82BC) and `RsrcDir_New` load the map.
- `RsrcDir_LoadData` (+0x5B88) → `RsrcDir_LoadCompressedData` (+0x5EDC) → `DecompressGreggyResource` (+0x610C) and `DecompressDonnResource` (+0x63F8) are statically reachable from `RsrcFile_Open` (depths 4–6). Whether an open alone runs them (for example for a preloaded compressed resource) is `HYPOTHESIS`; any later load of a compressed resource does.
- Every other code on this path is the library's own tag `'rsrc'` and a few list tags (`'file'`, `'filn'`, `'dirc'`, `'iter'`).

### 2.3 Font registration

`_eFORegisterFontsInFile` itself builds `'FOND'` (+0x9478, +0x94BC), `'FONT'` (+0x95B8, +0x9604) and `'sfnt'` (+0x995C, +0x99A0). Its callees down to depth 8 (29 functions) add only memory tags (`'FObj'`, `'FMR '`, `'fmhd'`, `'fmtl'`, `'fols'`). The `'FOND'` path is dissected in the F-34 deep dive. What registration reads from `'FONT'` and `'sfnt'` resources is `UNKNOWN`: not traced yet.

### 2.4 The Finder's bundle reading

From `TDisk::InstallBundle` (+0x4F520, depth 5): `'BNDL'` in `InstallBundle` and `TDisk::FindBundle`; `TBundle::Make` reads `'BNDL'`, `'ICN#'` and `'FREF'`; `TBundle::Install` reads `'FREF'` and the six icon types; `TBundle::AddFileTypes`, `MapIconID` and `WriteBitmap` read `'FREF'` and `'ICN#'`. `'APPL'`, `'APPC'` and `'APPD'` there are file types, not resource types. Past depth 1 the walk reaches large unrelated parts of the Finder (Apple-event and menu code), whose codes are commands and properties, not resources.

## 3. Limits

- **Direct calls only.** Virtual calls are not followed: `CoreResources`' container classes (`TContainer`, `TModernContainer`, `TLangContainer`) validate through them. More types may be read there (`UNKNOWN`).
- **Statically reachable is not "runs on every open".** Each row of §1 gives the condition the code shows; WS-R's first runs confirm them.
- **Contents, not existence.** Only types whose bytes are interpreted count here; many more types are looked up by ID or counted.

## 4. What WS-R takes from this

- **Cases (a)–(f) of design §4.2** for `'lang'`, `'FOND'`, `'FONT'`, `'sfnt'`, `'BNDL'`, `'FREF'` and the six icon types.
- **Map cases** (bad type-list offset, bad name-list offset, a reference past the data, a map marked read-only).
- **Compressed-resource cases:** a resource with the compressed attribute and a malformed header for each of the two formats, loaded by `Get1Resource` after the open.
- **Two ways in**, as the design says: the in-guest runner's `HOpenResFile` (rows 1–4) and the Finder opening the folder (row 5).

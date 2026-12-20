# QuickDraw GX and OpenDoc in D11E4: What Ships (B4 survey)

| Field | Value |
| --- | --- |
| Date | 2026-12-19 |
| Author | Claude |
| Roadmap goal | B4: "native QuickDraw GX and OpenDoc live document containers" (B4 list item 2.4) |
| Sources | The `pm7500` B3 golden (listed through a scratch copy, read only); the D11E4 distribution folder and its release notes |
| Status | Survey only. Nothing was changed or run for it. |

## 1. QuickDraw GX: shipped, native (`VERIFIED`)

**On the golden image:**
- **System Libraries:** `GXBlits`, `GXCoreGraphics` (1,142,816 B data fork), `GXFonts`, `GXGlobals`, `GXGraphics`, `GXLayout`, `GXMath`, `GXMemory`, `GXMessages`, `GXTranslator`, `QuickDrawGXLib` and `Printing` (2,312,480 B). All are `shlb` shared libraries.
- **Extensions:** the printer drivers `CustomWriter GX`, `ImageWriter GX`, `ImageWriterLQ GX` and `LaserWriter GX` (`pdvr`), `PDDMaker GX`, `PrinterShare GX` and `QuickDraw GX OT Support`.
- **Preferences:** `QuickDraw™ GX Preferences`.
- **Programs and desktop items:** `GXSlidemaster` (in Mac OS 8 Applications) and a `PDDMaker GX` desktop printer.

**What the release notes say** ("Mac OS 8 (D11E4) Release Notes", Graphics section):
- "GX Graphics" is listed under the things currently in the system.
- Printing lists the four GX drivers and PrinterShare GX.
- Printing to networked LaserWriters works from GX-aware and non-GX programs, and printing to CustomWriter GX and PDDMaker works.

**Known problem (from the PPC Testers findings):** MacBench 5.0 takes the Finder down after a GX assert (B4 list item 2.8). Nothing else about GX has been tested in this project.

## 2. OpenDoc: not shipped (`VERIFIED`)

- No file whose name contains "OpenDoc" exists anywhere in the D11E4 distribution folder, nor on the golden image.
- What is there is **`SOMobjects™ for Copland`** (System Libraries, `shlb`) and `SOMNonBlueSupportLib`. SOM is the object system OpenDoc was built on, but SOM alone runs no OpenDoc parts.

## 3. What this means for the roadmap goal

| Part | State | What "native … live document containers" would take |
| --- | --- | --- |
| QuickDraw GX | In D11E4 as native libraries | A test plan: GX drawing, layout and printing from native and 68K programs, and a dissection of the MacBench assert |
| OpenDoc | Absent | Either Apple's OpenDoc runtime, which the project may not distribute ("we never distribute Apple files"), or a new OpenDoc-compatible container written by the project on top of D11E4's SOM. The second is a large piece of work, larger than the rest of B4's goals. |

**Decision for the owner:** keep OpenDoc containers in B4, move them to the Golden Master or the long-term plan, or drop them. GX testing can go ahead either way.

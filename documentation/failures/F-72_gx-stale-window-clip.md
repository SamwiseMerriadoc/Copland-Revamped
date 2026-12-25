# Copland D11E4 Beta B4 "Appalachia" — All-Machine QuickDraw GX Failure F-72 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F72-REPORT`  
**Date:** 2026-12-24  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`), in DingusPPC. The repair was run live on all three with Sounds & Monitors in front (section 4.2) and with a Finder window in front (section 4.3).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). Library `System Libraries:GXCoreGraphics`.  
**Status:** **FAILURE F-72 CLEARED; REPAIR VERIFIED LIVE ON `pm7500`, `pmg3dt` AND `pm7100` (window over the slide show: Sounds & Monitors and Finder windows); IN THE IMAGES FROM B4 BATCH 19 (gate: 6 of 6 slide show runs right on the three machines, 10 of 10 pictures each)**

**Failure-series note:** numbered F-72 by the owner, 2026-12-24.

Evidence classes (AGENTS.md rule 2): `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`. Run folders, logs, pictures, the run driver and the test disks are **not in git** (section 6); run IDs are the names of the run folders.

---

## 1. Executive Summary

- **Symptom (`VERIFIED`, three reference runs).** While the QuickDraw GX program GXSlidemaster plays its slide show, a window that opens in front of its window is painted over: the next slides are drawn across the contents of Sounds & Monitors, and stay on them after the window is moved.
- **Cause (`VERIFIED` by disassembly).** Windows tells QuickDraw GX about a changed window region by calling `GXUpdateGrafPort` in the program that caused the change. `GXCoreGraphics` keeps its client list and window list once per program, so there the other program's window is unknown and the notice is dropped. The drawing program keeps its cached clip.
- **Repair.** `goldenpatch` operation `gx_window_clip_follows_visrgn`: when `GXDrawShape` checks whether its cached clip is still current, appended code first compares the regions of the window being drawn into with what they were at the last draw, and if they differ does what `GXUpdateGrafPort` does.
- **Result (`VERIFIED`, one run per case).** With the repair, all 10 pictures of each of the `pm7500`, `pmg3dt` and `pm7100` runs are right, with 0 asserts and 0 task halts, while Sounds & Monitors was opened, moved and closed over the running slide show. With Finder windows in front instead, the fault showed without the repair on `pm7500` and `pm7100` (not on `pmg3dt` in that run), and all three runs with the repair are right.
- **Open.** The Finder-window runs on all three machines are still to run.

| item | value |
|---|---|
| Original D11E4 library | SHA-256 `798cef2fbd3586166cbe69f1e4eb7a8fcdc607bf42e21ae97460ec7600818cde` |
| Input of the operation (after `gx_reset_public_entry_depth`, F-48; the same file on all three batch 18 candidate images) | `a59ab5f4faacbd355d18498c804e83e248fff686d37f793c27582cae093c34cf` |
| Output | `16cb4b9774f5ac1203a7268ede192b2741e544d044216ca7adace8f77779a108` |
| Code section | file offset `0xAD90`, length `0xFA348`; shared between programs. The data section is one copy per program (share kind 1) |

## 2. Diagnostic Investigation & Reverse Engineering Findings

All offsets are code-section offsets of the library.

### 2.1 The notice is dropped (`VERIFIED` by disassembly)

The Windows library calls `GXUpdateGrafPort(0, window)` when it recomputes a window's visible region (callers include the visible-region calculation, showing and hiding a layer, `BeginUpdate` and `EndUpdate`). The routine starts at `+0xEE7D4` and returns at once when the calling program has no current GX client:

```
ee7e8:  lwz    r3,-5180(r2)     ; address of the current client
ee7ec:  lwz    r4,0(r3)
ee7f0:  cmplwi r4,0
ee7f8:  b      0xee9fc          ; return
```

It also returns when there is no current heap. A program that has a client still searches its own window list only (`LookupWindowInfo`, `+0xED9FC`). Sounds & Monitors and the Finder are not clients that know the slide program's window, so nothing happens for it.

### 2.2 The drawing program keeps its clip (`VERIFIED` by disassembly)

`GXDrawShape` (`+0xBC34C`) compares one global change number with the number stored in the drawn transform:

```
bc460:  lwz    r3,-9260(r2)     ; global change number
bc464:  lwz    r4,0(r3)
bc468:  lwz    r5,68(r1)        ; the drawn transform
bc46c:  lwz    r6,20(r5)        ; number at the last rebuild
bc470:  cmpw   r4,r6
bc474:  ble    0xbc488          ; nothing changed: keep the clip
```

Only when the number has moved is the clip rebuilt, down to `GetQDWindowClip`, which reads the window's visible region (`window+0x18`) and content region (`window+0x76`). `GXUpdateGrafPort` moves the number through `InvalidatePort` (`+0x939DC`) and sets the update bit in the port (byte `+4`). With the notice dropped, neither happens.

### 2.3 The data the repair reads (`VERIFIED` by disassembly)

- Current client: the pointer behind `-3692(r2)`. Client `+8` is its view port list, client `+28` its window records.
- View port: `+20` reference, `+32` next, `+168` window (for a window's view port); the parent port is stored 4 bytes before the port.
- Window record (`NewWindowInfo`, `+0xEE2E4`): 20 bytes, `+0` next, `+4` view port reference, `+8` window. No access to `+16..+19` was found (`STRONGLY SUPPORTED`: the routines that handle the record were read, not the whole library).
- Drawn transform: view port count at `+78`, references from `+80`.
- GXSlidemaster draws into a child of its window's view port, so the parents have to be walked (`VERIFIED`, its decompile).

### 2.4 Design choices and ideas rejected

| Idea | Finding |
|---|---|
| Windows gives no notice at all | `DISPROVEN`: it calls `GXUpdateGrafPort`; the call ends in the wrong program (2.1) |
| Walk all window records of the client | Rejected. Windows calls `GXUpdateGrafPort` only with code 0, never "dispose" (`VERIFIED`), so a record can point at a window that is gone. Only the windows being drawn into are read |
| Enlarge the window record for the stored sum | Not needed: the unused word `+16` holds it. Its first value is arbitrary, which costs at most one extra invalidation |
| Check at every drawing call | Not needed: the bitmap, glyph, text, picture and geometry paths all call `GXDrawShape` (`STRONGLY SUPPORTED`, static call lists). `TraversePicture` paints only when reached from it, after the check. Hit testing paints nothing; printing ports have no window |

No live experiment was made to rule out other causes before the repair; the cause rests on the code reading, and the live runs test the repair.

## 3. Code, Shim, or Patch Changes

`tools/host/goldenpatch/stage4b.c`, operation `gx_window_clip_follows_visrgn` (last in the table, all three machines). It accepts only the input file of section 1, returns without change on its own output and refuses anything else; it also checks the words at the patched site, at `InvalidatePort` and at the call glue.

| file offset | old | new |
|---|---|---|
| `0x30`, `0x34`, `0x38` (code section lengths) | `000fa348` | `000fa538` |
| `0x58` (data section offset) | `001050d8` | `001052c8` |
| `0xC71F0` (code `+0xBC460`) | `8062dbd4` | `4803dee9` (`bl +0xFA348`) |

124 words (496 bytes) are inserted at code `+0xFA348`. For each view port the transform draws into, and up to 16 parents of it, the appended code:

1. finds the program's own window record by view port reference and window pointer;
2. sums up the visible region, the content region, the port rectangle and the bounds origin of that window;
3. compares the sum with the word at `+16` of the record; if it differs, stores it, calls `InvalidatePort` and sets the port's update bit;
4. ends with the replaced instruction, so the comparison of section 2.2 runs as before.

It only reads the window and its regions, allocates nothing, keeps the non-volatile registers and calls no drawing routine. Nil and purged handles, odd or nil window pointers, a missing client and a missing record are passed over.

**Host tests** (`tests/unit/test_goldenpatch_rsrc_guard.c`, `gxclip_*`): wrong file, wrong word, wrong result, the expected bytes and a second run on a made-up library; the appended code run in the test interpreter over made-up records; the operation on the real input file where it is present. Op counts and the pinned `pm7500` golden hash (`166488f1d083430049e9a35b64a178f9bc0a409f6b5686693ddc2942e495c181`) were raised in the two full-build tests.

**Cost (estimate, not measured):** a few hundred instructions for each draw into a simple window.

**Risks.** A program that disposes of a window before disposing of the window's view port, and then draws into it, would have freed memory read. With two view ports on one window the library's `UpdateExternalWindow` uses the first record only; that behaviour is older than this repair.

## 4. Verification Matrix

### 4.1 The test

Disks: copies of the batch 18 candidate images, without the repair (reference) and with this operation alone. SHA-256 with the repair: `pm7500` `166488f1…c181`, `pmg3dt` `c81a9b3b…82f6`, `pm7100` `c76722a4…d99b`; `hfscheck` 0 problems, and only `GXCoreGraphics` differs from the reference. Each run has 128 MB, starts GXSlidemaster, brings the Finder to the front, opens Sounds & Monitors over the slide show and takes 10 pictures: the slides, the Finder, the panel at 2, 5, 10 and 20 s, after moving it at 3 and 10 s, after closing it at 3 and 10 s. The pictures were judged by eye. Which disk a run started from is taken from its queue line; the run's scratch disk is removed afterwards.

### 4.2 Live runs, 2026-12-24

| machine | disk | run ID | pictures with the slide show painted on a window in front | asserts / task halts | result |
|---|---|---|---|---|---|
| `pm7500` | reference | `20261224_170012` | panel at 5, 10, 20 s and both pictures after the move | 0 / 0 | **FAIL** (fault shown) |
| `pm7500` | repair | `20261224_170013` | none, 10 of 10 right | 0 / 0 | **PASS** |
| `pmg3dt` | reference | `20261224_165935` | panel at 5, 10, 20 s and both pictures after the move | 0 / 0 | **FAIL** (fault shown) |
| `pmg3dt` | repair | `20261224_165947` | none, 10 of 10 right | 0 / 0 | **PASS** |
| `pm7100` | reference | `20261224_180036` | panel at 5, 10, 20 s and both pictures after the move; also the Finder's `Copland HD` window before the panel was opened | 0 / 0 | **FAIL** (fault shown) |
| `pm7100` | repair | `20261224_180728` | none, 10 of 10 right | 0 / 0 | **PASS** |

The assert count leaves out the lines the test environment lists as known and harmless. At 2 s the panel is missing all or part of its contents in the reference runs and also in the `pm7100` run with the repair, so this is taken to be unfinished drawing (`STRONGLY SUPPORTED`); it is not counted either way. In the reference runs the Finder's `Control Panels` window behind the panel was not painted over; why the fault did not reach it there is `UNKNOWN`. An earlier `pm7100` reference run was stopped before its end and is not used.

### 4.3 Finder windows in front of the slide show, 2026-12-24

The same disks and steps, with the Finder's `Copland HD` window left in front first and then the `Control Panels` window opened, moved and closed (the last pictures show the `Mac OS Folder` window). The pictures were judged by eye. Every run took 10 of 10 pictures with 0 asserts and 0 task halts.

| machine | disk | run ID | pictures with the slide show painted on a window in front | result |
|---|---|---|---|---|
| `pm7500` | reference | `20261224_204652` | the `Copland HD` window | **FAIL** (fault shown) |
| `pm7500` | repair | `20261224_204614` | none | **PASS** |
| `pmg3dt` | reference | `20261224_204736` | none | fault **not shown** in this run |
| `pmg3dt` | repair | `20261224_204713` | none | no fault seen; proves nothing by itself |
| `pm7100` | reference | `20261224_204838` | the `Copland HD` window and the `Control Panels` window (not after the move) | **FAIL** (fault shown) |
| `pm7100` | repair | `20261224_204835` | none | **PASS** |

Why the fault reaches a Finder window in some runs and not in others is `UNKNOWN`; the pictures depend on when the next slide is drawn.

### 4.4 Not proven

- That the repair covers a Finder window on `pmg3dt` (the unrepaired run did not show the fault there).
- Picture items with their own view port lists, and whether the GXLayout library draws only through the entries of section 2.4 (`UNKNOWN`).
- A program that writes to the screen without QuickDraw GX is outside this repair.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row in [`LEDGER.md`](LEDGER.md), one line in `CHANGELOG.md`, the failures table of `documentation/README.md`, the development log and the status page.
- Next: the batch gate. The operation is in no promoted image.

## 6. Evidence Index

- Library: `GXCoreGraphics` with the hashes of section 1; disassembly of the input and of the patched file.
- Run folders named in sections 4.2 and 4.3, each with its pictures; the logs of the run driver.
- None of these is in git: the library and the disks are Apple's or derived from them.

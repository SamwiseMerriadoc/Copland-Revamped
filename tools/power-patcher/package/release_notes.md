A preview of the **Power Patcher** (version 0.4; it was called the Golden Patcher until 0.2). It makes a Copland D11E4 start-up disk for your Power Macintosh
(through a BlueSCSI adapter) or for an emulator, from your own copy of the release.
**No Apple or Copland files are included:** you need your own `Copland D11E4.sit` (the original
archive) and your Macintosh's ROM.

| Download | For | How to start it |
|---|---|---|
| `Power-Patcher-Windows-x64.zip` | Windows 10 or later, 64-bit | Unzip it and open `power-patcher.exe`. It is not signed, so Windows asks once: choose "More info", then "Run anyway". |
| `Power-Patcher-Mac-OS-X-arm64.zip` | Mac OS X 15 or later, Apple silicon | Open `Power Patcher.app`. It is not signed by Apple: the first time, open System Settings > Privacy & Security and choose "Open Anyway". |
| `Power-Patcher-Mac-OS-X-x86_64.zip` | Mac OS X 11.0 or later, Intel (tested on 15 only) | Open `Power Patcher.app`. It is not signed by Apple: the first time, open System Settings > Privacy & Security and choose "Open Anyway". |
| `Power-Patcher-Linux-x86_64.tar.gz` | Linux on x86_64 with GTK 4.10 or later | Unpack it and run `./power-patcher`. It needs GTK 4 and glib-networking, which desktop Fedora and Ubuntu have. |

The program connects to GitHub only when it needs the project's patch files and documentation.

**New in 0.4: the disk starts by itself.** It holds Copland and no other system: you hold no key and
type nothing, and **no System 7.5 disk is asked for any more**, on any machine. The first time, the
Mac restarts once by itself.

> **Before you use the disk in a real Macintosh:** on the 7200, 7500, 8500, 9500 and the beige G3 it
> **changes settings in the Mac itself**. At its first start it writes three Open Firmware settings
> (start automatically, the start script, the start command). To undo them, reset PRAM (hold
> Command-Option-P-R while the Mac starts), or type `set-defaults` and then `reset-all` in Open
> Firmware. A 7500 without the Copland disk then starts from its other disks as before (tested in the
> emulator; not shown yet for the beige G3: reset PRAM there before you take the Copland disk away). If the Mac shows a floppy disk with a question mark
> although the disk is connected, reset PRAM. **None of this has been tested on real hardware.**

In the emulator you no longer need start commands. The beige G3 needs the emulator built with the
project's patch file of this version.

**Also new: a download for Intel Macs.** Both Mac OS X downloads now also carry the licence text of
every library inside them.

**The disks it builds have more fixes.** Disks built by 0.4 also include:

- **Power Mac 7100: Copland starts every time.** Until now the second start stopped at the blinking
  floppy, because the Finder erased a number on the disk that this Mac needs (F-46).
- **GraphicConverter 2.0.6** starts: it crashed at launch (FBB-15).
- **Speedometer 3.06** starts, and no longer warns that it "has changed since it was created"
  (FBB-16, FBB-20).
- **SimpleText 1.3** works. It crashed at launch (FBB-17), and after that Copland threw away every
  click and key press meant for it (FBB-21).
- **Damaged files no longer bring the system down** in our tests (126 files, most of them damaged on
  purpose): a file with a damaged resource list or damaged compressed data is refused (F-35, F-36,
  F-38), and a damaged TrueType font no longer stops all other fonts (F-37).
- **Floating tool palettes** no longer grey their program's menus (F-45), and programs of an unusual
  file type can open windows (F-41).
- **The QuickTime 2.5 installer** no longer crashes at launch (FBB-14). It still cannot install: it
  stops later with "A disk error has occurred".
- **Resource files keep their length and date.** While a file was open, Copland lengthened it to a
  full 4 KB page and gave it a new date, even if nothing had changed. Lengths and dates now match
  System 7.5.5 (FBB-20).
- **Programs can create an Apple event before they know who will receive it**, as on System 7.5.5
  (F-40). Disposing a copy of an Apple event no longer crashes the program and the Finder (F-44).
- **Programs that keep parts of themselves in extra files** find them again: resource files put back
  by hand are searched (F-42), and a missing library call is there (F-43).
- **Calls that Copland did not know no longer end in a fatal error:** four calls of the Process
  Manager (FBB-22), and the ten missing forms of the calls that read or set a trap address
  (FBB-23). The QuickTime 5.0.5 installer now opens its window, but it cannot install yet.
- A Memory Manager call that failed now returns a defined error (-113) instead of a random value
  (part of FBB-19).

**If you use 0.3:** it still works, and the disks it builds are the same as before. **A Power Mac
7100 disk built by 0.3 very likely starts Copland only once** (F-46; seen with the project's own disk
of that time, not tried with a disk from 0.3). To get the fixes and a disk that starts by itself,
build a new disk with 0.4. **If you use 0.2, please move to 0.4: 0.2 no longer builds disks.**

**This is a preview.** Disks built by the Linux download, and by the Windows download run under
Wine, start up to the Finder in the DingusPPC emulator. The Windows and Mac OS X downloads have not
yet built a disk on a real Windows PC or Mac.

**Source.** The program is `tools/power-patcher` (GPL-2.0-or-later) at commit `@COMMIT@`, in
the "Source code" archives below. `hfsutils-3.2.6.tar.gz` is the source of libhfs, which is built
into it. Each download lists the source of everything it contains in `SOURCES.txt`.

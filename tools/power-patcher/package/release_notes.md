A preview of the **Power Patcher** (version 0.3; it was called the Golden Patcher until 0.2). It makes a Copland D11E4 start-up disk for your Power Macintosh
(through a BlueSCSI adapter) or for an emulator, from your own copy of the release.
**No Apple or Copland files are included:** you need your own `Copland D11E4.sit` (the original
archive) and your Macintosh's ROM.

| Download | For | How to start it |
|---|---|---|
| `Power-Patcher-Windows-x64.zip` | Windows 10 or later, 64-bit | Unzip it and open `power-patcher.exe`. It is not signed, so Windows asks once: choose "More info", then "Run anyway". |
| `Power-Patcher-Mac-OS-X-arm64.zip` | Mac OS X 15 or later, Apple silicon | Open `Power Patcher.app`. It is not signed by Apple: the first time, open System Settings > Privacy & Security and choose "Open Anyway". |
| `Power-Patcher-Linux-x86_64.tar.gz` | Linux on x86_64 with GTK 4.10 or later | Unpack it and run `./power-patcher`. It needs GTK 4 and glib-networking, which desktop Fedora and Ubuntu have. |

The program connects to GitHub only when it needs the project's patch files and documentation.

**New in 0.3.**

- **The Golden Patcher is now the Power Patcher.** Same program, new name: the downloads, the
  program and its window carry it. Delete the old Golden Patcher; the new program keeps its own
  cache folder, so it fetches the files again once.
- **It no longer breaks when the project changes.** Version 0.2 took the patch files from the
  newest state of the repository, but the helper programs beside it were built for the files of
  its own release. On 2026-12-20 the project changed one of those files, and from then on 0.2
  refused to build any disk ("the B3 patch step failed"). Version 0.3 downloads the patch files of
  the very state it was built from, so later changes to the repository cannot break it. (The
  documentation ZIP still comes from the newest state at every connection.) **If you use 0.2,
  please move to 0.3: 0.2 no longer builds disks.**
- **Operating-system fixes since 0.2.** Disks built by 0.3 include:
  - Disk Copy works on the Power Macintosh 7100 (F-31);
  - the Apple Printer Utility starts (F-33);
  - MacBench starts (F-34);
  - the Chooser opens without AppleTalk (F-30);
  - installers made with VISE no longer crash, and neither does the Finder when it opens an alias; the alias still
    shows an error instead of opening its folder (F-32, the Apple Event descriptor check);
  - a program that crashed no longer leaves its window drawn on the screen (FBB-13);
  - About This Macintosh works;
  - HyperCard's menus are sized correctly, and its menu dividers are drawn as lines (FBB-18);
  - the menu bar's milestone menu reads "Appalachia";
  - fixes in the BlockStorageServer (the disk-storage service);
  - two missing system functions, `NewGestaltValue` and `TEGetHiliteRgn`, are in, so SoundApp PPC runs.

**This is a preview.** Disks built by the Linux download, and by the Windows download run under
Wine, start up to the Finder in the DingusPPC emulator. The Windows and Mac OS X downloads have not
yet built a disk on a real Windows PC or Mac.

**Source.** The program is `tools/power-patcher` (GPL-2.0-or-later) at commit `@COMMIT@`, in
the "Source code" archives below. `hfsutils-3.2.6.tar.gz` is the source of libhfs, which is built
into it. Each download lists the source of everything it contains in `SOURCES.txt`.

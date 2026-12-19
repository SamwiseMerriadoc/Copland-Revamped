A preview of the **Golden Patcher**. It makes a Copland D11E4 start-up disk for your Power Macintosh
(through a BlueSCSI adapter) or for an emulator, from your own copy of the release.
**No Apple or Copland files are included:** you need your own `Copland D11E4.sit` (the original
archive) and your Macintosh's ROM.

| Download | For | How to start it |
|---|---|---|
| `Golden-Patcher-Windows-x64.zip` | Windows 10 or later, 64-bit | Unzip it and open `golden-patcher.exe`. It is not signed, so Windows asks once: choose "More info", then "Run anyway". |
| `Golden-Patcher-Mac-OS-X-arm64.zip` | Mac OS X 15 or later, Apple silicon | Open `Golden Patcher.app`. It is not signed by Apple: the first time, open System Settings > Privacy & Security and choose "Open Anyway". |
| `Golden-Patcher-Linux-x86_64.tar.gz` | Linux on x86_64 with GTK 4.10 or later | Unpack it and run `./golden-patcher`. It needs GTK 4 and glib-networking, which desktop Fedora and Ubuntu have. |

The program connects to GitHub only when it needs the project's patch files and documentation.

**This is a preview.** Disks built by the Linux download, and by the Windows download run under
Wine, start up to the Finder in the DingusPPC emulator. The Windows and Mac OS X downloads have not
yet built a disk on a real Windows PC or Mac.

**Source.** The program is `tools/golden-patcher-proto` (GPL-2.0-or-later) at commit `@COMMIT@`, in
the "Source code" archives below. `hfsutils-3.2.6.tar.gz` is the source of libhfs, which is built
into it. Each download lists the source of everything it contains in `SOURCES.txt`.

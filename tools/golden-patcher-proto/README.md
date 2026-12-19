# Golden Patcher prototype (version 0.2)

**Licence: GPL-2.0-or-later.** The prototype links GNU libhfs (hfsutils 3.2.6), so this
directory is GPL, unlike the rest of the repository (MIT). The licence text is in
[COPYING](COPYING). The shipped patcher will use the project's own MIT disk writer instead (owner
decision, 2026-12-02). Nothing outside this directory links or includes it, and libhfs itself is
not in the repository: `fetch_libhfs.sh` fetches Fedora's source package when the program is built.

This folder is **not** part of the main build (`make check`, CMake, CI); it has its own Makefile.
It is made for Fedora and RHEL (the first target; checked on Fedora, where the owner approved the
design on 2026-12-18) and for Ubuntu (24.04 checked, 2026-12-19). The Windows and Mac OS X ports
follow.

From the user's own `Copland D11E4.sit` (or the unpacked release folder) the program builds one
Beta B3 "Piedmont" **end-user** start-up disk for one machine. It is not a golden image and not the
Golden Master. Acceptance is a boot to the Finder, not a CST run.

## What the user chooses

| Choice | Values |
|---|---|
| Copland D11E4 | the `.sit`, a folder holding it, or the unpacked release (drop it on the window, or use the file browser) |
| Macintosh ROM | optional; a 4 MB ROM file. It selects the machine and is checked against it. It is not written into the disk |
| Machine | see the table below |
| Memory | the machine's sizes. On PCI machines and the beige G3 it sets the early kernel pool size (`--ram-ceiling-mb`) |
| Runs on | an emulator: `Copland_B3_EndUser_<machine>.img` (raw disk image). Real hardware with a BlueSCSI adapter: the same disk named `HD<id>0_512.hda` for the adapter's SD card, SCSI ID 0–6 |
| System 7.5 disk | NuBus machines only: the user's own hard-disk image with System 7.5. Apple's disk driver and the `itlc` and `KCHR` resources are copied from it, because the project ships no Apple files |

| ID | Machine | Memory (MB) |
|---|---|---|
| `pm7500` | Power Macintosh 7500/100 | 32–1024 |
| `pm7200` | Power Macintosh 7200/75 and 7200/90 | 32–512 |
| `pm8500` | Power Macintosh 8500/120 | 32–1024 |
| `pm9500` | Power Macintosh 9500/120 and 9500/132 | 32–1280 |
| `pmg3dt` | Power Macintosh G3 Desktop (beige) | 32–768 |
| `pm7100` | Power Macintosh 7100/66 and 7100/80 | 72, 136 |
| `pm6100` | Power Macintosh 6100 and Performa 6110CD–6118CD | 72, 136, 264 |
| `pm8100` | Power Macintosh 8100 | 72, 136, 264 |

## Patch files come from GitHub, on demand

The program holds no patch files. It connects **only** when the user presses "Get Patch Files from
GitHub" (window) or passes `--fetch` (command line); never at start-up, never during a build, never
afterwards. One connection:

1. reads the newest commit of the repository's default branch (3 API calls, no account, no token);
2. downloads the files a build needs (`config/pef/canonical/`, `config/pict/` and the patch scripts)
   and every documentation file, each checked against its git blob id;
3. builds `Copland_Documentation_<commit>.zip` from those files (links that leave the ZIP point to
   GitHub at that commit), replacing the ZIP of the previous connection.

Everything is kept in `$XDG_CACHE_HOME/copland-patcher` (usually `~/.cache/copland-patcher`). A
second connection downloads only files that changed. A build uses the files of the last connection
and copies the documentation ZIP next to the disk image.

## Build steps (`gp_build`)

1. check or unpack the release (`unar -k visible`);
2. Alpha and B2 patches (and the beige G3 file patches, by file and offset);
3. a fresh B2 disk (C99, libhfs);
4. the project's Python patch script from the downloaded files, with the full B3 option set, and the
   beige G3 identity step;
5. end-user stages: debugger assert traps off, the hidden "Debugger Switch" in
   `Mac OS Folder:Extensions`, the "Power Debugger" control panel in `Mac OS Folder:Control Panels`
   (left out with a note when the downloaded files do not hold it);
6. NuBus machines: Apple driver partitions and driver map, `itlc` and `KCHR`, the loader's `nvrm`
   resource and the boot block, as the project's 7100 builder does;
7. the output file for the chosen target;
8. the documentation ZIP and the report `Copland_B3_EndUser_build.txt` (machine, memory, target,
   SHA-256, commit).

The program never saves or shows the host's user name or machine name (`gp_redact()`).

## The window

GTK4. The title bar and the file dialogs are the system's. Inside the window the controls follow
Copland's Platinum look: gray face, black frames, beveled buttons, a ring around the default button,
pop-up menus with the double arrow, an X in a checked box. In dark mode the shapes stay and the
colours come from the system (window, text and field colours of the theme, and the system's accent
colour through the desktop portal; a change of scheme is followed while the program runs). Where the
portal reports no accent colour (Ubuntu 24.04), the accent is the theme's selection colour, so it
follows Ubuntu's accent setting. Font: the first of Charcoal, Virtue, ChicagoFLF, Chicago that is
installed; else the system's own font, bold for the controls and regular for the small text (on
Ubuntu: Ubuntu Sans). The program draws the pop-up menu's double arrow itself, so it needs no SVG
loader.

## Build (Fedora, RHEL, Ubuntu)

```sh
make            # command line; fetches + builds libhfs into build/patcher-proto/deps (no root)
make gui        # the window
make helpers    # copies enduserpatch and mkcfmapp from the checkout's build next to the program
```

| | Fedora, RHEL | Ubuntu |
|---|---|---|
| To build | `gcc`, `make`, `gtk4-devel` (the command line alone: `glib2-devel`) | `build-essential`, `pkg-config`, `libgtk-4-dev`; `cmake` for the two helper programs |
| To run | `python3`, `hfsutils`, `unar`, `glib-networking` | `python3`, `hfsutils`, `unar`, `glib-networking`, `ca-certificates` |

`fetch_libhfs.sh` takes libhfs from the distribution's own source package: `dnf download --source`
on Fedora and RHEL, `apt-get source` on Ubuntu. Ubuntu keeps source packages switched off, and
switching them on needs root; the script gives apt a private copy of the system's package sources
with source packages on, in the build folder. Nothing in the system changes, and apt checks the
archive's signatures as usual.

When the program runs, `hfsutils` gives it `hmount` and `hcopy`, `unar` unpacks a `.sit`, and
`glib-networking` carries the HTTPS download (a desktop installation has it). The two helper
programs (`enduserpatch`, `mkcfmapp`) must be beside the program or in the checkout's build.

## Use

```sh
./golden-patcher                      # the window
./golden-patcher-cli --fetch          # connect once; then:
./golden-patcher-cli --source "Copland D11E4.sit" --out ~/Copland --machine pm7500 --ram 128
./golden-patcher-cli --source "Copland D11E4.sit" --out ~/Copland --machine pm7100 --ram 136 \
    --target bluescsi --scsi-id 0 --system7 "System 7.5 HD.img"
./golden-patcher-cli --list-machines
```

For testers: `GP_COLOR_SCHEME=light|dark` overrides the system scheme; `GP_FILES_ROOT=<checkout>`
(window) and `--files <checkout>` (command line) take the patch files from a copland-os checkout;
`GP_TEST_TITLEBAR=1` draws GTK's standard title bar on a display with no window manager; the window
also takes `--rom --source --system7 --machine --ram --bluescsi --out --details`.

## What has been checked (2026-12-18 and 2026-12-19)

| Check | Result |
|---|---|
| Download from GitHub, empty cache, then again | VERIFIED: 14 patch files and 145 documentation files; a second connection at the same commit downloads nothing |
| Documentation ZIP against `make_docs_zip.sh` at the same commit | VERIFIED: same 145 files, same 85 rewritten links |
| Command-line builds for `pm7500` (128 MB), `pmg3dt` (128 MB), `pm7100` (72 MB, BlueSCSI name), patch files from a checkout | VERIFIED in DingusPPC: each starts up, runs a test program from the Finder, writes the crash log and saves the Power Debugger settings |
| Window: download, then build `pm7500` from the downloaded files | VERIFIED: image, documentation ZIP and report written |
| Download after the push of `14b7ceb` | VERIFIED: 15 patch files, 9 files downloaded, the documentation ZIP replaced; a `pm7500` build from the download holds the crash-log Debugger Switch (`65860c3d…`) and the Power Debugger (`f9fbac1a…`). Not boot-tested: the same two files passed in the checkout builds above |
| The program as first committed (2026-12-19): a `pm7500` build (128 MB) from the download at `14b7ceb` | VERIFIED: image `c1d4a8b47e06a8e3…` starts up to the Finder in DingusPPC, the Extensions window shows the Debugger Switch, 0 debugger events (session `20261219_000201_v2_publish_check_pm7500`) |
| Ubuntu 24.04.5 in a container (GCC 13.3, GTK 4.14.5), as an ordinary user: build | VERIFIED: libhfs from `apt-get source` (the same upstream archive as Fedora's, SHA-256 `bc9d22d6…`, with Debian's five fixes); both programs compile without warnings. The same in a second container that holds only the packages named under "Build" |
| Ubuntu 24.04: download, then `pm7500` (128 MB) from the command line and from the window | VERIFIED: 160 files downloaded; the documentation ZIP holds the same 146 files with the same checksums as on Fedora. The image (`ccbe560e…`) has the same step log as the Fedora build and differs from it in 296 bytes. It starts up to the Finder in DingusPPC on the Fedora host, Extensions shows the Debugger Switch, 0 debugger events (session `20261219_003120_v2_ubuntu_pm7500`). The window's own GitHub check and Build Disk wrote image, ZIP and report |
| Ubuntu 24.04: the window with Ubuntu's theme (Yaru), font and window buttons, on a virtual display | VERIFIED: light and dark. Dark mode was read from the settings portal with no tester setting, and followed when the setting changed while the program ran. The accent follows the Yaru accent (orange, blue). The system's file chooser opens |
| Ubuntu: a full desktop session (GNOME on Wayland), drag and drop, other Ubuntu releases, Debian | UNKNOWN: not tested |
| RHEL | UNKNOWN: not tested; every Fedora check above ran on Fedora 45 |
| Fedora after the changes of 2026-12-19 (double arrow drawn as PNG, font of the small text, `fetch_libhfs.sh`) | VERIFIED: the script builds the same libhfs code in a fresh folder as before; the window in light and dark shows the arrows and the same layout; its GitHub check and Build Disk wrote image, ZIP and report |
| `pm7200`, `pm8500`, `pm9500`, `pm6100`, `pm8100` | UNKNOWN: built by the same paths, not boot-tested |
| Other memory sizes | UNKNOWN: not boot-tested |
| Real hardware with a BlueSCSI adapter | UNKNOWN: no real-hardware test yet. The PCI machines and the beige G3 also need Open Firmware start-up settings that the program does not set |

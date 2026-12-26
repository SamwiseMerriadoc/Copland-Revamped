# Power Patcher prototype (version 0.4)

**Licence: GPL-2.0-or-later.** The prototype links GNU libhfs (hfsutils 3.2.6), so this
directory is GPL, unlike the rest of the repository (MIT). The licence text is in
[COPYING](COPYING). The shipped patcher will use the project's own MIT disk writer instead (owner
decision, 2026-12-02). Nothing outside this directory links or includes it, and libhfs itself is
not in the repository: `fetch_libhfs.sh` fetches its source when the program is built. The
StuffIt reader (`gp_sit.c`) holds format constants from The Unarchiver's XADMaster
(`XADStuffIt13Handle.m`, LGPL-2.1-or-later, which allows their use under the GPL; owner approval
2026-12-19): the five built-in code sets of StuffIt's method 13 and the code that describes the
others. Its decoder is this project's own.

This folder is **not** part of the main build (`make check`, CMake, CI); it has its own Makefile.
It is made for Fedora and RHEL (the first target; checked on Fedora, where the owner approved the
design on 2026-12-18) and for Ubuntu (24.04 checked, 2026-12-19). On Mac OS X and Windows the
window and the download run as well (2026-12-19; the owner approved the look). Those two were
checked only on GitHub's machines, and no image was built on either. Since 2026-12-19 the patch
step is the project's C99 `goldenpatch` (owner decision "Native route") and the program reads
`Copland D11E4.sit` with its own StuffIt reader (owner decision "Build our own reader"), so no
system needs Python, hfsutils or `unar` any more: see "Build (Mac OS X, Windows)".

From the user's own `Copland D11E4.sit` (or the unpacked release folder) the program builds one
Beta B4 "Appalachia" **end-user** start-up disk for one machine. It is not a golden image and not the
Golden Master. Acceptance is a boot to the Finder, not a CST run.

## What the user chooses

| Choice | Values |
|---|---|
| Copland D11E4 | the `.sit`, a folder holding it, or the unpacked release (drop it on the window, or use the file browser) |
| Macintosh ROM | optional; a 4 MB ROM file. It selects the machine and is checked against it. It is not written into the disk |
| Machine | see the table below |
| Memory | the machine's sizes. On PCI machines and the beige G3 it sets the early kernel pool size (`--ram-ceiling-mb`) |
| Runs on | an emulator: `Copland_B4_EndUser_<machine>.img` (raw disk image). Real hardware with a BlueSCSI adapter: the same disk named `HD<id>0_512.hda` for the adapter's SD card, SCSI ID 0–6 |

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

## The disk starts by itself

Copland is the only system on a disk the program builds: no System 7 disk is needed to build it or
to start it, no key is held and nothing is typed. The first time, the Mac restarts once by itself.

**Before you put such a disk in a real Power Macintosh:** on the Open Firmware machines (7200, 7500,
8500, 9500 and the beige G3) the disk **changes settings in the Mac itself**. At its first start it
writes three Open Firmware settings: start automatically, the start script and the start command (on
the Power Surge machines also the address the loader is read to). To undo them, reset PRAM (hold
Command-Option-P-R while the Mac starts), or type `set-defaults` and then `reset-all` in Open
Firmware. With the settings in place and the Copland disk taken away, a Power Macintosh 7500 starts
from its other disks as before (tested in the emulator); for the beige G3 that is not shown yet, so reset
PRAM there before you take the Copland disk away.
NuBus machines (6100, 7100, 8100) get no settings. If a Mac shows a floppy disk with a question mark
although the disk is connected, reset PRAM (the ROM's own setting for the disk driver type must be
in place). **None of this has been tested on real hardware.**

In the emulator no start commands are typed any more. The beige G3 needs the emulator built with the
project's patch file of the same version.

What is on the disk for this, besides Copland:

- our own SCSI loader (`source/boot/selfstart/loader.s`) and the SCSI Manager 4.3 driver of your own
  release (`'MDVR'` 48 of its "Drive Setup"), in two driver partitions after the volume;
- `'KCHR'` 0 and `'itlc'` 0 of the release's LocaleObjectsBundle in the System file;
- on Open Firmware machines our `'boot'` 2 (`source/boot/selfstart/boot2.s`), which stores the
  settings once. The start script of the 7200–9500 is Apple's `'ofpt'` 4177, read from your own
  release; the beige G3's is our own (`tools/boot/gossamer_selfstart.fs`);
- on NuBus machines the Mac OS Loader's own boot settings;
- one change in the boot block.

## Patch files come from GitHub, on demand

The program holds no patch files. It connects **only** when the user presses "Get Patch Files from
GitHub" (window) or passes `--fetch` (command line); never at start-up, never during a build, never
afterwards. One connection:

1. reads the newest commit of the repository's default branch (3 API calls, no account, no token);
2. downloads the files a build needs (`config/pef/canonical/`, `config/pict/` and `config/boot/`; until 2026-12-19
   also the Python patch scripts) and every documentation file, each checked against its git blob
   id. **The patch files come from the commit the program was built from**, not from the newest
   one (since version 0.3): the three helper programs beside the program (`goldenpatch`,
   `enduserpatch`, `mkcfmapp`) compile in the SHA-256 of those files, so files from a later commit
   would make every released program refuse to build as soon as the repository changed one of
   them (this stopped version 0.2 on 2026-12-20). The commit is the build-time macro
   `GP_PATCH_COMMIT` (`make GP_PATCH_COMMIT=<40 hex digits>`; the release workflows pass
   `github.sha`; `./power-patcher-cli --version` shows it). A local build leaves it empty and then
   takes everything from the newest commit, and says so in the log. Only the documentation always
   comes from the newest commit: the connection costs one more API call (the file list of the
   release's commit) when the two differ;
3. builds `Copland_Documentation_<commit>.zip` from the documentation files (links that leave the
   ZIP point to GitHub at that commit), replacing the ZIP of the previous connection.

The snapshot (`gp_snapshot`) therefore holds two commits: `patch_commit` (the patch files; the
build report names it) and `commit`, with `commit_date`, the documentation's.

Everything is kept in `$XDG_CACHE_HOME/power-patcher` (usually `~/.cache/power-patcher`, also
on Mac OS X; on Windows `%LOCALAPPDATA%\Microsoft\Windows\INetCache\power-patcher`: these are
GLib's cache folders). A second connection downloads only files that changed. A build uses the files of the last connection
and copies the documentation ZIP next to the disk image.

## Build steps (`gp_build`)

1. check the release: a `.sit` must have the original's SHA-256, and the program then reads it in
   memory with its own StuffIt reader (`gp_sit.c`: classic StuffIt, stored forks and method 13,
   every header and fork checked against the archive's own CRC-16); nothing is unpacked to disk. A
   folder unpacked with `unar -k visible` is read as it is;
2. Alpha and B2 patches (and the beige G3 file patches, by file and offset);
3. a fresh B2 disk (C99, libhfs);
4. the B3 patch set: the C99 `goldenpatch` in its end-user mode (`--end-user`), with the golden
   images' options, this machine's memory ceiling, the downloaded files and, on the beige G3, its
   identity step. Before 2026-12-19 this was the Python script `b2s_golden_patcher.py`; on the same
   fresh volume both give byte-identical images at every memory size the program offers (see the
   checks);
5. end-user stages: debugger assert traps off, the hidden "Debugger Switch" in
   `Mac OS Folder:Extensions`, the "Power Debugger" control panel in `Mac OS Folder:Control Panels`
   (left out with a note when the downloaded files do not hold it). Both are packaged with
   `mkcfmapp --require-quit-answer`: a program that says it takes high-level events, is not background
   only and does not answer them would keep Shut Down waiting, so the build stops instead;
6. the machine stage, so that the disk starts by itself (see above), all of it from the release and
   our own code;
7. the output file for the chosen target;
8. the documentation ZIP and the report `Copland_B4_EndUser_build.txt` (machine, memory, target,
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

On Mac OS X and Windows the inside of the window is the same and the frame is the system's:

| | Mac OS X | Windows |
|---|---|---|
| Title bar | the system's; the program sets its own appearance (light or dark Aqua), so the frame follows the scheme | the system's (`GTK_CSD=0`); in dark mode the program asks the system for the dark frame |
| Light or dark, accent colour | the user defaults `AppleInterfaceStyle` and `AppleAccentColor` | the registry values `AppsUseLightTheme` and `DWM\AccentColor` |
| Dark palette | fixed values of Mac OS X's dark appearance (window, text, field) | fixed values of Windows' dark mode (window, text, field) |
| Font of the controls | Krungthep, which ships with Mac OS X and has Chicago's Latin letters (after Charcoal, Virtue, ChicagoFLF, Chicago, if one is installed) | none of these ships with Windows: the system's font, bold |
| Small text, Details | Geneva, Monaco | the system's fonts |
| File dialogs | the system's open panel | the system's file dialog |

Both systems have no settings portal, so the program reads the two settings again every two seconds
and follows a change. It draws the "Details" triangle itself there, because GTK's own picture on
these systems is an angle bracket. On Mac OS X it draws with cairo unless `GSK_RENDERER` names
another renderer: with GTK's OpenGL renderer the window stayed empty for 10 to 15 seconds on
GitHub's virtual Mac (see the checks), and Apple has deprecated OpenGL.

## Build (Fedora, RHEL, Ubuntu)

```sh
make            # command line; fetches + builds libhfs into build/patcher-proto/deps (no root)
make gui        # the window
make helpers    # copies goldenpatch, enduserpatch and mkcfmapp from the checkout's build next to it
```

| | Fedora, RHEL | Ubuntu |
|---|---|---|
| To build | `gcc`, `make`, `gtk4-devel` (the command line alone: `glib2-devel`); `cmake` for the three helper programs | `build-essential`, `pkg-config`, `libgtk-4-dev`; `cmake` for the three helper programs |
| To run | `glib-networking` | `glib-networking`, `ca-certificates` |

`fetch_libhfs.sh` takes libhfs from the distribution's own source package: `dnf download --source`
on Fedora and RHEL, `apt-get source` on Ubuntu. Ubuntu keeps source packages switched off, and
switching them on needs root; the script gives apt a private copy of the system's package sources
with source packages on, in the build folder. Nothing in the system changes, and apt checks the
archive's signatures as usual.

When the program runs, `glib-networking` carries the HTTPS download (a desktop installation has
it). The three helper programs (`goldenpatch`, `enduserpatch`, `mkcfmapp`, the project's own C99
tools) must be beside the program or in the checkout's build. Python, hfsutils and `unar` are no
longer needed (2026-12-19).

```sh
make test       # the StuffIt reader's and the self-start parts' own tests: no Copland files
make selfstart  # only after a change to source/boot/selfstart: needs the m68k binutils
```

## Build (Mac OS X, Windows)

```sh
# Mac OS X, with Homebrew and Xcode's command-line tools
brew install gtk4 glib-networking
make && make gui

# Windows, in an MSYS2 "UCRT64" shell
pacman -S --needed make mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-pkgconf \
    mingw-w64-ucrt-x86_64-gtk4 mingw-w64-ucrt-x86_64-glib-networking mingw-w64-ucrt-x86_64-cmake
make CC=gcc && make CC=gcc gui
# the three helper programs, built from the checkout with MSYS2's CMake, then put beside the program
cmake -S ../.. -B ../../build/Release -G "MSYS Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build ../../build/Release --target goldenpatch enduserpatch mkcfmapp
make helpers
```

- **libhfs:** neither system has a source package of it, so `fetch_libhfs.sh` downloads the
  upstream archive `hfsutils-3.2.6.tar.gz` (Debian's copy, then a second address) and checks its
  SHA-256 (`bc9d22d6…`, the same archive Fedora and Ubuntu build from). It compiles libhfs's 12
  files directly, without the archive's 1998 configure script. On Windows libhfs's file access is
  the patcher's `hfs_os_win.c`.
- **Windows files:** `gp_win.c` holds what the core needs and Windows lacks (starting a program and
  reading its output, real paths, a work folder, replacing a file, removing a folder tree, the
  user's and the computer's name for the privacy rule). `gp_win.manifest` makes the C library take
  file names as UTF-8. The programs need MSYS2's `ucrt64\bin` in `PATH` to run; there is no
  packaged build yet.
- **Windows: the image build works, from the `.sit` itself.** The build needs only the three
  helper programs, which build on Windows, and the program's own StuffIt reader. Run under Wine on
  Fedora (not on Windows), the whole build of a `pm7500` image from `Copland D11E4.sit` ran as a
  Windows program, and the image starts up to the Finder (see the checks). Before 2026-12-19 the
  `.sit` needed `unar`, which Windows lacks (the only Windows build is the vendor's own,
  "slightly outdated"), and other Windows tools lose the resource forks.
- **Windows paths:** reading the `.sit` unpacks nothing to disk; below the output folder there is
  only the work folder with its disk images and a few small files, so the 260-character limit of
  Windows no longer matters for a `.sit`. A folder unpacked elsewhere is read where it is.
- **Mac OS X** needs nothing beyond GTK, so an image build should work there. It has not been run:
  the machines used for the checks may not hold a Copland release.
- `.github/workflows/patcher-ports.yml` is how both were built and looked at: it runs when started
  by hand and keeps the screenshots as an artifact (it also ran on the work branch `work/patcher-ports`,
  deleted 2026-12-19).

## Downloads (packages)

`package/package_windows.sh`, `package/package_macos.sh` and `package/package_linux.sh` pack the two
programs and the three helper programs into one download per system (owner decision 2026-12-19:
downloads for the repository's landing page). None holds an Apple or Copland file. Each carries a
README for the user, the GPL (`COPYING`) and `SOURCES.txt`, which names the source of every part.

| Download | What it holds | Needs on the user's computer |
|---|---|---|
| `Power-Patcher-Windows-x64.zip` | the programs and, from MSYS2's UCRT64 packages, the 81 DLLs they load (GTK 4, GLib, GnuTLS and their libraries; each package's licence files in `licenses\`), GLib's TLS module and settings schemas; 27 MB, 66 MB unpacked | nothing (Windows 10 or later, 64-bit); not signed, so Windows asks once ("More info", "Run anyway") |
| `Power-Patcher-Mac-OS-X-arm64.zip` | `Power Patcher.app`: the programs, Homebrew's GTK 4 and 51 libraries (`Contents/Frameworks`, made to load from there by `dylibbundler`), GLib's TLS module, settings schemas and Mozilla's list of trusted certificates (`Contents/Resources`); each formula's licence files in `licenses/<formula>`; signed ad hoc only; 13 MB, 37 MB unpacked | Mac OS X 15 or later on Apple silicon; not signed by Apple, so it opens only after "Open Anyway" in System Settings > Privacy & Security |
| `Power-Patcher-Mac-OS-X-x86_64.zip` | `Power Patcher.app` built for Intel Macs, with GTK 4.24.2 and GLib 2.90.1 from conda-forge (`package/conda-osx-64.txt`; TLS through OpenSSL) and each package's licence files in `licenses/<package>`; size and library count: see its build log | Mac OS X 11.0 or later on an Intel Mac: tested on Mac OS X 15; built to run from 11.0 on, not tested there (the build reads the figure from the libraries, `minos.log`); not signed, as above |
| `Power-Patcher-Linux-x86_64.tar.gz` | the programs only; 0.3 MB | GTK 4.10 or later and glib-networking (desktop Fedora and Ubuntu have them); glibc 2.34 or later |

- **The Mac OS X app and GLib:** GLib looks for its TLS module and schemas where Homebrew built it, so
  the program, before GLib starts, points it at the copies inside the app (`gp_bundle_env()`,
  `GIO_MODULE_DIR`, `GSETTINGS_SCHEMA_DIR`, `XDG_DATA_DIRS`; only when those folders are beside the
  program and the user has not set the variables). Homebrew's GnuTLS reads its trusted certificates
  from Homebrew's own folder, so the app carries Mozilla's list (Homebrew `ca-certificates`,
  MPL-2.0) and the download loads it (`gp_bundle_ca_file()`). On Windows GLib finds `lib\` and
  `share\` beside its own DLLs, and GnuTLS uses the Windows certificate store.
- `.github/workflows/patcher-packages.yml` builds the three on GitHub's machines (work branch, or
  started by hand) and then tries each download as a user gets it: unpacked into an empty folder,
  on Windows with `C:\msys64` renamed and on Mac OS X with `/opt/homebrew` moved aside (Apple silicon,
  `macos-15`) or the conda-forge folders moved aside (Intel, `macos-15-intel`; Homebrew builds no Intel
  GTK any more, so micromamba installs the locked packages there). The test
  fails if the machine list, the download from GitHub, the release check (an empty stand-in
  `Copland D11E4.sit`) or the window in light and dark is missing. The downloads are kept as
  artifacts.
- `.github/workflows/patcher-release.yml` publishes them: started by hand only (a release is public,
  so the owner approves it), it runs the jobs above, adds `hfsutils-3.2.6.tar.gz` (libhfs's source,
  which the GPL asks for beside the programs) and `SHA256SUMS.txt`, and creates the release at its
  commit with `package/release_notes.md`. Every build in it passes `GP_PATCH_COMMIT=${{ github.sha }}`,
  and a step before publishing fails the release unless, in each download, the program's pinned
  commit, the commit in `SOURCES.txt` (where the helpers were built) and the commit being
  released are the same. The landing page links to
  `releases/latest/download/<file>`, so the file names stay the same from release to release, and
  a release must not be marked as a pre-release (GitHub's "latest" leaves those out).

## Use

```sh
./power-patcher                      # the window
./power-patcher-cli --fetch          # connect once; then:
./power-patcher-cli --source "Copland D11E4.sit" --out ~/Copland --machine pm7500 --ram 128
./power-patcher-cli --source "Copland D11E4.sit" --out ~/Copland --machine pm7100 --ram 136 \
    --target bluescsi --scsi-id 0
./power-patcher-cli --list-machines
```

For testers: `GP_COLOR_SCHEME=light|dark` overrides the system scheme; `GP_FILES_ROOT=<checkout>`
(window) and `--files <checkout>` (command line) take the patch files from a copland-os checkout;
`GP_TEST_TITLEBAR=1` draws GTK's standard title bar on a display with no window manager;
`GP_TEST_TRACE=1` writes what the window code does, with times, to the error output;
`GP_TEST_FONT=<family>` sets the controls' font; `GP_TEST_GTK_RENDERER=1` leaves the choice of
renderer to GTK on Mac OS X; `GP_TEST_OWN_TRIANGLE=1` draws the program's own "Details" triangle on
Linux too. The window also takes `--rom --source --machine --ram --bluescsi --out
--details`.

## What has been checked (2026-12-18 and 2026-12-19)

The Power Debugger was rebuilt on 2026-12-25 so that Shut Down does not wait for it (`fc3af8f5…`): host
tests only. The rows below that name it were seen with the `f9fbac1a…` build.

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
| Mac OS X 15.8.3 on GitHub's machine (Apple silicon, Apple clang 17.0.0, Homebrew GTK 4.24.2): build | VERIFIED: both programs compile, the patcher's files without warnings (libhfs's own 1998 code gives 20); the two helper programs build with CMake |
| Mac OS X: download and command line | VERIFIED: 160 files downloaded, the documentation ZIP holds 146 files with 88 rewritten links; the machine list prints; a build with no release ends with the expected error |
| Mac OS X: the window | VERIFIED on that machine: the system's title bar in light and dark (the frame is dark in dark mode), the machine menu with the system's accent colour as highlight, the 7100's extra rows with BlueSCSI, the system's open panel, a change from light to dark while the program runs. With cairo the first capture, about 5 seconds after start, is complete. With GTK's OpenGL renderer the window stayed empty for 10 to 15 seconds: a sample of the process shows the main thread in the first frame's shader work inside Apple's software OpenGL. Whether a real Mac has that delay is UNKNOWN |
| Windows Server 2025 on GitHub's machine (MSYS2 UCRT64, GCC 16.2.0, GTK 4.24.2): build | VERIFIED: both programs compile without warnings, libhfs included |
| Windows: download and command line | VERIFIED: 160 files downloaded, the same documentation ZIP counts; the machine list prints; a build with no release, and one with an empty folder, end with the expected errors |
| Windows: the window | VERIFIED on that machine: the system's title bar in light and dark (dark frame in dark mode), the machine menu with the accent colour as highlight (tested with purple), the 7100's rows, the system's file dialog, a change from light to dark while the program runs. The home folder is shown as `%USERPROFILE%` |
| Windows: an image build | On Windows itself: UNKNOWN (GitHub's machines may not hold the release). Under Wine on Fedora: VERIFIED, see below |
| The Windows build of the core under Wine on Fedora (not on Windows) | VERIFIED: 21 of 21 checks of the Windows layer pass (names redacted, real paths, non-ASCII file names, replacing a file, removing a folder tree, argument quoting, exit codes). The HFS volume it builds from the unpacked release lists the same 484 files and 39 folders as the Fedora build's, each with the same type, creator, fork sizes, fork checksums and Finder flags; 130 of 125,829,120 bytes differ. A first attempt failed on a 295-character path and passed through a shorter one |
| Mac OS X and Windows: an image build, real hardware, Windows 10 and 11, older Mac OS X, real Intel Macs, drag and drop | UNKNOWN: not tested on those systems. GitHub's machines hold no Copland release and no ROM, and none may be put there |
| `goldenpatch --end-user` against the Python script it replaces (2026-12-19): the same fresh volume from this program, every memory size it offers (`pm7500`-family volume at 32, 64, 128, 256, 512, 768, 1024, 1280 MB; beige G3 volume at 32 to 768 MB, with its identity step; 7100-family volume at 256 MB) | VERIFIED: 15 of 15 images byte-identical (`cmp`) |
| `goldenpatch` on the golden path after the change | VERIFIED: both machines' per-step lists equal the 2026-12-16 promotion gate's line for line, and both outputs are byte-identical to the current goldens (`02ecfbb1…`, `fae4d579…`) |
| Fedora: `pm7500` (128 MB), beige G3 (128 MB), `pm7100` (72 MB) built with `goldenpatch` | VERIFIED: each starts up to the Finder in DingusPPC, the Extensions window shows the Debugger Switch, 0 debugger events (sessions `20261219_104334_v2_gp_pm7500`, `20261219_104537_v2_gp_pmg3dt`, `20261219_104740_v2_gp_pm7100`) |
| GitHub's machines with this change (run 50507625718): the three helpers built with CMake (Windows: MSYS2 UCRT64, GCC 16.2.0), then a stand-in `Copland D11E4.sit` | VERIFIED: they build on both systems (Windows: the same `pef.c:756` format warning); on Windows the patcher finds them and stops with "this computer lacks: unar"; on Mac OS X it passes the tool check and stops at the release check, as it should for a stand-in |
| The whole build as a Windows program under Wine on Fedora (not on Windows): `pm7500` (128 MB) from the unpacked release, the three helper programs cross-compiled with MinGW | VERIFIED: 49 patch steps, image written; it starts up to the Finder in DingusPPC, Debugger Switch in Extensions, 0 debugger events (session `20261219_104109_v2_wine_pm7500`); no user or computer name in the report |
| The StuffIt reader on the release (2026-12-19), against `unar -k visible` | VERIFIED: every header and fork passes its CRC-16 (587 headers, 931 forks, 62,935,665 bytes unpacked, 0.66 s); 47 folders and 493 files, each data fork, resource fork and the 16 Finder-info bytes equal to unar's output; nothing in unar's output left over. Three copies with one byte changed (in a resource fork, a data fork, the first header) are refused with the place named |
| GitHub's machines with the reader (run 50512698678, work branch): `make test`, then a stand-in `Copland D11E4.sit` | VERIFIED: the reader test passes on Mac OS X and on Windows (536 of 536 damaged copies refused on each); on both the program finds its helpers and stops at the release check ("not the original"), with no request for `unar` |
| The three downloads on GitHub's machines (run 50515600118, work branch `bfd153d`), each unpacked into an empty folder; Windows with MSYS2 renamed away, Mac OS X with Homebrew moved aside | VERIFIED: on all three the machine list prints, the download from GitHub completes (152 files) and the stand-in release is refused at its check; on Windows and Mac OS X the window opens in light and dark. The first Mac OS X run (50514843552) found the HTTPS download failing ("System trust contains zero trusted certificates") until the app carried its own certificate list |
| The release `patcher-v0.2` (run 50520636366 of `patcher-release.yml` on `develop` at `08bc295`) | VERIFIED: published as "Golden Patcher 0.2 (preview)", not a pre-release, with the three downloads, `hfsutils-3.2.6.tar.gz` (SHA-256 checked) and `SHA256SUMS.txt`; each `releases/latest/download/<file>` link answers 200. Its first attempt stopped before publishing: on the Mac OS X machine GitHub's hourly limit for anonymous requests was used up (the program said so); the re-run of that job passed |
| The Linux download (built on Ubuntu 24.04 by GitHub) on Fedora 45, unpacked into an empty folder with a fresh cache: download, then a `pm7500` 128 MB disk from the `.sit`; the window in light and dark building the same disk | VERIFIED: 49 patch steps, the disk starts up to the Finder in DingusPPC, 0 debugger events (session `20261219_121926_v2_pkg_linux_pm7500`) |
| The Windows download under Wine on Fedora (not on Windows), unpacked into an empty folder with a fresh cache: download, then a `pm7500` 128 MB disk from the `.sit` | VERIFIED: 49 patch steps, the disk starts up to the Finder, 0 debugger events (session `20261219_122129_v2_pkg_wine_pm7500`) |
| The downloads on Windows itself, on a Mac with a real release, on other Linux systems; real Intel Macs; a download opened after the browser marked it (Gatekeeper, SmartScreen) | UNKNOWN: not tested |
| Images from the `.sit` (new reader) and from unar's folder, built with a pinned clock (the clock is the only thing that changes between builds): `pm7500` 128 MB, beige G3 256 MB | VERIFIED: byte-identical (`9479fd44…`, `6ef660ee…`) |
| `make test` (an archive written in memory: a folder, a stored fork, a Mac OS Roman name, method 13 with a built-in set and with codes in the stream, short and long matches) | VERIFIED on Fedora: the forks read back exactly, and 536 of 536 copies with one checked byte changed are refused |
| Fedora: `pm7500` (128 MB), beige G3 (128 MB), `pm7100` (72 MB) built from the `.sit` with the new reader; and a `pm7500` (128 MB) built from the `.sit` as a Windows program under Wine on Fedora (not on Windows) | VERIFIED: each starts up to the Finder in DingusPPC, Debugger Switch in Extensions, 0 debugger events (sessions `20261219_113444_v2_sit_pm7500`, `20261219_113647_v2_sit_pmg3dt`, `20261219_113844_v2_sit_pm7100`, `20261219_113241_v2_sit_wine_pm7500`) |
| Fedora after the port changes (2026-12-19) | VERIFIED: both programs compile without warnings; a `pm7500` build (128 MB) has the same step log as before, line for line; its image `74e10e7f50148795…` starts up to the Finder in DingusPPC, the Extensions window shows the Debugger Switch, 0 debugger events (session `20261219_015048_v2_ports_pm7500`); the window was viewed |
| All systems: a message on the error output at start, "Trying to measure GtkApplicationWindow … for height of 613, but it needs at least 628" | Known, present since version 0.2; the window is laid out correctly |
| Version 0.4 on Fedora (2026-12-22): `pm7500` (128 MB), beige G3 (128 MB), `pm7100` (136 MB) from the `.sit`, with the patches of B4 batch 11 | VERIFIED: each disk starts twice in a row up to the Finder in DingusPPC, from a machine with empty settings, with no key and nothing typed; after the first start the `pm7500` and the G3 hold the expected settings |
| `pm7200`, `pm8500`, `pm9500`, `pm6100`, `pm8100` | UNKNOWN: built by the same paths, not boot-tested |
| Other memory sizes | UNKNOWN: not boot-tested |
| Real hardware with a BlueSCSI adapter | UNKNOWN: no real-hardware test yet, of the disk or of its start settings |

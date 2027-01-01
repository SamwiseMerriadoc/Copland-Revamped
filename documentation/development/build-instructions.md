# Build Instructions

## Quick Start (Debian / Linux)
```bash
make info     # Inspect detected CMake, GCC, powerpc-linux-gnu-gcc, Python
make check    # Build Release host library + CTest + PPC601 PEF binaries + lint + 68K checks + guests + docs
make debug    # Build Debug host library + CTest + 12 PPC601 PEF binaries
make clean    # Remove build/ artifacts safely
```

## CMake Presets
- `linux-debug`: `cmake --preset linux-debug && cmake --build --preset linux-debug`
- `linux-release`: `cmake --preset linux-release && cmake --build --preset linux-release`
- `windows-msvc-x64`: `cmake --preset windows-msvc-x64 && cmake --build --preset windows-msvc-x64`

## PowerPC 601 PEF Cross-Build
`make pef` compiles all the freestanding C99 Copland modules with `powerpc-linux-gnu-gcc` (`-mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 -fno-pic -ffreestanding -O2 -std=c99 -Wall -Wextra -Werror`) and links them into Apple PEF containers via the C99 `tools/host/elf2pef` (ADR-0009 Phase 2; the frozen Python reference stays the equivalence gate via `make toolchain-eq`). `NameRegistryServer`, `HFSFileSystem` and `CodeFragmentServer` are built here but not shipped: no image contains them (see `source/copland/README.md`).

## 68K Code (GNU m68k binutils)

68K code is written in `.s`/`.S` files and assembled at build time with `binutils-m68k-linux-gnu`; no 68K C compiler is needed (see the [toolchain brief](B4_68K_Toolchain_Research_Brief.md)).

- `make pef` turns `source/copland/system/m68k/*.s` into C headers under `build/gen/m68k/`.
- The CST, WS-R, hardware-probe and multitasking-probe build scripts get their 68K test routines the same way (`make m68k-guest-headers`); without the m68k tools they fail, and `make cst-guest` prints a loud SKIP.
- `make check68k` fails on a new hand-encoded 68K template in C.
- `make m68k-rt` builds the 68K run-time probe, `build/m68k_rt/RTProbe.bin`.


`tools/host/copland_play` (B4 step 3, ADR-0009 Phase 3) is an **interim developer tool**, not a
product: it boots one of the three current builds (`pm7500`, `pmg3dt`, `pm7100`) under DingusPPC
on a real X display and leaves the machine to you.

```bash
cmake --build build                                  # produces build/tools/host/copland_play
DISPLAY=:0 ./build/tools/host/copland_play --machine pm7500   # or pmg3dt / pm7100
```

- **Platform:** Linux only (POSIX sockets); not built on Windows. CMake excludes `ofconsole.c`,
  `copland_play` and `unit_ofconsole_prompt` on WIN32, so the portable `libcoplandhost` still
  compiles under MSVC (Windows-CI lesson, Claude 2026-12-13).
- **What it does:** copies the machine's B3 Piedmont golden to a persistent image (the SHA-256
  sidecar records provenance at copy time and is never re-verified), spawns DingusPPC with the
  same argv and RAM bank maps as the B2-S stress harness, types the machine's boot words at the
  harness's exact pacing (pm7500: P2 words + OFPT script; pmg3dt: Gossamer shim with runtime
  `LEGACY-ROOT-7200` filtering from the boot image's PSMotherboard; pm7100: none — the ROM
  self-boots), then runs a built-in TLLNub responder (PrintfMsg → continue, TaskHalted →
  propagate) so the guest stays alive instead of halting for a debugger.
- **What it does not do:** no Xvfb spawn, no window/pointer/keyboard driving, no CST injection —
  play mode never drives input; the mouse and keyboard are yours, and for suites use the frozen
  harness / `run_cst.py`. `DISPLAY` must point at a real X server.
- **State:** under `$XDG_DATA_HOME/copland-play` (default `$HOME/.local/share/copland-play`):
  `<machine>.img` plus its `<machine>.img.sha256` sidecar, a `<machine>/` emulator workdir
  (`nvram.bin`, `pram.bin`, `emu_stderr.log`, `dingusppc.log`), and a `<machine>-nub.log` session
  log. NVRAM/PRAM are seeded from the stress env's golden seeds on first use (only when missing
  or zero-length) and then persist as the guest modifies them; `--fresh` removes image, NVRAM and
  PRAM (re-copy + re-seed), `--ram MB` overrides the RAM bank size.
- **One session at a time:** per data folder and machine. A second `copland_play` for the same machine
  says which process has the session (`<machine>.lock`) and ends with status 1, before it copies, empties
  or removes anything there. Other machines can run beside it.
- **Golden images:** a `<machine>.img` that is the golden image itself (a symbolic or hard link to it) is
  neither booted nor written (Rule 15).
- **Disk check (2026-12-21):** Copland never checks a volume after a hard stop, so before every boot
  `copland_play` runs a read-only classic-HFS consistency check (`libcoplandhost` `hfs_check.c`, the
  same engine as the developer tool `hfscheck <image>`: exit 0 clean, 1 problems, 2 unreadable) on the
  persistent image. Clean: one log line. Problems: they are listed in plain words, nothing boots and
  the exit status is 1; `--skip-disk-check` boots anyway, `--fresh` starts over from the golden copy
  (discarding the disk changes and NVRAM/PRAM). File records with a nonzero start-block field (what
  `fsck.hfs` used to flag) are only a note.
- **Stopping:** Ctrl-C, closing the terminal or closing the emulator window ends the session cleanly, and
  a killed `copland_play` takes its emulator with it. Exit status is 0
  for normal endings and 1 for tool-detected failures (Open Firmware prompt timeout, serial
  error), so scripts can tell them apart.
- **Evidence captures:** desktop screenshots taken from a play session for the logs go under
  `screenshots/<YYYY-MM-DD>/<HHMMSS>_play_<machine>/` and are indexed in `screenshots/index.csv`
  (see `screenshots/README.md`); the session log belongs in `build/logs/` as usual.

A disk that starts by itself (one the Power Patcher built, put in place of the persistent image) gets no emulator settings and no boot words: on Open Firmware machines the disk stores the start settings and restarts once, and the tool follows the restart. NVRAM and PRAM are not seeded for it.

### The play package: one program for the newest local Copland

`tools/scripts/make_play_package.sh` puts the play program, the emulator, the ROMs and the disks of all three machines into one folder, started by one program, `Copland Play` (`tools/scripts/copland_play_launcher.sh`). The folder holds Apple's files, so it stays on the machine that made it and is never committed (rule 3).

```bash
sh tools/scripts/make_play_package.sh --out "<package folder>" --enduser <folder with the end-user disks> \
   --alias "<path of the link>" [--testers --ppc-image <image> --ia-image <image> --enduser-skip-ppc "<names>"]
```

- **Two editions.** The end-user disks (built by the Power Patcher, they start by themselves) are the default; `--enduser` names the folder that holds `pm7500/`, `pmg3dt/` and `pm7100/`, and no build is guessed. The developer images come from `assets/disk-images/`; in the program they are under "Options…" or `--developer`.
- **The play program** is built from the last commit, not from uncommitted work (`--uncommitted-play` takes uncommitted changes in `tools/host/copland_play` and `tools/host/libcoplandhost` along and records that).
- **Starting:** `Copland Play` asks which Mac (kdialog, zenity or a text menu), then runs `copland_play` through the emulator slot tool (rule 10). Each package keeps its own disks under `$XDG_DATA_HOME/copland-play-package/<package id>/<edition>/`, so a new package starts from fresh disks and never touches the disks of `copland_play` itself. `--remove-old-disks` removes the disks of earlier packages.
- **Tester programs (`--testers`):** the 68K comparison set, the PPC Testers and the IA Testers are copied onto all six disks with the tools the tests use, followed by the catalog clean-up and a disk check. The bytes outside the HFS partition are compared before and after.
- **Room on the end-user disks.** Copland writes about 70 MB of memory files to an end-user disk at its first start; with less room left, programs quit with error -2821. The packager therefore refuses an end-user disk with less than 100 MB free, and `--enduser-skip-ppc` leaves named PPC Testers folders off the end-user disks. The developer images already contain those files.
- **Refresh.** The chooser's entry "Refresh the disks from the latest work…" (or `--refresh`) runs the same packager command again for the same folder: the developer images are taken as they stand now, the end-user disks from the recorded folder or one you choose.
- **What `Copland Play --version` shows:** the commit the play program was built from, when the end-user disks were built, and which tester programs are on the disks. `VERSION.txt` in the package also holds the SHA-256 of every disk before and after the tester programs, of the ROMs, the emulator and the play program.

### elf2pef: `code_pointers` mode and its equivalence gate
Modules that keep ordinary C function pointers inside the fragment (lwIP, the Open Transport glue under `source/copland/net/otmod/`) set `"code_pointers": true` in their manifest, optionally with `"tvect_pointers": ["name", ...]` for the callbacks that must stay transition vectors. The mode is off by default and the key semantics are in the header comment of `tools/host/elf2pef/elf2pef.c`; manifests without the keys produce byte-identical PEFs to before. `make elf2pef-eq` (`tools/host/check_elf2pef_old_new.sh`) builds every manifest whose ELF object exists with the reference `elf2pef.c` (git ref `OLD_REF`, default the revision before the mode) and with the current one and compares them with `cmp` (SOURCE_DATE_EPOCH pinned); build the ELF objects first with `make pef` and the guest/probe build scripts. The cases for the mode are the `codeptr_*` ones in `tests/unit/test_elf2pef_synthetic.c` (CTest `unit_elf2pef_synthetic`).

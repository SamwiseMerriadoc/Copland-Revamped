# Build Instructions

## Quick Start (Debian / Linux)
```bash
make info     # Inspect detected CMake, GCC, powerpc-linux-gnu-gcc, Python
make check    # Build Release host library + CTest + 12 PPC601 PEF binaries + lint + docs
make debug    # Build Debug host library + CTest + 12 PPC601 PEF binaries
make clean    # Remove build/ artifacts safely
```

## CMake Presets
- `linux-debug`: `cmake --preset linux-debug && cmake --build --preset linux-debug`
- `linux-release`: `cmake --preset linux-release && cmake --build --preset linux-release`
- `windows-msvc-x64`: `cmake --preset windows-msvc-x64 && cmake --build --preset windows-msvc-x64`

## PowerPC 601 PEF Cross-Build
`make pef` compiles all the freestanding C99 Copland modules with `powerpc-linux-gnu-gcc` (`-mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 -fno-pic -ffreestanding -O2 -std=c99 -Wall -Wextra -Werror`) and links them into Apple PEF containers via the C99 `tools/host/elf2pef` (ADR-0009 Phase 2; the frozen Python reference stays the equivalence gate via `make toolchain-eq`). `NameRegistryServer`, `HFSFileSystem` and `CodeFragmentServer` are built here but not shipped: no image contains them (see `source/copland/README.md`).

## Developer Play Mode (interim)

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
- **Disk check (2026-12-21):** Copland never checks a volume after a hard stop, so before every boot
  `copland_play` runs a read-only classic-HFS consistency check (`libcoplandhost` `hfs_check.c`, the
  same engine as the developer tool `hfscheck <image>`: exit 0 clean, 1 problems, 2 unreadable) on the
  persistent image. Clean: one log line. Problems: they are listed in plain words, nothing boots and
  the exit status is 1; `--skip-disk-check` boots anyway, `--fresh` starts over from the golden copy
  (discarding the disk changes and NVRAM/PRAM). File records with a nonzero start-block field (what
  `fsck.hfs` used to flag) are only a note.
- **Stopping:** Ctrl-C or closing the emulator window ends the session cleanly. Exit status is 0
  for normal endings and 1 for tool-detected failures (Open Firmware prompt timeout, serial
  error), so scripts can tell them apart.
- **Evidence captures:** desktop screenshots taken from a play session for the logs go under
  `screenshots/<YYYY-MM-DD>/<HHMMSS>_play_<machine>/` and are indexed in `screenshots/index.csv`
  (see `screenshots/README.md`); the session log belongs in `build/logs/` as usual.

A disk that starts by itself (one the Power Patcher built, put in place of the persistent image) gets no emulator settings and no boot words: on Open Firmware machines the disk stores the start settings and restarts once, and the tool follows the restart. NVRAM and PRAM are not seeded for it.

# Build Instructions

## Quick Start (Debian / Linux)
```bash
make info     # Inspect detected CMake, GCC, powerpc-linux-gnu-gcc, Python
make check    # Build Release host library + CTest + 9 PPC601 PEF binaries + lint + docs
make debug    # Build Debug host library + CTest + 9 PPC601 PEF binaries
make clean    # Remove build/ artifacts safely
```

## CMake Presets
- `linux-debug`: `cmake --preset linux-debug && cmake --build --preset linux-debug`
- `linux-release`: `cmake --preset linux-release && cmake --build --preset linux-release`
- `windows-msvc-x64`: `cmake --preset windows-msvc-x64 && cmake --build --preset windows-msvc-x64`

## PowerPC 601 PEF Cross-Build
`make pef` compiles all 9 freestanding C99 Copland modules with `powerpc-linux-gnu-gcc` (`-mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 -fno-pic -ffreestanding -O2 -std=c99 -Wall -Wextra -Werror`) and links them into Apple PEF containers via `tools/binary-analysis/elf2pef.py`.

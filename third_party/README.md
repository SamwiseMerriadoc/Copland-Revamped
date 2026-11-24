# Third-Party Dependencies

| Dependency | Purpose | License | Integration |
| --- | --- | --- | --- |
| **DingusPPC** | PowerPC Macintosh hardware emulator (`pm7500`, `pmg3dt`) | GPL-2.0 / upstream | External checkout + `tools/scripts/dingusppc_copland.patch` |
| **SDL2** | Video/input/audio backend for DingusPPC | zlib | System package (`libsdl2-dev` / `SDL2-devel` / `vcpkg`) |
| **GNU Binutils / GCC (`powerpc-linux-gnu-gcc`)** | PowerPC 601 big-endian freestanding C99 cross-compiler | GPL-3.0 | Host toolchain package |

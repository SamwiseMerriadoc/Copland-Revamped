# Fedora Linux Build & Emulation Guide

**Status:** **VERIFIED** on Fedora 45 (`x86_64`, GCC `16.2.1`, `powerpc64-linux-gnu-gcc 16.2.1 -m32 -mcpu=601`, CMake `4.3.0`) — builds host targets (`Release`/`Debug`), all **11** PowerPC 601 CFM PEFs (`make pef`), CTests, Python fixtures, and DingusPPC emulation.

## 1. Prerequisites
```bash
sudo dnf install -y gcc gcc-c++ cmake make git python3 gcc-powerpc64-linux-gnu qemu-user-static-ppc SDL2-devel xorg-x11-server-Xvfb xdotool ImageMagick hfsutils
```

## 2. Build & Host Unit Tests
```bash
make check    # Builds host Release binaries + the 11 PPC601 PEFs (auto-detects powerpc64-linux-gnu-gcc -m32)
make debug    # Builds host Debug binaries + the 11 PPC601 PEFs
```

## 3. Notes vs. Debian
- `Makefile` automatically selects `powerpc-linux-gnu-gcc` when present (Debian) or `powerpc64-linux-gnu-gcc -m32` on Fedora without requiring target PowerPC `libc` headers (`source/copland/` compiles with `-ffreestanding`).

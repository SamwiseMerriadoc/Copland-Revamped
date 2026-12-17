# Debian Linux Build & Emulation Guide

**Status:** **VERIFIED** on Debian 12 (`x86_64`, GCC `12.2.0`, `powerpc-linux-gnu-gcc 12.2.0`, CMake `3.25.1`).

## 1. Prerequisites
```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake git python3 libsdl2-dev gcc-powerpc-linux-gnu xvfb xdotool imagemagick
```

## 2. Build & Unit Test
```bash
make check    # Release host library + CTest + all 12 PPC601 PEF binaries + lint + docs
make debug    # Debug host library + CTest + PEF binaries
```

## 3. Emulator (DingusPPC)
Clone DingusPPC, apply `tools/scripts/dingusppc_copland.patch`, and build with CMake (`-DCMAKE_BUILD_TYPE=Release`). Place your Power Mac 7500 Old World ROM (`098b588dbe12...`) in `assets/rom/` and Copland image in `assets/disk-images/`.

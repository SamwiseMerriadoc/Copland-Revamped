# Fedora Linux Build & Emulation Guide

**Status:** **HOST BUILD DOCUMENTED — NOT YET EXECUTED ON FEDORA HOST IN THIS ENVIRONMENT.**

## 1. Prerequisites
```bash
sudo dnf install -y gcc gcc-c++ cmake make git python3 SDL2-devel xorg-x11-server-Xvfb xdotool ImageMagick
# Note: PowerPC 601 PEF cross-compilation requires a powerpc-linux-gnu-gcc cross-toolchain
# (e.g. Fedora gcc-powerpc64-linux-gnu or container-based Debian gcc-powerpc-linux-gnu).
```

## 2. Build & Host Unit Tests
```bash
cmake --preset linux-release
cmake --build --preset linux-release
ctest --test-dir build/release --output-on-failure
```

## 3. Known Differences vs. Debian
- `gcc-powerpc-linux-gnu` is packaged in Debian `main` (`powerpc-linux-gnu-gcc`), whereas Fedora ships `gcc-powerpc64-linux-gnu`; verify 32-bit `-mcpu=601 -mbig-endian` support or use `make build` for host targets + container/toolbox for PEF generation.

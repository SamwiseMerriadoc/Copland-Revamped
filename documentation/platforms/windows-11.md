# Windows 11 Build & Emulation Guide

**Status:** **HOST BUILD DOCUMENTED — NOT YET EXECUTED ON WINDOWS 11 HOST IN THIS ENVIRONMENT.**

## 1. Prerequisites
- Visual Studio 2022 (or Build Tools) with **Desktop development with C++** and **Windows 11 SDK**
- **CMake 3.20+** & **Python 3.10+**
- **vcpkg** (for building DingusPPC SDL2 dependencies on Windows)

## 2. Build & Host Unit Tests (PowerShell)
```powershell
cmake --preset windows-msvc-x64
cmake --build --preset windows-msvc-x64
ctest --test-dir build/windows-x64 -C Release --output-on-failure
```

## 3. Known Limitations on Windows 11
- `powerpc-linux-gnu-gcc` PEF cross-compilation is not available natively under MSVC; use WSL2 (Debian) for `make pef`.
- Python live-boot harnesses (`tests/integration/*.py`) currently use `AF_UNIX` serial sockets and `Xvfb` on Linux; Windows requires TCP/named-pipe serial support in DingusPPC.

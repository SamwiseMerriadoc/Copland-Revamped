# ADR-0003: Build System Architecture (CMake + Root Makefile)

## Status
Accepted

## Context
Legacy build rules were fragmented across three milestone Makefiles (`a1_toolchain`, `a3_src`, `a4_diag`) plus ad-hoc shell invocations, with no host CMake/CTest integration for Windows 11, Fedora, and Debian.

## Decision
Adopt **CMake** (`CMakeLists.txt` + `CMakePresets.json`) for host-portable C99 libraries and CTest unit tests, paired with a root **Makefile** providing a unified developer CLI (`build`, `pef`, `debug`, `release`, `test`, `lint`, `docs`, `clean`) that invokes CMake and `elf2pef.py`.

## Alternatives
- **Pure Make without CMake**: Poor native MSVC/Visual Studio 2022 support on Windows 11.
- **Meson / Bazel**: Introduces extra dependencies not already required by DingusPPC (which uses CMake).

## Rationale
Matches DingusPPC's CMake ecosystem, enforces `-Wall -Wextra -Werror` / `/W4 /WX`, keeps all generated artifacts in `build/`, and provides single-command verification (`make check`).

## Consequences
- **Advantages:** Zero new build dependencies; native Windows 11 Visual Studio preset (`windows-msvc-x64`).
- **Trade-offs:** PowerPC 601 PEF targets require GNU Make + `powerpc-linux-gnu-gcc`.

## References
- `CMakeLists.txt`, `CMakePresets.json`, `Makefile`

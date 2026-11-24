# Changelog

## [Unreleased] - 2026-11-22
### Added
- Initialized `copland-os/` structured repository with CMake (`CMakeLists.txt`, `CMakePresets.json`) and root `Makefile`.
- Migrated all 12 Copland C99 kernel/system/driver source files, 13 headers, 9 PEF JSON manifests, `elf2pef.py v3.0`, HFS injector, Finder binary patchers, and test harnesses.
- Exported DingusPPC local emulator patchset (`tools/scripts/dingusppc_copland.patch`).
- Added Architecture Decision Records (`ADR-0001` through `ADR-0005`), MVP roadmap, progress logs, and platform guides (Debian, Fedora, Windows 11).

### Fixed
- Replaced `NDEBUG`-sensitive `assert()` calls in `tests/unit/test_local_diag_host.c` with a Release-safe `CHECK()` macro so `Release` (`-O3 -DNDEBUG -Werror`) builds and passes CTest cleanly.

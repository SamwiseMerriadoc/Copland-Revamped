# Final Restructuring Report (Phase 7)

> **Historical document, not maintained.** Kept unchanged as a record of its date. For the current state see the [documentation index](../README.md) ([ADR-0011](../decisions/architecture-decision-records/ADR-0011-documentation-structure.md)).

* **Date:** 2026-11-22

* **Repository Root:** `copland-os/` (Git `main` branch)

## 1. Summary of Restructuring

Transformed the fragmented milestone workspace (`artifacts/copland_emu/`) into a structured, CMake + Makefile-driven engineering repository (`copland-os/`) while preserving all original workspace files intact.

## 2. Files Migrated & Created

* **Migrated:** 12 C99 Copland kernel/system/driver sources (`source/copland/`), 13 headers (`include/copland/`), 9 normalized PEF JSON manifests (`config/pef/`), 6 Python tools (`tools/`), 12 test scripts + 2 `ofpt` fixtures (`tests/`), DingusPPC 8-file patchset (`tools/scripts/dingusppc_copland.patch`), and Alpha/Beta Markdown specifications (`documentation/research/findings/`).

* **Created:** `CMakeLists.txt`, `CMakePresets.json`, `Makefile`, `README.md`, `AGENTS.md`, `CONTRIBUTING.md`, `LICENSE`, `SECURITY.md`, `CODE_OF_CONDUCT.md`, `CHANGELOG.md`, `.gitignore`, `.editorconfig`, `.gitattributes`, 3 GitHub Actions workflows, 5 ADRs, and full architecture/MVP/platform/progress documentation.

* **Fixed:** Replaced `NDEBUG`-sensitive `assert()` calls in `tests/unit/test_local_diag_host.c` with `CHECK()`.

## 3. Validation Results (Executed 2026-11-22 on Debian 12 x86_64)

* `make check` (**PASS**): CMake Release build (`libcopland_local_diag.a` + `test_local_diag_host`), **9/9 PowerPC 601 PEF binaries** (`PageAllocator.pef` through `B2S_Drivers.pef`) built with `-Werror`, `ctest` (`1/1 PASS`, `0.00s`), Python `py_compile` lint (`PASS`), and Markdown link check (`0` broken links).

* `make debug` (**PASS**): CMake Debug build + `9/9` PEF builds.

* `make test-integration` & `make test-regression` (**PASS syntax check**; live boot execution requires DingusPPC + ROM/disk images in `assets/`).

* **Unverified in this environment:** Native Fedora Linux and Windows 11 builds (documented honestly in `documentation/platforms/`).

## 4. Recommended Next Milestone

Resume **Beta B2 ("Outer Banks")** from `v2.5 WIP` by either patching DingusPPC's `MeshHeathrow` SCSI `COMMAND` phase (`mesh.cpp:178`) for Beige G3 (`pmg3dt`) or resolving Phase 3 `TCopy::ResolveDiskSpace()` on `pm7500 --cpu 750`.
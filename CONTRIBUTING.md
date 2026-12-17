# Contributing to Copland OS

Thank you for contributing to Copland OS reverse engineering and emulation!

## Repository Layout
- `source/copland/` & `include/copland/`: C99 kernel/server/driver code.
- `tools/`: PowerPC 601 PEF toolchain, HFS injector, binary patchers.
- `tests/`: Unit (`tests/unit/`), integration (`tests/integration/`), and regression (`tests/regression/`).
- `documentation/`: Architecture, ADRs, MVP roadmap, platform guides, research, and progress logs.

## Development Workflow
1. Check `documentation/progress/current-status.md` and `documentation/decisions/architecture-decision-records/README.md`.
2. Make focused changes following `.editorconfig` (4-space indent for C/Python/Markdown, tabs for `Makefile`).
3. Run `make check` (`Release` CMake build, all 12 PPC601 PEFs, `ctest`, Python lint, and the Markdown link and anchor check).
4. Record significant architectural changes as a new ADR under `documentation/decisions/architecture-decision-records/`.
5. Never commit proprietary Apple ROMs or OS disk images.

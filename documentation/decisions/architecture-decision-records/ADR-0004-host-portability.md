# ADR-0004: Host Portability & Platform Isolation

## Status
Accepted

## Context
The project targets Debian Linux, Fedora Linux, and Windows 11 for host development, unit testing, and running DingusPPC emulation.

## Decision
Keep shared Copland C99 kernel/diagnostic code (`source/copland/kernel/copland_local_diag.c`) free of OS-specific headers (pure C99 `<stdint.h>`/`<stddef.h>`/`<string.h>`), delegate emulator host I/O (SDL2/threads/sockets) to DingusPPC's existing platform layer, and isolate OS-specific packaging/setup instructions under `documentation/platforms/`.

## Alternatives
- **Custom OS abstraction layer for Python harnesses**: Unnecessary; Python 3 stdlib handles process/socket orchestration cross-platform, with AF_UNIX/Xvfb specifics isolated to Linux headless runs.

## Rationale
Avoids duplicating platform abstraction code already solved by C99 stdlib and DingusPPC.

## Consequences
- **Advantages:** `copland_local_diag` and `test_local_diag_host` compile unmodified on GCC, Clang, and MSVC.
- **Trade-offs:** Headless Xvfb + `AF_UNIX` serial socket harnesses (`tests/integration/*.py`) are Linux-specific until Windows named-pipe/TCP serial support is added.

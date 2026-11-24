# AGENTS.md — AI Contributor Guidelines

Read this file before modifying any code or documentation in `copland-os/`.

## 1. Project Objective & Current State
- **Goal:** Get Apple Mac OS Copland D11E4 operational through reverse engineering, C99 PowerPC 601 PEF reconstruction, and reproducible DingusPPC emulation.
- **Current Stage:** Beta Milestone B2 ("Outer Banks") — **IN PROGRESS (Not Closed)**.

## 2. Repository Map
- `include/copland/` & `source/copland/`: Freestanding C99 PowerPC 601 modules (`kernel/`, `system/`, `drivers/`).
- `config/pef/`: JSON manifests for `tools/binary-analysis/elf2pef.py`.
- `tools/`: `elf2pef.py v3.0`, `hfs_inject_pef.py`, Finder binary patchers, and `dingusppc_copland.patch`.
- `tests/`: Host CTest unit tests (`tests/unit/`), DingusPPC integration harnesses (`tests/integration/`), and regression suites (`tests/regression/`).
- `assets/`: Local-only proprietary ROMs/disk images (`.gitignore`d — never commit).

## 3. Mandatory Build & Verification Commands
```bash
make check    # Must pass before finishing any C/Python/Markdown change
make debug    # Verify Debug configuration
```

## 4. Strict Rules for AI Agents
1. Read `AGENTS.md` and `documentation/decisions/architecture-decision-records/README.md` before changing architecture.
2. Never fabricate test results, hardware behavior, or Copland OS claims; classify findings as `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, or `DISPROVEN`.
3. Never commit copyrighted Apple ROMs or Copland disk images.
4. Keep `build/` outputs out of `source/` and `include/`.
5. Update `documentation/progress/` and `CHANGELOG.md` whenever behavior or status changes.

# ADR-0002: Cross-Compilation & Apple CFM ABI (`elf2pef.py v3.0`)

## Status
Accepted

## Context
Copland D11E4 kernel servers and drivers are Apple Preferred Executable Format (PEF) containers using the PowerPC Code Fragment Manager (CFM) ABI (TOC pointer in `r2`, Saved-LR at `caller_SP+8`), whereas `powerpc-linux-gnu-gcc` emits SysV ABI ELF objects (no TOC restoration on cross-module calls, Saved-LR at `caller_SP+4`).

## Decision
Cross-compile freestanding C99 (`-mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 -fno-pic -ffreestanding -O2 -std=c99`) and convert ELF `.o` to Apple PEF using `tools/binary-analysis/elf2pef.py` (`v3.0`), which emits a 56-byte Self-Restoring CFM Trampoline and rewrites non-leaf Saved-LR slots from `SP+4` to `SP+8`.

## Alternatives
- **Classic MPW / CodeWarrior inside Mac OS 9**: Non-scriptable in modern Linux/Windows CI.
- **24-byte `bctr` stub**: Clobbers caller `r2` TOC on cross-fragment return.

## Rationale
Verified live on PowerPC 601 (`PageAllocator.pef`, `LocalDiagnostics.pef`, `B2S_Drivers.pef`) with zero `r2` TOC corruption and zero Saved-CR collisions.

## Consequences
- **Advantages:** 100% reproducible, scriptable, zero-warning (`-Werror`) CI builds on Linux.
- **Trade-offs:** Requires `powerpc-linux-gnu-gcc` on Linux/WSL; Windows hosts without cross-GCC skip `pef` targets while still building host libraries/tests.

## References
- `tools/binary-analysis/elf2pef.py`
- `config/pef/*.json`

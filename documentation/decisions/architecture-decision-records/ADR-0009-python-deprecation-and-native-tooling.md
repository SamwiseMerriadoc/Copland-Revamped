# ADR-0009: Deprecate Python; In-Guest Tests and C99 Host Tooling (Beta B3 "Piedmont")

## Status
**Accepted (2026-11-30)** by the owner with three decisions (below). Porting has not started;
no file has been removed or rewritten.

## Context
The owner directed (2026-11-30) that the project "start pruning and moving away from the use of
Python … to code that is more directly compatible with the Copland operating system itself, as of
B3 Piedmont". The [Python Code Register](../../development/Python_Code_Register.md) records 41
Python files (10 113 lines) in the repository: toolchain (`elf2pef.py`, `pef_dump.py`,
`make_cfm_app.py`), disk-image construction (`b2s_golden_patcher.py` and patch modules), the
DingusPPC harnesses, and historical milestone scripts. About 42 % is superseded or historical.

B3 already demonstrated the alternative: the Copland Stress Suite
([CST_Suite_Specification.md](../../testing/CST_Suite_Specification.md)) runs its tests inside the
machine in Forth (Open Firmware), C99/PowerPC (Copland application) and 68K machine code (Mixed
Mode), with the host reduced to booting, typing Forth and recording telemetry.

## Decision
1. **Freeze:** no new Python in `copland-os/` except reference implementations being ported.
2. **Tests move into the guest** wherever the subject can be exercised there (C99/PPC PEF,
   Forth, 68K via Mixed Mode).
3. **Host tooling that must stay on the host is written in C99**, on a shared library
   (`tools/host/libcoplandhost`: PEF, ELF, HFS, resource fork/MacBinary, TLLNub, OF console) built
   by the existing CMake and tested by CTest. Orchestration uses POSIX `sh`.
4. **Every port has an equivalence gate** against the Python reference before the Python is
   removed: byte-identical PEFs, identical golden-image SHA-256s, identical CST verdicts.
5. Phases and order as in the register (§4): prune → toolchain → images → harness → driver checks.

## Consequences
* Positive: one language family across guest and host; host tools reusable as Copland PEF tools;
  no Python/Pillow dependency for testers outside the original environment.
* Negative: porting cost (≈5 400 lines to port, the HFS writer and the golden patcher being the
  largest); a transition period with two implementations of each tool.
## Owner decisions (2026-11-30)
1. **C99 host tools** are the route.
2. **Python tools may remain in use until they are relegated by their ports** (each Python tool is
   the reference for its port's equivalence gate and is removed only after the gate passes).
3. **The B2-S GUI suites are kept**; Failure F-23 is dissected next so the project can move away
   from them.

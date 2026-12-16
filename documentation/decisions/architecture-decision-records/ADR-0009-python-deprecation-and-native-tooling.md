# ADR-0009: Deprecate Python; In-Guest Tests and C99 Host Tooling (Beta B3 "Piedmont")

## Status
**Accepted (2026-11-30)** by the owner with three decisions (below). At acceptance porting had not
started. **Progress (2026-12-11, B4, local, awaiting owner review):** Phase 1 (prune) done and its
gate passed; Phase 2 (toolchain) ported `elf2pef`, `mkcfmapp` and `pefdump` to C99 on
`tools/host/libcoplandhost` with their equivalence gates passed (`make toolchain-eq`); the Python
references stay. **Progress (2026-12-16):** Phase 3 (images) done 2026-12-15 — the C99 `goldenpatch`
builds the full golden path (all stage-4b+ installs ported; per-op list and FINAL hash match the
frozen `b2s_golden_patcher.py` on both machines; SHA-256 gate passed 2026-12-14) and `hfsinject`
landed with its CTest fixture. Re-verified locally 2026-12-16: a canonical-PEF golden-path run
reproduced the then-current pm7500 golden byte-for-byte (FINAL sha `aa291f15…`, `cmp` identical); at the
FBB-12 promotion the same day the C `goldenpatch` reproduced the newly promoted goldens byte for byte
(`pm7500` `02ecfbb1…`, Gossamer `fae4d579…`). The C tools
accept only canonical input — a non-canonical PEF is refused before any work — so staged builds with
modified PEFs stay the frozen Python's role. Details: [register](../../development/Python_Code_Register.md) §4 status notes.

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

## Owner decision (2026-12-02): completion is a Beta B4 exit gate
**Beta B4 cannot close until this ADR is completed in full:** every Python file in `copland-os/`
has been ported (C99 host tool on `libcoplandhost`, in-guest test, or POSIX `sh`) or pruned
(RETIRE/ARCHIVE in the [register](../../development/Python_Code_Register.md)), and each port has
passed its equivalence gate (Decision 4) before its Python reference was removed. The owner chose
this over a narrower gate covering only the prune pass and the end-user image patcher path.

* **Size at the decision (2026-12-02, `git ls-files`):** 67 tracked Python files, 13 942 lines
  (the register's 2026-11-30 count was 41 files, 10 113 lines; most of the growth is B3 work —
  `tests/b3_native_reference/`, `tools/s755-reference/`).
* **Estimate (not a measurement):** 9–14 weeks of working sessions in total; about 3–4 weeks of it
  is the prune pass plus the image-patcher path. Equivalence gates that need emulator runs (harness
  ports, CST verdicts) cannot be checked while CST runs are paused (owner, 2026-12-02).
* **Exemption (owner, 2026-12-02, "for now"):** Ghidra scripts and Claude skill scripts are exempt
  from the Python rule — both the freeze and the B4 gate. Today that is `.claude/skills/**/*.py`
  (5 files, 344 lines, including the two Ghidra scripts `ghidra_query.py` and `tb_seed.py`).
  Ghidra's scripting interfaces are Java or Python only. The owner may revisit the exemption.

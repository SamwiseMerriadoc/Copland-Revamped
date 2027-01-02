# Beta B4 Research Brief: Dedicated 68K Assembler & C Toolchain

**Document ID:** `COPLAND-B4-68K-TOOLCHAIN-BRIEF`  
**Date:** 2026-12-07 (revised the same day after a feasibility review)  
**Target Stage:** Phases 1–2: Beta B4 ("Appalachia"), done. Phases 3–4: Gamma Dev GD1 ("Dinocephalia"), moved there by the owner on 2026-12-24  
**Status:** **ADOPTED WITH CORRECTIONS (owner, 2026-12-07):** "Adopt Phases 1–2 with the corrections above. Phase 3 should become '2B first; 2A only if 2B's ABI gaps prove costly', and the CFM-68K question should be answered before Target B is chosen. Phase 4 stands as written." The corrections are built into this revision and listed in §4.  
**Owner Framing (2026-12-07):** Prioritize establishing a dedicated 68K assembler/C toolchain prior to Golden Master release. This directly supports pre-GM Blue Box compatibility (`FBB-*`, probes, test suites) and lays the foundation for post-GM **LT-2** ([roadmap](../mvp/roadmap.md#long-term-development-after-the-golden-master): clean-room C99 non-Carbon Mac OS 8.5–9.1 expansion inside D11E4).

---

## 1. Current Repository Baseline (`VERIFIED`, 2026-12-07)

68K machine code inside `copland-os` is authored in three places today:

1. **Hand-encoded `uint16_t` templates in PowerPC C99 ([blue_box_68k_exception_vectors.c](../../source/copland/system/blue_box_68k_exception_vectors.c), 1,533 lines):**
   - **Five** hand-encoded 68K code templates, about 257 words in all: `gPack7Stub` (10 words), `gSoundDispatchStub` (12), `gFixMathStubs` (4 × 10), `gResForkStubs` (4 × 45) and `gLayerDispatchStub` (15).
   - Each template is **written at install time**: absolute `JMP` targets (Apple's routine descriptor, our descriptors) go into fixed word slots, e.g. `gLayerDispatchStub[7..14]`, `gPack7Stub[5..9]`. The arrays are therefore writable `static uint16_t`, not `const`.
   - `gToolboxTrapStubs` and `gOSTrapStubs` are **not** hand-encoded: they are tables filled at start-up (`$AC00|n`, and `$A000|n, RTS`). They stay as they are.
2. **CST-15 68K sources ([tests/b3_stress_suite/guest68k/](../../tests/b3_stress_suite/guest68k/build.sh)):** `cst15_guarded.s` (81 lines) and `cst15_fault_helper.s` (49 lines). `build.sh` already uses the host's `m68k-linux-gnu-as` when installed and the Podman image otherwise; both gave identical bytes (2026-12-01). The assembled `cst15_guarded` words are copied **by hand** into [cst_bluebox.c](../../tests/b3_stress_suite/guest/cst_bluebox.c) as `k68_guarded`. This is the existing precedent for Track 1.
3. **Single-segment 68K reference probes (`tests/b3_native_reference/{busprobe,launchprobe,gestaltprobe}/build.sh`):** `BusErrProbe.s` (456 lines), `GestaltProbe.s` (793) and `LaunchProbe.s` (1,093). Each `build.sh` runs `m68k-linux-gnu-as -m68040 --register-prefix-optional`, `ld -Ttext=0`, `objcopy -O binary` and `objdump` **only** inside the Podman image `localhost/m68k-binutils:f40` (Fedora 40 + `binutils-m68k-linux-gnu`), then wraps the flat code into a single-segment `CODE 1` MacBinary II `APPL` with the C99 host tool [mk68kapp.c](../../tools/mac68k/mk68kapp.c) (PC- and `A5`-relative addressing only; ≤ 32 KB near-branch window).

Host environment:

- The [Makefile](../../Makefile) detects `powerpc64-linux-gnu-gcc -m32` / `powerpc-linux-gnu-gcc` for the **11** PowerPC 601 PEF targets (`PEF_TARGETS`). No m68k tool is configured.
- **Fedora 45 ships the m68k cross tools as ordinary packages** (`dnf list`, 2026-12-07): `binutils-m68k-linux-gnu` 2.47 and `gcc-m68k-linux-gnu` 16.2.1. Neither is installed on the development host yet (installing needs `sudo`; owner action). `qemu-m68k-static` is installed.
- The current build reproduces the tracked canonical `68kExceptionVectors.pef` exactly (`build/pef/` and `config/pef/canonical/` both `2dddd6dd…`), so the canonical hash is a usable byte-exactness gate.
- **ADR-0009 (Beta B4 exit gate):** new host tools must be C99 or POSIX `sh`; no new Python ([ADR-0009](../decisions/architecture-decision-records/ADR-0009-python-deprecation-and-native-tooling.md)).
- **Repository hygiene ([AGENTS.md](../../AGENTS.md) §4 Rule 3):** never commit Apple ROMs, headers, system binaries or disk images. GPL build tools (`gcc`, `binutils`, Retro68) are fine at build time as long as no GPL runtime code or Apple headers end up in what we ship.

---

## 2. Track 1 vs. Track 2

| Dimension | Track 1: Host 68K Assembler + C99 Stub Emitter | Track 2: 68K C Compiler (`2B` `gcc-m68k-linux-gnu` first; `2A` Retro68 only if needed) |
| --- | --- | --- |
| **Core purpose** | Readable, symbolic 68K assembly for Blue Box vector/trap front-ends and small probes; C99 stub headers generated during `make`. | Compile C99 into 68K Classic Mac code: larger apps, `WDEF`/`MDEF`/`CDEF`/`LDEF`, 68K libraries, possibly CFM-68K. |
| **Toolchain** | GNU `binutils-m68k-linux-gnu` (same dialect as all existing `.s` files) + a small C99 emitter `stub2h.c` (~150–250 lines). | `2B`: distro package, plus our own `crt0`, linker script and ABI glue. `2A`: a GCC fork built from source plus its own tools. |
| **Classic Mac ABI** | Written by hand in `.s` (`pascal` stack clean-up, `A5` globals, A-traps, register-based OS traps). | `2B`: no `pascal` convention (asm thunks needed), `A5` globals need our `crt0` and position-independent code (`-mpcrel`); A-traps are simple inline-asm macros. `2A`: native support. |
| **Immediate effect** | Replaces the five hand-encoded templates and the hand-copied CST-15 words; removes Podman from the probe builds. | Lets probes such as `LaunchProbe.s` and larger 68K test suites be written in C. |
| **Effort / risk** | **Low; about 2–4 working sessions.** Zero runtime change when byte-exact. | `2B`: medium. `2A`: medium–high (fork build, cross-host setup). |

Track 1 and Track 2 are sequential, not alternatives.

---

## 3. Instructions for the Beta B4 Agent

Execute in order once Beta B4 ("Appalachia") begins.

### Phase 1: Host Audit & Native GNU Assembler (no Podman)

1. **Use GNU binutils, not vasm.** vasm's licence allows free use only for non-commercial purposes, which is awkward for a public repository. Its Motorola syntax also differs from the GNU-as dialect of the ~2,500 existing `.s` lines; whether its `std` syntax module would avoid porting is `UNKNOWN` and not worth testing while binutils works.
2. **Audit availability on the supported hosts** ([fedora.md](../platforms/host-platforms.md#fedora-45), [debian.md](../platforms/host-platforms.md#debian-12-and-ubuntu), [windows-11.md](../platforms/host-platforms.md#windows-11)): Fedora 45 `binutils-m68k-linux-gnu` 2.47 (`VERIFIED` available); Debian / Ubuntu `binutils-m68k-linux-gnu` (`UNKNOWN`, check); Windows builds PEFs under WSL 2 Ubuntu already ([Windows setup guide](../platforms/Beta_B3_Windows_Setup_Guide.md)), so the same apt package applies there. Record the install line in each platform guide.
3. **Integrate detection into the [Makefile](../../Makefile):** `M68K_AS`, `M68K_LD`, `M68K_OBJCOPY`, `M68K_NM`, printed by `make info`, alongside `PPC_CC`.
4. **Probe builds:** give `tests/b3_native_reference/{busprobe,launchprobe,gestaltprobe}/build.sh` the host-first / Podman-fallback logic `guest68k/build.sh` already has, and confirm identical bytes against the current Podman outputs.

**Progress (2026-12-19, Claude):**
- Step 2: Ubuntu 24.04 ships `binutils-m68k-linux-gnu` (universe, 2.42-4ubuntu2.x; packages.ubuntu.com and Launchpad, `VERIFIED` from the package pages). Debian 12: `UNKNOWN` (not found in this search). This Fedora host does not have the package installed; installing it needs the owner's approval (a system change).
- Step 3: done. The Makefile sets `M68K_AS`, `M68K_LD`, `M68K_OBJCOPY` and `M68K_NM` from `m68k-linux-gnu-*` on the `PATH` (empty when missing), and `make info` prints them.
- Step 4: done for the Podman path. `busprobe`, `launchprobe` and `gestaltprobe` `build.sh` use the host tools when present and the Podman image otherwise, as `guest68k/build.sh` does. Rebuilt through the edited scripts, all six outputs (`.code` and `.bin` of each probe) are byte-identical to the earlier Podman builds (`VERIFIED`, SHA-256). The host path waits for the package.

### Phase 2: C99 Stub Emitter (`stub2h.c`) & Byte-Exact Proof

1. **Write `tools/mac68k/stub2h.c`** (C99, registered in `CMakeLists.txt` like `mk68kapp.c`; no Python):
   - Input: the flat `.text` binary plus the `m68k-linux-gnu-nm` text output (simpler and safer than parsing ELF).
   - Output: a C header with the stub words and `#define k<Stub>Patch_<Name>_WordOffset` for every `patch_*` label.
   - **The emitted arrays must stay writable and keep the existing names, dimensions and definition order** (e.g. `static uint16_t gLayerDispatchStub[15] = {…}`). `static const` would move them out of the data section, change the PEF and break the install-time writes.
   - Host CTests for `stub2h` under `tests/unit/`.
2. **Decide where the generated header lives (owner decision before wiring).** Either (a) generate it under `build/` and make the `68kExceptionVectors.pef` build require the m68k assembler, with the same skip-if-missing behaviour as `PPC_CC`; or (b) commit the generated header next to its `.s` source and have `make check` re-assemble and diff it when the assembler is present. (b) keeps every PEF buildable without m68k tools but bends AGENTS.md §4 Rule 4.
3. **Pilot, byte-exact:** translate one template (`gLayerDispatchStub` or `gPack7Stub`) into `.s` (e.g. `source/copland/system/m68k/`), wire it into the build, and require that the generated words equal the current array and that `build/pef/68kExceptionVectors.pef` still hashes `2dddd6dd…` (the canonical file).
4. **Migrate the rest** (`gSoundDispatchStub`, `gFixMathStubs`, `gResForkStubs`) with the same check, then replace the hand-copied CST-15 `k68_guarded` words with the generated header.

**Progress (2026-12-19, Claude):**
- Step 1: done. `tools/mac68k/stub2h.c` (C99, CMake target `stub2h` in `tools/host/CMakeLists.txt`) and the asset-free CTest `tests/unit/test_stub2h.c` (`unit_stub2h`, `unit_stub2h_run`: exact header text for the `gPack7Stub` words, `--rows` output, five refusals) pass. The header names the input by its base name only, so no build path ends up in a committed file.
- Step 2: **decided by the owner on 2026-12-19: option (a).** The generated header lives under `build/`, and building `68kExceptionVectors.pef` requires the m68k assembler, skipped loudly when it is missing, as with `PPC_CC`.
- Step 3: **done (2026-12-19, about 23:44).** `gPack7Stub` now lives in `source/copland/system/m68k/pack7_stub.s`. The Makefile assembles it with the host's `binutils-m68k-linux-gnu` 2.47 (installed by the owner the same evening), runs `stub2h` into `build/gen/m68k/pack7_stub.h`, and `blue_box_68k_exception_vectors.c` includes that header in place of the hand array; the install code uses the generated `kPack7StubPatch_*_WordOffset` names. Checks (`VERIFIED`): the generated array equals the hand array; the PowerPC object `blue_box_68k_exception_vectors.ppc.o` is byte-identical to the one built from the hand array (`cb3f6a15…`); `make toolchain-eq` reports the canonical `68kExceptionVectors.pef` equal to the C build (timestamp masked), 18 identical, 0 different. With `M68K_AS` empty, `make pef` builds the other 17 PEFs and prints a loud SKIP. CI's Ubuntu and Fedora 45 lanes now install the package.
- Step 4 (the other stubs, then CST-15's `k68_guarded` words): done on 2026-12-23, see below.

**Progress (2026-12-23, Claude; local commits, nothing run on a machine):**
- Step 4: **done.** Every hand-encoded 68K template of `blue_box_68k_exception_vectors.c` now lives in `source/copland/system/m68k/*.s`: `gPack7Stub` (10 words), `gSoundDispatchStub` (12), `gFixMathStubs` (4 × 10), `gResForkStubs` (4 × 45) and `gLayerDispatchStub` (15). The install code uses the generated `k<Stub>Patch_<Name>_WordOffset` names. All PEFs, PowerPC objects and guest programs (78 files, built with `SOURCE_DATE_EPOCH=0`) are byte-identical to the build before (`VERIFIED`); `68kExceptionVectors.pef` is `bf33d2b5…` before and after.
- The CST guest had five such arrays, not one: `k68_lin` (9 words), `k68_sum` (7), `k68_call` (8), `k68_ticks` (4) and `k68_guarded` (107). All come from `.s` files in `tests/b3_stress_suite/guest68k/` now (`stub2h --const`, `make m68k-guest-headers`, used by the CST, WS-R and both probe build scripts). `CSTRunner.bin` is byte-identical (`503e1435…`).
- `make check` runs `make check68k` (`tools/scripts/check_68k_templates.sh`), which fails on a new template in C. It counts 68K control-flow opcodes outside comments against a short allow-list with reasons; code without any of them would pass.
- One 68K byte template is left in C, on the allow-list: `commtoolbox_new_tail` (70 bytes, FBB-15) in `tools/host/goldenpatch/stage4b.c`, a patch into Apple's code pinned by SHA-256. Moving it is a separate step.

### Phase 3: Track 2 — `2B` first; `2A` only if `2B`'s ABI gaps prove costly

1. **Option 2B (`gcc-m68k-linux-gnu`, Fedora 45: 16.2.1).** Freestanding (`-ffreestanding -nostdlib`, no libgcc/newlib linked), so no runtime licence enters the output. Build the missing pieces and measure their cost:
   - a clean-room `crt0.s` that sets up the `A5` world;
   - `pascal` callback thunks (asm) and inline-asm A-trap macros;
   - a check that m68k-linux struct alignment (2-byte) matches Mac 68K layout (`STRONGLY SUPPORTED`, test it);
   - `mk68kapp.c` extensions only if multi-segment code or resources are needed.
2. **Option 2A (Retro68 / `m68k-apple-macos-gcc`) only if 2B's thunks and `crt0` prove costly.** If evaluated: use only the free Multiversal Interfaces (never Apple's Universal Interfaces), and record build time, disk footprint and Windows/WSL reproducibility.
3. **Answer the CFM-68K question before choosing Target B.** Find out whether 2B (or 2A) can produce a CFM-68K fragment at all; Retro68's CFM-68K support is `UNKNOWN`. If neither can, Target B is a custom `WDEF`/`CDEF`.
**Preparation done without a C compiler (2026-12-23, Claude):**
- `tools/mac68k/rt/crt0.S`: clears the program's globals below `A5`, starts the managers, calls `main68k`, ends with `_ExitToShell`. The jump table entry itself is the one `mk68kapp.c` already writes (entry 0 of `CODE 1`).
- `tools/mac68k/rt/pascal.inc`: `PASCAL_IN` (the Toolbox calls a C function) and `PASCAL_OUT` (C calls a Pascal routine) for byte, word, long and pointer parameters and results. GCC's m68k convention returns pointers in `A0`; both macros handle that.
- `tools/mac68k/rt/atraps.h`: trap words for `.S` files and static inline functions for GCC. The trap-calling templates were assembled with register operands filled in by hand; **no 68K C compiler has compiled the header**.
- `tests/m68k_toolchain/` (`make m68k-rt`, part of `make check`): "M68K RT Probe", assembler only, which uses all of the above, including two QuickDraw bottleneck callbacks from the Toolbox. Assembled and linked only; **not run** on Copland or System 7.5.5.

**What Phase 3 still needs (owner decision: install or not):**
- Package `gcc-m68k-linux-gnu`, version **16.2.1-1.fc45** (Fedora repository; 32.2 MiB download, 104.3 MiB installed, GPL; `dnf info`, 2026-12-23). Its binutils are already installed; its `gmp-devel`, `mpfr-devel` and `libmpc-devel` requirements are too. Command: `sudo dnf install gcc-m68k-linux-gnu`.
- What it is for: compiling C to 68K code for test programs, probes and possibly definition procedures.
- Fedora describes its cross compiler as supporting kernel builds only. That fits our freestanding use, but whether it ships `libgcc.a` is `UNKNOWN` (needed for 64-bit arithmetic, or for `-m68000` multiplication and division).
- To find out once it is installed: where writable globals go (`-mpcrel` alone puts them in the code segment; whether `-msep-data` or a linker script gives `A5`-relative data is `UNKNOWN`), the 2-byte struct alignment (`-mno-align-int` and Mac layout), and whether `atraps.h` compiles and behaves.

   - **Target A (Classic `APPL` + `pascal` callbacks + `A5` data):** a C99 companion to `GestaltProbe` or a dialog-callback test, run on Copland's Blue Box and on the 68K reference (`QEMU q800`, System 7.5.5).
   - **Target B (chosen after step 3):** a minimal CFM-68K library binding (`gestaltMixedModeCFM68K`) if a toolchain can emit one, otherwise a custom `WDEF`/`CDEF`, on Copland and System 7.5.5.

### Phase 4: Architecture Decision Record (ADR) & Verification Gates (unchanged)

1. **Author a decision memo / ADR** in `documentation/decisions/architecture-decision-records/` comparing measured Track 1 + Track 2 results (build complexity, cross-host DX, license cleanliness, ABI coverage) and ask the owner before committing Track 2 into the mandatory build.
2. **Mandatory verification before any commit:**
   - Run `make check` and `make debug` (all CTests, unit tests, lint, `cst-guest`, and Markdown link checks must pass).
   - If `68kExceptionVectors.pef` (bytes or hash) or any guest binary changes, run the full **`run_cst.py` suite across all current builds** (`pm7500`, `pmg3dt`, `pm7100`, rebuilding `pm7100` via `build/pm7100_tools/build_pm7100.sh` first — see `AGENTS.md` §4 Rule 7).
   - Classify all findings in reports strictly (`VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`) and synchronize `documentation/development/build-instructions.md`, `documentation/progress/`, and `documentation/README.md`.

---

## 4. Corrections Made in This Revision (feasibility review, 2026-12-07)

| Original brief | Corrected |
| --- | --- |
| "7 raw `uint16_t` opcode arrays" | 5 hand-encoded templates (~257 words); the toolbox/OS trap tables are generated at start-up and stay. |
| Generated `static const uint16_t k…[]` | Must stay writable `static uint16_t` with the same names, sizes and order; otherwise the PEF changes and the install-time writes fail. |
| No native m68k tools; Podman needed | Fedora 45 packages `binutils-m68k-linux-gnu` 2.47 and `gcc-m68k-linux-gnu` 16.2.1; `guest68k/build.sh` already prefers the host tools. |
| `binutils` or `vasm` | GNU binutils only (vasm licence and syntax). |
| Generated header location left open | Owner decision required (Phase 2 step 2). |
| CST-15 68K code not mentioned | Included: its hand-copied words move to the generated header. |
| Track 1 effort 1–2 weeks | About 2–4 working sessions. |
| Phase 3: benchmark 2A and 2B side by side | 2B first; 2A only if 2B's ABI gaps prove costly. |
| Target B: `DEF` or CFM-68K, open | Answer whether a toolchain can emit CFM-68K before choosing Target B. |

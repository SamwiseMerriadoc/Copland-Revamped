# Beta B3: Native System 7.5.5 Comparison Plan (68K Compatibility)

* **Document ID:** `B3-NATIVE-CMP-01`
* **Date:** 2026-12-01
* **Status:** **APPROVED by the owner (2026-12-01): scenarios (§5), pass rules (§6), and colour-depth alignment (§6.4: 256 colours on the PPC reference, and on Copland for 68K comparison runs).** The first-launch baseline (§3) and the bus-error probe (§4, on all three machines) have been run. The comparison scenarios (§5) and pass rules (§6) are proposals.
* **Closes:** B3 exit criterion 6 ("agnostic" 68K compatibility, owner definition 2026-11-30), together with F-24 (criterion 7).
* **Rationale and history:** [B3 68K Side-by-Side Reference Rationale](../research/B3_68K_Side_By_Side_Reference_Rationale.md)

## 1. What "agnostic" means here

The owner's definition (2026-11-30): programs written for System 7.5.5 must run on Copland "as though they were doing so on a native machine… completely agnostic to the true operating system".

This plan makes the definition testable:

> **A Copland behaviour counts as a defect when a 7.5.5 program can observe it, and it differs from what the same program observes on *both* native references.**
>
> When the two native references disagree with each other, the difference is not a Copland defect. It is classified as one of:
> * a 68K/PowerPC architecture difference, which Apple's own machines also show;
> * an environment difference (colour depth, disk contents);
> * an emulator-fidelity gap.
>
> Copland must then match the reference that has the same architecture as the code path the program uses on Copland. Copland is PowerPC, so 68K code runs through its 68K emulator ("Blue Box") and fat applications run their PowerPC code.

## 2. The three machines

| | PPC reference | 68K reference | Copland (system under test) |
| --- | --- | --- | --- |
| Emulator | DingusPPC `pm7500` (project build) | QEMU 8.2.9 `q800`, project build (`tools/qemu-m68k/`) | DingusPPC `pm7500` / `pmg3dt` |
| OS | System 7.5.5, from Apple's Power Mac CD | System 7.5.3 universal + System 7.5.5 Update | Copland D11E4, Beta B3 golden |
| CPU seen by 68K code | 68020 (Apple 68K emulator; CPUFlag 2) | 68040 (CPUFlag 4) | Copland 68K emulator |
| Fat applications run | PowerPC code | 68K code | PowerPC code |
| Display | 640×480, **256 colours** since 2026-12-01 (was Millions; Monitors & Sound) | 640×480, 256 colours (`-g 640x480x8`) | **256 colours for 68K comparison runs** (owner decision 2026-12-01; set per run, see §6.4) |
| Images (local only) | `s755_reference_programs_v1.img` → `…_firstlaunch_v1.img` | `s755_ref68k_programs_v1.img` (+ `pram_programs_v1.img`) → `…_firstlaunch_v1.img` | `copland_b3_piedmont_256mb_{pm7500,gossamer}.img` |
| Tools | `tools/s755-reference/ppc/` | `tools/s755-reference/m68k/` | `tests/b2s_stress_env/`, `tests/b3_stress_suite/` |

## 3. First-launch baseline (Step 1, 2026-12-01)

**Method.** Each program was started for the first time on a fresh copy of each machine's programs image. One basic action was performed, and the program was quit. Every dialog shown on first launch was answered identically on both machines: name "B3 Reference", registration "Never", "Don't Save".

Screenshots are in `build/s755_ref68k/shots/2xx_*` and `build/s755_reference/shots/3xx_*`.

| # | Program | Basic action | 68K reference | PPC reference | Classification |
| --- | --- | --- | --- | --- | --- |
| 1 | ClarisWorks 4.0 | Personalize → New WP document → type a line → Quit → Don't Save | PASS | PASS (identical dialogs) | — |
| 2 | HyperCard 2.3 | Home stack → ⌘3 next card → Quit | PASS | PASS | — |
| 3 | MacDraw Pro 1.5 | Personalize → untitled drawing → draw rectangle → Quit → No | PASS | PASS | The 68K run left the rectangle tool selected (repeated palette clicks: tool lock); automation artifact, `HYPOTHESIS` |
| 4 | Disinfectant 3.7.1 | Launch → Quit | PASS | PASS | — |
| 5 | TattleTech 2.84 | Launch (General Hardware) → Quit | PASS: "Mac Quadra 800 (35)", 32-bit | PASS: "Power Mac [7500\|7600] (68)" | machine identity (expected) |
| 6 | ResEdit 2.1.3 | Splash → Open dialog → Cancel → Quit | PASS | PASS | — |
| 7 | ~~SoundMaster 1.8.5 (cdev)~~ (**dropped 2026-12-02**, owner decision: classic control panels) | Open panel → close | PASS | PASS | The file list shows "Temporary Items" only on the 68K disk (installer residue): environment |
| 8 | Lemmings 1.5.2 | Title → Let's Go → level 1 plays → Quit → OK | PASS | **refuses**: "Lemmings only runs in 256 color mode, or Black and White." | **environment** (`VERIFIED`): the PPC reference ran at Millions of colours. After the switch to 256 colours (2026-12-01), Lemmings runs on the PPC reference too |
| 9 | ~~Glider PRO~~ (**dropped 2026-12-02**, owner decision) | Title → New Game → Esc → Quit → Don't Save | PASS | **asks for the original key disk** ("Insert your original Glider PRO disk"), then exits on Cancel | **architecture**: same bytes on both disks. The fat application runs different code on PowerPC (`HYPOTHESIS`: the key-disk check is in the PowerPC code path) |
| 10 | ~~After Dark 3.0 (cdev)~~ (**dropped 2026-12-02**, owner decision: classic control panels) | Open panel → Demo (Flying Toasters Pro) → wake → close | PASS (demo runs) | panel PASS; **Demo did not start** (3 attempts) | colour depth **`DISPROVEN`** (the Demo still does not start at 256 colours, 2026-12-01). Remaining `HYPOTHESIS`: DingusPPC pointer jitter cancels the demo |
| — | MacsBug 6.5.4a1 | staged only, not installed (System Folder) | — | — | not a launch test |

**Other differences that are not test results:**
- The PPC reference shows an Energy Saver notice at every boot and has a Control Strip. Both come from Apple's Power Mac 7.5.5 install, not from the universal 68K install.
- Installers chose architecture-specific code. ClarisWorks and HyperCard are 68K-only on the 68K disk and fat (PowerPC code in the data fork) on the PPC disk. This is why the 68K reference exists: on the PPC reference these programs never touch the 68K emulator.

## 4. Bus-error delivery probe (BusErrProbe, `tests/b3_native_reference/busprobe/`)

**Purpose.** BusErrProbe is the native counterpart of CST-15 / F-24. CST-15 probes Copland's memory protection, which System 7.5.5 does not have. BusErrProbe instead records what a classic 68K program can observe when it takes a bus error:

- **T1:** the 68K vectors at `0x8` (bus error) and `0xC` (address error);
- **T2/T3:** loads and stores to unmapped addresses with the program's own handler installed at `0x8`;
- **T4:** the same load with the system's handler in place.

BusErrProbe is a 1,674-byte hand-written 68K application. It is assembled with GNU as and packaged by the C99 tool `tools/mac68k/mk68kapp.c`: CODE 0, CODE 1, SIZE −1, MacBinary II, SHA-256 `1d1cb98d…`. It writes `BusErrProbe Log`.

| | 68K reference (Quadra 800) | PPC reference (7500, Apple 68K emulator) | Copland B3 (`pm7500`) |
| --- | --- | --- | --- |
| T1 `vec08` / `vec0C` | `000304D6` / `000304D8` (valid) | `0006FA76` / `0006FA78` (valid) | **`000A0000` / `000A0000` (unmapped)** |
| CPUFlag, SysVersion | `04`, `0755` | `02`, `0755` | `02`, **`0800`** |
| T2 load `FC000000` (NuBus slot C) | **FAULT** → program handler; frame format **7** (68040 access error), SR `2000` (supervisor), FA `FC000000`; resumed | no fault, `FFFFFFFF`: DingusPPC returns all-ones for unmapped physical addresses (fidelity gap, `UNKNOWN` on real hardware) | **FAULT** → handler; format $B, SR `2000`; resumed |
| T2 load `F9000000` | no fault (QEMU's NuBus video card is in slot 9) | no fault, `FFFFFFFF` (as above) | **FAULT** → handler; format $B; resumed |
| T2 load `60000000` (super slot space) | **FAULT** → handler; format 7, SR `2000` | **FAULT** → handler; frame format **$B** (68020/030 long bus fault), SR **`0004` (user mode)**, FA `60000000`; resumed | **FAULT** → handler; format $B, SR `2000`; resumed |
| T3 store (first faulting address) | **FAULT** → handler; format 7 | **FAULT** → handler; format $B (frame carries the store data `5AA55AA5`) | **FAULT** → handler; format $B; resumed |
| T4 unhandled load | alert *"The application "unknown" has unexpectedly quit, because an error of type 1 occurred."*; system continues | same alert; system continues | **recursive `kIllegalInstructionException` at `RunEmulator+0x43C` (F-24 path); "Unhandled task exception … task 'BEPr'"; no alert**; system continues |

**Native contract (`VERIFIED` on both references):**
1. Vectors `0x8` and `0xC` always point to valid system handlers.
2. A program's own handler at `0x8` receives every bus error, with a well-formed frame, and can resume. The frame is format 7 on a 68040; format $B in Apple's 68K emulator, running in user mode.
3. With no program handler, the system quits only the faulting program ("error of type 1") and continues.

Copland B3 breaks (1). Its vectors hold the unmapped `0x000A0000` (F-24 dissection), so (2) and (3) cannot happen.

### 4.1 Copland leg

The probe is run on Copland by `tests/b3_native_reference/run_busprobe_copland.py`: scratch copy of the B3 golden, BusErrProbe in Startup Items, LLNub recording, log read back from `:Mac OS Folder:Startup Items:BusErrProbe Log`.

Run `20261201_131409_busprobe_pm7500` (`pm7500`, 128 MB): 71 nub notifications. 70 are TaskHalted, propagated with op 105 `W = 1`; one is "Unhandled task exception at `0x6F312E44`, task 'BEPr', type `kIllegalInstructionException`".

### 4.2 What the Copland column shows

* **Delivery works.** Copland's Blue Box delivers 68K bus errors to a program's own handler with a well-formed format-$B frame, the same as Apple's 68K emulator. The program resumes (T2/T3, `VERIFIED`).
* **The system default is missing.** Vectors 2 and 3 point to unmapped `0x000A0000`, so an unhandled bus error goes to the emulator's double-fault trap. The program dies without the native alert (T4).

That is the whole of F-24 as seen by a 7.5.5 program. The re-scoped fix is in [F-24 Re-Scope](../research/findings/F24_Rescope_Native_7.5.5_Exception_Semantics.md).

Two more observable differences:

* `SysVersion` is `0x0800` on Copland. **Owner decision 2026-12-01: tolerated** unless it changes a program's behaviour. When a scenario differs between Copland and the references, check whether the program reads the system version (`SysVersion`, Gestalt `'sysv'`) and whether its behaviour depends on it. If it does, record the finding and reopen R3 (re-scope R3).
* SR `2000` (supervisor) in the frame. This matches the 68K reference; the PPC reference shows user mode (`0004`). It is an emulator/architecture difference, not a defect under §1.

## 5. Proposed comparison scenarios (for approval)

Every scenario is run on all three machines from the same starting images. Screenshots are taken at each step, and the result is the visible program behaviour plus any log the program writes.

| ID | Scenario | Programs | Evidence |
| --- | --- | --- | --- |
| A-01 | First launch + basic action + quit (§3 script) | all 7 (Glider PRO, After Dark and SoundMaster dropped 2026-12-02) | screenshots per step |
| A-02 | Second launch (preferences already written) + same action | all 7 | screenshots |
| A-03 | Document round-trip: create, save, close, reopen, verify contents | ClarisWorks, MacDraw Pro, HyperCard (new stack) | file bytes (host) + screenshots |
| A-04 | Machine identity as seen by programs (Gestalt, CPU, FPU, memory, addressing) | TattleTech General Hardware/CPUs/Software pages | page screenshots; differences against the PPC reference are expected to be architecture-explained |
| A-05 | Bus-error delivery (BusErrProbe T1–T4) | BusErrProbe | `BusErrProbe Log` + screenshots |
| A-06 | Resource access by a 68K tool: open a System-file copy read-only, browse types | ResEdit | screenshots |
| ~~A-07~~ | **Dropped 2026-12-02** (owner decision: classic control panels are not tested) | — | — |
| A-08 | Games (timing approximate) | Lemmings (256 colours); Glider PRO dropped 2026-12-02 | screenshots; timing not pass/fail |
| A-09 | Virus scan of the disk (File Manager walk, heavy 68K code) | Disinfectant | result summary |
| A-10 | Unexpected-quit recovery: after A-05 T4, launch another program and use it | BusErrProbe + ClarisWorks | screenshots |

## 6. Proposed pass rules

1. **Pass:** Copland matches both native references, or matches the reference of the same architecture where they differ for a classified reason (§1).
2. **Defect:** any other observable difference. It is logged in the B2-S/B3 ledger. Under the owner's scope rule it becomes an F-Series number only when it is a failure: crash, hang, data loss, or wrong result.
3. **Timing** is never pass/fail for games or animations. The 68K reference runs about 1.45× a real Quadra 800 on simple loops (`tools/qemu-m68k/README.md`). DingusPPC timing is not calibrated.
4. **Environment alignment (approved 2026-12-01):** all three machines run at 256 colours for 68K comparisons.
   * **PPC reference:** switched with Monitors & Sound. Saved as `s755_reference_256c_v1.img` (`f2c9baf2…`) plus `nvram_256c_v1.bin` / `pram_256c_v1.bin` (DingusPPC keeps the depth in its NVRAM/PRAM files). This is now the starting state for comparison runs.
   * **Copland:** the B3 golden images are not modified (Rule 15). Each 68K comparison run first sets 256 colours in the Monitors control panel, using the STRESS-07 Monitors-CP automation (since 2026-12-24: "Sounds & Monitors"; Apple's panel is retired), before the scenario starts. (To be built with the comparison runner.)

   The original options were: either set both references and Copland to 256 colours, or record each at its own depth. Changing the PPC reference's depth is a settings change and needs the owner's approval.

## 7. Open items

* Owner approval of §5 and §6, and of the colour-depth alignment (§6.4).
* DingusPPC returns `0xFFFFFFFF` for unmapped physical addresses, where real hardware raises a bus error/machine check. This only affects T2 addresses outside the PowerPC page tables. Recorded as an emulator-fidelity note. No change is proposed; it is not on the Copland path.
* After Dark Demo on the PPC reference (`UNKNOWN`).

## 8. Runner and first results (2026-12-01/02) — 68K TEST WORK, INCOMPLETE

* **Runner:** `tests/b3_native_reference/compare/` (`run_compare.py --machine {ref68k,refppc,copland_pm7500,copland_pmg3dt} --scenario A-xx`). One fresh boot per program; Copland at 256 colours; files read back from the disk afterwards; `montage_compare.py` puts the machines side by side. `tools/scripts/hfs_sets.sh programs [--golden STAGED.img]` installs the reference's program files on a copy of a Copland image.
* **Probe:** `tests/b3_native_reference/launchprobe/` (LaunchProbe, 68K): default volume/folder, `CurApRefNum` FCB, own-file opens and writes, sibling files, scrap. Scenario `X-LP` runs it next to Lemmings, HyperCard and ClarisWorks.
* **Results and defects:** see the [failure ledger](../failures/LEDGER.md), section "B3 Native Comparison A-01..A-10" (FBB-1, D2–D11).
* **Owner decisions (2026-12-02):** Glider PRO and the classic control panels (After Dark, SoundMaster, scenario A-07) are dropped; CST runs are paused while the 68K environment is worked on.


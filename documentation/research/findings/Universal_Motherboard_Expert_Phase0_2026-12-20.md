# Universal Motherboard Expert: Phase 0 Evidence Step

| Field | Value |
| --- | --- |
| Date | 2026-12-20 |
| Asked by | Owner, 2026-12-20: "Run the phase 0 evidence step. Afterwards, pause again" |
| Owner's decision after it | 2026-12-20: back to the B4 worklist, and the UMBE (Universal Motherboard Expert) goes under Gamma Dev GD1 |
| Study | [Universal Motherboard Expert: Feasibility](Universal_Motherboard_Expert_Feasibility_2026-12-20.md), §5.8 phase 0 and §8 questions Q1 to Q9 |
| Who did what | Owner's rule 8 (AGENTS.md §4): Qwen was not active, so Sonnet built the test expert (coding) and read the binaries (bulky reading). Claude (Opus) planned the step, reviewed the code, ran the boots and spot-checked the readings. |
| Method | Three scratch boots of the Beige G3 with a do-nothing test expert added. Read-only disassembly of DFM, the Mac OS Loader, `PSMotherboard` and the `Interrupts` library from the Gossamer golden (`1b058230…`, never written). |
| Evidence classes | `VERIFIED` (read in a binary, or seen in a run), `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN` (AGENTS.md §4 rule 2) |

## 1. Result

**No finding stops the design.** Every question that could have sunk it has an answer, and the answers fit the study's plan with three refinements.

| Question | Answer | Class |
| --- | --- | --- |
| Does the loader pick up a **new** expert file in `Hardware Support`? | **Yes.** The test expert ran on the Beige G3 from a file the image never had before. | `VERIFIED` (runs `20261220_112442`, `20261220_113034`) |
| When two experts claim the same board, which wins? | **The higher version.** Ours at 2.0.0 ran instead of Apple's patched `PSMotherboard` (1.0.0, which also lists `AAPL,Gossamer` under Option B); ours at 0.5.0 never ran. On a tie the first in list order is kept, and that order is unknown, so ours must be strictly higher. | `VERIFIED` (runs, and `HigherVersion` read in both DFM and the loader) |
| Is an extra, losing expert file harmless? | **Yes.** With ours at 0.5.0 on the image, the G3 booted normally and CST-03 passed. | `VERIFIED` (run `20261220_112346`) |
| What must an expert do for DFM? | DFM calls the fragment's PEF `main` with no arguments and ignores its return. The expert must send DFM's boot-complete signal (`DevNNotifyThatThisChanged('dfm-', 4)`) and report its status (`DFMReportInitStatus('mrbd', 0)`) before DFM's waits run out (5 s, then 4 s). Reporting alone is not enough: the run that reported without the signal failed in DFM all the same. | `VERIFIED` (code; run `20261220_113034`) |
| The interrupt-tree calls the headers do not declare | Recovered: `CreateInterruptSourceTree(InterruptSetID *root)` and `ActivateInterruptSourceTree(root, long vector)`, with vector 0 in both Apple experts. `CreateInterruptSet` and `InstallInterruptFunctions` match the header. | `VERIFIED` (disassembly) |
| Which shim renames must stay in Open Firmware? | **Only `/pci` → `bandit`**: the loader needs it to put the bridge plug-in in the boot image. `gc`, `awacs` and the `53c94` and `mace` stubs can move into the expert, which can make them in the Name Registry before it announces the nodes. | Loader need `VERIFIED`; registry route `STRONGLY SUPPORTED` |
| G3 tower's root name | `AAPL,Gossamer`, as the desktop: the G3 ROM holds that single G3 root name, and the emulator builds both towers and desktops from the same machine class (differences: CPU ID and video card). | `STRONGLY SUPPORTED` |
| 7600, 8600 and 9600 root names | Not readable: they need ROM `960E4BE9` (or `960FC647`), which is not on this machine. | `UNKNOWN` |

## 2. The boots

All three boots were on the Beige G3 (`pmg3dt`), MPC750, 128 MB, with `run_cst.py --machine pmg3dt --image <scratch copy> --no-firmware --only 3 --timeout 300`. Each ran on its own scratch copy, one emulator at a time, inside the memory limit. Each copy is the Gossamer golden plus one new file, `Phase0Expert_<variant>`, in `Hardware Support`. That file has type `expt` and creator `maxx`, as Apple's experts do, and Apple's `PSMotherboard` is left unchanged.

| Run | Test expert | Source image (SHA-256) | What the nub logged | Outcome |
| --- | --- | --- | --- | --- |
| `20261220_112346` | `lo_log`, version 0.5.0 | `a261caab…` | No `PHASE0` line | Normal boot; CST-03 PASS |
| `20261220_112442` | `hi_log`, version 2.0.0, logs and returns | `a783c33e…` | `PHASE0 expert START hi_log v2.0.0`, then `DFMInit.c` line 619 `logStatus == noErr`, `KernelMain: StartDFM failed`, an RTC family assert, then a data access exception (vector `0x300`) | The boot stops on the kernel console |
| `20261220_113034` | `hi_report`, 2.0.0, logs, reports status OK, logs again | `4675b568…` | `PHASE0 expert START hi_report v2.0.0`, `PHASE0 expert after report hi_report v2.0.0`, then the same DFM failure as `hi_log` | Same |

The test expert is a 76-line freestanding C99 fragment built with the project's own toolchain (`elf2pef`, `mkcfmapp`). Its family descriptor copies Apple's field for field except the name, the version, the reserved code and the one board name. It and its scratch images are kept locally in the git-ignored `build/phase0_expert/` and are not part of the project. The failures in the two higher-version boots are what a do-nothing expert should produce; they are not failures of the system.

## 3. What the disassembly showed

Fragment SHA-256 prefixes are given where a fragment is first named. Offsets are code-section offsets.

**How DFM starts an expert** (DFM `1bc0006e…`):
- `loadAndStartFamily` (`+0x3BD0`) prepares the fragment and calls its PEF `main` (`+0x3EA8`). It looks up no `START_…` name: Apple's `START_PowerSurgeMotherboard` is simply its `main` under an exported name.
- `main` runs inside DFM's critical section. It must not call anything that starts another family.
- DFM creates the expert's status row (status 1, "not ready") before calling `main`.
- `StartDFM` (`+0xBD4`) then waits up to 5 s for the boot-complete signal, then up to 4 s for every boot family's status. On a timeout it logs "IO System startup failure" and carries on. Neither `hi` boot sent the boot-complete signal (`hi_report` had stored status 0), and both failed `StartDFM`'s check that follows the 5 s wait (`DFMInit.c` line 619; the link from that line to the check is `STRONGLY SUPPORTED`).
- Apple's experts do their work later, on their own task; doing it all inside `main` is also allowed.

**Interrupts** (`Interrupts` `1904ff20…`):
- The library exports 15 calls. Both Apple experts import only four:
  - `CreateInterruptSourceTree`
  - `ActivateInterruptSourceTree`
  - `CreateInterruptSet`
  - `InstallInterruptFunctions`
- `ActivateInterruptSourceTree` fails unless member 1 of the root already has a child set.
- In `InstallInterruptFunctions`, a null argument leaves the existing function in place.
- `initializeInterruptTree` takes no board type: it walks the whole tree, keeps the nodes that have `AAPL,interrupts`, and gives `driver-ist` to eight named chip nodes. Any other such node is treated as a PCI slot, with no range check.
- The study's open question about the two child-name lists (R11) is settled: neither is board-specific. One serves the interrupt tree; the other serves the address pass over `gc`'s children.

**Matching** (loader `c89db03c…` on the Gossamer image; it differs from the 7500's loader by one byte, in an unrelated keyboard-map routine):
- The loader compares the **first** root `compatible` string with each expert's name list.
- When it picks an expert, it also takes that expert's descriptor **reserved code as the driver-name suffix**. Apple's PowerSurge expert has `grc-`. The drivers for the board's chips are named with it (`meshgrc-`, `awacsgrc-`, `53c94grc-`, `macegrc-`, `adbgrc-`, `swim3grc-`; all six strings are in the golden: `VERIFIED`). A node matches a driver by its name, or its name plus the suffix.
- **So a project expert that wants Apple's Grand Central and Heathrow drivers must carry `grc-`.** The test expert carried `tst-`; had the boot gone further, the SCSI driver would not have matched (`STRONGLY SUPPORTED`).
- For the boot path, the loader matches Open Firmware node names and `compatible` strings to drivers and puts the matches in the boot image. On the G3, the bridge plug-in matches only `bandit`, so that rename must stay in Open Firmware. The SCSI node's native name, `mesh`, already matches.
- DFM matches later, from the Name Registry, and reads `name`, `compatible` and `matching` when each node is announced. That is why the other renames can move into the expert.

## 4. Changes to the feasibility study

The study is corrected where these findings change it:

| Study | Change |
| --- | --- |
| §4.4 step 7 | DFM's 5 s wait is for the **boot-complete signal**; the 4 s wait after it is for every boot family's status (not "I/O settling"). |
| §5.2, data model | Add the **driver-name suffix** (the descriptor's reserved code), `grc-` for Grand Central and Heathrow boards. |
| §5.5, how much of the shim can move | Settled: everything except `/pci` → `bandit` can move into the expert. |
| §8, open questions | Q1, Q2, Q3, Q5 and Q8 answered; Q4 answered except whether `PSMotherboard` tolerates missing stubs (moot once ours replaces it); Q6 tower answered, 7600/8600/9600 still need a ROM; Q7 and Q9 unchanged. |
| U7, second board | The emulated tower differs from the desktop by its CPU ID and its video card (ATI Rage Pro, not the desktop's Rage GT). The expert's part is nearly nil; whether D11E4's ATI plug-in drives a Rage Pro is a separate, untested question. |

## 5. Found on the way

**A possible latent defect in Apple's `PSMotherboard`** (`HYPOTHESIS`, not run):
- In `initializeInterruptTree`, Apple first installs the Ethernet chip's (MACE) leaf on member 1 of the Grand Central interrupt set.
- A later call that builds the VIA1 set overwrites member 1's functions.
- The dispatcher returns member 3 for MACE's bit, and member 3 is never installed. So MACE interrupts may reach only the default handler, which logs a DebugStr and declines.

Nothing uses MACE today. **It matters for Gamma Dev's first leg, networking on the 7500 model, which uses MACE**, and should be checked there first. It has no number: numbering is the owner's.

## 6. What this step did not do

- It built nothing that stays: the test expert was scratch.
- It did not boot a real expert, so nothing yet shows that a project expert can build the interrupt tree and reach the Finder. That is phase 1.
- It did not read the 7600, 8600 or 9600 ROM, which is not on this machine.
- It did not test whether `PSMotherboard` runs with the `53c94` and `mace` stubs removed.

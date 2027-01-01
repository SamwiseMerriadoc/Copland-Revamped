# Why Copland's Blue Box Is Tested Against a Side-by-Side 68K Machine

* **Document ID:** `B3-68K-REF-RATIONALE-01`
* **Date:** 2026-12-01
* **Stage:** Beta B3 "Piedmont" (68K compatibility and System 7.5.5 applications)
* **Status:** Record of work done 2026-11-30 → 2026-12-01, and of the reasoning behind each choice. Claims carry the project's labels: `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`.
* **Companion documents:**
  * [B3 Native 7.5.5 Comparison Plan](../testing/B3_Native_7.5.5_Comparison_Plan.md) (draft);
  * [F-24 Re-Scope](findings/F24_Rescope_Native_7.5.5_Exception_Semantics.md) (proposal);
  * [`tools/s755-reference/README.md`](../../tools/s755-reference/README.md);
  * [`tools/qemu-m68k/README.md`](../../tools/qemu-m68k/README.md).

In this project, **"Blue Box"** means Copland D11E4's environment for classic Mac OS software: its 68K emulator, low memory and 68K Toolbox, running inside a Copland process. The CST suite uses the same term (CST-14/15).

---

## 1. The question this work answers

On 2026-11-30 the project owner defined when B3's 68K compatibility is finished:

> "programs written for System 7.5.5 would run as though they were doing so on a native machine; that is to say, they should run completely agnostic to the true operating system in Copland."

The owner also ruled that **F-24 must pass entirely for B3 to close**. F-24 is CST-15's 68K access fault, which kills the application through the 68K emulator's double-fault trap. If meeting the agnostic criterion requires a different fix direction, that direction must be scoped first.

"Agnostic" is a comparison, so it can only be tested against a measured native baseline. Before this work the project had no native System 7.5.5 machine. The behaviour CST-15 expected was a design choice made inside the Copland project, not an observation of what a 7.5.5 program actually sees.

Everything below follows from one principle:

> **The reference for "native" must be measured, not assumed, and it must be measured on machines whose architecture differences from Copland are understood.**

## 2. Why two native machines, and why one of them is a real 68K

### 2.1 The first reference was PowerPC, and that was not enough

The first native machine built was a **Power Macintosh 7500** under DingusPPC: the same emulator and machine model Copland runs on, with System 7.5.5 from the owner's install CD. Drive Setup could not find any drives until the emulator's 53C94 SCSI DMA was fixed; that fix is in `dingusppc_copland.patch`, and the Copland regression was re-run afterwards with identical results.

The owner then asked for absolute certainty that the 7.5.5 tester ran a 68K processor, not a PowerPC. It did not (`VERIFIED`):
- DingusPPC emulates PowerPC machines only;
- the 7500 runs a 601;
- 68K programs run through Apple's 68K emulator, which presents a 68020 (BusErrProbe later read `CPUFlag = 2`).

That matters for three reasons:

1. **Fat applications never touch 68K code on a PowerPC Mac.** The installers proved it: ClarisWorks 4.0 and HyperCard 2.3 were installed as fat applications on the PowerPC disk (PowerPC code in the data fork) and as 68K-only applications on the 68K disk (`VERIFIED`, fork sizes). On the PowerPC reference these programs say nothing about 68K behaviour.
2. **Apple's 68K emulator is itself an implementation, not the ground truth.** Copland's Blue Box runs 68K code in an emulator from the same lineage. Comparing Copland only with another emulator would hide any behaviour both emulators get wrong, or both approximate the same way.
3. **The 68K processor's own semantics are the original contract.** Exception stack frames, supervisor state, address errors, cache and timing behaviour: these are what 68K programs were written against.

### 2.2 Why "both", and how disagreements are judged

The owner chose to keep both machines. They do different jobs:

| Reference | What it represents | Why it is needed |
| --- | --- | --- |
| PowerPC (Power Mac 7500) | Apple's own way of running 7.5.5 programs on PowerPC: the same CPU family and emulator lineage as Copland | Shows what Apple considered compatible on PowerPC; covers fat applications |
| 68K (Quadra 800, 68040) | The original platform 7.5.5 programs were written for | Ground truth for 68K semantics; exposes anything both emulators fake |

Running the same program on both references splits the differences into three kinds:
- **Both references agree:** that is the native behaviour, and Copland must match it.
- **The references disagree:** the difference is classified as architecture, environment or emulator fidelity. Copland is judged against the reference whose code path matches the one the program uses on Copland.
- **Copland differs from both:** that is a defect.

The rule is written down in the comparison plan, §1.

## 3. Building the 68K reference: choices and reasons

### 3.1 Emulator: QEMU `q800`, not Basilisk II

The owner authorised "a dedicated 68K emulator like QEMU or Basilisk II". **QEMU's `q800` machine was chosen.** It emulates a whole Macintosh Quadra 800: MC68040 with its MMU and FPU, VIA timers, ESP SCSI, NuBus, ADB, and the on-board video. It boots the **unmodified Quadra 800 ROM**.

Basilisk II runs the Mac OS on a patched ROM with its own drivers. That is good for running software, but it is less faithful as a reference, because the code under test would not be Apple's.

Other parts of the choice:
- **The Quadra 800** is QEMU's only Mac machine. It is also among the most capable 68K Macs System 7.5.5 supports.
- **The owner's ROM collection** had the matching ROM: `1993-02 - F1ACAD13 - Quadra, Centris 610,650,800.ROM`, SHA-256 `05ad753f…`.

### 3.2 Packaging: rootless podman

The host has no root access and lacks QEMU's build libraries (glib, pixman). Fedora 40's QEMU 8.2.9 package was therefore run inside a **rootless podman container**. 8.2 is the release line that boots Mac OS on `q800`.

This keeps the host untouched and makes the environment reproducible from a short Containerfile. The window is shown on the same Xvfb display the other tools use.

### 3.3 Control: the QEMU monitor instead of the host pointer

The PowerPC reference is driven through the host mouse, which is imprecise and needs a calibration loop. QEMU exposes a monitor socket, so the 68K reference is driven through it instead:
- `mouse_move` and `mouse_button` for the pointer;
- `sendkey` for the keyboard;
- `screendump` for screenshots.

The pointer tool (`mp68.py`) finds the arrow cursor by template and moves it in small relative steps. Two problems surfaced during the work, and both were fixed:
- **Artwork can look like a cursor.** The CLARIS logo and MacDraw's arrow-tool icon both matched the template. The fix requires the cursor's white outline. When several matches remain, the tool nudges the mouse and keeps the match that moved.
- **The same false matches affected the PowerPC tool** (`macpoint.py`), which received the same two fixes.

### 3.4 The disk: borrowing Apple's own driver partition

Three approaches failed before one worked:

| Attempt | Result |
| --- | --- |
| Drive Setup 1.0.x, from the 7.5.5 CD | "cannot be launched on this computer" (`VERIFIED`) |
| Apple HD SC Setup 7.3.2, from a helper disk | wrote a 19 MB partition on the 1.5 GB disk, then crashed (error type 3, `VERIFIED`) |

What worked: the PowerPC reference's disk had been prepared by Drive Setup and has **exactly the same geometry** (3,145,728 blocks). Its Driver Descriptor Map lists a **type-1 (68K) driver** at block 64 (`VERIFIED`). Those first 704 blocks were copied (Apple-written driver, patch and map partitions), and the empty HFS partition was then **initialised by the Mac's own Finder**.

Result:
- the 68K Mac loaded the driver;
- the volume is Mac-authored;
- the two references share an identical driver layout, which removes one variable from the comparison.

### 3.5 The operating system: why a download was needed

The owner's System 7.5.5 CD turned out to be a **Power-Mac-only disc** (`VERIFIED`):
- its boot System's `gbly` resource lists only PowerPC machine IDs;
- it ships a 4400-era System Enabler 702;
- on the Quadra it shows "This startup disk will not work on this Macintosh model";
- its Installer says "The System Software 7.5.3 Installer script does not recognize this Macintosh".

Other sources in the workspace:
- **The owner's universal "System 7.5.5 Update"** (`ZIPs/`) only updates an existing System 7.5.3. Its script says so (`VERIFIED`).
- **A community System 7.5.0 disk image** contains games, utilities and a modified System. It is unsuitable as a reference. It was kept only as a **boot helper**, wrapped with a driver partition so the Quadra could start from it.

Asked how to obtain 7.5.3, the owner chose to download **Apple's free universal System 7.5.3** (1996, 19 segments). What happened next:
1. The files came from a mirror of Apple's original FTP release, with SHA-256 hashes and provenance recorded in `build/s753_download/SOURCE.txt`.
2. An archive.org item that turned out to be a pre-installed disk, not an installer, was rejected.
3. The segments are NDIF and cannot be joined on the host (`DISPROVEN`). They were mounted the way Apple intended, by opening the self-mounting image on the Mac.
4. 7.5.3 was installed by Easy Install, which chose 68K components such as *Open Transport 68K Library* and *Quadra Monitors Extension*.
5. The owner's 7.5.5 Update followed.

### 3.6 The 7.5.5 Update: a silent failure

The update's four floppies were first presented as four partitions of one SCSI disk. That method had worked for an old installer on the PowerPC reference. Here the Installer **quit silently two seconds in**, leaving a half-updated System and an " Installer Temp" folder (`VERIFIED` from the disk catalog). A second attempt refused to run, because the first had already removed the "System 7.5 Update" file.

The disk was **restored from the clean 7.5.3 snapshot**, rather than repaired: a half-updated System is not a reference. The update was then fed in **Apple's CD/network layout**: one volume with the script at the root and folders named exactly like the floppies. It completed and reported "Installation was successful". About This Macintosh read System Software 7.5.5.

The likely cause is the Installer's disk-swap handling with partitions that cannot be ejected (`HYPOTHESIS`).

### 3.7 Settings the machine should have had from the factory

QEMU starts with **zeroed PRAM**, where a real Mac starts from factory defaults. As a result the Memory control panel showed 32-Bit Addressing **off**: the Mac could use only 8 MB, and "System Software" appeared to occupy 124,895K.

With the owner's approval (settings changes are shown before they are made):
- the PRAM was persisted to a file (`-drive if=mtd`);
- the Memory control panel's **Use Defaults** was pressed. Apple's defaults were used rather than hand-picked values: 32-bit addressing on, 4096K disk cache.

After a cold start the system uses 6,675K, leaving 124 MB for programs (`VERIFIED`). The untouched as-installed image was kept beside the new baseline.

### 3.8 The same programs, installed the same way

Every program was installed **by its own installer, inside the Mac**, as on the PowerPC reference:
- After Dark 3.0;
- HyperCard 2.3, with Color Tools, AppleScript 1.1.1 and Text-to-Speech 1.3;
- MacDraw Pro 1.5;
- ClarisWorks 4.0.

Ready-to-run items were copied **byte-for-byte**, with both forks, either from the owner's files or from a copy of the PowerPC disk.

When HyperCard installed, its Easy Install text read "HyperCard 2.3 for your Macintosh with 680x0". That is the per-architecture choice the 68K reference exists to capture.

Disk First Aid then found two "missing file record for file thread" entries. A small host checker (`hfs_thread_check.py`, since replaced by `hfscheck`) showed:
- they first appear in the pristine 7.5.5 image, so the **7.5.5 Update Installer** created them;
- they point to the deleted " Installer Temp";
- nothing done by the project added them.

They were repaired on the working disk only. The earlier images were kept as Apple's installer left them. Gold images are never written in place (Rule 15).

The owner dropped **Addmotion II** from the test installs on 2026-12-01. On the PowerPC reference, its installer had presented itself as After Dark 3.0.

### 3.9 Speed: from a fake 129 MHz to a calibrated machine

TattleTech reported the emulated Quadra as **129.02 MHz**. The owner asked whether it could be set to the real 33 MHz.

**The 129 MHz was never a measurement (`VERIFIED`).** QEMU's `q800` code overwrites the ROM's timing calibration (TimeDBRA, TimeSCCDB) with a real Quadra 800's values multiplied by 3. Upstream does this because a free-running emulator executes the calibration loops too fast for them to mean anything. TattleTech simply divides TimeDBRA by 250.

**What changed:**
1. **Fixed speed.** QEMU's instruction-counting mode (`-icount`) makes every guest instruction take a fixed slice of guest time. `align=on` locks guest time to real time; the first try ran the Mac's clock about 4× fast and was corrected.
2. **The override removed.** The project builds QEMU 8.2.9 from GPG-verified source with a 10-line patch. When `-icount` is active, the override is skipped, so the **ROM measures its own constants**. They are genuine because the instruction rate is now fixed.

**Why `shift=6`** (15.6 M instructions per second):
- The only hard real-hardware figure is QEMU's: a real Q800's TimeDBRA of 10,752.
- On that loop, shift=6 runs 1.45× a real machine, shift=5 runs 2.9×, and shift=7 runs 0.73×.
- A real 33 MHz 68040 runs ordinary code at an estimated 15–25 M instructions per second, and shift=6 sits at the low end of that range.
- The setting comes only in powers of two.

**Measured result:** TimeDBRA 15,558, TattleTech 62.2 MHz. By the same formula a real Q800 would read about 43 MHz.

**Known limits.** Instruction counting is not cycle-exact. Accesses to I/O chips cost one instruction each, while a real Mac adds wait states, so serial-chip loops run about 4× fast. QEMU does not model the 68040 caches; TattleTech reads the data cache as 0 bytes. Timing is therefore never pass/fail in the comparison.

## 4. What the machines showed

### 4.1 First launch of every program (Step 1)

**Method.** Each program was launched for the first time on fresh copies of both machines' programs images, given one basic action, and quit. First-run dialogs were answered identically on both machines with neutral values: name "B3 Reference", registration "Never".

**All ten programs pass on the 68K reference.** The PowerPC reference differs in three places:

| Program | PowerPC behaviour | Classification |
| --- | --- | --- |
| Lemmings | refuses: "only runs in 256 color mode, or Black and White" | **environment**. The PPC reference runs at Millions of colours (`VERIFIED`), the 68K reference at 256 |
| Glider PRO | asks for its original key disk; the same bytes on the 68K disk do not | **architecture**: a fat application runs different code (`HYPOTHESIS`) |
| After Dark 3.0 | the Demo button does not start | `UNKNOWN`: colour depth or DingusPPC pointer jitter |

None of these is a Copland result. They show why one reference alone would mislead. On the PowerPC reference alone, Lemmings would look broken and Glider PRO copy-protected. Against the PowerPC reference alone, Copland could "pass" on behaviour that a real 68K Mac does not show.

### 4.2 BusErrProbe: the same 68K program on all three machines (Step 2)

**Why a new probe.** CST-15 tests Copland's **memory protection**: read-only, excluded and supervisor-only areas. System 7.5.5 has none of these, so CST-15 cannot run natively. The question a 7.5.5 program can actually ask is narrower: *what happens when I take a bus error?*

Programs did take bus errors deliberately. Utilities and drivers probed for hardware this way, installing their own handler at vector `0x8`. Programs also hit them by accident, and the system was expected to survive.

**Design.**
* **Hand-written 68K assembly** (1,674 bytes). The test must control the exception vector, read the raw stack frame and resume safely; a compiler runtime would get in the way.
* **Portable handler.** The handler records the frame, then replaces it with a minimal format-0 frame ending where the original ended, and returns. This resumes correctly whatever frame format the CPU or emulator produces.
* **Faulting addresses** are empty NuBus slot space and super-slot space. These are the classic "probe for a card" addresses.
* **Packaging** uses a new C99 tool, `tools/mac68k/mk68kapp.c` (CODE 0 jump table, CODE 1, SIZE, MacBinary II). ADR-0009 requires new host tools to be C99.
* **The same binary runs on all three machines.** On Copland it is installed into Startup Items of a scratch copy of the B3 golden image (`run_busprobe_copland.py`), using the existing stress harness.

**Results (`VERIFIED`; full table in the comparison plan §4):**

| | 68K reference | PowerPC reference | Copland B3 |
| --- | --- | --- | --- |
| Vectors `0x8` / `0xC` | valid (`000304D6` / `000304D8`) | valid (`0006FA76` / `0006FA78`) | **`000A0000` / `000A0000`, unmapped** |
| Fault delivered to the program's handler, which resumes | yes (68040 format 7) | yes (format $B) | **yes (format $B)** |
| Unhandled fault | "…unexpectedly quit… error of type 1"; the system continues | same | double-fault recursion; the program dies **without an alert**; the system continues |
| `SysVersion` | 7.5.5 | 7.5.5 | **8.0** |

The native handler was disassembled live through the QEMU monitor:
1. The vectors point into a table of `bsr.s` stubs that all call one dispatcher.
2. The dispatcher computes the error number from the stub's return address and stores it in low-memory `DSErrCode`.
3. It then takes one of three paths: the Process Manager path, which quits only the faulting application with the alert; the debugger chain; or `_SysError`, the bomb box.

## 5. What this changed: the F-24 re-scope (Step 3)

Before this work, F-24's fix direction was **"full routing (kernel + Emulator)"**: send a 68K access fault to the Copland task's *native* exception handler, or terminate the task cleanly. The F-24 dissection had already found that this would be **new kernel behaviour**, because D11E4's `RunExceptionHandler` does not chain to the task handler.

The three-machine measurement shows that it is also the wrong target:

* **Copland's Blue Box already does the hard part correctly.** It turns a PowerPC data-storage exception into a well-formed 68K bus-error frame, delivers it through vector `0x8`, and lets the program resume. Its frame format is the one Apple's own 68K emulator produces.
* **What is missing is only the *system's* default handler.** Vectors 2–3 point to unmapped `0x000A0000`, and vectors 4–9 hold `0xFFFFFFFF`. Native 7.5.5 points them all at its dispatcher.
* **A 7.5.5 program cannot expect a Copland native handler.** Routing its fault there would create behaviour no native machine has, which the agnostic criterion forbids.

**The re-scope (approved by the owner on 2026-12-01):**
1. Restore native-equivalent 68K system exception handlers. Three implementation options are ranked: (a) enable what D11E4 meant to put at `0x000A0000`; (b) reach D11E4's own 68K error path; (c) a project-written stub table.
2. Withdraw kernel routing.
3. Revise CST-15 so that its 68K code installs its own 68K handler, as native programs do, with a separate probe for the unhandled case.
4. Report System 7.5.5 rather than 8.0 to 68K programs (owner: yes).

### 5.1 Outcome: F-24 cleared against the native measurement (2026-12-01)

The side-by-side references were the yardstick for the fix, and the fix was checked against them, not against a Copland-specific expectation:

* **(a) was `DISPROVEN`.** `0x000A0000` is Fixed 10.0, written through a NULL pointer by D11E4 QuickDraw (fixed as `F-24q`).
* **(b) was ruled out.** D11E4's 68K `_SysError` is unimplemented.
* **(c) was built, in native code.** The project library `68kExceptionVectors` gives vectors 2–9 the native dispatcher's two effects: it records `DSErrCode` and ends just the faulting application with the 7.5.5 error number.
* **One more Copland defect surfaced.** The Finder already had the native alert but suppressed it, because ProcessServer's "application died" event carried no interaction level (fixed as `F-24f`).
* **Result: BusErrProbe now behaves the same on all three machines.**
  * T2/T3 are delivered and resumed.
  * T4 shows "The application "BusErrProbe" has unexpectedly quit, because an error of type 1 occurred." and the system continues, on Copland `pm7500` and `pmg3dt` as on both 7.5.5 references.
* **The revised CST-15 tests exactly that contract.**
  * 68K code handles its own bus errors.
  * An unhandled fault ends a separate application with the native alert, and the Finder and CST Runner keep running.
* **Still different from native:** Copland reports `SysVersion = 0x0800`. R3 was dropped by the owner on 2026-12-01 unless a program's behaviour depends on it; the comparison runs check this. Comparison scenario A-10 waits for the comparison runner.

Details: [F-24 Deep Dive](../failures/F-24_blue-box-68k-bus-error.md).

## 6. Housekeeping (Step 4) and why

* **Scripts moved out of `build/` into `tools/s755-reference/`** and made location-independent, with no absolute paths from the development computer. `build/` is git-ignored, so the reference machines could not otherwise be rebuilt by anyone else. The work directories keep links to the scripts, so existing commands still work.
* **The QEMU build is in `tools/qemu-m68k/`:** Containerfile, patch, and README with the verification table. Source tarballs, ROMs, disk images and Apple software stay local, under the standing rule never to commit them.
* **New Python files are registered** in the Python Code Register (#52–#62), with dispositions under ADR-0009. The new packager was written in C99 from the start.
* **All 423 reference-machine screenshots are archived** in `screenshots/`, under the owner's directive that the repository holds every capture.
* **The progress documents are synchronized** (CHANGELOG, development log, current status, blockers, F-24 ledger section, chronological history Stage 32). This follows AGENTS.md. The F-19-calibre [F-24 Deep Dive](../failures/F-24_blue-box-68k-bus-error.md) followed when F-24 was cleared (2026-12-01), as the rule requires.

## 7. Limits and open questions

* **Emulator fidelity of the PowerPC reference.** DingusPPC returns `0xFFFFFFFF` for reads of unmapped physical addresses instead of raising a machine check. On that machine, BusErrProbe's NuBus addresses do not fault. Its super-slot address does, because that fault comes from the PowerPC page tables. Whether a real 7500 faults at those addresses is `UNKNOWN`.
* **The 68K reference is QEMU, not a Quadra.** The CPU, MMU and exceptions are architecturally emulated. Caches and cycle timing are not.
* **Colour depth differs between the references** (Millions of colours against 256). Aligning them changes a PowerPC setting and needs the owner's approval (comparison plan §6.4).
* **Automation artifacts are kept out of the results.** One MacDraw tool-lock difference and one ResEdit keyboard mishap on the PowerPC side were recognised as automation problems and not counted.
* **Owner decisions (2026-12-01):** comparison scenarios and pass rules, F-24 re-scope, CST-15 revision, reporting 7.5.5 to 68K programs, and 256-colour alignment on all three machines: all approved.

## 8. Reproducing the machines

* **PowerPC reference:** `tools/s755-reference/ppc/boot.sh --hdd_img s755_reference.img`. It needs the project DingusPPC build and the Power Mac 7500 ROM.
* **68K reference:** build the QEMU image (`tools/qemu-m68k/README.md`), then run `tools/s755-reference/m68k/boot.sh`. It needs the Quadra 800 ROM and the local disk images.
* **Probe:**
  * `tests/b3_native_reference/busprobe/build.sh` builds BusErrProbe;
  * `hcopy -m` copies it onto a reference disk;
  * `tests/b3_native_reference/run_busprobe_copland.py --machine pm7500` runs the Copland leg.

The local images, from first to last: clean 7.5.3 → pristine 7.5.5 → 32-bit baseline (+ PRAM) → programs (+ PRAM) → first-launch, for each machine. Their hashes are recorded in the development log and the work-directory notes.

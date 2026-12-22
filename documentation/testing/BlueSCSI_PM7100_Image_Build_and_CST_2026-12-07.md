# BlueSCSI Boot Image for the Power Macintosh 7100/80: Build and Full CST Report

| Field | Value |
| --- | --- |
| Document ID | `CST-RUN-PM7100-BLUESCSI-2026-12-07` |
| Date | 2026-12-07 |
| Target hardware | A real Power Macintosh 7100/80 with **72 MB** of RAM, booting from a BlueSCSI SCSI-to-SD adapter |
| Test platform | DingusPPC (project-patched build), machine `pm7100`, ROM `9B7A3AAD` ("Power Mac 7100 (newer)", 1995-01), 80 MHz, 72 MB |
| Operating system | Copland D11E4 (June 1996), Beta B3 "Piedmont" build |
| Image | `build/bluescsi/HD00_512.hda`: 268,500,992 bytes, SHA-256 `11fcb693fa762c0e47669fb17736c29488214d32f7b47ca1aa0fa2b6a39ec49a` |
| CST run | `build/b2s_stress_env/runs/20261207_162715_cst_pm7100_all` |
| Result | **VERDICT PASS**: CST-03 to CST-15 all passed (13 of 13). CST-01 and CST-02 do not apply to this machine. 0 unexpected exceptions. |
| Status | Emulator result `VERIFIED`. Real-hardware result `UNKNOWN` until the owner tests the image on her machine. |

Evidence classes used below: `VERIFIED` (read directly from a log, a file or the code), `STRONGLY
SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`.

---

## 1. Summary

**What was asked.** The owner asked for a standard `.hda` disk image that a BlueSCSI can boot
on a Power Macintosh 7100/80 with 72 MB of RAM installed. She then asked for a full Copland
Stress Suite (CST) run on that exact image before anything else, and for this report.

**What was made.** `HD00_512.hda` is a 256 MiB raw disk image with an Apple Partition Map. It
holds the current Copland B3 "Piedmont" system, adapted for the 7100 by the project's 7100 image
builder. The builder made seven documented changes, which section 4 explains one by one.

**What was tested.** The image was booted in the emulator configured as closely as it allows to
the target machine: 7100/80 ROM, 80 MHz PowerPC 601, and 72 MB of RAM (8 MB on the board plus
two 32 MB banks). The full CST then ran inside Copland.

**Result.** All 13 in-guest tests passed. The harness found no missing tests, no failed tests
and no unexpected exceptions, and it read the guest's own results file back from the disk. The
final screen is the normal Finder desktop.

**What this does not prove yet.** The emulator is not the real machine. The SCSI bus timing,
the real BlueSCSI firmware, the physical SIMM layout, the monitor and the real 601's caches were
not part of this test. Whether the image boots on the owner's 7100 is `UNKNOWN` until she tries
it. Section 11 lists every known difference.

---

## 2. Terms used in this report

| Term | Meaning here |
| --- | --- |
| **BlueSCSI** | A small adapter that plugs into a Mac's SCSI bus and serves disk images from an SD card. To the Mac, each image looks like a SCSI hard disk. |
| **`.hda` image** | A raw, byte-for-byte copy of a whole hard disk, from block 0 to the last block. BlueSCSI reads the SCSI ID, LUN and block size from the file name: `HD00_512.hda` means hard disk, SCSI ID **0**, LUN **0**, **512**-byte blocks. |
| **Apple Partition Map (APM)** | The partition table that classic Macs use. It starts at block 1 and lists every partition: the map itself, drivers, the boot partition and the HFS volume. |
| **PDM** | "Piltdown Man", Apple's code name for the first-generation NuBus Power Macs (6100, 7100, 8100). Their ROM has **no Open Firmware**. |
| **Open Firmware (OF)** | The boot firmware of the later PCI Power Macs (7500, Beige G3). Copland's normal boot path expects it. |
| **Mac OS Loader** | A file in Copland's System Folder. On PDM machines it carries its own small Open Firmware, and that embedded firmware boots Copland. |
| **CST** | Copland Stress Suite. The project's 15-test stability gate (`documentation/testing/CST_Suite_Specification.md`). CST-01/02 run in Open Firmware. CST-03 to CST-15 run inside Copland as a PowerPC application, "CST Runner". |
| **LL nub (TLLNub)** | Copland's built-in low-level debugger stub. It reports events (debug messages, task exceptions) over the serial port. In the emulator the test harness answers it. |
| **Task halt / propagate** | When a task faults, the nub first asks the debugger what to do. The harness answers "propagate", which passes the fault on to the task's own exception handler, as Apple's debugger does. |
| **Blue Box** | Copland's compatibility environment that runs classic (68K and PowerPC) Mac applications. |

---

## 3. Step 1: the input image

The builder needs a finished Copland image for the Power Mac 7500 as its starting point. The
7100 version is derived from it.

| Item | Value | Class |
| --- | --- | --- |
| Input | A pm7500 image produced by the current golden patcher (`tools/image-analysis/b2s_golden_patcher.py`) with its default options | `VERIFIED` |
| Input SHA-256 | `c63d5850bb7a91752bb2ddeee82368356678a9b48e2aa24fc1e27427fad04403` | `VERIFIED` (re-hashed for this report) |
| Relation to the promoted golden | It is not byte-identical to the promoted `assets/disk-images/copland_b3_piedmont_256mb_pm7500.img` (`cd70858f…`) because the patcher's working tree is newer than the last promotion. It carries every fix in the promoted golden. | `VERIFIED` |

Why start from the 7500 image: there is only one Copland B3 system. Each machine variant is the
same system plus the small set of changes that machine needs. This keeps the 7100 image in step
with the other builds. The project rule is to rebuild the 7100 image after every pm7500
promotion (`copland-os/AGENTS.md` rule 7).

---

## 4. Step 2: building the 7100 variant

Command:

```bash
bash build/pm7100_tools/build_pm7100.sh <pm7500 image> build/bluescsi/HD00_512.hda
```

The builder copies the input to the output path, then changes the copy only. The input image is
never written. Build output was saved in `build/bluescsi/build.log`. Each step below gives the
problem it solves, what it changes, and the builder's own log line as evidence.

### Step 2.1: add Apple SCSI driver partitions

* **Problem.** A PDM ROM can boot only from a disk that carries an Apple SCSI driver in its
  partition map. The Copland image was made for Open Firmware machines and has no driver
  partition.
* **Change.** Two `Apple_Driver43` partitions are copied from the project's System 7.5.5
  reference disk (`build/s755_reference/s755_reference_pristine_7.5.5.img`) and appended at the
  end of the image. The Driver Descriptor Map in block 0 is updated to point at them.
* **Evidence** (`VERIFIED`, build log):
  `drivers [(524288, 18, '0x1'), (524342, 32, '0xffff')] blocks 524416`.
  This means two drivers, at blocks 524,288 (18 blocks long) and 524,342 (32 blocks long), on a
  disk of 524,416 blocks.

### Step 2.2: add two classic resources to the System file

* **Problem.** Before it hands over to the disk, the PDM ROM's start-up code opens the System
  file and looks for the resources `'itlc' 0` (international configuration) and `'KCHR' 0`
  (keyboard layout). Copland's System file does not have them. Without them the ROM stopped with
  a Sad Mac during early development of this machine (2026-12-06).
* **Change.** Both resources are copied from the System 7.5.5 System file into Copland's System
  file.
* **Evidence** (`VERIFIED`, build log):
  `add b'itlc' 0 48 attr 0x60`, `add b'KCHR' 0 1422 attr 0x60`, new resource fork 171,419 bytes.

### Step 2.3: give the Mac OS Loader its PDM boot settings

* **Problem.** On a PDM machine the Mac OS Loader starts its embedded Open Firmware with
  settings taken from its own `'nvrm' 0` resource. As shipped, that resource has an empty start-up
  script and the command `boot`, which cannot load Copland on this machine. The firmware stops at
  its `0 >` prompt and the screen shows a Happy Mac that never moves on. The loader already
  contains the right PDM settings (resources `'ofpt' -15` and `-14`), but nothing installs them.
* **Change.** `'nvrm' 0` is rewritten with the loader's own PDM start-up script (550 bytes), the
  boot command `BootMacOS`, and `load-base 0x300000`. The default `0x200000` would collide with
  the boot stub.
* **Evidence** (`VERIFIED`, build log): `nvramrc: 0 -> 550 bytes`, `boot-command: 4 -> 9 bytes`,
  `load-base 0x300000 here 0x5c top 0x5b8 free 1372`. The file listing after the change shows
  `Mac OS Loader` (type `boot`, creator `maxx`, resource fork 295,059 bytes, data fork 346,992
  bytes) and `System` (type `xsys`, creator `MACS`, resource fork 171,419 bytes).

### Step 2.4: boot-block check bypass

* **Problem.** Copland's HFS boot blocks contain 68K code that tests bit 1 of low-memory byte
  `$17B` before it opens the Mac OS Loader. That bit is the **Caps Lock key** in the keyboard map:
  Apple's own rule was "Caps Lock down starts Copland, Caps Lock up starts System 7". Without the
  key, the boot code looks for a System 7 that this disk does not have. (Corrected 2026-12-22; this
  report first called it a bit that the ROM does not set.)
* **Change.** One instruction at boot-block offset `+0x1B0` is replaced: `673C` (a conditional
  branch) becomes `4E71` (68K `NOP`).
* **Evidence** (`VERIFIED`, build log): `bootblock +0x1B0 673c -> 4e71`.

### Step 2.5: boot-script length fix in the partition map

* **Problem.** The `MacOSPrep` partition holds the Open Firmware boot script. Its partition-map
  entry records a boot size of `0x121D` bytes, which leaves out the script's final NUL byte. The
  embedded firmware copies exactly that many bytes, so the script runs into leftover memory and
  fails with an "unknown word" error.
* **Change.** `pmBootSize` becomes `0x121E`, so the NUL is included.
* **Evidence** (`VERIFIED`, build log): `pmBootSize 0x121d -> 0x121e`.

### Step 2.6: input-device naming race (failure F-26)

* **Problem.** Copland's `InputDevicesServer` named each new keyboard or mouse entry from a
  counter that was incremented only after a lock was released. On the 7100 two devices arrive
  together. Both got the name `InputDev-0`, the second registry entry failed (`-2558`), and the
  server returned still holding its lock, which left the machine with no keyboard or mouse.
* **Change.** At code offset `+0x6EC` in `InputDevicesServer`, each entry is named from its own
  record address instead of the counter (two instructions).
* **Evidence** (`VERIFIED`, build log): `InputDevicesServer name patch already present`. The
  input already carried this fix, so the builder confirmed it was there and changed nothing.
  Full analysis: `documentation/research/findings/Copland_PM7100_Failure_F26_Deep_Dive.md`.

### Step 2.7: Get Info "Where" crash (failure F-27)

* **Problem.** The Finder's Get Info window asks the disk driver for its location using driver
  reference number 0. Copland's Device Manager then searched for a driver by name, using a name
  pointer that the Finder never set. On the 7100 that address is unmapped, so the Finder crashed.
* **Change.** In `Devices` (`Io_Common`, code offset `+0x69C4`), Read/Write/Control/Status calls
  with reference number 0 now return `badUnitErr` (`-21`), as the classic Device Manager does.
* **Evidence** (`VERIFIED`, build log): `Devices Io_Common refNum-0 patch already present`. As
  with step 2.6, the input already carried it. Full analysis:
  `documentation/research/findings/Copland_PM7100_Failure_F27_Deep_Dive.md`.

---

## 5. Step 3: checking the finished image

| Check | Result | Class |
| --- | --- | --- |
| File size | 268,500,992 bytes = 524,416 blocks × 512 bytes, an exact whole number of blocks as BlueSCSI requires | `VERIFIED` |
| SHA-256 | `11fcb693fa762c0e47669fb17736c29488214d32f7b47ca1aa0fa2b6a39ec49a` | `VERIFIED` |
| Block 0 (Driver Descriptor Map) | signature `ER`, block size 512, 524,416 blocks, 2 drivers | `VERIFIED` |
| Unchanged by the test | The CST works on a copy. The image's SHA-256 was the same after the run. | `VERIFIED` |

Partition map (`VERIFIED`):

| # | Name | Type | First block | Length (blocks) | What it is for |
| --- | --- | --- | --- | --- | --- |
| 1 | Apple | `Apple_partition_map` | 1 | 63 | The partition table itself |
| 2 | MacOSPrep | `Apple_MacOSPrep` | 64 | 64 | Open Firmware boot script (step 2.5) |
| 3 | Copland HD | `Apple_HFS` | 128 | 524,160 | The Copland volume: System Folder, Finder, applications |
| 4 | Macintosh | `Apple_Driver43` | 524,288 | 54 | SCSI driver for the PDM ROM (step 2.1) |
| 5 | Macintosh | `Apple_Driver43` | 524,342 | 74 | Second SCSI driver entry (step 2.1) |

The driver partitions are 54 and 74 blocks long. The driver code inside them takes 18 and 32
blocks, as the Driver Descriptor Map records.

---

## 6. Step 4: how the CST was run

### 6.1 Command

```bash
python3 tests/b3_stress_suite/run_cst.py --machine pm7100 --model 7100/80 --ram-mb 64 \
    --image build/bluescsi/HD00_512.hda
```

`--ram-mb 64` is the SIMM total. The 7100 always adds 8 MB on its logic board, so the machine had
**72 MB**. The report records this as `"ram_note": "64 MB in SIMMs + 8 MB on the board"`
(`VERIFIED`).

### 6.2 What the harness does, in order

1. **Builds the test program.** CST Runner is compiled from the project's C99, PowerPC and 68K
   sources. Log: `CSTRunner.pef: 80,336 B … 4/4 hash-verified exports`, then
   `CSTRunner.bin: data 80,336 B, rsrc 432 B, type APPL/CSTS`.
2. **Makes a private copy of the image** in the run directory (`cst_source.img`, then a scratch
   copy). The BlueSCSI image itself is never booted or written.
3. **Installs CST Runner** into `Mac OS Folder:Startup Items` on the copy, so Copland launches it
   by itself after start-up. The test program is not part of `HD00_512.hda`.
4. **Starts the emulator** (one emulator at a time, project rule) and drives the boot.
5. **Answers the LL nub** on the emulated serial port, and records every debug message and
   every task exception.
6. **Collects results** from three independent sources: the guest's telemetry over the nub, the
   `CST Results` file the guest writes to its own disk, and screenshots.
7. **Decides the verdict.** PASS only if every test reports PASS, none is missing, every task
   exception was either expected or handled by its task, and the results file was read back.

### 6.3 Emulator configuration (`VERIFIED`, `dingusppc.log` argument line)

| Setting | Value | Real 7100/80 |
| --- | --- | --- |
| Machine | `-m pm7100` (PDM logic board, HMC memory controller, AMIC I/O, MPC601, NuBus) | same family |
| ROM | `1995-01 - 9B7A3AAD - Power Mac 7100 (newer).ROM` | the later 7100 ROM |
| CPU clock | `--cpu-mhz 80` | 80 MHz |
| RAM | `--rambank1_size 32 --rambank2_size 32`, plus 8 MB on the board = 72 MB | 72 MB in the owner's machine |
| Disk | `--hdd_img` on the 53C94 SCSI bus. The first image gets **SCSI ID 0** (`scsibus.cpp`, `attach_scsi_devices`). | BlueSCSI at ID 0 |
| Monitor | `--mon_id HiRes12-14in` (640 × 480) | depends on the monitor connected |
| Serial | modem port (channel A) to the harness socket, for the LL nub | nothing needs to be connected |

---

## 7. Step 5: timeline of the run (`VERIFIED`, `build/bluescsi/cst_pm7100_72mb.log`)

| Time (EST) | Event |
| --- | --- |
| 16:27:14 | Test program build starts |
| 16:27:15 | Run directory created. `machine pm7100, 64 MiB, source HD00_512.hda -> cst_source.img` |
| 16:28:00 | `boot sequence sent: True` (Copland booted to the desktop and the harness took control) |
| 16:28:02 | `SUITE BEGIN tests=13`. CST Runner started from Startup Items |
| 16:28:02–16:28:09 | CST-03 to CST-15 run one after another |
| 16:28:09 | `SUITE END pass=13 fail=0 skip=0 ms=15096` (15.1 s of test time inside the guest) |
| 16:28:12 | Harness checks complete: `VERDICT PASS` |

Total wall time from start of build to verdict: about 58 seconds.

---

## 8. Step 6: results, test by test

Every line quoted below is from the run log and was printed by the guest itself. "Faults
recovered" counts the faults a test caused on purpose and then saw handled correctly.

| Test | Area | Result | Faults recovered | Time (ms) |
| --- | --- | --- | --- | --- |
| CST-01 | Open Firmware: firmware layer | N/A: no Open Firmware in the PDM ROM | – | – |
| CST-02 | Open Firmware: firmware layer | N/A: no Open Firmware in the PDM ROM | – | – |
| CST-03 | Kernel memory areas | **PASS** | 0 | 1,664 |
| CST-04 | Preemptive task storm | **PASS** | 0 | 1,109 |
| CST-05 | Inter-process messages | **PASS** | 0 | 172 |
| CST-06 | Synchronisation | **PASS** | 0 | 244 |
| CST-07 | Timers and software interrupts | **PASS** | 0 | 1,080 |
| CST-08 | Exception handling | **PASS** | 9 | 1 |
| CST-09 | Memory access levels | **PASS** | 4 | 8 |
| CST-10 | Guards, code protection, stack overflow | **PASS** | 6 | 13 |
| CST-11 | Address-space isolation | **PASS** | 50 | 27 |
| CST-12 | Memory Manager and pools | **PASS** | 0 | 1,506 |
| CST-13 | File system | **PASS** | 0 | 2,888 |
| CST-14 | 68K emulation and Mixed Mode | **PASS** | 0 | 353 |
| CST-15 | 68K access to protected memory | **PASS** | 0 | 5,671 |

**Why CST-01/02 are N/A and not failures.** Those two tests run Forth code at the Open
Firmware `0 >` prompt. The 7100's ROM has no Open Firmware: it boots the disk directly. The CST
specification (§3.1) says a pm7100 run passes on CST-03 to CST-15 alone (`VERIFIED`, report field
`not_applicable`).

### CST-03: kernel memory areas

*What it checks:* that the microkernel can create and delete memory areas many times without
leaking, refuses cleanly when memory runs out, and recovers afterwards.

* Churn: `200 x CreateArea/DeleteArea(64 KiB, guard 4 KiB) errors=0 … zero-fill/rw faults=0`.
  200 create/delete cycles, no errors, and every new area came back zero-filled.
* Exhaustion: `116 x 1 MiB areas (kernel refused, stop status -184483874) in 734 ms;
  cross-talk=0 delete errors=0`. The kernel handed out 116 areas of 1 MiB, then refused the next
  one with an error code instead of crashing. No area's contents leaked into another.
* Recovery: `CreateArea(1 MiB) after release -> 0`. Once the areas were freed, a new one
  succeeded (0 = no error).
* *About 116:* 116 MiB is more than the machine's 72 MB of RAM. Which kernel limit sets the
  exact figure is `UNKNOWN`. It is a measurement, not a pass condition.

### CST-04: preemptive task storm

*What it checks:* that the kernel runs many preemptive tasks at once, that atomic operations
really are atomic, and that every task's exit is reported.

* 4 waves × 16 tasks × 20,000 `IncrementAtomic` on one shared counter.
* Counter after each wave: 320,000, 640,000, 960,000 and 1,280,000. Each is exactly
  16 × 20,000 more than before, so not one increment was lost.
* `exit notifications all received, done=16` in every wave. Waves took 278, 271, 272 and 286 ms.

### CST-05: inter-process messages

*What it checks:* kernel message ports and objects, synchronous message delivery and error
codes.

* `400 SendMessageSync by value (1..1024 B): errors=0 … bad replies=0, 116 ms; … server
  served=400 exit=ok`. 400 messages of random content and size, each answered with a checksummed
  reply, none wrong.
* `send to deleted object -> -2419 (must fail)`. Sending to a deleted object failed with the
  correct error.
* `ReceiveMessageSync(empty port, 50 ms) -> -2415 after 50 ms`. Waiting on an empty port timed
  out with the kernel's timeout error (-2415) after the requested 50 ms.

### CST-06: synchronisation

*What it checks:* event groups, kernel notification queues and a compare-and-swap spinlock.

* Event group: `set/clear/read/any/anyclear correct; timeout wait -> -2415 after 100 ms`.
* Kernel queue: `4 producers, received 2000/2000 in 78 ms … order errors=0 corrupt=0`.
* Spinlock: `counter=8000/8000 (lost updates=0)`. Four tasks did 2,000 unprotected increments
  each, guarded only by the spinlock, and none was lost.

### CST-07: timers, delays and software interrupts

*What it checks:* timing accuracy and the timer and software-interrupt services.

* `DelayFor(20 ms) x10: min=20033 us max=20040 us`. Every 20 ms sleep lasted 20.03–20.04 ms.
* `SetTimer(+30 ms) … notification wait -> 0 after 29 ms`. A one-shot timer fired on time,
  within 1 ms of the target.
* `SetTimer(+300 ms) -> 0, CancelTimer -> 0, cancelled timer wait -> -2415`. A cancelled timer
  correctly never fired.
* `timer storm: 24 timers (10..240 ms) set errors=0, all fired -> 0 after 242 ms`.
* `software interrupts: 200 sends … handler round trips=200, handler count=200, 7 ms`.

### CST-08: exception handling

*What it checks:* that a task's own exception handler receives the processor exceptions it
causes, with the right type, and that the task carries on afterwards.

* Three rounds of three deliberate faults: an illegal instruction (`IllegalInstruction`), a
  trap instruction `tw 31,0,0` (`Trap`), and the privileged instruction `mfmsr` in user mode
  (`PrivilegeViolation`).
* All nine lines end `-> as expected`, and `faults_recovered=9`.

### CST-09: memory access levels

*What it checks:* that the kernel enforces read-write, read-only and no-access settings on a
memory area, and that freed memory really is gone.

* Area created at `0x04E5F000` (64 KiB, guard 4 KiB).
* Made read-only: reading worked; writing raised `ReadOnlyMemory`. `CheckUserAccess` agreed
  (write `-2407`, read 0).
* Made excluded (no user access): both read and write raised `ExcludedMemory`.
* `restored RW; data intact across RO/excluded transitions`. The contents survived every change.
* After `DeleteArea`, a read raised `UnmappedMemory`. Use-after-free is caught.
* `faults_recovered=4`.

### CST-10: guard ranges, code protection, stack overflow

*What it checks:* guard pages around areas, write protection of system and application code,
and that a runaway stack kills only the guilty task.

* First and last words of an area: no exception. Just below and just above it (in the guard
  ranges): `UnmappedMemory`, three probes, all as expected.
* System code located through the Code Fragment Manager: `Debugger:LLDebugStr` (at `0xC010C438`)
  and `InterfaceLib:NewPtr` (at `0x54BD820C`). Reading system code worked; writing it raised
  `ReadOnlyMemory`. A write to the test program's own code was also refused (recorded for
  information).
* Stack overflow: a child task with a 32 KiB stack recursed on purpose. The harness was told in
  advance (`EXPECT unhandled-task-exception task='CSTs'`), then saw exactly that:
  `Unhandled task exception at 0x55CAE0CC, task 'CSTs', type kStackOverflowException`. The parent
  reported `CreateTask -> 0, terminated -> 0, depth reached 27 frames (~27 KiB)`. The overflowing
  task was stopped near its 32 KiB limit, and the rest of the system was unaffected.
* `faults_recovered=6`.

### CST-11: address-space isolation

*What it checks:* that the protection settings declared for every memory area of the classic
(cooperative) address space match what the hardware actually enforces.

* `GetAddressSpacesInSystem -> 0: 9 spaces`. The test's own space (`410B`) was among them.
* `GetAreasInAddressSpace(current) -> 0: 575 areas`. Breakdown:
  `user-excluded=4 user-RO=91 user-RW=160 info errors=0, CheckUserAccess inconsistencies=0`.
* `enforcement probes=48 failed=0`. 44 value-preserving writes into read-only system areas and 4
  reads of excluded system areas. Each one raised the correct exception (`ReadOnlyMemory`,
  `ExcludedMemory`, or `UnmappedMemory` for one area with no page mapped at the probed address).
* A supervisor-only area was created; user-mode read and write both raised `ExcludedMemory`.
* `CreateAddressSpace from cooperative task -> 0 … DeleteAddressSpace -> 0`.
* `InterspaceBlockCopy(… user rights) -> -50; destination canaries intact`. A user-rights copy
  out of another address space was refused with `paramErr` (-50), and nothing was written.
* `faults_recovered=50` (48 probes plus the 2 supervisor-only probes).

### CST-12: Memory Manager, temporary memory, kernel pool

*What it checks:* the classic Memory Manager and the kernel pool under exhaustion.

* `NewPtr exhaustion: 386 blocks, 6125 KiB, stop MemError=-108, corrupt words=0`. Allocation
  went on until `memFullErr` (-108), and every block's contents were intact. Free memory went
  from 12,540 bytes at exhaustion back to 6,287,324 bytes after release.
* `64 x NewHandle(1 KiB) grown to 16 KiB in 8 steps: relocations=35 grow failures=0 content
  errors=0`. Handles moved 35 times as they grew, and no data was lost.
* `TempNewHandle: 3 x 1 MiB (last err -108), corrupt words=0`. Three 1 MiB temporary blocks
  were allocated, then the next request was refused with `memFullErr`. Their contents were intact.
* `PoolAllocateDefault: 2000 blocks 4034 KiB, not-cleared=0 misaligned=0 corrupt words=0`.
* During exhaustion Copland printed `Assert Failed … "newBlock != 0" … MemoryCall.c; Line 805`.
  This is Apple's debug build reporting the failed allocation the test forced. It appeared in
  the 136 MB reference run too (section 10). It is a message, not a fault.

### CST-13: file system

*What it checks:* that HFS reads and writes are exact, end-of-file rules are correct, and many
small files can be created and deleted cleanly.

* `1 MiB file: write errors=0 (246 ms), EOF=1048576, 200 random 512 B rewrites errors=0,
  read-back failures=0 mismatched bytes=0 (157 ms)`. Every byte matched a copy kept in RAM.
* `SetEOF(300000) -> 0, EOF=300000, read across EOF -> -39 count=1000`. Truncation worked, and
  reading past the end returned `eofErr` (-39) with exactly the bytes that existed.
* `file churn: 100 x create/write 1 KiB/close then delete: create errors=0 delete errors=0,
  FlushVol -> 0`.

### CST-14: 68K emulation and Mixed Mode

*What it checks:* that Copland's 68K emulator computes correctly and that calls between
PowerPC and 68K code work in both directions.

* `PPC->68K: 2000 x f(a,b)=3a+b, wrong results=0, 8 ms`.
* `68K loop: 10 x sum(1..~100000) (~1M emulated iterations), wrong=0, 324 ms`.
* `PPC->68K->PPC: 500 x (upp(x)=7x)+1 round trips, wrong=0, 3 ms`.
* `68K A-trap: 100 x _TickCount from emulated code … out of range=0`. A classic Toolbox trap
  called from 68K code returned the right time.

### CST-15: 68K access to protected memory

*What it checks:* that a classic 68K program that touches protected memory gets a classic bus
error it can handle, and that a program that does not handle it is shut down on its own,
without taking the system down.

Part (i), handled faults:

* The 68K routine installs its own bus-error handler at vector `0x8`.
* Allowed accesses work and are seen by native code: a 68K store of `6800CAFE` was read back
  natively, and a native store was read by 68K code (`BB0BB0B`).
* Forbidden accesses each produced a 68K bus error delivered to the program's own handler
  (`fv=B008`, bus-error vector, with the faulting address): a store into a read-only area, a load
  and a store in an excluded area, a write to system code (`Debugger:LLDebugStr`), and a load
  from a supervisor-only area.
* After every faulting store the protected word was still `6800CAFE`, so the forbidden write
  never landed. Sanity checks of 200 68K calls each: `wrong=0`.

Part (ii), an unhandled fault in a separate application:

* The helper application `CST Fault Helper` was launched by the Finder. It faults on purpose
  without a handler.
* It ended 36 ticks later. `Finder still running: yes`.
* The harness looked for Copland's standard alert on screen and found both reference
  features, the stop icon at (154, 102) and the "type 1" line at (209, 118). It then dismissed
  the alert (`alert check: shown=True … dismissed=True -> PASS`). The alert reads: *The
  application "CST Fault Helper" has unexpectedly quit, because an error of type 1 occurred.*
* Two debug messages appeared while the helper was torn down (`"textObjectListH != 0"` in
  `TextObjectUtilitiesBlue.c` line 172, and `MoreTypes.cp: 1704`). Both also appeared in the
  136 MB reference run, and neither is a fault.
* `final sanity: 200 x 68K f(a,b) wrong=0; NewPtr(64 KiB) ok`. The system was healthy after the
  crash.

---

## 9. Step 7: suite-level checks

| Check | Result | Class |
| --- | --- | --- |
| Tests missing | none | `VERIFIED` |
| Tests failed | none | `VERIFIED` |
| `SUITE END` seen | yes, `pass=13 fail=0 skip=0` | `VERIFIED` |
| Guest results file | `CST Results` read back from the guest disk. It lists the same 13 PASS lines as the telemetry. | `VERIFIED` |
| Task halts reported to the LL nub | 72, all passed to the task's own handler ("propagate") | `VERIFIED` |
| Expected unhandled exceptions | 1: the CST-10 stack overflow, announced in advance | `VERIFIED` |
| Unexpected exceptions | **0** | `VERIFIED` |
| CST-15 alert check | PASS (alert shown, both features found, dismissed) | `VERIFIED` |
| Final screen | Finder desktop with the menu bar (Apple, File, Edit, View, Piedmont, Help), `Copland HD`, `PDDMaker GX` and the Trash | `VERIFIED` (screenshot `cst_final.png`) |

**Where the 72 task halts came from.** Each halt was matched to the test running when it
arrived, by the order of events in `result.json` (`VERIFIED`):

| Test | Halts | Exception vector |
| --- | --- | --- |
| CST-08 | 9 | `0x0700` (program exception: illegal, trap, privileged) |
| CST-09 | 4 | `0x0300` (data access) |
| CST-10 | 7 | `0x0300` (6 probes plus the stack overflow) |
| CST-11 | 47 | `0x0300` |
| CST-15 | 5 | `0x0300` (the 68K bus errors start as PowerPC data-access faults) |
| **Total** | **72** | |

The tests' own "faults recovered" figures are counted inside the guest and do not have to match
this table exactly. CST-11, for example, counted 50 recovered faults while 47 halts reached the
nub. Which three of CST-11's faults did not produce their own nub notification is `UNKNOWN`. It
does not affect the verdict: the 136 MB reference run shows the same total of 72, and the pass
rule is that every halt was handled and none was unexpected.

---

## 10. Why `result.json` says `FATAL_EXCEPTION`, and why that is not a failure

The run directory also holds `result.json`, written by the harness's generic boot classifier.
That classifier is shared with the older B2-S stress tests and treats every nub notification as a
possible fault. It reports `verdict: FATAL_EXCEPTION, fault_count: 495` (`VERIFIED`).

The 495 entries break down as follows (`VERIFIED`, counted from `result.json`):

| Notification | Unique | Duplicate copies | Total | What they are |
| --- | --- | --- | --- | --- |
| `0x0451` (debug message) | 176 | 175 | 351 | Mostly CST Runner's own telemetry lines, which it prints through the debug channel, plus the three Apple assert messages above |
| `0x044d` (task halt) | 72 | 72 | 144 | The 72 deliberate faults of section 9, each recorded twice |
| **Total** | | | **495** | |

None of these is an unplanned fault. The CST's own verdict (`cst_report.json`), which knows
which faults each test causes on purpose, is the authoritative result for a CST run: **PASS**.
The 136 MB reference run (`20261207_094132`) shows exactly the same pattern (`FATAL_EXCEPTION`,
495, and CST PASS).

---

## 11. Comparison with the reference 7100 run

| | Reference run | This run |
| --- | --- | --- |
| Run | `20261207_094132_cst_pm7100_all` | `20261207_162715_cst_pm7100_all` |
| Image | the pm7100 image staged for the 2026-12-07 10:00 promotion | `HD00_512.hda` |
| RAM | 136 MB (64 + 64 + 8, the 7100/80 maximum) | **72 MB** (32 + 32 + 8) |
| CST verdict | PASS | PASS |
| Task halts / propagated | 72 / 72 | 72 / 72 |
| Other nub messages | the same three asserts (`figm`, `txto`, `MoreTypes.cp`) | the same three |
| Generic classifier | `FATAL_EXCEPTION`, 495 | `FATAL_EXCEPTION`, 495 |

The image now passes the full CST at both ends of the real 7100/80's memory range in the
emulator: 72 MB here and 136 MB in the reference run (`VERIFIED`). Only the memory-size
measurements differ (for example CST-03's area count and CST-12's allocation totals), as
expected.

---

## 12. What this test does and does not show

**Shown (`VERIFIED`, in the emulator):**

* The image boots on the 7100/80 ROM with an 80 MHz 601 and 72 MB, from SCSI ID 0, without
  operator help, to a working Finder desktop.
* Kernel, protection, memory, file-system and 68K services all pass the project's standard
  stability suite at that memory size.
* The image file was not modified by testing.

**Not shown. These differences between the emulator and a real machine are untested:**

| Difference | Why it might matter | Class |
| --- | --- | --- |
| Real BlueSCSI firmware and SCSI timing | The emulator's SCSI disk answers instantly and supports a limited command set. It rejected one command during boot (`unsupported command: 0x35`, SYNCHRONIZE CACHE, at 9.6 s) and Copland carried on. A real BlueSCSI behaves differently. | `UNKNOWN` |
| Which SCSI bus or connector | The emulator models one 53C94 bus. Whether the real machine must use the internal ribbon cable or can use the external DB-25 port was not tested. | `UNKNOWN` |
| Physical SIMM layout | The emulator models two equal 32 MB banks. A real 64 MB can be made up in other ways (for example 4 × 16 MB). The PDM ROM sizes memory itself, but Copland's handling of other layouts on real hardware is untested. | `UNKNOWN` |
| Monitor and video | The emulator used a 640 × 480 monitor ID. Other monitors set other modes through Copland's PDM video driver. | `UNKNOWN` |
| Real PowerPC 601 caches and timing | Self-modifying 68K code and cache flushing could behave differently on silicon. | `UNKNOWN` |
| No debugger on the serial port | In the emulator the harness answers the LL nub when a task faults. On real hardware nothing is attached. Normal use causes no task faults. The CST causes them on purpose and has never been run on real hardware without a host. | `UNKNOWN` |
| Emulator fixes for the 7100 | Two emulator corrections (AMIC native interrupt mode, PDM RAM slot layout) make DingusPPC behave like the real board. They were needed to match the real hardware, but this has not been confirmed on a real 7100. | `STRONGLY SUPPORTED` |

---

## 13. Using the image on the real Power Mac 7100/80

The BlueSCSI file-naming and card-format rules below are BlueSCSI's own conventions. The project
has not tested them on hardware.

1. **Copy the file.** Put `HD00_512.hda` in the root folder of the BlueSCSI's SD card (FAT32 or
   exFAT). Do not rename it unless you need a different SCSI ID: the two digits after `HD` are
   the SCSI ID and LUN, and `_512` is the block size.
2. **Choose the SCSI ID.** ID 0 is what was tested. If another device on the same bus already
   uses ID 0, rename the file (for example `HD10_512.hda` for ID 1). Copland's own boot script
   searches SCSI IDs 6 down to 0, so other IDs should work, but only ID 0 was tested. Avoid
   ID 3, which is usually the CD-ROM.
3. **Keep the first test simple.** For the first boot, make the BlueSCSI the only bootable disk.
   If you keep another bootable disk, choose the BlueSCSI volume in the Startup Disk control
   panel under that disk's system first.
4. **RAM.** 72 MB is the tested size. The tested range is 72 to 136 MB.
5. **Boot.** Expected sequence (as in the emulator): Happy Mac, Copland's
   "Microkernel initialization" screen, then the Finder desktop with the **Piedmont** menu and
   the `Copland HD` icon. In the emulator, image preparation plus boot to the desktop took 45
   seconds. A real machine and SCSI disk may take a different time.
6. **If something goes wrong, note what you see**, because it tells us how far the boot got:
   * Sad Mac or "chimes of death" → the ROM rejected the disk or the System file (steps 2.1–2.2).
   * Happy Mac that never moves on → the Mac OS Loader's embedded firmware stopped at its prompt
     (step 2.3). Its console goes to the printer port (serial port B) at 9600 baud, 8N1, if you
     have a way to read it.
   * Stops at the "Microkernel initialization" screen → Copland started but a driver did not.
   * Desktop but no mouse or keyboard → input devices (F-26 area).
   * Photos of the screen and the exact text of any messages are the most useful evidence.

The 9600 baud, 8N1 serial setting in step 6 is `HYPOTHESIS`. The console port (channel B) is
`VERIFIED` from the loader's settings. The baud rate was not measured on real hardware.

---

## 14. How to reproduce

```bash
cd copland-os
# 1. pm7500 image from the current golden patcher, default options (see tests/b2s_stress_env/README.md)
# 2. derive the 7100 BlueSCSI image
bash build/pm7100_tools/build_pm7100.sh <pm7500 image> build/bluescsi/HD00_512.hda
sha256sum build/bluescsi/HD00_512.hda
# 3. full CST at 72 MB (64 MB in SIMMs + 8 MB on the board), 80 MHz
python3 tests/b3_stress_suite/run_cst.py --machine pm7100 --model 7100/80 --ram-mb 64 \
    --image build/bluescsi/HD00_512.hda
```

Requirements: the project-patched DingusPPC (`tools/scripts/dingusppc_copland.patch`, with the
permanent pm7100 fixes), the 7100 ROM `9B7A3AAD`, and the System 7.5.5 reference disk used by
step 2.1. The `--cpu-mhz` emulator option used here is part of the current machine-model work and
is not yet in the committed patch.

---

## 15. Licensing and storage

`HD00_512.hda` contains Apple's Copland D11E4 system software and Apple SCSI drivers. Like every
Copland disk image in this project, it stays in the git-ignored `build/` tree and is **never
committed or published** (`copland-os/AGENTS.md`, rule 3). The 7100 builder lives in the
git-ignored `build/pm7100_tools/` for the same reason. This report describes the image and its
changes but contains no Apple code.

---

## 16. Evidence index

| Evidence | Path (under `copland-os/`) |
| --- | --- |
| Image | `build/bluescsi/HD00_512.hda` |
| Builder log | `build/bluescsi/build.log` |
| Builder | `build/pm7100_tools/build_pm7100.sh` (steps documented in its header) |
| CST console log | `build/bluescsi/cst_pm7100_72mb.log` |
| CST report (authoritative verdict) | `build/b2s_stress_env/runs/20261207_162715_cst_pm7100_all/cst_report.json` |
| Generic classifier output | `build/b2s_stress_env/runs/20261207_162715_cst_pm7100_all/result.json` |
| Emulator log | `build/b2s_stress_env/runs/20261207_162715_cst_pm7100_all/dingusppc.log` |
| Screenshots | `screenshots/2026-12-07/20261207_162715_cst_pm7100_all/` (`cst15_alert_0.png`, `cst15_alert_dismissed.png`, `cst_final.png`) |
| Reference run (136 MB) | `build/b2s_stress_env/runs/20261207_094132_cst_pm7100_all/` |
| Related deep dives | `documentation/research/findings/Copland_PM7100_Failure_F26_Deep_Dive.md`, `…_F27_Deep_Dive.md` |
| CST specification | `documentation/testing/CST_Suite_Specification.md` |

# Copland D11E4 Beta B4 "Appalachia" — Power Mac 7500 Failure F-80 Comprehensive Technical Report: Ethernet cannot be opened a second time

**Document ID:** `COPLAND-B4-F80-REPORT`  
**Date:** 2026-12-25  
**Target Platform:** Power Mac 7500 (`pm7500`, DingusPPC, Open Firmware 1.0.5, PowerPC 601), Ethernet through the MACE behind Grand Central. Same driver file on the `pmg3dt` and `pm7100` disks; no failure on `pm7100` (section 2.6); `pmg3dt`: UNKNOWN (no network run on that machine).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). Driver `Hardware Support:EthernetPCIBuiltIn` (data fork 56,080 bytes, SHA-256 `d9a9643e1c7ba2db0fa33b32f21cebe1c99ee3f6b44309126e11aa6a67af6f50`, file type `ndrv`/`maxx`); library `System Libraries:OpenTransportLib` (630,782 bytes).  
**Status:** **FAILURE F-80 DISSECTED; REPAIRED IN SCRATCH IMAGES, NOT IN A PROMOTED IMAGE YET** (`VERIFIED` code reading of both files, `VERIFIED` runs on scratch disks 2026-12-25; the repair is a goldenpatch operation, host-tested, in the operation table since 2026-12-31 (network group, not the Beige G3); no golden image holds it).

**Failure-series note:** numbered F-80 (B4 series) on 2026-12-24.

Evidence classes (AGENTS.md rule 2): `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`.

---

## 1. Executive Summary

- **Symptom (`VERIFIED`).** After a program has opened and closed the port `enet0` once, the next open fails. If Apple's own `OpenTransportLib` makes that second open it takes its failure path and crashes in its cleanup (`0x044d`, vector `0x0300`, PC `0x740409d4`, `lwz r5,0x30(r4)` with `r4 = port+0x38 = 0x35000505`). Our own program `NetUp` sees the open fail with an error instead (guard-only image, section 4).
- **Cause (`VERIFIED`, code of both files; confirmed live by `ctl9`).** Apple's open calls the driver's `InitStreamModule`. In `EthernetPCIBuiltIn` that function only returns whether the private-data pointer at `TOC+0x80` is set. Apple's close calls `TerminateStreamModule`, which runs `ABCVendorClose`, frees the private block and clears that pointer. The only code that sets it again is `ValidateHardware` (code offset 0, through `ABCVendorInitialize`), which runs at the port scan, not at an open. So after the first close the driver answers every open with "no" (`ctl9`: first open returns 1, second open returns 0 for the same record `p=69378230`).
- **Repair.** `InitStreamModule` calls `ValidateHardware` first when the pointer is clear (14 words, code offsets `0x108`..`0x13C`). Goldenpatch operation `ethernet_pci_reopen`, same size, one file.
- **Reach.** On an untouched disk nothing opens the port twice: `ctl8` (Apple's `StartupOpenTptATBC` twice, no code of ours) ran with 0 exceptions (`VERIFIED`). The failure appears as soon as something closes and reopens `enet0`: our TCP/IP on/off cycle, or any program that opens and closes the driver. It therefore blocks the closed-network work (NetUp off/on) and any later network use on the 7500.
- **Choice of the repair (see 3.1).** The driver patch alone. It removes the cause; the `OpenTransportLib` guard alone only turns the crash into a failed open.

### 1.1 System, environment and symptoms

| item | value |
|---|---|
| Machine / emulator | `pm7500` (all fault runs), `pm7100` (controls), DingusPPC `dppc_eth` private copy, `unshare -rn`, no real network |
| Fault class | `0x044d` task exception in Apple's `OpenTransportLib` cleanup (frames `0x7404198c` / `0x740439cc` / `0x7404337c`), fault address `0x35000535` (ctl4: `0x35000035`) |
| Silent class | none: without the crash the open returns an error (-3205) and the program goes on |
| Unrepaired runs | `net23ctl3`, `net23ctl4`, `net24ctl6`, `net24ctl7`, `net24ctl9`: each 1 exception |

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Candidates closed and hypotheses disproven

| Idea | Test | Result |
|---|---|---|
| The stack of ours leaves a stale record at `port+0x38` | `ctl4`: `NetDlpiC` (no module of ours) then `StartupOpenTptATBC` crashes the same way | `DISPROVEN` as the cause |
| `port+0x38` holds a freed record | the value `0x35000505` is not a pointer | `DISPROVEN` (first reading, 2026-12-25 07:00) |
| The crash is the cause | the cleanup crash is reached through the failure label after `InitStreamModule` returned 0 | `DISPROVEN`: it is the consequence (2.2) |
| The first open of Apple's program crashes | `ctl8`, untouched disk, `StartupOpenTptATBC` started twice: 0 exceptions | `DISPROVEN` |
| The 7100 has the same defect | `net25ctl3b`, `net25ctl4b` (same sequences on `pm7100`): 0 exceptions; its driver `Enet PDM` / `OTModl$mace` initialises inside `InitStreamModule` | `DISPROVEN` for the 7100 |

### 2.2 The mechanism (`VERIFIED` by disassembly of both files; `ctl9` live)

- Apple's open, `FUN_10001958` (emulator `0x74041008`), loads the module, then calls the driver fragment's exported `InitStreamModule(p)` (call at `0x74041670`, return `0x74041674`). A zero result jumps to the failure label (error 6) at `0x74041938`, which always calls the cleanup `0x74040958`. The cleanup does `CloseConnection(record->+0x30)` with the record at `port+0x38`; that word is not a record, so it faults.
- Driver: `InitStreamModule` (code `0x108`..`0x13C`) is `return TOC[0x80] != 0`. `TerminateStreamModule` (code `0x160`) calls `ABCVendorClose`, which calls `DeallocatePrivateData`: it frees the 0x3C8-byte private block and clears `TOC[0x80]`. The only writer of `TOC[0x80]` is `ABCVendorInitialize`, called from `ValidateHardware` (code `0x000`), which Open Transport runs when it scans for ports.
- `ctl9` (log-break at the call): `p=69378230` at both opens; the result is 1 the first time and 0 the second time.
- Whether the `p` passed to `InitStreamModule` is the same record `ValidateHardware` receives is a `HYPOTHESIS`; the guard-free repair does not depend on it, because `ValidateHardware` is called with the registers it already receives (section 3.1) and the runs below pass.

### 2.3 The driver is the same on all disks (`VERIFIED`)

`EthernetPCIBuiltIn` has the same SHA-256 on the `pm7500`, `pmg3dt` and `pm7100` disks. The 7100's Ethernet is served by `Enet PDM` (`OTModl$mace`); whether it loads `EthernetPCIBuiltIn` at all is `UNKNOWN`. The Beige G3's Ethernet is not emulated in the runs we have; `UNKNOWN`.

### 2.4 Why it escaped earlier tests

Nothing in the stock system opens and closes `enet0` twice (`ctl8`). The first program that does is the network work of this project (NetUp off/on, NetDlpiC).

### 2.5 What is not proven (honest list)

- `pmg3dt`: no run. The driver file is the same, so the defect is present in the file; whether the machine uses it is `UNKNOWN`.
- Interrupt-handler re-installation on the re-initialised driver (a stale old handler): `UNKNOWN`; ten reopenings ran clean (4.1) but the emulator delivers few interrupts.
- A real card on real hardware: not tested.

### 2.6 The 7100 (`VERIFIED` for the controls)

`net25ctl3b` and `net25ctl4b` (7100) ran with 0 exceptions; NetUp's second run opens `enet0` twice without fault (`net22 s2_r2`). On 2026-12-25 the 7100 could not yet carry frames in the emulator (no AMIC Ethernet DMA), a separate matter; on 2026-12-31 the 7100 carried DHCP frames with the AMIC emulator build.

## 3. Code, Shim, or Patch Changes

### 3.1 The choice: the driver patch alone

| | covers alone (from the runs) |
|---|---|
| **Driver patch** (`ethdrv`, 14 words at file offset `0x7d8`) | `u2`: the second NetUp runs (`SEED start: old seed used, credited 32 bits`, both lower streams opened and linked). `u10`: ten on/off cycles, `RESULT DONE`, the driver reopened nine times. `c3`, `c4`: Apple's own open after our open: no exception, `RESULT DONE`. |
| **`OpenTransportLib` guard** (`otlib-guard`, 5 words at `0x409c0`) | `c3g`, `c4g`: no exception. `u2g`: no crash, but the second open of `enet0` returns -3205 (then `macegrc-` -3201, then `enet`); the second NetUp did not reach `RESULT DONE`. So the guard removes the crash but the Ethernet still cannot be opened a second time. |

The driver patch is the smaller repair that makes the second open work: one file, 14 words inside one function, no change to Apple's shared library (which carries our own earlier edits already). The guard alone is not a repair. It could be added later as protection against another driver that answers "no" to `InitStreamModule`; it is not needed here and is not proposed now.

The patch (`tests/net/drvpatch/drvpatch.c`, descriptor `dp_ethdrv`): old words `9421ffc0 90610058 38600001 98610038 38820080 80a40000 28050000 4082000c 38c00000 98c10038 88610038 38210040 4e800020 00000000`; new words `7c0802a6 90010008 9421ffc0 80a20080 28050000 4082000c 4bfffee1 80a20080 3085ffff 7c642910 38210040 80010008 7c0803a6 4e800020` (save LR, frame, load `TOC[0x80]`, if zero `bl ValidateHardware`, reload, return "pointer set"). Output SHA-256 `0a4e0ffce9e265cfcf46bbc992412cecb8d47bf11772e43bea406d54e5dcca58`.

### 3.2 The goldenpatch operation `ethernet_pci_reopen`

- File: `:Hardware Support:EthernetPCIBuiltIn` (data fork). Input pin: size 56,080, SHA-256 `d9a9643e…af6f50`. Output pin: `0a4e0ffc…dcca58`.
- Words: 14 at code offsets `0x108`..`0x13C` (code section at container offset `0x6D0`).
- Refuses (`ch_die`, no write): wrong input hash ("not the known input; refusing the Ethernet driver reopen patch"); any old word different ("unexpected EthernetPCIBuiltIn bytes at code+0x…"); a result whose hash is not the output pin. A fork that already is the output is accepted unchanged (second run leaves the file as it is).
- Machines: written for every machine whose disk has the file (the file is identical on all three). Effect on `pm7500`: repairs. `pmg3dt` and `pm7100`: not loaded, or not needed, as far as the runs show (2.3); the patch does not change anything the 7100 driver does. It is in the network group (gate: not the Beige G3).
- In the operation table (`ch_stage4b_ops`) as part of the network group, gate "not the Beige G3"; promoted with B4 batch 22 on 2027-01-02.

### 3.3 Host tests (passed)

`tests/unit/test_goldenpatch_rsrc_guard.c`: `ethpci_wrong_hash`, `ethpci_wrong_context` (word 7), `ethpci_wrong_first`, `ethpci_wrong_last`, `ethpci_wrong_result` (all refused), `ethpci_twice`, `ethpci_patch_ok` (synthetic fork), `ethpci_real_ok` (the real driver from the 7500 disk gives exactly the output file, and a second run leaves it). `tests/net/drvpatch`: 810 checks (a small PowerPC interpreter runs the new `InitStreamModule` against the old and new states). All 583 goldenpatch tests pass.

### 3.4 Risks

- The new code calls `ValidateHardware` at an open, not only at the port scan: it re-initialises the hardware each time the private pointer is clear. If an open comes while the first is still in use the pointer is set and nothing is called. `STRONGLY SUPPORTED` by the ten-cycle run.
- Interrupt handler: see 2.5.

## 4. Verification Matrix

### 4.1 Live runs (scratch disks, 2026-12-25; one run per case; `task-exceptions` from the run's SUMMARY)

| run | disk | sequence | result |
|---|---|---|---|
| `net23ctl3`, `net23ctl4` | net23 | NetUp or NetDlpiC, then `StartupOpenTptATBC` | 1 exception each (crash) |
| `net24ctl6`, `ctl7`, `ctl9` | net24 | same, with log breaks | 1 exception each; `ctl9` shows result 1 then 0 |
| `net25ctl8` | untouched golden-based | `StartupOpenTptATBC` twice, no code of ours | 0 exceptions |
| `net25ctl3b`, `ctl4b` | `pm7100` | as ctl3, ctl4 | 0 exceptions |
| `net26u2` | driver patch | NetUp twice | second run completes, old seed used |
| `net26u10` | driver patch | NetUp10: ten on/off cycles | `RESULT DONE`, 0 exceptions |
| `net26c3`, `net26c4` | driver patch | ctl3, ctl4 sequences | 0 exceptions, `RESULT DONE` |
| `net26c3g`, `c4g` | guard only | ctl3, ctl4 sequences | 0 exceptions |
| `net26u2g` | guard only | NetUp twice | no crash; second open -3205; no `RESULT DONE` for the second run |
| `net47on`, `net47kill` | batch-21 disk, STOCK driver | the holder started twice in one boot | crash at the second start: HALT vector `0x0300`, PC `0x740409d4`, LR `0x7404198c`, the same cleanup function as above (`r4` = 0 here, the fault address was `0x35000535` before) |
| `net48cycb` (before) | batch-21 disk, STOCK driver (sha `d9a9643e1c7b`) | NetBackend: Connect, hold 3 s, Disconnect, five times | crash at the SECOND Connect: PC `0x740409d4`, LR `0x7404198c` (2026-12-26) |
| `net49cyc`, `net49eth`, `net49on`, `net49kill` (2026-12-26) | batch-21 disks with the repaired driver, hook InputDevices, seed file | five Connect/Disconnect rounds; boot with connect=ethernet; entropy runs | all PASS on pm7500 (VERIFIED live): the second open of the driver works in every round |
| `net48cyca` (after) | the same disk with the repaired driver (sha `0a4e0ffce9e2`, `ethernet_pci_reopen`) | the same five rounds | 5 of 5 rounds, no exception, 5 DHCP releases (2026-12-26) |
| `net48on`, `net48kill` | repaired driver | the holder started twice, and killed | no crash, TCP/IP ON at the second start, queue published twice |

### 4.2 Not run

A golden image with the operation; the Beige G3; real hardware.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line and README link added with this report. Chronology and status page are unchanged (no promotion).
- Next: promote the network batch, then run the ten-cycle on/off test on the promoted 7500 image.
- F-78 (the word at `OpenTransportLib` file offset 81148) is unchanged by this work.

## 6. Evidence Index

Logs: local run records (not in the repository). Patch library and tool: `tests/net/drvpatch/`. Operation: `tools/host/goldenpatch/stage4b.c` (`ethernet_pci_reopen`).

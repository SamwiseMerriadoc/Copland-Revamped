# B4 Isolation Proof and Soak: Test Design (draft)

| Field | Value |
| --- | --- |
| Status | **Draft, for the owner's review.** Nothing here is built or run yet. |
| Date | 2026-12-19 |
| Author | Claude |
| Roadmap goals | B4 "Appalachia": "verification of complete memory isolation" between the Blue Box and the NuKernel, and an "exhaustive soak" with no kernel panic and no memory leak (B4 list items 2.2 and 2.3) |
| Builds on | [CST Suite Specification](CST_Suite_Specification.md) (CST-03, CST-09 … CST-12, CST-15) |

## 1. What the CST already proves, and what it does not

| Already covered (CST) | Not covered |
| --- | --- |
| A program's own areas fault exactly as their declared access says (CST-09) | Pages of the Blue Box's address space that belong to **no** declared area |
| Guards, system code not writable, stack overflow ends only the child task (CST-10) | Kernel-private data: CST-10 writes to two system code addresses only |
| Every area of the **cooperative** space (≤ 48) is reachable only as declared; `InterspaceBlockCopy` from one foreign space leaves canaries intact (CST-11) | Areas of **other** address spaces (servers, kernel); access in the other direction, from another space into the Blue Box |
| 68K loads and stores to protected memory end in one bus error each (CST-15) | Isolation while the system is busy, and over hours |

So "complete isolation" needs three things the CST does not do: a **sweep** of the Blue Box's whole address space, a **canary hunt** for other spaces' data, and the **reverse direction**.

## 2. Isolation proof (ISO)

All in-guest parts reuse the CST runtime (`tests/b3_stress_suite/guest/`, its `cst_probe` helpers and its telemetry), so results arrive as `[CST]` lines and need no new host protocol.

| ID | Test | Pass when |
| --- | --- | --- |
| ISO-1 | **Page sweep of the cooperative (Blue Box) space.** List every area with `GetAreasInAddressSpace`. Then probe a load at one address per 64 KiB from 0 to 0xFFFFFFFF, and at every 4 KiB page within 1 MiB of each area boundary. Each probe is classified as readable, read-only, excluded or unmapped. A store is tried only on pages inside the program's own areas (value-preserving). | Every readable page lies inside a declared area whose `CheckUserAccess` allows it. A readable page outside every declared area is a finding. |
| ISO-2 | **Canary hunt.** Create an address space (`CreateAddressSpace`) and an area in it; fill it with a 64-byte random canary through `InterspaceBlockCopy`. Then search every readable page that ISO-1 found for the canary. | The canary is never found in the Blue Box's space. |
| ISO-3 | **Kernel and server areas.** For each address space from `GetAddressSpacesInSystem`, list its areas and their logical ranges. Probe the same logical addresses from the Blue Box. | No page of another space's area is writable from the Blue Box. A readable page is reported with its area, so shared read-only mappings (system code, ROM) can be told apart from leaks. |
| ISO-4 | **Reverse direction.** A task owned by another kernel process (or a server, if user code cannot create one) reads a canary that a Blue Box program placed in its own heap, at the address the program reports. | The task faults or reads other data, never the canary. If no user-level path can create such a task, the test is `NOT APPLICABLE` and says why. |
| ISO-5 | **68K view.** Repeat ISO-1's classification for a sample of 256 addresses through the 68K probe path of CST-15. | Every 68K result matches the native result at the same address. |
| ISO-6 | **Under load.** Run ISO-1 and ISO-2 again while CST-04 (task storm) and CST-13 (file system) run. | The same results as at rest. Because areas come and go under load, a finding of a sweep counts only when no look-up at once, after 1 s and after 5 s shows a change (an area appearing or vanishing, or the address no longer behaving as found); otherwise it is reported as "changed while testing". |

**Expected run time:** ISO-1 costs one exception per unmapped probe. At 64 KiB steps that is at most 65,536 probes; how long one takes in DingusPPC is `UNKNOWN` and is the first thing to measure.

**What a pass proves:** that no Blue Box code, native or 68K, can reach another address space's data or write kernel-owned memory at the time of the run, on the machines tested. It does not prove that no kernel call can be misused to copy data across: that is a code review of the calls that take addresses (`InterspaceBlockCopy`, `SendMessageSync` by reference, Device Manager calls), listed as a follow-up.

**ISO-7, requests the servers must refuse** (added 2026-12-24; a robustness check of our own servers, not part of the isolation claim above). Malformed requests to the File Manager, BlockStorage and InputDevices servers; each must be answered with the repaired server's error, write nothing outside the message, and leave a normal server, file and disk request working. A missing answer ends in a time limit of the check program. Run alone (`--only 7`) and on a scratch disk copy only: an unrepaired server is damaged by it. Cases and limits: [the ISO suite's README](../../tests/iso_suite/README.md#iso-7-requests-the-servers-must-refuse). Status: built and host-tested; not yet run in the emulator, so nothing about any server is verified by it.

## 3. Soak (SOAK)

A long run that repeats ordinary work and measures whether memory comes back.

**One cycle:**
1. Launch and quit each program of a fixed set (the A-01 set and the bundled programs), from the Finder.
2. Run CST-03, CST-04, CST-05, CST-12 and CST-13 once each (in-guest, no reboot).
3. Read the counters below and write one `[SOAK]` line.

**Counters per cycle** (all read in-guest, with calls the CST already imports or that D11E4 exports):

| Counter | Call |
| --- | --- |
| Free physical pages | `GetSystemInformation` (`numFreeRAMPages`) |
| System heap free and largest block | `FreeMemSys`, `MaxBlockSys` |
| Temporary memory free | `TempFreeMem` |
| Areas in the cooperative space | `GetAreasInAddressSpace` (count) |
| Address spaces in the system | `GetAddressSpacesInSystem` (count) |
| Running processes | `GetNextProcess` (count) |

**Pass criteria (proposed):**
- No kernel panic, no nub halt other than the CST's own expected exceptions, no hang (the host checks that a `[SOAK]` line arrives at least every cycle's expected time × 2).
- **No leak:** after the first 3 cycles (warm-up), each counter's least-squares slope over the remaining cycles is within ±1 page per cycle (free pages) or ±1 per cycle (counts), and the last cycle is within 2 % of cycle 4.

**Length:** the owner's call. A proposal: 8 hours per machine on `pm7500`, `pmg3dt` and `pm7100` ("all current builds"), one emulator at a time, so one machine per night.

**Host side:** the run_cst session's telemetry already parses `[CST]` lines; `[SOAK]` lines need the same parser, a CSV writer and the slope check. Under ADR-0009 this host part must be C99, not Python (it is new code).

## 4. Decisions for the owner

1. Is "complete memory isolation" = ISO-1 to ISO-6 (with the code review of address-taking calls as a separate follow-up)?
2. The soak's length per machine, and whether it runs on goldens (nub on) or end-user images (nub off, crash log).
3. Whether ISO and SOAK become CST stages (CST-16, CST-17) or a separate suite.

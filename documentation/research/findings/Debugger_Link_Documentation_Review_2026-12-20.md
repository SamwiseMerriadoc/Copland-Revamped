# The Debugger Link: What Every Available Source Says (Review, 2026-12-20)

| Field | Value |
| --- | --- |
| Date | 2026-12-20 |
| Author | Claude (Opus), with three read-only research passes |
| Asked by | Owner, 2026-12-20: check all available documentation on the debugging protocol, including the older releases added that day |
| Scope | The two-machine link between the target's Low-Level Nub (LLNub) and the host debugger (Power Mac Debugger), and the OS debugger services that feed it |
| Sources | (1) the project's own record; (2) Apple's documents already held (`assets/reference/`: Bitsavers D9/D11E4 texts, D11E4 headers, the PCI driver and runtime-architecture books) and the D11E4 release folder; (3) the D9 "Tools Edition" CD and D7E1 ([survey](Copland_Other_Releases_Survey_2026-12-20.md)). "8.0b5" is Mac OS 8 and was skipped |
| Rule | Apple material stays local (`build/other_releases/`, git-ignored). Only names, sizes and hashes are given here |

## 1. Short answer

**No Apple document describes the wire protocol.** Not the D9 or D11E4 documents, not the 1994 NuKernel specification, not the D9 CD. What they give is the physical setup, the user-level behaviour and the kernel's debugger-services interface. Packet layouts and opcode numbers exist only inside the binaries: the host (Power Mac Debugger) and the kernel's nub. The project's [host-protocol note](Power_Mac_Debugger_2.1d13_Host_Protocol.md), read from 2.1d13, remains the only protocol description.

The older releases do add something new and useful: **the D9 debug kernel keeps the nub's own function names, with their parameter types**, and the 2.1d8 host keeps the names of its transport-layer errors. These can close several of the project's open questions (§4).

## 2. What each body of sources gives

| Source | Gives | Does not give |
| --- | --- | --- |
| Project record (findings, CST specification, `tllnub.c`, the Python harness) | Framing (`BD BD`, header and data checksums, `BD 9D` stuffing), the 11 notification types 0x03e8…0x045a, the host's request opcodes, the transaction rule (ACK = type 2, NAK = type 1, ACK each sequence number once), Continue/propagate/decline replies, the no-host freeze, the debugger-free modes, the crash log | Serial speed and wiring; four host opcodes (`UNKNOWN`); how the 0x044d fields line up (`HYPOTHESIS`) |
| Apple's D11E4 documents held (install notes, release notes, *Microkernel and Core System Services* ch. 11 "Debugger Services", `DebuggerSupport.h`) | Two machines, serial cable, target modem port, host modem or printer port, debugger 2.1d13 in "Remote Host" mode; `.xSYM` symbols; hotkeys (Option at boot, Cmd-Shift-6, Cmd-Shift-7 for MacsBug, Cmd-Power for the kernel); the `DS*` interface (one registered debugger, exceptions delivered by a blocking wait, resumed with a status that can propagate, a second notification if still unhandled, no notification for kernel tasks); `seNoDB` −8; trap numbers A9FF/ABFF; "no reliable way" to run without a debugger in D11E4 | Any wire detail |
| D9 CD documents ("Installing and working with Copland", "Developing with Copland", release notes) | The same setup for D9 (debugger 2.0 or later, nubs built in, "Stop for DebugStrs"), benign asserts are expected, bug reports should attach a stack crawl and the `tasks` extension's output | Any wire detail |
| D9 CD binaries and D7E1 | See §3 | — |

The five D9 OS documents on the CD have the same text as the Bitsavers copies held (word counts equal or within 16 words), so they were not re-read.

## 3. New facts from the older releases (checked by Claude unless marked)

1. **The nub's names in D9.** The D9 debug `Kernel` (427,712 B, data fork SHA-256 `0ea2e4a9…`) keeps its traceback names: about 200 nub-related functions, 45 of them methods of `TLLNub` (`VERIFIED`, `tb_names.py`). Classes: `TLLNub`, `TNubClient`, `TNubPacket`, `TPacket`, `LLNubIOPrimitives`, `NubRetryParams`. The mangled names carry parameter types, for example:
   - `TaskHalted` (the 0x044d notification): a 16-bit value, an exception type, a second value of the same type, a 32-bit value, an opaque reference, a target process ID and a callback. This is the list the 0x044d record is built from, which bears on the field-alignment question of the host-protocol note.
   - `ConnectToHost` takes a `TargetSystemInfo`; `SendACK` takes a 16-bit and a signed 16-bit value; `WaitForByte` takes a 16-bit value (a timeout?); `PacketCheck`, `DoNubTransaction`, `GenerateSequenceNumber`, `ComputeHeaderCheckSum`, `ComputeDataCheckSum`.
   - Command handlers by name: `SystemInfo`, `ListNubExtensions`, `RunNubExtension`, `ListProcesses`, `ListProcessTasks`, `ReadMemory`, `WriteMemory`, `ReadRegisters`, `WriteRegisters`, `SearchMemory`, `SetTaskBreak`, `SetTeamBreak`, `BreakOnDataAccess`, `Step`, `Continue`, `Suspend`, `Resume`, `KillTask`, `KillTeam`, `LaunchAppProcess`, `ExecuteCodeFromHost`, `SwitchDebuggers`, `Escape`, `FindSymbolForAddress`, `FindAddressForSymbol`, `ListExportedSymbols` and their "multiple-item" forms.
   - The driver layer: `LLNubDriver_Open`, `_ISRInit`, `_SendBytes`, `_ReceiveByte`, `_WaitForByte`, `_SendBreak`, `_BreakPending`, plus `ConfigureSCC` and `ConfigureLowLevelNub` (reader's report).
2. **Two unreconciled message types explained.** The project's early telemetry recorded types 0x03f2 (marked `SystemInfo`) and 0x03f3 (with the text `TASKS`) that are not in the host's notification list ([Alpha master document](Copland_Alpha_Master_Document_FINAL.md) lines 340 and 345). D9's `TLLNub` has `SystemInfo` and `ListNubExtensions`, and `TASKS` is the name of a debugger extension in D7E1's `DbgExt` folder. So these are most likely replies to host requests, not notifications (`STRONGLY SUPPORTED` by the names; later the same day `VERIFIED`: `SystemInfo` replies with type 1010 and `ListNubExtensions` with 1011, see [the D9 kernel note](LLNub_Protocol_From_D9_Kernel_2026-12-20.md) §2).
3. **The host's transport layer, by name** (Power Mac Debugger 2.1d8, `VERIFIED` with `strings`): errors `kPacketCorrupt`, `kTooManyNAKS`, `kUnexpectedSequence`, `kUnexpectedPacketType`, `kTimedOut`, `kOtherSideTooOld`, `kThisSideTooOld`, `kSmallPacketSize`, and the classes `THostClient`/`THostPacket` built with `HostRetryParams`. 2.1d13 strips most of these names. They agree with the project's model (NAK = type 1, sequence checks, retries).
4. **Serial speed.** 2.1d8's resources offer the serial nub at 14.4 Kb or 57.6 Kb (two menu texts, `VERIFIED`; the slower rate is for the Macintosh IIfx and slower machines, and the texts say the target's nub setting must be changed to match). The reader reports the same texts in 2.1d13, and a comparison with 19,200 in D9's `ConfigureSCC` (not checked). D11E4's nub defaults to 57,600 baud ([LLNub_Protocol_From_D9_Kernel_2026-12-20.md](LLNub_Protocol_From_D9_Kernel_2026-12-20.md) §6); the emulator does not care.
5. **2.1d8's release notes** (a Word file, read with `strings`): 2.1d7 existed mainly for Copland; always restart after switching the low-level nub on or off; with the low-level nub, breakpoints are not cleared unless the program is stopped; Propagate Exception misbehaves with the "DebugServices" nub (the older high-level nub, not Copland's).
6. **"No Debugger" builds.** D9's no-debugger `Debugger` library has the same four exports as the debug one, but it is a separate, smaller build (code 7,750 → 4,158 B, nearly every word different) with no trap instruction (`VERIFIED`). A reader's claim that it is the debug library with its trap replaced by `nop` is `DISPROVEN`. D7E1's "Debugger NOOP" empties the DebugStr family but keeps a trap in `Debugger()` (reader's report).
7. **History of the debugger services** (reader's report): D7E1's kernel has no `DS*` calls; D9 adds registration, memory read/write and task state; D11E4 adds `DSAccessMemory` and data breakpoints (the D9 `DebuggerSupport.h` lacks `DSSetDataBreakpoint`, `VERIFIED` by the reader's header comparison). D9's `Debugger` library uses one trap form (`tw 28`); D11E4's adds `tw 20` (10 of 13 sites).
8. **MacsBug for Copland** is stock MacsBug 6.5.2 (identical data fork); everything Copland-specific is in the `MaxsBug` library (reader's report). D9's read-me: MacsBug debugs emulated 68K code only.
9. **Debugger extensions.** `DbgExt` holds small code fragments the nub loads ("Loading debugger extensions from DbgExt folder") and the host runs with `RunNubExtension`; they call the kernel's `dcmd*` exports. D9's `Kernel` and D11E4's `KernelCore` export the same 13 (`VERIFIED`, `pefdump`); a reader's report of two extra memory calls in D9 is `DISPROVEN`. D7E1: `CHECKPOOL`, `MSR`, `SC`, `TASKS`; D9: `RMCDUMP`, `SNSCONSUMERS`, `SNSDISTRIBUTORS`, `TTRACEDUMP`; D11E4: `DumpLog`.

## 4. Open questions these sources can close, and how

| Open question (project record) | Lead |
| --- | --- |
| How the 0x044d record's fields line up (`HYPOTHESIS`) | The parameter list of D9's `TaskHalted`, then the same function in D11E4's `KernelCore` |
| Four host request opcodes decided at run time (`UNKNOWN`) | Match D9's named handlers to the opcode switch in `LLNubMain` |
| 0x03f2 / 0x03f3 in early telemetry | §3.2: `SystemInfo` and `ListNubExtensions` replies |
| `NubRetryParams` values; the `WaitForByte` timeout | D9's named constructor and `WaitForByte`; relevant to the no-host freeze (Study C) |
| Serial speed of D11E4's nub | `ConfigureSCC` in D9 and D11E4 |

## 5. Corrections found in our own documents

- **Rule 14** (`AGENTS.md`) still lists `0x044c` with the fatal exceptions; the host-protocol note established that `0x044c` is TaskCreated, not a fault. The rule's wording is the owner's to change.
- The host-protocol note does not cover the transport layer (§3.3) or the speed choice (§3.4).
- The 2026-12-18 Study C addendum's header says "Adopted" while its §8 still lists a condition as waiting; its §10 checksum for `DebuggerSwitch.pef` was superseded by the crash-log build (reader's report).

## 6. Use for the project

The D9 debug kernel is the best key to the nub that exists: named, typed, and an earlier build of the same code. Dissecting `TaskHalted`, `LLNubMain` and `ConfigureSCC` there, then matching them in D11E4's `KernelCore`, is the way to finish the host-protocol note. That is desk work and needs no emulator. **Done the same day:** [LLNub_Protocol_From_D9_Kernel_2026-12-20.md](LLNub_Protocol_From_D9_Kernel_2026-12-20.md) answers every row of §4 except the nub's own exception-type numbering. The serial speed is 57,600 baud, and 0x03f2/0x03f3 are verified replies.

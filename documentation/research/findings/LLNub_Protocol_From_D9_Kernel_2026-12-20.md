# The Low-Level Nub Protocol, Read from D9's Named Kernel (2026-12-20)

* **Document ID:** RES-LLNUB-D9-2026-12-20
* **Date:** 2026-12-20
* **Subject:** The target side of the debugger link, read from Copland D9's debug kernel, whose traceback tables still name every nub function, and checked against D11E4's `KernelCore` and live captures.
* **Status:** Record. Answers the open protocol questions of [Power_Mac_Debugger_2.1d13_Host_Protocol.md](Power_Mac_Debugger_2.1d13_Host_Protocol.md) and §4 of [Debugger_Link_Documentation_Review_2026-12-20.md](Debugger_Link_Documentation_Review_2026-12-20.md).
* **Classification legend:** VERIFIED / STRONGLY SUPPORTED / HYPOTHESIS / UNKNOWN / DISPROVEN.

## 1. Binaries

| Binary | Source | Data fork SHA-256 | Notes |
| --- | --- | --- | --- |
| D9 debug `Kernel` | D9 Tools Edition CD, `:Copland Software:Debug Version:Boot Volume:System Folder:ModernOS:Kernel` (427,712 B, Oct 1995) | `0ea2e4a9dd6b744300b5583acc60dabf99cb12eb19e2362ec18273362e9f9b9e` | 1,231 traceback names; code section at file `+0x1300`, 416,904 B; data section 58,272 B unpacked |
| D11E4 `KernelCore` | the project's extraction, `build/ghidra/bin/KernelCore.pef` | `8181a09947a4855cdd8254f39d35e576ada3b3d36e03d2222c48fca14ab80f9d` | names stripped from the nub |

Offsets below are D9 code-section offsets (Ghidra address = `0x10000000` + offset) unless marked D11E4. Both binaries stay local (`build/`); only names, offsets and short instruction excerpts appear here.

## 2. Packet layout on the target side

`TPacket` reserves 6 bytes for the frame header (`hck`, `dck`, `dlen`; `ResetDataOffset`, `0x49fac`, stores 6). Two kinds of packet build on it (**VERIFIED**, `Reinitialize__12TDebugPacketFv` `0x480ac` sets the data offset to 10, `Reinitialize__12TReplyPacketFv` `0x4cbdc` to 12):

| Kind | Used for | Payload (after the 6-byte header) |
| --- | --- | --- |
| Request (`TDebugPacket`, `TRequestPacket`) | host → target commands | `seq(2) type(2)` body |
| Reply (`TReplyPacket`) | every target → host packet: notifications and replies | `seq(2) type(2) result(2)` body |

`TReplyPacket::SetupPacket(type, result, format, …)` (`0x4ca2c`) writes the type (`SetPacketType`, packet offset 8), the **result word** (`SetResult`, packet offset 10) and then the body through `PutArgs` with a format string in the host's own field codes (`W` 2, `L` 4, `{LLD}` 16, `T` text, `F` a block written by a callback). The result word was not in the project's model before; it explains why the target's bodies start two bytes later than the host's requests (**VERIFIED**).

The nub's format strings sit together (D9 code `0x64520`; D11E4 data section `0xde40`, same strings, one extra `LL`). Each sending function, with its type (**VERIFIED**, `li r4,<type>` before `bl SetupPacket` in each):

| Type | Hex | Sender | Body format |
| --- | --- | --- | --- |
| 1000 | `0x03e8` | `ConnectToHost` | `LLWW{LLLLLLLL}` |
| 1100 | `0x044c` | `TaskCreated` | `L{LLD}WWF` |
| 1101 | `0x044d` | `TaskHalted` | `WWLL{LLD}WWF` |
| 1102 | `0x044e` | `TaskTerminated` | `L{LLD}` |
| 1103 | `0x044f` | `ProcessDied` | `{LLD}` |
| 1104 | `0x0450` | `LoaderEvent` | `{LLD}W` |
| 1105 | `0x0451` | `VPrintfMsg` | `L{LLD}T` |
| 1110 | `0x0456` | `NubReturned` | `LL` |
| 1111 | `0x0457` | `GenericNotify` | `LLLL` |
| 4 | — | `SendVersion` | `LL` |
| 1010 | `0x03f2` | `SystemInfo` reply | — |
| 1011 | `0x03f3` | `ListNubExtensions` reply | — |
| 1200, 1400, 1402, 1403, 1404, 1408 | — | replies of `ListProcessTasks`, `CurrentProcess`, `ListProcesses`, `ListLibNames`, `ListContainers`, `ListExportedSymbols` | — |
| (run time) | — | `SetupMultipleItemReply` for the multi-part lists | `LWLL` |

Consequences:

* **0x0451 text at byte 26** follows from `L{LLD}T`: 6 (seq, type, result) + 4 + 16 = 26. The harness's reading is right (**VERIFIED**).
* **0x03f2 and 0x03f3** in the Alpha-era telemetry ([Copland_Alpha_Master_Document_FINAL.md](Copland_Alpha_Master_Document_FINAL.md) lines 340, 345) are the replies to the host's `SystemInfo` (400) and `ListNubExtensions` (401) requests, not notifications (**VERIFIED** in D9; the review's "most likely" is now settled).
* Type 1111 `GenericNotify` is not in the host's dispatch list ([host note](Power_Mac_Debugger_2.1d13_Host_Protocol.md) §4); 2.1d13 would show its "unknown packet" alert. The project has never captured one (**VERIFIED**, D9 only; D11E4 not checked).

## 3. The 0x044d (TaskHalted) record

`TaskHalted` (`0x447a4`) passes its arguments straight into `WWLL{LLD}WWF`, and its only direct caller, `ReportLLException` (`0x334d4`, call at `0x336d8`), fills them (**VERIFIED**, D9 disassembly):

| Payload bytes | Field | Filled with |
| --- | --- | --- |
| 0–1 | seq | — |
| 2–3 | type | `0x044d` |
| 4–5 | result | 0 |
| 6–7 | `W` | the nub's exception type (its own numbering, see below) |
| 8–9 | `W` | the PowerPC exception vector (`0x300` data access, `0x400` instruction access, …) |
| 10–13 | `L` | `GetLLExcElapsedTime()` |
| 14–17 | `L` | a nub global (0 in every capture) |
| 18–33 | `{LLD}` | the `TargetProcessID` |
| 34–35 | `W` | 0 (constant) |
| 36–37 | `W` | 36 (constant) |
| 38– | `F` | a block written by a callback (148 bytes in captures: the register set, **HYPOTHESIS**) |

**Live check (VERIFIED).** Three 0x044d frames from WS-R run `20261220_091713_cst_pm7500_only_1_2_3` (`result.json`, `raw_hex`) decode exactly: 186 bytes each, result 0, vector `0x300` for the kernel's "kStackOverflowException (0x300, data access)" and `0x400` for the following unresolvable page fault, the two constants 0 and 36, and the elapsed-time field 391 and 38. The D11E4 format string is the same byte for byte, so the layout holds for D11E4 (**VERIFIED** for the format; the constants by the live frames).

**Correction to the harness.** `decode_044d_exception` (`tests/b2s_stress_env/copland_stress_env.py` lines 163–177) reads `hdr_word0` at bytes 4–7 (really the result word plus the nub's exception type), `exc_vector` at 8–9 (right) and `sub_code` at 10–13 (really the elapsed time). No verdict depends on these fields (**STRONGLY SUPPORTED**: the classifiers key on the packet type). The field names should change when that code is next touched or ported (ADR-0009).

**Open.** The nub's exception type was 16 in all three frames (a stack overflow and an unresolvable page fault). It is not D11E4's `MachineExceptions.h` numbering, where 16 is `kTaskCreationException`. `ReportLLException` treats type 3 as a debug string (sends `PrintfMsg`), 6 as `GenericNotify` and 4 as a separate message; every other type becomes 0x044d. The exception path reaches `ReportLLException` indirectly, and its numbering is **UNKNOWN**.

## 4. Opcodes: the whole table, with handler names

`TNubClient::HandlePacket` (`0x42e68`) switches on the request type through jump tables (at `0x64520`+124, +200, …) to virtual calls on the `TLLNub` object (vtable at D9 data `0x4ab0`, installed by `__ct__6TLLNub`). Resolved through that table (**VERIFIED**, D9):

| Opcodes | Handlers |
| --- | --- |
| 100–112 | 100 `ListProcessTasks`, 101 `TaskInfo`, 102 `ReadRegisters`, 103 `WriteRegisters`, 104 `Step`, 105 `Continue`, 106 `SetTaskBreak`, 107 `ClearTaskBreak`, 108 `ClearAllTaskBreaks`, 109 `Suspend`, 110 `Resume`, 111 `KillTask`, 112 `ListMProcessTasks` |
| 201–210 | 201 `ReadMemory`, 202 (none: default action), 203 `SearchMemory`, 204 `WriteMemory`, 205 `SetTeamBreak`, 206 `ClearTeamBreak`, 207 `ClearAllTeamBreaks`, 208 `KillTeam`, 209 `BreakOnDataAccess`, 210 `FindEmbeddedSymbol` |
| 300–318 | 300 `CurrentProcess`, 301 `FindProcessForFile`, 302 `FindFileForProcess`, 303 `ListProcesses`, 304 `ListLibNames`, 305 `ListContainers`, 306 `FindSectionInfo`, 307 `SetLoaderEventNotification`, 308 `LaunchAppProcess`, 309 `ExecuteCodeFromHost`, 310 `FindAddressForSymbol`, 311 `FindSymbolForAddress`, 312 `ListExportedSymbols`, 313 `ListMProcesses`, 314 `ListMLibNames`, 315 `ListMContainers`, 316 `ListMSections`, 317 `ListMExportedSymbols`, 318 `ResetStateForProcess` |
| 400–408 | 400 `SystemInfo`, 401 `ListNubExtensions`, 402 `RunNubExtension`, 403 `SwitchDebuggers`, 404 `ResetNub`, 405 `Escape`, 406–407 (none), 408 `ListMNubExtensions` |

Every opcode the host note lists matches its handler here (for example 101 `TaskInfo` ↔ `TTask::InitTaskInfo`, 210 `FindEmbeddedSymbol` ↔ `GetEmbeddedSymbol`, 404 `ResetNub` ↔ `ResetNubConnection`). D9 lacks 211, 319 and 320, which the D11E4-era host uses (`GetSOMClassInfo`, `ConfigureHost`, `RequestLanguageExceptions`): added after D9 (**STRONGLY SUPPORTED**). The host note's 403 (`WLL`, from a `TTask::Continue` path) is `SwitchDebuggers` on the target, as the CST specification's KernelCore map also says.

**The four host requests with a run-time opcode** (host note §3, "UNKNOWN") are the multi-part list requests. Each `ListM…` handler reads its request with one of four `GetMultipleItemRequest` versions and answers with `SendMultipleItemReply` (`LWLL`) (**VERIFIED** on the target; the host side by the identical formats, **STRONGLY SUPPORTED**):

| Host format | Opcodes |
| --- | --- |
| `WL` | 313 `ListMProcesses`, 314 `ListMLibNames`, 408 `ListMNubExtensions` |
| `{LLD}WL` | 112 `ListMProcessTasks` |
| `{LLD}LWL` | 315 `ListMContainers` |
| `{LLD}{LLL{{WLP64}L}}WL` | 316 `ListMSections`, 317 `ListMExportedSymbols` |

## 5. Transactions, retries and timeouts

`TNubPacket::DoNubTransaction` (`0x49450`) sends a packet and waits for its ACK. Its errors (**VERIFIED**, constants in the code; names from Power Mac Debugger 2.1d8's strings, matched by meaning, **STRONGLY SUPPORTED**):

| Code | When | 2.1d8 name |
| --- | --- | --- |
| −27123 | one wait timed out (then retried) | `kTimedOut` |
| −27124 | one packet failed its checks (then retried) | `kPacketCorrupt` |
| −27127 | more corrupt packets than the limit | `kTooManyCorruptNubRetries` |
| −27128 | more timeouts than the limit | — |
| −27129 | more NAKs (type 1) than the limit | `kTooManyNAKS` |
| −27130 | the reply's sequence number is not the request's | `kUnexpectedSequence` |
| −27139 | the reply's type is not 2 (ACK) | `kUnexpectedPacketType` |

This names the two codes the project already relies on: a duplicate ACK fails the *next* transaction with −27130 (the ACK-once rule), and the harness's legacy "decline" reply works by provoking −27139.

**Retry parameters (VERIFIED).** `NubRetryParams` is a static 12-byte structure (D9 data `0x4dc0`: `0008 0008 0008 ea60 01f4 0000`), copied into each packet at +1616 by `TNubPacket`'s constructor (`lswi`/`stswi` at `0x49d38`):

| Field | Value | Used by |
| --- | --- | --- |
| +1616 | 8 | NAK limit (`DoNubTransaction`) |
| +1618 | 8 | corrupt-packet limit (`DoNubTransaction`, `WaitForRequest`) |
| +1620 | 8 | timeout limit (`DoNubTransaction`, `WaitForRequest`) |
| +1622 | 60,000 | wait for a host request (`WaitForRequest`) |
| +1624 | 500 | wait for an ACK (`DoNubTransaction`) |

The waits are counted by `GetMsecs` (milliseconds, by its name: **STRONGLY SUPPORTED**), so 500 ms and 60 s. **But they never apply:** `LLNubDriver_WaitForByte` (`0x5475c`) checks a deadline only when a timeout flag is set, and the only write to that flag in the whole kernel is `ConfigureSCC` storing 0 (`0x542b4`) (**VERIFIED**, D9). Study C found the same in D11E4. So both releases wait forever for the host: the freeze with no host connected is by design, not a D11E4 regression.

## 6. Serial settings

`ConfigureSCC` (`0x54298`) writes 17 register pairs from a table to the Z85C30 serial chip. The table is identical in D11E4 (data `0xf348`) (**VERIFIED**):

| Register | Value | Meaning |
| --- | --- | --- |
| WR9 | `0x80` (channel A), or `0x40` (channel B) if a flag is set | reset of the channel used: A is the modem port, B the printer port |
| WR4 | `0x44` | ×16 clock, 1 stop bit, no parity |
| WR3 / WR5 | `0xc1` / `0xea` | 8-bit receive and transmit, DTR and RTS on |
| WR11 / WR14 | `0x50` / `0x01` | both clocks from the baud generator, which runs from the RTxC pin |
| WR12 / WR13 | `0x00`, or `0x04` when the speed variable equals 19,200 / `0x00` | time constant |

The speed variable defaults to `0xe100` = **57,600** in both D9 (data `0x6b80`) and D11E4 (data `0xe178`, read through the TOC at `−1700`) (**VERIFIED**). With the usual 3.6864 MHz RTxC clock, time constant 0 gives 3,686,400 / (2 × 16 × 2) = **57,600 baud**, and 4 gives 19,200 (**STRONGLY SUPPORTED**; the clock is the standard one, not read from these machines' ROMs). So the D11E4 nub runs at **57,600 baud, 8N1, on the modem port** unless reconfigured. This settles the speed question for real hardware; the emulator ignores it.

## 7. What changes in the project's record

1. Host note §3: the four run-time opcodes are known (§4 above). Host note §4: the 0x044d alignment is settled (§3 above). Both carry a "resolved" pointer to this note.
2. The harness's 0x044d field names are wrong in two places (§3). No verdict changes.
3. The no-host freeze is the nub's design in D9 and D11E4 alike (§5).
4. Still open: the nub's exception-type numbering (§3), the `F` block's layout, the units of `GetLLExcElapsedTime`, and whether 2.1d13 handles type 1111.

## 8. Method

Traceback names: `.claude/skills/pef-analysis/scripts/tb_names.py`; a Ghidra project was seeded with `tb_seed.py` (1,231 names, log `build/ghidra/logs/d9_kernel_seed.log`). Sections unpacked with `build/Release/tools/host/pefdump --section-image`; disassembly with `powerpc64-linux-gnu-objdump -b binary -m powerpc -EB`; jump tables and vtable entries resolved with one-off `python3 -I` scripts in the session's scratch folder. The CD image was mounted read-only with hfsutils under a separate home folder and unmounted afterwards. Nothing was run from the archives.

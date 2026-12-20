# Power Mac Debugger 2.1d13: Host Side of the D11E4 Nub Protocol

* **Document ID:** RES-PMD-2026-11-30
* **Date:** 2026-11-30
* **Subject:** `Power Mac Debugger 2.1d13` (APPL/`R2Db`), from the owner's D11E4 CD folder:
  `Apple Mac OS 8.0 (''Copland'' 8.0.D11E4)/Copland D11E4/`. This is outside the repo and is Apple-copyrighted. Do not commit it.
* **Status:** Ingested. All method names below come from the binary's own traceback tables.
* **Classification legend:** VERIFIED / STRONGLY SUPPORTED / HYPOTHESIS / UNKNOWN / DISPROVEN.

## 1. Identity

| Item | Value | Class |
| --- | --- | --- |
| Data fork | 2 163 880 B, PowerPC PEF (`Joy!peffpwpc`), SHA-256 `dbab4037c6dd…` | **VERIFIED**: equals the compendium Vol 14 item 29 manifest |
| Resource fork | AppleDouble `.rsrc`, 2 023 536 B fork: 116 `CODE` segments (68K) + `_68K` + `cfrg` → a fat application | **VERIFIED** |
| Framework | MacApp (`TApplication`, `TCommand`, …), project path `HD_SRC:MPW19:proj:LenoPPC:` | **VERIFIED** (strings) |
| Code | 1 974 248 B code section, 7 712 named functions (traceback tables) plus one unnamed 36 552 B region at code `0x126724–0x12f5ec` | **VERIFIED** |

The unnamed region is the host-side **nub protocol library**. Every `TNub` method calls into it.

## 2. Wire marshalling (`0x12c0c0`, `0x12d3c8`, `0x12f140`, `0x12f4d4`)

Each request is built by `0x12f4d4(conn, opcode, fmt, …)`. Replies are parsed by `0x12f140(conn, out, fmt, …)`. Field widths, taken from the size routine at `0x12c154` (**VERIFIED**):

| Code | Bytes | | Code | Bytes |
| --- | --- | --- | --- | --- |
| `W` | 2 | | `Q` | 16 |
| `L` | 4 | | `B<n>`, `P<n>` | n (decimal count follows) |
| `D` | 8 | | `{…}` | group (struct) |
| `E` | 12 | | `T`, `X` | variable (encoder only) |

`{LLD}` is the 16-byte `TargetProcessID`.

## 3. Host → target requests (opcode, request format, reply format, caller)

All **VERIFIED** (immediate opcode and TOC-resolved format string at each build site):

| Op | Request | Reply | Called from |
| --- | --- | --- | --- |
| 3 | — | `LL` | `TNub::Connect` |
| 101 | `L{LLD}` | `{LLLLLWWWW}` | `TTask::InitTaskInfo`, `TProcess::TargetProcess` |
| 102 | (runtime) | (runtime) | `TTask::GetRegister(s)` |
| 103 | (runtime) | — | `TTask::SetRegister(s)` |
| 104 | `L{LLD}WLL` | — | `TNub::Step` |
| **105** | **`L{LLD}W`** | — | **`TNub::Continue`** |
| 106 / 107 | `L{LLD}L` | — | `TTask::Add/RemoveBreakPoint` |
| 109 / 110 | `L{LLD}W` | — | `TDebuggerState::DoSelectionSpecificControlMenuCommand` |
| 111 | `L{LLD}` | — | `TTask::Kill` |
| 201 | `{LLD}LWW` | `X` | `TNub::ReadMem` |
| 203 | `{LLD}LLWB` | `L` | `TProcess::SearchMemory` |
| 204 | `{LLD}LWWB` | — | `TNub::WriteMem` |
| 205 / 206 | `{LLD}L` | — | `TProcess::Add/RemoveBreakPoint` |
| 208 | `{LLD}` | — | `TProcess::Kill` |
| 209 | `{LLD}LWWL` | — | `TProcess::BreakOnDataAccess` |
| 210 / 211 | `{LLD}LW` / `{LLD}LL` | `LLT` / `LLLTT` | `GetEmbeddedSymbol` / `GetSOMClassInfo` |
| 300 | — | `{LLD}` | `HandleNubReturnedEvent` |
| 302 | `{LLD}` | `{{WLP64}L}` | `TProcess::IProcess` |
| 303 | `L` | `L{LLD}TL` | `HandleInitialConnectionAttempt` |
| 305 / 306 | container map/unmap | … | `TProcess::RemoveInstances`, `MapContainerToCodeAndData` |
| 307 | `{LLD}W` | — | `SetProcessLoadEventNotification` |
| 308 | `{{WLP64}L}` | — | `TLaunchApp…::DoIt` |
| 309 | `L{LLD}WBWB` | `L` | `TTask::ExecuteCode` |
| 310 / 311 / 312 | symbol lookups | `{LWP64}` … | `TProcess::GetAddressForSymbol` / `GetSymbolForAddress` / `GetExportedSymbols` |
| 318 | `{LLD}` | — | `TNub::ResetProcessState` |
| 319 | `W` | — | `ConfigureHost` |
| 320 | `L{LLD}W` | — | `TNub::RequestLanguageExceptions` |
| 400 | `W` | `L` | `GetTargetSystemInfo` |
| 401 | `L` | `LT` | `TProcessDocument::GetDCMDList` |
| 402 | `L{LLD}TTLL` | — | `TNub::RunNubExtension` |
| 403 | `WLL` | — | `TTask::Continue` (one `ProcessControl` path) |
| 404 | — | — | `HandleInitialConnectionAttempt`, `ResetNubConnection` |
| 500–503 | `WWX`/`WW`/`WW`/`WWX` | — / — / `WX` / `WX` | `TASP::Configure/Enable/Disable/GetConfiguration/GetReport` |

Four further build sites take their opcode at run time (formats `WL`, `{LLD}WL`, `{LLD}{LLL{{WLP64}L}}WL`, `{LLD}LWL`; reply `LWLL`). Their opcodes are **UNKNOWN**. *Resolved 2026-12-20:* they are the multi-part list requests 112, 313–317 and 408 ([LLNub_Protocol_From_D9_Kernel_2026-12-20.md](LLNub_Protocol_From_D9_Kernel_2026-12-20.md) §4).

## 4. Target → host notifications (`TNub::HandleNubPacket`, code `0x84b84`)

**VERIFIED** dispatch:

| Type | Hex | Handler | | Type | Hex | Handler |
| --- | --- | --- | --- | --- | --- | --- |
| 1000 | `0x03e8` | ConnectToHost | | 1105 | `0x0451` | **PrintfMsg** |
| 1100 | `0x044c` | **TaskCreated** | | 1110 | `0x0456` | NubReturned |
| 1101 | `0x044d` | **TaskHalted** | | 1112 | `0x0458` | GenericNubAlertMsg |
| 1102 | `0x044e` | TaskTerminated | | 1113 | `0x0459` | ProcessCreated |
| 1103 | `0x044f` | ProcessDied | | 1114 | `0x045a` | LanguageException |
| 1104 | `0x0450` | LoaderEvent | | other | — | alert "unknown packet" (`TellDialog`) |

* **ACK.** `0x12d54c` sends a type-**2** packet carrying the notification's sequence number (header builder `0x12c090` with opcode 2). It does nothing when connection byte `+1624` is set; that this flag means a reliable, already-acknowledged transport is a **HYPOTHESIS**. `HandleTaskHalted` ACKs once, then posts a `THaltEvent` to the UI. The task stays halted until the user resumes it.
* **Repeated sequence number.** If a notification's sequence number equals the last one handled (`+3254`), `HandleNubPacket` **re-ACKs it and does not dispatch it again** (**VERIFIED**).
* **TaskHalted payload.** `HandleTaskHalted` parses `WWLL{LLD}WW` (`0x1295c4`) into ExceptionType, a short, two longs and the `TargetProcessID`. The register set follows separately. Our captured `0x044d` frames are 186 bytes. The exact alignment of these fields against the harness's `decode_044d_exception` offsets is a **HYPOTHESIS** (the header-length boundary is not yet settled). *Resolved 2026-12-20:* target packets carry a 2-byte result word after the type, so the body starts at payload byte 6; field by field in [LLNub_Protocol_From_D9_Kernel_2026-12-20.md](LLNub_Protocol_From_D9_Kernel_2026-12-20.md) §3, checked against live frames.

## 5. How the real debugger resumes a halted task

From `TDebuggerState::DoControlMenuCommand` (**VERIFIED**):

* **Run** (cmd 1007) → `TTask::Continue(pc=0, 0)` → `TNub::Continue` → opcode **105**, final `W` = **0**.
* **Propagate Exception** (cmd 1037, `CMNU` 6) → `TTask::Continue(pc=0, 1)` → opcode **105**, final `W` = **1**.

So the documented way to pass a first-chance exception to the task's own handler is **opcode 105 with `W` = 1**. This answers `CST_Suite_Specification.md` §8 item 2.

The harness's current mechanism is different: it sends a sequence-matched type-0 reply, which `DoNubTransaction` maps to −27139 "declined" (`decline_task_exceptions`). That works on the emulator: CST recovers 132/132 first-chance faults per machine (runs `20261130_163914`, `20261130_165054`). It is **not** what Apple's debugger sends. **Done 2026-11-30 (F-23 harness work):** the harness now sends ACK + `105/W=1` by default. KernelCore `LLNubMain` treats `W ≠ 0` as "not handled" (code+0x30108..0x3013c, **VERIFIED**). Full CST re-runs give the same results on both machines (`20261130_182806`, `20261130_184951`: CST-01..14 PASS, 132/132 propagated). The type-0 reply remains available as `--task-exception-reply decline`.

## 6. Consequences for the harness and the ledger

1. **`0x044c` is TaskCreated, not a fault (DISPROVEN as "fatal").** `copland_stress_env.classify_llnub_events` and `run_b2s_gui_menu_app_audit.classify_events` counted it as fatal. Both are fixed (2026-11-30), and the notification table is now `LLNUB_NOTIFICATION_NAMES` in `copland_stress_env.py`.
   - No retained run (99 under `build/b2s_stress_env/runs/`) recorded a `0x044c` event, so no past verdict changes (**STRONGLY SUPPORTED**; only retained runs checked).
   - Legacy scripts that still list it are left as historical records: `run_b2_cpu_matrix.py`, `run_b2_5x_stress.py`, `run_a4_side_by_side_stress.py`, and `copland_a2_harness.py`, which also mislabels `0x044c` as TaskHalted and sends an unknown "cmd 100".
2. **`0x0451` is PrintfMsg.** The harness's "DebugStr/DebugAssert" reading is a use of PrintfMsg (the target's `LLDebugStr` path), consistent with Rule 14.
3. **The Continue body matches the host format exactly.** The harness sends `>IIIQH` (22 B), the same layout as `L{LLD}W` (**VERIFIED**). It sends zeros for task and process; the host would fill in the halted task's ID and `TargetProcessID`.
4. **The ACK-once rule vs the host's re-ACK.** The real debugger re-ACKs a repeated sequence number. The harness rule ("ACK each seq exactly once") was established empirically on DingusPPC, where a duplicate ACK fails the next transaction with −27130. Two readings:
   - The target only retransmits when the first ACK is late, and on real serial hardware that rarely happens. Under the emulator's pacing it does. This is a **HYPOTHESIS** and a direct input to the F-23 dissection.
   - Either way, the ACK-once rule remains the correct harness behaviour on the emulator (**VERIFIED** there).

## 7. Method (reproducible)

1. Traceback-table scan of the PEF code section gives function names: tbtable with `has_tboff`, `name_present`.
2. Data section unpacked with `tools/binary-analysis/pef_dump.unpack_pidata`. TOC = `0x36c4` (from `main`'s transition vector at data `+57600`).
3. Every `bl` to the builder (`0x12f4d4`) or parser (`0x12f140`) was scanned back for `li r4,<opcode>` and for `lwz rX,d(r2)` + `addic r5,r5,k`, which yields the format string.
4. Disassembled with `powerpc64-linux-gnu-objdump -b binary -m powerpc -EB`.

All of this was done on scratch copies; the owner's file was not modified.

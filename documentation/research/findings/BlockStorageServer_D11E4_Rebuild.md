# BlockStorageServer — D11E4-Matching Rebuild (B3 Gate G3, Full Scope)

**Date:** 2026-12-06  
**Decision:** owner, 2026-12-06: "BlockStorageServer should be rebuilt to match D11E4; the rebuilt version should be tested against the minimal fix to determine which is to be kept."  
**Status:** rebuilt and linked (`VERIFIED`); A/B against the minimal fix won by the rebuild on both machines (§7); owner 2026-12-06: the golden builder installs the rebuild, and the minimal-fix model is retired (§8)  
**Files:** `include/copland/block_storage_server_d11e4.h`, `source/copland/drivers/block_storage_server_d11e4.c`, `config/pef/block_storage_server_d11e4.json`, Makefile target `build/pef/BlockStorageServer_D11E4.pef`

## 1. Reference binary

- Fragment: `Mac OS Folder:Hardware Support:BlockStorageServer`, data fork 53,648 B, SHA-256 `2fceaa22…` (pristine D11E4 hash manifest). The `cfrg` resource gives architecture `pwpc`, usage 0 (library) and length 0 (whole data fork).
- It is an MrC debug build. Traceback tables name about 93 functions in about 37 KB of code, and `DebugAssert` calls carry source file names and line numbers. The source files are:
  - `BSExpert.c`, `BSNavigationServer.c`, `BSNotification.c`, `BSServer.c`;
  - `BSServerStoreConnGoToState.c`, `BSServerStoreConnRW.c`, `BSServerStoreLib.c`, `BSServerStoreRW.c`;
  - `BSStoreAccess.c`.
- Imports: 60 symbols from 15 libraries: Debugger, Kernel, Math64, Synchronization, Timing, NameRegistryLib, BlockStorage, IOMemoryLists, DeviceNotification, CodeFragments, Pools, DriverSupport, DriverFamilyMatching, AdminMessagePort and Power.
- Exports: 21 functions plus the data symbol `TheFamilyDescription`. Main: `main` (data `+0x1B0`).
- Read with the `pef-analysis` toolchain: traceback names, Ghidra 12.1.4 decompilation as a reading aid, and disassembly for anything load-bearing. Apple-derived listings stay in the git-ignored `build/ghidra/out/bss/`.

## 2. What the server does (`VERIFIED` from the binary unless marked)

- **`main`** (`BSServer.c`, assert lines 197–298):
  - creates the store-list and connection-list locks, the family port (`BSMasterPort`) and the family object (refcon 233);
  - registers `:Servers:BlockStorage` with an `Object` property, and creates `:Servers:BlockStorage:Stores`;
  - creates the store-connection port, the notification (expert) port and its object;
  - starts task `'BSSC'` (the store-connection server) and installs an `AcceptMessage` handler (types 1, options `0x10000`) for read/write/flush done in the sender's context;
  - starts tasks `'BSEX'` (the expert) and `'BSFS'` (the family server);
  - registers interest in `'blok'` device events 0 and 1 (`DevNRegisterInterestIn`).
  - On error, it unwinds in reverse order.
- **Expert** (`BSExpert.c`). It receives admin messages and DevN notifications on the notification port.
  - **New `'blok'` device:**
    1. reads `driver-ptr`;
    2. prepares each plug-in fragment (`CFragPrepareFragment`);
    3. looks up `BlockStorageMappingPIOps`, `BlockStoragePartitioningPIOps` and `TheDriverDescription`;
    4. builds a plug-in list;
    5. creates a physical Store, or partition Stores for a partitioned device;
    6. hands each Store to a `'BSDX'` task. That task picks the mapping plug-in with the highest `DeviceExamine` confidence, attaches it, publishes the Store in the Name Registry and notifies `'file'` (file systems) or DevN.
  - Power Manager usage queries return the Store's I/O request count. State-change messages start `'BSST'` tasks.
- **Store records** (`BSServerStoreLib.c`):
  - 0x308-byte Stores with 12-byte IDs (`"DAVEBG"` + counter);
  - Name Registry entries `:Servers:BlockStorage:Stores:STORE<24 hex>` with properties `name` (`Apple_HFS` for file systems), `Id`, `BSStoreSize`, `BSStoreType`, and `compatible = RawDisk` when partitionable.
- **I/O** (`BSServerStoreRW.c`, `BSNotification.c`, `BSServerStoreConnRW.c`). `BSStoreRW` and `BSStoreFlush` take D11E4's seven- and four-word signatures. They track each plug-in request in a request block on a kernel-queue-backed notify queue, call the mapping plug-in's `IO`/`Flush`, and complete synchronous results through `BSReqFinished`. Connection reads and writes prepare the memory list for I/O (`MemListPrepareDescriptorForIO`, 512-byte granularity) and drain the queue, cascading child completions through the plug-ins' `ioCompletion`.
- **Family server** (`BSServer.c`, `BSNavigationServer.c`): Open (message 1, 0x18 bytes) and the eight Store-iterator messages (`0x1000001..8`).
- **Store-connection server**: close (1), read (2), write (3), get info (4, reply 0x208 bytes), get partition (8), set partition info (9, 0x150 bytes), delete-and-close (`0x12`) and go to state (`0x13`, offline only), with the offline preflight over parents and children.
- **Plug-in accessors** (`BSStoreAccess.c`). These are trivial getters and setters with a `DebugAssert` on a NULL store. `BSStoreSetAccessibilityState` only calls `DebugStr`. `BSCPIStartBackgroundTask`, `BSStoreGetPPIInfo`, `BSCPINotifyFamilyContainerChangedState` and `BSCPIRequestContainerStateChange` are unimplemented stubs in D11E4 too.

## 3. Rebuild method

- One C99 translation unit, laid out in D11E4's code order under its source-file names. Function names, call order, constants, Name Registry strings, message sizes and assert line numbers are D11E4's.
- Every structure the server lays out itself has its size and field offsets checked by compile-time assertions against the offsets the D11E4 code uses. Those structures are the Store, MPI info, partition descriptor, component, plug-in records, request block, notify queue, iterator, connection and family description.
- `TheFamilyDescription` is byte-identical: `'fdes'`, `'blok'`, 1.0.0, loaded at boot, `"Block Storage"`.
- Plug-in operations are other fragments' CFM TVectors. They are called through `BSCallTVector`, a small assembly helper modelled on `PA_CallTVector` (page_allocator.c) that takes up to seven argument words and switches `r2` to the callee's TOC.
- Internal task and accept entry points (`'BSMB'`, `'BSST'`, `'BSEX'`, `'BSDX'`, `'BSFS'`, `'BSSC'`, the accept procedure and its exception handler) sit in a writable table, `BSD11E4EntryPoints`. `elf2pef v3.5` gives each one an internal TVector `[CFM thunk, TOC]`, which is what D11E4 passes to `CreateTask`/`AcceptMessage` (its TVectors at data `+0x180..+0x258`). The table is writable and externally linked so that GCC cannot fold the entries back into raw code addresses.
- Build: the standard PPC flags plus `-fno-jump-tables`, because `elf2pef` has no `R_PPC_REL32` support for switch tables in `.rodata`. `import_stack_words: {CreateTask: 1}` passes `CreateTask`'s ninth argument.
- Result: `BlockStorageServer_D11E4.pef`, 37,152 B (code 29,120 B, data 4,880 B). It has the same 15 import libraries and 60 imports as D11E4 (same set; `elf2pef` orders the libraries alphabetically, D11E4 does not) and 22/22 hash-verified exports. The 8 entry points resolve to internal TVectors (thunks at code `0x70C0..0x71A0`).

## 4. Deliberate deviations (each marked `DEVIATION` in the source)

1. New Store IDs are zero-filled before `"DAVEBG"` + counter are written. D11E4 leaves bytes 10–11 of a stack buffer unset, and those bytes go into the 12-byte ID and its Name Registry path.
2. `GetReadyStoreForPartition` returns if `CreateStore` fails. D11E4 writes `store+0x170` through the NULL result.
3. `BSStoreIteratorNextParentFunc` clears the iterator's frame stack pointer after freeing the frames. D11E4 keeps the stale pointer.
4. `GetPlugInList` returns NULL when `driver-ptr` is missing. D11E4 branches to a cleanup that frees the not-yet-allocated list.

None of these changes a successful path. Other D11E4 quirks are kept and commented, because they are behaviour a client could observe:
- request blocks leaked on two error paths;
- `RemoveStoreConnection` returning with the lock held;
- the empty `ExpertHandleStoreStateChangeRequest`;
- `BSReqFinished` dereferencing `next` unconditionally.

## 5. Evidence classes of the remaining unknowns

- `CFragPrepareFragment` argument **positions** are `VERIFIED` (8 words, as D11E4 calls them). Their **names** are a `HYPOTHESIS`: the function is not in the DDK 0.4 headers.
- Admin-message word offsets read by the expert are `VERIFIED`. Their names (`subType`, `refCon`, `event`, `device`, `result`) are a `HYPOTHESIS`.
- The 0x208-byte get-info reply follows the offsets D11E4 writes (`VERIFIED`). Its correspondence to the DDK `BSStoreInfo` field names is partly `HYPOTHESIS`.

## 6. Relation to the minimal fix

- The minimal fix (`block_storage_server.c`, 2026-12-06 decision #1; retired the same day, §8) kept the earlier reconstruction. That reconstruction is a 3,968-byte model of a store table with byte-addressed backing ops. Only the exported `BSStoreRW` was given D11E4's seven-word signature, and it validates its arguments and returns `paramErr`.
- Until the owner's decision of 2026-12-06 (§8), neither was installed by `b2s_golden_patcher.py`, and the images ran D11E4's own BlockStorageServer.

## 7. A/B against the minimal fix

Method (delegated-decisions-2026-12-06 #10):
- Each PEF was injected with `hfs_inject_pef.py` as `BlockStorageServer` into scratch copies of `c36_programs` (`pm7500`) and `g37f22_programs` (`pmg3dt`, which carries F-25). The `cfrg` length is 0, so the whole data fork is the fragment.
- Each image then ran A-01 (ClarisWorks, Disinfectant: one fresh boot each) and X-RSV (ClarisWorks re-save, then disk readback).
- Baselines are the same images with D11E4's own server: `c36` A-01 `20261205_235229`, X-RSV `20261205_234645`; `g37f22` A-01 `20261206_081201`; `g36` X-RSV readback.
- Run outputs are kept in `build/compare/bss_ab_evidence/` (local).

| Arm | Machine | A-01 run | X-RSV run | Result |
|---|---|---|---|---|
| **D11E4 rebuild** (`7e58519f…`) | `pm7500` | `20261206_085338` | `20261206_090343` | Both programs boot, launch and quit. Steps, task halts (0) and nub-message sets are identical to the `c36` baseline. Re-saved file `CW Resave` data 3,618 B / resource 450 B, identical to the baseline readback. **PASS** |
| **D11E4 rebuild** | `pmg3dt` | `20261206_092116` | `20261206_093050` | Identical to the `g37f22` baseline; re-save 3,618 / 450 B, as `g36`. **PASS** |
| **Minimal fix** (`d7d3432a…`) | `pm7500` | `20261206_090842` | `20261206_091701` | Boot stops at the Copland startup screen (blue panel, no Finder) on all 3 boots, with no nub output. The harness falls back to open-loop clicks. X-RSV readback: file not found. **FAIL** |
| **Minimal fix** | `pmg3dt` | `20261206_093520` | `20261206_094336` | Same: startup screen on all 3 boots, no Finder, no file. **FAIL** |

Screenshots: `build/b2s_stress_env/runs/20261206_090020_…/screenshots/cmp_disinf_a02_launch.png` (rebuild: Disinfectant on the Finder desktop with Copland HD) and `20261206_091341_…/…/cmp_disinf_a02_launch.png` (minimal fix: startup screen).

**Verdict: keep the D11E4 rebuild (`VERIFIED` on both machines).**
- The minimal-fix model cannot stand in for BlockStorageServer. It has no Stores, no expert and no plug-in handling, and its `BSStoreRW` returns `paramErr`. With it installed, D11E4 never reaches the Finder.
- That outcome also shows that BlockStorageServer is on the boot path and that the injected fragment is the one loaded (`STRONGLY SUPPORTED`).
- The rebuild behaves exactly like D11E4's own server in every check run.
- **Function-level trace (`VERIFIED`, run `20261206_095846`, `c36bssD`, X-RSV, local DingusPPC tracer `COPLAND_FNTRACE` on 8 rebuild functions):** every signature matched exactly one PC, and all eight PCs minus each function's own `mflr` offset in `block_storage_server_d11e4.ppc.o` give the same load base, `0xC029A080`. So the calls are the rebuild's code, loaded once. Counts over the whole run (boot to re-save, 18,240 lines, under the cap): `BlockStorageServerD11E4_Main` 1, `BSExpertTask` 1, `CreateStore` 4, `SetupStoreTask` 4, `BSStoreRW` 8,783 (66 of them after 250 s, during the re-save), `ServerBSStoreConnRW` 4,395, `BSStoreConnAccept` 4,614, `BSStoreFlush` 438. Readback: `CW Resave` 3,618 / 450 B.
- The matching trace of D11E4's own server (run `20261206_095302`, `c36`) is **inconclusive**. MrC's prologue for `BSStoreRW` (save of r3–r9) is not unique: 10,000 of its 10,001 hits are at one PC, and the trace cannot attribute that PC to BlockStorageServer. It is not used as evidence. In that run the harness also dropped a typed "W", so ClarisWorks saved the document as `C Resave` (3,618 B data, present on the run's disk) and the readback, which looks for `CW Resave`, reported "file not found". This is harness input timing, not a storage fault.

## 8. Owner decisions after the A/B (2026-12-06)

Verbatim: "1. Yes, use the rebuild version. 2. The old model can be retired now."

- **Golden builder.** `b2s_golden_patcher.py --block-storage-server PEF` replaces `:Hardware Support:BlockStorageServer`. It refuses unless the file on the image is D11E4's original (`2fceaa22…`) and the replacement is a PowerPC PEF container. The rebuild (37,152 B) is written into the original's allocation (57,344 B) zero-padded, and the catalog's logical length is set to 37,152; the resource fork is untouched. The tracked canonical build is `config/pef/canonical/BlockStorageServer.pef` (`7e58519f…`, gcc 16.2.1 `-m32 -fno-jump-tables`, elf2pef v3.5), and the patcher warns when another file is passed. Unit tests: `BlockStorageServerRebuildTests`. Staged `s38bss`/`g38bss` passed the boot check (A-01 all seven programs and X-RSV equal to the baselines, both machines); with the type-select fix added (`s39`/`g39`) the full CST passed on both machines (runs `20261206_121521`, `20261206_121714`, 0 unexpected) and STRESS-07 survived on both. **Promoted 2026-12-06:** `copland_b3_piedmont_256mb_pm7500.img` `af44b020…`, `copland_b3_piedmont_256mb_gossamer.img` `aa14d268…`.
- **Retired:** `source/copland/drivers/block_storage_server.c`, `include/copland/block_storage_server.h`, `config/pef/block_storage_server.json`, the `BlockStorageServer.pef` make target and the `copland_block_storage_server` CMake library. `tests/unit/test_usb_storage_os_integration.c` now drives the USB-MSC flash driver directly; its LocalDiag threshold dropped from 6 to 3 events, because the other three came from the retired model. `make check` passes (2026-12-06).

## 9. Request checks (2026-12-24)

Part of F-73, promoted in B4 batch 20. The evidence here is the host test (`test_block_storage_server_host.c`) and disassembly; live ISO-7 runs on test disks are in the F-73 report.

### 9.1 What every legal sender sends (`VERIFIED` by disassembly of the files on the three candidate images)

The only holders of the `:Servers:BlockStorage` path on the `pm7500` candidate are the server and the `BlockStorage` library (`91c2c50a…`, the same file on all three). The library has 20 `SendMessageSync` calls, all with options 0 (send by choice):

| To | Selector, size, message type |
|---|---|
| family object | 1 open (0x18); `0x01000001` iterator create (0x14) |
| iterator object | `0x01000002`–`0x01000008` (4) |
| store connection | 1, 4, `0x12` (4); `0x13` (8); 8 (0x0C); 9 (0x150), all of type 0 |
| store connection, type 1 (accept procedure) | 2, 3, 5 (0x0C) |

The other exports of the library that would name other selectors return "unimplemented" without sending. To the expert task: `DeviceNotification` sends 32 bytes (`DevNSendNotMsg`, the `DevNMessage` of `DeviceNotify.h`), the project's `PowerServer` 16 bytes (usage request), the server itself the 12-byte state message.

### 9.2 What the kernel does with a long message (`VERIFIED`, KernelCore `DeliverMessageToReceiver` / `DeliverMessageToRemoteReceiver`)

- Sent by choice: handed over by reference (or, for a remote sender, copied when it is at most 2,048 bytes and fits), never cut.
- Sent by value and longer than the receive buffer: **delivered cut off, without an error**, `messageContentsSize` unchanged. With no buffer (the expert task) the contents pointer is nil.
- A failed delivery returns before the control block is written, so the receiver has no message ID and **cannot answer the sender**. The earlier reading that an oversized message fails the receive and leaves its sender waiting is `DISPROVEN`.

### 9.3 The checks

| Where | Check | Answer when it fails |
|---|---|---|
| family object, iterator selectors | the object's refcon is on the iterator list | `0x64F00001` |
| family object and store connections | unknown selector, or fewer than 4 bytes (D11E4: success) | `0x64F00001` |
| store connection server task | contents in the receive buffer and longer than it (cut off) | `0x64F00001` |
| accept procedure | size 0x0C for 2, 3 and 5 | `0x64F00001` |
| selectors 2 and 3, both paths | descriptors not nil; a sender that is not privileged gets copies, and a failed copy ends the request (D11E4's server task passed the pointers on uncopied) | the copy's result, or `0x54F00001` |
| expert, admin message | contents not nil, at least 12 bytes; a `DevN` notification 32 | `0x64F00001` |
| expert, other admin type or power message (D11E4: never answered) | | `0x64F00001` |
| expert, state message | contents not nil, at least 12 bytes, selector 1 or 2 | `0x64F00001` |

The copy routines (`BSBlockListDescriptorCopy`, `MemListDescriptorCopy`) read the sender's descriptor directly and always return 0 when they return (`VERIFIED`), so using their results changes nothing for a legal request and does not protect against a wild pointer.

### 9.4 Not checked: partition writes by other programs

Whoever holds a store connection may write the partition map (selector 9) and write blocks (selector 3); `ownerProcess` is stored and never compared, and the open options are not compared with the operation. No check was added. What one would break:

- **Privileged senders only:** every partition or disk tool running as an ordinary program (Drive Setup and its like, third-party formatters and disk repair tools) could no longer write the map or blocks.
- **Sender must be the process that opened:** a program that hands its connection to a helper process or server would be refused.
- **Writes only on a connection opened for writing:** any client that opens with other options and then writes would be refused; which options D11E4's own clients pass has not been surveyed (`UNKNOWN`).

Also still open: a wild descriptor or target pointer is not checked (it faults in the server or the accept procedure), and `SetPartitionInfo`'s entry number is left to the partitioning plug-in.


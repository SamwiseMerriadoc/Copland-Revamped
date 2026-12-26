# Copland D11E4 Beta B4 "Appalachia" — All-Machine System Server Failure F-73 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F73-REPORT`  
**Date:** 2026-12-24  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`), DingusPPC, 128 MB RAM in every run of this report. The affected server files are the same on all three; `AwacsPlugIn` on the 7100 is D11E4's own file (section 2.9).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). Unrepaired runs use the batch 18 images; repaired runs use scratch images with the server repairs on top of them.  
**Status:** **FAILURE F-73 DISSECTED; REPAIRS PROMOTED IN B4 BATCH 20, VERIFIED LIVE IN PART.** Run live on all three machines (`VERIFIED`, ISO-7 check program, one run per machine and disk): File Manager, BlockStorage, NameRegistry, Process Server and InputDevices requests (18 of 19 cases pass, unrepaired 15 fail and 4 are not sent). Round 3 (File Manager iterate, NVRAM, Device Manager, sound) ran on all three machines: unrepaired 26 fail and 3 are not sent; repaired 27 pass and 2 fail, both faults of the repair or made visible by it, now corrected (section 2.16); the same sound fault stopped the whole system in the runs before the round 4 repairs (2.17). The corrected disks then ran round 4 on all three machines: no case failed with the repairs; some were skipped (section 4.4). **Not run:** the skipped cases, every repair without a case (section 4.5), and ISO-7 on the batch 20 images themselves.  

**Failure-series note:** the owner gave the whole group of server request faults one number, F-73, 2026-12-24.

Evidence classes (AGENTS.md rule 2): `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`. Check programs, logs, run folders and test disks are **not in git** (section 6); run IDs are the names of the run folders.

---

## 1. Executive Summary

A Copland server receives requests as messages. Any program can send one to most of them: their object IDs are in the Name Registry. Several system servers used fields of such a request before they looked at them: the size of the message, offsets and counts inside it, a selector, an address, an ID. A request that no client library builds could make a server write outside the message or at address 0, read past it, go on with a nil entry, answer "success" for something it did not do, or never answer, which leaves the sender waiting.

The faults were found by reading code. None was seen in normal use of the system. A new check program, ISO-7, sends such requests; on the unrepaired system it `VERIFIED` three kinds of effect live: File Manager trailer writes outside the message (FS-A1 to A3), a write of the input device data to address 0 (IN-1), and malformed requests accepted with status 0.

The repairs are `goldenpatch` operations that add the checks to Apple's files (appended code, a few replaced words), a rebuilt `BlockStorageServer`, and one change in the project's AWACS sound plug-in. A request of D11E4's own client libraries takes the same path as before.

### 1.1 System, environment and symptoms

| Server | Takes requests from | What a malformed request could do in D11E4 | Seen live |
| --- | --- | --- | --- |
| File Manager (`FSDispatch`) | any program | write 28 bytes up to 64 KB past the message; walk an array outside it; wrap a 32-bit size | FS-A1–A3 wrote outside the message; FS-B1, C1 accepted |
| `BlockStorageServer` | any program | take the family object's refcon as an iterator; answer success to an unknown selector | BS-1–BS-6 accepted or answered otherwise |
| `NameRegistryServer` | any program | use argument words the sender never sent | NR-1 accepted |
| `ProcessServer` | any program | read past the message; copy too much; go on with a nil entry; index past the queue heads | PS-1 accepted |
| `InputDevicesServer` | any program | write 300 bytes per device at an address from the request, in supervisor state | IN-1 wrote at address 0 |
| `FileManagerCore`, `HFSFileSystem` | the system's own notifications and File Manager | use a message block it never got; accept a request class above its table | no case |
| `NVRAMServer` | any program | offset plus count wraps; words read past the message | not run |
| `DeviceManagerServer` | any program | act on an entry without a driver; never answer a reply that does not fit | not run |
| `SoundFamily`, AWACS plug-ins | any program | copy the sender's length into one 4,096-byte buffer; call through address 24 | not run |

## 2. Diagnostic Investigation & Reverse Engineering Findings

Offsets are in the code section of each file unless said otherwise. Hashes are SHA-256 of the data fork (`BlockStorageServer`: of the whole PEF) and are shortened.

### 2.1 The common shape

The kernel delivers the sender's own size in the message control block. A server that does not compare it with what it reads takes whatever lies in its receive buffer or beyond. Some servers also take offsets, counts and addresses from the message and use them without a bound. A refused request must still be answered, or the sender waits for ever: the first Process Server repair got this wrong (2.11).

### 2.2 File Manager (`FSDispatch`, D11E4 `20469622…`)

`DispatchRequest` checked size, version, class and selector. Not checked (`VERIFIED`, disassembly):
- **Trailer offset** (message `+6`): seven words were written at it (`+0x4DFC`), never compared with the size. FS-A1 to A3 show the write.
- **Arrays:** `CheckObjectLocate` (count `+0x1C`, 32-byte entries), `CheckObjectIterate` (`+0x34`, 28 bytes), `CheckObjectIterateWithHFSPBCatSearch` (`+0x154`), `CheckObjectMove` (`+0x24`), and `FMFamilyObjectRefDisposeBulk` (`+0x70C`, count at message `+0x20`).
- **Products:** `FSCreateAreaForRange` kept count times size to 32 bits; five descriptor comparisons (`+0x65C4`, `+0x6600`, `+0x6830`, `+0x6188`, `+0x6B9C`) wrapped the same way.

Checked against the senders (`VERIFIED`): all request builds of the File Manager library and FileManagerCore's one request give a message of at least trailer offset + 0x1C and count their arrays into the size.

### 2.3 `BlockStorageServer`

An iterator selector on the family object took its refcon (233) as the iterator; unknown selectors and short messages were answered with success; the expert task read messages without looking at their size and left some unanswered. The senders, the kernel's treatment of a long message (`DeliverMessageToReceiver`) and the check table are in the [rebuild notes §9](../research/findings/BlockStorageServer_D11E4_Rebuild.md#9-request-checks-2026-12-24).

### 2.4 `NameRegistryServer` (`1da3b10d…`)

The request function reads a selector from the first halfword and each case's arguments at fixed offsets without looking at the size (the loading word at `+0xC4`). The repair's refusal is the function's own, at `+0x6D0`.

### 2.5 `ProcessServer` (`413f8db2…`, the file as the F-24f operation leaves it)

No size check on either port (`+0x0C90`, `+0x5E60`); selector 19 copied as many bytes as asked out of a 0x138-byte table; selector 20 went on with a nil entry for an unknown task; an out-of-range scheduling hint indexed the queue array; selector 21 resumed a process that was not stopped. Full table and senders: [findings](../research/findings/ProcessServer_Request_Checks_2026-12-24.md).

### 2.6 `InputDevicesServer`, `FileManagerCore`, `HFSFileSystem`

- `DoGetDeviceData` (`+0xC28`, its call at `+0x10DC`): writes 300 bytes per device at the request's address, on the sender's task, in the sender's space, in supervisor state (`STRONGLY SUPPORTED` for the state, from the MSR handling of `CallAcceptanceFunction`). Only importer: `UserInputServer`, which asks for 25 devices.
- `WaitForNewStore` (`+0xB68`): after a failed receive it read the message block it never got; it read four words of a message without looking at its size.
- `SupportsRequest` (`+0x3A8`): the class bound was `0x06000000`, which no byte reaches, over a table of 6 words. No file imports the sender.

### 2.7 `NVRAMServer` and `DeviceManagerServer`

- `NVRAMServer` accept function (`+0x10CC`): selectors 2 to 11 read 20 bytes whatever the size; the copy read's offset plus count could wrap; `-41` exits kept what was allocated.
- `DeviceManagerServer`: no minimum sizes; a plug-in index outside 0..63 and entries without a driver were used; information by index took 64; a reply that did not fit the sender's room was not sent again, so the sender waited.

### 2.8 Sound (`SoundFamily`, `cfd5100f…`, and the plug-ins)

`HandleWriteOutputMsg` (`+0x43C`) read the sender's length twice (`+0x48C` for the mapping, `+0x4D0` for the plug-in call) and nothing limited it; the project's AWACS plug-in copied it into one 0x1000-byte buffer. Requests were not checked for size; the family's device-notification object led to a call through address 24; removing a generator left the next one pointing at freed memory. [Finding](../research/findings/Sound_Request_Checks_2026-12-24.md). Effects on a running system: `HYPOTHESIS`.

### 2.9 The Power Mac 7100's plug-in

D11E4's `AwacsPlugIn` (`3667f459…`, unchanged) copies the given length into a 4,096-byte buffer without looking (`+0x4E4`, `VERIFIED`). The check in `SoundFamily` covers it.

### 2.10 Hypotheses disproven

| Claim | Result |
| --- | ### 2.16 Two faults of the round 3 repairs (first live run of the NVRAM, Device Manager and sound checks)

**Sound: every write faulted** (`VERIFIED`: disassembly, run logs, host test). The added code kept the length of a write at `56(r1)` of `HandleWriteOutputMsg`. At that point (`0x48C`) `56(r1)` and `60(r1)` already hold the ninth and tenth arguments of `CreateAreaForRange`: where the mapped address and the area ID are returned. The stub of `CreateAreaForRange` in the `Kernel` library reads and writes back the word each of these arguments points to before its system call. With the length as the pointer, the access at `CreateAreaForRange` + `0x10` (`0xC01D697C` in the runs) hit page 0: `Unhandled task exception ... task 'SNDA'`. **Any** write, so any program sound, would have done the same.

- The status `0xFFFFF69E` that SND-4 got is not an answer of `SoundFamily`: its handler never came back from `CreateAreaForRange`, and the file has no such constant. The same status is what the unrepaired BlockStorage family task left behind when it faulted (BS-6, 4.2); that the kernel completes the sender's message with it is `STRONGLY SUPPORTED`.
- In the round 4 runs of the same disks the fault was followed by a page fault at interrupt level and the system stopped, so the cases after SND-4 were not sent.
- The wanted status (`-50`) was right. **Correction:** the length is kept at `112(r1)`, a word of the caller's parameter area that this function does not use.

**Device Manager: DM-2 left the next request with its status** (`VERIFIED`: disassembly, host test; the server was not stuck). The handler of request 522 (driver information list, jump table entry at `0x44F8`) never writes the status word it replies with, `376(r1)`. Every request is handled in the same stack frame, so a 522 request is answered with what the request before left there: 0 on a fresh stack, which is why the check program's first request and the one after DM-1 got 0, and -50 after the refusal of DM-2. The follow-up was answered, with `-50` instead of 0. This is D11E4's own omission, but the refusal would have let one program's short request make another program's legal request fail. **Correction:** the added code stores 0 in `376(r1)` for request 522 (`r7` is 0 there since `0x4074`). One other exit of D11E4's has the same omission (after the debugger message at `0x4444`, a failed driver call); it is left as it is.

The repair, not the check program or the wanted status, was at fault in both cases. The host tests now require the two argument words of the mapping unchanged and status 0 for request 522; both fail on the round 3 form. The check after SND-4 now also writes one full buffer of silence and wants 0, so that a legal write is made live.

### 2.17 Round 4, first runs: a system-wide crash and a second fault of the check program

**System-wide crash on the round 3 repaired disks** (`VERIFIED`, all three machines): the runs before the round 4 repairs stopped with `Page fault at unsuitable execution level`, `Unhandled non-task exception at 0xC005AE74, task 'SNDA', type kUnresolvablePageFaultException`, `Unhandled exception at non-task level (fatal system error)`. The last case line before it is IN-1 (passed); the case being sent was **SND-4**. The cause is the sound fault of 2.16: a write made by the round 3 form of the repair faults in the task `SNDA`. On these disks the fault was fatal for the whole system, so it was not only an error to the sender. Why the same disks went on after the same fault in the round 3 runs is `UNKNOWN`. D11E4 without the repair did not do this: the fault was ours, in an unpromoted test disk. The cases that come after SND-4 in the order (SS-3, SC-3, NS-2, FB-4, FB-5) have no result from these runs. They get one from new before-disks: the round 3 repaired disks with only `SoundFamily` and `DeviceManagerServer` replaced by their corrected forms.

**SC-1 to SC-3 were skipped on the repaired disks, and SC-1 and SC-2 before** (`VERIFIED`: run notes, client listing): a fault of the check program, not of `SCSIServer`. It read the property `ObjectID` of `SCSI-family` as one word; the property is 8 bytes, so the program got no object (`scsi=0`) and sent nothing to the server. The SCSI library (`SCSIInitBFPI`) reads the 8 bytes and takes the first word as the object. The check program now does the same. The SCSI cases have therefore **never run**. The message "the server did not answer a normal request before" is the same text as for any other server and does not mean that a request was sent. DM-2 (2.16) has no common cause with this.

--- |
| An oversized message fails the receive and leaves its sender waiting | `DISPROVEN`: by choice it is handed over whole, by value it is cut off without an error (rebuild notes §9.2) |
| The first Process Server repair answers the refused request | `DISPROVEN` live: PS-1 ended with `FFFFF691` and no answer on all three machines (2.11) |
| NVRAM: the count of a copy read may be compared with the reply room | `DISPROVEN` by the library: it gives room 0, so every library read would be refused |

### 2.11 Faults the first live round found (in the repair and in the check program)

- **Repair:** a refusal does not go through `BuildReply`, so a sender that wants a result left a reply size with a null buffer; `_scReplyToMessage` returns -50 before it looks at the message (`VERIFIED`, KernelCore `+0x5D468`) and the sender was never answered. `SendReply` now replies a null buffer with size 0.
- **Check program:** the boot volume reference from the Name Registry belongs to another process (refused, `F5000601`), and a BlockStorage iterator has no current child before the first "next". Cases behind them were not sent. Both fixed for the second round.
- **Check program, second round:** FS-B3 was not sent on any disk: `FSObjectIteratorCreate` was called with flags 1, and `FSDispatch` wants one of the bits 0x1E (`+0x18F0`; `-50` otherwise, note `iterator 0 create status F500FFCE`). The flags are now 2. Not run since.

### 2.12 What is not proven

- That any of the faults ever happened in normal use: none was observed.
- Repairs with no case or no run (4.5).
- InputDevices: the sender's access right to a non-null address is not checked. File Manager: the number of results of a bulk dispose is not compared with its two counts. NVRAM and Device Manager: forged admin notifications, unauthenticated types 256 to 259 and sender pointers are as designed by Apple and unchanged. BlockStorage: any holder of a connection may still write the partition map and blocks.
- Whether the unrepaired File Manager survived FS-B2 (it answered `FFFFF68E`): `UNKNOWN`.

### 2.13 Round 4: `FrameBufferServer` and `NotificationServer`

Found by reading code and listings; host-tested; not run. `FrameBufferServer`: a class 1 request without contents answered an unset word as its status; an op outside 1 to 22 was answered twice, and the second reply ended the plug-in task; messages shorter than the client library sends, and a class 0 block under 50 bytes, reached the handlers. `NotificationServer`: an unknown selector and reply data for a request nobody has were never answered; the second left the queue lock taken. Host-only checks (`..._host_only`, not in the operation table): `SetEntries` sizes, the two list walks that touched the caller's output under the list lock, the other exits without a reply and two leaks. Left: a fault inside a plug-in while it is parked leaves it parked (`UNKNOWN` how to handle).

### 2.14 Round 4: `EPPCServer` and `ADBServer`

Neither read the size of a message at all (`VERIFIED` in the listings). A selector `EPPCServer` knows is now refused with -50 when the body is shorter than its handler reads (the sizes `EPPC.pef` sends; it sends selector 2 with 8 bytes, at its code+0x1AFC), when there is no body, or when a by-value message was cut to the 32-byte receive buffer. `ADBServer` refuses no body or fewer than 25 bytes (`ADB.pef` and `DeskBus.pef` send 28) before it takes its lock. Built and host-tested but **not** in the operation table, because no safe request shows them: `eppcserver_hostproof_repairs` (pascal string lengths above 32 in the record compares, the death notification with an unknown record, three unanswered failures of selector 1) and `adbserver_hostproof_repairs` (a failed event group creation ignored).

### 2.15 Round 4: `SimpleSerialServer` and `SCSIServer`

Both check in the accept function, which runs on the sender's task. In the operation table: serial requests shorter than their selector reads; a serial channel above 1, which moved the port registers and reset the receive ring before the -50 and left the port marked open; SCSI requests shorter than their selector reads; and a SCSI close that tested one connection and removed the one the sender named (`SCSIServer` pins differ on the G3 by one init-time word).

The SCSI close check is in the table **for the trial disks only**: its case (SC-3) needs a device that takes two connections, which no machine has shown. If SC-3 is skipped in the before-run, the check moves to the held operation.

Held (`simpleserial_held_checks`, `scsiserver_held_checks`; host tests only, not in the table): the send buffer read before interrupts go off; the lock release after a failed lock; the "is open" flag set only after a status of 0 (it changes what a legal Open does when the open itself fails, and no run has shown such a status); the parameter block size bound for every SCSI function; target IDs of 32 and more; failed allocations answered 0.

## 3. Code, Shim, or Patch Changes

All patches are in `tools/host/goldenpatch/stage4b.c`; each checks the input hash and every replaced word before the first write, and checks the result hash. A second run refuses and changes nothing (host tests).

| Operation | File | Input → output |
| --- | --- | --- |
| `fsdispatch_trailer_guard`, `fsdispatch_array_guard`, `fsdispatch_area_guard` | `FSDispatch` | `20469622…` → `8727ad67…` → `9c48bbf7…` → `b7c9e344…` |
| (rebuilt file) | `BlockStorageServer.pef` | new canonical PEF `70120ef1…`, from `block_storage_server_d11e4.c` |
| `inputdevices_getdata_check` | `InputDevicesServer` | `ea0c77f4…` → `caac0b06…` |
| `filemanagercore_newstore_check` | `FileManagerCore` | `bcabb4b2…` → `b6bccb7e…` |
| `hfsfs_supports_request_bound` | `HFSFileSystem` | `0d4af9fa…` → `82db7217…` |
| `processserver_request_checks` | `ProcessServer` | `413f8db2…` → `3f03cbdf…` |
| `nameregistry_message_sizes` | `NameRegistryServer` | `1da3b10d…` → `21840cfc…` |
| `nvram_server_read_reply` (needed below the next one) | `NVRAMServer` | `f6aafec1…` → `af377af9…` |
| `nvram_server_request_checks` | `NVRAMServer` | `af377af9…` → `23fbe48d…` |
| `devicemanager_request_checks` | `DeviceManagerServer` | `24ac7b38…` → `a9b8b561…` |
| `soundfamily_request_checks` | `SoundFamily` | `cfd5100f…` → `45cc2cbd…` |
| (source) `awacs_play_fits` in `awacs_plugin.c` | `AwacsGCPlugIn.pef` | new canonical PEF `a7597914…` |
| `framebufferserver_request_checks` | `FrameBufferServer` | `b0ca27a1…` → `33721cbe…` |
| `notificationserver_request_checks` | `NotificationServer` | `8d5b6cae…` → `16dbe881…` |
| `eppcserver_request_checks` | `EPPCServer` | `54ea92a5…` → `74b1c764…` |
| `adbserver_request_size` | `ADBServer` | `1d581aa6…` → `306197ff…` |
| `simpleserial_request_checks` | `SimpleSerialServer` | `4c96a31f…` → `fd6bab10…` |
| `scsiserver_request_checks` | `SCSIServer` | `a4cfdf12…` → `cc6e0dc5…`; G3: `51713ddd…` → `9e09375d…` |

What a refusal answers: File Manager `F5000002` (trailer) and `F500FFCE` (arrays, products); BlockStorage `64F00001`; the others `-50` (`FFFFFFCE`), except the Device Manager's `-21`/`-22` for a unit without a driver. Round 4 refusals answer `-50`.

`nvram_server_read_reply` is a batch 19 operation that answers a queued read before it frees its blocks; that the read then works is a `HYPOTHESIS`. It is here because the request checks take its output as their input.

Two review changes after the first form (`VERIFIED` by host tests, not run): the Device Manager's second reply carries `-50` instead of repeating the old status, and `HandleWriteOutputMsg` reads the length once and uses that value for the mapping and the call.

**Host tests:** the appended instructions run on a small PowerPC interpreter on both sides of each bound (`tests/unit/test_goldenpatch_rsrc_guard.c`), plus wrong-hash, wrong-word and second-run refusals; `test_block_storage_server_host.c`, `test_awacs_codec.c`, `test_iso.c`.

**Risks:** a legal request of a sender not found in the survey would now be refused. No timeout is changed.

## 4. Verification Matrix

Check program: ISO-7 of `tests/iso_suite`, run with `run_cst.py --only 7 --no-firmware` on scratch copies of the disks. Each case needs the repaired server's status, no byte written outside the message, and then working normal requests (server, file, disk).

### 4.1 Runs

| Round | Disks | `pm7500` | `pmg3dt` | `pm7100` | Result |
| --- | --- | --- | --- | --- | --- |
| 1, unrepaired | batch 18 (`3ca09ba8…` `pm7500`) | `20261224_165725_cst_pm7500_only_7` | `20261224_165736_cst_pmg3dt_only_7` | `20261224_165825_cst_pm7100_only_7` | 0 pass, 9 fail, 10 skip |
| 1, repaired (first form) | `27d9818b…`, `1fa09613…`, `9194cdd5…` | `20261224_165835_cst_pm7500_only_7` | `20261224_165848_cst_pmg3dt_only_7` | `20261224_165919_cst_pm7100_only_7` | 8 pass, 1 fail (PS-1), 10 skip |
| 2, unrepaired | batch 18 | `20261224_181455_cst_pm7500_only_7` | `20261224_180558_cst_pmg3dt_only_7` | `20261224_180602_cst_pm7100_only_7` | 0 pass, 15 fail, 4 skip |
| 2, repaired | `26afa3da…`, `c308138f…`, `19f920e5…` | `20261224_180629_cst_pm7500_only_7` | `20261224_180655_cst_pmg3dt_only_7` | `20261224_180657_cst_pm7100_only_7` | 18 pass, 0 fail, 1 skip (FS-B3) |

| 3, unrepaired | batch 18 | `20261224_192241_cst_pm7500_only_7` | `20261224_192410_cst_pmg3dt_only_7` | `20261224_192509_cst_pm7100_only_7` | 0 pass, 26 fail, 3 skip |
| 3, repaired | `becc3483…`, `8b1f4871…`, `c6b0da0a…` | `20261224_192527_cst_pm7500_only_7` | `20261224_192540_cst_pmg3dt_only_7` | `20261224_192615_cst_pm7100_only_7` | 27 pass, 2 fail (DM-2, SND-4; 2.16) |
| 4, before the round 4 repairs | the round 3 repaired disks | `20261224_192627_cst_pm7500_only_7` | `20261224_192643_cst_pmg3dt_only_7` | `20261224_192709_cst_pm7100_only_7` | stopped by a fatal system error at SND-4 (2.17) |
| 4, repaired | `3f264f00…`, `af0110f2…`, `c3c04d8f…` | `20261224_193835_cst_pm7500_only_7` | not recorded | not recorded | `pm7500`: 42 pass, DM-2 and SND-4 fail (2.16), SC-1 to SC-3 skip (2.17) |
| 4, before, corrected | `ce8a1cd1…`, `4ca79583…`, `dba1b61b…` | `20261224_200455_cst_pm7500_only_7` | `20261224_200541_cst_pmg3dt_only_7` | `20261224_201010_cst_pm7100_only_7` | 30 pass on each; 15 fail and 1 skip (`pm7500`), 12 fail and 5 skip (the other two) |
| 4, repaired, corrected | `d238a7d2…`, `1dceecd0…`, `7e4f11eb…` | `20261224_195556_cst_pm7500_only_7` | `20261224_200357_cst_pmg3dt_only_7` | `20261224_200534_cst_pm7100_only_7` | no fail: 46 pass and 1 skip (`pm7500`), 42 pass and 5 skip (the other two) |

The repaired disks of rounds 1 and 2 carry the File Manager, BlockStorage, InputDevices, FileManagerCore, HFS, NameRegistry and Process Server repairs, **not** the NVRAM, Device Manager or sound repairs.

### 4.2 Round 2, per case (all three machines gave the same status)

| Case | Unrepaired | Repaired |
| --- | --- | --- |
| FS-A1, A3 | FAIL: status 0, 28 bytes written outside the message | PASS `F5000002` |
| FS-A2 | FAIL: status 0, 4 bytes written outside | PASS `F5000002` |
| FS-B1, FS-C1 | FAIL: accepted, status 0 | PASS `F500FFCE` |
| FS-B2 | FAIL: `FFFFF68E` | PASS `F500FFCE` |
| FS-B3 | SKIP (check program, 2.11) | SKIP (check program, 2.11) |
| BS-1 to BS-5 | FAIL: accepted, status 0 | PASS `64F00001` |
| BS-6 | FAIL: `FFFFF69E` | PASS `64F00001` |
| NR-1 | FAIL: accepted, status 0 | PASS `FFFFFFCE` |
| PS-1 | FAIL: accepted, status 0 | PASS `FFFFFFCE` |
| PS-2, PS-3 | not sent (they would damage an unrepaired server) | PASS `FFFFFFCE` |
| PS-4 | not sent | PASS, status 0 (the hint is left out) |
| IN-1 | FAIL: status 0, 296 bytes changed at address 0 | PASS `FFFFFFCE` |

After every passing case the normal requests still worked.

### 4.3 Round 3, per case

| Case | Unrepaired (all three machines unless named) | Repaired (all three the same) |
| --- | --- | --- |
| FS-B3 (iterator now made) | FAIL: `FFFFF68E` | PASS `F500FFCE` |
| NV-1, NV-2 | FAIL: accepted, status 0 | PASS `FFFFFFCE` |
| NV-3, NV-4 | FAIL: status 0; `pm7100` `FFFFFFED` (-19) | PASS `FFFFFFCE` |
| DM-1 | FAIL: accepted, status 0 | PASS `FFFFFFCE` |
| DM-2 | FAIL: accepted, status 0 | FAIL: `FFFFFFCE`, but the normal request after it got -50 (2.16) |
| SND-1, SND-2 | FAIL: `FFFFFF19` (-231); `pm7100` `00000026` | PASS `FFFFFFCE` |
| SND-3 | FAIL: status 0 | PASS `FFFFFFCE` |
| SND-4 | FAIL: accepted, status 0 | FAIL: `FFFFF69E`, the server's task faulted (2.16) |

The other cases gave the results of round 2 (all pass when repaired).

### 4.4 Round 4

With the corrected repairs (last row of 4.1, `VERIFIED` from each run's case records) every case that was sent passed,
DM-2 and SND-4 of round 3 among them. Skipped: SC-3 on all three machines; FB-2 to FB-5 on `pmg3dt` and `pm7100`
(why is not examined here). The requests and the wanted answers:

| Case | Request | Wanted |
| --- | --- | --- |
| NS-1, NS-2 | unknown Notification selector; reply data for no request | `-50` |
| FB-1 to FB-5 | short or empty FrameBuffer requests; a class 0 block without contents; op 23 | `-50` |
| EP-1, EP-2, AD-1, AD-2 | short EPPC and ADB requests | `-50` |
| EP-3 | the legal registration and lookup (a control) | status 0, name unchanged |
| SS-1, SS-2, SC-1, SC-2 | short serial and SCSI requests | `-50` |
| SS-3 | serial open of port 2, then bytes available | `-28` (the port stays closed) |
| SC-3 | SCSI close naming another connection | `-50`, or skipped |

The order of a run: the safe cases; SC-1 and SC-2, which make an unrepaired server call `DebugStr`; the cases that may stop a server; SS-3 and SC-3; and last NS-2, FB-4 and FB-5, which may harm an unrepaired machine. A failure of EP-3 is judged first as a question of the environment (the control registers a session in a server that other programs use), not of the repair.

### 4.5 Repairs without a case

FileManagerCore, HFSFileSystem, the InputDevices count bound, the Process Server's second port and selectors 19 and 21, the Device Manager's entry and reply checks, the sound generator list and record checks, and the File Manager's Move and CatSearch arrays, bulk dispose and descriptor products other than FS-C1. Their evidence is the host test and disassembly. For the first four, the repaired disks of round 2 started and served the check program's normal requests.

The held and host-only operations of round 4 (2.13 to 2.15) are not on any disk and have no case.

**Promotion (B4 batch 20).** The batch 20 gate ran the full CST and the WS-R set on all three images; it did not run
ISO-7, so the server repairs were not sent malformed requests on the promoted images themselves.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row (`documentation/failures/LEDGER.md`), one CHANGELOG line, index link (`documentation/README.md`, Failures table). The development-log entries and earlier CHANGELOG lines of 2026-12-24 name F-73. Status page and chronology updated at the batch 20 promotion.
- **Open:** the items of 2.12; other servers and other fields were not surveyed, so a pass says nothing about them.
- Next failure isolation: the skipped and uncased repairs, and ISO-7 on the current images. A case that fails or a server that no longer answers is read from the last `ISO-7 <case> sending:` note in the log.

## 6. Evidence Index

- Run folders: `build/b2s_stress_env/runs/<id>/` (`result.json`, `cst_report.json`, `dingusppc.log`), local, not in git.
- Case records: `ISO|CASE|ISO-7|<case>|<verdict>|status=… want=… answered=… outside=…` in each report.
- Round 4 check of the disks: each differs from the round 3 repaired disk only in the six server files; `hfscheck` 0 problems.
- Sources: [ISO suite](../../tests/iso_suite/README.md), `tools/host/goldenpatch/stage4b.c`, `source/copland/drivers/block_storage_server_d11e4.c`, `source/copland/drivers/awacs_plugin.c`.
- Records: [development log 2026-12](../history/development-log/2026-12.md), [BlockStorage §9](../research/findings/BlockStorageServer_D11E4_Rebuild.md#9-request-checks-2026-12-24), [Process Server](../research/findings/ProcessServer_Request_Checks_2026-12-24.md), [sound](../research/findings/Sound_Request_Checks_2026-12-24.md).

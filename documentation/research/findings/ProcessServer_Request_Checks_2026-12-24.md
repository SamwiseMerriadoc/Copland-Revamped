# ProcessServer: Requests Checked Before Their Fields Are Used

**Failure:** F-73. **State:** promoted in B4 batch 20. The evidence below is host tests and disassembly; the live ISO-7 runs on test disks are in the F-73 report. None of the faults below was seen on a running system.

**Operation:** `goldenpatch` `processserver_request_checks`, on top of `obit_interaction` (F-24f). Input `413f8db2…`, output `3f03cbdf…` (SHA-256 of the data fork; the same input is on all three current builds).

## 1. Faults and checks

Addresses are offsets in the code section. All are `VERIFIED` by disassembly of the patched file.

| Where | D11E4 | Now |
| --- | --- | --- |
| receive dispatch (`0x0C90`), all 25 selectors | fields read without looking at the body size | smallest size per selector, checked once; else the unknown-selector exit (-50) |
| second dispatcher (`0x5E60`) | the same | 0x104 (launch failure), 4 (program died), 8 (wake-up); else its -50 exit |
| both | a long message sent by value is cut to the 0x20-byte receive buffer, its size kept | by value and above 0x20: the same -50 exits |
| selector 19 | copies as many bytes as the request says out of the critical-section table | at most the table's 0x138 bytes |
| selector 20, unknown task | goes on with a nil entry | the existing -50 reply |
| selector 11 and its cancel path | an out-of-range hint is logged, then indexes the queue array | left out; answered as before |
| selector 21 | resumes a process that is not stopped (the server only asserts) | -50 unless the state is 5 (stopped) |
| reply of a refusal (`SendReply`, `0x1554`) | a sender that wants a result gives a size and a null buffer; `ReplyToMessage` rejects that and the sender is never answered | a null buffer is replied with size 0 |

The server accepts hints 1 to 17. It has 32 queue heads and its rescheduling reads levels 17 down to 0, so hints 18 to 31 were queued and never scheduled, and only values beyond 31 left the array. Leaving 18 to 31 out changes no scheduling.

The last row was found on a running system (ISO-7, PS-1, 7500 and G3): the first form of this operation refused the short request without answering it. `KernelCore` `_scReplyToMessage` returns -50 for a null buffer with a size before it looks at the message (`VERIFIED`, `0x5D468` in its code section). A host test now runs the real file from the dispatch to the kernel call. The corrected operation has not run on a machine.

## 2. Senders

Searched: the fragments on the three current builds that name the server (`ProcessInit`, `Processes`, `ProcessesPreemptive`, `ProcessServer`; `ServerMgr` also holds the name, but only inside two of its own function names, and it imports no call that sends a
message). Each size is what the sender passes.

| Sender | Selector: body size |
| --- | --- |
| `Processes` | 1: 0x64; 3, 6, 8, 12: 0; 4, 5, 7, 9, 22: 8; 17, 18, 23: 4 |
| `ProcessesPreemptive` | 2, 14, 16, 23, 24: 4; 11: 0x10; 19: count × 8, or 0; 20: 8; 21: 0x0C |
| `ProcessInit` | 10: 8; 25: 4; launch failure: 0x104 |
| `Processes`, second port | launch failure: 0x104; wake-up: 8 |
| `ProcessServer` to itself | program died: 4 (of a 0x14-byte block) |

No sender of selectors 13 and 15 was found. No client sends by value.

## 3. Left unchanged

- **Selector 24** also ends kernel processes that are not in the server's list. Its own text says so ("internalKillProcess: kill preemptive process with DeleteKernelProcess"), so limiting it to tracked programs would break that.
- **Selector 10** has one caller, `ProcessInit` `StartApplication`, which sends the ID of the calling task itself.

## 4. Open

- A run on the three machines.
- A stopped process that yields is put to sleep by the yield path, and selector 21 then refuses it (`STRONGLY SUPPORTED`; no such caller is known).
- Not part of this step: the debugger send's timeout, reply buffer sizes, leaks on a failed launch, the notification queue, an exhausted critical-section table.

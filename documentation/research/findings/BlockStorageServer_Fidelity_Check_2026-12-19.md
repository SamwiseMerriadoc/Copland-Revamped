# Shipped-Code Review Sites Checked Against D11E4: BlockStorageServer and Dec2Str (2026-12-19)

| Field | Value |
| --- | --- |
| Status | **Fixed (B4 batch 3), promoted 2026-12-21.** The owner chose to fix all 13 sites (2026-12-19). Site 2 was already guarded, so 12 sites changed in `source/copland/drivers/block_storage_server_d11e4.c`, each marked `DEVIATION` (§5). The canonical `BlockStorageServer.pef` is now `6432923d…` (37,280 B; was `7e58519f…`, 37,152 B). The static check below is unchanged: all 13 sites are faithful copies of D11E4 defects (§1). `Dec2Str` (A1-03): D11E4's MathLib bounds its own output, so our buffer is large enough (§3). |
| Author | Claude |
| Asked by | End-user stability plan (2026-12-16) §3.4; B4 list row 4.4 |
| Findings checked | Code review 2026-12-15: A1-01, A1-02, A1-03, A1-04 (all six sites it names); internal review S10 (three points), which overlaps C3 |
| D11E4 original | `Mac OS Folder:Hardware Support:BlockStorageServer`, data fork SHA-256 `2fceaa2201d1f366…`. That is the value the patcher knows as `BLOCK_STORAGE_SERVER_D11E4_SHA256` ("D11E4 original"); its strings name Apple's sources (`BSExpert.c`, `BSNotification.c`). Our build is a different file (canonical `7e58519f…`). |
| Method | Headless Ghidra with MrC traceback names (pef-analysis skill): each D11E4 function decompiled and read against the same function in `source/copland/drivers/block_storage_server_d11e4.c`. Offsets below are code-section offsets in the D11E4 file. Line numbers in the reviews were re-found by function, as the review asked. |

## 1. Results

| # | Review | Site (our function) | D11E4 function | What D11E4 does | Ours | Verdict |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | A1-01, C3 | `BSReqFinished`: unlink of a request that is not the head | `BSReqFinished` +0x3488 | `req->next->prev = req->prev` with no test of `next` | Same, commented | Faithful D11E4 defect |
| 2 | A1-01 | `BSWaitForNotification`: the same unlink | `BSWaitForNotification` +0x367C | Guarded by `if (next != 0)` | Same | Faithful. **D11E4 itself is inconsistent** between 1 and 2, so the review's premise (one of the two must be ours) is `DISPROVEN`. |
| 3 | S10 | `BSWaitForNotification`, done-list branch: `*status =` | same | Writes `*status` with no NIL test; the other branch tests it | Same | Faithful |
| 4 | A1-02 | `DoFamilyServer` loop | `DoFamilyServer` +0x45D8 | On a receive error: assert, then dispatch the message anyway | Same | Faithful |
| 5 | A1-02 | `DoStoreConnServer` loop | `DoStoreConnServer` +0x8920 | Ignores the receive result and dispatches | Same | Faithful |
| 6 | S10 | `ServerBSStoreConnRW`: `MemListPrepareDescriptorForIO` fails | `ServerBSStoreConnRW` +0x5C20 | Jumps past `BSDeallocateRequestBlock`: the request block leaks | Same, commented | Faithful |
| 7 | A1-04 | `ServerBSStoreConnRW`: request allocation fails | same, and `BSDeallocateRequestBlock` +0x394C | Asserts, then calls `BSDeallocateRequestBlock(0)`, which decrements the block count and passes NIL to `PoolDeallocate` | Same | Faithful |
| 8 | S10 | `BSCompleteSync` (our factoring) | `BSStoreRW` +0x7C8C, inline | Uses `PoolAllocateResident(0x20)` for the error list with no NIL test | Same | Faithful |
| 9 | A1-04 | `GetReadyStoreForPartition`: `components[16]`, `parents[16]` | `GetReadyStoreForPartition` +0xA20 | Appends to both arrays with no bound; the component allocation is not checked | Same (our two existing `DEVIATION`s there are elsewhere in the function) | Faithful |
| 10 | A1-04 | `ExpertHandleInternalNode`: `byID->partitioned = 1` | `ExpertHandleInternalNode` +0xCEC | Uses `FindStoreByID`'s result with no NIL test (only an assert that it equals the lookup by reference) | Same | Faithful |
| 11 | A1-04 | `BSNameRegistryStoreRemove`: list walk | `BSNameRegistryStoreRemove` +0x55CC | When the store is not the head, reads `head->next` with no test that the list is non-empty | Same | Faithful |
| 12 | A1-04 | `BSMPIRequestStoreStateChange`: `*permission = 1` | `BSMPIRequestStoreStateChange` +0x9188 | Writes through `permission` with no NIL test | Same | Faithful |
| 13 | A1-04 | `DispatchFamilyMessage`: reply buffer | `DispatchFamilyMessage` +0x4694 | Replies with 20 bytes of a stack buffer for the iterator calls even when the call failed, so unset stack bytes go to the client | Same | Faithful |

All `VERIFIED` (decompiled D11E4 code read beside our source). How reachable each defect is stays `HYPOTHESIS`, as in the reviews: no run has hit one.

## 2. What a fix would look like (owner's call)

Each fix is a small change to shipped code, marked `DEVIATION` as the six already in this file are. A fix changes `BlockStorageServer`, so the images change: every fix needs `make check`, the Windows lane, a full CST on all current builds and a promotion, all with the owner's approval. The candidates, roughly by the harm a hit would do:

| Sites | Fix | Harm if hit today |
| --- | --- | --- |
| 1 | Test `next` before the write, as site 2 does | A write near address 0 on the disk I/O path (C3 describes a path: a partition plug-in issuing child I/O) |
| 4, 5 | `continue` after a failed receive, as `BSExpertTask` does | Dispatching a stale or unset message |
| 13 | Clear the reply buffer, or send no data when the call failed | Server stack bytes sent to a client |
| 6, 8 | Free the block on the failure path; test the allocation | A leak, or a write through NIL when memory is short |
| 9 | Refuse a seventeenth component or parent | Writing past the arrays on a device with more than 16 |
| 3, 7, 10, 11, 12 | NIL tests | Each needs a caller to break an invariant first |

## 3. A1-03: `Dec2Str` and MathLib's `dec2str`

The review's concern: `BlueBox68K_Dec2Str` (`blue_box_68k_exception_vectors.c`) passes a 68K program's `DecForm` to MathLib's `dec2str`, which takes no length, into a 96-byte stack buffer (`kDecStrOutLen + 16`). Our copy-out is clamped to 80; the question was whether `dec2str` itself can write past 96 bytes.

D11E4's MathLib: `Mac OS Folder:System Libraries:MathLib`, data fork SHA-256 `cd711d816a29f480…`. The export `dec2str` is a transition vector at data offset 20140 whose code address is code offset `0xAA5C` (Ghidra `0x1000AA5C`; the library has almost no traceback names, so the function was found through the vector). Read in the disassembly, not only the decompiler:

| Limit | Instruction | Effect |
| --- | --- | --- |
| Significand longer than 36 digits | `cmpwi cr1,r30,0x24` | Writes "?" and returns |
| Float style, digits | `cmpwi cr1,r5,0x49`, `li r28,0x48` | At most 72 digits are written |
| Fixed style, total length | three compares against `0x50` | A result longer than 80 characters becomes "?" |

So the longest output is 81 characters (sign, 72 digits, point, `e`, exponent sign, 5 exponent digits; or sign plus 80 in fixed style) and the terminator: 82 bytes, inside the 96-byte buffer. The overflow the review feared is `DISPROVEN` for D11E4's MathLib (`VERIFIED` from the disassembly). One small difference remains: an 81-character result loses its last character in our 80-character copy-out. Whether System 7.5.5's 68K `Dec2Str` does the same is `UNKNOWN`; the probe in the stability plan would answer it, and it does not affect safety.

## 4. Not covered here

- The rest of `BlockStorageServer` was not compared; only the sites the reviews named.

## 5. The fixes (B4 batch 3, owner decision 2026-12-19)

Written by Sonnet, reviewed by Opus (AGENTS.md rule 8). Each site carries a `DEVIATION` comment naming the site.

| Site | Change |
| --- | --- |
| 1 | `BSReqFinished` tests `next` before the unlink write, as site 2 does |
| 2 | none: already guarded in D11E4 |
| 3 | `BSWaitForNotification`: `*status` written only when `status` is not NIL, as in the other branch |
| 4, 5 | `DoFamilyServer`, `DoStoreConnServer`: a failed receive is skipped (`continue`), as `BSExpertTask` does; the assert stays |
| 6 | `ServerBSStoreConnRW`: the request block is freed when `MemListPrepareDescriptorForIO` fails |
| 7 | `ServerBSStoreConnRW` returns `kBSErrNoMemory` when the request block cannot be allocated (D11E4 called `BSDeallocateRequestBlock(0)` and returned 0, success for an I/O that never ran); `BSDeallocateRequestBlock` ignores NIL; `BSAllocateRequestBlock` counts only a block it got |
| 8 | `BSCompleteSync`: if the error list cannot be allocated, the request finishes with `kBSErrNoMemory` and no list; `BSProcessQueue` reports that status for a top-level request (this is the only path that finishes with a status and no list) |
| 9 | `GetReadyStoreForPartition` refuses a 17th component or parent and a failed component allocation (returns 0, as its other failures do) |
| 10 | `ExpertHandleInternalNode` returns `kBSErrNoMemory` when `FindStoreByID` finds nothing; the assert stays |
| 11 | `BSNameRegistryStoreRemove`: the walk stops on an empty list |
| 12 | `BSMPIRequestStoreStateChange`: `*permission` written only when `permission` is not NIL |
| 13 | `DispatchFamilyMessage`: when an iterator call fails, the 20-byte reply is zeroed (same length, so the client protocol is unchanged; no server stack bytes leave). No iterator client is in the repository, so how clients read a failed reply is `UNKNOWN` |

**Tests:** `make check`; full CST and WS-R on all three builds (CST `20261220_231209`, `20261220_231401`, `20261220_231551`; WS-R `20261220_231650`, `20261220_231750`, `20261220_231848`; no new or changed failure); USB storage open, copy and Put Away on the G3 and the 7500 (`20261220_205010_usb_b3drag_g3_pmg3dt`, `20261220_205529_usb_b3drag7500_pm7500`: the nub messages equal the 2026-12-19 runs, and the three copied programs are byte-identical, both forks, type and creator). Whether any site is reached at run time is still `UNKNOWN`: each needs a failure (an allocation, a receive) that these tests do not cause.

> **Archived 2026-12-17 ([ADR-0011](../../decisions/architecture-decision-records/ADR-0011-documentation-structure.md), phase P4), verbatim below this note (only relative link targets re-pointed); not maintained.** The current chronology, one row per stage, is [chronology.md](../../history/chronology.md).

# Mac OS Copland D11E4 Restoration Project — Complete Chronological History & Code Change Ledger

**Project Repository:** `https://github.com/jrpflight/Copland-Restore` (`main` / `develop` GitFlow)  
**Target Operating System:** Apple Mac OS Copland D11E4 (PowerPC 601 / 604e / 750 G3, `pm7500` & Beige G3 `pmg3dt`)  
**Coverage:** Project Inception (Alpha FINAL) through Beta B2-S Beige G3 NuKernel Live Boot (F-09 Fix & F-10 Isolation, 2026-11-24)  
**Active Verified Golden Image:** `copland_b2s_256mb_ram256_tm_qd_copy_wm_navfix.img` (`SHA-256: 38b8fddc7b2da1b8aeca0897ee8f18f7a79c6aa1c0d8589190e36c30cb11c245`)

---

## Executive Chronology Overview

This document records every engineering milestone, architectural restructuring, clean-room C/Python source change, and PowerPC binary patch executed across the Copland D11E4 restoration project, in the **exact chronological order** in which each change occurred. Every code modification is presented as an **Original Block** immediately followed by its **Changed Block**.

| Stage | Milestone / Commit | Primary Engineering Achievement | Key Artifacts / Binaries Changed |
| :--- | :--- | :--- | :--- |
| **Phase 1** | **Alpha FINAL (A1–A4)** | Booted Copland D11E4 on DingusPPC `pm7500`, built LLNub harness, `elf2pef.py`, `hfs_inject_pef.py`, and 9 clean-room PEF servers | `dingusppc_copland.patch`, `elf2pef.py`, 9 C servers |
| **Phase 2** | **Beta B1 ("Tidewater")** | Resource-fork `fmnu` rebuild (`Spaz` → `Tidewater`) & Beige G3 (`pmg3dt`) Open Firmware 2.0f1 boot shim | `patch_spaz_to_tidewater.py`, `gossamer_of20f1_boot_shim.fs` |
| **Phase 3** | **Beta B2 ("Outer Banks")** | `Spaz` → `Outer Banks`, 7 `List.cp` loop asserts, 3 `FSObject.cp` save asserts, `Copy.cp:1463` assert | `patch_finder_list_loops.py`, `patch_finder_fsobj_save.py`, `patch_finder_copy_resolve.py` |
| **Phase 4** | **Commit `282ac17`** (2026-11-22) | Clean-room Git repository restructuring with CMake, Makefile, CI workflows, and ADRs 0001–0005 | 98 tracked files (`6,615` lines) |
| **Phase 5** | **Commit `fcb12b6`** (2026-11-24) | ADR-0006 CFM import reconciliation, `B2S_Drivers` OHCI MMIO driver, `page_allocator.c` hardening, isolated B2-S stress env | `a3_common.h`, `block_storage_server.c`, `page_allocator.c`, `b2s_drivers.c`, `copland_stress_env.py` |
| **Phase 6** | **B2-S Base Image Breakthroughs** | `256 MB` HFS expansion (`MemoryTempMem.c:96`), `128/256 MB` RAM unlock (`MemAllocatorGlobals`), `TimeManager.c:323` fix | `copland_b2s_256mb_ram256_tmfix.img` |
| **Phase 7** | **Commit `82532bb`** (2026-11-24) | Standardized adversarial stress suite (`STRESS-01`..`STRESS-06`), Failure Ledger, `sync_to_github.sh` | `run_b2s_standardized_stress.py`, `B2S_Standardized_Stress_Failure_Ledger.md` |
| **Phase 8** | **Commit `30af5e3`** (2026-11-24) | `32 MB` fresh-NVRAM survival, `16 MB` Sad Picasso Mac floor (**F-03**), automated framebuffer Sad-Mac/freeze detector (`0xFB01`/`0xFB02`) | `copland_stress_env.py` |
| **Phase 9** | **Commits `b31859b` & `3425a1a`** | Dissected & promoted **F-01** (`QuickDraw` `_eDisposePixPat`) and **F-02** (`Finder` `TCopy::CheckBeingCopied` DSI); Phase 2 (`STRESS-07`..`10`) isolated **F-04** | `copland_b2s_256mb_ram256_tm_qd_copyfix.img`, `run_b2s_phase2_stress.py` |
| **Phase 10** | **Commit `528225a`** (2026-11-24) | Dissected & promoted paired **F-04** (`Window Manager` 2-hop fix); Phase 3 (`STRESS-11`..`13`) isolated **F-05** (`Nav` `TVolume.cp:757`) | `copland_b2s_256mb_ram256_tm_qd_copy_wmfix.img`, `run_b2s_phase3_stress.py` |
| **Phase 11** | **Commit `bc50eb8`** (2026-11-24) | Dissected & promoted **F-05** + **F-06** (`Dialog Manager` `GetDialogItemPtr`), unlocking Platinum Navigation Services Save-PDD; fixed BMP flush race | `copland_b2s_256mb_ram256_tm_qd_copy_wm_navfix.img`, `copland_stress_env.py` |
| **Phase 12** | **Commit `298bc6f`** (2026-11-24) | End-to-end QuickDraw GX PDD disk write (`STRESS-11B`, `testpdd` verified on HFS); Beige G3 `pmg3dt` OF 2.0f1 bring-up (`STRESS-G3-01`/`02`) isolated **F-08** (`AnimateLogo` loop) | `B2S_Standardized_Stress_Failure_Ledger.md`, `Copland_Project_Chronological_History.md` |
| **Phase 13** | **Beige G3 F-08 Fix** (2026-11-24) | Fixed **F-08** live on `pmg3dt` via `/AAPL,boot-display` proxy in `gossamer_of20f1_boot_shim.fs` (zero binary patches); cleared `Mac OS Loader` into `startTurnOnMMU` & isolated **F-09** (`0x0040A6E8`); added Permanent Rule 21 | `gossamer_of20f1_boot_shim.fs`, `B2S_Standardized_Stress_Failure_Ledger.md`, `Copland_Project_Chronological_History.md` |
| **Phase 14** | **Beige G3 NuKernel Boot (F-09 Fix)** (2026-11-24) | Dissected & fixed **F-09** (`BAT1`/`SDR1` misalignment in OF `claim` bump allocators); **Copland NuKernel booted live on Beige G3 `pmg3dt`** (`MSR=0x3030`, `LLNub` handshake); isolated **F-10** (`0xC0055BD0` idle wait) | `gossamer_of20f1_boot_shim.fs`, `B2S_Standardized_Stress_Failure_Ledger.md`, `Copland_Project_Chronological_History.md` |

---

## Stage 1 — Alpha FINAL (Milestones A1–A4): Emulation Bring-Up & Clean-Room Toolchain

The project began by bringing Apple's unreleased **Mac OS Copland D11E4** (1996 developer preview) to a reproducible Platinum desktop inside **DingusPPC** (`pm7500`, ROM `9630C68B`) with live LLNub serial debugging over `ttya`.

Key deliverables established during Alpha FINAL:
1. **Emulator Patch (`tools/scripts/dingusppc_copland.patch`):** Enabled Copland D11E4 `pm7500` boot stability, serial LLNub socket capture, and deterministic framebuffer capture via `F12` (`/tmp/frame.bmp`).
2. **PowerPC 601 CFM/PEF Cross-Toolchain (`tools/binary-analysis/elf2pef.py` & `tools/image-analysis/hfs_inject_pef.py`):** Compiled standard C source via `powerpc-linux-gnu-gcc` into big-endian ELF and converted it into authentic Apple `Joy!peff` (`pwpc`) Code Fragment Manager (CFM) containers with valid export hash tables and relocations, then injected them non-destructively into HFS data forks while preserving resource forks untouched.
3. **9 Clean-Room PEF System Servers & Allocators:** Reconstructed `PageAllocator`, `PoolAllocator`, `LocalDiagnostics`, `BlockStorageServer`, `DeviceManagerServer`, `FramebufferServer`, `ProcessServer`, `ServerMgr`, and `B2S_Drivers`.

---

## Stage 2 — Beta B1 ("Tidewater"): Finder Resource Fork Rebuild & Beige G3 Boot Shim

### 2.1 Rebranding the Debug Menu (`Spaz` → `Tidewater`)

Copland D11E4's Finder contains a `fmnu` resource labeling the special menu `"Spaz"`. Because `"Tidewater"` is 4 bytes longer than `"Spaz"`, a naive in-place byte edit corrupts the Macintosh Resource Fork data map. `tools/reverse-engineering/patch_spaz_to_tidewater.py` parsed the Resource Fork header (`doff, moff, dlen, mlen`), rebuilt the data section, recalculated all resource map offsets, and updated the HFS catalog resource-fork length.

**Original Resource Payload (`Finder` `fmnu` resource):**
```text
Pascal string (6 bytes):  04 53 70 61 7a 00    ("\x04Spaz\x00")
```

**Changed Resource Payload (`patch_spaz_to_tidewater.py`):**
```text
Pascal string (10 bytes): 09 54 69 64 65 77 61 74 65 72    ("\x09Tidewater")
(+4 bytes; all subsequent resource map offsets and moff/dlen header fields recalculated)
```

### 2.2 Beige G3 (`pmg3dt`) Open Firmware 2.0f1 Boot Shim

Booting Copland D11E4 on Beige G3 Gossamer (`pmg3dt`, Open Firmware 2.0f1) required an Open Firmware Forth shim (`tools/boot/gossamer_of20f1_boot_shim.fs`) providing virtual (`0x10000000`) and physical (`0x02000000`) bump allocators for non-zero alignment `claim` calls before booting `scsi/sd@0:2`.

---

## Stage 3 — Beta B2 ("Outer Banks"): Finder Stability Patches

During Beta B2, the menu label was updated to `"Outer Banks"` (`patch_spaz_to_outer_banks.py`, `\x04Spaz\x00` → `\x0bOuter Banks`, +6 bytes), and 5× endurance stress testing uncovered **11 debug-only assert traps** inside Copland's `Finder` PEF (`List.cp`, `FSObject.cp`, and `Copy.cp`).

### 3.1 `List.cp` Loop-Check Asserts (`patch_finder_list_loops.py`, 7 sites, 28 bytes)

Seven debug loop-check traps inside `Finder` `List.cp` (`TList::~TList` line 194, `TList::Insert` line 319, `TList::RemoveNoTrimNoUnregister` line 403, `TList::RemoveNoTrim` line 426, `TList::AssertNoLoops`, `TList::Sort` line 653, and `TObjectList::DeleteAllNoTrim` line 918) were bypassed in-place (`code+0x2418`..`code+0x38fc`).

### 3.2 `FSObject.cp` Save Asserts (`patch_finder_fsobj_save.py`, 3 sites, 12 bytes)

Three conditional `beq` traps in `TFSObject::Save()` (`FSObject.cp` lines `2768`, `2775`, `2779` at `code+0x73fa0`, `code+0x74018`, `code+0x74040`) were replaced with unconditional branches (`beq` → `b`) to skip debug halts and execute the existing save path.

### 3.3 `Copy.cp:1463` Disk-Space Resolution Assert (`patch_finder_copy_resolve.py`, 4 bytes)

**Original PowerPC Code (`Finder` `TCopy::ResolveDiskSpace`, `code+0x0b5700..0x0b5714`):**
```asm
0x0b5700: cmplwi r23, 0
0x0b5704: bne    0x0b5718        ; 40 82 00 14  (falls into DebugAssert at line 1463 if r23 == 0)
0x0b5708: mr     r3, r28
0x0b570c: li     r4, 1463
0x0b5710: bl     0x1dcc          ; Finder DebugAssert
```

**Changed PowerPC Code (`patch_finder_copy_resolve.py`):**
```asm
0x0b5700: cmplwi r23, 0
0x0b5704: b      0x0b5718        ; 48 00 00 14  (unconditional skip over debug-only assert)
```

---

## Stage 4 — Commit `282ac17` (2026-11-22): Clean-Room Repository Restructuring

Commit `282ac17498d2c01f7c9b4c75085f629a6fc026f4` established the clean-room `copland-os/` Git repository (`98` tracked files, `6,615` insertions) with CMake (`CMakeLists.txt`, `CMakePresets.json`), `Makefile` (`make check` / `make debug`), GitHub Actions CI workflows (Linux, Windows, tests), Architecture Decision Records (`ADR-0001` through `ADR-0005`), and strict separation of proprietary ROMs/disk images outside the Git tree.

---

## Stage 5 — Commit `fcb12b6` (2026-11-24): ADR-0006 CFM Import Reconciliation, `B2S_Drivers` OHCI MMIO & Allocator Hardening

Commit `fcb12b68f945494010d7748b9f4441c582d40f5c` (`48` files changed, `+4,088 / -342`) reconciled our clean-room C servers against the ground-truth Apple Copland D11E4 CFM import tables (`ADR-0006`), added the full `B2S_Drivers` USB OHCI MMIO driver + host unit/integration tests, hardened `page_allocator.c`, and created the isolated Beta B2-S stress environment (`tests/b2s_stress_env/copland_stress_env.py`).

### 5.1 Reconciling Kernel IPC & Device Notification Imports (`include/copland/a3_common.h`)

**Original Code (`282ac17`):**
```c
/* External NuKernel / CFM service imports */
extern OSStatus CurrentAddressSpaceID(void);
extern OSStatus CreateArea(AddressSpaceID space, LogicalAddress *base, ByteCount size,
                           OptionBits opts, OptionBits prot, AreaID *outArea);
extern OSStatus DeleteArea(AreaID area);
extern OSStatus RegisterAdminPort(FourCharCode serviceTag, PortID *outPort);
extern OSStatus ReceiveAdminMessage(PortID port, void *buf, ByteCount bufLen, ByteCount *outLen);
extern OSStatus SendAdminReply(PortID port, OSStatus status, const void *buf, ByteCount len);
extern OSStatus RegistryEntryIDInit(RegEntryID *id);
extern OSStatus RegistryPropertyGet(const RegEntryID *entry, const char *propName, void *val, ByteCount *size);
extern OSStatus NotifyDeviceEvent(FourCharCode familyID, uint32_t eventCode, uint32_t refCon);
```

**Changed Code (`fcb12b6` — reconciled to ADR-0006 ground-truth CFM libraries):**
```c
/* Ground-truth Apple Copland D11E4 CFM service imports (verified in ADR-0006) */
extern OSStatus CurrentAddressSpaceID(void);
extern OSStatus CreateArea(AddressSpaceID space, LogicalAddress *base, ByteCount size,
                           OptionBits opts, OptionBits prot, AreaID *outArea);
extern OSStatus DeleteArea(AreaID area);

/* Kernel IPC primitives (CFM library: Kernel) */
extern OSStatus CreatePort(FourCharCode serviceTag, PortID *outPort);
extern OSStatus ReceiveMessageSync(PortID port, void *buf, ByteCount bufLen, ByteCount *outLen);
extern OSStatus AcceptMessage(PortID port, OSStatus status, const void *buf, ByteCount len);

/* AdminMessagePort helper (CFM library: AdminMessagePort) */
extern uint32_t AMPGetMessageType(const void *msgBuf, ByteCount msgLen);

/* NameRegistryLib & DeviceNotification (CFM libraries: NameRegistryLib, DeviceNotification) */
extern OSStatus RegistryEntryIDInit(RegEntryID *id);
extern OSStatus RegistryPropertyGet(const RegEntryID *entry, const char *propName, void *val, ByteCount *size);
extern OSStatus DevNNotifyEvents(FourCharCode familyID, uint32_t eventCode, uint32_t refCon);
extern OSStatus DevNRegisterInterestIn(FourCharCode familyID, PortID port, uint32_t refCon);
```

### 5.2 Updating `BlockStorageServer` Calls (`source/copland/drivers/block_storage_server.c`)

**Original Code (`282ac17`):**
```c
OSStatus BSMPIRequestStoreStateChange(BSStoreRecord *s, uint32_t newState) {
    if (!s) return kParamErr;
    s->accessState = newState;
    return NotifyDeviceEvent(TheFamilyDescription.familyID, newState, s->storeID);
}
```

**Changed Code (`fcb12b6`):**
```c
OSStatus BSMPIRequestStoreStateChange(BSStoreRecord *s, uint32_t newState) {
    if (!s) return kParamErr;
    s->accessState = newState;
    return DevNNotifyEvents(TheFamilyDescription.familyID, newState, s->storeID);
}
```

*(Identical `NotifyDeviceEvent` → `DevNNotifyEvents` updates were applied across `BSStoreFlush`, `BSCPIRequestContainerStateChange`, `BSMPIStartBackgroundTask`, and `BSMPINotifyFamilyStoreChangedState`.)*

### 5.3 Hardening `PageAllocator` Against Null/Misaligned Inputs & Area Leaks (`source/copland/kernel/page_allocator.c`)

**Original Code (`282ac17`):**
```c
static void PushRangeToFreeList(PageAllocatorHeader *hdr, LogicalAddress start, ByteCount size) {
    COPLAND_ASSERT(((uintptr_t)start & kPageMask) == 0, kSourceFile, 120);
    COPLAND_ASSERT((size & kPageMask) == 0, kSourceFile, 121);
    uint8_t *cur = (uint8_t *)start;
...
static OSStatus Grow(PageAllocatorHeader *hdr, ByteCount growSize) {
    COPLAND_ASSERT(hdr->magic == kPageAllocatorHeaderMagic, kSourceFile, 160);
    COPLAND_ASSERT((growSize & kPageMask) == 0, kSourceFile, 161);
    COPLAND_ASSERT(growSize > 0, kSourceFile, 162);
```

**Changed Code (`fcb12b6`):**
```c
static void PushRangeToFreeList(PageAllocatorHeader *hdr, LogicalAddress start, ByteCount size) {
    if (((uintptr_t)start & kPageMask) != 0 || (size & kPageMask) != 0) {
        COPLAND_ASSERT(false, kSourceFile, 120);
        return;
    }
    uint8_t *cur = (uint8_t *)start;
...
static OSStatus Grow(PageAllocatorHeader *hdr, ByteCount growSize) {
    if (!hdr || hdr->magic != kPageAllocatorHeaderMagic ||
        (growSize & kPageMask) != 0 || growSize == 0) {
        return kParamErr;
    }
    if (hdr->backingAreaID != 0 && hdr->grownAreaCount >= kPageAllocatorMaxGrowAreas) {
        return kMemFullErr;
    }
```

---

## Stage 6 — Beta B2-S Base Image Breakthroughs (`copland_b2s_256mb_ram256_tmfix.img`)

Before building the adversarial stress suite, three foundational OS blockers were solved on the disk image (recorded in `patch_manifest.json`):

1. **Resolved Universal `MemoryTempMem.c:96` Crash (Zero Binary Patches):** Probed `Kernel::CreateArea` return value `0xF500FFDE` (`-184483874` = NuKernel `0xF500` + Mac OS `dskFulErr` `-34`). Copland's boot VM subsystem allocated `~56.5 MB` of swap files on every boot, leaving only `8.2 MB` free on the original `120 MB` volume. Expanding `Copland HD` to **`256 MB`** (`524,288` sectors, `4096 B` allocation blocks, preserving `MacOSPrep`, boot blocks, 497 files / 48 dirs, and setting `drFndrInfo[5] = drFndrInfo[0]`) yielded `140.8 MB` free at desktop and immediately unlocked `4/5` native `APPL` survival.
2. **Patched `TimeManager.c:323` (`RmvTime`, disk `0x0398e07c`):** `StartupOpenTptATBC` called `RmvTime()` on a zeroed `TMTask` (`tmTaskContextPtr == 0`), tripping a debug-only assert right before a clean exit (`b 0xb18`).

**Original PowerPC Code (`TimeManager` PEF `0x01e09400`, disk `0x0398e07c`):**
```asm
0x0398e07c: 80 e2 ff e8   lwz  r7, -24(r2)     ; enters DebugAssert(TimeManager.c:323)
```

**Changed PowerPC Code:**
```asm
0x0398e07c: 48 00 01 1c   b    0xb18           ; clean return -> 5/5 native APPL survival
```

3. **Broke the `64 MB` RAM Ceiling (`128 MB` & `256 MB` Live-Verified):** Live LLNub + `dingusdbg>` tracing at `128 MB` caught `Dispatcher: No kernel stacks available!` at `t = 2.87s` caused by `InitializePageMappings()` (`12 B/page`, `384 KB` at `128 MB`) overflowing the 4 static `256 KB` BSS buffers in `MemAllocatorGlobals` (`PEF 0x029d8600`, `totalSize = 0x100008`). Expanding `MemAllocatorGlobals` to `4 × 1 MB` (`totalSize = 0x400008`), `MemAllocators` (`0x029df7a0`) chunk sizes to `1 MB`, and `Mac OS Loader` `initializePermanentPool` (`0x01ca7f60`) to `2 MB` unlocked clean desktop boots at both `128 MB` and `256 MB` RAM (`0` faults).

---

## Stage 7 — Commit `82532bb` (2026-11-24 20:04 UTC): Standardized Adversarial Stress Suite (`STRESS-01`..`06`) & Failure Ledger

Commit `82532bb` (`3` files, `+659` lines) added:
- `tests/b2s_stress_env/run_b2s_standardized_stress.py`: 6 adversarial failure-forcing suites (`STRESS-01` concurrent 5-app launch, `STRESS-02` 275-item `System Libraries` view-mode storm, `STRESS-03` HFS `Cmd+N` ×5 + overlapping `Cmd+D` ×4 duplication thrash, `STRESS-04` `32 MB` low-RAM starvation, `STRESS-05` `256 MB` multi-CPU `604e` & `750` G3 torture, `STRESS-06` ADB input flood fuzz).
- `documentation/testing/B2S_Standardized_Stress_Failure_Ledger.md`: Machine-grounded failure ledger recording **F-01** (`0x0451` QuickDraw `Ports.c:1561`), **F-02** (`0x044d` PowerPC DSI `0x0300` at `PC = 0x6fc9c0ac`), and initial `STRESS-04` (`0x07FE03D8` loop).
- `tools/scripts/sync_to_github.sh`: One-command Git bundle sync helper for Fedora → `develop` PRs.

---

## Stage 8 — Commit `30af5e3` (2026-11-24 20:46 UTC): `32 MB` / `16 MB` RAM Floor & Framebuffer Sad-Mac/Freeze Detector

Retesting `STRESS-04` (`32 MB`) with freshly initialized NVRAM eliminated the `0x07FE03D8` loop completely and booted `32 MB` + `GXSlidemaster` with `0` faults. Dropping further to **`16 MB` (`STRESS-04B`)** hit Copland's **Sad Picasso Mac** halt before LLNub attached: `FATAL Error: Memory allocation failed (4194336) permanent pool` (**F-03**, `0x00400020` = `4 MB + 32 B` from `MemAllocatorGlobals`), establishing the patched image's `32 MB`–`256 MB` operational RAM envelope.

Because pre-LLNub Sad Mac halts produced `events == 0`, commit `30af5e3` hardened `copland_stress_env.py` with automated framebuffer classification (`0xFB01` `SAD_MAC_HALT` / `BLACK_SCREEN_HALT` / `NO_MENU_BAR_STALL`, verified `34/34 DESKTOP_OK` and `3/3 SAD_MAC_HALT` across all 37 PNGs), SHA-256 freeze detection (`0xFB02`), `16 MB` bank mapping, and RAM-matched NVRAM seeding.

**Original Code (`tests/b2s_stress_env/copland_stress_env.py`, commit `fcb12b6`):**
```python
def ram_mb_to_bank_args(ram_mb: int) -> list[str]:
    mapping = {
        32: ["--rambank1_size", "32"],
        64: ["--rambank1_size", "64"],
        128: ["--rambank1_size", "128"],
        256: ["--rambank1_size", "128", "--rambank2_size", "128"],
    }

def classify_llnub_events(events: list[dict[str, Any]]) -> tuple[str, list[dict[str, Any]]]:
    fatal = [e for e in events if e["type_hex"] in ("0x044d", "0x044c")]
    asserts = [e for e in events if e["type_hex"] == "0x0451"]
    if fatal:
        return "FATAL_EXCEPTION", fatal + asserts
    if asserts:
        return "DEBUG_ASSERT_HALT", asserts
    return "SURVIVED", []
```

**Changed Code (`tests/b2s_stress_env/copland_stress_env.py`, commit `30af5e3`):**
```python
def ram_mb_to_bank_args(ram_mb: int) -> list[str]:
    mapping = {
        16: ["--rambank1_size", "16"],
        32: ["--rambank1_size", "32"],
        64: ["--rambank1_size", "64"],
        128: ["--rambank1_size", "128"],
        256: ["--rambank1_size", "128", "--rambank2_size", "128"],
    }

def classify_llnub_events(
    events: list[dict[str, Any]],
    fb_faults: list[dict[str, Any]] | None = None,
) -> tuple[str, list[dict[str, Any]]]:
    fatal = [e for e in events if e["type_hex"] in ("0x044d", "0x044c")]
    asserts = [e for e in events if e["type_hex"] == "0x0451"]
    fb_list = list(fb_faults or [])
    if fatal:
        return "FATAL_EXCEPTION", fatal + asserts + fb_list
    if asserts:
        return "DEBUG_ASSERT_HALT", asserts + fb_list
    if fb_list:
        statuses = {f.get("status") for f in fb_list}
        if "SAD_MAC_HALT" in statuses:
            return "SAD_MAC_HALT", fb_list
        if "BLACK_SCREEN_HALT" in statuses:
            return "BLACK_SCREEN_HALT", fb_list
        if "FRAMEBUFFER_FREEZE" in statuses:
            return "FRAMEBUFFER_FREEZE", fb_list
        return "NO_MENU_BAR_STALL", fb_list
    return "SURVIVED", []
```

---

## Stage 9 — Commits `b31859b` & `3425a1a` (2026-11-24 21:11–21:27 UTC): Dissecting & Promoting F-01 and F-02 + Phase 2 Suite (`STRESS-07`..`10`)

### 9.1 Failure F-01: QuickDraw `_eDisposePixPat` (`Ports.c:1561`, Disk `0x02f64ec0`)

Static disassembly of `QuickDraw` PEF `0x02f3b600` (`sec[0]` @ `0x02f3e280`) proved `_eDisposePixPat(PixPatHandle pat)` already contained a clean production `if (pat == NULL) return;` guard immediately after the debug assert (`0x26c7c..0x26c84`).

**Original PowerPC Code (`QuickDraw` `_eDisposePixPat`, `code+0x26c38..0x26c84`, disk `0x02f64ec0`):**
```asm
0x26c38: lwz    r3, 104(r1)     ; r3 = pat
0x26c3c: cmplwi r3, 0
0x26c40: beq    0x26c48         ; 41 82 00 08 -> enters DebugAssert("qd  ", "pat != 0", 1561)
0x26c44: b      0x26c78
...
0x26c78: lwz    r3, 104(r1)     ; existing production NULL guard
0x26c7c: cmplwi r3, 0
0x26c80: bne    0x26c88
0x26c84: b      0x26f3c         ; clean early return
```

**Changed PowerPC Code (`0x02f64ec0`, 4 bytes):**
```asm
0x26c40: beq    0x26f3c         ; 41 82 02 fc -> jump directly to clean early return
```

### 9.2 Failure F-02: `Finder` `TCopy::CheckBeingCopied` Use-After-Free DSI (Disk `0x0111ec80`)

Mapping `Finder` PEF `0x1064600` (`sec[0]` @ `0x106a020`) to its live virtual code base `0x6fb23a20` (`PEF 0x6fb1e000 + 0x5a20`) matched `PC = 0x6fc9c0ac` (`__ptr_glue` at `code+0x17868c`), `LR = 0x6fbd869c` (`TCopy::CheckBeingCopied` at `code+0xb4c7c`), and `CTR = 0x6fbd6450` (`TCopyBehavior::ClassData` at `code+0xb2a30`) to the single byte. Tracing `TCopy::~TCopy()` (`code+0xb4b20..0xb4c2c`) showed it neither zeroed `40(r30)` nor cleared `TCopyBehavior::fCopy` before `operator delete`, leaving stale `0x00000420` (Mac LowMem) to pass `cmplwi r0, 0` and fault with `r12 = 0xFFFFFFFF`.

**Original PowerPC Code (`Finder` `TCopy::CheckBeingCopied`, `code+0xb4c60..0xb4c6c`, disk `0x0111ec80`):**
```asm
0xb4c60: lwz    r0, 40(r3)      ; 80 03 00 28  (loads stale 0x00000420)
0xb4c64: cmplwi r0, 0           ; 28 00 00 00  (passes because 0x420 != 0)
0xb4c68: beq    0xb4c84         ; 41 82 00 1c
0xb4c6c: lwz    r3, 40(r3)      ; 80 63 00 28  (redundant reload)
```

**Changed PowerPC Code (`0x0111ec80`, 16 bytes — zero size change):**
```asm
0xb4c60: lwz     r3, 40(r3)         ; 80 63 00 28  (load directly into r3)
0xb4c64: rlwinm. r0, r3, 0, 0, 11   ; 54 60 00 17  (r0 = r3 & 0xFFF00000; sets CR0)
0xb4c68: ble     0xb4c84            ; 40 81 00 1c  (rejects NULL, LowMem < 1 MB, and >= 2 GB / 0xFFFFFFFF)
0xb4c6c: nop                        ; 60 00 00 00
```

Both patches were promoted into read-only golden revision `copland_b2s_256mb_ram256_tm_qd_copyfix.img` (`SHA-256: eddfe9b9...`), and live retests of **both `STRESS-01` and `STRESS-03`** passed **`SURVIVED` (`0` faults)**.

### 9.3 Phase 2 Subsystem Stress Battery (`run_b2s_phase2_stress.py`, `STRESS-07`..`10`)

Commit `3425a1a` pointed `DEFAULT_GOLDEN_IMG` to the new golden image and added `STRESS-07` (Display Color-Depth Switching — `SURVIVED`), `STRESS-08` (`PDDMaker GX` + `GXSlidemaster`), `STRESS-09` (Finder Alias/Find/Trash), and `STRESS-10` (Open Transport / Multi-CP Concurrency — `SURVIVED`). Both `STRESS-08` and `STRESS-09` triggered **Failure F-04**: `0x0451` `Asked to convert an invalid WindowRef` in Window Manager PEF `0x039fa600`.

---

## Stage 10 — Commit `528225a` (2026-11-24 22:00 UTC): Paired F-04 Window Manager Fix & Phase 3 Suite (`STRESS-11`..`13`)

Dissecting Window Manager PEF `0x039fa600` (`sec[0]` @ `0x039fd620`) revealed a **two-hop debug-assert chain** where both functions already had production error returns immediately after their debug halts.

### 10.1 F-04 Hop 1: `WindowRefToWindowData` (`:Source:WindowReference.c`, Disk `0x03a1aa30`)

**Original PowerPC Code (`Window Manager` `code+0x1d40c..0x1d42c`):**
```asm
0x1d40c: cmpwi  r3, 0
0x1d410: bne    0x1d41c         ; 40 82 00 0c -> calls DebugStr("Asked to convert an invalid WindowRef")
0x1d414: lwz    r3, 56(r1)
0x1d418: b      0x1d430
0x1d41c..0x1d424:               ; DebugStr(...) -> halts into LLNub
0x1d42c: li     r3, 0           ; existing production return NULL
```

**Changed PowerPC Code (`0x03a1aa30`, 4 bytes):**
```asm
0x1d410: bne    0x1d42c         ; 40 82 00 1c -> jump directly to production return NULL
```

### 10.2 F-04 Hop 2: `_eGetWindowCollectionItem` (`:Source:WindowAccessors.c:1098`, Disk `0x03a0283c`)

Testing Hop 1 live immediately exposed its caller `_eGetWindowCollectionItem` asserting `theWindow != 0` right before returning `paramErr` (`-50`).

**Original PowerPC Code (`Window Manager` `code+0x5218..0x5260`):**
```asm
0x5218: cmplwi  r4, 0
0x521c: beq     0x5224          ; 41 82 00 08 -> calls DebugAssert("theWindow != 0", 1098)
0x5220: b       0x5264
...
0x5258: li      r3, -50         ; existing production return paramErr (-50)
```

**Changed PowerPC Code (`0x03a0283c`, 4 bytes):**
```asm
0x521c: beq     0x5258          ; 41 82 00 3c -> jump directly to production return paramErr (-50)
```

Promoting both hops into `copland_b2s_256mb_ram256_tm_qd_copy_wmfix.img` (`SHA-256: d5d3c9b0...`) made **both `STRESS-08` and `STRESS-09` pass `SURVIVED` (`0` faults)** (`10/10` Phase 1–2 suites passing). Phase 3 (`run_b2s_phase3_stress.py`, `STRESS-11`..`13`) then passed `STRESS-12` (Trash-with-Files) and `STRESS-13` (Control Panels/Sound/Apple Menu) with `0` faults, while **`STRESS-11`** (`GXSlidemaster` → `Print to: PDDMaker GX 1.2` → `[Save]`) isolated **Failure F-05** (`Nav: 'fHasSystemFolder' failed`, `:Utilities:TVolume.cp:757`).

---

## Stage 11 — Commit `bc50eb8` (2026-11-24 22:12 UTC): F-05 + F-06 Promotion (Unlocking Navigation Services Save-PDD) & BMP Flush Hardening

### 11.1 Failure F-05: Navigation Services `VolumeCache::Synchronize` (`TVolume.cp:757`)

Disassembly of `VolumeCache::Synchronize(const GetVolParmsInfoBuffer&)` in both Navigation Services PEF copies (`0x0285f600` and `0x02a54600`) revealed that `fHasSystemFolder` checked System 7's `ioVFndrInfo[0]` (`122(r7)`) instead of Copland's `ioVFndrInfo[5]` (`142(r7)`), even though the very next instructions (`0x8de8..0x8df4`) loaded `ioVFndrInfo[5]` into `this->fSystemFolderID` and returned `noErr`.

**Original PowerPC Code (`Nav` PEF `0x0285f600` `code+0x8da4` / disk `0x02868424`, and PEF `0x02a54600` `code+0x52a84` / disk `0x02aa7104`):**
```asm
0x8da0: cmpwi   cr7, r6, 0
0x8da4: bne     cr7, 0x8de0     ; 40 9e 00 3c -> falls into DebugAssert("Nav: 'fHasSystemFolder' failed", 757)
...
0x8de8: addi    r4, r4, 122     ; &ioVFndrInfo[0]
0x8dec: lwz     r5, 20(r4)      ; r5 = ioVFndrInfo[5] (Copland blessed Mac OS Folder!)
0x8df4: stw     r5, 40(r6)      ; this->fSystemFolderID = ioVFndrInfo[5]
```

**Changed PowerPC Code (`0x02868424` and `0x02aa7104`, 4 bytes each):**
```asm
0x8da4: b       0x8de0          ; 48 00 00 3c -> jump directly to Copland ioVFndrInfo[5] load
```

### 11.2 Failure F-06: Dialog Manager `GetDialogItemPtr` (`:DialogsAuxInfo.c:372`, Disk `0x023b54d0`)

Testing F-05 live eliminated `TVolume.cp:757` and exposed `GetDialogItemPtr` (`Dialog Manager` PEF `0x023b1600`, `sec[0]` @ `0x023b32a0`) tripping a purely advisory `theDialog->numNestedCallsToSetupItemList > 0` debug assert right before its bounds-checked `&itemList[itemIndex]` lookup.

**Original PowerPC Code (`Dialog Manager` `GetDialogItemPtr`, `code+0x2228..0x2268`, disk `0x023b54d0`):**
```asm
0x2228: lhz     r4, 58(r3)      ; theDialog->numNestedCallsToSetupItemList
0x222c: cmpwi   r4, 0
0x2230: ble     0x2238          ; 40 81 00 08 -> enters DebugAssert(DialogsAuxInfo.c:372)
0x2234: b       0x2268
...
0x2268: lwz     r3, 88(r1)      ; bounds-checked itemList[itemIndex] lookup
```

**Changed PowerPC Code (`0x023b54d0`, 4 bytes):**
```asm
0x2230: b       0x2268          ; 48 00 00 38 -> jump directly to bounds-checked itemList lookup
```

Testing **F-05 + F-06** live on `STRESS-11` cleanly rendered Copland D11E4's full Platinum **Navigation Services Save-PDD** dialog (`Desktop`, `Copland HD`, `PDDMaker GX`, `Save as: Untitled PDD`, `[Eject]`, `[Desktop]`, `[Cancel]`, `[Save]`), and both patches were promoted into the active read-only golden image `copland_b2s_256mb_ram256_tm_qd_copy_wm_navfix.img` (`SHA-256: 38b8fddc...`).

### 11.3 Hardening `/tmp/frame.bmp` Flush Synchronization (`tests/b2s_stress_env/copland_stress_env.py`, Commit `bc50eb8`)

**Original Code (`30af5e3`):**
```python
        for _ in range(40):
            if self.bmp_path.exists() and self.bmp_path.stat().st_size > 1000:
                break
            time.sleep(0.05)
```

**Changed Code (`bc50eb8` — waits for stable full-frame 640×480 BMP size):**
```python
        prev_sz = -1
        for _ in range(60):
            if self.bmp_path.exists():
                sz = self.bmp_path.stat().st_size
                if sz >= 921600 and sz == prev_sz:
                    break
                prev_sz = sz
            time.sleep(0.05)
```

---

## Stage 12 — Commit `298bc6f` (2026-11-24 22:32 UTC): End-to-End QuickDraw GX PDD Disk Write (`STRESS-11B`) & Beige G3 (`pmg3dt`) Stress Bring-Up (`F-08`)

### 12.1 End-to-End QuickDraw GX PDD File Write (`STRESS-11B`, `pm7500`)

Building on the F-05 + F-06 Navigation Services and Dialog Manager fixes promoted in commit `bc50eb8`, `STRESS-11B` executed a complete end-to-end QuickDraw GX print-to-disk workflow on the active golden image (`copland_b2s_256mb_ram256_tm_qd_copy_wm_navfix.img`):

1. Launched `GXSlidemaster` → `File -> Print...` (`Print to: PDDMaker GX 1.2`).
2. Typed `1` in `Copies:` (`03_copies_set_to_1.png`) and clicked `[Save]`.
3. Entered `testpdd` in Navigation Services (`06_nav_typed_testpdd.png`) and pressed `Return` to spool and write the Portable Digital Document to `Copland HD` (`07_after_pdd_spool_complete.png`).
4. **Verdict:** **`SURVIVED` (`0` faults)** — bringing `pm7500` stress coverage to **13/13** passing suites. Raw HFS image inspection verified `4` physical hits for `b'testpdd'`: `3` in the HFS catalog B-tree (`0x211e95`, `0x22e96b`, `0x22ea17`) and `1` in allocated data blocks (`0x7dbda29`).

### 12.2 Beige G3 (`pmg3dt`, Gossamer, OF 2.0f1) Stress Bring-Up (`STRESS-G3-01` / `STRESS-G3-02`) & Failure F-08 Dissection

Shifting Beta B2-S stress testing to the Beige G3 (`pmg3dt`, ROM `79D68D63`, Open Firmware 2.0f1) at `64 MB` (`STRESS-G3-01`) and `128 MB` (`STRESS-G3-02`) via `copland-os/tools/boot/gossamer_of20f1_boot_shim.fs` proved that `MacOSPrep` → `Mac OS Loader` → `Hello from the Tertiary Loader!` and **all `70+` NuKernel fragments** (`0xC0000000..0xC0314000`, `2 MB` Permanent Pool at `0xC4000000`, `4 MB` `MemAllocatorGlobals` at `0xC4200000`, and `1 MB` vector/page space at `0xCFF00000`) load cleanly across `40` SCSI CDBs.

Live `dingusdbg>` disassembly then isolated **Failure F-08** inside `Mac OS Loader` (disk base `0x1c9f600`, `AnimateLogo` at disk `0x1ca9f10`): right before `showLogo()` (`VA 0x0000B0E0`) and `GetOFTree()` (`VA 0x0000EC40`) / NuKernel entry, `TertiaryLoaderMain()` loops calling `AnimateLogo()`, which returns early without decrementing `gLogoFramesRemaining` whenever Open Firmware's `screen` handle (`gScreenIH`) is `0` or `-1`.

**Original PowerPC Code (`Mac OS Loader`, `TertiaryLoaderMain` `VA 0x00005754..0x0000577C` [disk `0x1ca4d54..0x1ca4d7c`] & `AnimateLogo` `VA 0x0000A944..0x0000A964`):**
```asm
; TertiaryLoaderMain  [VA 0x00005754..0x0000577C]
00005754: lwz   r5, -0x384(r2)     ; &gLogoFramesRemaining
00005758: lwz   r6, 0(r5)
0000575C: cmpwi cr1, r6, 2         ; while (gLogoFramesRemaining > 2)
00005760: ble   cr1, 0x00005780    ; 40 85 00 20 -> break to showLogo() / GetOFTree() / NuKernel
00005764: bl    0x0000A91C         ; AnimateLogo()
...
0000577C: b     0x00005764         ; infinite loop when gLogoFramesRemaining never decrements

; AnimateLogo  [VA 0x0000A944..0x0000A964]
0000A944: addi  r4, r2, 0x4230     ; &gScreenIH (Open Firmware screen ihandle)
0000A948: lwz   r5, 0(r4)
0000A94C: cmpwi r5, 0
0000A950: beq   0x0000A964         ; if (gScreenIH == 0 || gScreenIH == -1)
0000A958: lwz   r7, 0(r6)
0000A95C: cmpwi cr1, r7, -1
0000A960: bne   cr1, 0x0000A968
0000A964: b     0x0000ABDC         ; early return WITHOUT decrementing gLogoFramesRemaining
```

**Candidate Remediation (Dissected — Pending Live `pmg3dt` Verification):**
```asm
; Option A: Open /pci/ATY,mach64_3DU cleanly into OF 2.0f1 screen ihandle in gossamer_of20f1_boot_shim.fs
; Option B: Bypass blocking logo countdown in TertiaryLoaderMain (disk 0x1ca4d60, 4 bytes):
00005760: b     0x00005780         ; 48 00 00 20 -> proceed directly to GetOFTree() / NuKernel
```

---

## Stage 13 — Beige G3 (`pmg3dt`) F-08 Live Fix via Open Firmware Shim & Failure F-09 Isolation (2026-11-24)

### 13.1 Root Cause of F-08: Apple's 1996 3-Level OF Tree-Walk Bug in `FindBestDisplay()` (`VA 0x0000BE1C`)

Disassembling `FindBestDisplay()` (`VA 0x0000BCA4..0x0000BEBC`) and tracing `/pci/ATY,mach64_3DU`'s `open` method live on `pmg3dt` proved `Mac OS Loader` never even invoked `ATY,mach64_3DU`'s `open` method: on Beige G3 (OF 2.0f1), `/cpus@0/PowerPC,750@0/l2-cache@0,0` is 3 levels deep (vs. 2 levels on `pm7500`), causing the `parent`/`peer` climb loop at `VA 0x0000BE1C..0x0000BE90` to overwrite `curr` with `0` and terminate the walk before ever reaching `/pci@80000000/ATY,mach64_3DU@12`.

Because `FindBestDisplay()` checks `CIfinddevice("/AAPL,boot-display")` **first** (`VA 0x0000BCB8`), adding an Open Firmware `/AAPL,boot-display` proxy node in `copland-os/tools/boot/gossamer_of20f1_boot_shim.fs` fixes **F-08** cleanly with **zero binary patches** to `Mac OS Loader`.

**Original Code (`copland-os/tools/boot/gossamer_of20f1_boot_shim.fs`):**
```forth
\ 3. Ensure screen alias points to Gossamer ATI Rage GT (/pci/ATY,mach64_3DU)
" devalias screen /pci/ATY,mach64_3DU" eval
```

**Changed Code (`copland-os/tools/boot/gossamer_of20f1_boot_shim.fs`):**
```forth
\ 3. Open Gossamer ATI Rage GT (/pci/ATY,mach64_3DU) to initialize frame-buffer-adr (0x82000000)
\    and expose /AAPL,boot-display proxy node so Mac OS Loader's FindBestDisplay() resolves
\    gScreenIH directly via CIfinddevice("/AAPL,boot-display") without hitting Apple's 1996
\    3-level OF tree-walk bug on /cpus@0/PowerPC,750@0/l2-cache@0,0 (resolves Failure F-08).
" /pci/ATY,mach64_3DU" open-dev constant screenIH
" devalias screen /pci/ATY,mach64_3DU" eval
dev /
new-device
  " AAPL,boot-display" device-name
  " display" device-type
  280 encode-int " width" property
  1E0 encode-int " height" property
  280 encode-int " linebytes" property
  8 encode-int " depth" property
  frame-buffer-adr encode-int " address" property
  : open true ;
  : close ;
  : set-colors " set-colors" screenIH $call-method ;
finish-device
device-end
```

### 13.2 Live `pmg3dt` Verification & Failure F-09 Isolation

Booting `pmg3dt` (`64 MB`) with the updated shim cleared `AnimateLogo` (`0x0000AB88`), `GetOFTree()`, `InitializeKernelTranslation()` (`0x00026DDC`), and `startTurnOnMMU` (`0x02E4B000`), advancing Beige G3 into the real-mode NuKernel/trampoline handoff with full kernel boot registers populated (`r7 = 0xC01D6000` TOC, `r8 = 0xC40000C8` BootParms, `r9 = 0xC40A2D88` KernelStack, `r10 = 0x02E4B000` `startTurnOnMMU`, `r20 = 0x02DC0000` hash table, `r13..r17 = 0xDEADBEEF`), where it isolated **Failure F-09** (`PC = 0x0040A6E8`, `LR = 0x0040969C`, `MSR = 0x00001000` real-mode spin).

### 13.3 Permanent Process Rules Added (Rules 20 & 21)

* **Rule 20 (Persistent Chronological History):** Update `copland-os/documentation/research/Copland_Project_Chronological_History.md` on every milestone/change and commit it into every future Git bundle.
* **Rule 21 (Milestone-Close Adversarial Stress Test Reevaluation):** At the close of every Milestone, reevaluate and update all stress tests to force failures of the OS by any means necessary, find weak points in code, document failures and debug codes, and design/execute new tests whenever deemed necessary.

---

## Stage 14 — Beige G3 (`pmg3dt`) F-09 Dissection & Live Copland NuKernel Boot (2026-11-24)

### 14.1 Dissecting & Fixing Failure F-09: `IBAT1/DBAT1` & `SDR1` Alignment in `gossamer_of20f1_boot_shim.fs`

Live `dingusdbg>` inspection (`mregs` + disassembly of `0x0040A6C0..0x0040A70C` and `0x00409A70..0x00409A9C`) showed that `pmg3dt` was spinning in a real-mode (`MSR = 0x00001000`) DSI/LLNub loop because both NuKernel's `256 KB` `IBAT1/DBAT1` (`0x02260011`, hardware-truncated to `0x02240000`) and `512 KB` `SDR1` page table (`0x02DCB007`, misaligned by `0x4B000`) were unaligned. The root cause was our Open Firmware `claim` shim dropping the `align` argument instead of rounding `mmu-bump` and `mem-bump` up to `align`.

**Original Code (`copland-os/tools/boot/gossamer_of20f1_boot_shim.fs`):**
```forth
dev /cpus/PowerPC,750
10000000 value mmu-bump
: claim
  dup if
    drop
    dup mmu-bump swap 0 [ ' claim ] literal execute
    swap mmu-bump + to mmu-bump
  else
    [ ' claim ] literal execute
  then
;
device-end

dev /memory
2000000 value mem-bump
: claim
  dup if
    drop
    dup mem-bump swap 0 [ ' claim ] literal execute
    swap mem-bump + to mem-bump
  else
    [ ' claim ] literal execute
  then
;
device-end
```

**Changed Code (`copland-os/tools/boot/gossamer_of20f1_boot_shim.fs`):**
```forth
dev /cpus/PowerPC,750
10000000 value mmu-bump
: claim
  dup if
    1- dup mmu-bump + swap invert and to mmu-bump
    dup mmu-bump swap 0 [ ' claim ] literal execute
    swap mmu-bump + to mmu-bump
  else
    [ ' claim ] literal execute
  then
;
device-end

dev /memory
2000000 value mem-bump
: claim
  dup if
    1- dup mem-bump + swap invert and to mem-bump
    dup mem-bump swap 0 [ ' claim ] literal execute
    swap mem-bump + to mem-bump
  else
    [ ' claim ] literal execute
  then
;
device-end
```

### 14.2 Live Verification: First Copland D11E4 NuKernel Boot on Beige G3 (`pmg3dt`) & Failure F-10

Booting `pmg3dt` (`64 MB`, OF 2.0f1) with the aligned `claim` shim produced exact hardware alignments (`ibat1l = 0x02280011`, `sdr1 = 0x02E00007`), enabled the PowerPC 750 MMU (`MSR = 0x00003030`, `sr7..sr15 = 0x2000001B..0x20000021`), executed Copland's **NuKernel** (`0xC01E645C` → `0xC0006AF0` → `0xC022767C` → `0xC026655C`), and emitted a live `58`-byte **`LLNub` boot handshake packet** (`bdbd83ba83880032000303e8...`) over `ttya`. NuKernel then entered its idle/scheduler loop (`0xC0055BD0..0xC0055C0C` ↔ `0xC0008AE8`) with zero subsequent SCSI CDBs (**Failure F-10** — Heathrow/Grackle `mac-io` driver match).

---

## Stage 15: Beige G3 (`pmg3dt`) Failure F-10 Dissection, PowerSurge Open Firmware Shim & Failure F-11 Isolation (Beta B2-S)

### 15.1 Live `LLNub` Capture & PEF Disassembly of `DFM` and `PSMotherboard`

After correcting `LLNub` frame unpacking (`seq, ptype = struct.unpack(">HH", pay[:4])`) with live `0x0002` auto-ACK on `pmg3dt`, the baseline F-09 shim (`gossamer_of20f1_boot_shim.fs`) emitted the exact Copland D11E4 kernel debug message after `73` NuKernel idle samples (`5000 ms` timeout):

```text
LLNub #1: seq=3, type=0x03e8 (50 bytes) — boot handshake
LLNub #2: seq=5, type=0x0451 (144 bytes) —
  "A System Fatal Situation has occured.
   Area: 'io  ', Client 'DFM-', OSStatus 0, Message < IO System startup failure>"
```

Unpacking and disassembling the native `DFM` PEF (`disk 0x2417600`, `StartDFM` `+0x1154..0x11b0`) and `PSMotherboard` PEF (`disk 0x1bf8600`, `notificationHandler` `+0x6bd4..0x7028`, `updateDeviceTree` `+0x5f68..0x66ec`, `updatePCINode` `+0x4808..0x4998`, `updateGrandCentralNode` `+0x4c20..0x4e1c`) revealed five exact device-tree requirements:
1. Root `/` `compatible` must match `AAPL,9500`, `AAPL,8500`, `AAPL,7500`, `AAPL,7300`, or `AAPL,7200` (not `AAPL,Gossamer`).
2. `AAPL,7200` (`box = 4`) skips `chaos` and the 2nd `bandit` bridge, requiring only `/platinum`, `/AAPL,ROM` (already present on `pmg3dt`), one `/bandit`, and `/bandit/gc`.
3. `updatePCINode` calls `CreateAreaForPhysicalRange(reg[0], reg[1])` on `/bandit`; Beige G3's Grackle `reg = 0x80000000 0x7F000000` (`2 GB`) fails kernel area allocation and does not cover Heathrow (`0xF3000000`), whereas shrinking `/bandit` `reg` in-place to `0xF2000000 0x02000000` (`32 MB`) places Heathrow at `bandit_virt + 0x01000000`.
4. `/pci/mac-io` must be named `"gc"` with its pre-existing `AAPL,address` property deleted so `RegCreateProperty("AAPL,address")` succeeds.
5. `updateDeviceTree`'s `gc` child loop (`+0x6440..0x6564`) requires all 8 PowerSurge children (`53c94`, `mace`, `ch-a`, `ch-b`, `awacs`, `swim3`, `via-cuda`, `nvram`).

### 15.2 PowerSurge Open Firmware Compatibility Shim (`copland-os/tools/boot/gossamer_of20f1_powersurge_shim.fs`)

**Original Code (`copland-os/tools/boot/gossamer_of20f1_boot_shim.fs`, baseline F-09):**
```forth
\ 5. Boot Copland Apple_MacOSPrep Partition 2
boot scsi/sd@0:2
```

**Changed / Added Code (`copland-os/tools/boot/gossamer_of20f1_powersurge_shim.fs`):**
```forth
\ Expose PowerSurge (AAPL,7200) root, /platinum, /bandit/gc + stub children,
\ save RAM pointer to /bandit reg, load Partition 2, shrink /bandit reg in-place
\ to 0xF2000000 0x02000000, install F-09 aligned claim shadows, and execute go.
: +i encode-int encode+ ;
0 value pci-reg
dev /
" compatible" delete-property
" AAPL,7200" encode-string " compatible" property
...
dev /pci
" bandit" device-name
" compatible" delete-property
" bandit" encode-string " compatible" property
" reg" active-package get-package-property drop drop to pci-reg
device-end
...
load /bandit/gc/mesh/sd@0:2
F2000000 pci-reg !
02000000 pci-reg 4 + !
...
go
```

### 15.3 Live Verification: F-10 Cleared & Failure F-11 Isolated (Grand Central vs. Heathrow NVRAM)

Booting `pmg3dt` (`64 MB`) with `gossamer_of20f1_powersurge_shim.fs` verified all three OF device-tree assertions (`AAPL,7200`, `/bandit` `0xF2000000 0x02000000`, `/bandit/gc`), eliminated `DFM-` `IO System startup failure`, and caused Copland D11E4 NuKernel to recognize `AAPL,7200` and actively probe Grand Central's banked NVRAM registers (`12` pairs of `mac-io_heathrow: write @1d000.b = a0` / `read @1f000.b` / `read @1f010.b`). Because Heathrow relocated NVRAM to `0xF3060000`, those unmapped reads returned `0xFF`, setting all NuKernel debug flags and triggering **Failure F-11**: `LLNub #2` (`seq = 5`, `type = 0x0451`): `In kernel startup with LL Debugger...`.

---

## Stage 16: Beige G3 (`pmg3dt`) Failure F-11 & F-12 Dissection, Live `LLNub Continue` Protocol (`cmd=105`), & F-13 Isolation

### 16.1 Failure F-11 Root Cause: `OFBooter` (`PEF 0x1ca4480`) `readKeyMap` Option-Key Fallback

Disassembly of `NuKernel` (`PEF 0x28b5600`, `main()` `+0x909c..0x90bc`) and `OFBooter` (`PEF 0x1ca4480`, `readKeyMap` `+0x5280..0x5404`, `GetKeyMap` `+0x69e8..0x6bc2`) proved that `"In kernel startup with LL Debugger..."` was triggered by `KeyIsPressed(58)` (Option key = bit 2 of byte 7 in `BootKeyMap`) after Open Firmware `call-method "get-key-map"` failed on serial `input-device=ttya`. On failure, `readKeyMap` intentionally set `BootKeyMap[1] = 0x00000004` to force NuKernel into the low-level debugger.

**Original Code Block (`OFBooter` PEF @ `0x1ca4480`, `readKeyMap +0x535c..0x5394`, disk offset `0x1ca99b8`):**

```asm
0000535c: addi    r4,r2,16952
00005360: lwz     r5,0(r4)          ; gBootInfoPtr
00005364: addi    r5,r5,56          ; BootKeyMap[0..3]
00005368: li      r6,0
0000536c: stw     r6,0(r5)          ; BootKeyMap[0] = 0x00000000
00005378: li      r8,4              ; 39 00 00 04 @ disk 0x1ca99b8 -> bit 58 (Option key)
0000537c: stw     r8,4(r7)          ; BootKeyMap[1] = 0x00000004
00005388: stw     r6,8(r9)          ; BootKeyMap[2] = 0x00000000
00005394: stw     r6,12(r10)        ; BootKeyMap[3] = 0x00000000
```

**Changed Code Block (Non-Destructive Scratch Patch via `copland-os/tools/boot/gossamer_f11_f12_llnub_probe.py --patch-f11`, disk offset `0x1ca99b8`):**

```asm
00005378: li      r8,0              ; 39 00 00 00 @ disk 0x1ca99b8 -> clean zero BootKeyMap
```

### 16.2 Exact `LLNub Continue` Protocol Decoded & Verified Live (`cmd = 105`, `L{LLD}W`)

Disassembly of `NuKernel` `TLLNub` (`vtable` @ `nk_data+0x95c8`, `DispatchPacket` @ `code+0x456a0`, `Continue__6TLLNubFv` @ `code+0x30f8c`) identified the exact wire format for stepping past `0x0451` `LLDebugStr` halts without any disk patch.

**Original Code Block (Unpaced 4-byte `cmd=105` / wrong-opcode `cmd=107` probe):**

```python
# Failed: 4-byte body rejected by GetArgs("L{LLD}W"); cmd=107 hit vtable+0x64 (Unimplemented -> 0x95c1)
pkt = llnub_frame(host_seq, 105, struct.pack(">I", 1))
```

**Changed Code Block (Verified 22-byte `L{LLD}W` `cmd=105` in `gossamer_f11_f12_llnub_probe.py`):**

```python
LLNUB_CMD_CONTINUE = 105  # 0x0069 -> TLLNub vtable+0x5c (92(r5)) -> Continue__6TLLNubFv
cont_body = struct.pack(">IIIQH", 0, 0, 0, 0, 0)  # 22 bytes matching format string "L{LLD}W"
pkt = llnub_frame(host_seq, LLNUB_CMD_CONTINUE, cont_body)
# Live pmg3dt reply: type=0x0000, body=0000 (noErr) -> cleanly resumed NuKernel!
```

### 16.3 Failure F-12 Dissected & Cleared Live (`MeshDriver` Heathrow ID `0x04` vs. `0xE2`) & F-13 Isolated

Stepping past F-11 live on `pmg3dt` (both via `0x1ca99b8` patch and via `LLNub cmd=105`) executed `PSMotherboard`, `SWIM3` (`swim3.cpp:148`), and **`MeshDriver` (`PEF 0x1c0c600`)** on Heathrow, immediately surfacing **Failure F-12** (`LLNub 0x0451`: `'(MESH ID = 0x04, should be 0xE2 for CHRP'`).

**Original Code Block (`MeshDriver` PEF @ `0x1c0c600`, `code+0x2284..0x229c`, disk offset `0x1c0eef8`):**

```asm
00002284: cmpwi   cr1,r5,225        ; 0xE1 (Grand Central rev 1)
00002288: beq     cr1,0x2310
00002290: cmpwi   cr6,r6,226        ; 0xE2 (Grand Central / CHRP rev 2)
00002294: beq     cr6,0x2310
00002298: b       0x22a0            ; 48 00 00 08 @ disk 0x1c0eef8 -> DebugStr("MESH ID = 0x04...")
```

**Changed Code Block (Non-Destructive Scratch Patch via `gossamer_f11_f12_llnub_probe.py --patch-f12`, disk offset `0x1c0eef8`):**

```asm
00002298: b       0x2310            ; 48 00 00 78 @ disk 0x1c0eef8 -> accept Heathrow MESH ID 0x04
```

Clearing F-11 + F-12 live on `pmg3dt` eliminated both halts and isolated **Failure F-13**: `DefaultAllocator` heap assertions (`block->magic == 'dblk'`, `header->type == kBlockType_Free || header->type == kBlockType_Used`) escalating to hardware DSI exception `0x044d` (`exc_vector = 0x0300`, `PC = 0xC008044C`, `LR = 0xC00804B8`) alongside continuous unmapped Bandit PCI config-address accesses at `phys_addr = 0xF2800000` (vs. Beige G3 Grackle at `0xFEC00000`).

---

## Stage 17: Beige G3 (`pmg3dt`) Failure F-13 Dissection (`SCSI Family` `DFMRemovePlugIns` + `BanditDriver` vs. Grackle) & Beta B4 Goal Expansion

### 17.1 Failure F-13A Dissection: Live Stack Walk & `SCSI Family` (`PEF 0x1c32600`) `DFMRemovePlugIns` Bug

Capturing a live `dingusdbg>` dump of the faulting task's stack (`0x67BEF120..0x67BEF5FF`) at `DefaultAllocator.c:423` (`block->magic == 'dblk'`) and matching LR deltas (`0x10C`, `0x10DC`) identified the exact call chain inside **SCSI Family (`PEF 0x1c32600`)**:

* `SCSIAdmin` (`0xC02DFD3C`, `code+0x43ec`) → `NotificationHandler` (`0xC02DFE48`, `code+0x44f8`) → `FindAndInitializeDriver` (`0xC02E0F24`, `code+0x55d4`) → `DFMRemovePlugIns` (`code+0x55d0`, `bl 0x8a20`) → `PoolDeallocate(0xC4526340)` (`0xC024A9D8`) → `DefaultAllocator.c:423` (`0xC010FF88`).

**Original Code Block (`SCSI Family` PEF @ `0x1c32600`, `FindAndInitializeDriver +0x559c..0x55d8`):**

```asm
0000559c: li      r3,29545          ; 'si'
000055a0: addis   r3,r3,29539       ; r3 = 'scsi'
000055a4: li      r4,0              ; noErr — MeshDriver initialized cleanly!
000055a8: bl      0x8a08            ; DFMReportInitStatus('scsi', 0)
000055b0: lwz     r4,84(r1)         ; matched plugin count (= 2 on pmg3dt)
000055b4: cmplwi  r4,1
000055b8: ble     0x55dc            ; skipped when count <= 1
000055bc: lwz     r3,408(r1)
000055c0: lwz     r5,84(r1)         ; count = 2
000055c4: lwz     r6,104(r1)        ; pluginList = 0xC4526340
000055c8: li      r4,29545
000055cc: addis   r4,r4,29539       ; 'scsi'
000055d0: bl      0x8a20            ; DFMRemovePlugIns -> PoolDeallocate -> DefaultAllocator.c:423!
```

### 17.2 Failure F-13B Dissection: `BanditDriver` (`PEF 0x1bd3600`) Hardcoded `0xF2800000`/`0xF2C00000` vs. Grackle `0xFEC00000`/`0xFEE00000`

Disassembly of **`BanditDriver` (`PEF 0x1bd3600`) `PCIPluginInitDeviceEntry` (`code+0x1648..0x1700`)** confirmed the exact instructions producing `8,987,547` unmapped physical memory warnings at `phys_addr = 0xF2800000` on Beige G3 (`pmg3dt`):

**Original Code Block (`BanditDriver` PEF @ `0x1bd3600`, `PCIPluginInitDeviceEntry +0x165c..0x1690`):**

```asm
00001664: lwz     r9,76(r8)         ; mapped /bandit base (0xF2000000)
00001668: oris    r9,r9,128         ; base | 0x00800000 = 0xF2800000 (Bandit Config Addr; Grackle = 0xFEC00000)
00001674: stw     r9,4(r10)
00001680: lwz     r12,76(r11)
00001684: oris    r12,r12,192       ; base | 0x00C00000 = 0xF2C00000 (Bandit Config Data; Grackle = 0xFEE00000)
00001690: stw     r12,8(r3)
```

### 17.3 Beta B4 Milestone Goal Expansion

Updated `documentation/mvp/roadmap.md`, `documentation/research/findings/Copland_Alpha_Master_Document_FINAL.md`, `documentation/research/findings/Copland_Beta_Master_Document_v2.5_Outer_Banks_WIP.md`, and `documentation/research/Copland_Project_Overview_Layman_Guide.md` to expand Beta B4's formal goals.

**Original Code Block (`documentation/mvp/roadmap.md`):**

```markdown
| **M5 / Beta B4** | **OpenDoc & QuickDraw GX** | **PLANNED** | Native QuickDraw GX printing/typography & OpenDoc live document containers. |
```

**Changed Code Block (`documentation/mvp/roadmap.md`):**

```markdown
| **M5 / Beta B4** | **Hardware Parity, Isolation & Soak Verification** | **PLANNED** | Full driver parity for target PowerPC hardware; verification of complete memory isolation between the Classic environment and NuKernel; passing an exhaustive stress test suite without a single kernel panic or memory leak; native QuickDraw GX & OpenDoc live document containers. |
```

---

## Stage 18: Beige G3 (`pmg3dt`) Failure F-13A & F-13B Cleared Live (Zero Unmapped Accesses, Grackle Bus 0 Enumerated) & Failure F-14 Isolated

### 18.1 Failure F-13A Live Clearance (`SCSI Family` `DFMRemovePlugIns` Bypass)

Applying the single-instruction non-destructive patch at disk offset `0x1c38508` (`SCSI Family` `PEF 0x1c32600`, `FindAndInitializeDriver +0x55b8`) via `gossamer_f11_f12_llnub_probe.py --patch-f13a` bypassed the buggy `count > 1` `DFMRemovePlugIns` deallocation path after `DFMReportInitStatus('scsi', 0)` succeeded, eliminating all `DefaultAllocator.c:423` (`block->magic == 'dblk'`) assertions (`0x0451`) and the cascading `0x044d` DSI (`PC = 0xC008044C`).

**Original Code Block (`SCSI Family` PEF @ `0x1c32600`, `FindAndInitializeDriver +0x55b0..0x55b8`, disk `0x1c38508`):**

```asm
000055b0: lwz     r4,84(r1)         ; matched plugin count (= 2 on pmg3dt)
000055b4: cmplwi  r4,1
000055b8: ble     0x55dc            ; 40 81 00 24 @ disk 0x1c38508 -> falls through into DFMRemovePlugIns
```

**Changed Code Block (Non-Destructive Scratch Patch via `--patch-f13a`, disk `0x1c38508`):**

```asm
000055b8: b       0x55dc            ; 48 00 00 24 @ disk 0x1c38508 -> skip DFMRemovePlugIns cleanly
```

### 18.2 Failure F-13B Live Clearance (`BanditDriver` Grackle MPC106 Mechanism #1 Translation & `/bandit` `reg` Expansion)

Disassembling `BanditDriver` (`PEF 0x1bd3600`) `PCIPluginConfigReadByte` (`code+0x01b8..0x01f0`) revealed why `0xF2800000` produced `8,987,547` unmapped memory warnings: `BanditDriver` writes the config address to `0xF2800000` and spins in an infinite write-and-readback loop (`stw r6,0(r5); lwz r5,0(r4); cmplw r5,r6; bne 0x1b8`) until hardware echoes back the value. Cross-referencing DingusPPC's `MPC106` (`devices/memctrl/mpc106.cpp`) confirmed Grackle maps PCI Config Address at `0xFEC00000` and Config Data at `0xFEE00000` using standard byte-swapped Mechanism #1 (`0x80000000 | (bus<<16) | (dev<<11) | (func<<8) | (reg&0xFC)`).

**Original Code Block (`BanditDriver` PEF @ `0x1bd3600` & `gossamer_of20f1_powersurge_shim.fs`):**

```asm
; BanditDriver PCIPluginInitDeviceEntry:
00000f00 (disk 0x1bd4a20): 80 a1 00 3c  lwz     r5,60(r1)        ; Bandit Type 0 (1 << dev) switch
00001618 (disk 0x1bd5138): 60 a5 00 01  ori     r5,r5,1          ; Bandit Type 1 bit (no bit 31 Enable)
00001668 (disk 0x1bd5188): 65 29 00 80  oris    r9,r9,0x0080     ; Config Addr = 0xF2800000
00001684 (disk 0x1bd51a4): 65 8c 00 c0  oris    r12,r12,0x00C0   ; Config Data = 0xF2C00000
```

```forth
\ gossamer_of20f1_powersurge_shim.fs:
F2000000 pci-reg !
02000000 pci-reg 4 + !
```

**Changed Code Block (Non-Destructive Scratch Patch via `--patch-f13b` & Updated OF Shim):**

```asm
; BanditDriver PCIPluginInitDeviceEntry -> Grackle MPC106 Mechanism #1:
00000f00 (disk 0x1bd4a20): 48 00 06 f4  b       0x15f4           ; route Type 0 through unified Mech #1 builder
00001618 (disk 0x1bd5138): 64 a5 80 00  oris    r5,r5,0x8000     ; set Grackle Config Enable bit 31
00001668 (disk 0x1bd5188): 3d 29 0c c0  addis   r9,r9,0x0CC0     ; Config Addr = 0xF2000000 + 0x0CC00000 = 0xFEC00000
00001684 (disk 0x1bd51a4): 3d 8c 0c e0  addis   r12,r12,0x0CE0   ; Config Data = 0xF2000000 + 0x0CE00000 = 0xFEE00000
```

```forth
\ gossamer_of20f1_powersurge_shim.fs:
F2000000 pci-reg !
0D000000 pci-reg 4 + !
```

### 18.3 Live `pmg3dt` Verification & Failure F-14 Isolation (`SoundPlugInInit` / `'SNDF'`)

Running the combined F-11 + F-12 + F-13A + F-13B non-destructive stack live on `pmg3dt` with `LLNub` `0x0002` auto-ACK produced:

* **Unmapped physical memory warnings:** **`8,987,547` → `0` (`Unmapped: {}`)**.
* **PCI Bus 0 Enumeration:** Patched `BanditDriver` enumerated `00:0b.0..00:1f.0` cleanly on Grackle, recognizing Heathrow (`00:10.0`) and ATI Rage (`00:12.0`), followed by `SWIM3` and `Cuda` (`viacuda`) initialization.
* **New Failure F-14 (`Sound Family` / task `'SNDF'`):**
  * `t = 3.41s`: `LLNub 0x0451` (`DebugStr`): `"SoundPlugInInit: RegistryPropertyGet failed."`
  * Stepping past via `LLNub Continue` (`cmd = 105`) at `t = 3.50s` triggered `0x044d` (`TaskException`, `186 B`) + `0x0451` `"Unhandled task exception at 0xC010A5B8, task 'SNDF', type kUnmappedMemoryException (0x300, data a..."` → repeating `0x0451` `"Unhandled non-task exception at 0xC0005D60, task 'SNDF', type kTrapException (0x700, program)"`.

---

## Stage 19: Beige G3 (`pmg3dt`) Failure F-14 Dissected & Cleared Live (`AwacsGCPlugIn` / Native `davbus` → `awacs`, Zero LLNub Errors) & Failure F-15 Isolated

### 19.1 Failure F-14 Dissection (`AwacsGCPlugIn` `PEF 0x1aab600`, `SoundPlugInInit`)

Disassembling `AwacsGCPlugIn` (`PEF 0x1aab600`, code @ `0x1aaba00`, `SoundPlugInInit +0x05c0..+0x07b4`) showed that at `+0x0628` it calls `RegistryPropertyGet(entry, "AAPL,address", gAddresses, &size=20)`, expecting `[0] = AWACS (0xF3014000)`, `[1] = Tx DBDMA ch 8 (0xF3008800)`, and `[2] = Rx DBDMA ch 9 (0xF3008900)`. On failure it emits `DebugStr("SoundPlugInInit: RegistryPropertyGet failed.")` (`+0x0648`) and falls through with zeroed `gAddresses` into `OpenDBDMAChannel(0)` (`+0x0674`), causing the `0x044d` DSI (`0xC010A5B8`) in task `'SNDF'`.

Inspecting Beige G3's native OF 2.0f1 `/pci/mac-io` tree revealed the exact mismatch: Heathrow natively exposes `/pci/mac-io/davbus@14000` (which already carries `reg = 14000/1000, 8800/100, 8900/100` and `AAPL,interrupts = 11 8 9`) with a child `/pci/mac-io/davbus/sound@0,0` carrying `compatible = "awacs" "screamer"` and `device_type = "sound"` **without** `reg` or `AAPL,address`. `AwacsGCPlugIn` matched the child `davbus/sound` node instead of a direct `gc` child populated by `PSMotherboard`.

**Original Code Block (`copland-os/tools/boot/gossamer_of20f1_powersurge_shim.fs`):**

```forth
new-device
  " awacs" device-name
  " sound" device-type
  14000 encode-int 1000 +i 8800 +i 100 +i 8900 +i 100 +i
  " reg" property
  11 encode-int 8 +i 9 +i " AAPL,interrupts" property
finish-device
```

**Changed Code Block (`copland-os/tools/boot/gossamer_of20f1_powersurge_shim.fs`):**

```forth
\ Neutralize native /pci/gc/davbus/sound (compatible="awacs", lacks reg/AAPL,address, F-14)
\ and rename /pci/gc/davbus (which already carries reg 14000/8800/8900 + AAPL,interrupts) to awacs.
dev /pci/gc/davbus/sound
" compatible" delete-property
" device_type" delete-property
dev /pci/gc/davbus
" awacs" device-name
" sound" device-type
```

### 19.2 Live `pmg3dt` Verification & Failure F-15 Isolation (Clean NuKernel Idle Stall)

Booting `pmg3dt` with the updated OF shim and F-11..F-13B non-destructive patches cleared F-14 completely:

* **`AwacsGCPlugIn` initialized Heathrow audio:** `mac-io_heathrow: Unsupported DMA channel 9 DMA_AUDIO_IN write @00.l = 000000c8` at `t = 26.457s` (confirming `AAPL,address` resolved cleanly and `OpenDBDMAChannel` wrote to `0xF3008900`).
* **Zero errors across 30s:** `Total LLNub frames = 0` (`0` asserts, `0` exceptions, `0` DebugStrs) and `Unmapped: {}` (`0` unmapped physical accesses).
* **Failure F-15 Isolated:** NuKernel entered its clean idle loop (`PC = 0xC0018F5C..0xC0018F6C`, `2,124` PC samples) with `Total SCSI_CDBs = 40` (all 40 from OF `load`; `0` post-boot `MeshDriver` SCSI reads), pointing next to Heathrow 64-bit PIC IRQ routing (`0xF3000010..0xF300002C`) vs. Grand Central 32-bit PIC or `MeshDriver` bus-scan dispatch.

---

## Stage 20: Beige G3 (`pmg3dt`) Failure F-15A & F-15B Dissected & Cleared Live (Heathrow MESH IRQ `0x0C` Delivery Restored) & Failure F-16 Isolated

### 20.1 Failure F-15A (`PSMotherboard` `PEF 0x1bf8600` `+0x47dc`, disk `0x1bfcddc`)

Verbose `--log-verbosity 9` tracing of Heathrow PIC (`@24.l` `INT_MASK1`) and `MESH` (`@10000..@100f0`) proved `MeshDriver` initiated a live SCSI `SELECT (0x22)` on target `0`, but `PSMotherboard::initializeInterruptTree` wired `/bandit/gc/mesh` to Grand Central's `DevSCSI1` (`IRQ 0x0D`, bit 13) + `DmaSCSI1` (`DMA IRQ 0x0A`) instead of Heathrow's `DevSCSI0` (`IRQ 0x0C`, bit 12) + `DmaSCSI0` (`DMA IRQ 0x00`).

**Original Code Block (`PSMotherboard` PEF @ `0x1bf8600` `+0x47dc`, disk `0x1bfcddc` & `gossamer_of20f1_powersurge_shim.fs`):**

```asm
000047dc (disk 0x1bfcddc): 38 81 00 68  addi r4,r1,104  ; Grand Central MESH IST (IRQ 0x0D + DMA 0x0A)
```

```forth
new-device
  " 53c94" device-name
  " scsi" device-type
```

**Changed Code Block (Non-Destructive Patch `--patch-f15a` & Updated OF Shim):**

```asm
000047dc (disk 0x1bfcddc): 38 81 00 50  addi r4,r1,80   ; Heathrow MESH IST (IRQ 0x0C + DMA 0x00)
```

```forth
new-device
  " 53c94" device-name
  " disabled" device-type
```

### 20.2 Failure F-15B (DingusPPC `devices/common/scsi/mesh.cpp:56` Soft `ResetMesh` `int_mask` Wipe)

Live `--log-verbosity 9` tracing after F-15A revealed that `MeshDriver` writes `MeshReg::IntMask = 0x07` (`@10090.b`) at `t = 32.002s`, then issues a soft `SeqCmd::ResetMesh` (`@10030.b = 0x0E`) at `t = 32.071s` before `SELECT (0x22)`. DingusPPC's `MeshController::reset(false)` unconditionally zeroed `this->int_mask = 0`, preventing `update_irq()` from raising Heathrow IRQ `0x0C`.

**Original Code Block (`artifacts/copland_emu/dingusppc/devices/common/scsi/mesh.cpp:51-69`):**

```cpp
    this->int_stat      = 0;
    this->int_mask      = 0;
    ...
    if (is_hard_reset) {
        this->bus_stat    = 0;
        this->sync_params = (0 << 16) | 2; // fast async operation (guessed)
    }
```

**Changed Code Block (`artifacts/copland_emu/dingusppc/devices/common/scsi/mesh.cpp:51-70`):**

```cpp
    this->int_stat      = 0;
    ...
    if (is_hard_reset) {
        this->int_mask    = 0;
        this->bus_stat    = 0;
        this->sync_params = (0 << 16) | 2; // fast async operation (guessed)
    }
    update_irq();
```

### 20.3 Live Verification & Failure F-16 Isolation

With F-15A + F-15B applied, Heathrow MESH IRQ `0x0C` (`mac-io_heathrow: write @28.l = 00100000`) fired live **3 consecutive times** directly into Copland D11E4's `MeshDriver` ISR at `t = 32.228s` (`0` LLNub errors, `0` unmapped accesses), isolating **Failure F-16**: after `SELECT (0x22)` with ATN completes on `device 0`, `MeshDriver`'s ISR issues `SeqCmd::BusFree` (`0x29`) twice (`EXC_PHASE_MM` x2) and then `SeqCmd::DataIn` (`0x26`, `XferCount = 1`) while `device 0` is still in `MSG_OUT` phase.

---

## Stage 21: Beige G3 (`pmg3dt`) Failure F-16 Dissected & Cleared Live (End-to-End Heathrow MESH SCSI-2 & `DBDMA0` `INQUIRY`) & Failure F-17 Isolated

### 21.1 Failure F-16 Dissection (`MeshDriver +0x24f4` & DingusPPC `mesh.cpp`)

Disassembling `MeshDriver` (`PEF 0x1c0c600`, `HWMeshWaitForREQ +0x1de8` and hardware status snapshot `+0x24f4..+0x2520`) and cross-referencing DingusPPC `devices/common/scsi/mesh.cpp` identified two emulation bugs causing the `SeqCmd::BusFree (0x29)` phase loop:

1. `mesh.cpp:236` (`case SeqCmd::BusFree`) called `target_next_step()` whenever `SCSI_CTRL_ATN` was set even when `SCSI_CTRL_ACK` was `0`, desynchronizing `device 0` out of `MESSAGE_OUT`.
2. `MeshDriver +0x24f8` (`rlwinm. r12,r12,0,26,26`) tests `BusStatus0 & 0x20` (`SCSI_CTRL_REQ`) before decoding the SCSI phase (`BusStatus0 & 0x07`); DingusPPC never asserted `SCSI_CTRL_REQ` on `MESSAGE_OUT`/`COMMAND`, keeping `MeshDriver` stuck in `HWMeshWaitForREQ`.

**Original Code Block (`artifacts/copland_emu/dingusppc/devices/common/scsi/mesh.cpp`):**

```cpp
    case MeshReg::BusStatus0:
        return this->bus_obj->test_ctrl_lines(0xFFU);
```

```cpp
    case SeqCmd::BusFree:
        if (!this->bus_obj->test_ctrl_lines(SCSI_CTRL_ATN))
            this->bus_obj->release_ctrl_line(this->src_id, SCSI_CTRL_ACK);
        if (this->is_initiator && (this->bus_obj->test_ctrl_lines(SCSI_CTRL_ATN) ||
            this->bus_obj->current_phase() == ScsiPhase::MESSAGE_IN)) {
```

**Changed Code Block (`artifacts/copland_emu/dingusppc/devices/common/scsi/mesh.cpp`):**

```cpp
    case MeshReg::BusStatus0: {
        uint8_t bs0 = this->bus_obj->test_ctrl_lines(0xFFU);
        int phase = this->bus_obj->current_phase();
        if (this->int_mask && phase >= ScsiPhase::COMMAND && phase <= ScsiPhase::MESSAGE_OUT &&
            !(bs0 & SCSI_CTRL_ACK)) {
            bs0 |= SCSI_CTRL_REQ;
        }
        return bs0;
    }
```

```cpp
    case SeqCmd::BusFree: {
        bool ack_was_set = this->bus_obj->test_ctrl_lines(SCSI_CTRL_ACK);
        if (!this->bus_obj->test_ctrl_lines(SCSI_CTRL_ATN))
            this->bus_obj->release_ctrl_line(this->src_id, SCSI_CTRL_ACK);
        if (this->is_initiator && ((ack_was_set && this->bus_obj->test_ctrl_lines(SCSI_CTRL_ATN)) ||
            this->bus_obj->current_phase() == ScsiPhase::MESSAGE_IN)) {
```

### 21.2 Live Verification & Failure F-17 Isolation

Booting `pmg3dt` with the rebuilt `dingusppc` achieved full interrupt-driven SCSI-2 transactions on Heathrow MESH (`0` LLNub errors, `0` unmapped accesses):

* `SELECT (0x22)` → `MESSAGE_OUT (0x80 IDENTIFY)` → `TEST UNIT READY (00 00 00 00 00 00)` → `STATUS` → `MESSAGE_IN` → `BUS_FREE` completed cleanly on Target `0`.
* Full SCSI bus scan probed Targets `1..6`, followed by `INQUIRY (12 00 00 00 60 00)` via live Heathrow **`DBDMA0` (`00800080`)**, a second `TEST UNIT READY`, and **`READ CAPACITY (25 00 00 00 00 00 00 00 00 00)`**.
* **Failure F-17 Isolated:** `READ CAPACITY (0x25)` issued non-DMA PIO `SeqCmd::DataIn (0x06)` (`8 bytes`) and stalled without completing, whereas DMA `DataIn (0x86)` on `INQUIRY` completed cleanly.

---

## Stage 22: Beige G3 (`pmg3dt`) Failure F-17 Dissected & Cleared Live (59 Completed Heathrow MESH SCSI-2 Commands & "Welcome to Mac OS 8" Splash) & Failure F-18 Isolated

### 22.1 Failure F-17 Dissection (`scsibusctrl.cpp` Non-DMA PIO `DataIn` & `xfer_from` / `fifo_pop`)

Inspecting DingusPPC `devices/common/scsi/scsibusctrl.cpp` identified why `MeshDriver`'s non-DMA PIO `SeqCmd::DataIn (0x06)` (`8 bytes` for `READ CAPACITY 0x25`) stalled without completing:

1. In `ScsiBusController::sequencer()` (`case ScsiPhase::DATA_IN`), `rcv_data()` pulled all 8 bytes into the 16-byte FIFO and decremented `to_xfer` to `0`, then broke out of `DATA_IN` without transitioning to `SeqState::XFER_END` or calling `step_completed()`.
2. `ScsiBusController::xfer_from()` lacked a `cur_state == SeqState::RCV_DATA` guard, `memmove` for partial FIFO pops, and accurate `bytes_moved` reporting; `SeqState::XFER_END` did not reset `cur_state = SeqState::IDLE`; and `fifo_pop()` could re-enter `sequencer()` when `cur_state == SeqState::IDLE`.

**Original Code Block (`artifacts/copland_emu/dingusppc/devices/common/scsi/scsibusctrl.cpp`):**

```cpp
        case ScsiPhase::DATA_IN:
            this->cur_state = SeqState::RCV_DATA;
            this->rcv_data();
        }
        break;
    case SeqState::XFER_END:
        if (this->is_initiator)
            this->bus_obj->target_next_step();
        this->step_completed();
        break;
```

```cpp
int ScsiBusController::xfer_from(DmaChannel *ch_obj, uint8_t *buf, int len) {
    if (len > this->to_xfer + this->fifo_pos)
        LOG_F(WARNING, "%s: DMA xfer len > command xfer len", this->name.c_str());

    if (this->fifo_pos) {
        int fifo_bytes = std::min(this->fifo_pos, len);
        std::memcpy(buf, this->data_fifo, fifo_bytes);
        this->fifo_pos -= fifo_bytes;
        len -= fifo_bytes;
        buf += fifo_bytes;
    }

    int dma_bytes = std::min(this->to_xfer, len);

    if (this->bus_obj->pull_data(this->dst_id, buf, dma_bytes)) {
        this->to_xfer -= dma_bytes;
        if (this->to_xfer <= 0) {
            this->xfer_count = this->to_xfer;
            this->cur_state = SeqState::XFER_END;
            this->sequencer();
        }
        return 0;
    }

    return len;
}
```

```cpp
    // see if we need to refill FIFO
    if (!this->fifo_pos)
        this->sequencer();
```

**Changed Code Block (`artifacts/copland_emu/dingusppc/devices/common/scsi/scsibusctrl.cpp`):**

```cpp
        case ScsiPhase::DATA_IN:
            this->cur_state = SeqState::RCV_DATA;
            if (this->is_dma_cmd && this->channel_obj)
                this->channel_obj->xfer_retry();
            if (this->cur_state == SeqState::RCV_DATA && this->to_xfer > 0) {
                this->rcv_data();
                if (!this->is_dma_cmd && this->int_mask && this->to_xfer == 0) {
                    this->cur_state = SeqState::XFER_END;
                    this->sequencer();
                }
            }
            break;
        }
        break;
    case SeqState::XFER_END:
        if (this->is_initiator)
            this->bus_obj->target_next_step();
        this->cur_state = SeqState::IDLE;
        this->step_completed();
        break;
```

```cpp
int ScsiBusController::xfer_from(DmaChannel *ch_obj, uint8_t *buf, int len) {
    int bytes_moved = 0;

    if (!this->is_dma_cmd || this->cur_state != SeqState::RCV_DATA)
        return 0;

    if (len > this->to_xfer + this->fifo_pos)
        LOG_F(WARNING, "%s: DMA xfer len > command xfer len", this->name.c_str());

    if (this->fifo_pos) {
        int fifo_bytes = std::min(this->fifo_pos, len);
        std::memcpy(buf, this->data_fifo, fifo_bytes);
        this->fifo_pos -= fifo_bytes;
        if (this->fifo_pos > 0)
            std::memmove(this->data_fifo, &this->data_fifo[fifo_bytes], this->fifo_pos);
        len -= fifo_bytes;
        buf += fifo_bytes;
        bytes_moved += fifo_bytes;
    }

    int dma_bytes = std::min(this->to_xfer, len);
    if (dma_bytes > 0) {
        if (this->bus_obj->pull_data(this->dst_id, buf, dma_bytes)) {
            this->to_xfer -= dma_bytes;
            bytes_moved += dma_bytes;
        }
    }

    if (!this->fifo_pos && this->to_xfer <= 0) {
        this->xfer_count = this->to_xfer;
        this->cur_state = SeqState::XFER_END;
        this->sequencer();
    }

    return bytes_moved;
}
```

```cpp
    // see if we need to refill FIFO
    if (!this->fifo_pos && this->cur_state != SeqState::IDLE)
        this->sequencer();
```

### 22.2 Live Verification & Failure F-18 Isolation

Rebuilding `dingusppc` and running a 45-second live `pmg3dt` (`256 MB` RAM) soak verified:

* **59 consecutive post-OF Heathrow MESH SCSI-2 commands completed** (up from 3 prior to F-17), with **`0` LLNub errors** (`0x0451`/`0x044d`/`0x044c`) and **`0` unmapped physical accesses**.
* The Beige G3 ATI Rage framebuffer (`0x82000000`, 640×480 8bpp) rendered the **"Welcome to Mac OS 8"** splash screen (`frame_md5=a93a31675ef7`).
* **Failure F-18 Isolated:** After the 59th SCSI-2 command, disk I/O halts (`scsi_done = 59` steady at `t = +20s, +30s, +45s`) and NuKernel sits in its idle loop (`PC = 0xC0018F5C..0xC0018F6C`).

---

## Stage 23: Beige G3 (`pmg3dt`) Failure F-18 Dissected & Cleared Live (357 MESH SCSI-2 Commands, Live HFS Mount & Boot Progress Bar) & Failure F-19 Isolated

### 23.1 Failure F-18 Dissection (`WRITE(6)` `0x0A` DMA `DataOut` Stall & Missing `ScsiBusController::xfer_to()`)

Uncapped `[SCSI_CDB]` logging revealed 60 post-NuKernel SCSI-2 commands (`#658..#717`): 55 consecutive `READ(6)` (`0x08`) reads across the Apple Partition Map, HFS MDB, Volume Bitmap, and Catalog B-Tree completed cleanly, followed by `#717: WRITE(6) (0a 00 00 82 01 00)` (1 sector = 512 bytes to HFS MDB LBA `0x82`), which stalled.

Inspecting `scsibusctrl.h` and `scsibusctrl.cpp` showed that `ScsiBusController` overrode `xfer_from()` for DMA `DATA_IN` but never overrode `xfer_to()` for DMA `DATA_OUT`, causing `DBDMA0` `OUTPUT_LAST` to hit the base stub `DmaDevice::xfer_to() { return len; }` in `dmacore.h:114` without pushing data to the disk or signaling `SeqState::XFER_END` / `step_completed()`.

**Original Code Block (`artifacts/copland_emu/dingusppc/devices/common/scsi/scsibusctrl.h`):**

```cpp
    // DmaDevice methods
    int xfer_from(DmaChannel *ch_obj, uint8_t *buf, int len) override;
```

**Changed Code Block (`artifacts/copland_emu/dingusppc/devices/common/scsi/scsibusctrl.h`):**

```cpp
    // DmaDevice methods
    int xfer_from(DmaChannel *ch_obj, uint8_t *buf, int len) override;
    int xfer_to(DmaChannel *ch_obj, uint8_t *buf, int len) override;
```

**Original Code Block (`artifacts/copland_emu/dingusppc/devices/common/scsi/scsibusctrl.cpp`):**

```cpp
        case ScsiPhase::DATA_OUT:
            this->cur_state = SeqState::SEND_DATA;
            break;
```

*(No `ScsiBusController::xfer_to()` implementation existed.)*

**Changed Code Block (`artifacts/copland_emu/dingusppc/devices/common/scsi/scsibusctrl.cpp`):**

```cpp
        case ScsiPhase::DATA_OUT:
            this->cur_state = SeqState::SEND_DATA;
            if (this->is_dma_cmd && this->channel_obj)
                this->channel_obj->xfer_retry();
            break;
```

```cpp
int ScsiBusController::xfer_to(DmaChannel *ch_obj, uint8_t *buf, int len) {
    int bytes_moved = 0;

    if (!this->is_dma_cmd || this->cur_state != SeqState::SEND_DATA)
        return 0;

    if (len > this->to_xfer)
        LOG_F(WARNING, "%s: DMA xfer_to len > command xfer len", this->name.c_str());

    int dma_bytes = std::min(this->to_xfer, len);
    if (dma_bytes > 0) {
        if (this->bus_obj->push_data(this->dst_id, buf, dma_bytes)) {
            this->to_xfer -= dma_bytes;
            bytes_moved += dma_bytes;
        } else {
            LOG_F(WARNING, "%s: xfer_to failed to push data", this->name.c_str());
        }
    }

    if (this->to_xfer <= 0) {
        this->xfer_count = this->to_xfer;
        this->cur_state = SeqState::XFER_END;
        this->sequencer();
    }

    return bytes_moved;
}
```

### 23.2 Live Verification & Failure F-19 Isolation

Rebuilding `dingusppc` and booting `pmg3dt` (`256 MB` RAM) verified:

* **357 consecutive post-NuKernel Heathrow MESH SCSI-2 commands completed** (`#658..#1014`, up from 59), including live `WRITE(6)` HFS MDB volume mount and loading of system modules.
* **Live Boot Progress Bar Rendered:** The ATI Rage framebuffer (`0x82000000`, 640×480 8bpp) updated from `frame_md5=a93a31675ef7` to `f23d76468e27` (diff bbox `(170, 361, 467, 377)` — Copland's "Starting up..." progress bar).
* **Failure F-19 Isolated:** Immediately after SCSI command #357 (`t = 47.829s`), 7 unmapped physical accesses hit PowerSurge `Control`/`Platinum` video space (`0xF1000100`, `0xF1000140`, `0xF1000180`, `0xF10003A0`, `0xF8000000`, `0xF8000004`), followed by an `LLNub 0x03E8` handshake (`PC = 0xC0055BDC..0xC0055C0C`).

---

## Summary of Current Project State (Beta B2-S — Beige G3 F-08..F-18 Cleared Live, 357 MESH SCSI-2 Commands, Live HFS Mount & Boot Progress Bar, F-19 Isolated)

* **Clean-Room Repository:** `120+` tracked files, `make check` (`100%` ctest, synthetic HFS/PEF fixture test, Python syntax lint, `0` broken Markdown links) and `make debug` passing cleanly.
* **Verified Golden Image Stack (`32 MB`–`256 MB`, PPC `601`/`604e`/`750`):** `copland_b2s_256mb_ram256_tm_qd_copy_wm_navfix.img` with 11 tracked, non-destructive patches (`pm7500` **13/13** stress suites passing, including `STRESS-11B` end-to-end QuickDraw GX PDD disk write).
* **Beige G3 (`pmg3dt`, OF 2.0f1) Status:** **F-08 through F-18 CLEARED LIVE** (Grackle PCI Bus 0, `SWIM3`, `Cuda`, `AWACS`, and 357 consecutive Heathrow MESH SCSI-2 read/write commands + live HFS volume mount + "Welcome to Mac OS 8" boot progress bar on ATI Rage); **Failure F-19 ISOLATED** (7 unmapped accesses to PowerSurge `Control`/`Platinum` video `0xF1000100..0xF10003A0` / `0xF8000000` → `LLNub 0x03E8`).
* **Beta B4 Goals Locked:** Full driver parity for target PowerPC hardware; verification of complete memory isolation between the Classic environment and NuKernel; passing an exhaustive stress test suite without a single kernel panic or memory leak; Prototype SDK & OpenDoc/QuickDraw GX soak verification.

---

## Stage 24: Beige G3 (`pmg3dt`) Failure F-19 Dissected & Cleared Live (`ATI_DAC_CNTL` Monitor Sense + Pre-`open-dev` `AAPL,boot-display`) & Failure F-20 Isolated

### 24.1 Failure F-19 Root Causes & Clean Fix (`atirage.cpp` + `gossamer_of20f1_powersurge_shim.fs`)

Dissecting `.Display_Video_ATI_mach64`, `OldDisplay`, `FBufServer`, and `Mac OS Loader` resolved Failure F-19 (`"OldDisplay can't find a FrameBufferID"` / `DMGetNextResolution failed, status == -2419`) without any binary patch to `.Display_Video_ATI_mach64` or `BanditDriver` `dev0_guard`:

1. **`ATI_DAC_CNTL` (`0x00C4`) Hardware Monitor Sense (`dingusppc-copland-src/devices/video/atirage.cpp`):** Unmodified `.Display_Video_ATI_mach64` drives monitor sense lines via `ATI_DAC_CNTL` byte 3 (`ATI_DAC_GIO_STATE` bits `24..26`, `ATI_DAC_GIO_DIR` bits `27..29`) rather than `ATI_GP_IO`. Adding `ATI_DAC_CNTL` initialization in `ATIRage::ATIRage()` and `case ATI_DAC_CNTL:` handling via `disp_id->read_monitor_sense(gio_state, gio_dir)` in `ATIRage::write_reg()` returns live monitor sense (`mon_code = 0x06`, `Sense 1`) so `.Display_Video_ATI_mach64` initializes cleanly at `640×480` 8bpp.
2. **Pre-`open-dev` `AAPL,boot-display` & `AAPL,frame-buffer-address` Properties (`tools/boot/gossamer_of20f1_powersurge_shim.fs`):** `FBufServer::InitializePlugIn` only sets the boot-display flag (`flags[+116] |= 1`) checked by `OldDisplay` (`FBufGetFrameBuffers('boot', 1, ...)`) if the plugin node itself carries `"AAPL,boot-display"` (or matches `/AAPL,boot-display` `"FrameBufferID"`). Because Open Firmware `2.0f1` silently drops property writes on `/bandit/ATY,mach64_3DU` after `open-dev`, adding `0 encode-int " AAPL,boot-display" property` and `82000000 encode-int " AAPL,frame-buffer-address" property` **before** `open-dev` persists both properties into Copland's NameRegistry.
3. **`/platinum` `reg` Validation:** Removing `" reg" property` from `/platinum` triggered `PSMotherboard` `DFM-` `<IO System startup failure>` at `+2.56s`, verifying that `/platinum` must retain `" disabled" device-type` and `" reg" property` (`F1000000 1000 F1800000 400000`).

### 24.2 Live Verification & Failure F-20 Isolation

Booting `pmg3dt` (`64 MB` RAM, rebuilt `dingusppc`, updated `gossamer_of20f1_powersurge_shim.fs`, zero ATI binary patches, no `dev0_guard`) verified:

* `"OldDisplay can't find a FrameBufferID. No working graphics plugin?"` and `DMGetNextResolution failed, status == -2419` are **100% eliminated** on both `copland_b2_outer_banks_winref_fix.img` and `copland_b2_1gb_tester.img`.
* ATI Rage switched into live mode and painted the patterned desktop top strip (`frame_05_2d1492742de7.png` at `+1.61s`).
* **Failure F-20 Cleared (`+6.04s` → `0` LLNub Events, `VERIFIED`):** Stack walking `:PreemptiveSPI.c:540` (`0x01437c1c`) traced `InitializeProcess()` (`0x689374C0`, `:ProcessInit.c`) failing `CFragPrepareFragment("AppEnvFrag")` with `-2821` (`cfragInitFunctionErr`), isolated via `InitializeOneConnection` (`0x06E4C84`) to `Emulated68KContext` (`winref_fix` `PEF 0x1FDCC00`) returning `-4` (`unimpErr`) because Beige G3 ROM `79D68D63` places `Init68KEmulator` (`0x4CE73982`) at `ROM 0x36DAA4` — `+40` bytes past 68k opcode `0xFE0E`'s `dcbf` helper (`ROM 0x36DA7C`) rather than `+16`. Patching `addi r6, r6, 16` → `40` (`0x38c60010 -> 0x38c60028` at `winref_fix` `0x1FDD03C` / `1gb_tester` `0x3B82C3C`) completely eliminated `:PreemptiveSPI.c:540` and `:Errors.c:112`.
* **Failure F-21 Cleared (`VERIFIED`, Optional `/platinum` & Live ATI Rage Desktop):** Removing the synthetic `/platinum` node from [gossamer_of20f1_powersurge_shim.fs](../../../tools/boot/gossamer_of20f1_powersurge_shim.fs) and patching `PSMotherboard::updateDeviceTree` (`winref_fix` `0x2250A98`, `1gb_tester` `0x1A34E98`: `38600001 -> 48000030`) so missing `/platinum` skips cleanly prevented `FBufPlatinumPlugin` from claiming `MainScreen` at unmapped `0xF1800000`, yielding **`LLNub events: 0`**, **`Unmapped physical warnings: 0`**, and the live Copland Finder desktop (`Copland HD`, `Trash`, `Outer Banks` menu bar) on Beige G3 `pmg3dt` (`64 MB` RAM) over ATI Rage `0x82000000`.

---

## Stage 25: Beige G3 (`pmg3dt`) Failure F-22 Dissected & Cleared Live (`192 MB` & `256 MB` RAM Desktop Boot via `DBAT3` `gGrandCentralBase` Pinning)

### 25.1 Failure F-22 Root Cause & Disproven Hypotheses

With F-20 and F-21 cleared at `64 MB` (`task-2585`, `task-2642`) and `128 MB` (`task-2817` `128+0`, `task-2825` `64+64`), booting `pmg3dt` above `128 MB` (`192 MB` `128+64` in `task-2830`; `256 MB` `128+128` in `task-2606`, `task-2614`, `task-2626`) failed immediately after ATI Rage `640×480` 8bpp initialization (`~11.31s–11.56s`) with an `LLNub 0x03e8` → `0x044d` (`TaskHalted`, `len=186`) exception (`exceptKind = 0x0010`, vector `0x0300` DSI) at `0xC02CD73C` (`PSMotherboard::DisableInts + 0x18`, `lwz r5, 0x24(r4)`), where `r4 = gGrandCentralBase = 0x71000000 + RAM_SIZE` (`0x7D000000` at `192 MB`, `0x81000000` at `256 MB`):

1. **Disproven Hypotheses (`DISPROVEN`):**
   * *Physical MMIO Collision / Missing Initial HTAB Entry at `0x81000000`:* DingusPPC `regions` (`task-2495`) confirmed no physical aperture at `0x80000000`/`0x81000000`; physical HTAB inspection (`set msr=0x3000`, `task-2510`) confirmed `0x02e40700` contains `8000 0E04 F300 01B0` (`0x81000000 → 0xF3000000`) at `initializeInterruptTree` exit; and `192 MB` (`task-2830`) reproduced the identical fault on `0x7D000000` inside segment `sr7` (`VSID = 0x1B`).
   * *`PreprocessException` `PageFault` Nonzero Return (`0x02732C9C`):* Traps at `0x02732C9C` (`task-2635`), `0x02737BD8` (`task-2676`), `0x027380E4` (`task-2681`), and `0x0272EC90` (`task-2723`) all failed to fire before `TLLNub::BReportLLException` (`0x0275D580`, `task-2704`/`task-2711`/`task-2736`).
2. **Verified Root Cause (`VERIFIED`):** Between `initializeInterruptTree` (`0x01A33584`) and `START_PowerSurgeMotherboard` (`0x01A36030`), `gGrandCentralBase` is unmapped from the hardware HTAB in both `128 MB` and `256 MB` (`task-2665`, `task-2834`, `task-2856`), with an empty 64-bucket `SW-HTAB` (`0x3a40..0x3b40`, `task-2852`). Whereas `128 MB` faults `0x79000000` back into the HTAB (`task-2878`, `t = 14s`), `> 128 MB` (`192 MB`/`256 MB`, `sdr1 = 0x02E0001F`) hits an unresolvable `0x0300` DSI at `DisableInts + 0x18` (`0xC02CD73C`).

### 25.2 RAM-Agnostic `DBAT3` Fix & `64–256 MB` Live Verification

Because PowerPC `DBAT3` is unused (`0x00000000`) across all tested Copland boot stages, installing a 10-instruction RAM-size-agnostic `DBAT3` trampoline in the dead F-21 `/platinum` branch (`0x01A34E9C..0x01A34EC0`), branched from `initializeInterruptTree` exit (`0x01A33584: 38600000 -> 48001918`, returning to `0x01A33588`), reads `gGrandCentralBase` dynamically (`lwz r3, -0x28(r2); lwz r3, 8(r3)`) and pins `gGrandCentralBase..+512 KB → 0xF3000000` (`WIMG = 0101`, `PP = 10`) in `DBAT3`. Live `pmg3dt` boots on `scratch_f19_pmg3dt.img` verified the live Copland Finder desktop (`Copland HD`, `File Edit View Outer Banks` menu bar, `0` LLNub events) across **`256 MB`** (`128+128`, `task-2948`), **`192 MB`** (`128+64`, `task-2953`), **`128 MB`** (`128+0`, `task-2964`), and **`64 MB`** (`64+0`, `task-2959`) RAM. See [F-22 Deep Dive](../../failures/F-22_beige-g3-ram-above-128mb.md).

---

## Maintenance Note (2026-11-29): Beta B3 Codename "Piedmont"

Beta Milestone B3 (`M4`, 68k Compatibility & System 7.5.5 Apps) is now titled **Beta B3 "Piedmont"** throughout the documentation, following the `B1` "Tidewater" / `B2` "Outer Banks" convention. This is a naming change only; B3 scope and exit criteria are unchanged and still to be defined before B3 begins.

---

## Stage 26: `elf2pef v3.1` CFM ABI Fixes, Fedora Bundle Refresh & B2-S Stress Environment Restored (2026-11-29)

### 26.1 `elf2pef v3.1` (ADR-0007)
- **Defect (`STRONGLY SUPPORTED`, byte-level):** the v3.0 Saved-LR rewriter made non-leaf callees save LR at `caller_SP+8`. In SysV callers that slot is a local: in `PageAllocator.pef`, `SerialLog` (`code+0x28C` `90010148`) overwrote the `areaID` that `PageAllocator_NewFixed` reloads from `8(r1)` at `code+0x620`.
- **Fix:** per-TVect 32-byte CFM entry thunks; a 64-byte import frame (LR at `56(r1)`); build errors for unmapped imports (`__umoddi3`, `memcpy` previously defaulted to `Kernel`), unsupported relocations or sections, and stack-argument CFM entries.
- **Source fixes:** `BSUInt64ModUInt32` in `BlockStorageServer`, `memcpy -> BootUtilities`, and an Apple-style `va_list` block for `BootUtilities` `vsprintf` in `SerialLog`.
- **Verification:** `make check` + `make debug` PASS; `test_elf2pef_cfm_abi.py` `6/6` (`0/6` against v3.0).
- **Live `pmg3dt` (`VERIFIED`):**
  - `run_b2s_pef_ohci_live.py` PASS with v3.0 (`22,128 B`) and v3.1 (`22,864 B`).
  - `run_b2s_ndrv_autoload.py` with the uncommitted NDRV probe: Copland CFM resolved `NameRegistryLib`/`Debugger` and `B2S_NdrvInit` ran through its thunk, logging `lookup err=FFFFF60A`.
  - Injected `PageAllocator.pef` v3.0 and v3.1 both stop at `DefaultAllocator.c:168`; the LR clobber as its cause is `DISPROVEN`, and the import map matches ADR-0006 `15/15`.

### 26.2 Fedora Bundle & Stress Environment
- **Fedora bundle:** `dingusppc_copland_b2s_fedora_x86_64/` now carries the current patch and both OF shims, plus a native Fedora 45 binary rebuilt from `8dcac6fb` + patch. `build_native_fedora.sh` failed at CMake configure without the `capstone`/`cubeb` submodules and now initializes them.
- **Golden images:** `b2s_golden_patcher.py` at `d766611` reproduced both recorded golden images byte-for-byte (`d923a650…`, `c195505f…`). Current-HEAD images (with `BASE-OpenTptATalk-TeardownATConfig`) pass `hfsck -v` with `0` errors.
- **Harness defects found:**
  - (a) `pm7500` needs a seeded NVRAM: empty NVRAM leaves `--setenv` unapplied and OF never reaches ttya.
  - (b) Under a Wayland session SDL opened DingusPPC on the host display, so `xdotool` found no window and mouse steps were no-ops. The first smoke run misread the resulting guest restart (grey `?` disk) as `BLACK_SCREEN_HALT`.
- **After fixes:** `smoke_verify_env.py` PASS (`pm7500` `128 MB` + `256 MB`, `0` faults) and `STRESS-02` `SURVIVED (0)` on `pmg3dt` `128 MB` with the current Gossamer image.

---

## Stage 27: Full B2-S Stress Matrix, Harness Coverage Repair & Failure F-23 (Candidate) Isolated (2026-11-29/30)

- **Matrix (`VERIFIED`):** current-HEAD golden images, strict mode — `pm7500` 14/14 (`STRESS-01..13`, `STRESS-05` on `604e` and `750`) and `pmg3dt` 12/12 (`STRESS-01..04`, `06..13`) `SURVIVED (0)`; `STRESS-04` at 32 MB survived on both machines with the Alpha A2 NVRAM seed (no 32 MB-specific seed required).
- **Coverage audit (`VERIFIED`):** contact sheets showed `STRESS-07` (Monitors CP never opened), `STRESS-08` (PDDMaker alert absorbed all steps) and `STRESS-12` (System Log File access alert absorbed all steps) passed without exercising their targets.
- **Harness repair:** Xvfb pinning (Wayland leak), closed-loop pointer placement (three-frame cursor location robust to GX animation; edge-clamp re-homing), held presses for app switching under GXSlidemaster, keyboard-only Finder launches, `SERIAL_SEND_TIMEOUT` fault class, and per-test `target_exercised` evidence (frame saturation; dialog/PDD catalog evidence; HFS catalog + MDB `drNxtCNID`/file/folder counters).
- **Outcomes:** `STRESS-08` and `STRESS-12` exercise their targets on both machines with `0` faults (PDD file written to `Desktop Folder`; trashed items absent from the catalog with 183–186 CNIDs consumed). `STRESS-07` reaches Monitors CP and isolates **F-23 (candidate)**: `0x0451` "about to adjust" → `WindowNudging.c:685` / `:397` asserts → unhandled task exception at `0xC010C348` and repeating non-task exception at `0xC0005D60`, `kTrapException (0x700, program)`; reproduced on `pm7500` and `pmg3dt`. Not yet dissected (Rule 22 deep dive due on dissection/clearance).

---

## Stage 28: Beta B2-S Closed by Decision; Beta B3 "Piedmont" Opened (2026-11-30)

- **Decision:** [ADR-0008](../../decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md) records the owner's declaration that B2-S, though "not … completed to the most intense standard possible", met a standard "intense enough" to defer Failure F-23 to Beta B3 "Piedmont" and close the stage.
- **Deferred to B3 as mandatory closure gates:** in-guest driver binding (`B2S_Drivers.pef` lookup returns `-2550`; no `"AAPL,address"` mapping), the PageAllocator swap (`DefaultAllocator.c:168`), and `BSStoreRW` (SysV vs. Apple PowerPC 64-bit argument registers). **Deferred to B3:** Failure F-23 (candidate), evidence in `documentation/testing/evidence/F23_candidate_2026-11-30.json`.
- **B3 first deliverable:** a standardized 15-stage stress test suite reproducible by any tester outside the original environment (B2-S used a 13-stage suite).
- **Release:** annotated tag `beta-b2s-closed`; `develop` and `main` fast-forwarded to the closure commit.

---

## Stage 29: Beta B3 "Piedmont" Inaugurated — Finder Milestone Menu Renamed (2026-11-30)

- **Change:** the Finder milestone menu title (`fmnu` 512 and 518; "Spaz" → "Tidewater" → "Outer Banks" in earlier milestones) is now **"Piedmont"**. New tool [`patch_finder_menu_title.py`](../../../tools/reverse-engineering/patch_finder_menu_title.py) generalises the B2 rename: it rebuilds the resource data and map, keeps the fork's logical length (slack 91 → 95 B), and refuses in-place writes (Rule 15). `b2s_golden_patcher.py` gained `--finder-menu-title`.
- **Verification (`VERIFIED`):** `fmnu` 512/518 174 → 172 B; byte-level diff against the B2-S golden images confined to the Finder resource fork (`0x3a5607..0x3f75a4` within `0x3a5600..0x3f7600`); `hfsck -v` exit 0; live `pm7500` (128 MB, `601`) and `pmg3dt` (128 MB, `750`) boots show **File · Edit · View · Piedmont** and the opened menu (Empty Trash…, Eject Disk, Disconnect, Erase Disk…, Sleep, Restart, Shut Down) with `0` LLNub events. B3 golden SHA-256: `pm7500` `72ed9f3880f1b380351b3243de51c783b2c2daa72813ea64fc5298dbe0137655`, Gossamer `b22f9fc0dbd4f59394fcea814d9f72122b2c0c4a30ff0f7bd342acc985b9af05`.

## Stage 30: B3 Copland Stress Suite Verified; Reference Library and Power Mac Debugger Ingested (2026-11-30)

- **CST final verification (`VERIFIED`):** B3 golden images, `run_cst.py --machine {pm7500,pmg3dt}` — runs `20261130_163914` and `20261130_165054`. CST-01..CST-14 PASS on both machines (firmware Forth, microkernel, protection, Toolbox and Blue Box layers; 132/132 first-chance faults recovered per machine). CST-15 FAIL on both: the 68K store into a user-RO area ends in a recursive `kIllegalInstructionException` at `Emulator:RunEmulator+0x43C` (`0x6F306E44` pm7500, `0x7B2BCE44` pmg3dt); the application dies, the system survives. Recorded as provisional **F-24**.
- **Reference library (`VERIFIED` where stated):** the owner's D11E4 code compendium (Vols 1–15) matches the B3 image byte-for-byte except for the 10 files our golden patcher modifies, so it is a pristine-D11E4 hash manifest; its PPC disassembly of 68K/Forth/ASCII data and its "reconstructed headers" are not adopted. USB DDK r26 and ResEdit 3.0 guide reviewed; D11E4 has no USB stack, but its `'expt'`/`'ndrv'` driver packaging is the model the later USB stack follows.
- **Power Mac Debugger 2.1d13 (`VERIFIED`):** data fork matches the manifest (`dbab4037c6dd`). Its traceback names and marshalling format strings give the host-side protocol: 45 request opcodes with wire formats (Continue = 105, `L{LLD}W`, 22 B — identical to the harness), the notification table (`0x044c` TaskCreated, `0x044d` TaskHalted, `0x0451` PrintfMsg, …), type-2 ACK, re-ACK of a repeated sequence number, and "Propagate Exception" = Continue with `W` = 1. Harness defect fixed: `0x044c` had been counted as fatal (no retained run affected). Owner decision: the switch from the harness's type-0 decline to `W` = 1 is part of the F-23 work.
- **Next:** F-23 dissection (STRESS-07, `WindowNudging.c` in `System Libraries:Windows:Windows`), then F-24.

## Stage 31: Failure F-23 Dissected & Cleared Live; Harness Moved to Apple's "Propagate Exception"; Remaining Debug Output Triaged (2026-11-30)

- **F-Series scope (owner decision):** the F-Series is the Beta-stage failure series. A new series starts when the project enters its final stages of development. F-24 is confirmed as a number: the first failure isolated in the B3 era.
- **Trap loop `DISPROVEN` as an OS failure (`VERIFIED`):** the `kTrapException` / `0xC0005D60` loop was the harness's duplicate-ACK defect. It disappears with ACK-once on both machines (`20261130_171500`, `20261130_173824`).
- **F-23a (`VERIFIED`):** `DefaultNudgeWindowHandler` (`Windows` code `+0x12b94`) passes an uninitialised `ProcessInfoRec` to `GetProcessInformation`, and the `Processes` client returns `paramErr` unless `processInfoLength == 0x3c`. A 56-byte in-place patch adds the initialisation, as `SetupContextLayer` does, and keeps every assert.
- **F-23b (`VERIFIED`):** the nudge senders put `'brgn'`/`'obnd'` as `'rgnc'`, but both receivers ask for `'type'`. Four `desiredType` immediates were changed to `'rgnc'`.
- **Fix verification:** both patches are in `b2s_golden_patcher.py`. The rebuilt images differ from the old ones by 57 bytes and were promoted: `pm7500` `43795141…`, Gossamer `178327e8…`. STRESS-07 shows no `WindowNudging.c` assert on `pm7500` (`20261130_182119`) or `pmg3dt` (`20261130_182323`), and the depth changes are visible on screen.
- **Harness (`VERIFIED`):** first-chance task exceptions are now passed with ACK + op 105 `W = 1`. KernelCore `LLNubMain` treats `W ≠ 0` as "not handled". Full CST re-runs match the baselines on both machines (`20261130_182806`, `20261130_184951`; CST-01..14 PASS, 132/132 propagated, CST-15 = F-24).
- **Triage of the remaining debug output (`VERIFIED`):** the new `--capture-assert-context` reads the halted task's registers, back chain and symbols over the nub (opcodes 102/201/210/300, mapped from `TNubClient::HandlePacket`).
  - "about to adjust" is a `DebugStr` in Displays `DM_RedrawAll`.
  - `WindowEvents.c:976` comes from DesktopAnimation `deskAnimUpdatedProperty` invalidating an empty region.
  - `CoreClassicButtons.c:590` comes from Monitors CP `FlashControl` → `HiliteControl(ctl, 1)` (captured hilite `0x0001`; cosmetic).
  - All three are now recorded but not counted (`KNOWN_BENIGN_PRINTF`). **STRESS-07 is `SURVIVED (0)` on both machines**, including strict mode on `pm7500`.
- **Process lesson:** two emulator sessions on the shared Xvfb `:45` broke a CST run's final screenshot (a hung `import`), so its report was rebuilt from saved data. Screenshots now time out, and sessions are run one at a time.
- **Report:** [F-23 Deep Dive](../../failures/F-23_windownudging-assert-cascade.md).
- **Next:** F-24 dissection (CST-15, `Emulator:RunEmulator+0x43C`).


## Stage 32: Native System 7.5.5 Reference Machines (PowerPC + 68K) and the F-24 Re-Scope (2026-11-30/12-01)

- **Why (owner decisions 2026-11-30):** B3's 68K compatibility is "done" when 7.5.5 programs run "as though they were doing so on a native machine… completely agnostic to the true operating system", and F-24 must pass for B3 to close. "Agnostic" needs a measured native baseline, so the project built two native 7.5.5 machines to run next to Copland. Full reasoning: [B3 68K Side-by-Side Reference Rationale](../../research/B3_68K_Side_By_Side_Reference_Rationale.md).
- **PPC reference (`VERIFIED`):** System 7.5.5 is installed by Apple's Installer on DingusPPC `pm7500` (128 MB, 1.5 GB disk). Getting Drive Setup to work required a DingusPPC 53C94 fix: DMA-mode SELECT now buffers the command bytes. It is in `dingusppc_copland.patch`, and the Copland regression is unchanged. The owner's test programs were installed.
- **68K reference (`VERIFIED`):** the owner asked whether the 7.5.5 machine really ran 68K code; it was PowerPC (a 601 with Apple's 68K emulator), so a dedicated 68K machine was added.
  - Machine: QEMU 8.2.9 `q800` (Quadra 800, MC68040) in rootless podman.
  - Software: the owner's 7.5.5 CD is Power-Mac-only (`gbly` lists PowerPC machines; its Installer rejects the Quadra), so Apple's free universal System 7.5.3 was downloaded with owner approval and then updated with the owner's System 7.5.5 Update.
  - Settings: PRAM is persisted and the Memory control panel defaults restored (32-bit addressing on), with owner approval.
  - Speed: the CPU speed was calibrated to `-icount shift=6` (owner request). A patched QEMU lets the ROM measure its own timing (TimeDBRA 15,558, against 10,752 on a real Q800).
- **Step 1, first launch (2026-12-01):** 10 programs on both references. All pass on the 68K reference. On the PPC reference:
  - Lemmings refuses because the display is at Millions of colours (environment);
  - Glider PRO asks for its key disk; it is a fat application, so different code runs (architecture, `HYPOTHESIS`);
  - After Dark's Demo did not start (`UNKNOWN`).
  - Addmotion II was dropped from the test installs (owner decision).
- **Step 2, bus-error probe (`VERIFIED`, all three machines):** BusErrProbe, a new hand-written 68K application packaged by the C99 tool `mk68kapp`, shows the native contract on both references:
  1. vectors `0x8`/`0xC` hold valid system handlers;
  2. the program's own handler receives faults and can resume;
  3. an unhandled fault produces "unexpectedly quit… error of type 1".

  Copland **delivers faults correctly** (format $B frames, resume works), but its vectors are `0x000A0000`, so an unhandled fault takes the double-fault path and the program dies without an alert. Copland also reports `SysVersion` 8.0.
- **Step 3, F-24 re-scope (proposal, owner approval pending):** restore valid 68K system exception handlers, with the native dispatcher behaviour disassembled from 7.5.5. Drop the "full routing (kernel + Emulator)" direction, because it would be new kernel behaviour. Revise CST-15 so that the 68K side handles its own faults. [F-24 Re-Scope](../../research/findings/F24_Rescope_Native_7.5.5_Exception_Semantics.md).
- **Step 4, tooling and documentation:**
  - reference-machine scripts moved to `tools/s755-reference/`;
  - QEMU build in `tools/qemu-m68k/`;
  - [comparison plan](../../testing/B3_Native_7.5.5_Comparison_Plan.md);
  - Python register entries #52–#62;
  - 423 reference screenshots archived in `screenshots/`.
- **Owner decisions (2026-12-01):** all approved (comparison scenarios and pass rules, F-24 re-scope, CST-15 revision, report System 7.5.5 to 68K programs, 256 colours on all three machines for 68K comparisons). **Next:** F-24 RE (who should populate the 68K vectors) and the fix.

## Stage 33: Failure F-24 Dissected & Cleared Live — 68K Exception Vectors Restored, Finder "Unexpectedly Quit" Alert Enabled, CST-15 Revised (2026-12-01)

- **Root cause (`VERIFIED`):** D11E4 never installs system handlers for 68K exception vectors 2–9. A statement-order bug in QuickDraw `InitializeCursors` also writes Fixed `10.0` through a NULL pointer onto vectors 2/3, which is where `0x000A0000` came from (found with a temporary DingusPPC store watch). An unhandled 68K bus error therefore faulted again on the handler fetch, and the `Emulator`'s deliberate double-fault trap (`RunEmulator+0x43C`) recursed until the application died.
- **F-24q:** the two QuickDraw stores became `nop` (owner-approved option Q2). The cursor record is allocated zero-filled afterwards, so behaviour is unchanged.
- **R1 — new library (owner decision "the new library approach"):** the project C99 library `68kExceptionVectors` is loaded through a weak import added to `68kEnvironment`. Its CFM init points vectors 2–9 at Mixed Mode descriptors. Each native handler stores the 7.5.5 error number in `DSErrCode` and ends the application with `ExitTask(0, n)`. Result: no double fault; the application ends with status 1 (`VERIFIED`).
- **F-24f — the Finder alert (`VERIFIED` by PC trace):** Copland already turns an application's exit status into ProcessServer's `'obit'` and the Finder's `AlertErr(4000)`. But `PresentAlert` skips `Alert` unless the event's interaction level allows it. ProcessServer never set one, and Copland's `AESendEventCore` ignores send-mode interaction bits.
  - The fix appends one import (`AEPutAttributePtr`) and a TOC slot to ProcessServer, and rewrites its send routine to set `'inte'` = `'alwi'`.
  - Two earlier variants (send-mode bits; an `'auto'` parameter) and the "resource chain" theory were `DISPROVEN`.
  - BusErrProbe now ends with **"The application "BusErrProbe" has unexpectedly quit, because an error of type 1 occurred."** on both machines, as on native 7.5.5.
- **CST-15 revised (owner-approved):**
  - (i) 68K code handles its own bus errors: one format-$B frame with the accessed address, data unchanged, Mixed Mode exact;
  - (ii) "CST Fault Helper", launched by the Finder from Startup Items, takes an unhandled bus error; the harness matches the alert on screen and dismisses it.
  - Two D11E4 facts surfaced along the way: the Finder accepts `'odoc'` for an application without launching it; and a kernel `DelayFor` wait starves cooperative Blue Box applications, so CST Runner now waits with `WaitNextEvent`.
- **Verification (`VERIFIED`):**
  - full CST PASS with 0 UNEXPECTED on `pm7500` (`20261201_164300`) and `pmg3dt` (`20261201_164506`);
  - STRESS-07 `SURVIVED (0)` on both;
  - CST-08..11 halt counts unchanged;
  - images promoted (`d9f05ca3…` / `6d8c77ce…`, bit-reproducible; previous images kept as `*.pre_f24.img`).

  Report: [F-24 Deep Dive](../../failures/F-24_blue-box-68k-bus-error.md).
- **Owner decisions after clearing (2026-12-01):**
  - The canonical `68kExceptionVectors.pef` is tracked in `config/pef/canonical/`. GCC 13.3 and 16.2 build different bytes, and the guide's fingerprints depend on this file.
  - The Windows guide was updated and its Part 9 re-checked in a fresh Ubuntu 24.04 container: byte-identical images (`VERIFIED`).
  - R3 (report System 7.5.5 to 68K programs) is dropped unless a program's behaviour depends on the reported version.
- **Next:** the comparison runner (scenarios A-01..A-10 at 256 colours), which also watches for version-dependent behaviour; the remaining B3 closure gates (`blockers.md` items 1–3).

## Stage 34: Failure F-25 Dissected & Cleared Live — F-22 Carried into the Gossamer Golden Builder (2026-12-06)

- **Symptom (`VERIFIED`):** the promoted B3 Gossamer golden (`6d8c77ce…`) boots at 128 MB but at 256 MB halts about 5 s in: `0x044d` DSI (`0x0300`) at PC `0xC02CD73C` (`DisableInts+0x18`), then repeatedly at PC `0xC02CD804` (`icrDispatcher+0x24`, LR `0xC01C73B8` in `theInterruptDispatcher`, `r4 = 0x81000000`), then an endless "Page fault at unsuitable execution level." loop (run `20261206_080616_cst_pmg3dt_only_3`).
- **Root cause (`VERIFIED`):** F-22's HTAB eviction of `gGrandCentralBase = 0x71000000 + RAM`. Both fault sites are `lwz r5,36(r4)`. The golden builder applies the probe tool's `winref` table (F-11..F-21), which had no F-22, so neither the B2-S nor the B3 Gossamer golden ever carried F-22. Its original bytes are at `0x237D384` / `0x237EC9C` in both.
- **Disproven:** "fault PC `0xC01C73B8`, not F-22" (that is saved GPR0); "`ram256` also needed" (F-22 alone fixes it); driver / OhciUsb / OF upload (controls).
- **Fix (`VERIFIED`):** `"f22"` added to the `winref` table (`0x224F184`, `0x2250A9C`; 1 GB offsets + `0x81BC00`) and `patch_f22=True` in `b2s_golden_patcher.py`. PSMotherboard differs by exactly the 11 F-22 words. Staged `g37f22`: 256 MB PASS without and with B2S_Drivers bound (G2 verified at 256 MB), 128 MB PASS; hand-patched golden 256 MB PASS. [F-25 Deep Dive](../../failures/F-25_gossamer-256mb-dbat3.md).
- **Next:** carry `g37f22` through the owner's sequence (CST on staged images, then promotion); BlockStorageServer D11E4 rebuild A/B (G3) and the Navigation type-select trace.

## Stage 35: Beta B3 Images Promoted — BlockStorageServer Rebuild, Open Dialog Type-Select, 68K Compatibility (FBB-1…FBB-6), F-25 (2026-12-06)

- **G3 complete (`VERIFIED`):** the BlockStorageServer D11E4 rebuild beat the minimal-fix model in an A/B on both machines (the minimal model never reached the Finder) and, by the owner's decision, replaces D11E4's server through `b2s_golden_patcher.py --block-storage-server`; the minimal model was retired. A function-level trace confirms the rebuild serves all disk I/O.
- **Open dialog type-select cleared (`VERIFIED`):** Dialogs' `BeginInDialog` records the file list's focus before Navigation's list panel is active; the public `SetDialogKeyboardFocusItem` then skips the unchanged item, so the list never gets focus. Fix: always Unset/Set (`+0x2DC` `beq` → `nop`). X-TS and A-03 pass; adopted by the owner's condition.
- **FBB-1…FBB-6 (`VERIFIED`):** the six 68K-runtime failures (FBB-1 `_Pack7` selectors, FBB-2 `MACEVersion`, FBB-3 FixMath `Extended` traps, FBB-4 `_LayerDispatch` placeholders, FBB-5 HyperCard menus, FBB-6 TattleTech quit crash) are in the promoted images; deep dives FBB-1…FBB-4 written at promotion (FBB-5/6 earlier).
- **Promotion (`VERIFIED`, owner-delegated):** full CST PASS on `pm7500` (`20261206_121521`) and `pmg3dt` (`20261206_121714`), 0 unexpected; STRESS-07 `SURVIVED (0)` on both. Images `af44b020…` (`pm7500`) / `aa14d268…` (Gossamer), reproducible byte for byte from the tracked canonical libraries.
- **Next:** B3 stays open on its 68K-compatibility exit criterion; remaining comparison differences (D-series candidates, HyperCard diffs held by the owner) and the Blue Box on-demand question.

## Stage 36: Failures F-26 & F-27 Dissected & Cleared Live — Power Mac 7100 Input and Get Info (2026-12-06)

- **Power Mac 7100 bring-up (`VERIFIED`, owner request 2026-12-06):** Copland boots unattended to the Finder on DingusPPC `pm7100` (ROM `9B7A3AAD`, 136 MB) from a local 7100 variant of the promoted `pm7500` golden. The variant is made by the local builder `build/pm7100_tools/build_pm7100.sh`, not committed: 7.5.5 driver partitions, `itlc`/`KCHR` 0, option A (the Mac OS Loader's own PDM boot settings in `'nvrm'` 0), a boot-block bypass and the MacOSPrep boot-size fix. Two emulator fixes are permanent in `tools/scripts/dingusppc_copland.patch` (owner option 1): the PDM SIMM slot layout (HMC, `pm7100` only) and AMIC native interrupt mode (Copland's `NgaioPDMMotherboard` writes `Int_Ctrl` `0x80`; upstream aborted).
- **F-26 (`VERIFIED`):** with the Finder up, there is no mouse or keyboard input. One `0x0451`: `InDv` `createEntryErr`, `InputDevicesServer.c` line 236. `InputDevHandleDeviceAdded` names entries `InputDev-%X` from `gDeviceCount`, which is incremented only after the write lock is released. Two devices both got `InputDev-0`, `RegCreateEntry` returned `−2558`, and the assert path leaked the lock. Fix: 2 words at code `0x6EC` (name from the device record's address). Runs `20261206_225848_pm7100_v3indv` and `20261206_230328_pm7100_v3build`: pointer, menus, type-select and Command-O work. [F-26 Deep Dive](../../failures/F-26_pm7100-input-registry-race.md).
- **F-27 (`VERIFIED`):** Get Info on a disk crashes the Finder (`MACS` `kUnmappedMemoryException` at `_eEqualString+0x38`). The Finder's "Where" Control call uses `ioCRefNum = vcbDRefNum`, which D11E4's `VCBCreate` always sets to 0, and never sets `ioNamePtr`. D11E4's `Lookup_Driver` treats refNum 0 as a by-name search for Read/Write/Control/Status too, so it compares driver names with a stack leftover, which is unmapped on the 7100. Fix: 10 words in `Devices:Io_Common` (refNum 0 → `badUnitErr`, as in the classic Device Manager, `STRONGLY SUPPORTED`). Run `20261206_231831_pm7100_gi2`: the Info window matches the 7500's ("Where: Copland HD, unknown drive"). [F-27 Deep Dive](../../failures/F-27_pm7100-get-info-refnum-0.md).
- **Placement (owner, 2026-12-06):** both fixes are in the local 7100 builder now; they enter the `pm7500`/`pmg3dt` golden patcher at the next promotion, after a full CST. No image was promoted and nothing was committed.
- **Next:** the HyperCard and 68K differences (owner's standing order); the ResEdit option-1 redesign before staging; remove the temporary DingusPPC hooks before promotion.

## Stage 37: Failures FBB-7 & FBB-8 Dissected & Cleared, FBB-9 Provisionally Cleared; B3 Images Promoted after the First Full CST on All Current Builds (2026-12-07)

- **ResEdit refNum shim (`VERIFIED`, owner option 1 of 2026-12-06):** the Blue Box R1 library gives Resource Manager refNums a read-only path through 68K `_GetEOF`/`_GetFPos`/`_SetFPos`/`_Read`. The 68K stub looks the refNum up with `_GetFCBInfo` in the application's own context (scratch `p49`, run `20261207_003303`). Canonical `68kExceptionVectors.pef` → `2dddd6dd…`.
- **FBB-7 (`VERIFIED`):** with the 7.5.5 "System Copy" open, ResEdit drew no text. `FontObjectsBundle` `NewFontFamilySet` frees the replaced family-set record while every process's font results still point at it (trace `20261207_024118`: 162 lookups through freed records). Fix (owner option 1): the free at code `+0x8B54` → `nop`s. ResEdit as 7.5.5 on `p50` (`20261207_025046`). [FBB-7 Deep Dive](../../failures/FBB-7_resedit-font.md).
- **FBB-8 (`VERIFIED`):** Lemmings died about 10 s into Level 1 ("error of type 3"). D11E4 runs 68K sound callbacks (`SoundBundle` `SoundCooperativeTaskWrapper`) and VBL tasks (`Retrace` `ContextWrapper`) on the cooperative interrupt task, saving only mask `0x4F0F`. The program resumed with the interrupt task's PC (`0x014BBC86`). The owner's option 1 (`KernelCore` retry) was `DISPROVEN`: all Blue Box tasks share address space `0x4151`. Fix (owner Option A): mask → all 17 registers (four words). Lemmings plays and quits on `p58` (`20261207_074244`). [FBB-8 Deep Dive](../../failures/FBB-8_lemmings-interrupt-mask.md).
- **FBB-9 (`STRONGLY SUPPORTED`, provisionally cleared by the owner):** TattleTech's 68K exception at quit (18 of 138 runs before). On `p58`, 0 of 15 (`20261207_075127` … `084338`). [FBB-9 Deep Dive](../../failures/FBB-9_tattletech-quit.md).
- **Regression (`VERIFIED`):** A-01 (seven programs) on `p58`, run `20261207_084749`: 0 task halts; assert types as on `p40`.
- **F-26/F-27 ported** from the 7100 builder into the golden patcher (owner option 1 of 2026-12-06).
- **Emulator:** the temporary DingusPPC diagnostics (FNTRACE, DSITRACE, WATCH, serial port B, and others) were removed. The binary was rebuilt from base `8dcac6fb` + `tools/scripts/dingusppc_copland.patch` only; the hooks are kept locally as a diff in git-ignored `build/dingusppc_diag/`.
- **Promotion (`VERIFIED`, owner gate of 2026-12-07):** full CST PASS on all current builds: `pm7500` `20261207_093753`, `pmg3dt` `20261207_093943`, `pm7100` `20261207_094132` (the first full `pm7100` run), each with 0 unexpected. Images: `cd70858f…` (`pm7500`), `ba449fb4…` (Gossamer), `6a74dfa9…` (`pm7100`, local builder). Previous images kept locally as `*.pre_fbb7.img`.
- **Next:** the remaining HyperCard/68K differences (owner's standing order). Optionally, a longer TattleTech batch would make FBB-9 final.


## Stage 38: Failure F-28 Dissected — PCI Boot above ~340 MB; Owner Option 1 Fix Verified on a Local Candidate; RAM Ceiling Measured (2026-12-07)

- **Symptom (`VERIFIED`):** on the PCI machines (7500/8500/9500/7200 model rows) Copland does not boot above ~340 MB. 7500: 336 MB passes (`20261207_175945`), 344 MB fails (`20261207_180045`) with `Dispatcher: No kernel stacks available!` (CTR `CreateArea` 0xC01D18F8). PDM machines stop at 264 MB of hardware and are not affected.
- **Mechanism (`STRONGLY SUPPORTED`; pieces `VERIFIED`):** `MakeStaticMapping` maps every RAM page a second time before `InitializeStacks`. The extra mappings use 12-byte `PoolAllocateKernel` records (up to two per page). The kernel-resident pool's early memory is two fixed 1 MB static buffers in the data-only library `MemAllocatorGlobals` (data section 0x400008). Growing past them needs the `CreateArea` system call, and there are no kernel stacks yet. 2 MB ÷ 24 B ≈ 341 MB. Numbered **F-28** by the owner, who chose **Option 1** (enlarge the early pool).
- **Fix (`VERIFIED` on local candidate `f28i_pm7500.img` `0a3b821a…`):** `MemAllocatorGlobals` section 0x400008 → 0xA00008 with moved export offsets, and the `MemAllocators` size constants 0x440C/0x442C → 4 MB. Raising the constant alone is `DISPROVEN` (it overruns the buffers; tests A and C). Hardware probe 3/3, 0 unexpected, on: 7500 at 32/256/384/512/1024 MB, 7200 at 512 MB, 8500 at 1024 MB, 9500 at 1280 MB. Smaller splits (1+4, 2+4, 3+3) fail at 1280 MB. Cost ≈ 6 MB of resident memory on every machine. Not yet in the golden patcher; no CST yet.
- **Second limit (`VERIFIED`, un-numbered):** above 512 MB the File Manager cache's buffer locks fill the kernel `EVNT` ID category (maximum 32,767; `CreateLock` → −108). An experimental maximum of 131,072 (KernelCore static 0x1000B594) boots 1024 and 1280 MB. Owner number and fix choice pending.
- **RAM ceiling (`VERIFIED` / `STRONGLY SUPPORTED`):** the static RAM window is placed at 0x70000000 (read live at 1280 MB) and must end by kernel code at 0xC0000000. That gives a measured practical ceiling of **1280 MB**; 1536 MB stops early in the kernel. The absolute limit of the 32-bit RAM count is just under 4 GB.
- **Boot proofs:** TattleTech names the machine on all eight model rows at their stock-safe sizes (`screenshots/2026-12-07/…_tt_*`).
- **Next:** owner decisions (supported ceiling / memory cost; `EVNT` number and fix; 1536 MB scope), then port into `b2s_golden_patcher.py` for `pm7500`/`pmg3dt`, rebuild the 7100 image, and run a full CST on all current builds.

## Stage 39: Failure F-29 Dissected & Cleared; F-28 Sized per Image and Adopted in the Golden Patcher (2026-12-07)

- **Owner decisions (~20:55):** the kernel `EVNT` limit is numbered **F-29** and fixed by raising the maximum; F-28's pool size follows each machine's physical maximum (up to +6 MB for 1280 MB), per image; PCI machines and newer only (NuBus ≤ 264 MB ignored); 1536 MB out of scope until ports to newer PowerPC processors.
- **F-29 (`VERIFIED`):** above ~600 MB the File Manager cache's per-buffer locks (`CreateFSLock` → `CreateLock` → `CreateEventGroup` → `CreateID`) fill KernelCore's `'EVNT'` ID category (maximum 32,767; live read count = max at 1024 MB) and `CreateLock` returns −108. Fix: KernelCore code 0xB594 `li r4,32767` → `lis r4,2` (131,072). A booted 1280 MB system uses 67,840 IDs (`20261207_214735`). [F-29 Deep Dive](../../failures/F-29_pci-high-ram-lock-ids.md).
- **F-28 sizes (`VERIFIED`):** smallest tested kernel buffers 4+3 MB for 1024 MB (7500 `20261207_215427`; 3/3 and 3/4 fail) and 3+2 MB for 768 MB (Beige G3 `20261207_221304`; 2/3 fails; the unpatched Gossamer golden fails at 768 MB with F-28). The first (BigBlock) buffer is the one that matters. Correction: D11E4 ships these buffers at 256 KB; the 1 MB size was the B2-S fix for the same message at 128 MB.
- **Golden patcher (`VERIFIED`):** `set_early_pool_layout` / `install_early_pool_for_ceiling` (default 1024 MB `pm7500`, 768 MB `--gossamer`, `--ram-ceiling-mb`) and `install_kernelcore_evnt_max` under `--classic-compat`; unit tests pass (94). The 7100 builder strips F-28 (F-29 stays). The harness boots the Beige G3 at 512/768 MB. Staged: `st_pm7500.img` `83b9a155…` (byte-identical to the passing 1024 MB sizing image), `st_gossamer.img` `38e47c13…`, `st_pm7100.img` `4a639a07…`.
- **Boot proofs:** TattleTech names the machine on 14 more model variants with 0 task halts (6100/60 AV, 6100/66, Performa 6112/6115/6117/6118CD, 7100/66, 7100/66 AV, 7100/80 AV, 8100/100, 8100/100 AV, 8100/110, 7200/90, 9500/132). 6100/66 AV and 6100/66 DOS at 64 MB end in an emulator abort ("DMA access to unmapped physical memory 0x027FE000..0x02800FFF", across the 40 MB bank boundary; HYPOTHESIS: emulator limit).
- **Emulator patch (`VERIFIED`):** `tools/scripts/dingusppc_copland.patch` updated (clock emulation, PDM per-model RAM layout, 8100 Fast SCSI); diagnostics now opt-in; applies cleanly to base `8dcac6fb`.
- **Promotion (`VERIFIED`):** full CST on all current builds PASS with the updated emulator patch (`88503546…`): `20261207_222520` (`pm7500`), `20261207_222714` (`pmg3dt`), `20261207_222904` (`pm7100`), CST-15 included, UNEXPECTED 0. Promoted `pm7500` `83b9a155…`, Gossamer `38e47c13…`, local `pm7100` `4a639a07…` (previous kept as `*.pre_f28.img`); canonical `GestaltHardware.pef` updated (`5fa73677…`). 6100/66 AV and DOS boot proofs on one 32 MB bank: "Power Mac 6100 (100)".
- **Next:** B3 remaining order; F-28 docs for a future 9500 image (`--ram-ceiling-mb 1280`).

## Stage 40: Failures FBB-10 & FBB-11 Dissected & Cleared; Beige G3 Identity (Option B); USB Storage Published to Block Storage (2026-12-08)

- **Closure pass (`VERIFIED`):** A-01…A-10 on the promoted images found two Copland defects (numbered by the owner) and the Beige G3 reporting a Power Mac 7200 (ledger, "B3 Native Comparison", closure-pass notes; [ADR-0010](../../decisions/architecture-decision-records/ADR-0010-b3-closure-and-b4-carry-forward.md)).
- **FBB-10 (`VERIFIED`, cleared on staged images):** Disinfectant's full scan crashed on `pm7500`. D11E4 `Resources` `NewFile` builds each classic shadow resource map with `typeListOffset` 0 and an uninitialised header; Disinfectant walks the map chain itself and scans heap memory (layout-dependent). Fix: 14 words make each shadow map a valid empty map. A-09 PASS on both machines (`20261208_101938`, `20261208_102246`). [FBB-10 Deep Dive](../../failures/FBB-10_disinfectant-shadow-map.md).
- **FBB-11 (`VERIFIED`, cleared on release candidates):** MacDraw Pro's Cancel in the personalise dialog crashed on both machines. The DialogRecord lives in a 68K stack frame that the native `ExitToShell` path reuses before the quit-time window walks. Fix (owner option B): `Windows` skips windows whose port lies in the quitting task's stack (six sites + a range slot), set by R1. X-MDPC PASS `pm7500` `20261208_111053`, `pmg3dt` `20261208_113827`. [FBB-11 Deep Dive](../../failures/FBB-11_macdraw-cancel-stack.md).
- **G3 identity, option B (`VERIFIED` at 256 MB, probe `20261208_110958`):** the G3 shim keeps the native root `compatible` ("AAPL,Gossamer", "MacRISC"); `PSMotherboard` on the Gossamer image accepts "AAPL,Gossamer" as board type 4, and its family description lists it (the first attempt without that entry ended in DFM's "IO System startup failure", runs `20261208_104710`, `20261208_105302`). Gestalt `'mach'` 510, 0 task halts. Option D (own C99 G3 motherboard expert) is B4 (owner).
- **USB storage publication (`VERIFIED`, `pmg3dt`):** `B2S_Drivers` publishes a "BSUSBMassStorage" node and `DevNNotifyEvents(kDevNAdded)`; the new C99 mapping plug-in `BSUSBMassStorage` does the sector I/O. A 4 MB APM/HFS test medium mounts as "USB Disk" on the Finder desktop, and the mount's writes reach it. [USB-MSC Block Storage Publication](../../research/findings/USB_MSC_Block_Storage_Publication.md).
- **Next:** regressions on the release candidates (A-01, A-10, A-09; G3 at 128 MB with a boot proof naming the machine), then the canonical `68kExceptionVectors`, final staged goldens, the `pm7100` rebuild and the full CST on all current builds. If every machine passes: promotion, commit, push, and B3 closes under the owner's permission (2026-12-08).

## Stage 41: Beta B3 "Piedmont" Closed — Canonical R1 PEF Promoted, Final Goldens, Full CST PASS on All Current Builds (2026-12-08)

- **Regression re-runs on the release candidates (`VERIFIED`):** six runs, all PASS against the 2026-12-07/08 baselines — `pm7500` A-01 `20261208_121729`, A-10 `20261208_130215`, A-09 `20261208_130730`; `pmg3dt` A-01 `20261208_153948`, A-10 `20261208_162505`, A-09 `20261208_163056` (ledger, closure re-runs). **G3 boot proof (`VERIFIED`):** A-04 `pmg3dt` `20261208_163402` — TattleTech General panel shows "Machine = Power Mac G3 (510)" (`tt_tt_general.png`, sha256 `f38c2d7d…`), 0 task halts; the 7200 misreport is closed.
- **Canonical R1 PEF promoted (`VERIFIED`):** the `MarkReleasedStackForWindows()` build of `68kExceptionVectors` (FBB-11) became `config/pef/canonical/68kExceptionVectors.pef`, `e9faf4178fd28c6c6db3dfa51fac1fa9fa04802e7320bb9b5f71bfbb9086563f` (22,672 B); `CANONICAL_68K_VECTORS_SHA256` in the golden patcher updated to match.
- **Final staged goldens (`VERIFIED`):** `final_pm7500.img` `aa291f15…` and `final_gossamer.img` `055017bc…` — byte-identical to the FBB-11 release candidates (no rebuild diff); `final_pm7100.img` `c617c994…` rebuilt from `final_pm7500.img` with the local 7100 builder.
- **Full CST on all current builds (`VERIFIED`):** `20261208_164256` (`pm7500`), `20261208_164450` (`pmg3dt`, `"native_g3_root": true`), `20261208_164642` (`pm7100`, CST-01/02 N/A — no Open Firmware). All three `cst_report.json` verdict PASS, 0 unexpected, `SUITE END` present; 72 task halts handled, 1 expected-unhandled per machine.
- **Promotion (`VERIFIED`):** the finals became the goldens (`pm7500` `aa291f15…`, Gossamer `055017bc…`, `pm7100` `c617c994…`); the previous images (`83b9a155…`, `38e47c13…`, `4a639a07…`) are kept as `*.pre_b3c.img` in `assets/disk-images/`.
- **B3 closed:** the owner's closure condition ("B3 closes when no tests fail") was met on 2026-12-08; ADR-0010 accepted. Carry-forward into B4 "Appalachia": option D (own C99 G3 motherboard expert), the F-28 9500 image, the option-3 dead-stack gap (owner's option 3, not investigated), and ADR-0009 (Python removal) as the B4 exit gate.
- **Next:** Beta B4 "Appalachia" — evidence-gathering first; ADR-0009 (Python removal, owner 2026-12-02) is the B4 exit gate.

## Stage 42: Failure FBB-9 Finalized CLEARED; Owner Decisions Recorded (2026-12-09)

- **FBB-9 finalized CLEARED (owner, 2026-12-09):** the 30-run confirmation executed 2026-12-08 on the B4 image `b4_pm7500_programs.img` (`3ac82237…`, derived from the promoted `pm7500` golden `aa291f15…`): TattleTech A-04 ×30 (runs `20261208_171039`, `171423`, `171806` + chain `20261208_210426`–`224249`, one emulator at a time), 30/30 CLEAN — 0 exception exits, 0 task halts, no "unexpectedly quit" alerts. P(0 exits in 30) = 0.0151 (1.5%) against the 18/138 historical rate, below the deep dive's 5% "make it final" threshold; the owner finalized it CLEARED. The cause stays `STRONGLY SUPPORTED`, not `VERIFIED` (no run captured a VBL task changing A5 right before an exception); the trace alternative remains unrun. Documentation synced: [FBB-9 Deep Dive](../../failures/FBB-9_tattletech-quit.md), ledger, [FBB-8 Deep Dive](../../failures/FBB-8_lemmings-interrupt-mask.md), `documentation/README.md`, `CHANGELOG.md`, `progress/current-status.md`, `progress/development-log.md`, [ADR-0010](../../decisions/architecture-decision-records/ADR-0010-b3-closure-and-b4-carry-forward.md) carry-forward row; the 30 run directories and `screenshots/index.csv` rows are committed as evidence.
- **Owner decisions recorded (2026-12-09 morning, `B4_FBB9_DECISION_MEMO.md` answered):** Performa naming rule 12 — the generic "Power Mac [6100 | 6150] (75)" line satisfies "shows the machine"; CST §8.1 item 2 minimum-RAM boot tests retired (the test model saved for future use); remote `develop` fast-forwarded `6899163` → `cc3939a` on both GitHub remotes (done, verified); Option D (project-authored C99 Beige G3 motherboard expert) authorized as a prototype on scratch images, not committed, with deep web research of all G3/G4 Macintosh machine identifiers granted.
- **Next:** Option D prototype work (scratch images, no commit); B4 evidence-gathering continues.

## Stage 43: Option D Removed from the B4 Timeline; Demoted to a Side Project (2026-12-09)

- **Owner decision (2026-12-09 evening):** Option D — the project-authored C99 Beige G3 motherboard expert prototype authorized that morning — is removed from the B4 timeline. It becomes a **side project, to be pursued should resources allow**; it is not B4 scope, and no prototype implementation proceeds without owner re-authorization.
- **Artifacts preserved:** the design and state capture written before the demotion remain in the gitignored `build/d_prototype/` (`DESIGN.md`, `STATE.md`, `psmotherboard_data.bin`) and stay valid for a future resumption; `STATE.md` now carries a status header marking the pause. Nothing was committed — the prototype was never committed, per the authorization's terms.
- **B4 unchanged otherwise:** evidence-gathering first; the exit gate is ADR-0009 (Python removal, owner 2026-12-02). The ADR-0010 carry-forward row for the motherboard expert is annotated with the demotion; progress docs and CHANGELOG synced.
- **Next:** B4 evidence-gathering continues. Option D resumes only if resources allow and the owner re-authorizes.

## Stage 44: Failure FBB-12 Dissected and Fixed — 68K Exception-Exit Cleanup Once per Boot (2026-12-15)

- **Found by review (`VERIFIED`):** the full code review of 2026-12-15 (finding C1) flagged R1's plain once-flags in `68kExceptionVectors`. A trace build (`dprintf` via `Debugger`) showed every program's exception exit running on the Blue Box's own library instance (`inst 12ebe94`, pid `10004`, the only instance that installs the 68K vectors), so the first program crash of a boot set the flags for every later one. Run `20261215_055458` (A-05 BusErrProbe ×2): the second exit `started 1`, no cleanup. Normal quits are per program (`DISPROVEN` for that path, run `20261215_055104`).
- **Owner (2026-12-15):** "fix it"; numbered **FBB-12** (the first FBB number of B4).
- **Fix (`VERIFIED` on `pm7500`; committed on `feat/f22-b2s-ndrv-live`, not pushed):** `gExceptionExitStarted` and `HideApplicationLayer`'s `hidden` became per-process sets (`ExitProcessSet`, `FirstTimeForProcess()`, 8 slots keyed by `CurrentKernelProcessID()`). Re-test: A-05 ×2 `20261215_060351` both exits run the cleanup and the hide; A-01 `20261215_060842` normal quits unchanged; `make check` PASS (17/17, toolchain-eq 16 identical). R1 build 22,672 B → 23,040 B. [FBB-12 Deep Dive](../../failures/FBB-12_exception-exit-cleanup.md).
- **Next:** owner decisions — promotion of the canonical `68kExceptionVectors.pef` and its SHA (README, Python and C99 `goldenpatch`); golden and `pm7100` rebuild; CST on all current builds.

## Stage 45: FBB-12 Promoted — Per-Process 68K Exception-Exit Cleanup in the Goldens (2026-12-16)

- **Owner-delegated decision (2026-12-16):** with the owner away, the supervisor was authorized to make the day's large decisions (`documentation/progress/delegated-decisions-2026-12-16.md`); decision #3 promoted FBB-12 (fix commits `c821ee0` + `3a64c89`), subject to decision #2's C-parity condition.
- **Canonical PEF pinned (`VERIFIED`):** the follow-up build of `68kExceptionVectors` (per-process cleanup, 23,072 B, `fef2a8cd0c0059cea32e9f0404d0e29fddc4ba9132fe3347ef7248f854cc81ac`) replaced `e9faf417…` as `config/pef/canonical/68kExceptionVectors.pef`; its SHA was updated in `b2s_golden_patcher.py` and the C99 `goldenpatch`. Provenance: the staged build log records the installed PEF (`build/logs/staging_py_pm7500_20261216.log`); the post-pin `make check` reports the canonical equal to a fresh C build (timestamp masked).
- **Promotion gate (`VERIFIED`):** the C `goldenpatch` (pinned canonical) reproduced the staged Python builds byte for byte — `pm7500` `02ecfbb1f60a6238…` and Gossamer `fae4d579852f1426…` both `cmp` equal (`build/logs/promotion_gate_20261216.log`, `GATE_EXIT=0`); the staged-vs-golden HFS diff was only the vectors fork and its catalog length field (`build/logs/staged_vs_golden_hfsdiff_20261216.log`).
- **Full CST on all current builds (`VERIFIED`):** `20261216_084918` (`pm7500`), `20261216_085335` (`pmg3dt`), `20261216_085757` (`pm7100`, CST-01/02 N/A) — all `VERDICT PASS`, 0 unexpected. Same-day baselines on the pre-promotion images also PASS (`20261216_083018`, `083441`, `083803`).
- **Re-tests on the staged images (`VERIFIED`):** A-05 ×2 `20261216_090211` PASS (screenshots byte-identical to the fixed trace run `20261215_060351`); A-01 `20261216_090715` PASS.
- **Promotion (`VERIFIED`):** the staged images became the goldens (`pm7500` `02ecfbb1…`, Gossamer `fae4d579…`, `pm7100` `db42664a…` — rebuilt from the staged `pm7500` with the local 7100 builder, which stamps 6 date bytes and is not bit-reproducible); the previous images (`aa291f15…`, `055017bc…`, `99ecd214…`) are kept as `*.pre_fbb12.img` (`build/logs/promotion_golden_write_20261216.log`). Post-pin `make check` PASS: 26/26, `equivalence: 16 identical, 0 different, 0 skipped`, 0 broken links (`build/logs/make_check_promotion_20261216.log`, `EXIT=0`).
- **Fallbacks:** tag `backup/2026-12-16/3-fbb12-promotion` = `977870a`; copies with `SHA256SUMS` in `build/fallback_2026-12-16/3-fbb12-promotion/`.
- **Documentation synced:** [FBB-12 Deep Dive](../../failures/FBB-12_exception-exit-cleanup.md) (status PROMOTED, §4.1), ledger, `current-status.md`, `development-log.md`, `CHANGELOG.md`, `tests/b2s_stress_env/README.md`, `config/pef/canonical/README.md`, the Windows setup guide, the CST suite spec.
- **Next:** B4 evidence-gathering continues; the open FBB-12 test (a two-crash boot whose second program has windows) stays open.

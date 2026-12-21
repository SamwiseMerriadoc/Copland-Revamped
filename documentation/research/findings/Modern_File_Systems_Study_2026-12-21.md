# Reading modern disk formats in Copland: study

**Date:** 2026-12-21
**Request:** owner, 2026-12-21: have Copland use HFS+, and read disks in the formats current Windows, Mac and Linux systems use, now that USB storage works. A study and a test-bed first, with no edit to the main system.
**Status:** study complete for this pass; test-bed built and passing on the host (§8.2); guest-side prototype built and installed on scratch images, **not booted: the owner cancelled the guest boots on 2026-12-21** (§8.3). Added the same day: the boot chain and whether HFS+ can become Copland's own file system (§11), and a [staged plan for an HFS+ system volume](HFSPlus_System_Volume_Plan_2026-12-21.md).
**Location:** this file and the [plan for an HFS+ system volume](HFSPlus_System_Volume_Plan_2026-12-21.md) are in `documentation/research/findings/` (owner, 2026-12-21). The evidence (extracted binaries, listings) and the test-bed are local and untracked: `build/modern_fs_study/` and `build/modern_fs_testbed/`. Where the test-bed's code should live in the repository is still decision 3 in §10.
**Nothing in the main system was changed:** no golden image, no shipped library, no patch set. No code from this work is in the repository.

Every finding is classed `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN` or `DISPROVEN` as `AGENTS.md` rule 2 defines them. `VERIFIED` here means read from a binary named in Appendix A, or from a command's output in this session.

---

## 1. Summary

1. **Copland D11E4 reads classic HFS only, on Apple-partitioned disks only (`VERIFIED`).** The image holds exactly one volume-format plug-in (`HFSFileSystem`) and two partition-map plug-ins (`BSApplePar`, `BSAppleCDPar`). The HFS plug-in accepts one signature, `BD` (`0x4244`), and nothing in its code compares against `H+` or `HX`.
2. **The design has real plug-in points, and both are reachable without patching any Apple binary (`VERIFIED` from the code; not yet run live).**
   - **E1, partition maps:** a Block Storage *partitioning plug-in* is a file of type `'ndrv'` in `Hardware Support` that exports `BlockStoragePartitioningPIOps`. The interface is in Apple's own D11E4 header. This is where MBR and GPT attach. The project's `BSUSBMassStorage` already uses the sister interface (mapping plug-ins).
   - **E2, volume formats:** the File Manager keeps a list of *FS agents* (Apple's documents call them volume-format plug-ins). An agent is a kernel message port plus a control block created with `CreateFSAgentCB` and put on the list with `EnqueueFSAgentCB`; both are exported by `FSCommon`. This is where HFS+, FAT, exFAT, NTFS and ext attach.
3. **Two things in D11E4 are unfinished and shape the work (`VERIFIED`).**
   - The agent protocol's "do you recognize this volume?" request carries no device, and the HFS agent answers yes to everything. The File Manager then sends the mount to the first agent that said yes and does not try another if it fails. A second agent appended to the list would never be asked. A new agent must therefore sit **in front of** the HFS agent and pass classic HFS volumes on to it (possible with exported calls only), or D11E4's dispatcher must be patched to fall through (a main-system change, later).
   - The agent side of the protocol (about 40 request codes and their parameter blocks) is in no header. It has to be recovered from `HFSFileSystem` (246 named functions, a debug build with traceback names) and `FSDispatch`. That recovery is the largest single cost of the whole project.
4. **Recommendation:** one new agent, "foreign formats", read-only at first, built on one shared C99 core with a reader per format, plus one new partitioning plug-in for MBR and GPT. Order: partition plug-in → HFS+ read-only → FAT32 and exFAT read-only → NTFS and ext4 read-only → write support for HFS+ and FAT/exFAT only if wanted. APFS, Btrfs and XFS: detect and name them, do not read them (§5).
5. **The test-bed** has that shared core working on the host today: partition schemes, format detection, and readers for HFS, HFS+/HFSX, FAT12/16/32, exFAT, NTFS and ext2/3/4, in freestanding C99 that also compiles for PowerPC 601 with no library dependencies. Results are in §8.
6. **HFS+ as Copland's own file system (added 2026-12-21, §11):** feasible in steps. Read-write HFS+ on other disks changes nothing in how Copland starts. An HFS+ *system* volume is reachable through a small classic HFS wrapper, because the two loaders that run before the kernel read classic HFS only (`VERIFIED`) while the running system chooses its system volume without regard to format (`VERIFIED` from code, not run). Classic HFS itself cannot be removed.

---

## 2. Which formats matter in 2026

### 2.1 Volume formats

| Format | Who writes it by default in 2026 | Where a Copland user meets it | Matters? |
| --- | --- | --- | --- |
| **HFS (classic)** | nobody; macOS dropped even read support in 10.15 | old Mac disks, CD-ROMs, everything Copland itself makes | already works |
| **HFS+ / HFSX** (Mac OS Extended, journaled or not, case-sensitive or not) | Mac OS 8.1 to macOS 10.12 as the default; still selectable in Disk Utility; Time Machine disks before macOS 11; most disk images of Mac software from 1998 to 2017 | the obvious next step for a Mac system; any disk a modern Mac formats "Mac OS Extended" | **yes, first** |
| **APFS** | macOS 10.13 and later (2017), default for everything including external disks formatted on a current Mac | a USB disk formatted on a current Mac without choosing otherwise | yes in principle; hard (§5.2) |
| **FAT32** (and FAT16/FAT12) | cameras, small USB sticks, SD cards up to 32 GB, EFI system partitions; every system reads and writes it | the most likely format of a small USB stick | **yes** |
| **exFAT** | SDXC cards and USB sticks above 32 GB out of the factory; the usual choice for a disk shared between Windows and Mac | large USB sticks and camera cards | **yes** |
| **NTFS** | Windows system and data disks; external hard disks sold for Windows | external hard disks | yes, read-only |
| **ext4** | most Linux distributions' default (Debian, Ubuntu, Mint, others) | Linux users' disks | yes, read-only |
| **Btrfs** | Fedora Workstation (since 33), openSUSE, some NAS devices | Linux users' disks; this very workstation | detect only (§5.6) |
| **XFS** | RHEL and derivatives; Fedora Server | Linux server disks, rarely on USB | detect only (§5.6) |
| **ISO 9660 / UDF** | optical media and their images | CD/DVD images; D11E4 planned High Sierra and ISO 9660 plug-ins (§3.1) | out of this study's request; noted as a natural follow-on |
| **ReFS**, **ZFS**, **F2FS**, **bcachefs** | Windows Server / Dev Drive; NAS and servers; Android; a few Linux users | very unlikely on a disk brought to Copland | no |

The sources for the "who writes it" column are the vendors' own documentation and are common knowledge; I did not re-verify each default in this pass (`STRONGLY SUPPORTED`).

### 2.2 Partition schemes

| Scheme | Who writes it | Copland today |
| --- | --- | --- |
| **Apple Partition Map (APM)** | 68K and PowerPC Macs; Copland's own disks | read by `BSApplePar` (`VERIFIED`) |
| **MBR** (with extended/logical partitions) | DOS/Windows before UEFI; nearly every USB stick and SD card out of the factory | **not read:** no plug-in (`VERIFIED`, §3.3) |
| **GPT** (with protective MBR) | every current Windows, macOS and Linux installer; any disk over 2 TB | **not read** (`VERIFIED`) |
| **none ("superfloppy")** | some USB sticks, floppies, most disk images of a single volume | only where the driver plug-in itself says the device is a file system (floppies) (`STRONGLY SUPPORTED`, §3.3) |

A modern Mac formats an external disk as GPT + APFS or GPT + HFS+ by default; APM + HFS+ only when asked. So even for HFS+, the partition plug-in matters as much as the volume format.

---

## 3. How Copland D11E4 mounts and reads volumes today

Method: the fragments were read from a scratch copy of the current `pm7500` golden (`78069901…`), with the `pef-analysis` toolchain (traceback names, Ghidra 12.1.4 decompilation as a reading aid, disassembly for anything load-bearing). Hashes, addresses and listings: Appendix A. D11E4's own File Manager libraries are debug builds with function names.

### 3.1 What Apple said it would be

- *About the Copland File System* (D9, 1995-10-17) and *File Navigation and Access* (D11E4, 1996-04-30), both in `assets/reference/copland_bitsavers_txt/`: "The Mac OS 8 File Manager does not include code that is specific to a particular volume format. Instead, it dispatches messages to plug-ins". They list plug-ins for HFS, AFP, DOS FAT, High Sierra, ISO 9660, Photo CD and Audio CD, and services for plug-in writers: cache management, range locking, B\*-tree support, notification and control-block services.
- `FileManagerTypes.h` (Universal Interfaces 3.0d4): "`FSAgentObjID` is used to indicate a specific registered FS Agent … an object ID to which requests for the given agent should be sent", and the agent result codes `E_VolNotRecognized`, `E_NoSuchFSAgent`, `E_AgentIncomplete`.
- **Of those plug-ins, D11E4 ships only HFS (`VERIFIED`):** a string search of the whole image finds one agent entry point (`FSHFSAgentEntry`) and two `BlockStoragePartitioningPIOps` exporters. There is no FAT, ISO 9660 or AFP agent on the disk.

### 3.2 The chain from a disk to the Finder (`VERIFIED` unless marked)

```
SCSI target / USB medium            (SCSIServer, or the project's B2S_Drivers)
  └─ Name Registry node + DevNNotifyEvents
      └─ Block Storage expert      (BlockStorageServer, task 'BSEX')
          ├─ mapping plug-in        BSSCSIDisk / BSUSBMassStorage …   → physical Store
          ├─ Store published as "RawDisk" when the plug-in says it is partitionable
          ├─ partitioning plug-in   BSApplePar / BSAppleCDPar         → one Store per partition
          └─ Store whose descriptor says isFilesystem → DevN 'file' notification
              └─ File system expert (FileManagerCore, task 'FMEX': FSExpert)
                  ├─ BSStoreOpen(store) → connection
                  ├─ VolumeMount request (code 0x03041316) to the File Manager's dispatcher
                  │     └─ FSDispatch: FMFamilyVolumeMount walks the FS agent list
                  │           └─ HFS agent (HFSFileSystem): VolumeMount
                  └─ on success: volume registered, Finder shows it
                     on failure: Store set offline, nothing shown
Classic programs: the "Files" library (PBxxx, FSSpec, vRefNum, dirID) → File Manager FS* calls
```

### 3.3 Block Storage and partition maps

- **A Store becomes a file system only through a flag.** `BlockStorageServer` notifies the `'file'` category for a Store whose `isFilesystem` flag is set, and otherwise publishes it for further plug-in matching (project rebuild `block_storage_server_d11e4.c`, `SetupStoreTask` and `ExpertHandleStoreStateChange`; the rebuild is D11E4-matching and is what the goldens run).
- **`BSApplePar`** (`58e05b27…`, 4,960 B):
  - `BSAPPIExamine` requires 512-byte blocks, reads block 1 and wants the signature `PM` (`0x504D`); it then checks every map entry and answers certainty 4. Anything else gets certainty 0.
  - `BSAPPIGetEntry` sets `isFilesystem` to 1 exactly when the partition type begins with `Apple_HFS` (a 9-character compare), and 0 otherwise.
  - Its description matches the device name `RawDisk`, service `'blok'`.
- **Consequences:**
  - A disk with an MBR or a GPT has no `PM` block: no partitioning plug-in claims it, and none of its partitions ever reaches the File Manager (`VERIFIED` from the code path; not run live).
  - An HFS+ volume on an Apple-partitioned disk also has the type `Apple_HFS` (Apple TN1150), so it **does** reach the File Manager, and fails there (§3.5).
  - The Name Registry `name` of every file system Store is the literal `Apple_HFS`, whatever it holds (rebuild line 2108, D11E4 behaviour).
- **The partitioning plug-in interface is documented by Apple** (`BlockStoragePlugin.h` in `assets/reference/d11e4_headers/`): `Examine`, `Init`, `Cleanup`, `InitializeMap`, `GetInfo`, `GetEntry`, `SetEntry`, behind a 16-byte header with the version `0x02011996`. `BSApplePar`'s exported table has exactly that shape (data `+0x110`).

### 3.4 The File Manager and its agents

- **Start-up** (`FileManagerCore`, `bcabb4b2…`): `FSInstallFileManager` creates `:Servers:FileManager`, starts the dispatcher (`InstallFSDispatch`, task `'FMgr'`), then `InstallHFS`, then the expert (`InstallFSExpert`, task `'FMEX'`), and waits for the boot volume.
- **`InstallHFS` is the whole of agent registration**, and uses only exported calls:
  1. `CreatePort`, `CreateObject` on that port, `AcceptMessage(port, all types, FSHFSAgentEntry, …)`;
  2. `InitHFSAgent(object)`, which calls `CreateFSAgentCB`, fills the control block, and ties it to the object with `SetObjectInformation`;
  3. `RequestMasterWriteLock`, `EnqueueFSAgentCB(cb)`, `ReleaseMasterWriteLock`.
  `FileManagerCore` imports `InitHFSAgent` and `FSHFSAgentEntry` from `HFSFileSystem` by name: the HFS agent is hard-linked, there is no folder scan for agents (`VERIFIED`: no such code in `FileManagerCore`'s ten functions).
- **The agent control block** (`FSCommon` `CreateFSAgentCB`: 0x84 bytes, type 5), as `InitHFSAgent` fills it:

  | Offset | Content |
  | --- | --- |
  | `+0x3C` | the agent's kernel object ID (where requests are sent) |
  | `+0x40` | `'nHFS'` |
  | `+0x44` | 1000 (meaning `UNKNOWN`) |
  | `+0x48`…`+0x5C` | cache callbacks: get block, release block, set end of fork, set block size, read blocks, write blocks |
  | `+0x68`, `+0x6C` | asynchronous read and write callbacks |
  | `+0x78`…`+0x80` | map fork block, fork unique ID, fork modified |

  These callbacks are how `FSCommon`'s shared cache calls back into a format: the "cache management" service of §3.1.
- **`EnqueueFSAgentCB` appends** to the list (its glue resolves to `QueueAppend`).
- **Mounting** (`FSDispatch`, `20469622…`, `FMFamilyVolumeMount`): under the master read lock it walks the list from the head, sends each agent a *recognize* request (code `0x01035101`), and sends the mount to the first agent that answers 0. If none does, the result is `0xF5001002` (`E_VolNotRecognized`). It does not go on to the next agent when the chosen agent's mount fails.
- **The recognize request has no device in it:** `InitializeRequest` builds it from the request code and one word of the original; the Store connection of the mount request (at `+0x10`) is not copied.
- **`FSExpert`** (`FileManagerCore`): on a mount failure it prints `FileManager:kVolumeMount:Disk %d failed…`, sets the Store offline and goes back to waiting. There is no retry and no user dialog at this layer. What the Finder shows for such a disk is `UNKNOWN` (not run).
- **`FSCommon`** (188,880 B) exports what the documents promised to plug-in writers: a B-tree module (`BTOpenPath`, `BTSearchRecord`, `BTIterateRecord`, `BTInsertRecord`…), the cache (`CacheOpenVolume`, `CacheReadRange`, `CacheGetForkBlk`…), control blocks for volumes, objects, forks, paths and iterators, range locks, object references and notifications.

### 3.5 The HFS agent

`HFSFileSystem` (D11E4 original `dae63d58…`; the golden's copy `af786f54…` has the project's D2 fix appended; every function below is byte-identical in both, checked):

- **Entry:** `FSHFSAgentEntry` → `ProcessFSRequest`. A request starts with a 16-byte header (byte 1 = `0x0F`, size, byte 5 = `0x0A`, offset of the reply area, request code). `0x01035101` → `RecognizeVolume`; `0x01035102` → `SupportsRequest`; everything else → `ServiceUserRequest`, a switch over 40 request codes (mount, unmount, locate, iterate, get and set properties, stream open/read/write/allocate, mapped files, object create/delete/move/copy/exchange…; table in Appendix A).
- **`RecognizeVolume` returns 0 for every request (`VERIFIED`, code `+0x494`):** it has no device to look at (§3.4).
- **`VolumeMount`** (code `+0xC5F0`): reads the 512-byte block 2 of the Store through `BSStoreConnRead`, and compares the first word with `0x4244` at code `+0xC7B0`. Any other value returns `0xF5001002`. The whole code section contains **no** compare against `0x482B` (`H+`) or `0x4858` (`HX`).
- **So today:**

  | Disk | What happens | Class |
  | --- | --- | --- |
  | APM + HFS | mounts (the project's everyday case, and the USB result of 2026-12-08) | `VERIFIED` |
  | APM + HFS+ | reaches the HFS agent, `BD` test fails, `E_VolNotRecognized`, Store set offline; nothing on the desktop | `VERIFIED` from code; not run live |
  | APM + HFS wrapper around HFS+ (disks made by Mac OS 8.1 to 10.4 for old machines) | the wrapper is a valid `BD` volume and mounts as a small HFS volume holding only Apple's "where have all my files gone?" note; the real contents stay invisible | `STRONGLY SUPPORTED` (the mount test is the signature only); not run |
  | MBR or GPT + anything | no partitioning plug-in; never reaches the File Manager | `VERIFIED` from code; not run live |
  | unpartitioned FAT/exFAT/HFS+ USB stick | the USB plug-in reports "partitionable", `BSApplePar` declines; never reaches the File Manager | `VERIFIED` from code; not run live |

- **Sizes:** `GetFMDeviceInfo` turns the Store's 64-bit size into a 32-bit count of 512-byte blocks, so the HFS agent addresses at most 2 TB of device (`VERIFIED`). Apple's document claims HFS volumes up to 256 TB for Copland through large allocation blocks; whether D11E4 behaves on anything over 2 GB or 4 GB is `UNKNOWN` (never tested by this project).

### 3.6 The classic interface

- `Files` (202,776 B) implements the PBxxx/HFS calls for programs (and the Blue Box) on top of the File Manager's `FS*` calls: it imports `FSObjectIterate`, `FSObjectGetProperties`, `FSStreamAllocate` and so on, and keeps its own VCB and FCB tables (`VCBReadPropertiesFromVolume`, `VolumeMountComn`…) (`VERIFIED` from imports and names).
- A volume therefore shows itself to programs through **properties**. The image names three families: `kFSFileManager…` (name, dates, lock, sizes, counts, volume format, capabilities), `kFSUserExperience…` (Finder basic and extended info, icons, comments, document type and creator), and `kHFSFileSystem…` (MDB fields, start blocks, clump sizes, file type) (`VERIFIED`: the exported names are in `FileManager`'s symbol table).
- **Which properties `Files` and the Finder insist on is `UNKNOWN`**, and is the first thing the integration work must establish: an agent for a foreign format has to answer at least those, including HFS-flavoured ones (a persistent reference that works as a file ID and directory ID, Finder info).
- The old external file system route of System 7 (`ToExtFS`, the File System Manager of `FSM.h`): `Files` sets the low-memory hooks (`LMSetToExtFS`, `LMSetExtFSHook`, `LMSetFSQHdr`), but whether anything ever calls through them is `UNKNOWN`. Not pursued: it would serve only the classic interface, and D11E4's native route is the agent list.

### 3.7 The exact extension points

| | Where | Interface known? | Needs a change to an Apple binary? |
| --- | --- | --- | --- |
| **E1** | partitioning plug-in: `'ndrv'` file in `Mac OS Folder:Hardware Support`, exports `BlockStoragePartitioningPIOps` and `TheDriverDescription` (match name `RawDisk`, service `'blok'`); the expert picks the plug-in with the highest `Examine` certainty | yes, Apple's header plus `BSApplePar` as the worked example | no |
| **E2** | FS agent: port + object + `AcceptMessage` handler; `CreateFSAgentCB`; `SetObjectInformation`; `EnqueueFSAgentCB` under the master write lock; then moved to the head of the list with `QueueRemove` + `QueuePrepend` (both exported by `FSCommon`) | registration: yes (`InstallHFS`, `InitHFSAgent`). Requests: only the header and the mount request so far; the other ~38 parameter blocks must be recovered from `HFSFileSystem` | no, **if** the new agent goes in front and forwards what is not its own to the HFS agent (`HYPOTHESIS` until run: nothing in `FSDispatch` forbids it, and the forwarded request is the same block in the same address space) |
| E2′ | alternative: patch `FMFamilyVolumeMount` to try the next agent after `E_VolNotRecognized`, and give `HFSFileSystem`'s `RecognizeVolume` a real test | n/a | yes, two small patches (main-system work, needs the usual gate) |

Why forwarding looks sound on the HFS side: `InitHFSAgent` stores its control block in a global of `HFSFileSystem`'s own data section (TOC `+0x36CC`, code `+0x1B0`), and `VolumeMount` takes the agent from that same global (code `+0xC7FC`, passed to `FindOfflineVolumeForAgent`), not from the request (`VERIFIED` in the disassembly). A mount that a front agent hands on by calling the exported `FSHFSAgentEntry` should therefore land on the HFS agent's own control block, with every later request for that volume going to the HFS agent's object directly, so that the front agent only ever sees *recognize* and *mount* (`STRONGLY SUPPORTED`; proven only by a live run).

Open point for E2: something must load the new agent's fragment and run its installer in the kernel process, after `FSInstallFileManager` and before the first foreign disk arrives. Candidates: (a) let the new partitioning plug-in install the agent the first time Block Storage calls it (no change to any existing file; this is what the guest prototype does, §8.3); (b) an added import in `FileManagerCore` beside `InstallHFS` (a patch); (c) a boot-time library the loader already starts. Which is right for shipping is part of decision 4 (§10).

---

## 4. Copland's file model against each format

What a Mac volume gives programs, and what each format has or lacks. "Presentation" is what the foreign-formats agent would do about it.

| Need | HFS | HFS+ / HFSX | APFS | FAT32 | exFAT | NTFS | ext4 | Presentation |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Resource fork | yes | yes | yes (attribute) | no | no | named stream (`AFP_Resource`) | no (xattr or sidecar) | read `._name` AppleDouble sidecars (what macOS writes on fork-less volumes) and NTFS streams as the fork; otherwise empty fork |
| Type and creator, Finder flags | yes | yes | yes (attribute) | no | no | stream `AFP_AfpInfo` | no | from the sidecar/stream if present; else from a file-name-extension table (as PC Exchange did): `.txt` → `TEXT`/`ttxt`, `.sit` → `SIT!`/`SIT!` … |
| Names ≤ 31 bytes, MacRoman | yes | 255 UTF-16 units, decomposed | 255 UTF-8 bytes | 255 UTF-16 (LFN) | 255 UTF-16 | 255 UTF-16 | 255 bytes | `mfs_mac_name31` in the test-bed: compose, map to MacRoman, and when too long or unmappable shorten and append `#` + hex file ID, the scheme Mac OS X used for the same problem |
| Unicode names shown as such | no | yes | yes | yes | yes | yes | yes (UTF-8 by convention) | Copland's File Manager is specified to carry names as text objects, "including Unicode" (§3.1); whether D11E4's does in practice is `UNKNOWN`. Start with mangled MacRoman names |
| `:` illegal, `/` legal in names | Mac rule | Mac rule | `/` illegal | `\ / : * ? " < > \|` illegal | same | same | `/` illegal | swap `:` and `/` as Mac OS X does; other characters pass |
| Files over 2 GB | fork ≤ 2 GB | 2⁶³ | 2⁶³ | 4 GB − 1 | 2⁶⁴ | 2⁶⁴ | 16 TB | the FS* interface is 64-bit (`FSOffset`); the classic PB calls are 32-bit signed. Report the true size to FS* callers; what `Files` does above 2 GB is `UNKNOWN` |
| Volumes over the old limits | 2 TB by block math | 8 EB | — | 2 TB (16 TB with 4K sectors) | 128 PB | 16 EB | 1 EB | Block Storage offsets are 64-bit (`BSStoreConnRead` takes a 64-bit byte offset, `VERIFIED`); the HFS agent's own 32-bit block count does not bind a new agent |
| Stable file and folder IDs (dirID, file number, aliases) | CNID | CNID | 64-bit ID | none | none | MFT reference (48+16 bits) | inode number (32 bits) | HFS+/NTFS/ext: use the native ID (truncate with a collision table over 32 bits). FAT/exFAT: synthesize from the directory entry's position, as PC Exchange and Mac OS X's msdosfs do; aliases break when a file moves |
| Case | insensitive, preserving | insensitive, or sensitive (HFSX) | either | insensitive | insensitive | insensitive by default | sensitive | two names differing only in case (HFSX, ext, APFS) must both stay reachable: mangle the second in the 31-character view |
| Dates | local time, 1904 epoch | GMT, 1904 | ns, 1970 | local, 2 s | local + UTC offset | 100 ns, 1601 UTC | s or ns, 1970 UTC | convert to the Mac epoch; the test-bed carries Unix seconds |
| Hard links, symlinks, special files | no | hard links (files; folders for Time Machine), symlinks | all | no | no | reparse points, hard links | all | show hard links as ordinary files; show symlinks as aliases later, as plain small files first; hide device nodes |
| Compression, encryption | no | per-file `decmpfs` compression (system files on 10.6+); FileVault 2 is a Core Storage layer | common: FileVault, snapshots, clones | no | no | LZNT1 per file, EFS, BitLocker (whole volume) | fscrypt per directory | compressed files: readable only where the reader implements the scheme; encrypted: named and refused |
| Journal | no | optional, default on macOS | copy-on-write | no | no | `$LogFile` | default | read-only: a dirty journal means stale metadata; mount anyway and warn. Writing needs replay first |

---

## 5. Format by format

Effort figures are my estimates for this project (one lead plus Sonnet workers, emulator time shared), for a **read-only** agent reader that passes the test-bed and runs in the guest, **after** the common agent framework of §6 exists. They are `HYPOTHESIS` by nature.

### 5.1 HFS+ and HFSX

- **Feasibility: high.** The format is the direct descendant of what the system already reads: B-trees, catalog, extents overflow, forks, Finder info. Every element of Copland's file model maps one to one. Apple's TN1150 is a complete public specification.
- **Read-only first.** A journaled volume (the macOS default since 10.3) that was not ejected cleanly needs journal replay before any write. Reading with a dirty journal is safe but may show stale directories; the test-bed reader detects and flags it.
- **Read-write later is realistic** for non-journaled volumes and, with a replay and a "journal off or kept consistent" policy, for journaled ones. Writing must maintain the alternate volume header, the allocation bitmap and the B-trees. `FSCommon`'s B-tree module handles classic HFS trees; whether it copes with HFS+'s larger node and key sizes is `UNKNOWN`, so the plan assumes the agent's own B-tree code.
- **What HFS+ has in excess:** names to 255 UTF-16 units (decomposed), case-sensitive variant, forks beyond 2 GB, hard links, symlinks, extended attributes, `decmpfs` compression (not implemented in the test-bed: such files are flagged and refused; they are macOS system files, not user documents), BSD permissions (ignored).
- **The HFS wrapper** (HFS+ embedded in an HFS volume) is handled by the same reader. With the new agent in front of the HFS agent, wrapped disks show their real contents instead of the "where have all my files gone?" note.
- **Licence and patents:** TN1150 is a public Apple specification; the test-bed code is original. I know of no patent claim on reading HFS+ (`UNKNOWN`, not researched beyond that).
- **Effort:** about 1 week for the read-only agent reader. Read-write: 3 to 4 weeks more, with its own stress suite.

### 5.2 APFS

- **Feasibility: low for this system.** APFS is copy-on-write with a container, several volumes per container, object maps, B-trees keyed by 64-bit IDs, snapshots, clones, and optional (on Apple-silicon Macs' internal disks, mandatory) encryption. Apple's *Apple File System Reference* (last revised 2020-06-22) documents the structures for reading, and software encryption; it is not a full specification and says little about Fusion drives or sealed system volumes.
- **Read-only only, and only unencrypted volumes.** A read-write APFS implementation from the reference alone is not a sane goal for this project; a wrong write can destroy every volume in the container.
- **What it lacks for Copland:** nothing in the file model (forks and Finder info are extended attributes), but names are case-sensitive on iOS-style volumes and normalization-insensitive by hash, and files may be clones, sparse or compressed.
- **Cannot be tested here:** no unprivileged tool on this host can make an APFS volume, and the project has no Mac. The test-bed detects APFS (container superblock `NXSB`, tested on a synthetic header) and names it.
- **Licence:** Apple's reference is public documentation; no code was used.
- **Effort:** 4 to 6 weeks for read-only, unencrypted, single-device containers, and it needs real APFS images made on a Mac to test against. **Recommendation: detect and name now; decide on a reader only after HFS+, FAT and exFAT ship** (decision 1).

### 5.3 FAT12, FAT16, FAT32

- **Feasibility: high.** Small, fully documented (Microsoft's FAT specification, ECMA-107), no journal. Apple itself listed a DOS FAT plug-in for Copland (§3.1).
- **Read-write is realistic** and, of all formats here, the lowest-risk to write: no journal, simple allocation. The usual care applies (both FAT copies, the FSInfo sector, the dirty bit, long-name entry sets).
- **What it lacks:** forks, type and creator, IDs, long names without the LFN entries, files of 4 GB or more, time zones. The presentation layer of §4 covers reading; when writing, the Mac way is AppleDouble sidecars.
- **Patents:** Microsoft's long-file-name patents (the "common name space" family from 1993–95) have expired by term (`STRONGLY SUPPORTED`: 20-year terms from mid-1990s filings; I did not pull each patent's record).
- **Effort:** 3 to 4 days read-only; 2 weeks more for read-write.

### 5.4 exFAT

- **Feasibility: high technically.** Microsoft published the specification on 2019-08-28. Simpler than NTFS, close to FAT in spirit: cluster heap, allocation bitmap, up-case table, directory entry sets with checksums.
- **Read-write is realistic** (bitmap, FAT chains, entry-set checksums, the volume-dirty flag).
- **What it lacks:** forks, type and creator, stable IDs. Sizes are 64-bit.
- **Licence and patents: the one format here with a live question.** Microsoft describes exFAT as patented and runs a licensing programme. In 2019 it published the specification and placed its exFAT patents under the Open Invention Network's licence for the *Linux System*; the Linux kernel driver is GPL-2.0. Copland is not Linux, so the OIN arrangement does not by its terms cover it. The underlying patents date from 2004 to 2009 filings, so they begin to expire about now, but I did not establish each patent's term (`UNKNOWN`). For a non-commercial hobby project that ships source and patch recipes the practical risk is small, but it is the owner's call, not mine (decision 5). The test-bed's exFAT code is original, written from the published specification.
- **Effort:** 4 to 5 days read-only; 2 weeks more for read-write.

### 5.5 NTFS

- **Feasibility: medium, read-only.** There is no vendor specification. The format is known through long-standing community documentation (the Linux-NTFS project's *NTFS Documentation*) and Microsoft's protocol documents for individual structures (`[MS-FSCC]`). Reading needs: the MFT with fix-ups, attribute lists, data runs, index B+trees, the up-case table, and LZNT1 decompression for compressed files (not yet in the test-bed; such files are flagged and refused).
- **Read-write: not recommended.** Correct NTFS writing means the `$LogFile` journal, `$Bitmap`, `$MFT` growth, index maintenance and security descriptors; Windows' fast start-up leaves volumes in a hibernated state that must not be written at all. Even mature third-party drivers took years to become trustworthy. Read-only covers the real need: getting files off a Windows disk.
- **What it has that helps:** named data streams. Windows' Services for Macintosh and macOS's SMB client store a Mac file's resource fork and Finder info as the streams `AFP_Resource` and `AFP_AfpInfo`; the test-bed reader presents them as the fork and the Finder info.
- **BitLocker** volumes cannot be read (they are detected as "not NTFS" at the boot sector: `-FVE-FS-`); name them.
- **Licence and patents:** no Microsoft specification licence exists to accept or violate; the test-bed code is original and was written from documentation, not from any driver's source. Patent position `UNKNOWN`; read-only NTFS has been shipped by Apple and by Linux distributions for two decades without a licence from Microsoft that I know of.
- **Effort:** 1.5 to 2 weeks read-only (plus LZNT1).

### 5.6 ext4 (and ext2, ext3)

- **Feasibility: medium-high, read-only.** Documented in the Linux kernel's *ext4 Data Structures and Algorithms*. Reading needs: superblock and feature flags, group descriptors (32- and 64-byte), inodes, extent trees and the old block maps, linear and hashed directories.
- **Read-write: not recommended** beyond ext2. ext4 writing means the JBD2 journal, checksums on nearly every structure (`metadata_csum`), and a long list of feature flags that a writer must honour exactly.
- **What it lacks:** forks, type and creator (sidecars or `user.*` extended attributes from Mac file servers), case-insensitivity; names are bytes, UTF-8 by convention. Newer feature flags (`encrypt`, `casefold`, `inline_data`) must be refused cleanly when present; the test-bed does.
- **Licence:** every reference *implementation* is GPL (the kernel, e2fsprogs, GRUB). The test-bed reader was written from the documentation only, by a worker instructed not to open any implementation's source; the project's licence (MIT) is unaffected. Facts about a disk layout are not copyrightable; code is.
- **Effort:** 1 to 1.5 weeks read-only.

### 5.7 Btrfs and XFS

- **Btrfs: detect and name; no reader.** Copy-on-write B-trees, subvolumes and snapshots, RAID profiles across several devices, transparent compression (zlib, LZO, zstd) on by default on Fedora. A reader is a project of APFS's order, the only complete implementations are GPL, and a Btrfs USB stick is rare.
- **XFS: detect and name; no reader.** Documented, big-endian on disk (pleasant on PowerPC), but extent B+trees in several forms, v5 checksums and reflink make even a reader a multi-week job for a format almost never seen on removable media.
- Both are detected by the test-bed's probe (tested on real images made with `mkfs.btrfs` and `mkfs.xfs`).

### 5.8 Partition schemes

- **MBR:** trivial; extended partitions are a linked chain that must be bounded against loops (the test-bed is).
- **GPT:** a protective MBR, a header with CRC32, an entry array with CRC32, and a backup at the end of the disk. Reading is simple; the test-bed verifies both CRCs.
- **Type mapping:** the partition plug-in decides `isFilesystem` per entry. Recommended: flag every partition whose first sectors probe as a format the agent reads, and skip EFI system partitions, Microsoft reserved partitions, Linux swap and Apple boot partitions by type.
- **Effort:** 3 to 4 days for one plug-in covering MBR, GPT and unpartitioned media, including guest runs.

### 5.9 Summary table

| Format | Read-only | Read-write | Reference available | Licence / patent flag | Effort RO (after §6 framework) |
| --- | --- | --- | --- | --- | --- |
| MBR + GPT + none | yes | no need | UEFI specification | none | 3–4 days |
| HFS+ / HFSX | **yes, first** | later, realistic | Apple TN1150 | none known | ~1 week |
| FAT12/16/32 | yes | later, lowest risk | Microsoft, ECMA-107 | LFN patents expired | 3–4 days |
| exFAT | yes | later, realistic | Microsoft 2019 | **patents: owner's call** | 4–5 days |
| NTFS | yes | no | community documentation | no specification; original code | 1.5–2 weeks |
| ext2/3/4 | yes | no (ext2 at most) | kernel documentation | implementations GPL; original code | 1–1.5 weeks |
| APFS | later, unencrypted only | no | Apple reference (partial) | none known | 4–6 weeks, needs Mac-made images |
| Btrfs, XFS | no (detect and name) | no | public documentation | implementations GPL | not proposed |

---

## 6. How it would ship

### 6.1 Options

- **A. One native agent per format** (an `HFSPlusFileSystem`, a `FATFileSystem`, …), as Apple intended third parties to do.
  - For: matches the architecture; a faulty reader takes down only its own format.
  - Against: D11E4's dispatcher cannot choose between agents (§3.4), so each new agent would have to chain to the next, or the dispatcher must be patched; the request protocol (the expensive part) would be implemented five times or factored out anyway.
- **B. One "foreign formats" agent with a shared core and a reader per format (recommended).**
  - One fragment, for example `Mac OS Folder:System Libraries:ForeignFileSystem`, holding: the agent shell (registration, request decoding, control blocks, property answers, name and fork presentation), the shared core (block access, cache use, text, AppleDouble), and the readers behind one internal interface (`mfs_format_ops` in the test-bed).
  - It sits in front of the HFS agent, probes the device at mount, takes what it reads and forwards classic HFS to the HFS agent untouched. Classic HFS behaviour, and with it the boot path, stays D11E4's own.
  - For: the protocol is recovered and implemented once; readers stay small, portable and host-testable (that is the test-bed); adding a format later is one more reader.
  - Against: one fragment's fault affects all foreign formats; it must be loaded before the first foreign disk.
- **C. Replace or extend `HFSFileSystem` itself** to understand HFS+.
  - Against: it is 157 KB of Apple code on the boot path, already carrying one project patch; HFS+ differs in every structure size. A rebuild of the D11E4 HFS agent in C99 is a project of the `BlockStorageServer` rebuild's kind, several times larger. Not proposed.
- **D. No mounting: a "disk browser" program** that reads a foreign disk through Block Storage and copies files onto an HFS volume.
  - For: needs none of the agent protocol; the shared core is all it needs; a useful fallback if E2 proves harder than it looks.
  - Against: files are not on the desktop, programs cannot open them in place; whether an ordinary program may open a Store is `UNKNOWN`.
- **E. Translate outside Copland** (the emulator or a host tool presents foreign disks as HFS).
  - Against: it is not Copland reading the disk, and it does nothing on real hardware. Not proposed, but note that the test-bed's `mfsls` already is such a host tool for inspection.

### 6.2 Recommendation

**B, read-only, with the partition plug-in as a separate small file,** and D kept in reserve. The agent shell is written once against the recovered protocol; the test-bed's core and readers move in unchanged.

Shipping form (for decision 4): two new files on the image, both project-written C99 built with the existing `make pef` toolchain, added by the image builder and the Power Patcher as new files the way `BSUSBMassStorage` would be. No Apple binary changes, unless the owner prefers E2′ (two small patches) over the front-agent arrangement.

### 6.3 Proposed order of work

Each phase ends with something that runs, and none is committed without the owner's OK.

| Phase | Work | Evidence at the end |
| --- | --- | --- |
| 0 (this pass) | study; host test-bed; guest probe of E1 and E2 | §8 |
| 1 | **partition plug-in** for MBR, GPT and unpartitioned media, on scratch images | a classic HFS volume on an MBR disk and on a GPT disk mounts on the desktop, on all three builds |
| 2 | **agent protocol recovery:** the parameter blocks of the requests the Finder and `Files` actually send for a read-only volume, traced live on an HFS volume (which requests, which properties), then read in `HFSFileSystem` | a written protocol note with every field classed; a do-nothing agent that mounts an empty read-only volume the Finder shows |
| 3 | **HFS+ read-only** through the agent shell + the test-bed's HFS+ reader | the test-bed's HFS+ fixture disks open in the Finder; files copy off byte-identical, both forks; wrapped disks show their contents |
| 4 | **FAT32 and exFAT read-only**, with the presentation layer (31-character names, sidecars, extension table) | same fixture test for FAT and exFAT disks; a real camera card image |
| 5 | **NTFS and ext4 read-only** (LZNT1 for NTFS) | same |
| 6 | stress and fault suite for the new paths (Rule 21): corrupt disks, dirty journals, disks pulled mid-read, 2 GB+ files, full CST on all current builds | gate for shipping |
| 7 (optional) | **write support**: FAT/exFAT first, then HFS+ | separate study and gate |
| 8 (optional) | APFS read-only; ISO 9660/UDF | separate decisions |

The USB side has its own open items that phase 4 onward will feel (from `USB_MSC_Block_Storage_Publication.md` §4): no hot-plug, a sector window that moves 512 bytes per register write, and the driver not shipped in the images. A 32 GB stick read through that window is slow whatever the file system.

---

## 7. Risks and unknowns

| # | Item | Class | How it gets settled |
| --- | --- | --- | --- |
| U1 | A new agent in front of the HFS agent can forward mounts to it | `HYPOTHESIS` | guest probe (§8.3), then phase 2 |
| U2 | Which requests and properties the Finder and `Files` need from a read-only volume | `UNKNOWN` | phase 2 live trace |
| U3 | Whether D11E4's text objects carry Unicode names end to end | `UNKNOWN` | phase 3 |
| U4 | Behaviour of `Files`, the Finder and programs with forks over 2 GB and volumes over 4 GB | `UNKNOWN` | phase 6 |
| U5 | Whether the Finder reacts to a Store that failed to mount (an "initialize?" dialog would be dangerous on a foreign disk) | `UNKNOWN` | phase 1 runs |
| U6 | Stack depth available to an agent's handler (it runs in the caller's task; the dispatcher's request tasks are created with a 32 KB stack) | `STRONGLY SUPPORTED` for the 32 KB figure (`InstallFSDispatch`), the handler's real headroom `UNKNOWN` | guest probe; the readers keep large buffers off the stack |
| U7 | `FSCommon`'s B-tree and cache services usable for foreign formats | `UNKNOWN` | phase 2; the plan does not depend on it |
| U8 | exFAT patent position | `UNKNOWN` | owner decision 5 |
| U9 | Eject, Put Away and unmount of a foreign volume | `UNKNOWN` | phase 3 |
| U10 | D11E4's own FBB-20 (`DoBackingRead` lengthens mapped files): a read-only agent must refuse the EOF change cleanly | `HYPOTHESIS` | phase 3 |

---

## 8. The test-bed and its results

The test-bed is `copland-os/build/modern_fs_testbed/`; its `README.md` says how to build and run it, and `images/MANIFEST.md` how each image was made, with SHA-256.

### 8.1 What it is

- **A reader core in freestanding C99** (`include/mfs/mfs.h`, `src/`, about 7,000 lines): block-device and allocator callbacks in, a small uniform interface out (list partitions, probe, mount, iterate a directory, look up a name, read a fork). No libc, no 64-bit division, endian-neutral, read-only, every on-disk length checked. It is what would sit behind the agent shell of §6.1 B.
- **Readers:** HFS, HFS+/HFSX (with the HFS wrapper), FAT12/16/32 with long names, exFAT, NTFS (with the `AFP_Resource`/`AFP_AfpInfo` streams), ext2/3/4. **Detection only:** APFS, Btrfs, XFS, ISO 9660, UDF. **Partition maps:** APM, MBR with extended partitions, GPT with CRC checks.
- **The presentation pieces of §4:** `mfs_mac_name31` (31-character MacRoman names with the `#hex` suffix), composition of decomposed names, AppleDouble parsing and sidecar merging.
- **24 test images** (20 standard, 4 with a file over 4 GB), one per format and partition scheme, all holding the same known tree (nested folders, a 31-character and a 70-character name, Latin, Greek, Japanese and emoji names, an empty file, a 3 MB file, a file with a resource fork, type and creator).
- **Tests:** unit tests, and per image a comparison of the reader's full manifest (every file's size and SHA-256, both forks, type, creator) with a manifest computed from the source tree.

### 8.2 Host results (`VERIFIED`, run by me 2026-12-21 15:54 EST)

| Check | Result |
| --- | --- |
| unit tests | 174 checks in 5 programs, 0 failed |
| `make test` | `tests: 29 passed, 0 failed, 0 skipped` |
| `make test-large` (files of 4,294,971,392 bytes on HFS+, exFAT, ext4, NTFS) | `tests: 35 passed, 0 failed, 0 skipped` |
| `make ppc-check` (PowerPC 601, freestanding, no undefined symbol outside the core) | `ppc-check: OK` for all 11 source files |
| rebuild of all images | the 17 populated standard images came out byte-identical; the 3 probe-only images (Btrfs, XFS, journaled HFS+) differ by random IDs |
| same 3 MB file read through HFS, HFS+, FAT32, exFAT, NTFS and ext4 | one SHA-256 (`6a381a9a…`), equal to the source file's |

What the results do and do not show:

- They show that the readers return the known contents of these images, for every format in decision 1's recommended list, including names the classic system cannot hold and files over 4 GB.
- The HFS+ and exFAT images are written by the test-bed's own builders. Independent tools accept them (`fsck.hfsplus`, `7z` extraction compared by hash; `fsck.exfat`, `dump.exfat`), and the HFS+ reader also read volumes made by `mkfs.hfsplus`, but a disk written by macOS or by the Linux kernel has not been read yet (decision 6).
- The readers' authors report random-corruption runs under sanitizers (about 150,000 corruptions in all, no crash, hang or leak). I did not re-run those (`STRONGLY SUPPORTED`).
- Not exercised on real media: HFS+ hard links, symlinks and compressed files; NTFS compressed files; APFS in any form.

### 8.3 Guest-side prototype

**State at 2026-12-21 16:20 EST: built and installed on scratch images, not booted. The owner cancelled the guest boots on 2026-12-21 (about 16:18 EST); this session never started the emulator.** Until then the emulator was in use by the batch-4 gate and its follow-up script, and the rules allow one emulator at a time. Everything short of the boot is done: the plug-in file is in `Hardware Support` of two scratch boot images (`guest/run/boot_e1.img` `79b1399d…`, `guest/run/boot_agent.img` `553b0e34…`, type `'ndrv'`, creator `'maxx'`, with a `'cfrg'` resource modelled on `BSApplePar`'s by the project's existing `add_library_file` helper; data fork compared byte for byte with the PEF), and `guest/run_guest.sh` drives the three boots through the existing harness on a private display under the memory gate. If the boots are wanted later they need a slot of about 20 minutes (decision 7); the three commands are in `guest/README_guest.md`. `run_guest.sh` has been read and syntax-checked but never run.

What exists (`build/modern_fs_testbed/guest/`, test-only, C99, built with the project's own `elf2pef`):

| File | What it is | Size, SHA-256 |
| --- | --- | --- |
| `out/BSModernPar.pef` | **E1**: a partitioning plug-in for MBR and GPT, read-only. Imports 9 calls from `BlockStorage`, `BlockStorageServer`, `DriverSupport`, `Debugger`; exports `BlockStoragePartitioningPIOps` and `TheDriverDescription` | 29,736 B, `2148a4c7…afe1` |
| `out/BSModernPar_agent.pef` | **E1 + E2 probe**: the same plug-in, which also installs a probe agent in front of the HFS agent the first time it claims a disk. The probe agent answers *recognize*, and on *mount* reads the Store with the test-bed's reader core: an HFS+ volume is listed to the debugger log and then declined; anything else is handed to the HFS agent | 73,448 B, `5115d5f5…3b4b` |
| `disks/hfs_in_mbr.img`, `disks/hfs_in_gpt.img` | a classic HFS volume (which the system can already read) inside an MBR and inside a GPT | 16 MiB each |

Planned runs (pm7500, scratch copies of golden `78069901…`, second SCSI disk through `--hdd_img boot:disk`):

| Run | Boot image | Disks | If the hypotheses hold |
| --- | --- | --- | --- |
| control | unmodified copy | HFS in MBR | nothing new on the desktop (no plug-in claims the disk) |
| E1 | + `BSModernPar` | HFS in MBR, HFS in GPT | `MBRTEST` and `GPTTEST` appear on the desktop and open: Copland reading an MBR and a GPT disk |
| E2 probe | + agent variant | HFS in MBR, HFS+ in GPT | `MBRTEST` mounts through the forwarded request; the log shows the HFS+ volume's name and root listing, produced inside Copland by the test-bed's HFS+ reader |

What the build already taught (`VERIFIED` on the build machine):

- The reader core compiles into a PEF fragment with no library behind it, alongside calls into `BlockStorage`, `FSCommon`, `Kernel` and `HFSFileSystem`.
- The same C file was run on the host with file-backed stand-ins for the D11E4 calls: on the two test disks it answers certainty 4, lists the partition with the right start, length and type, and recognizes the classic HFS volume; on the HFS+ fixture it mounts and lists 7 root entries; on an Apple-partitioned disk it answers 0. That checks the logic only, not one D11E4 interaction.
- Three things in the reader core must change before it moves into the system, all caused by how `elf2pef` bridges GCC's code to CFM:
  1. a function whose address is taken (callbacks, the per-format operations table) must be reached through a table of internal TVectors; the prototype patches three sites in copies of two files to do so;
  2. a callback may take at most eight argument words; `read_fork` (seven arguments, one of them 64-bit) exceeds that and is left out of the probe agent, which reads no file data. The interface needs the offset passed by pointer;
  3. stack frames: the shared core is now under 600 bytes per function and NTFS under 800; `hp_lookup` (1,840 bytes) is the largest left.

Still unproven until a boot (`HYPOTHESIS`, listed in `guest/README_guest.md`): that Block Storage accepts this plug-in's conventions; that a partition Store's connection reads from the partition's first byte; that the agent can be installed from a Block Storage task; that the kernel delivers *recognize* and *mount* to it; that forwarding to the HFS agent leaves classic HFS mounts undisturbed.

---

## 9. What this pass did not do

- **No guest boot** (above).
- **No agent protocol recovery** beyond the request header, the request codes and the mount request: that is phase 2 of §6.3.
- **No write support**, in any reader.
- **No APFS reader**, and no APFS image to test even the detection on real data.
- **No disk written by macOS, Windows or the Linux kernel was read.** Every image was made by user-space tools on this workstation (decision 6).
- **No USB run.** The format work is independent of the bus; the prototype uses a second SCSI disk. USB's own open items are in `USB_MSC_Block_Storage_Publication.md` §4.
- **No patent research** beyond what §5.4 cites; no legal opinion is offered anywhere in this study.
- **Nothing committed, staged or promoted;** no golden image, shipped library, patch set or Power Patcher file was changed.
- **Model roles (rule 8):** this session was started on Fable by the session that delegated it. I did the reverse engineering, the interface (`mfs.h`, `SPEC.md`), the review and the documents; all code was written by Sonnet workers to those briefs, and I ran the final builds and tests myself.

---

## 10. Decisions for the owner

Each has my recommendation first. None has been acted on.

| # | Decision | Recommendation | Alternatives |
| --- | --- | --- | --- |
| 1 | **Which formats** Copland should read | partition maps MBR + GPT; HFS+/HFSX; FAT12/16/32; exFAT; NTFS; ext2/3/4. APFS, Btrfs and XFS: recognized and named, not read | drop NTFS and ext4 (saves about 3 weeks); add APFS read-only later (4–6 weeks, needs images made on a Mac) |
| 2 | **Read-only or read-write** | read-only for everything first. Write support as a separate, later step, for FAT/exFAT and then HFS+ only | read-write HFS+ from the start (about a month more, own stress suite before it may ship) |
| 3 | **Where the study and test-bed live in the repository.** **Partly decided by the owner, 2026-12-21: the study and the plan are in `documentation/research/findings/`.** Still open: the test-bed's code | study → `documentation/research/findings/Modern_File_Systems_Study.md`; reader core → `source/copland/filesystems/` with `include/copland/mfs/`; host tools and fixture builders → `tools/host/mfs/`; tests → `tests/unit/mfs/` with the small images generated at test time (Rule 17: no binary fixtures committed, the builders make them); the guest prototype stays in `build/` until phase 1 | keep everything in `build/` (untracked) until integration is approved |
| 4 | **Proceed to integration**, and by which route | yes, phases 1 to 3 of §6.3 (partition plug-in, protocol recovery, HFS+ read-only), on scratch images, each promoted only through the normal gate. Route: new agent in front of the HFS agent, no change to Apple's binaries | route E2′: patch `FSDispatch` and `HFSFileSystem` so agents are tried in turn (cleaner in the long run, but touches two boot-path binaries); or option D (a disk-browser program) as a first deliverable |
| 5 | **exFAT**: ship a reader given Microsoft's patent position (§5.4) | ship it read-only; note the position in the release notes; I did not establish the patents' expiry dates, and that is worth an hour of your own checking or a word with someone qualified | leave exFAT out; or ship it as an optional extra the user installs |
| 6 | **Independent fixtures**: the HFS+ and exFAT test images are written by the test-bed's own builders, because nothing on this workstation can write those formats without root | allow a one-time `sudo` script (I will write it for you to read and run) that formats and fills HFS+ and exFAT images through the Linux kernel's drivers, as a second, independent source of test images; and, if you have access to a Mac, a set of APFS and HFS+ images made there | stay with the builders, cross-checked by `fsck.hfsplus`, `7z`, `fsck.exfat` and `dump.exfat` as now |
| 7 | **Emulator time** for the guest prototype and phase 1 | none for now: she cancelled the guest boots on 2026-12-21. Phase 1 would start with those three boots (about 20 minutes) | none |
| 8 | **Names**: how files with long or non-MacRoman names appear | the Mac OS X scheme (shorten, `#` + hex ID), with Unicode shown properly only once D11E4's text objects are proven to carry it | always show a mangled MacRoman name |
| 9 | **How far HFS+ should go** (§11.4) | N0 now (read-only), then N1 (read-write on other disks) as its own step with its own gate; decide on N2 (HFS+ system volume in an HFS wrapper) only after N1 and the wrapper experiment of §11.6 | stop at N0; or commit to N2 now and plan N1 as its first half |
| 10 | **The wrapper experiment** (§11.6): boot today's system from a wrapped classic volume on all three machines, scratch copies only. **Owner, 2026-12-21: not yet; the whole plan is placed in Gamma Dev GD1** | (was) yes, when the emulator queue allows: three boots, no new guest code, and it settles the 7100 question early | wait until N1 exists |

---

## 11. Addendum: HFS+ as Copland's own file system

**Asked by the owner on the afternoon of 2026-12-21:** would it be feasible to replace the HFS that Copland comes with by HFS+, while also adding the read-only formats of §6? She then cancelled the guest boots and asked for this part of the study. It was done by reading the boot chain's code and the golden image (written 16:27 EST). Nothing was booted and nothing was changed.

### 11.1 Answer

**Yes, in two steps of different size, and classic HFS cannot be removed from the boot path.**

1. **HFS+ read-write on every disk except the start-up volume** needs no change to how Copland starts. It is the read-only agent of §6 plus write support.
2. **HFS+ as the start-up (system) volume is reachable without patching Apple's loader**, by the route Apple itself used for Mac OS 8.1: an HFS+ volume inside a small classic HFS "wrapper". Everything that runs before the kernel reads the wrapper; the running system mounts the HFS+ volume inside it and treats that as the system volume. The reason this works is finding F5 below: the running system chooses its system volume without caring about the format.
3. **A start-up volume that is HFS+ only, with no classic HFS part, is not feasible** without rewriting the file reader compiled into Apple's `Mac OS Loader` (finding F3). I do not recommend attempting that.

### 11.2 What reads the disk before the File Manager exists

| Stage | Machines | What it reads, and how | Format it understands | Class |
| --- | --- | --- | --- | --- |
| ROM start-up code and its File Manager | `pm7100` only | the Apple driver partition, the HFS boot blocks, the `System` file, then `Mac OS Loader` (named in the boot blocks) | classic HFS (a ROM from 1994) | `STRONGLY SUPPORTED` (project's 7100 build document; the ROM itself was not read in this pass) |
| `2ldr`, the Forth script in the `Apple_MacOSPrep` partition | `pm7500`, `pmg3dt`; on `pm7100` after the loader's embedded Open Firmware starts (`HYPOTHESIS` for the 7100) | finds `Mac OS Loader` and loads its data fork | classic HFS only | `VERIFIED` (source text read) |
| `Mac OS Loader` (`TertiaryLoaderMain`), through its built-in reader "EHFS" | all | its own resources, every `'maxb'` and `'krnl'` file in `System Libraries`, the `Hardware Support` folder, an optional `Patches` folder | classic HFS only | `VERIFIED` (code read) |
| NuKernel's File Manager with its agents | all | everything else | whatever an agent mounts | `VERIFIED` (§3) |

### 11.3 Findings

- **F1. `2ldr` is hard-wired to classic HFS (`VERIFIED`).**
  - It accepts a partition only if its map entry has status bits `0x37` set and its type is exactly `Apple_HFS`.
  - It never looks at the volume signature. It reads the master directory block at fixed classic offsets: allocation block size (`+0x14`), first allocation block (`+0x1C`), the folder number at `+0x70`, and the first extents of the extents file (`+0x86`) and the catalog (`+0x96`).
  - It walks the catalog as a classic HFS B-tree with 512-byte nodes, looking in the folder numbered at `+0x70` for the file whose name the boot blocks hold at offset `0x8A` (on our image: `Mac OS Loader`).
  - `+0x70` is `drFndrInfo[5]`. On the golden image `drFndrInfo[0]` and `drFndrInfo[5]` are both 16, the number of `Mac OS Folder` (`VERIFIED`, read from the image and compared with `hls -i`).
  - `2ldr` lives in a partition the project's image builder writes, so the project could replace it with its own Forth. The loader in F3 cannot be treated that way.
- **F2. On an HFS+ volume without a wrapper, `2ldr` would read meaningless numbers (`STRONGLY SUPPORTED`).** HFS+ puts its volume header where HFS puts the master directory block, with different fields at those offsets. Not run.
- **F3. `Mac OS Loader` carries its own classic HFS reader and nothing else (`VERIFIED`).**
  - Named functions: `EHFSMountVolume`, `hfs_mount`, `SysMount`, `EHFSGetNodeInfo`, `EHFSRead`, `EHFSCreateScan`, a B-tree walker, a block cache and a raw resource reader (`RawOpenResFile`, `RawGetResource`). It reads the device through the Open Firmware client interface (`CIseek`, `CIread`).
  - `mountBootVolume` reads the boot partition's map entry and mounts that one partition.
  - `SysMount` reads block 2 of the partition and uses the same classic offsets as `2ldr`, with 512-byte B-tree nodes.
  - Nowhere in the loader's code is there a compare against `BD` (`0x4244`), `H+` (`0x482B`) or `HX` (`0x4858`). The only two-letter compare is against `0x4D41`, three times; I did not establish what that marks (`UNKNOWN`).
  - The loader takes the system folder from `drFndrInfo[5]` and falls back to `drFndrInfo[0]` (its own messages: "System 8 blessed system folder ID", "No blessed system 8 folder ID found; using system 7 blessed folder ID").
- **F4. What the loader must be able to read is small (`VERIFIED` for the list, measured on the golden image).**
  - `Mac OS Loader` itself: 347 KB data fork, 295 KB resource fork.
  - The 85 files of type `'maxb'` or `'krnl'` in `System Libraries`: 2.51 MB of data forks. They include the kernel and the whole File Manager: `FileManager`, `FileManagerCore`, `FSCommon`, `FSDispatch` and `HFSFileSystem` are all `'maxb'`.
  - The `Hardware Support` folder: 58 files, 1.36 MB.
  - Together about 4.6 MB. A wrapper of 8 to 16 MB holds it.
- **F5. The running system picks its system volume without regard to format (`VERIFIED` from code, link by link; the whole chain was not run with a foreign format).**
  - The loader writes a 16-byte `AAPL,boot-device` property (unit numbers and the boot partition's number) on the boot device's parent node (`markBootDevice`).
  - `SCSIServer` copies it into the Name Registry during its bus probe (its strings: "RegCreateProperty boot-device failed", "Unable to get Boot Volume Property!"; `STRONGLY SUPPORTED`, strings only).
  - `BSApplePar` reads that property in `BSAPPIInit` and so knows which partition is the boot partition. Block Storage then reports the partition's Store with `isBootDevice` set (the project's own rebuilt `BlockStorageServer` passes that byte on at `+0x46` of the Store information).
  - The File Manager's expert task asks every new Store to be mounted by an agent. In `VolumeShouldBeMounted` it then checks two things: the Store's `isBootDevice` byte, and whether the mounted volume contains `:Mac OS Folder:System Libraries`. If both hold it calls `FSSetBootVolumeMapping` and wakes the rest of start-up. Its own failure message is "Mac OS Folder:System Libraries cannot be found on boot volume".
  - Nothing in that chain looks at the volume's format. Whichever agent mounts the boot partition's Store supplies the system volume.
- **F6. The kernel keeps its paging files on the system volume (`VERIFIED` from the image listing).** `VM Files` on the golden image holds 148 files of type `'swap'`, creator `'krnl'`. An HFS+ system volume must serve whatever requests the kernel's paging uses. `FSInstallFileManager` registers the File Manager as the kernel's backing-object provider right after the system volume is mounted, and the HFS plug-in serves `MappedFileOpenScratch` and names the files in `VM Files` (`VERIFIED`, code and names read). How an agent hands block locations to `FSCommon`'s cache is `UNKNOWN` until the protocol is recovered (§7, U1); `FSCommon`'s `DoBackingRead` (the function traced for FBB-20) is on that path.
- **F7. The start-up volume is already at classic HFS's limit (`VERIFIED`).** The golden volume has 65,517 allocation blocks of 4,096 bytes: 256 MB. Classic HFS allows at most 65,535 blocks, so a 2 GB system volume would allocate in 32 KB steps. This is the practical gain HFS+ brings to the system volume.

### 11.4 Routes

| Route | What it is | Boot chain changes | Verdict |
| --- | --- | --- | --- |
| **N0** | read-only HFS+ on other disks (§6, phases 1 to 3) | none | recommended first step, unchanged |
| **N1** | read-write HFS+ on other disks; the system stays on a small classic HFS volume. Programs and documents can live on HFS+ | none | feasible; the natural second step |
| **N2** | system volume is HFS+ inside a classic HFS wrapper | none in Apple's code; see the list below | feasible in principle (`STRONGLY SUPPORTED` by F1 to F5); several `HYPOTHESIS` points |
| **N3** | system volume is HFS+ with no classic HFS part | replace `2ldr` (possible) and the loader's EHFS (a rewrite inside Apple's loader), and on the 7100 the ROM cannot do it at all | not recommended |
| **N4** | remove classic HFS from the system | none possible | not feasible: floppies, CDs, old images, the 7100 ROM, both loaders and the project's own image tools all need it |

**What N2 needs beyond N1:**

1. **A host tool that builds a wrapped volume**: a small HFS wrapper holding `Mac OS Loader`, the 85 boot libraries, `Hardware Support`, the boot blocks and (for the 7100) the `System` file, with `drFndrInfo[0]` and `[5]` naming the wrapper's `Mac OS Folder`; and the HFS+ volume inside it holding the complete system. The test-bed's `mkhfsplus_fixture` already writes wrapped volumes that `fsck.hfsplus` accepts; it would need to take a file tree as input.
2. **A way to keep the wrapper's copies in step** with the same files on the HFS+ volume when a library is updated. The project's image builder and the Power Patcher inject files with hfsutils, which writes classic HFS only; they would need an HFS+ writer on the host.
3. **The HFS+ agent inside the boot image and installed before the first Store is offered** to the File Manager. That means a `'maxb'` file in the wrapper's `System Libraries`, and something that runs its installer between `InstallHFS` and the expert task's first mount. This is the same open point as in §3.7, with a harder deadline. `HYPOTHESIS`; the cancelled guest boots would have tested the easier version of it.
4. **The agent choosing the embedded volume**: when the boot partition's wrapper names an embedded HFS+ volume (`drEmbedSigWord` = `H+` at `+0x7C`), the agent mounts the HFS+ volume instead of passing the wrapper to the HFS agent. On every other classic HFS volume it forwards as before.
5. **Everything the system does to its own volume, on HFS+, read-write**: paging files (F6), the Desktop database, preferences, the log store, mapped library files. This is the full protocol of §3.5, not the read-only subset.
6. **The full gate on all three machines**, and a separate check of the 7100's ROM path from a wrapped volume.

### 11.5 Effort (estimates only; none of this is measured)

| Step | Size |
| --- | --- |
| N0, as in §6.3 (phases 1 to 3) | the sizes given in §5: partition plug-in 3 to 4 days, HFS+ read-only about a week, plus the read side of the protocol recovery |
| N1 on top of N0 | about 4 to 6 weeks: the write half of the protocol, HFS+ catalog/extents/bitmap writing, journal policy, a write stress suite |
| N2 on top of N1 | about 3 to 5 weeks: host builder and sync tool, early agent installation, paging on HFS+, three-machine soak |

### 11.6 What stays unknown

| # | Unknown | How to settle it |
| --- | --- | --- |
| N-U1 | Whether an agent can be installed early enough to mount the boot Store (item 3) | the plan's front-agent route removes the question: `FileManagerCore`'s `InstallHFS` installs whatever fragment is named `HFSFileSystem`, at the right moment (`VERIFIED`, code read; the interposition itself not run). See the plan, §2.2 |
| N-U2 | Which agent requests the kernel's paging and mapped files use (F6) | protocol recovery from `HFSFileSystem` and `FSCommon` |
| N-U3 | Whether anything after start-up re-reads the `'maxb'` files or `Hardware Support` from the system volume by fixed file numbers | search the loader's hand-over data and `DriverLoader` for file numbers; then a scratch boot |
| N-U4 | The 7100 path from a wrapped volume (ROM, boot blocks, embedded Open Firmware) | a scratch boot of a wrapped classic system on `pm7100`; needs no HFS+ code at all |
| N-U5 | What `0x4D41` marks in the loader's reader (F3) | read `Decode_B_node` |
| N-U6 | Whether old disk utilities run from the Blue Box damage an HFS+ volume they do not understand | test Norton Disk Doctor 3.x and Disk First Aid 7.2 on a scratch HFS+ disk |

**The staged plan for N2 is the [HFS+ system volume plan](HFSPlus_System_Volume_Plan_2026-12-21.md)** (asked for by the owner on 2026-12-21; its stage 0 is the experiment below, and its decisions P1 to P9 add to §10).

A cheap first experiment for N2 needs no new guest code: build a wrapped volume whose **wrapper** holds today's complete system and whose embedded part is empty, and boot it on all three machines. Apple's HFS agent will mount the wrapper as plain HFS. A pass proves that `2ldr`, the loader, the 7100 ROM path and the HFS agent all tolerate a wrapped volume (N-U4 and half of N2's risk) before any HFS+ write code exists.

---

## Appendix A. Evidence

All paths are under `copland-os/build/modern_fs_study/` (git-ignored; Apple-derived listings stay there).

### A.1 Source of the binaries

- `scratch/pm7500_golden_copy.img`: a copy of the current `pm7500` golden, SHA-256 `78069901cd2a34488bb3e0a9912ac45e11ea1378c2a4a5bbb9478a5f24a27587` (equal to the golden's). Only the copy was opened with hfsutils.
- `golden_pm7500_listing.txt`: `hls -alR` of the copy.
- `pef/*.pef`: data forks copied out of it with `hcopy -r`. `pef_dumps.txt`: imports and exports of each.

| Fragment (path under `Mac OS Folder`) | Bytes | SHA-256 | Note |
| --- | --- | --- | --- |
| `System Libraries:FileManagerCore` | 10,416 | `bcabb4b244297e9104c64de586e2ca221d8c53b35a459152376260ad4af46bef` | as on the golden |
| `System Libraries:FSDispatch` | 42,064 | `20469622212280d72748796b55c8fc87190c35cdc8653120cb90963e1ff6e886` | as on the golden |
| `System Libraries:FSCommon` | 188,880 | `eb91ab37fd496f5731cf795f3b55e2bacc26bd34e6bc360e5af55ab5dfd8925c` | golden (project-patched); D11E4 original `d77e5afe4c7de599fc8b1d10eb76610f8b3533ab70e87bec23b9bca7bb8deeb0` |
| `System Libraries:HFSFileSystem` | 157,072 | `af786f5470512f48afb19b81567dd6ec3a8c4e41571e7612dd9e2ba6888ff6dc` | golden (project-patched); D11E4 original `dae63d58c1e0ad8e8ca7031cd9e0adc68309df30d8f1530026a51bbd54616a07`, 156,800 B |
| `System Libraries:FileManager` | 105,664 | `0e64ebe5d0c7c795ea88d10d09e431397fe1a1adaaa5264412ce10de89062950` | as on the golden |
| `System Libraries:Files` | 202,776 | `d9800073f66313e65cd86027a1432d3d05001b752593593df496fd45f1f18f46` | as on the golden |
| `System Libraries:Disks` | 832 | `a4f80019724fbf91bfae2b8a16f34079063937ff957e1ce622c5871a82a68dac` | exports three stubs |
| `Hardware Support:BSApplePar` | 4,960 | `58e05b27a9b799f2be58e10e59d60de695920447ccd95bfa12fdcab4079c89d3` | as on the golden |
| `Hardware Support:BSAppleCDPar` | 3,008 | `8be48b0df16fd0905f98e0890e70f870ec14ad99fe660e41dc57dac1da1766ed` | as on the golden |
| `Hardware Support:BlockStorageServer` | 37,280 | `6432923d6dec8ae44ee3430b4d6ff2bd2b0a1af33ce2ca2fdd5ceaf31ae88bc6` | the project's C99 rebuild |

### A.2 Functions read (code-section offsets; Ghidra address = `0x10000000` + offset)

| Fragment | Function | Offset | What was read there |
| --- | --- | --- | --- |
| `FileManagerCore` | `FSInstallFileManager` | `+0x000` | start-up order |
| | `InstallHFS` | `+0x1334` | agent registration sequence |
| | `InstallFSDispatch`, `InstallFSExpert` | `+0x11A8`, `+0x1298` | tasks `'FMgr'`, `'FMEX'`; 32 KB stack |
| | `FSExpert`, `WaitForNewStore`, `VolumeShouldBeMounted` | `+0xD14`, `+0xB68`, `+0x818` | `'file'` interest, mount request, failure path, marker-file names |
| | `FMSendMessage` | `+0x28C` | request header |
| `FSDispatch` | `FMFamilyVolumeMount` | `+0xD10` | first-yes agent choice, no fall-through, `0xF5001002` |
| | `InitializeRequest`, `SendRequestToAgent` | `+0x5A88`, `+0x5B80` | recognize request has no device; `SendMessageSync` to the control block's object |
| `FSCommon` | `CreateFSAgentCB`, `EnqueueFSAgentCB`, `GetFSAgentList` | `+0x1A78C`, `+0x1B490`, `+0x1A19C` | block size 0x84, type 5; append through `QueueAppend` (`+0x20C98`) |
| | `QueuePrepend`, `QueueRemove` | `+0x20C28`, `+0x20F58` | exported |
| | queue layout, read in the disassembly of `GetFSAgentList`, `EnqueueFSAgentCB`, `QueueAppend` (`+0x20C98`), `QueuePrepend`, `QueueRemove` | as above | `GetFSAgentList` returns the list head held in a TOC slot; the list is circular and doubly linked with links in each element at `+0` (next), `+4` (previous), `+8` (owning head); `QueuePrepend(head, element)`, `QueueRemove(element)`; `EnqueueFSAgentCB` checks type 5 at `+0x0C`, appends, and counts. This matches the prototype's `QueueRemove` + `QueuePrepend` step (`VERIFIED` for the layout; the step itself was not run) |
| `HFSFileSystem` | `FSHFSAgentEntry`, `ProcessFSRequest` | `+0x1C`, `+0x290` | header checks, dispatch |
| | `InitHFSAgent` | `+0x74` | control-block fields; agent global at TOC `+0x36CC` (`+0x1B0`) |
| | `RecognizeVolume` | `+0x494` | returns 0 always |
| | `ServiceUserRequest` | `+0x4E4` | the 40 request codes |
| | `VolumeMount`, `ReadMDBRaw`, `GetFMDeviceInfo` | `+0xC5F0`, `+0xD4A4`, `+0xFEEC` | `cmpwi …,0x4244` at `+0xC7B0`; agent global at `+0xC7FC`; 32-bit block count |
| `BSApplePar` | `BSAPPIExamine`, `BSAPPIInit`, `BSAPPIGetEntry` | `+0xCC`, `+0x25C`, `+0x75C` | `PM` test, certainty 4, `Apple_HFS` 9-character compare |

Listings: `ghidra_out/` (`fmc_decomp.txt`, `fsd_decomp.txt`, `fsd_decomp2.txt`, `fsc_decomp.txt`, `fsc_q2.txt`, `hfs_agent_decomp.txt`, `hfs_init_dis.txt`, `bsap_decomp.txt`, `tb_*.txt`). The Ghidra projects for `FileManagerCore`, `FSDispatch` and `BSApplePar` were created in this pass under `build/ghidra/projects/`; `build/ghidra/bin/` was not touched.

### A.3 Request codes handled by the HFS agent (`ServiceUserRequest`)

| Code | Request | Code | Request |
| --- | --- | --- | --- |
| `0x01035101` | RecognizeVolume | `0x01035102` | SupportsRequest |
| `0x03041316` | VolumeMount | `0x03061318` | VolumeUnmount |
| `0x04051303` | VolumeGetInformation | `0x03054115` | VolumeIteratorCreate |
| `0x0306420E` | ObjectLocate | `0x04054201` | ObjectPersistentReferenceResolve |
| `0x0306310B` | ObjectGetProperties | `0x03063113` | ObjectSetProperties |
| `0x03062106` | ObjectCreateProperties | `0x03062108` | ObjectDeleteProperties |
| `0x0306410C` | ObjectIteratorCreate | `0x05074101` | ObjectIterate |
| `0x05074102` | ObjectIterateWithHFSPBCatSearch | `0x05074103`–`0x05074108` | iterator scope, clone, dispose, information, restart |
| `0x03063214` | StreamOpen | `0x06023202` | StreamClose |
| `0x06023201` | StreamAllocate | `0x06023204` | StreamGetEOF |
| `0x06023207` | StreamLockRange | other `0x060232xx` | stream read, write, set EOF, unlock (in the listing) |
| `0x03063304` | MappedFileOpen | `0x03003303` | MappedFileOpenScratch |
| `0x03013301`–`0x03013305` | mapped-file close, get EOF, information, set EOF | `0x0306520A` | ObjectFlush |
| `0x03061501` | FileCreate | `0x03061402` | FolderCreate |
| `0x03061605` | ObjectCopy | `0x0306160D` | ObjectMove |
| `0x03061607` | ObjectDelete | `0x03064209` | ObjectExchange |
| `0x03062111` | ObjectRefRegister | `0x0306110F`, `0x04051102` | ObjectRefDispose, ObjectRefDisposeAll |

### A.5 Boot chain (§11)

All from the study's copy of the golden image (`78069901…7587`), extracted with hfsutils into `build/modern_fs_study/boot/`.

| Item | Size | SHA-256 | Note |
| --- | --- | --- | --- |
| `Mac OS Folder:Mac OS Loader`, data fork | 346,992 | `fa772f4d4c6d9e729b162c2a1b0620775aaf8396ae11131f3f5900df8174e665` | type `'boot'`, creator `'maxx'`; same hash as in the motherboard-expert study |
| its code fragment (data fork from `+0xE80`) | 343,280 | `ed4d1611108c7c0d12f01dc3f3d63f9477e2261127a44afc36f2add79061f392` | 345 traceback names; own Ghidra project on a copy |
| its resource `'2ldr'` 1 "SecondaryLoader" | 4,637 | `6013d16d917f9e5e09bf3329ff1443e532cbb69d0e70101f43eec369550dc3be` | `0x74` bytes of code, then 226 lines of Forth |
| its resource `'boot'` 1 (boot blocks) | 1,024 | `40cde35d5e5a9d77de3a90204ecb0a54119c0554cd6faf98f0b783c464410476` | Pascal string `Mac OS Loader` at `+0x8A` |
| its resource `'opfw'` 0 | 119,292 | `8b025251e2b1…` (first 12 digits) | the embedded Open Firmware the 7100 build document describes; not read |

| Loader function | Offset | What was read there |
| --- | --- | --- |
| `TertiaryLoaderMain` | `+0x0` | order: `EHFSInitialize`, `mountBootVolume`, `loadFileBasedPatches`, `markBootDevice`, `copyFolderManagerData`, `getKernelBootImageMembers`, `getBootFamiliesAndPlugins`, `loadFragments` |
| `getKernelBootImageMembers` | `+0x2450` | scans the blessed folder's `System Libraries`; takes files of type `0x6D617862` (`'maxb'`) or `0x6B726E6C` (`'krnl'`); reads `'cfrg'` 0 from each |
| `mountBootVolume` | `+0x6EB4` | `CIseek` to the partition map entry, `CIread` 512 bytes, then `EHFSMountVolume` |
| `markBootDevice` | `+0x7034` | builds 16 bytes (three words from a client-interface call, then the partition number) and sets them with `CIsetprop` on the parent of the boot device's package |
| `copyFolderManagerData` | `+0x72AC` | installs resources `'nfd#'` 0 and `'nrt#'` 0 as properties (folder names and types, no volume identity) |
| `loadFileBasedPatches` | `+0x75D0` | scans a folder named by `'cstr'` 128 (the string `Patches` is in the file) and interprets each file as Forth |
| `EHFSGetVolumeInfo` | `+0x13DB8` | copies master-directory-block words `+0x5C` and `+0x70` (`drFndrInfo[0]`, `[5]`) |
| `SysMount` | `+0x16040` | reads partition block 2; uses `+0x14`, `+0x1C`, `+0x4A`, `+0x4E`, `+0x82` to `+0x8E`, `+0x92` to `+0x9E`; 512-byte nodes; compares only with `0x4D41` |
| whole code section (138,768 bytes) | | `objdump`: no `cmpwi`/`cmplwi` with `0x4244`, `0x482B` or `0x4858`; three `cmpwi …,0x4D41` at `+0x12E44`, `+0x1635C`, `+0x165F8` |

Other links of F5: `FileManagerCore` `FSExpert` (`+0xD14`) and `VolumeShouldBeMounted` (`+0x818`), read in `ghidra_out/fmc_decomp.txt`; `BSApplePar` `BSAPPIInit` (`+0x25C`), read in `ghidra_out/bsap_decomp.txt`; `isBootDevice` in `include/copland/block_storage_server_d11e4.h` and `source/copland/drivers/block_storage_server_d11e4.c` (line 1523). The `SCSIServer` link rests on strings found in the image next to `BusProbe.c`. Golden volume: partition 3 `Apple_HFS`, status `0x40000037`, signature `BD`, 65,517 blocks of 4,096 bytes, `drFndrInfo[0]` = `drFndrInfo[5]` = 16, no embedded volume. Listings: `boot/q1.out` to `boot/q3.txt`, `boot/2ldr_forth.txt`, `boot/loader_tb_names.txt` (Apple-derived, kept in git-ignored `build/` only).

### A.4 Host facts

- No way to mount an image through the kernel on this workstation without a password (`udisksctl loop-setup` is refused by polkit; not worked around, SYS-02). Consequence: HFS+ and exFAT fixtures are written by the test-bed's own C99 builders and checked with independent tools; APFS fixtures cannot be made at all.
- Tools used as black boxes: `mkfs.vfat` + mtools, `mkfs.ntfs` + `ntfs-3g`/`ntfscp`, `mkfs.ext4`/`mke2fs -d` + `debugfs`, `mkfs.hfsplus`/`fsck.hfsplus`, `mkfs.exfat`/`fsck.exfat`/`dump.exfat`, `mkfs.btrfs`, `mkfs.xfs`, `sfdisk`, hfsutils, `7z`.
- No existing HFS+ image was found in the workspace (scan for `H+`/`HX` at offset 1024 of every image file).

## Appendix B. Sources of format facts

- HFS: *Inside Macintosh: Files* (Apple, 1992), chapter 2.
- HFS+/HFSX, the HFS wrapper, Unicode decomposition and case folding: Apple Technical Note TN1150, *HFS Plus Volume Format* (2004).
- Apple Partition Map: *Inside Macintosh: Devices*; TN1150.
- MBR and GPT: UEFI Specification, chapter 5.
- FAT: Microsoft, *FAT32 File System Specification* (fatgen103, 2000); ECMA-107.
- exFAT: Microsoft, *exFAT file system specification* (published 2019-08-28).
- NTFS: Linux-NTFS project, *NTFS Documentation* (Russon, Fledel); Microsoft `[MS-FSCC]`.
- ext2/3/4: Linux kernel documentation, *ext4 Data Structures and Algorithms*; D. Poirier, *The Second Extended File System: Internal Layout*.
- AppleDouble: RFC 1740.
- APFS: Apple, *Apple File System Reference* (2020-06-22).
- Btrfs: btrfs.readthedocs.io, "On-disk Format". XFS: *XFS Algorithms & Data Structures*, 3rd edition.
- exFAT licensing position: Microsoft's exFAT licensing page and its open-source blog post of 2019-08-28; Software Freedom Conservancy, "Microsoft & exFAT: One Step on a Long Journey" (2019-08-30).
- Copland's design: *About the Copland File System* (D9, 1995-10-17), *File Navigation and Access* (D11E4, 1996-04-30), and the Universal Interfaces 3.0d4 headers `FileManagerTypes.h`, `FileManagerSPI.h`, `BlockStorage.h`, `BlockStoragePlugin.h`, `Kernel.h`, all in `assets/reference/`.

# USB Mass-Storage Publication to Block Storage (B3)

**Date:** 2026-12-08  
**Decision:** owner, 2026-12-08: USB storage publication is done in B3, before moving to B4 (ADR-0010, owner decision 2).  
**Status:** **works on `pmg3dt` and `pm7500` (`VERIFIED`)**; opening, copying and Put Away pass on both (§5, 2026-12-19). The USB-MSC medium on the emulator's OHCI card is published as a Block Storage device, its Apple partition map is read (by `BSApplePar`, `STRONGLY SUPPORTED`: the image has two partitioning plug-ins, `BSApplePar` and `BSAppleCDPar`, the latter by name for CDs), and the HFS partition is mounted and shown on the Finder desktop; the mount writes reach the medium.  
**Files:**
- `source/copland/drivers/bs_usb_mass_storage.c`, `config/pef/bs_usb_mass_storage.json`, Makefile target `build/pef/BSUSBMassStorage.pef`;
- `source/copland/drivers/b2s_drivers.c` (`b2s_publish_msc_node`) and `config/pef/b2s_drivers.json`;
- `tests/integration/run_b2s_ndrv_autoload.py` (new opt-in settings);
- `tools/image-analysis/b2s_golden_patcher.py` (`add_library_file(..., file_type=)`).

## 1. How D11E4 publishes a disk (`VERIFIED` from the binaries, 2026-12-08)

- **SCSIServer** publishes each SCSI target as a child entry of its bus:
  - `RegCreateEntry` ("Target…");
  - properties `name` = "Target" (disks and CD-ROMs), DeviceID, Device-Type, Device-Name, Device-Rev-Level, and optionally `AAPL,boot-device`;
  - then `DevNNotifyEvents(kDevNAdded, entry, adminObject, &ref, 0)`.
- **DeviceNotification** `DevNNotifyEvents` (code `+0xE20`, fragment `94c86f7d…`):
  - calls `DFMResolveServiceCategories(event, device, …)`;
  - for each category found, notifies that category's subscribers through the same path as `DevNNotifyThatThisChanged`.
  - The admin object is only used for soft (permission) requests, so an added event can pass 0 (`STRONGLY SUPPORTED` from the code; live below).
- **DFM** matches the node's `name` against each plug-in's `TheDriverDescription` and records the matches in `driver-ptr`. The Block Storage expert ([BlockStorageServer rebuild](BlockStorageServer_D11E4_Rebuild.md) §2) subscribes to `'blok'`, prepares the plug-ins listed in `driver-ptr`, creates a physical Store and attaches the mapping plug-in with the highest `DeviceExamine` confidence. A partitionable Store is published as `RawDisk`, which brings in the partitioning plug-in (`BSApplePar`), and its HFS partitions go to the file system.
- **Mapping plug-ins** (`BSSCSIDisk`, `BSFloppyGRC`, `BSCD512Store`, `BSSubStore`) export `BlockStorageMappingPIOps` and a `'pdes'` `TheDriverDescription`. They are files of type `'ndrv'`, creator `'maxx'`, in `Hardware Support`.
  - The match names in their descriptions are "Target", "swim3grc-" and "RawDisk" (the last for both `BSCD512Store` and `BSSubStore`).
  - Each description names one service, `'blok'`.
  - The plug-in interface is the D11E4-era `BlockStoragePlugin.h` (Universal Interfaces 3.0d4, `assets/reference/d11e4_headers/`).
  - `IO` walks the block list with `BSBlockListDescriptorGetExtent`. `BSFloppyGRC` copies through the memory list with `MemListDescriptorDataCopyTo/FromMemory`.

## 2. What the project adds

- **`BSUSBMassStorage`** (C99, 4,048 B, sha `0fb02e04…`) is a mapping plug-in:
  - `TheDriverDescription`: `'pdes'`, match name "BSUSBMassStorage", service `'blok'`, laid out as `BSSCSIDisk`'s.
  - `DeviceExamine` answers `kBSMPIDeviceModelRecognized` when the component's node carries `B2S,msc-base` and `B2S,msc-blocks`.
  - `IO` reads and writes one 512-byte sector at a time through the card's sector window (BAR0 + 0x100 LBA, + 0x200 data) under a lock, and completes synchronously.
  - `GetInfo`: online, writeable, partitionable, 512-byte blocks.
- **`B2S_Drivers`**: once the OHCI probe finds a medium, it creates the child entry "BSUSBMassStorage" under the OHCI device entry, with `B2S,msc-base` (the logical BAR0 address) and `B2S,msc-blocks`. It then calls `DevNNotifyEvents(kDevNAdded, …)`. Entry creation already sets `name`; a second create returns `nrPropertyAlreadyExists` (−2553, run 1 below), which is tolerated.

## 3. Verification (`pmg3dt`, 128 MB)

**Common setup for both runs:**
- Boot image: scratch copy of `st_gossamer_b3c.img`, with the plug-in added next to `BSSCSIDisk` (type `'ndrv'`).
- `B2S_Drivers` attached through Open Firmware as in G2 (`run_b2s_ndrv_autoload.py` with `B2S_NDRV_IMAGE`, `B2S_NDRV_NATIVE_ROOT=1`, `B2S_NDRV_USB_IMG`).
- USB medium: 4 MB (8,192 sectors), with an Apple partition map and an HFS volume "USB Disk" holding one file "USB Proof". Source image sha `8f5c0ed2…`.

| Run | Driver | Nub trace | Desktop | Medium after the run | Result |
| --- | --- | --- | --- | --- | --- |
| 1 (ended 12:12:57) | first build | `USB-MSC sectors=00002000`, `USB-MSC node err=FFFFF607` (−2553) | Copland HD only | unchanged | node not published (fixed) |
| 2 (ended 12:16:58) | `name` create tolerated | `USB-MSC node published`, `USB-MSC DevN resp=00000000`; 0 faults | **"USB Disk" volume icon** | 130 bytes changed in sectors 66, 67, 132, 133, 199, 8190 (MDB: `drWrCnt` 1 → 5, unmounted bit cleared; alternate MDB) | **PASS** |

- Screenshots: `screenshots/2026-12-08/20261208_1216_usb_msc_publication_pmg3dt/usb_run1_desktop.png`, `usb_run2_desktop.png`. Logs: `build/usb_msc_runs/`.
- After run 2 the medium still mounts on the host (hfsutils), and "USB Proof" reads back intact.
- The logical BAR0 mapping is usable from Block Storage's task (`VERIFIED`, the mount reads through it).

## 4. Scope and limits

- **No real USB transfers (`VERIFIED` in the source, 2026-12-22).** `B2S_Drivers` checks the card's OHCI revision and port status, but moves every sector through the mailbox at BAR0 + 0x100/0x200, which exists only in the project's emulated card. That card stores the OHCI list registers and never works through a transfer list. So the results in this file prove the path from a published device to a mounted volume, not a USB driver: the code would not work with a real USB card. A redesign as a USB family is planned ([roadmap](../../mvp/roadmap.md#beta-b4-hardware-systems)).
- **Not shipped in the images.** The owner's decision 1 (2026-12-08) says neither G2 library has to ship in B3. `B2S_Drivers` is loaded by the test harness, and the plug-in is added to a scratch test copy only.
- **`pm7500`:** tested 2026-12-19 (§5).
- **Opening, copying and putting away:** exercised 2026-12-19 (§5).
  - Eject: `GotoState` accepts every state, and the medium is not removable. The Finder therefore offers Put Away ("remove the disk from the desktop"), not eject.
  - Hot-plug: the node is published once at driver initialisation.
  - Larger media: the sector window moves 512 bytes per LBA register write, so large transfers are slow.
- Hot-plug, removable media and shipping remain B4 USB items.

## 5. Opening, copying and putting away; `pm7500` (B4, 2026-12-19)

**Setup (both machines, 128 MB):**
- Boot image: a scratch copy of the current golden (`copland_b3_piedmont_256mb_gossamer.img`, `copland_b3_piedmont_256mb_pm7500.img`). The plug-in is added to `Hardware Support` with a `'cfrg'` resource modelled on `BSSCSIDisk`'s, as `add_library_file` writes it.
- USB medium: a fresh 4 MB medium per run (Apple partition map, HFS "USB Disk", file "USB Proof").
- `B2S_Drivers` uploaded and attached at the Open Firmware prompt from the stress session's pre-boot hook. On `pm7500` (Open Firmware 1.0.5) the card's node is `/bandit/pci1045,c861`; on `pmg3dt` it is `/pci/pci1045,c861`.
- Scratch runner: `build/b4_defects_20261219/usb/usb_test.py` (git-ignored). The Finder is driven by type-select, menu keys and pointer drags.

| Run | Machine | Steps | Result |
| --- | --- | --- | --- |
| `20261219_145959_usb_eject_pmg3dt` | G3 | Open "USB Disk"; Duplicate "USB Proof"; open Copland HD; Put Away "USB Disk" + OK | **PASS**: the window lists the files; "USB Proof copy" reads back identical on the host; after Put Away the icon is gone and the volume is marked unmounted cleanly (`drAtrb` bit 8 set) |
| `20261219_151408_usb_dragfolder_pmg3dt` | G3 | Drag the folder "Mac OS 8 Applications" (3 programs, about 380 KB) from Copland HD onto "USB Disk"; Put Away | **PASS**: data fork, resource fork, type and creator of all 3 programs are byte-identical to the source; clean unmount |
| `20261219_152526_usb_drag7500_pm7500` | 7500 | The same folder copy; Put Away | **PASS**: the same byte-for-byte result; clean unmount; nub trace "USB-MSC node published", "DevN resp=00000000", no exception |

Evidence class: `VERIFIED` (screenshots, host readback with hfsutils, SHA-256 per fork).

**Side results:**
- **A plug-in without `'cfrg'` faults the boot (`VERIFIED`, test-setup error):** with only the data fork installed, Block Storage's plug-in task took an exception in `setupDriverForCFM` (called from `findAndRegisterDrivers`, `DFMResolveServiceCategories`) and the volume did not mount (run `20261219_145301_usb_cap_pmg3dt`). Hypothesis: the code reads the missing `'cfrg'` without a check. Any future packaging of the plug-in needs the resource; the B3 helper already writes it.
- **Copying the System Log File** (held open by the system) stops with "couldn't be read, because you do not have enough access privileges", and an empty file is left on the USB volume (run `20261219_151018_usb_drag3_pmg3dt`). The file is in use, not a USB fault. Whether 7.5.5 leaves the empty copy too is `UNKNOWN`.

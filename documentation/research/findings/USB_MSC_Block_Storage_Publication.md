# USB Mass-Storage Publication to Block Storage (B3)

**Date:** 2026-12-08  
**Decision:** owner, 2026-12-08: USB storage publication is done in B3, before moving to B4 (ADR-0010, owner decision 2).  
**Status:** **works on `pmg3dt` (`VERIFIED`)**. The USB-MSC medium on the emulator's OHCI card is published as a Block Storage device, its Apple partition map is read (by `BSApplePar`, `STRONGLY SUPPORTED`: the image has two partitioning plug-ins, `BSApplePar` and `BSAppleCDPar`, the latter by name for CDs), and the HFS partition is mounted and shown on the Finder desktop; the mount writes reach the medium.  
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

- **Not shipped in the images.** The owner's decision 1 (2026-12-08) says neither G2 library has to ship in B3. `B2S_Drivers` is loaded by the test harness, and the plug-in is added to a scratch test copy only.
- **`pm7500`:** not tested. `B2S_Drivers` binding (G2) is proven on `pmg3dt` only, and the 7500 harness does not load the driver.
- **Not exercised:** opening the volume's window, copying a file to it and ejecting it.
  - Eject: `GotoState` accepts every state, and the medium is not removable.
  - Hot-plug: the node is published once at driver initialisation.
  - Larger media: the sector window moves 512 bytes per LBA register write, so large transfers are slow.
- These are B4 USB items.

# Feasibility Study: A Single, Editable, Universal Motherboard Expert

| Field | Value |
| --- | --- |
| Date | 2026-12-20 |
| Author | Claude (Fable) |
| Review | Claude (Opus), 2026-12-20, against the binaries and project files: the hash chain and the two patch words of R4 (against `golden_prepatches.c` and the owner's compendium), the traceback names of R1, the ROM paths of R6, the descriptor fields of R7, F-14's sound-node reading behind R5, DFM's 5,000 and 4,000 ms waits, the loader's strings, the emulator's machine list and the Heathrow Ethernet interrupts all hold. Three corrections were made: R1's count (101 functions, not 100), U9's source (ADR-0010, not the roadmap) and the effort totals (§5.8, now the sums of the phase ranges). |
| Asked by | Owner, 2026-12-20: take the "Option D" Beige G3 motherboard expert and study its expansion into "a single editable and universal motherboard expert", editable more easily than the current `PSMotherboard`, for a wider range of future compatibility |
| Method | Desk study, read-only. No emulator was run. The three current golden images were read (never written); fragments were copied to a scratch folder and read with `pefdump`, the pef-analysis skill (`tb_names.py`, headless Ghidra) and `objdump`. The earlier study in `build/d_prototype/` was read in full and spot-checked against the binaries. |
| Status | Study only. Nothing was built, committed or changed. Option D is still a paused side project (owner, 2026-12-09); this study does not restart it. **Phase 0 was run on 2026-12-20 at the owner's request: [phase 0](Universal_Motherboard_Expert_Phase0_2026-12-20.md). No finding stops the design; this study is corrected where it changed things (marked "phase 0").** **Owner, 2026-12-20: the UMBE (Universal Motherboard Expert) goes under Gamma Dev GD1 (U5); the other decisions stay open.** |
| Rule | Apple's binaries and their decompiled output stay local. This note quotes names, offsets and a few constants only. |
| Evidence classes | `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN` (AGENTS.md §4 rule 2). `VERIFIED` here means "read in a binary, header or project file during this study"; nothing in this study is verified by a boot. |

## 1. Bottom line

1. **It is feasible, but it is a larger job than the 2026-12-09 design says.** A motherboard expert in D11E4 is not mainly an identity check. About 60 % of `PSMotherboard`'s code is the **interrupt controller driver** for the board's I/O chip. The expert also maps the board's hardware into memory, publishes the addresses and interrupt sets that 31 other fragments read, and announces every device to the driver families. The earlier design left all of that out (`VERIFIED`, §3 and §4).
2. **"Universal" has a hard edge.** Board *knowledge* (names, node fix-ups, addresses, interrupt numbers) can be data. Interrupt *controllers* cannot: each chip family needs its own small piece of code. The realistic shape is **one expert = one engine + a few controller back ends + a table of board descriptions**.
3. **"Editable" is best met by text board descriptions in the repository, compiled into the expert by a C99 host tool with a validator.** A file read from the System Folder at boot is not possible: the expert runs before the file system exists, because the file system needs the expert (`VERIFIED`, §4.4).
4. **Apple designed in the two things we need.** Several experts can sit side by side (all three goldens already carry two), and when two experts claim the same board the one with the higher version number is chosen (`VERIFIED` in the code of both the loader and the Driver Family Matcher; the direction of the comparison is `STRONGLY SUPPORTED`, §4.4). So our expert can replace Apple's for a board **without touching Apple's file**, and removing our file is the rollback.
5. **The expert cannot make a machine work that D11E4 has no drivers for.** D11E4's `Hardware Support` folder has no ATA disk driver, no USB, no PMU, no bridge plug-in except Bandit and Chaos, and no driver for the G3's Ethernet (`VERIFIED`, file list). New World machines and every G4 are out of reach of an expert alone (§5.4).
6. **Recommendation:** build it in stages, **Beige G3 first**, with the universal data model from the first line of code, and leave the boards Apple's experts already serve to Apple's experts until ours has proved itself. Realistic effort for the recommended scope: **about 4 to 7 weeks of project work**; for a full replacement of both Apple experts: **about 9 to 18 weeks** (working weeks of five days, §5.8). It belongs in **Gamma Dev**, not B4. A short evidence step (one to three days, one emulator session) should come first and can decide go or no-go (§6 and §7).

## 2. What was read

| Item | Identity | Evidence |
| --- | --- | --- |
| Golden images (read-only) | `pm7500` `86635e03…`, Gossamer `1b058230…`, `pm7100` `20ca8604…` (SHA-256 prefixes) | `VERIFIED` (`sha256sum`) |
| `PSMotherboard`, Apple's original | 33,664 B, SHA-256 `6f298d7e815cb696d477e33b025a343826c8a5587e4040c0a60e52234adc26cb`; on the `pm7500` and `pm7100` goldens; the same hash is in the owner's D11E4 compendium and the patcher's file lists | `VERIFIED` |
| `PSMotherboard` on the Gossamer golden | 34,766 B, SHA-256 `2dcd9578de70d9c5697f7ea3e89b82b26318bd660570b926027a8745524fdd53` | `VERIFIED` |
| `NgaioPDMMotherboard` | 44,080 B, SHA-256 `e2e204cf82ac2270f0d6cd6131fb2b7708659bba107bf951f23a52f346e25bf8`; identical on all three goldens | `VERIFIED` |
| `DriverFamilyMatching` (the Driver Family Matcher, "DFM") | 33,456 B, SHA-256 `1bc0006ed3d3f729a8a506c56f69ae1d74013bf255c34dffa698ef70c5e06afc` | `VERIFIED` |
| `Mac OS Loader` (data fork) | 346,992 B, SHA-256 `fa772f4d4c6d9e729b162c2a1b0620775aaf8396ae11131f3f5900df8174e665`; a code fragment starts at data-fork offset `0xE80` | `VERIFIED` |
| D7E1 `NgaioPDMMotherboard` (June 1995, untrusted archive, read only) | 12,240 B, SHA-256 prefix `5c0d8ea4bfb3ccce` | `VERIFIED` |
| Previous study | `build/d_prototype/DESIGN.md`, `STATE.md`, the extracted code and data, the three function listings, the ROM string dumps | read in full |
| Project records | ADR-0010 (G3 identity), `source/copland/system/gestalt_hardware.c`, `tools/boot/gossamer_of20f1_powersurge_shim.fs`, the F-10, F-13, F-14, F-15, F-21 and F-22 dossiers (archived B2-S ledger), `tools/image-analysis/b2s_golden_patcher.py` (Option B), `tools/host/goldenpatch/`, the patched emulator's source | read |

All offsets below are **code-section offsets in the fragment named**, unless marked otherwise. Scratch copies and Ghidra output are outside the repository; two Ghidra projects were added under the git-ignored `build/ghidra/projects/` (`FMB_PSMotherboard_pristine`, `FMB_NgaioPDMMotherboard`).

## 3. Review of the previous study (`build/d_prototype/`)

The earlier study's byte-level reading of the family descriptor, its import list and its build-chain notes are sound. Its picture of **what the expert does** is not, and its design would not have booted. Findings, most serious first:

| # | Claim in the previous study | Finding | Evidence |
| --- | --- | --- | --- |
| R1 | DESIGN §3.2 and §3.5: interrupts can be "property-based": set `AAPL,interrupts` on nodes and avoid the interrupt-tree calls; "empirically sufficient: Option B booted with property-only interrupt info" | **`DISPROVEN`.** Under Option B Apple's `PSMotherboard` still ran and built the whole interrupt tree. Of the 121 named functions in `PSMotherboard`, the first 101 (`ClearAllInts` at `+0x0000` to `initializeInterruptTree`, which ends at `+0x47DC`) are interrupt dispatchers, enablers, disablers and the tree builder: 18,396 of 30,632 code bytes. Drivers do not read `AAPL,interrupts`: on the golden only `PSMotherboard` and `PCIServer` contain that string, while **31 fragments contain `driver-ist`**, the property the expert creates (`createISTwithnodeID`, `+0x3038`). An expert that builds no interrupt tree leaves every driver without interrupts. | `VERIFIED` (traceback names; string search over every fragment of the `pm7500` golden; `Interrupts.h` defines `kISTPropertyName "driver-ist"`) |
| R2 | DESIGN §2.4: after choosing the board type, `notificationHandler` calls `updateDeviceTree` at `+0x6724` and that is the work | **Wrong function, and most of the sequence is missing.** `+0x6724` is `correctDeviceTree`. The real sequence is: read root `compatible` → board type → `correctDeviceTree` → `updateDeviceTree` → `initializeInterruptTree` → announce every node with `DevNNotifyEvents` → announce the children of `gc` → `DevNNotifyThatThisChanged('dfm-', 4)` (boot complete) → `DFMReportInitStatus('mrbd', 0)`. Any failure reports status 1. | `VERIFIED` (decompile of `notificationHandler`, `+0x6BA4`; names from traceback tables) |
| R3 | DESIGN §3.3: `START_…` builds the tree and reports the init status | **Not how Apple's experts work.** `START_PowerSurgeMotherboard` (`+0x7270`) only creates a port, an object and the admin task `'PSMB'`, then registers interest in one event (device added) for family `'mrbd'`. All work happens later, on the admin task, when DFM announces the root node. The PDM expert is the same. A replacement should copy this order, because DFM waits 5 seconds for the status report after it announces the root (§4.4). | `VERIFIED` (decompile of `START_PowerSurgeMotherboard`, `PS_MBoardAdminTask` `+0x70A4`, DFM `StartDFM` `+0xBD4`) |
| R4 | DESIGN §2.1: SHA-256 `de436d38…` is the "ORIGINAL, pre-patch" `PSMotherboard`; DESIGN §3.7 installs the new expert "alongside the original, unpatched `PSMotherboard` (sha `de436d38…`)" | **`DISPROVEN`.** Apple's original is `6f298d7e…`. The copy the study extracted differs from it in two code words: `+0x421C` (`38810068` → `38810050`, the F-15A patch) and `+0x60D8` (`38600001` → `48000030`, the F-21 patch). The study's disassembly is therefore of a patched file at those two places. The chain is: `6f298d7e…` (Apple) → `de436d38…` (F-15A, F-21) → `e803f285…` (F-22) → `2dcd9578…` (Option B, today's Gossamer golden). | `VERIFIED` (word-by-word comparison of the code sections; `golden_prepatches.c`; F-25 deep dive) |
| R5 | STATE §2.5 and §3 step 4: create `AAPL,address` = `{0xF3014000, 0xF3008800, 0xF3008900}` (12 bytes) on the `gc` node | **Wrong node and wrong kind of value.** The 12-byte property belongs to the **sound** node (`updateSound`, `+0x5DB0`); `gc` gets a 4-byte one (`updateGrandCentralNode`, `+0x4C20`). The values are **logical addresses**: the expert maps the chip with `CreateAreaForPhysicalRange` and adds each `reg` offset to the address the kernel returns. They cannot be constants. | Node and size `VERIFIED` (decompile); logical-address reading `STRONGLY SUPPORTED` (decompile; the F-22 dossier records the Grand Central base as `0x71000000` + RAM size, not `0xF3000000`) |
| R6 | DESIGN §2.6: "No separate `via-cuda` node appears in Beige G3 trees"; the native tree shown has only `mesh`, `ide`, `davbus` under `mac-io` | **`DISPROVEN` by the study's own ROM dump.** `rom_strings_79D68D63.txt` holds `/pci/mac-io/via-cuda`, `/pci/mac-io/via-cuda/adb/keyboard`, `/pci/mac-io/via-cuda/adb/mouse` and `/pci/mac-io/bmac`. The F-13 dossier also records Cuda initialising on `pmg3dt`. The tree in the design is incomplete. | `VERIFIED` (file read) |
| R7 | DESIGN §2.2 and STATE §2.1: `familyLevel = 1` is `kMotherBoardDescriptor` | **Two fields are mixed up.** `kMotherBoardDescriptor = 1` is a value of **`familyDescVersion`**. `familyLevel = 1` is `kFamilyIsLowLevel`. The difference matters: both the loader and DFM pick out motherboard experts by `familyDescVersion == 1`. Only the two experts have it; the other 13 families on the golden have 0. | `VERIFIED` (`DriverFamilyMatching.h`; descriptor dump of all 15 families; DFM `+0x1A8C`; loader `+0xC068`) |
| R8 | DESIGN §3.7: "DFM matches fdes slots against root compatibles" (and nothing about who loads the file) | **Half the mechanism was missed.** The **Mac OS Loader** chooses the expert first, before the kernel runs, and puts it into the boot image; DFM chooses again after the kernel starts. The loader also chooses the boot-path drivers from Open Firmware node names, which bears directly on whether the shim's renames can move into the expert (§4.4, §5.5). | `VERIFIED` (loader functions `processDataFork`, `matchMotherBoard`, `MatchMotherBoardAndBootPath`; strings "Hardware Support scan") |
| R9 | DESIGN §2.2 and §7 Q6: the constant `0x01FC` in each transition vector is "UNKNOWN in meaning" | It is the fragment's table-of-contents address. A transition vector is {code address, TOC}; the strings the code reaches at TOC `+0x878` sit at data `+0xA74`, a difference of `0x1FC`. Harmless, but it shows the earlier reading stopped early. | `VERIFIED` (data section offsets against the decompile) |
| R10 | DESIGN §3.2: `CreateInterruptSourceTree` and `ActivateInterruptSourceTree` are not declared in the D11E4 headers | **Correct**, and it stays a gap. The `Interrupts` library exports both, plus `DeactivateInterruptSourceTree`, `LookupRootSet`, `GetInterruptSourceTreeVector` and others. Their arguments have to be recovered from the call sites in the two experts. `CreateInterruptSourceTree` takes one pointer, to the new root set (`STRONGLY SUPPORTED`, call in `initializeInterruptTree`). | `VERIFIED` (header search; export index) |
| R11 | DESIGN §2.7 and §7 Q5: the two child-name lists are "usage UNKNOWN" | They drive the loop at the end of `updateDeviceTree`: for each name, find the child of `gc` and call that child's update function (`updateSCSI`, `updateSCSIMESH`, `updateMace`, `updateEsccCh`, `updateSound`, `updateViaCuda`, `updateSwim3`, `updatenvram`). Which list goes with which board type was not traced. | Loop `VERIFIED`; phase 0: neither list is board-specific (one serves the interrupt tree, the other the address pass over `gc`'s children), `VERIFIED` ([phase 0](Universal_Motherboard_Expert_Phase0_2026-12-20.md) §3) |
| R12 | DESIGN §3.4 "D-alias": create PowerSurge-named entries in the registry so drivers match unmodified | Still a `HYPOTHESIS`, and now a weaker one: the loader decides which boot-path drivers enter the boot image from the **Open Firmware** names, before any expert runs (R8). Renames done only in the registry may leave the disk driver out of the boot image. | `HYPOTHESIS`; see §5.5 |

**Stale items.** The design's paths (`build/f23_golden/…`), branch name and `elf2pef.py` line numbers are from 2026-12-09. The Python tools it plans to use are being retired (ADR-0009); `make pef` now uses the C99 `tools/host/elf2pef`. Its identifier research (§2.8, Q1) was never finished.

**What stands.** The descriptor layout (DESIGN §2.2 table), the 39 imports in 9 libraries, the message model of DeviceNotify, the build flags, and the choice not to list `MacRISC` are all confirmed (`VERIFIED`).

## 4. What a motherboard expert does in D11E4

### 4.1 `PSMotherboard` (PowerSurge: 7200, 7300, 7500, 8500, 9500)

| Duty | What the code does | Evidence |
| --- | --- | --- |
| Identity | Compares the **first** string of the root `compatible` with five names and sets a board type 1 to 4 (9500, 8500, 7500, then 7300 and 7200 both 4); anything else is type 0 | `VERIFIED` (`notificationHandler`) |
| Tree clean-up | `correctDeviceTree` (`+0x6724`): finds the `adb` node and deletes its `keyboard` and `mouse` children, which Open Firmware left behind | `VERIFIED` |
| Memory mapping and addresses | `updateDeviceTree` (`+0x5F68`): by board type, handles `chaos` (types 2, 3) or `platinum` (type 4), then `AAPL,ROM`, then one or two `bandit` bridges, then `gc`. For each it reads `reg`, maps the range with `CreateAreaForPhysicalRange` and creates `AAPL,address` holding the logical address. For each child of `gc` it creates `AAPL,address` from the child's `reg` plus the logical base, and rewrites `reg` to physical addresses | `VERIFIED` (decompiles of `updateDeviceTree`, `updatePCINode`, `updateGrandCentralNode`, `updateSound`, `updateSCSIMESH`) |
| Interrupt controller | The expert **is** the driver for Grand Central's interrupt registers: `icrDispatcher` reads the events register at chip base `+0x20`, sorts the bits into priority classes and returns the member number; `EnableInts`/`DisableInts` write the mask at `+0x24`. There are enabler/disabler pairs for every DMA channel, device, PCI slot and external line, and a second-level set for VIA1 (Cuda, timers) | `VERIFIED` (traceback names; decompiles of `icrDispatcher`, `lvl2Dispatcher`, `EnableInts`, `PCI0Enabler`) |
| Interrupt tree | `initializeInterruptTree` (`+0x30CC`, 5.9 KB): `CreateInterruptSourceTree`, nested `CreateInterruptSet` calls, `InstallInterruptFunctions` for every leaf, and a `driver-ist` property on each device node naming its set and member | `VERIFIED` (decompile, first part; the function is too long for one decompile, so the node-binding part rests on the F-15A dossier: `STRONGLY SUPPORTED`) |
| Device announcement | Walks the tree and sends a "device added" event for each node (skipping `sixty6`; not descending below `pci`/`vci` bridges, which the PCI family enumerates itself), then for the children of `gc` | `VERIFIED` (`findNotificationNodes`, `+0x6970`) |
| Boot hand-off | Tells DFM that boot-time discovery is complete, then reports its init status | `VERIFIED` |
| Power | None in the expert. Power is a separate family (`PowerServer`) with platform plug-ins (`PMPlatformPluginGrC`, `PMDomainPluginGrC`) | `VERIFIED` (import list; file list) |

### 4.2 `NgaioPDMMotherboard` (PDM/NuBus: 6100, 7100, 8100)

- **Same skeleton, same function names:** `START_PDMMotherboard`, `PDMBoardAdminTask`, `notificationHandler`, `correctDeviceTree`, `updateDeviceTree`, `initializeInterruptTree`, `createSet`, `setupLeaf` (`VERIFIED`, 50 traceback names). The two experts were clearly written from one template.
- **Different controller code:** dispatchers for AMIC, VIA1, VIA2, the NuBus slots, the SCC, sound in and out, DMA and bus errors; `initializeAMICDMA`; per-node updates for `amic`, `sonora`, `via2`, `escc`, `bart` (`VERIFIED`, names and strings).
- **No per-model branching found:** each of `AAPL,6100`, `AAPL,6100 EVT`, `AAPL,7100`, `AAPL,8100` appears once in its data, in the family descriptor only (`VERIFIED`, string count). The 6100, 7100 and 8100 are one board to this expert.
- **Where the PDM device tree comes from** (the machine has no Open Firmware) was not traced: `UNKNOWN`. In D7E1 (June 1995) the expert built the tree itself in code (`createDevNodeAndDeviceType`, `createDevEntry`, `initializeDeviceTree`) and had no family descriptor (`VERIFIED`, D7E1 traceback names and exports). By D11E4 the tree arrives from the boot path and the expert only corrects it. That is the direction Apple was already moving: **less board knowledge in code, more in the tree.**

### 4.3 Gossamer today

There is no Gossamer expert. The Beige G3 runs Apple's PowerSurge expert as board type 4, made to fit by three layers (`VERIFIED`, shim text, `golden_prepatches.c`, word comparison of the two `PSMotherboard` files):

| Layer | What it does |
| --- | --- |
| Open Firmware shim | Renames `/pci/mac-io` → `gc`, `/pci` → `bandit`, `davbus` → `awacs`; adds stub `53c94` and `mace` nodes; deletes a pre-existing `AAPL,address`; neutralises `davbus/sound`; shrinks the bridge's `reg` after loading |
| Binary patches to `PSMotherboard` (Gossamer image only) | F-15A (MESH interrupt source), F-21 (`/platinum` optional), F-22 (a `DBAT3` mapping so the chip base stays mapped above 128 MB), Option B (accept `AAPL,Gossamer`; descriptor slot `AAPL,7300` replaced). Against Apple's file: 14 code words changed, 20 words appended, one descriptor slot rewritten |
| Binary patches to drivers | `PCIBanditPlugin` taught Grackle's configuration registers (F-13B); SCSI Family (F-13A). These are **not** expert work and stay whatever the expert becomes |

**One limit of today's arrangement that matters for the future.** Heathrow has two banks of interrupt registers: bank 1 at `+0x20…+0x2C`, as Grand Central, and bank 2 at `+0x10…+0x1C`. Apple's expert reads only `+0x20` and `+0x24`. In the patched emulator the G3's built-in Ethernet is interrupt `0x2A` and its two DMA channels `0x20` and `0x21`, all in bank 2 (`VERIFIED`, `devices/ioctrl/macio.h` and `maciotwo.cpp`; `EnableInts` and `icrDispatcher` decompiles). **With `PSMotherboard`, however patched, nothing on bank 2 can ever interrupt on the G3.** A G3 Ethernet driver, if one is ever written, needs a Heathrow-aware expert first.

### 4.4 How D11E4 chooses and loads an expert

1. **The Mac OS Loader scans the `Hardware Support` folder** and reads each file's exported `TheFamilyDescription` (or `TheDriverDescription`). The file needs a `cfrg` resource. (`VERIFIED`: loader strings "Hardware Support scan", "Family file is %s", "RawGetResource (%s, 'cfrg', 0) failed", "Error in file "%s": TheFamilyDescriptor not found?"; functions `findFamiliesandPlugins`, `processDataFork`.)
2. **A descriptor with `familyDescVersion == 1` is a motherboard expert.** The loader converts each of its name slots from a Pascal string to a C string in place (`processDataFork`, loader `+0xC064…+0xC0A8`, calling `ConvertPStrToCStr`). (`VERIFIED`)
3. **The loader matches the board.** `MatchMotherBoardAndBootPath` (loader `+0xA218`) reads the root node's `compatible` and calls `matchMotherBoard` (`+0xBDA8`), which compares it with every slot of every version-1 descriptor (`DiscoverFamilyWithoutPlugin`, loader `+0x191BC`, plain `strcmp`). The comparison starts at the first byte of the property, so it is the **first** `compatible` string that counts. The matching family is flagged for the boot image. (`VERIFIED`)
4. **The loader also picks the boot-path families and drivers** from the Open Firmware tree (`SearchBootDevices`, `findFamiliesForAllDrivers`, `markRequiredBitForFamilyAndDrivers`) and builds them, with the kernel, into one memory image. These are the "pre-file-system" fragments. How it does this on a PDM machine, with no Open Firmware, was not traced. (Names `VERIFIED`; behaviour `STRONGLY SUPPORTED`; PDM path `UNKNOWN`)
5. **The kernel starts DFM** (`StartDFM`, DFM `+0xBD4`). DFM builds the Name Registry's device tree from a list the loader handed over, starts the boot-time families, then announces the root node.
6. **DFM matches again.** For the root node `findAllMatchingFamilies` (DFM `+0x4DE4`) tries the node's `name` and **every** string of its `compatible` against the version-1 descriptors and starts each family found (`loadAndStartFamily`). A family already in the boot image is prepared from memory; any other family would wait for the file system. (`VERIFIED`)
7. **DFM waits 5 seconds** for the motherboard family's boot-complete signal (`DevNNotifyThatThisChanged('dfm-', 4)`), then up to 4 seconds for every boot family's status report. A timeout gives "IO System startup failure" (F-10's signature). After that DFM installs the File Manager and loads the remaining families and drivers from disk. (`VERIFIED`, `StartDFM`; corrected by [phase 0](Universal_Motherboard_Expert_Phase0_2026-12-20.md): the first wait is for the signal, not the report)

**Consequences.**

- **The expert runs before the file system exists.** It can use the kernel, the Name Registry, pools, DeviceNotify and the `Interrupts` library. It cannot open a file or a resource (`VERIFIED`, step 7 and the experts' import lists: neither imports a file or resource library).
- **Several experts can coexist.** Apple ships two on every image; each claims boards by name (`VERIFIED`).
- **A higher version wins.** When two version-1 descriptors list the same name, both the loader (`+0x1926C…+0x192A4`) and DFM (`+0x1B00` onward) call `HigherVersion` on the two `NumVersion` fields and keep one (`VERIFIED`: phase 0 read `HigherVersion` in both and booted it: ours at 2.0.0 ran instead of `PSMotherboard`, ours at 0.5.0 never ran; on a tie the first in list order is kept, [phase 0](Universal_Motherboard_Expert_Phase0_2026-12-20.md)). Apple's experts are both `1.0.0`. An expert of ours at `2.0.0` that lists `AAPL,7500` should be chosen over `PSMotherboard` with Apple's file left untouched.
- **A caution on step 6:** DFM tries every `compatible` string, the loader only the first. If two *different* experts each match a *different* string of one root (for example ours on `AAPL,Gossamer` and some other on `MacRISC`), DFM would start both. No expert must ever list `MacRISC` (`STRONGLY SUPPORTED`).

### 4.5 Who consumes the expert's results

| Result | Consumers | Evidence |
| --- | --- | --- |
| `driver-ist` (interrupt set and member per node) | 31 fragments: the SCSI plug-ins (`SCSIMeshPlugin`, `SCSIPS53c94Plugin`, `SCSIPDM53c94Plugin`), the PCI server and its Bandit and Chaos plug-ins, every frame-buffer plug-in and `FrameBufferServer`, both AWACS sound plug-ins, the floppy stores, `CudaLib`, the Ethernet and LocalTalk plug-ins, the serial drivers, `NuBusServer` | `VERIFIED` (string search, `pm7500` golden) |
| `AAPL,address` (logical addresses) | 28 fragments, largely the same list, plus `NVRAMCudaPluginGrC` | `VERIFIED` (string search) |
| Device-added events | DFM, which loads and starts a family and its plug-ins for each announced node | `VERIFIED` (`processDevice`, DFM `+0x50FC`) |
| Root `compatible` | `GestaltHardware` (ours: `'mach'`, hence About This Macintosh and TattleTech), `PMPlatformPluginGrC`/`PDM`, `NVRAMCudaPluginGrC`, `BlockStorageServer`, `DriverLoader`, Finder | `VERIFIED` (string search; `gestalt_hardware.c`) |
| The interrupt dispatchers themselves | The kernel, on every external interrupt | `STRONGLY SUPPORTED` (the tree is activated through the `Interrupts` library; the kernel side was not read) |

## 5. Assessment of the expanded scope

### 5.1 Shape: engine, back ends, board table

The two Apple experts differ in three ways only: the names they claim, the list of nodes they fix up, and the interrupt controller they drive. Everything else is the same template (§4.2). That supports this split (`STRONGLY SUPPORTED` as a design; nothing is built):

| Part | Content | Changes when a board is added |
| --- | --- | --- |
| **Engine** (C99, one copy) | Start-up, admin task, the notification sequence of R2, generic tree operations, memory mapping, interrupt-tree construction from a table, device announcement, status report | Never |
| **Controller back ends** (C99, one per chip family) | Dispatch, enable, disable and clear for one kind of interrupt controller, each parameterised by a table of priority classes and bit masks. Needed: `mac-io` with one 32-bit bank (Grand Central, O'Hare); `mac-io` with two banks (Heathrow, Paddington); VIA1 second level (Cuda); PDM (AMIC, VIA2) only if PDM is ever taken over | Only for a new chip family |
| **Board descriptions** (data) | One per board, §5.2 | Always: this is the editable part |

A fully data-driven interrupt controller (no back-end code at all) is possible in principle, since Apple's dispatchers are priority chains over bit masks. It is not recommended: the dispatcher runs on every interrupt, on a 601, and a generic interpreter there costs time for no gain in editability.

### 5.2 Data model: what a board description must hold

| Field group | Content | Today it lives in |
| --- | --- | --- |
| Match keys | One or more first-`compatible` names (`AAPL,Gossamer`); they also generate the family descriptor's slots | `PSMotherboard` descriptor, patched (Option B) |
| Identity for Gestalt | Machine code and, where known, ROM size, hardware word and icon | `gestalt_hardware.c` (could read the same table) |
| Tree fix-ups, in order | find node by name or property; delete node; set, replace or delete a property; add a stub child with given properties; rename for driver matching | The shim (blocks 1 to 3); `correctDeviceTree` |
| Mapped regions | Which nodes are bridges or I/O controllers; where the range comes from (`reg`, or an override such as today's shrunk bridge range); mapping options | `updatePCINode`, `updateGrandCentralNode`; the shim's `pci-reg` shrink |
| Child address rules | Per child name: how many `reg` entries become `AAPL,address`, and whether `reg` is rewritten | The `update…` function per child |
| Interrupt controller | Back-end name, register base node, priority classes | `icrDispatcher`, `lvl2Dispatcher`, `lvl4Dispatcher` |
| Interrupt leaves | Per node name: device interrupt, output-DMA interrupt, input-DMA interrupt (the three `driver-ist` members); PCI slot lines | `initializeInterruptTree`; F-15A patch |
| Announcement rules | Nodes to skip; bridges not to descend below; second-pass nodes | `findNotificationNodes` |
| Quirks | Named, coded switches for anything that is behaviour and not data, for example "keep the chip base mapped with a BAT" (F-22) | Binary patches |
| Driver-name suffix (phase 0) | The descriptor's reserved code, which the loader appends to node names when it matches drivers: `grc-` for Grand Central and Heathrow boards, or Apple's chip drivers do not match | `PSMotherboard`'s descriptor |

A description is small: by the size of Apple's tables, some tens of lines of text per board (`HYPOTHESIS`).

### 5.3 Where the board knowledge lives

| Option | Verdict | Reasoning |
| --- | --- | --- |
| **A. Text descriptions in the repository, compiled into the expert** (a C99 host tool turns `config/boards/<name>.board` into a C table; the expert is rebuilt) | **Recommended** | Nothing is parsed at boot. Everything is checked on the host before an image exists. A description is plain text under version control, reviewed like source. Editing needs the cross-compiler, which every developer of this project already has. It is far easier to edit than a binary, which is the owner's test. |
| **B. A replaceable data block in the expert's own file** (the same compiled table, but in a reserved, self-describing area of the data section that a host tool can swap without recompiling) | **Good second step, later** | Lets the end-user patcher add or correct a board with no cross-compiler. Still no text parsing at boot: the expert checks a magic number, a version and a checksum, and falls back to its built-in table if they fail. Costs a stable binary format we must then keep. |
| **C. A text or resource file in the System Folder, read at boot** | **Not possible as stated** | The expert runs before the file system (§4.4). The only way round is to make the Mac OS Loader preload the file, which means patching Apple's loader: more binary patching, to avoid binary patching. |
| **D. Name Registry properties set by the boot path** (the Open Firmware shim writes the description, or part of it, as properties; the loader copies the tree into the registry) | **Only as a small override for experiments** | Works on Open Firmware machines only; the PDM boards have none. The image would no longer describe itself: a wrong or missing shim line gives a board that does not boot. Useful for one thing: a single optional property that selects a named description or switches a quirk, for bring-up of a new board. That shim-made nodes and properties reach the registry is `VERIFIED` by F-10 and F-14 (Apple's expert acts on them). |

**When a description is wrong.** The expert is the first thing that runs after the kernel. A bad interrupt number gives a dead device; a bad mapping gives a machine that stops with "IO System startup failure" after 5 seconds, or faults, with only the Low-Level Nub to report it. There is no safe mode at that point. This is the main reason to do all validation on the host (option A), to keep the boot-time code free of parsing, and to keep Apple's expert on the image as the fallback where it can serve the board.

### 5.4 Who edits it, and with what

- **A host compiler and validator in C99** (ADR-0009: no new Python), in `tools/host/`, with unit tests that need no Apple files (Rule 17). It rejects: unknown node operations, a leaf interrupt outside the controller's range, two leaves on one interrupt, a name longer than a descriptor slot (31 characters), a board whose match key another description already claims, `MacRISC` as a match key.
- **A registry model for host tests.** The engine's tree operations, address rules and interrupt-table builder are pure logic. They can run on the host against a small fake Name Registry loaded from a synthetic tree fixture (our own text, written from Open Firmware dumps, not an Apple binary). The test asserts the resulting tree.
- **A reference comparison for boards Apple already serves.** Before our expert takes over a PowerSurge board, dump the registry after Apple's expert has run and after ours, and compare `AAPL,address` shapes, `driver-ist` and the node set. This turns "does it behave like Apple's" into a diff. It needs a registry-dump probe in the guest (`HYPOTHESIS`: a small C99 tool of the kind the CST runner already is).
- **Then the image tests** of §5.7.

### 5.5 Coverage

**Boards it would serve, in order of value.**

| Board | State today | With the universal expert | Class |
| --- | --- | --- | --- |
| Beige G3 desktop (`pmg3dt`) | Apple's expert, patched four ways, plus the shim | First target. Apple's `PSMotherboard` returns to the original file on every image; the G3 gets its second interrupt bank | Design `STRONGLY SUPPORTED` |
| Beige G3 tower (`pmg3twr`, in the emulator) | Not tried | Likely the same description, or one more with a different sound or video node. Its ROM's root name was not read | `HYPOTHESIS` |
| PowerSurge 7200, 7300, 7500, 8500, 9500 | Apple's expert, unpatched, CST-clean | No gain for the user. Taking them over removes nothing and risks three machines that work. Worth doing only as the proof of "universal" or if a PowerSurge defect is ever traced to the expert | — |
| 7600, 8600, 9600 (in the emulator) | Not tried. If their ROMs name the root something Apple's expert does not list, they fail as the G3 did (F-10) | A description each, on the one-bank back end, once the root names are read from the ROMs | `UNKNOWN` (root names not read) |
| PDM 6100, 7100, 8100 | Apple's expert, unpatched, CST-clean | No gain. Needs a whole separate back end (AMIC, VIA2, NuBus slots) | — |
| 5400, 6400, 5500, 6500, Twentieth Anniversary Mac, Pippin (in the emulator) | Not tried | The expert part is feasible (O'Hare is a one-bank `mac-io`). The machine would still need a bridge plug-in for its PCI bridge and a display driver; D11E4 has frame-buffer plug-ins for ATI, Civic, Control, HPV, MDC824, PDM, Platinum and Sixty6 only | Expert `HYPOTHESIS`; drivers missing `VERIFIED` (file list) |

**Hard limits: where the expert stops and drivers must begin.**

| Limit | Why an expert cannot solve it | Evidence |
| --- | --- | --- |
| PCI host bridges other than Bandit and Chaos (Grackle, the PSX family, UniNorth) | Configuration access is done by a PCI bridge plug-in. D11E4 has `PCIBanditPlugin` and `PCIChaosPlugin` only. The G3 works because we patched the Bandit plug-in (F-13B). Each new bridge needs a plug-in of ours or another patch | `VERIFIED` (file list; F-13 dossier) |
| ATA/IDE disks | No ATA store or bus driver in D11E4. A machine that can boot only from ATA cannot boot Copland | `VERIFIED` (file list) |
| USB keyboards and mice, PMU | No USB input or PMU plug-ins; only Cuda | `VERIFIED` (file list) |
| G3 Ethernet (BMac) | No BMac driver in D11E4, and the emulator's BMac has no packet path either. The expert can supply the interrupt (bank 2); the driver is separate work | `VERIFIED` (file list; `hardware-model.md`) |
| New World machines (iMac, Blue and White G3) | No Toolbox ROM in the machine: the firmware loads a ROM file from disk. The expert handles the `AAPL,ROM` node (`updateROM`), and the Blue Box depends on that ROM (F-20). Add OpenPIC interrupts (a new back end), ATA-only disks and USB-only input. This is a port of D11E4, not a board description | `STRONGLY SUPPORTED` (general hardware knowledge plus the limits above; not tested) |
| G4 | The patched emulator has no G4 machine at all: its list is the PDM, PowerSurge and Catalyst models, the 5400/6400/5500/6500 group, the Pippin, the two Beige G3s, the iMac G3 and the Blue and White G3 | `VERIFIED` (`machines/*.cpp`) |
| The Open Firmware boot itself | Loading from disk, the MESH firmware patch, the boot display and the memory-claim shadows happen before Copland exists and stay in the shim | `VERIFIED` (shim text) |

ADR-0010 gave "later G3 and G4 models must be supported" as the reason for Option D. **This study does not support that reason as written.** A project expert is necessary for any such machine, but nowhere near sufficient; and no G4 can be emulated here today. The honest reasons to build it are in §7.

**How much of the shim can move into the expert** is the least certain part of the design. The loader chooses the boot-path drivers from Open Firmware names before any expert runs (§4.4 step 4). Phase 0 settled it ([phase 0](Universal_Motherboard_Expert_Phase0_2026-12-20.md) §3): the loader needs `/pci` named (or compatible with) `bandit` in Open Firmware, so that one rename stays in the shim. `gc`, `awacs` and the `53c94` and `mace` stubs are needed only after the loader, and the expert can make them in the Name Registry before it announces the nodes (`STRONGLY SUPPORTED`). The safe plan still keeps the shim's renames in phase 1 and moves them one at a time.

### 5.6 What it replaces, and the patch pipeline

| Today | With the expert (first stage) | Later, if tests allow |
| --- | --- | --- |
| Four patch groups on `PSMotherboard` in `tools/host/goldenpatch/` (`golden_prepatches.c`, `stage4b.c`), mirrored in the end-user patcher | **Removed.** The Gossamer image carries Apple's original `PSMotherboard`, as the other two images do | — |
| Shim block 1 (root rename, legacy images only) | Removed for new images | — |
| Shim blocks 2 and 3 (renames, stub nodes, `AAPL,address` deletion, bridge range) | Kept | Moved into the board description, one item at a time |
| Shim blocks 4 to 6 (boot path) | Kept | Kept |
| `PCIBanditPlugin` and SCSI Family patches | Kept | A Grackle bridge plug-in of our own would replace the first; that is driver work, outside this study |
| `copland_play`'s check that `PSMotherboard` accepts Gossamer | Replaced by a check that our expert is on the image | — |

**Fit with the pipeline.** The expert is our own C99 source and may be committed and shipped, unlike a patched Apple file (AGENTS.md §4 rule 3). The golden builder and the end-user patcher would **add one file** to `Hardware Support` (data fork: the fragment from `make pef`; resource fork: a `cfrg` resource) and **stop patching one Apple file**. Both tools already install whole fragments of ours: `BlockStorageServer` on all three goldens is the project's C99 rebuild, a low-level family that the loader puts in the boot image and that runs before the file system (`VERIFIED`: golden hash `7e58519f…`, 37,152 B, against Apple's 53,648 B; rebuild finding of 2026-12-06). That is the precedent for everything this expert needs from the toolchain, except one point: `BlockStorageServer` replaced an existing file, while the expert is a **new** file, and phase 0 showed the loader's folder scan picks it up (`VERIFIED`, [phase 0](Universal_Motherboard_Expert_Phase0_2026-12-20.md)).

### 5.7 Verification

| Level | What | Pass |
| --- | --- | --- |
| Host | Validator and compiler unit tests; engine logic against the fake registry; all in `make check`, no Apple files | All pass |
| Scratch boot (Rule 15: copies only) | G3 image with the expert and Apple's original `PSMotherboard` | Reaches the Finder; no F-10, F-14, F-15, F-21, F-22 signatures; boot at minimum and maximum RAM (F-22 and F-25 were RAM-size faults) |
| Registry comparison | Dump after boot, compare with the Option B golden's dump | Same node set, same `driver-ist` and `AAPL,address` shapes, except the differences the description intends |
| Boot proof (owner, 2026-12-07) | About This Macintosh or TattleTech | Names the machine: "Power Mac G3" (510), as run `20261208_163402` did under Option B |
| CST | Full run on **all current builds** (`pm7500`, `pmg3dt`, `pm7100`), one emulator at a time; the 7100 image rebuilt first | `VERDICT PASS` on each |
| Whole-System Suite | `tests/wss/`: WS-R today, WS-P and WS-A as they are built (ADR-0012) | No new failure against the pre-change baseline. WS-R does not pass on any build yet (F-35 to F-38), so the measure is "no worse" |
| Model rows | `pm7200`, `pm8500`, `pm9500`, `pm6100`, `pm8100` | Unchanged, as long as Apple's experts still serve them |
| Patcher | End-user patcher builds the same image; boot test on each family | As for every promotion |

### 5.8 Effort

Ranges are working time for this project's usual way of working (agent sessions with emulator runs), not calendar promises; a week is five working days. The wide ranges are honest: early-boot interrupt code fails as "no boot", and each such failure costs a dissection.

| Phase | Content | Range |
| --- | --- | --- |
| **0. Evidence** | Recover the three `Interrupts` call signatures from Apple's call sites; confirm `HigherVersion`'s direction; confirm the loader picks up a new expert file; find out which shim renames the loader depends on; read the root names in the tower, 7600, 8600 and 9600 ROMs. One emulator session with a do-nothing test expert. **Go or no-go.** | 1 to 3 days |
| **1. Engine and Heathrow back end, Beige G3, shim unchanged** | The engine, the two-bank `mac-io` back end, the VIA1 second level, one board description held as a C table in the final data model, the F-22 mapping quirk. Scratch boots until the G3 reaches the Finder with Apple's original `PSMotherboard` | 2 to 4 weeks |
| **2. Editable descriptions** | The text format, the C99 compiler and validator, unit tests, the fake-registry tests, a short guide | 4 to 7 days |
| **3. Promotion** | Golden builder and end-user patcher changes, `copland_play` check, CST on all current builds, WSS, boot proof, documentation | 3 to 5 days |
| *Recommended scope, phases 0 to 3* | The sum of the four ranges: 18 to 35 working days | ***about 4 to 7 weeks*** |
| 4. Second board, to prove "universal" | G3 tower (1 to 3 days), or one of 7600/8600/9600 with the one-bank back end (1 to 2 weeks) | 1 day to 2 weeks |
| 5. Shim reduction | Move renames, stubs and the bridge range into the description, as far as the loader allows | 3 to 8 days, may stop early |
| 6. Take over PowerSurge from Apple's expert | One-bank back end to parity with `PSMotherboard`, five descriptions, registry comparison, full regression | 2 to 3 weeks |
| 7. Take over PDM | AMIC/VIA2 back end, NuBus slots, one description | 2 to 3 weeks |
| 8. Replaceable data block (option B) | Stable binary table format, patcher support | 3 to 6 days |
| *Everything, phases 0 to 8* | The sum of all nine ranges: 45 to 89 working days | ***about 9 to 18 weeks*** |
| New World or G4 | Not estimated: it is driver and ROM work on a different scale, and for G4 there is no emulated machine | — |

### 5.9 Risks

| Risk | Likelihood | Effect | Mitigation |
| --- | --- | --- | --- |
| The interrupt-tree calls behave differently from what the call sites suggest (no header) | Medium | Phase 1 stalls | Phase 0 recovers the signatures from two independent experts; D7E1's expert uses the same four calls and is a third reading |
| The chip base loses its mapping above 128 MB, as in F-22 | High (it happened to Apple's code) | Fault at high RAM | Carry F-22's fix as a named quirk from the start; test at minimum and maximum RAM |
| The loader does not preload boot-path drivers when the tree keeps native names | Medium | Shim reduction (phase 5) is limited | Keep the shim's renames in phase 1; test each rename's removal alone |
| A subtle difference from Apple's expert on a board that works today | Medium, if phases 6 or 7 are done | Regressions on the 7500 or 7100 | Do not take those boards over without a reason; registry comparison; full CST |
| Our expert and Apple's both start on one machine | Low | Two interrupt drivers for one chip | Unique match keys enforced by the validator; version rule confirmed in phase 0; never list `MacRISC` |
| A wrong description ships | Low with the validator | A machine that does not boot | Host validation; scratch boot before any promotion; Apple's expert kept on the image |
| The work displaces B4's exit gate (ADR-0009) | Medium | B4 slips | Keep it out of B4 (§7) |
| Dispatch cost on the 601 | Low | Slower interrupts | Back ends are plain compiled code, not an interpreter (§5.1) |

### 5.10 Rollback

- **Per image:** leave our expert's file out and apply the four `PSMotherboard` patch groups again. The patches stay in the tools, behind a switch, until the expert has passed two full promotions.
- **Per board:** delete the board's description. On a board Apple's expert also lists, Apple's expert takes over by itself (§4.4).
- **Goldens:** the pre-change goldens are kept under a dated name, as at every promotion (Rule 15).
- **Source:** the expert is additive: new files under `source/copland/`, `config/pef/`, `config/boards/`, `tools/host/`. Reverting is deleting them.

## 6. Where it fits

- **Not B4.** The owner removed Option D from B4 on 2026-12-09, and B4's exit gate is ADR-0009 in full. Nothing here changes that. Phase 0 is small enough to run in B4 as evidence-gathering, if the owner re-authorises it; it needs the emulator for one session.
- **Gamma Dev** is the natural home: it is development, not release, and its sub-stages are the owner's to define. The expert does not block the first leg (networking on the 7500 model, which uses MACE and Apple's expert). It would be a precondition for any later G3 networking (§4.3).
- **Not a Golden Master gate.** GM-1 to GM-3 are about other things. But the Golden Master is easier to defend with one less patched Apple binary on the G3 image.
- **Failure series.** Work done in Gamma Dev falls under the new failure series, whose name is the owner's call when Gamma Dev opens (AGENTS.md §4 rule 6).

## 7. Recommendation and owner decisions

**Recommendation.** Proceed, in stages, with the narrow first target and the wide design:

1. Run **phase 0** to remove the unknowns that could sink the design.
2. Build the expert for the **Beige G3 only**, as engine + Heathrow back end + one board description, in the universal data model.
3. Add the **text format and validator** before the first promotion, so that the first board ever shipped is already an edited description and not a hand-written table.
4. Leave PowerSurge and PDM to Apple's experts. Add a second board (the G3 tower is the cheapest) to prove the claim "universal".
5. Treat New World and G4 as **out of scope of the expert**, and say so in the roadmap.

**Why do it at all, if G4 is not the reason.** Four honest gains: (a) the G3 image stops depending on a four-times-patched Apple binary, and all three images carry the same original `PSMotherboard`; (b) the G3 gets a correct interrupt controller, including the bank Ethernet sits on; (c) board knowledge that today is spread over a Forth shim, binary patches and a C file becomes one reviewed text file per board; (d) every later Old World board starts from a description instead of a dissection of Apple's expert. If none of these is worth four to seven weeks now, the right answer is to leave Option B as it is: it works and it is CST-clean.

**Decisions for the owner.**

| # | Decision | Options | Recommended |
| --- | --- | --- | --- |
| U1 | Re-authorise the work (it has been paused since 2026-12-09)? | (a) No: keep Option B. (b) Phase 0 only, then decide. (c) Phases 0 to 3. | (b), then (c) on a clean phase 0 |
| U2 | Scope of "universal" | (a) Universal design, Beige G3 only at first. (b) Also take over PowerSurge. (c) Also PDM: one expert for every current build. | (a) |
| U3 | Where board descriptions live | (A) Text in the repository, compiled in. (B) A and later a replaceable data block for the end-user patcher. (D) Registry properties from the boot path. | (A) now; (B) when a user needs to add a board |
| U4 | Boards Apple's experts already serve | (a) Leave them to Apple's experts. (b) Take them over once the engine is proven. | (a) |
| U5 | Stage | (a) B4 side project. (b) Phase 0 in B4, the build in Gamma Dev as its own sub-stage. (c) After the networking leg. | (b) |
| U6 | The shim's renames | (a) Keep them in Open Firmware. (b) Move what the loader allows into the description (phase 5). | (a) first; (b) only after the test in phase 0 |
| U7 | The board that proves "universal" | (a) G3 tower. (b) A 7600, 8600 or 9600. (c) An O'Hare machine (5400 group), accepting that it will not have video without more driver work. | (a) |
| U8 | Names | The file and family name (the earlier design said `BeigeG3Motherboard`, which no longer fits), and the version number that outranks Apple's `1.0.0` | Owner's choice; for example `UniversalMotherboard`, version `2.0.0` |
| U9 | ADR-0010's reason for Option D ("because later G3 and G4 models must be supported"; its carry-forward row: "basis for later G3/G4 models") | (a) Keep. (b) Correct it to "necessary but not sufficient; G4 not emulated". | (b) |

## 8. Open questions for phase 0

| # | Question | Class now | How to settle |
| --- | --- | --- | --- |
| Q1 | Arguments of `CreateInterruptSourceTree`, `ActivateInterruptSourceTree`, `CreateInterruptSet`, `InstallInterruptFunctions` | Answered in phase 0: `VERIFIED` | Disassemble the call sites in `PSMotherboard`, `NgaioPDMMotherboard` and D7E1's expert; read the `Interrupts` library |
| Q2 | Does `HigherVersion` keep the higher version? | Answered in phase 0: yes, `VERIFIED` | Disassemble it (DFM `+0x131C`, loader `+0x1898C`) |
| Q3 | Does the loader pick up a **new** expert file in `Hardware Support`, given a `cfrg` resource? | Answered in phase 0: yes, `VERIFIED` | One scratch boot with a do-nothing expert that only logs through the Low-Level Nub |
| Q4 | Which shim renames does the loader's boot-path search need? | Answered in phase 0: only `bandit` | Read `SearchBootDevices` and `findFamiliesForAllDrivers`; scratch boots with one rename removed at a time |
| Q5 | How does the node-binding half of `initializeInterruptTree` find its nodes, and which child list serves which board type? | Answered in phase 0: `VERIFIED` | Disassembly (the function is too long for one decompile) |
| Q6 | Root `compatible` of the G3 tower, 7600, 8600 and 9600 ROMs | Tower: `AAPL,Gossamer`, `STRONGLY SUPPORTED`; 7600/8600/9600: `UNKNOWN`, ROM not local | String dump of each ROM, as was done for `79D68D63` |
| Q7 | How the PDM device tree is built with no Open Firmware | `UNKNOWN` | Only needed if PDM is ever taken over |
| Q8 | Can a registry entry be renamed for driver matching by setting its `name` and `compatible` properties? | Answered in phase 0: yes for DFM, `STRONGLY SUPPORTED` | DFM's driver matching reads those properties (strings `VERIFIED`); a scratch boot confirms |
| Q9 | Origin of machine code 510 as Apple's value for the Beige G3 | `UNKNOWN` (carried over from the previous study) | Not needed for the expert |

## 9. What this study did not do

- It ran no emulator, so nothing here is proved by a boot.
- It did not write any part of the expert, the board format or the validator.
- It did not correct `build/d_prototype/DESIGN.md` or `STATE.md` (read-only by instruction). They should carry a note that §3 of this study supersedes their §2.4, §2.6, §3.2, §3.3 and §3.5, and STATE's §2.5 and §3.
- It did not update the documentation index, the status page or the changelog; those are for the session that files this study.

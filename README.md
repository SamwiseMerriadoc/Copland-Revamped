<h1 align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="documentation/images/title-dark.svg">
    <img src="documentation/images/title-light.svg" alt="Copland OS — Reverse Engineering, Emulation &amp; Restoration" width="800">
  </picture>
</h1>

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="documentation/images/smooth-modern-mac-dark.png">
    <img src="documentation/images/smooth-modern-mac.png" alt="The project's icon: a Macintosh drawn in a few colored lines, with an apple and a mouse" width="180">
  </picture>
</p>

Research, reverse engineering, C99 PowerPC 601 CFM PEF reconstruction, and reproducible DingusPPC emulation for **Apple Mac OS Copland (D11E4, June 1996)**.

**[Want to contribute? Join our server! Have your own project you'd like to share? We'd love to see it!](https://discord.gg/3VWcNn7eNe)**

> Apple ROMs, Copland disk images and other Apple binaries are **not** part of this repository. You need your own copies to run anything in the emulator.

> **Runs on:** the [DingusPPC](https://github.com/dingusdev/dingusppc) emulator, built from [mist64's fork](https://github.com/mist64/dingusppc) with this project's patch, as a Power Mac 7500, a beige Power Mac G3 or a Power Mac 7100. **Other emulators (QEMU, PearPC, SheepShaver, MAME) cannot run it yet.** See [Emulator compatibility](#emulator-compatibility).

## Download the Power Patcher (preview)

The Power Patcher makes a Copland start-up disk for your Power Macintosh (through a BlueSCSI adapter) or for an emulator, from your own copy of the D11E4 release. It includes no Apple or Copland files: you need your own `Copland D11E4.sit` and your Macintosh's ROM.

**[Windows](https://github.com/SamwiseMerriadoc/Copland-Revamped/releases/latest/download/Power-Patcher-Windows-x64.zip)** (10 or later, 64-bit) · **[Mac OS X](https://github.com/SamwiseMerriadoc/Copland-Revamped/releases/latest/download/Power-Patcher-Mac-OS-X-arm64.zip)** (15 or later, Apple silicon) · **[Mac OS X for Intel](https://github.com/SamwiseMerriadoc/Copland-Revamped/releases/latest/download/Power-Patcher-Mac-OS-X-x86_64.zip)** (11 or later, tested on 15 only) · **[Linux](https://github.com/SamwiseMerriadoc/Copland-Revamped/releases/latest/download/Power-Patcher-Linux-x86_64.tar.gz)** (x86_64, GTK 4.10 or later)

The disk holds Copland only and starts by itself: no System 7 disk, no key to hold, nothing to type. On the Power Macintosh 7200, 7500, 8500, 9500 and the beige G3 it restarts the Mac once the first time and changes the Mac's Open Firmware start settings; [how to undo that](tools/power-patcher/README.md#the-disk-starts-by-itself).

The downloads are not signed, so Windows and Mac OS X ask once before the first start; the README in each download says how. This is a preview: the Windows and Mac OS X downloads have not yet built a disk on a real Windows PC or Mac. [All releases](https://github.com/SamwiseMerriadoc/Copland-Revamped/releases) · [How the patcher works](tools/power-patcher/README.md)

## Emulator compatibility

**Supported: DingusPPC with this project's patch, and nothing else.** The patch is [tools/scripts/dingusppc_copland.patch](tools/scripts/dingusppc_copland.patch). It applies to the `copland-boot` branch of [mist64's DingusPPC fork](https://github.com/mist64/dingusppc) at commit `8dcac6f`; [The emulator, on every host](documentation/platforms/host-platforms.md#the-emulator-on-every-host) says how to build it and which ROM files go where. The disks the [Power Patcher](#download-the-power-patcher-preview) makes are tested in this emulator. You also need your own ROM file for the Macintosh model you choose.

### Machines

| Emulated machine | DingusPPC name | Memory | How far it is tested |
| --- | --- | --- | --- |
| **Power Macintosh 7500/100** | `pm7500` | 32 MB – 1 GB | **Full test suite on every release image.** Also runs with 604, 604e and 750 (G3) processors. |
| **Power Macintosh G3 Desktop (beige)** | `pmg3dt` | up to 768 MB; does not start with 32 MB | **Full test suite on every release image.** |
| **Power Macintosh 7100/66 and 7100/80** | `pm7100` | 72 or 136 MB | **Full test suite on every release image.** |
| Power Macintosh 7200, 8500 and 9500; Power Macintosh 6100, Performa 6110CD–6118CD and 8100 | `pm7200`, `pm8500`, `pm9500`, `pm6100`, `pm8100` | see the [Power Patcher's machine list](tools/power-patcher/README.md) | Start up to the Finder at their smallest and largest memory and report their own model and memory (2026-12-19). Not covered by the full test suite. |

"Full test suite" means the Copland Stress Suite ([CST-01 to CST-15](documentation/testing/CST_Suite_Specification.md)) and the resource-file tests of the [whole-system suite](documentation/testing/B4_Whole_System_Test_Suite_Design.md). They run on all three machines before each update of the images. Latest pass of both on all three machines: 2026-12-25, with 126 of 126 files in the resource-file tests.

### Other emulators

Each of these was tried with this project's Copland images ([emulator study](documentation/research/findings/Copland_Alternative_Emulators_Study.md), 2026-12-17; PearPC re-checked 2026-12-20).

| Emulator | Runs Copland? | How far it gets |
| --- | --- | --- |
| DingusPPC without the patch (mist64's `copland-boot` fork, `8dcac6f`) | **Power Mac 7500 only, not supported** | The 7500 reaches the Finder. The beige G3 stops on a disk transfer, and the 7100 stops in its ROM; both need the patch. |
| DingusPPC 1.05 (the official release) | **No** | Gets as far as loading the system libraries, then stops. |
| DingusPPC in a web browser (WebAssembly build) | **Partly, not supported** | A Power Mac 7500 with 32 MB reaches the Finder. At 128 MB the browser runs out of memory. |
| PearPC | **No; planned** | The Copland loader starts, then stops: PearPC cannot run Apple's Open Firmware start-up script or load an Apple ROM. Making Copland run on it is planned for Gamma Dev (see the [Roadmap](#roadmap)). |
| QEMU 11.2 | **No** | Loads the Copland loader but has no model of the older PCI Power Macs Copland needs. |
| SheepShaver 2.5 | **No** | Emulates no Power Mac hardware, only the Mac OS ROM. |
| MAME 0.289 | **No** | Its Power Mac models do not start. Not pursued. |
| Mac-on-Linux | **No** | Needs a PowerPC computer to run on. |

### Real Power Macintosh computers

The Power Patcher can also write a disk for a BlueSCSI adapter in a real Power Macintosh. **That route has not yet been tested on a real computer.** The disk changes start settings in an Open Firmware Mac: [read this first](tools/power-patcher/README.md#the-disk-starts-by-itself).

## Current Status

- **Stage:** **Beta B4 ("Appalachia") — OPEN** since 2026-12-08: hardware parity across more Power Mac models, isolation and soak verification; its exit gate is the Python removal of [ADR-0009](documentation/decisions/architecture-decision-records/ADR-0009-python-deprecation-and-native-tooling.md) ([roadmap](documentation/mvp/roadmap.md)). Beta B3 ("Piedmont", 68K compatibility and System 7.5.5 applications) closed 2026-12-08 ([ADR-0010](documentation/decisions/architecture-decision-records/ADR-0010-b3-closure-and-b4-carry-forward.md)); Beta B2 ("Outer Banks") and Beta B2-S are closed ([ADR-0008](documentation/decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md)).
- **Latest details:** [Current Status](documentation/progress/current-status.md) · [Development Log](documentation/progress/development-log.md) · [Failure Ledger](documentation/failures/LEDGER.md)

### Verified capabilities

**Patched Apple Copland D11E4 binaries (live emulation):**

- **Three emulated machines boot Copland to the Finder** and pass the full B3 Copland Stress Suite (CST-01…15, [specification](documentation/testing/CST_Suite_Specification.md)) with 0 unexpected faults: Power Mac 7500 (`pm7500`, Open Firmware 1.0.5), Beige G3 (`pmg3dt`, Open Firmware 2.0f1) and Power Mac 7100/80 (`pm7100`, no Open Firmware). Latest full pass on all three: 2026-12-25. The Power Mac 7100 now also starts Copland a second time from the same disk; that start used to stop at the blinking floppy ([F-46](documentation/failures/F-46_pm7100-second-start.md)). The Beige G3 now reports itself as a Power Mac G3 (Gestalt 510).
- **Blue Box (classic 68K environment):** System 7.5.5-era programs are compared side by side with two native System 7.5.5 reference machines (DingusPPC Power Mac 7500 and QEMU Quadra 800). A crashing 68K program ends with the native "unexpectedly quit" alert, as on 7.5.5 ([F-24](documentation/failures/F-24_blue-box-68k-bus-error.md)). The seven programs of the comparison set — ClarisWorks, HyperCard, MacDraw Pro, Disinfectant, TattleTech, ResEdit and Lemmings — launch, work and quit on `pm7500` and `pmg3dt` with no task halts (2026-12-08); failures FBB-1 to FBB-24 are cleared ([failure ledger](documentation/failures/LEDGER.md)). Recent fixes: SimpleText opens its window, types, saves and quits; resource files keep their length and date; system calls that QuickTime installers make no longer end in a fatal error (2026-12-22); and three text and list calls give 68K programs the right values ([FBB-24](documentation/failures/FBB-24_struct-results-68k.md), 2026-12-23). Known differences remain: HyperCard's System menus are not in the images yet, and the QuickTime 2.5 installer starts but then stops with a "disk error" message.
- **Damaged files (2026-12-22):** damaged resource files, fonts and compressed resources are refused or ignored instead of bringing the system down ([F-35](documentation/failures/F-35_lang-resource-past-the-first-check.md) to [F-38](documentation/failures/F-38_compressed-resources-without-limits.md)).
- **Power management (2026-12-23, emulator only):** the display goes dark after 15 minutes and the hard disk stops after 30 minutes without use. The new "Energy" control panel changes these times, and the Finder's "Sleep" does it at once. This is a light sleep: everything else keeps running.
- **Sound and display (2026-12-23, emulator only):** the main volume and mute work on all three machines, the Beige G3 is no longer silent, and the Power Mac 7500 and the Beige G3 can play at 44.1 kHz. Programs share the sound output without crashing each other ([F-62](documentation/failures/F-62_shared-sound-output.md)). The new "Sounds & Monitors" control panel sets colors, resolution, volume and alert sound, and the display choice is kept over a restart. Since 2026-12-24 it also arranges two monitors (tried on the Power Mac 7500 only) and sets the sound input.
- **Movies and recording (2026-12-25, emulator only):** QuickTime plays movies on all three machines. Programs can record sound on the Power Mac 7500 and the Beige G3, also compressed (IMA 4:1); recording is not offered on the Power Mac 7100 yet. All three machines play the compressed sound.
- **Exchanging files (2026-12-25, emulator only):** programs that save by swapping two files no longer get the other file's old content ([F-76](documentation/failures/F-76_exchange-stale-cache.md)), and swapping large, fragmented files no longer damages the disk ([F-77](documentation/failures/F-77_exchange-overflow-extents.md)). A power cut during the swap can still damage it.
- **Control panels and the Apple menu (2026-12-24, emulator only):** folders, aliases, control panels and documents chosen in the Apple menu open ([F-70](documentation/failures/F-70_apple-menu-open-does-nothing.md)). Extensions Manager, Launcher and File Synchronization work. Mouse, General Controls, ColorSync, Date & Time, Keyboard and Memory work in part, with the missing parts greyed. "Appearance" chooses the theme for the next start, and "Map" shows and sets the location, but its list of cities does not work yet. Since batch 20 (2026-12-25) "Startup Disk", "Apple Menu Options", "Control Strip", "Easy Access", "Internet", "FontSync" and "QuickTime Settings" are wired; 16 panels are placeholders: they open and close, and do nothing else.
- **Shut Down and saving (2026-12-23):** Shut Down and Restart ask every open program to save first ([F-58](documentation/failures/F-58_shut-down-asks-to-save.md)). Cancel keeps the Mac on. When the Mac does shut down or restart, the start-up disk is marked as cleanly closed ([F-54](documentation/failures/F-54_unclean-mark-at-shut-down.md)). ResEdit asks before it saves changes ([F-66](documentation/failures/F-66_resources-map-changed.md)).
- **More RAM (2026-12-07):** the images boot with up to 1024 MB (Power Mac 7500/7200/8500 image) and 768 MB (Beige G3 image), the machines' maximums ([F-28](documentation/failures/F-28_pci-boot-above-340mb.md), [F-29](documentation/failures/F-29_pci-high-ram-lock-ids.md)).
- **More Power Mac models:** fourteen model setups of the 6100, 7100, 8100, 7200, 7500, 8500 and 9500 families, including the Performa 611x, boot to the Finder at their smallest and largest memory and report it exactly (2026-12-19). Known limitation: on a 6100 with two SIMM banks, a disk DMA transfer that crosses the banks aborts in the emulator, so the 6100/66 AV and DOS were verified at 32 MB.
- **USB storage:** a USB mass-storage volume on the emulated OHCI card opens, copies files and can be put away, on `pmg3dt` and `pm7500` (2026-12-19, again 2026-12-20). This is a demonstration: it works only with the project's emulated card, not with a real USB card. This older driver is not in the images. The redesigned driver family is, since batch 19, but it has not worked with a card yet ([roadmap](documentation/mvp/roadmap.md#beta-b4-hardware-systems)).

**The project's own code:**

- **C99 PowerPC 601 PEF toolchain:** `elf2pef`, now itself in C99 (CFM entry thunks, [ADR-0007](documentation/decisions/architecture-decision-records/ADR-0007-cfm-entry-thunks.md)), builds the project's PEF libraries, among them `68kExceptionVectors` (68K exception handlers for the Blue Box), `GestaltHardware`, a rebuilt `BlockStorageServer`, `B2S_Drivers`, `BSUSBMassStorage`, `LocalDiagnostics` and the power management libraries `PowerServer` and `Power`.
- **DingusPPC extensions** ([tools/scripts/dingusppc_copland.patch](tools/scripts/dingusppc_copland.patch)): Beige G3 boot fixes, a PCI OHCI USB controller, the Power Mac 7100 memory layout and interrupt mode, and a repair for a keyboard and mouse that stopped for good ([F-60](documentation/failures/F-60_lost-cuda-interrupt.md)).
- **ABI-shape stubs not yet live-replaced in NuKernel:** `PageAllocator`, `PoolAllocator`, `ServerMgr`, `ProcessServer`, `FrameBufferServer`, `DeviceManagerServer` and others remain freestanding C99 reconstructions pending live verification.

## Roadmap

Beta stages are named after regions of North Carolina; the four Gamma Dev stages after early synapsids, the animal line that led to the mammals. The full plan, with each stage's exit criteria, is in the [roadmap](documentation/mvp/roadmap.md).

| Stage | Codename | Focus | Status |
| --- | --- | --- | --- |
| Pre-Alpha | — | The repository, and a first standalone boot of D11E4 | Done, 2026-11-21 |
| Alpha | — | Tools that build the project's C99 code into Copland's PEF library format | Done, 2026-11-22 |
| Beta B1 | Tidewater | Starts up to the desktop without a debugger attached, and writes to its disk | Done, 2026-11-22 |
| Beta B2 | Outer Banks | Runs on four PowerPC processors (601, 604, 604e, 750); survives the first stress tests | Done, 2026-11-22 |
| Beta B2-S | — | The beige Power Mac G3; the first drivers written by the project (USB storage) | Done, 2026-11-30 |
| Beta B3 | Piedmont | System 7.5.5 programs run in the Blue Box as on a real Mac; the 15-stage stress suite | Done, 2026-12-08 |
| **Beta B4** | **Appalachia** | **More Power Mac models, memory isolation, endurance, power management, sound, plug-and-play and USB, QuickDraw GX, QuickDraw 3D and OpenDoc** | **In progress since 2026-12-08** |
| Mini-stage | The Fix-Up Edition | Fixing bugs, between Beta B4 and Gamma Dev | Planned |
| Gamma Dev | Dinocephalia, Gorgonopsia, Pelycosauria, Dimetrodon | Networking, a universal motherboard expert, PearPC, HFS+ and modern disk formats, a System Installer, Blue Box on demand, and supplied programs; ends with debugging and a full cleanup to shrink the system | Planned |
| Golden Master | — | The 1.0 release: seven closing gates | Planned |
| Release 2.0 | Williams | Preemptive multitasking for programs, Mac OS 8.5–9.2 features, Carbon, kernel hardening, New World Macs, more than one processor | Planned, after 1.0 |

### Beta B4 "Appalachia"

**Done so far:**
- Fourteen model setups, from the Power Macintosh 6100 to the 9500, start up to the Finder at their smallest and largest memory.
- The [Power Patcher](#download-the-power-patcher-preview) builds Copland disks for emulators and for BlueSCSI adapters. Since version 0.4 (2026-12-22) its disks hold Copland only and start by themselves.
- End-user disks run without a debugger attached. A crash is written to a crash log, and the "Power Debugger" panel controls the settings.
- A new whole-system test suite was designed. Its resource-file tests already run on every image update, and since 2026-12-22 they pass completely.
- Power management and sound output, the first two of four planned hardware systems, are in the images since 2026-12-23. They come with two new control panels, "Energy" and "Sounds & Monitors". They are tested in the emulator only.
- The Apple menu has a "Control Panels" entry that opens as a submenu of the panels, and every folder alias in it does the same; a long menu shows its scroll arrow in "Default Theme". The control panels "Appearance" and "Map" are new, and programs that record sound get a recording window (2026-12-24, emulator only).
- QuickTime plays movies, programs can record sound on the Power Mac 7500 and the Beige G3, and nine more control panels work fully or in part (2026-12-24, emulator only).
- The memory isolation tests ISO-1 to ISO-6 have a first version. They passed on the emulated Power Mac 7500 and Beige G3 (2026-12-23), on earlier disks than today's images; the Power Mac 7100 has not been run.
- Batch 19 (2026-12-25) adds USB driver files (nothing starts without an OpenHCI card), sound recording with IMA 4:1 compression, and repairs of two file-exchange faults: before it, a program that saved by swapping two files could show or store the other file's old content (F-76), and swapping large, fragmented files could damage the disk (F-77). A short power-cut window remains for F-77. Tested in the emulator only (gate: 255 jobs, 245 right at the first try; the other ten are explained in the development log).
- Batch 19 also repairs three display faults: a QuickDraw GX program no longer paints over a window in front of it ([F-72](documentation/failures/F-72_gx-stale-window-clip.md)), going back to 256 colors no longer scrambles the screen of the Power Mac 7100 ([F-74](documentation/failures/F-74_palettes-locked-color-table.md)), and a copied or home-made theme no longer leads to a gray screen at the start ([F-75](documentation/failures/F-75_component-table-moved.md), tried on test disks).
- Batch 20 (2026-12-25) adds RAM disks, a menu bar clock and Control Strip, recent items, folder protection and a paging file limit, and Theming Studio (in "Mac OS 8 Applications"); the system servers check requests before using them (F-73, verified live only in part), Shut Down no longer waits for our control panels (F-79) and a change of color depth no longer hangs the Mac (F-81). A change of resolution does not work fully. Tested in the emulator only (gate: 390 jobs, 380 right at the first try; the rest are explained in the development log).
- Failures are fixed in batches: F-30 to F-46, F-48 to F-72, F-74 to F-79, F-81 and FBB-12 to FBB-24 are cleared ([failure ledger](documentation/failures/LEDGER.md)). The latest batches, 16 to 20, went into the images on 2026-12-24 and 2026-12-25. The Power Patcher 0.4 download is older than batches 12 to 20, so its disks do not have these changes yet. F-73 is repaired, but verified live only in part. F-03 stays open: Copland does not start with 16 MB of memory, so 32 MB is the minimum. One older fault has no number yet: with a QuickDraw GX slide show running, changing the number of colors can stop with an error. It has been seen on all three machines.

**Still to do:**
- The rest of the four hardware systems, built like Copland's own driver families: plug-and-play (first steps done: the disk server handles a disk that is removed, tried with test devices only; devices that arrive on a USB card are untried) and a redesign of the USB support (a new driver family is in the images since batch 19; without a card it starts nothing, and it has not been tested with one) ([details](documentation/mvp/roadmap.md#beta-b4-hardware-systems)).
- Put two of the project's own libraries in the images: `PageAllocator` (memory) and `B2S_Drivers` (USB storage and other drivers).
- Finish the proof that the Blue Box and the native system cannot reach each other's memory: run the isolation tests ISO-1 to ISO-6 on the current images of all three machines ([design](documentation/testing/B4_Isolation_and_Soak_Design.md)).
- Fully protected memory, and hardened servers. The isolation tests show what has to be fixed.
- Build the rest of the whole-system test suite. Run 8-hour endurance tests on every machine.
- QuickDraw GX (D11E4 has it) and OpenDoc document containers (D11E4 has no OpenDoc; it is to be added as a part of the system). QuickDraw 3D and GX printing are to be tested and completed.
- Sound recording on the Power Mac 7100, and an About This Macintosh box that names the machine it runs on.
- TCP/IP networking over Ethernet on the Power Mac 7500 and 7100, with automatic addresses, name lookup and the TCP/IP panel.
- Document the developer templates (a control-panel program and a background helper) and grow them into the first part of an SDK.
- OpenCarbon Server, a compatibility layer for programs that need the Mac OS 8.5–9.2 Toolbox, as an **experimental** and optional feature. The full release comes in 2.0 "Williams".
- **Exit gate:** every Python tool in the repository replaced by C99 or POSIX shell, or removed ([ADR-0009](documentation/decisions/architecture-decision-records/ADR-0009-python-deprecation-and-native-tooling.md)).

### After Beta

**"The Fix-Up Edition":** a mini-stage for fixing bugs, between Beta B4 and Gamma Dev.

**Gamma Dev:**
- **GD1 "Dinocephalia": networking.** B4 starts the project's own TCP/IP on the Power Mac 7500 and 7100. GD1 adds an Ethernet driver for the Beige G3 and modern protocols (IPv6, TLS 1.3); every supported model is to have networking in 1.0.
- **GD1, 68K developer tools.** A C compiler for 68K code. The assembler part was finished in B4.
- **GD2 "Gorgonopsia", the universal motherboard expert.** One editable, project-written motherboard driver for many Power Mac models, starting with the beige G3.
- **GD2, PearPC.** Make Copland run on the PearPC emulator as well as DingusPPC.
- **GD2, HFS+ system volume and modern disk formats.** Start and run Copland from an HFS+ disk, and read (not write) the disk formats of current Windows, Mac and Linux systems. A [study](documentation/research/findings/Modern_File_Systems_Study_2026-12-21.md) and a [plan](documentation/research/findings/HFSPlus_System_Volume_Plan_2026-12-21.md) exist; the work in Copland itself has not started. For 1.0, HFS+ is to replace HFS as the system's disk format.
- **GD2, disk checker.** A program that checks and repairs disks.
- **GD3 "Pelycosauria"** ([details](documentation/mvp/roadmap.md#gamma-dev-stage)): a Blue Box that starts only when needed (and up to two side by side), servers that restart by themselves, an audio player, a picture viewer, a voice recorder and a text editor, an optional eMail and Web program, and the full SDK.
- **GD4 "Dimetrodon":** a System Installer modeled on Apple's, starting without extensions, built-in updates, and on-screen help (its texts written by a person).
- **Closing gate: debugging and a full cleanup of the code.** Gamma Dev ends with finding and fixing the defects that are left, and with a full cleanup of the code to make the system as small as possible. The target is a Power Mac with 16 MB of memory (32 MB, today's minimum, is acceptable if 16 MB proves unfeasible) and a hard disk of no more than 500 MB. Where a target cannot be met, the cleanup gets as close to it as it can ([details](documentation/mvp/roadmap.md#gamma-dev-closing-gate-cleanup-and-debugging)).

**Golden Master: the 1.0 release.** It is finished only when all seven closing gates pass: Copland runs on a real Power Macintosh, a System Installer, the final list of supported machines, the final Power Patcher, distribution rights, user documentation, and a release candidate tried by outside testers ([details](documentation/mvp/roadmap.md#golden-master-stage-closing-gates)).

**Release 2.0 "Williams", planned after 1.0:**
1. **GM-1: preemptive multitasking for applications.** Make the Toolbox safe to run in preemptive tasks.
2. **GM-2: Mac OS 8.5–9.2 features in the Blue Box,** rewritten clean-room: Appearance, Navigation Services, HFS Plus and the parts that D11E4's own QuickTime lacks. Together with GM-3 this is the full release of OpenCarbon Server, which is experimental in B4.
3. **GM-3: Carbon.** OpenCarbon, the clean-room Carbon library of OpenCarbon Server, so that Carbon programs for Mac OS 8.6–9 run. A proof of concept already runs StuffIt Expander 6 and DropStuff 6 ([details](documentation/research/findings/OpenCarbon_Proof_of_Concept_2026-12-18.md)).
4. **Also planned:** full kernel hardening, one window and event server for all Blue Boxes, full support for New World Macs, writing to modern disk formats, and more than one processor ([details](documentation/mvp/roadmap.md#release-20-williams)).

## Supported Host Platforms

| Platform | Host C99 Build & CTest | PPC601 PEF Cross-Build | Live DingusPPC Emulation | Guide |
| --- | --- | --- | --- | --- |
| **Fedora 45 (`x86_64`)** | **VERIFIED** (main development host) | **VERIFIED** (`powerpc64-linux-gnu-gcc -m32`) | **VERIFIED** | [Host Platforms: Fedora](documentation/platforms/host-platforms.md#fedora-45) |
| **Debian 12 (`x86_64`)** | **VERIFIED** (2026-11-22) | **VERIFIED** | **VERIFIED** | [Host Platforms: Debian](documentation/platforms/host-platforms.md#debian-12-and-ubuntu) |
| **Windows 11** | **VERIFIED in CI** (MSVC, Windows Server 2022 runner, every push); not yet run on a Windows 11 desktop | Under WSL 2 | Under WSL 2 (Ubuntu 24.04) | [Beta B3 Windows Setup Guide](documentation/platforms/Beta_B3_Windows_Setup_Guide.md) · [MSVC notes](documentation/platforms/host-platforms.md#windows-11) |

## Quick Start

```bash
make info     # Check installed CMake, GCC, the PowerPC cross-compiler and Python
make check    # Build host libraries, run CTest and unit tests, build the PEFs, lint, check docs
make debug    # Build the Debug configuration
make clean    # Remove build/ outputs
```

With your own ROMs and images in `assets/` (see the [build instructions](documentation/development/build-instructions.md)), the stress suite runs one machine at a time:

```bash
python3 tests/b3_stress_suite/run_cst.py --machine pm7500
```

## Documentation & Contribution

- **Documentation Index:** [documentation/README.md](documentation/README.md)
- **Architecture & ADRs:** [Architecture Overview](documentation/architecture/overview.md) | [ADRs](documentation/decisions/architecture-decision-records/README.md)
- **Roadmap & Progress:** [Roadmap](documentation/mvp/roadmap.md) | [Current Status](documentation/progress/current-status.md)
- **Contributing:** [CONTRIBUTING.md](CONTRIBUTING.md) | [AGENTS.md](AGENTS.md)

## License

The project's own code and documentation are released under the [MIT License](LICENSE). Third-party software the project builds on (for example the DingusPPC emulator, see [third_party/README.md](third_party/README.md)) keeps its own licence. In particular, [tools/scripts/dingusppc_copland.patch](tools/scripts/dingusppc_copland.patch) modifies DingusPPC and is therefore licensed under the GNU GPL v3.0, not MIT. The end-user patcher prototype in [tools/power-patcher](tools/power-patcher/README.md) links GNU libhfs and is therefore licensed under the GNU GPL v2.0 or later ([COPYING](tools/power-patcher/COPYING)), not MIT. Apple ROMs, Copland disk images and other Apple software are not part of this repository and are not covered by this licence.

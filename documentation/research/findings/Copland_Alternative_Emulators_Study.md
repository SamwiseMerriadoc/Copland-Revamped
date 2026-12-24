# Copland on Other Emulators — Study

**Document ID:** `COPLAND-B4-ALTEMU-STUDY`  
**Started:** 2026-12-17  
**Status:** COMPLETE, 2026-12-17. Owner decisions the same day: the §6.7 roadmap wording is approved and in the [roadmap](../../mvp/roadmap.md); MAME is not pursued. Added 2026-12-18 (owner OK): our image in the browser demo engine (§5.3).  
**Question:** can our Copland run on emulators other than our patched DingusPPC, and which second emulator should end users get? ([ADR-0001](../../decisions/architecture-decision-records/ADR-0001-emulator-selection.md) chose DingusPPC on paper; this study tests it.)

Evidence classes: `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`. This is research, not a failure series: no F-numbers.

## 1. Method

- **Same boot procedure for every build:** the interim play mode (`build/tools/host/copland_play`). It types the Open Firmware boot words over the serial socket (`pm7500`), the Gossamer shim (`pmg3dt`) or nothing (`pm7100`), then answers the debugger nub. Only the emulator binary changes between runs. It is swapped in through `COPLAND_REPO_ROOT`, pointing at a launch folder that is the repository in every way except that binary.
- **Images:** a fresh copy of each current golden (`pm7500` `02ecfbb1…`, Gossamer `fae4d579…`, `pm7100` `db42664a…`) in a scratch folder; goldens are never written. Least-modified image: `copland_b2_outer_banks.img` (`copland_standalone_v3.img` is no longer in `assets/disk-images/`).
- **Conditions:** 128 MB of RAM; private Xvfb display `:47`; memory gate (≥ 3 GB available, ≥ 1 GB swap free) and a `systemd-run` memory cap on every boot; one emulator at a time; a screenshot every 15 s.
- **Control:** every machine is also booted on our patched DingusPPC (`third_party/dingusppc`, `8dcac6f` plus our 27-file patch), with the same procedure.
- **Boot proof:** the desktop **and** the startup disk's `Mac OS Folder` showing Copland's own folders (`System Libraries`, `Server Libraries`, `Hardware Support`). Opened from the keyboard: type-select `c`, Command-O, type-select `mac os f`, Command-O, type-select `server`.
- Logs: `build/logs/altemu_<run>.log` (each ends `EXIT=`); screenshots: `build/altemu/runs/<run>/` (local).

## 2. DingusPPC without our patch

**Build:** mist64's `copland-boot` fork at `8dcac6f` (the base our patch applies to), cloned clean with its two submodules at the pinned commits (capstone `ab88926`, cubeb `f8633c0`); Release build, binary SHA-256 `7b8e3271…`. Log: `altemu_build_dingusppc_8dcac6f_20261217.log` (`EXIT=0`). Of the command-line options our tools use, only `--cpu-mhz` (our clock emulation) is missing; the play mode does not use it.

| Machine | Unmodified `8dcac6f` | Our patched build (control) | Class |
| --- | --- | --- | --- |
| `pm7500` (golden) | **Finder desktop by 30 s**; startup disk and `Mac OS Folder` open; `Hardware Support`, `Server Libraries`, `System Libraries`, `Optional System Libraries`, `Mac OS Loader` shown. Free space changed between sessions (114.9 → 115.2 MB used), so disk writes happen. Runs `135317`, `140737` (proof). | Desktop by 30 s (run `135034`), the same frame. | `VERIFIED` |
| `pmg3dt` (golden) | **Emulator aborts after 2.7 s,** while the Gossamer shim is being typed: `ScsiHD2,0: unhandled phase 2 in xfer_data()` (`scsiphysdevice.cpp:202`). Run `141024`. | Boots (B3 closure, CST on all current builds). | `VERIFIED` |
| `pm7100` (golden) | **Black screen for 180 s.** The ROM stops about 0.3 s after power-on, right after `AMIC Sound In Ctrl updated, val=4`; no error. Run `141119`. | Desktop by 30 s (run `141433`). | `VERIFIED` (the stop); cause `HYPOTHESIS` (below) |
| `pm7500`, B2 "Outer Banks" image | Stops at "Microkernel initialization starting…", ~4,100 "No kernel stacks available!" debugger messages in 180 s. Run `141738`. | **The same stop** (run `142048`). | `VERIFIED`: an image limit, not an emulator one |

**What this means so far:**
- On the `pm7500`, our golden boots into the Finder without any of our emulator changes (`VERIFIED`). The goldens' own fixes, plus the host-side play tool (boot words and debugger-nub responder), are enough. An unmodified-DingusPPC user still needs those two host-side pieces; that is the debugger-free work (Study C, task 3.2).
- The Beige G3 needs our SCSI transfer changes (`STRONGLY SUPPORTED`: the abort names the transfer path our patch changes in `scsiphysdevice.cpp`/`scsibusctrl.cpp`, the F-16…F-18 fixes).
- The 7100 needs at least one of our changes to `amic.cpp`, `hmc.cpp` or `machinepdm.cpp` (`HYPOTHESIS`: RAM-bank layout or AMIC interrupt handling; the 400 "unmapped physical memory" warnings near `0x06FFFFF8` point at RAM sizing).
- The B2 image does not boot with this procedure on either build, so the "least-modified image" comparison favours the goldens.

### 2.1 Upstream `dingusdev/dingusppc`

**Build:** `master` at `82aa59b` (2026-12-06, "Version Prep - 1.05"), same submodule commits; log `altemu_build_dingusppc_upstream_20261217.log` (`EXIT=0`). mist64's `copland-boot` fork and upstream split at `453f2a4`: mist64 added 11 commits, upstream 81 since.

| Build | `pm7500` result | Class |
| --- | --- | --- |
| Upstream as is | Open Firmware's `0 > ` prompt never reaches the serial line; black screen; the play tool stops after 12 s (runs `143251`; `pmg3dt` the same, `143403`; `pm7100` black screen as on mist64). | `VERIFIED` |
| + mist64 `913488a` "soundserver: drain the sound DMA when the output stream cannot be opened" (hand-ported: upstream's timer API changed) | Firmware, microkernel, disk mount and System libraries pass; stops at "ADB device @ D = 3-01" for 120 s (run `143820`). | `VERIFIED` |
| + bandit `45bcc5c` + MACE `debe57b` + DBDMA `22ecf42` (with the sound port) | **Finder desktop; boot proof passed** (Mac OS Folder, Server/System Libraries); repeated (runs `153324`, then `153759`). | `VERIFIED` |
| Leave out bandit | Stops after "ADB device @ 2 = 2-02" (run `152328`). | `VERIFIED` |
| Leave out DBDMA | The emulator closes during Ethernet (MACE) set-up, ~10 s (run `152138`). | `VERIFIED` |
| Leave out MACE | Stops at "ADB device @ D = 3-01" (run `153555`). | `VERIFIED` |

- **The visible stop is not where the fault is:** "ADB device …" is only the last line the boot prints; the next drivers (Ethernet, PCI) are what wait. The MACE commit clears the chip's address-change bit, which Copland's Ethernet driver waits on.
- **The sound fix is likely needed only on hosts without an audio back end** for the emulator (this machine has none: "Could not initialize Cubeb library"). With a working audio output upstream's own fallback may be enough (`HYPOTHESIS`, not tested here).
- **So upstream DingusPPC 1.05 needs three small mist64 commits, plus the sound fix on silent hosts, to boot our `pm7500` golden** (`VERIFIED`). All four are generic emulator fixes, already public in mist64's fork; none is Copland-specific. None of our own 27 files is needed on the `pm7500`.

### 2.2 Which of our patch files each machine needs

On mist64 `8dcac6f` plus a subset of our patch; Beige G3 tested with the CST harness (CST-03 only, 128 MB), because the play tool's Gossamer shim typing stalls the serial line under this set-up even with our full build (run `154329`, 8 "send blocked > 5 s"). The harness with our full build: CST-03 PASS (`altemu_cst03_control_ours_pmg3dt_*`).

| Machine | Our files applied | Result | Class |
| --- | --- | --- | --- |
| `pmg3dt` | none | Emulator aborts (SCSI `xfer_data` phase 2); harness connection reset (log `altemu_cst03_unmod_pmg3dt_*`) | `VERIFIED` |
| `pmg3dt` | SCSI group (`mesh.cpp`, `scsi.h`, `scsibus.cpp`, `scsibusctrl.cpp/.h`, `scsihd.cpp`, `scsiphysdevice.cpp`, `blockstoragedevice.cpp`) + `atirage.cpp` | **CST-03 PASS** | `VERIFIED` |
| `pmg3dt` | SCSI group only (no `atirage.cpp`) | Boots, then loops on allocator asserts (`PageAllocator.c:245`, `SmallBlockAllocator.c:456`) and unmapped-memory exceptions in task `CAcl`; no CST result in 600 s (`EXIT=124`, log `altemu_cst03_g3_scsi_pmg3dt_*`) | `VERIFIED` |

| `pm7100` | none (harness control with our full build: CST-03 PASS) | ROM stalls at 0.3 s, as in play mode | `VERIFIED` |
| `pm7100` | `amic.cpp/.h`, `hmc.cpp/.h`, `machinepdm.cpp`, `hwinterrupt.h` | The same ROM stall, right after `AMIC Sound In Ctrl updated, val=4`; no result in 600 s (`EXIT=124`) | `VERIFIED` |

| `pm7100` | `soundserver_cubeb.cpp` only | The ROM stall is gone: Copland starts within 15 s of the boot words, then stops on `Unhandled task exception at 0xC02784C4, task 'strt', kUnmappedMemoryException`; no result in 600 s (`EXIT=124`, run `161445`) | `VERIFIED` |
| `pm7100` | `soundserver_cubeb.cpp` + `amic.cpp/.h`, `hmc.cpp/.h`, `machinepdm.cpp`, `hwinterrupt.h` | **CST-03 PASS** (run `162506`) | `VERIFIED` |

**Cause of the 7100 ROM stall (`STRONGLY SUPPORTED`: the code, and the stall disappears with this one change):** with no host audio, the sound server's fallback timer drains the guest's sound DMA in a `while(1)` loop. The 7100's AMIC sound DMA always reports more data, so the loop never ends and the emulator stops. Our one-line change (`soundserver_cubeb.cpp`) limits each 10 ms tick to two chunks. Like upstream's sound issue on the `pm7500`, this would only bite on hosts without an audio back end.

The `strt` fault that follows fits our memory-controller change: at 128 MB the stock RAM layout makes the 7100 ROM build an overlapping bank table, and Copland faults on the aliased addresses (comment in our `hmc.cpp`; `STRONGLY SUPPORTED`).

**Summary: what each machine needs beyond stock DingusPPC (`VERIFIED` unless marked)**

| Machine | Needs |
| --- | --- |
| `pm7500` | Upstream 1.05 + mist64's bandit, MACE and DBDMA commits (+ the sound-drain fix on hosts without audio). None of our files. |
| `pmg3dt` | mist64 base + our SCSI group (8 files) + `atirage.cpp`. |
| `pm7100` | mist64 base + our `soundserver_cubeb.cpp` (on hosts without audio) + `amic`, `hmc`, `machinepdm`. |

Not narrowed further (optional): which files inside the SCSI group, and whether `amic` is needed beside `hmc`/`machinepdm` on the 7100. These subsets are the smallest each machine needs. They cannot simply be offered upstream: see §5.4.

### 2.3 Idle and file copy on the unmodified `pm7500`

- **First attempt (run `162624`, 660 s):** Command-D on "System Log File" brought up Copland's alert *The file "System Log File" couldn't be read, because you do not have enough access privileges*. The system log keeps that file open, so this is Copland protecting an open file, not an emulator fault (`STRONGLY SUPPORTED`). The emulator kept running and drawing the alert for the whole 11 minutes, but the open alert blocked the final responsiveness check.
- **Second attempt (run `163751`, 660 s):** Command-D on the folder "Mac OS 8 Applications" made "Mac OS 8 Applications copy": the window went from 4 to 5 items, used space from 114.9 to 119 MB, free space from 140.9 to 136.9 MB (`VERIFIED`, screenshots `a_disk_before`, `b_after_duplicate`). After 8 idle minutes the Finder still took keystrokes: they went into the copy's name, which was still open for editing after the duplicate (`c_after_idle_typeselect`; scratch image only). No debugger events in 11 minutes.

**DingusPPC conclusion.** Our `pm7500` golden runs on DingusPPC without our patch: boot, Finder, a multi-file copy and 11 minutes of uptime (`VERIFIED`). On upstream 1.05 it needs three small, generic mist64 fixes (and a sound-drain fix on silent hosts). The Beige G3 and 7100 need some of our own emulator changes (§2.2), which upstream will not take as written (§5.4). For end users, the remaining dependency is host-side: the boot words and the debugger-nub responder, which the debugger-free work (Study C, task 3.2) removes.

## 3. QEMU (upstream 11.2.0)

**Build:** release tag `v11.2.0` (2026-12-16, `8850456`), `ppc-softmmu`, built on the host without `sudo`; SDL yes, user-mode networking (`slirp`) no (library not installed). Log `altemu_build_qemu_11.2.0_20261217.log` (`EXIT=0`). Runner `build/altemu/run_qemu.sh` (memory gate, scratch copy, serial log, a monitor screendump every 15 s). The Beige G3 golden (`fae4d579…`) was attached as the IDE disk; QEMU's Power Mac machines have no SCSI controller that Copland knows.

| Test | Result | Class |
| --- | --- | --- |
| Machines available | Only `g3beige` (Heathrow, old world) and `mac99` (new world). **No 7100, 7500, 8500 or 9500 model**, so two of our three machines cannot be tried at all. | `VERIFIED` (`-machine help`) |
| `g3beige` + OpenBIOS (default) | OpenBIOS looks for a new-world boot file (`Trying hd:,\\:tbxi…`), finds none, prints "No valid state has been set by load or init-program" and stops at its `0 >` prompt (run `165407`). | `VERIFIED` |
| `g3beige` + OpenBIOS, `boot-device=hd:2` (Apple's `2ldr` partition) | "Not a bootable ELF image"; the CPU then executes garbage in the data-exception vector (`0x318`) and loops on the program-exception vector `0x700` (runs `165600`, `165717` with `-d int`). Copland's loader never runs to completion. Why the low vectors are invalid: `HYPOTHESIS` (Apple's `2ldr` is Forth plus code written for Apple's Open Firmware). | `VERIFIED` (the stop) |
| `g3beige` + the real Beige G3 ROM (`79D68D63`, `-bios`) | No display ("Guest has not initialized the display"), no serial output. QEMU logs Cuda commands it does not implement (`0x22`, `0x25`, `0x26`), then data-access faults in the ROM; after 75 s the CPU loops in the ROM's own program-exception handler at `0xfff00718` (runs `165817`, `…_firstexc_…`, `…_loop_…`). The ROM uses the Cuda's I2C path during start-up on DingusPPC, so missing Cuda I2C is the likely first blocker (`HYPOTHESIS`). | `VERIFIED` (the stop) |
| `mac99` + OpenBIOS | The same as `g3beige`: no `tbxi` boot file, `0 >` prompt (run `170102`). Copland D11E4 predates new-world machines. | `VERIFIED` |
| Disk | QEMU offers IDE (Heathrow ATA, CMD646) and PC SCSI cards; no MESH or 53C94. The golden contains no ATA driver (no "ATA Manager", "ATADriver", "ATA Family" in the image; MESH and SCSI Family names are there). In November the project's own IDE boot attempt on DingusPPC also failed in Open Firmware (`can't OPEN: ide0/disk@0:2`; [Beta master document, §12.2](Copland_Beta_Master_Document_v2.5_Outer_Banks_WIP.md)). | `STRONGLY SUPPORTED` (name search) |
| Network | The goldens hold Apple's on-board Ethernet driver (`EthernetPCIBuiltIn`) and MACE names only. None of QEMU's cards (`e1000` family, `ne2k_pci`, `pcnet`, `rtl8139`, `sungem`, `tulip`, `virtio-net`, `vmxnet3`) is named in the images, and QEMU emulates neither MACE nor BMac. | `STRONGLY SUPPORTED` (name search) |

**QEMU conclusion.** Upstream QEMU cannot run our Copland: it has no old-world PCI Power Mac model of the kind Copland was built for, OpenBIOS cannot run Apple's boot path, and the real Beige G3 ROM stops early on QEMU's `g3beige`. ADR-0001's paper judgement against QEMU holds on evidence.

**What it would take (estimate, `HYPOTHESIS`):** a new QEMU machine model for an old-world PCI Power Mac (Bandit, Grand Central, MESH and/or 53C94, Cuda with I2C, a display Copland drives), able to run the real ROM, plus the same host-side boot words and nub responder we use on DingusPPC. That is emulator development of several weeks to months, not a configuration change. Any QEMU build that runs Copland today must carry such a model; it is not upstream QEMU.

## 4. SheepShaver (macemu `734d56f`)

**Build:** `kanjitalk755/macemu` at `734d56f` (2026-12-14), SheepShaver 2.5, built in a `fedora:45` user container (no `sudo`), SDL video, no JIT. The default "real" addressing needs `vm.mmap_min_addr` = 0 (this host: 65536, and changing it needs `sudo`): that build stops with "Cannot map Low Memory Globals: Operation not permitted". Rebuilt with `--enable-addressing=direct` (log `altemu_build_sheepshaver_20261217.log`, `EXIT=0`). Run on the private Xvfb display; runner `build/altemu/run_sheep.sh`.

| Test | Result | Class |
| --- | --- | --- |
| 7500 ROM (`9630C68B`), no disk (control) | Grey desktop with the blinking "no startup disk" floppy: the ROM runs (run `171238`) | `VERIFIED` |
| 7500 ROM + `pm7500` golden, 128 MB | Plain grey screen from 5 s to 90 s, identical frames; no floppy, no Happy Mac, no message (run `171308`) | `VERIFIED` |

**Why it stops:** SheepShaver starts a disk the classic way: boot blocks, then the System file of the blessed folder. Our disk has classic boot blocks naming `System`, and the blessed folder is Mac OS Folder (directory 16) (`VERIFIED`, disk contents). That is a real Copland start path: the 7100, which has no Open Firmware, starts Copland this way (boot blocks → `System` → `Mac OS Loader` → microkernel), though only after the 7100 builder's changes, including a boot-block patch (`build/pm7100_tools/build_pm7100.sh` steps 2–4). On SheepShaver the unpatched `pm7500` golden shows nothing after the ROM; where exactly it stops is `UNKNOWN` (SheepShaver prints no trace). Beyond the loader, SheepShaver could not carry Copland anyway: it does not emulate the hardware, but patches the ROM's own nanokernel start-up (`patch_nanokernel_boot`) and supplies its own `.Sony`, `.Disk` and `.AppleCD` drivers (`rom_patches.cpp`; `VERIFIED` in the source), while Copland's microkernel replaces the nanokernel and drives the Bandit, Grand Central and SCSI chips itself (`STRONGLY SUPPORTED`). SheepShaver also has no ROM type for the 7100's PDM ROM (its list: TNT, Alchemy, Zanzibar, Gazelle, Gossamer, New World; `VERIFIED`).

**SheepShaver conclusion.** SheepShaver cannot run Copland, by design rather than by a missing feature: it is an emulator at the level of the classic Mac OS, not of the hardware (`STRONGLY SUPPORTED`). No further attempts planned.

## 5. Other emulators

### 5.1 PearPC (`2e27a1f`, 2026-07-27)

**Build:** `sebastianbiallas/pearpc` in a `fedora:45` user container, X11 interface (its SDL interface now needs SDL3, which Fedora 45 does not package), `bison` as `yacc`; log `altemu_build_pearpc_20261217.log` (`EXIT=0`). PearPC has its own built-in firmware and cannot use an Apple ROM. It emulates a G3/G4 Mac with IDE (CMD646), 3Com 3c90x and Realtek 8139 network cards, USB and its own video driver.

| Test | Result | Class |
| --- | --- | --- |
| `pm7500` golden as IDE disk | Refused: "invalid format (filesize isn't a multiple of 516096)"; PearPC wants whole 16 × 63-sector cylinders (run `172102`) | `VERIFIED` |
| Same, scratch copy padded with zeros to 521 cylinders | The firmware reads our partition map and offers two bootable partitions: `MacOSPrep` and `Copland HD` (run `172102`, attempt 2) | `VERIFIED` |
| Boot `MacOSPrep` (Apple's `2ldr`) | PearPC loads the 4,637-byte loader at `0x100000` and runs it. The loader hands Apple's Forth boot script (4,505 bytes) to the firmware's `interpret` call, and PearPC stops: "unknown interpret size 4505" (run `172232`) | `VERIFIED` |
| Boot `Copland HD` | "couldn't find a Startup File in the Startup Folder", "can't open boot file": no `tbxi` file (run `172241`) | `VERIFIED` |

**Why:** PearPC's `interpret` recognises only a fixed list of Forth strings by their length (39, 47, 75, 81, 593, 648, 1644, 1967, 1972 bytes and a few more): the ones Mac OS X's BootX and Linux's yaboot send (`src/io/prom/promosi.cc`; `VERIFIED`). It has no Forth interpreter for Apple's 1996 script, and none of the hardware Copland has drivers for (no MESH or 53C94, no MACE, no Bandit or Grand Central; `VERIFIED` in the source). **Not runnable; adding it would mean a Forth interpreter plus old-world hardware models: months (`HYPOTHESIS`).**

**Re-checked 2026-12-20 (owner's question: could PearPC widen what we can work on or check?).**
- **Upstream:** unchanged since the build above (`2e27a1f`, 2026-07-27; GPL-2.0) (`VERIFIED`, GitHub API).
- **What it offers that DingusPPC lacks:**
  - a G4 CPU with AltiVec (`src/cpu/*/ppc_vec.cc`);
  - a `mac-io` interrupt controller with two register banks, like the Beige G3's Heathrow (`src/io/pic`);
  - PCI network cards (3c90x, RTL8139) with host networking (`VERIFIED`, source tree).
- **None of these can be reached from Copland.**
  - The boot stops at Apple's Forth script (above), and PearPC cannot use an Apple ROM, which the Blue Box needs (F-20).
  - D11E4 has no driver for its CMD646 IDE disk, its USB, its network cards or its PCI bridge. [The universal motherboard expert study](Universal_Motherboard_Expert_Feasibility_2026-12-20.md) §5.5 lists the same hard limits.
  - As a CPU reference for DingusPPC, the QEMU build in §3 is the stronger second opinion.
- **Owner, 2026-12-20:** PearPC compatibility is added to Gamma Dev GD1 ([roadmap](../../mvp/roadmap.md#gamma-dev-stage)).
- **Verdict:** it adds nothing we can work on or check today. It would matter only as a host for a project-written Forth interpreter, IDE store and bridge plug-in: the months of work its row in the summary table gives (`STRONGLY SUPPORTED`).

### 5.2 MAME (0.289)

**Build:** Fedora 45's `mame-0.289` package in a saved user container (`localhost/altemu-mame:0.289`); log `altemu_build_mame_0.289_20261217.log`. MAME 0.289 has four PowerPC Macs: `pmac6100` (Power Mac 6100/60, `apple/macpdm.cpp`), `pwrmacg3` (Beige G3, `apple/powermacg3.cpp`), `imac` (iMac G3) and `pippin`. All are marked **preliminary** (not working) (`VERIFIED`, `-listxml`).

| Machine | Finding | Class |
| --- | --- | --- |
| `pwrmacg3` | Our Beige G3 ROM matches MAME's checksum (CRC `74a3badf`), but the machine has **no hard-disk device**: no MESH, no ATA disk, only the floppy. Copland cannot be attached. | `VERIFIED` |
| `pmac6100` | 53C94 SCSI bus with hard-disk slots; our 1994 6100/7100/8100 ROM (`9FEB69B3`, CRC `a43fadbc`) matches. Our 7100 machine uses the newer 7100 ROM (`9B7A3AAD`), which MAME does not list. | `VERIFIED` |
| `pmac6100`, no disk (control) | Does not start: "Required files are missing". MAME emulates the Cuda chip at the microcontroller level and needs its own firmware dumps (`341s0060.bin`, `341s0417.bin`, `341s0788.bin`, `341s0789.bin`, `cuda_nvram.bin`; run `172531`). None is in our ROM collection. | `VERIFIED` |

**Not tested further:** the Cuda firmware would have to be downloaded from a third-party ROM source, and both machines are marked not working in MAME itself, so the chance of reaching Copland's desktop is low (`HYPOTHESIS`). **Owner decision, 2026-12-17: MAME is not pursued.**

### 5.3 The browser Copland demo

Michael Steil (mist64) published a browser demo in September 2026: his DingusPPC fork, compiled to WebAssembly, runs his own D11E4 image on his website ([pagetable.com/300](https://www.pagetable.com/300)). Press reports say it took 11 patches ([MacRumors](https://macrumors.com/2026/09/23/apple-copland-os-demo), [The Register](https://www.theregister.com/a/5299201)). His page links the 11 patches to the `copland-boot` branch tested in §2, and the browser changes to a separate `wasm-port` branch (`VERIFIED`, read on the page). Infinite Mac (`mihaip/infinite-mac`, `main` at `d7bb257`) has no Copland disk or machine definition (`VERIFIED`).

**What the demo is (`VERIFIED`, read in its `copland.js` and `worker.js`):**
- **Machine:** a Power Mac 7500 (`pm7500`, 32 MB by default) with a 7500 ROM, the same model as our `pm7500` golden.
- **No typed boot words:** it loads its own Open Firmware NVRAM file (`nvram_ofpt4177.bin`, 8,209 bytes).
- **No external nub responder:** its worker answers the debugger nub itself. An assert waits for the "Continue" button.
- **Reads only:** it fetches the ROM, NVRAM and disk it is given with GET or HEAD requests and sends nothing back. Disk writes stay in browser memory.

**Our image in the demo engine (2026-12-18, owner OK).** The page accepts `disk=`, `rom=` and `ram=` settings, but the browser used refused to let the public page read a file served from this machine (`ERR_BLOCKED_BY_CLIENT`); that block was left in place. Instead, with the owner's OK, the demo's five engine files (`copland.js`, `worker.js`, `dingusppc.js`, `dingusppc.wasm`, the NVRAM file; about 1.5 MB) were downloaded and served from 127.0.0.1, together with our 7500 ROM (`9630C68B`) and a gzip copy of the `pm7500` golden (`02ecfbb1`). Nothing went to the demo's site. The engine files and the captures stay in `build/` and are not committed.

| RAM | Result | Class |
| --- | --- | --- |
| 128 MB (our play-mode default) | Stops before the first screen: `Aborted(OOM)`, the WebAssembly memory cannot grow (the 256 MB disk is held in memory too). | `VERIFIED` |
| 32 MB (the demo's default) | "Loading from part# 3 Mac OS Loader", then the Finder within about 50 s of the page loading: PDDMaker GX, Copland HD and the Trash on our desktop. Copland HD opens (4 items, 114.9 MB used). Mac OS Folder shows System Libraries, Server Libraries and Hardware Support. 215 s after the page loaded: no assert, no debugger halt, no abort; 96 MB of WebAssembly memory. | `VERIFIED` |

- **Keyboard in this test:** keys reached the guest, but the host's Meta key did not arrive as the Mac's Command key in the browser used, so Command-O was sent through the page's own key-input functions (the ones its self-test uses). A person clicks the screen to give the machine the keyboard and mouse.
- **Not tested:** 64 MB; programs; the "Continue" path after an assert. The demo has no other machine.
- **Conclusion:** our `pm7500` golden runs unchanged in the public browser engine at 32 MB, with no boot words and no nub responder of ours: the demo's NVRAM file and worker supply both. It is not a way to ship Copland: the page needs an Apple ROM and our image, which we never publish (`AGENTS.md` rule 3).

### 5.4 Upstreaming our DingusPPC changes

DingusPPC's [`CONTRIBUTING.md`](https://github.com/dingusdev/dingusppc/blob/master/CONTRIBUTING.md) asks contributors not to use AI to make contributions, nor to write up issues or pull requests, citing authorship and licensing (`VERIFIED`, read 2026-12-17). Our emulator patch was written with AI, and the press reports the same for mist64's 11 patches. So neither can go upstream as written: a person would have to re-derive the fixes. Until then, end users of DingusPPC need our patched build (the `pm7500` excepted, §2).

### 5.5 Mac-on-Linux

Mac-on-Linux runs the Mac OS natively on a PowerPC Linux host: it needs a PowerPC computer. **Not possible on this x86-64 host.**

## 6. Networking scoping (Golden Master first leg)

Owner decision of 2026-12-14: networking moves from "after the Golden Master" (inside [LT-2](../../mvp/roadmap.md)) to a scoped target for the first leg of the Golden Master stage. This section is scoping only: read-only checks of scratch copies and a static link test. No guest was networked, and no guest reached the internet.

> **Changed on 2026-12-23 (owner):** 1.0 gets the project's own TCP/IP, with support for modern protocols, in Gamma Dev's GD1 (the "first leg" of this section). So §6.6 (no Apple files at all) is now the plan, and the user-supplied TCP/IP of §6.2 and of row 3 in §6.7 is not. The emulator path (§6.3, §6.4) is still needed. Current text: [roadmap](../../mvp/roadmap.md#gamma-dev-stage).

### 6.1 What our images have

On the `pm7500` golden (`VERIFIED`, scratch copy):

- **Open Transport and AppleTalk:** `System Libraries:OpenTransportLib` holds Open Transport's fragments (`OTKernelLib` 473 exports, `OTKernelUtilLib` 95, `OTClientLib` 84, `OTUtilityLib` 91, `OTConfigLib` 27, `OTGlobalLib` 4), plus `OpenTptAppleTalkLib`, `StartupOpenTptATBC`, AppleTalk Setup and the Chooser.
- **Ethernet:** Apple's "Grand Central/Mace Ethernet DLPI driver" (`Hardware Support:EthernetPCIBuiltIn`).
- **Printing:** LaserWriter GX and PrinterShare GX.
- **Missing:** TCP/IP (no `OTInetClientLib` or `OTInetLib`, no MacTCP), an AppleShare client, File Sharing, and any BMac driver.

### 6.2 Question 1: Apple's TCP/IP, supplied by the user

**Source tested:** the Open Transport TCP/IP on the owner's 7.5.5 reference install, files dated 1996-10-01 (`OpenTptInternetLib`, 246,462 bytes, plus the TCP/IP control panel). Apple's files are never shipped: users would install their own copy, as with the ROMs.

**Static link test:** every member of `OpenTptInternetLib`'s `cfrg` was checked against all 668 fragments on the golden (scratch helper; nothing installed).

| Member | What it is | Imports resolved on D11E4 |
| --- | --- | --- |
| `OTModl$ip`, `$tcp`, `$udp`, `$arp`, `$rawip`, `$dnr` (+ the `…m` variants) | The protocol modules | All: 157/157 from `OTKernelLib`, 12/12 from `OTKernelUtilLib` |
| `OTInetClientLib` | The API programs call (`OTInetStringToAddress`, …; 12 exports) | All |
| `OTInetControllerLib` | Reads the TCP/IP settings and brings the interface up | **No:** 10 of 22 from `OTNtvUtilLib` missing (`OTCfig…` configuration calls) and 15 of 27 from `OTNativeClientLib` missing (`OTSM…` state-machine calls and others) |

**Reading.** Apple's TCP/IP protocol modules would link into D11E4's own Open Transport (`VERIFIED` at link level; whether they then run is `HYPOTHESIS`). The configuration controller would not link, so TCP/IP could not be configured as shipped (`STRONGLY SUPPORTED`). There are two ways forward: a small clean-room shim exporting the 25 missing calls, or the controller of a later Open Transport release (1.1.2, 1.2, 1.3), checked the same way once a user copy is available. Not yet known: where D11E4's Code Fragment Manager looks for added libraries, and whether the classic TCP/IP control panel runs in the Blue Box (`UNKNOWN`).

### 6.3 Question 2: the Ethernet driver path

| Machine / emulator | Hardware | Driver in our image | Emulator side |
| --- | --- | --- | --- |
| DingusPPC `pm7500` | MACE behind Grand Central | **Yes:** Apple's Grand Central/MACE driver (`VERIFIED`, its strings) | Grand Central wires the Ethernet transmit and receive DMA channels to the MACE (`grandcentral.cpp`), but `mace.cpp` (149 lines; upstream 146) has no frame path and no host link (`VERIFIED`) |
| DingusPPC `pmg3dt` | BMac behind Heathrow | **No** (no BMac name in the image) | `bigmac.cpp` (592 lines) is register-level only (`VERIFIED`) |
| DingusPPC `pm7100` | MACE behind AMIC | `UNKNOWN` | `UNKNOWN` |
| QEMU | `e1000`, `ne2k_pci`, `pcnet`, `rtl8139`, `sungem`, `tulip`, `virtio-net`, … | None (§3) | Working host links |

Our `B2S_Drivers` MACE code (`source/copland/drivers/b2s_drivers.c`) is a host-tested skeleton (a frame ring and an address filter). The `pm7500` does not need it, because Apple's driver is in the image.

### 6.4 Question 3: a DingusPPC network back end

- **MACE frame path in `mace.cpp`:**
  - transmit: take frames from the transmit DMA channel, set the transmit status, raise the interrupt;
  - receive: filter host frames by address, deliver them with their status bytes through the receive DMA channel, raise the interrupt;
  - the FIFO, status and interrupt registers Apple's driver polls.
- **Host link, one of:**
  - **libslirp:** user mode, no root; built-in DHCP and DNS, and a restricted mode with no outside access. Carries IP only, so TCP/IP but not AppleTalk. Packaged for Linux and Windows (MSYS2); not installed on this host.
  - **tap:** raw Ethernet including AppleTalk, but needs root to set up, so it is unfriendly for end users.
  - **A UDP socket link between emulator instances:** raw frames without root, so AppleTalk between two emulated Macs.
- **Estimate (`HYPOTHESIS`):** about 400–800 lines for the MACE path and 200–400 for a libslirp link, so 2–4 weeks for the `pm7500`. BMac for the Beige G3 is the same again, plus a driver Copland lacks.
- **Upstream:** DingusPPC does not accept AI-made code (§5.4), so this would stay in our patch unless a person rewrites it.

### 6.5 Question 4: AppleTalk first?

- **Guest side:** cheaper than TCP/IP, since AppleTalk, the Chooser and LaserWriter GX are already in the image.
- **But no file sharing:** without an AppleShare client or File Sharing, two Coplands cannot share files as the golden stands (`VERIFIED` by name). Printing over AppleTalk to a LaserWriter is possible in principle.
- **Host side:** not cheaper. libslirp carries no AppleTalk, so AppleTalk needs tap (root) or an emulator-to-emulator socket link. Two emulators at once also breaks the one-emulator-at-a-time memory rule, so testing it needs the owner's OK.
- **Conclusion:** AppleTalk is a weaker first milestone than it looked. TCP/IP over libslirp is easier for users (`STRONGLY SUPPORTED`).

### 6.6 Question 5: no Apple files at all

- **What a minimal clean-room stack for one browser needs:**
  - IP, ICMP and ARP;
  - UDP and TCP;
  - DNS (libslirp provides a DNS proxy, and its fixed `10.0.2.x` addresses can stand in for DHCP);
  - the 12-call `OTInetClientLib` API that programs use.
- **How:** written as Open Transport STREAMS modules in C99.
- **Size:** TCP is most of the work, so months (`HYPOTHESIS`: 3–6). This stays in LT-2.
- **What can come forward into the Golden Master's first leg:** the 25-call shim from §6.2 (days to two weeks) and a link checker as a project tool (C99, per ADR-0009).

### 6.7 Question 6: proposed scope for the first leg of the Golden Master stage

| # | Deliverable | Estimate (`HYPOTHESIS`) |
| --- | --- | --- |
| 1 | A link checker (C99): would a user-supplied library link on D11E4? | 2–3 days |
| 2 | DingusPPC: MACE frame path and a libslirp host link in restricted mode (no outside access), `pm7500` | 2–4 weeks |
| 3 | User-supplied Open Transport TCP/IP: install procedure on a scratch image, the 25-call shim, the TCP/IP control panel, `ping` and DNS against libslirp's own services | 2–4 weeks |
| 4 | A browser fetching a page from a web server on the host, through libslirp, still with no internet | 1 week |
| 5 | Later: AppleTalk printing over a socket link; BMac and a driver for the Beige G3; the 7100 | Open |

**Total for items 1–4:** about 6–10 weeks.

**Risks:**
- Open Transport differences beyond the link level, since the 1996 modules were built for Open Transport 1.1.1.
- The classic TCP/IP control panel in the Blue Box.
- Getting libslirp into the Windows build.
- Upstream will not take AI-made emulator code.
- Real internet access for a guest needs the owner's OK each time.
- Apple's files are never shipped.

**Roadmap wording (approved by the owner on 2026-12-17; now in [`roadmap.md`](../../mvp/roadmap.md), "Golden Master stage"):**

> **GM first leg: networking (scoped 2026-12-17).** TCP/IP on the Power Mac 7500 model: a DingusPPC MACE packet path with a user-mode (libslirp) host link, and Open Transport TCP/IP from the user's own Mac OS 7.5.x or later install (never shipped), with a clean-room shim for the configuration calls D11E4 lacks. AppleTalk printing, the Beige G3 (BMac) and the 7100 are stretch goals. A clean-room TCP/IP stack stays in LT-2.

## 7. Recommendation

| Emulator | Furthest stage reached | Blocker | What it would take | Effort (`HYPOTHESIS`) |
| --- | --- | --- | --- | --- |
| **Our patched DingusPPC** | Finder, disk I/O, stress suite (all three machines) | No network | §6 | — |
| mist64 DingusPPC `8dcac6f` (unpatched) | `pm7500`: Finder, folder copy, 11 min idle. G3 and 7100: firmware | SCSI (G3); sound drain and RAM layout (7100) | Our file subsets (§2.2) | Done in our patch |
| Upstream DingusPPC 1.05 | `pm7500`: microkernel and System libraries | Sound drain; bandit, MACE, DBDMA fixes | Four mist64 commits (§2.1) | Done in mist64 |
| QEMU 11.2.0 | Copland loader loaded, not run to the end | No old-world PCI Power Mac model | A new machine model | Weeks to months |
| SheepShaver 2.5 | ROM start; nothing after | No hardware emulation | Not feasible | — |
| PearPC | Copland loader started | No Forth interpreter; no old-world hardware | Forth interpreter and hardware models | Months |
| MAME 0.289 | Did not start | Cuda firmware missing; machines not working in MAME | Not pursued (owner, 2026-12-17) | — |
| Browser demo engine (mist64 `wasm-port`) | `pm7500` at 32 MB: Finder, Copland folders, 215 s without a fault (local copy, 2026-12-18) | 128 MB runs out of WebAssembly memory | — | — |
| Mac-on-Linux | Not possible | Needs a PowerPC host | — | — |

**Recommendation.**

1. **Support no second emulator for the Golden Master.** Only DingusPPC runs Copland. Our patched build stays the one supported emulator, on all three machines (`VERIFIED`).
2. **Record the unpatched result as a fallback:** our `pm7500` golden also runs on mist64's public build with none of our changes, and in his browser engine at 32 MB (§5.3, `VERIFIED` 2026-12-18). This is useful for users who want a known third-party binary. It is not a supported path: native builds still need the boot words and the debugger-nub responder until the debugger-free work (task 3.2) lands, and the browser engine is a third-party build that needs an Apple ROM and our image, which we never publish.
3. **If a second emulator is ever required, it is QEMU:** the only candidate with momentum, speed and working network cards. It needs a new old-world PCI Power Mac model (Bandit, Grand Central, MESH or 53C94, Cuda with I2C, a display Copland drives) and the same boot help we give DingusPPC. That is weeks to months of emulator work. Under QEMU's own AI policy (`docs/devel/llm-usage.rst`) it could not be upstreamed as written either.
4. **Upstreaming:** neither DingusPPC nor QEMU takes AI-written contributions as they stand. Our emulator changes stay in our patch unless a person rewrites them.
5. **Networking:** adopt §6.7 items 1–4 for the first leg of the Golden Master stage, `pm7500` first, with no internet access for guests until the owner allows it.

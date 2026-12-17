# Copland on Other Emulators — Study (draft, in progress)

**Document ID:** `COPLAND-B4-ALTEMU-STUDY`  
**Started:** 2026-12-17  
**Status:** DRAFT — DingusPPC section complete (2026-12-17); QEMU, SheepShaver, others and the networking scoping not started.  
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

Not narrowed further (optional): which files inside the SCSI group, and whether `amic` is needed beside `hmc`/`machinepdm` on the 7100. These subsets are what is worth offering upstream.

### 2.3 Idle and file copy on the unmodified `pm7500`

- **First attempt (run `162624`, 660 s):** Command-D on "System Log File" brought up Copland's alert *The file "System Log File" couldn't be read, because you do not have enough access privileges*. The system log keeps that file open, so this is Copland protecting an open file, not an emulator fault (`STRONGLY SUPPORTED`). The emulator kept running and drawing the alert for the whole 11 minutes, but the open alert blocked the final responsiveness check.
- **Second attempt (run `163751`, 660 s):** Command-D on the folder "Mac OS 8 Applications" made "Mac OS 8 Applications copy": the window went from 4 to 5 items, used space from 114.9 to 119 MB, free space from 140.9 to 136.9 MB (`VERIFIED`, screenshots `a_disk_before`, `b_after_duplicate`). After 8 idle minutes the Finder still took keystrokes: they went into the copy's name, which was still open for editing after the duplicate (`c_after_idle_typeselect`; scratch image only). No debugger events in 11 minutes.

**DingusPPC conclusion.** Our `pm7500` golden runs on DingusPPC without our patch: boot, Finder, a multi-file copy and 11 minutes of uptime (`VERIFIED`). On upstream 1.05 it needs three small, generic mist64 fixes (and a sound-drain fix on silent hosts). The Beige G3 and 7100 need some of our own emulator changes (§2.2); those subsets are what to offer upstream. For end users, the remaining dependency is host-side: the boot words and the debugger-nub responder, which the debugger-free work (Study C, task 3.2) removes.

## 3. QEMU — not started

Plan: build `qemu-system-ppc` from source in a user container (no `sudo`; the 68K reference QEMU was built this way), then `g3beige` and `mac99` with OpenBIOS, any Apple-ROM path, disk and network cards.

## 4. SheepShaver — not started

One attempt and a log, as planned.

## 5. Other emulators — not started

PearPC, MAME's Power Mac drivers, the browser Copland demo. Mac-on-Linux needs a PowerPC host: not possible here.

## 6. Networking scoping (Golden Master first leg) — not started

## 7. Recommendation — pending

# Copland D11E4 Beta B3 — Power Macintosh 7100 (`pm7100`) Failure F-26 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-F26-REPORT`  
**Date:** 2026-12-06  
**Target Platform:** Power Macintosh 7100/80 (`pm7100`, PDM board: HMC / AMIC / 53C94, PowerPC 601, NuBus), ROM `1995-01 - 9B7A3AAD - Power Mac 7100 (newer).ROM`, 136 MB (`8` on board + `64+64`)  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"; local 7100 variant of the promoted golden `copland_b3_piedmont_256mb_pm7500.img` `af44b020…`)  
**Status:** **FAILURE F-26 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a race in D11E4's `InputDevicesServer` gives two input devices the same registry name; the second registration fails and leaks the device-list write lock, so no mouse or keyboard input reaches Copland. An 8-byte patch makes the names unique; on the 7100 the pointer, menus, type-select and Command-O work  

---

## 1. Executive Summary

**Context.** The Power Macintosh 7100 became a Copland test machine on 2026-12-06, at the owner's request. Before input could be tested, it had to boot. Its bring-up is summarised in §2.1; it is not part of F-26:
- the local 7100 image builder (option A: the loader's own 7100 boot settings in `'nvrm'` 0);
- two emulator fixes, made permanent by the owner's option 1: the PDM memory-slot layout and AMIC native interrupt mode.

**Symptom (`VERIFIED`).** Copland reaches the Finder desktop on the 7100 (run `20261206_223437_pm7100_v2native`), but the mouse and keyboard have no effect:
- stepped pointer moves, a mouse press on File and a type-select key change nothing on screen;
- during startup, the TLLNub sends one `0x0451` PrintfMsg (no `0x044d`):

  ```
  Assert Failed, Component "InDv"
  Assert "status == noErr"
  Exception "createEntryErr"
  File ":InputDevicesServer.c"; Line 236
  ```
- under System 7.5 on the same emulated 7100 (both emulator fixes on), the mouse moves the pointer (run `20261206_223852_pm7100_s75native`). So the emulator delivers input, and the fault is on Copland's side.
- In 783 stress, CST and comparison runs on the 7500 and the G3 (`build/b2s_stress_env/runs/*/result.json`), the assert never appears.

**Root cause (`VERIFIED`).** Each added input device gets its own task running `InputDevHandleDeviceAdded`. That function:
1. takes the device-list write lock;
2. names the device's registry entry `InputDev-%X` from the global device count;
3. creates the entry with `RegCreateEntry`;
4. releases the lock;
5. only then increments the count, in `AddDeviceToDeviceList`.

A second device that arrives between steps 4 and 5 gets the same name. `RegCreateEntry` then returns `−2558`: the name already exists under the family entry (`NameRegistryServer:s_RegCreateEntry`). `InputDevHandleDeviceAdded` asserts at line 236 and returns **without releasing the write lock**, so every later lock user (open, get events) blocks forever.
- Captured at the assert (run `20261206_225421_pm7100_indvcap2`): status `−2558`, entry name `InputDev-0`.
- The race exists on every machine; that it is hit only on the 7100 (the mouse and keyboard being announced close together there) is `STRONGLY SUPPORTED`.

**Fix (`VERIFIED`, local 7100 image only so far).**
- Two instructions in `InputDevicesServer` (code offset `0x6EC`): the name number now comes from the new device's own record address, `(address >> 3) & 0xFFFFFF`, instead of the shared count. The count itself is unchanged.
- The 7100 image builder applies it (step 6).
- Fresh build `pm7100_b3_v3.img` (`843956ac…`, run `20261206_230328_pm7100_v3build`): no assert, the pointer moves, the File menu opens and drag-selects, `t` and `c` select icons, and Command-O opens the Copland HD window.

**Owner decision (2026-12-06, option 1).** The fix stays in the 7100 builder now. At the next promotion, when CST resumes, it goes into the golden patcher for the `pm7500` and `pmg3dt` images, and the full CST runs before promotion.

**Still open:**
- with a menu open and the button up, moving the pointer does not highlight items (clicks and dragging do). Whether the 7500 behaves the same is `UNKNOWN`: no harness test moves over an open menu with the button up.
- F-27 (Get Info crash) was isolated on the same image (§5).

---

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Preconditions: 7100 Bring-Up (`VERIFIED`, not part of F-26)

These steps were needed before input could be tested. Each is verified by the run named.
- **Boot settings (owner option A, 2026-12-06 21:50).** The local builder writes the loader's own 7100 Open Firmware settings into the image's `Mac OS Loader` `'nvrm'` 0: `nvramrc` = `'ofpt'` −15, `boot-command` = `BootMacOS`, `load-base` = `300000`. It also sets the `Apple_MacOSPrep` partition's `pmBootSize` to `0x121E` and applies the earlier `'itlc'`/`'KCHR'` and `$17B` changes. Result: unattended boot to "Microkernel initialization starting...complete." (run `20261206_215538_pm7100_v2auto`).
- **Memory layout (emulator).** DingusPPC placed the 7100's SIMM banks with an alias and a mirror. The ROM then built an overlapping 104 MB bank table, and Copland's `strt` task faulted on aliased addresses (`kUnmappedMemoryException` at `0xC02784C4`).
  - Fix: the SIMM banks sit at the ROM's slot addresses (`0x01000000 + n·0x04000000`, up to 32 MB each).
  - Runs `20261206_221559_pm7100_s75slots` (System 7.5 still boots) and `20261206_221654_pm7100_v2slots` (no `strt` fault).
- **Interrupts (emulator).** Copland's `NgaioPDMMotherboard:initializeInterruptTree` writes AMIC `Int_Ctrl` = `0x80`, which selects native interrupt mode. DingusPPC had only the ROM's 68K-style latched mode. The first interrupt stayed latched and startup stopped.
  - Fix: the mode bit is writable both ways; in native mode the CPU interrupt follows the OR of the source lines.
  - Run `20261206_223437_pm7100_v2native`: Finder desktop.
- Both emulator fixes are permanent (owner option 1, 2026-12-06 22:45): `tools/scripts/dingusppc_copland.patch` (`hmc.cpp`/`hmc.h`/`machinepdm.cpp` for `pm7100` only; `amic.cpp`/`amic.h`).

### 2.2 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

1. **"The emulator does not deliver input on `pm7100`" — `DISPROVEN`.** Run `20261206_223852_pm7100_s75native` (System 7.5, 1994 ROM `9FEB69B3`, both emulator fixes): the same stepped `xdotool` moves move the pointer (`screenshots/2026-12-06/20261206_223852_pm7100_s75native/n75_move.png`).
2. **"A single absolute pointer jump is the problem" — `DISPROVEN`.** Harness-style stepped moves (4 px, 15 ms) and `mousemove_relative` also did nothing on Copland (`t03_move.png`, `t04_rel.png`). Key `t` did nothing (`t05_key_t.png`).
3. **"Copland is hung" — `DISPROVEN`.** The CPU sits in the idle loop at `0xC0018F5C..0xC0018F6C`, the same as before input was tried. The `[PC]` samples in `dingusppc.log` move between it and other kernel code.
4. **"Duplicate name from a stale registry" — `DISPROVEN` as an alternative.** The Name Registry is built in memory at each boot. The duplicate is `InputDev-0`, created in the same boot by the first device.
5. **"The family entry is not created yet (SetupFPI runs after `DevNRegisterInterestIn` in `main`)" — `DISPROVEN` as a sufficient cause.** The captured status is `−2558`, which `s_RegCreateEntry` returns only when `FindEntryName` finds the name already present under the parent it was given (§2.4). A missing family entry cannot make the first device's name a duplicate. Whatever parent was used, the collision needs two tasks that read the same `gDeviceCount`.

### 2.3 InputDevicesServer: The Race and the Lock Leak (`VERIFIED`)

Fragment `Mac OS Folder:Hardware Support:InputDevicesServer`, read-only from the promoted golden:
- 11,774 B, SHA-256 `49c538b0183a03bd…`;
- code section at file `+0x80`, 8,188 B, 15 traceback-named functions;
- Ghidra code base `0x10000000`.

| Function (traceback) | Code range | Role |
|---|---|---|
| `AddDeviceToDeviceList` | `0x000..0x030` | links the device record; `gDeviceCount += 1` (TOC `−0x40`, code `0x1C..0x28`) |
| `InputDevHandleDeviceAdded` | `0x170..0x9CC` | per-device task body (frame `0xE0`) |
| `InputDevAdminTask` | `0x13AC..0x1828` | on each device-added message: `CreateTask('InD+', …)` per device |
| `EnterFamilyInRegistry` | `0x184C..0x1904` | creates the `InputDevices` family entry (called from `SetupFPI`) |

Sequence in `InputDevHandleDeviceAdded` (code offsets; `bl` targets are the import glue):

| Code | Instruction | Meaning |
|---|---|---|
| `0x690` | `bl BeginWriteLockedSection` | lock taken |
| `0x6EC` | `lwz r3,-64(r2)` | `&gDeviceCount` |
| `0x6F0` | `lwz r5,0(r3)` | `gDeviceCount` → `%X` argument |
| `0x6FC` | `bl sprintf` | `"InputDev-%X"` into `0xB0(r1)` (16-byte buffer) |
| `0x718` | `bl RegCreateEntry` | parent = family entry, name = buffer |
| `0x758` | `li r9,236` | `DebugAssert(… createEntryErr …, line 236)` |
| `0x768` | `b 0x9B4` | **exit, lock still held** |
| `0x79C` | `bl EndWriteLockedSection` | lock released (success path only) |
| `0x870` | `bl AddDeviceToDeviceList` | `gDeviceCount += 1`, **after** the release |

The exit at `0x9B4` (`lwz r3,64(r1); addi r1,r1,224; …; blr`) does not release the lock. The earlier error exits at `0x688` and `0x6E0` (allocation failure and lock failure) leave the same way.

### 2.4 Status and Name at the Assert (`VERIFIED`)

A scratch nub bridge (local only; same rules as the harness) read the halted context before Continue: the registers, the back chain, and up to `0x120` bytes of each frame. Run `20261206_225421_pm7100_indvcap2`, permanent emulator build, image `pm7100_b3_v2.img`.
- Back chain: `_edprintf` ← `_eDebugAssert` ← **`InputDevHandleDeviceAdded`** (runtime `0x53DF51F0`, return `0x53DF57E4` = code `0x764`) ← `TaskStart`.
- `InputDevHandleDeviceAdded` frame at `0x54365D9C` (`0xE0` bytes):

| Frame offset | Bytes | Meaning |
|---|---|---|
| `+0x40` | `FFFFF602` | status = **`−2558`** |
| `+0x48` | `00000001` | plugin count 1 |
| `+0x5C` | `16` + `"InputDevices Plugin-1"` | matched plugin (Pascal string) |
| `+0xA8` | `00000000` | plugin index 0 |
| `+0xB0` | `"InputDev-0"` | **entry name** |

Fragment `System Libraries:NameRegistryServer` (38,816 B, SHA-256 `1da3b10d49736813…`, code at file `+0x670`):
- `s_RegCreateEntry`, code `0x2114..0x23FC`, calls `FindEntryName(parent, name, &exists, 0)`;
- when the name exists it returns `li r6,-2558` (code `0x2318`). No other word-aligned `li` of `−2558` exists in the image.
- `−2558` is not among the public `nr…Err` codes in `assets/reference/d11e4_headers/Errors.h`, which end at `−2556` (`nrTransactionAborted`).

So the first device's task created `InputDev-0`, and a second task named its entry `InputDev-0` before the first had incremented `gDeviceCount`.

### 2.5 Who Uses the `InputDev-` Names (`STRONGLY SUPPORTED`)

- The string `InputDev-%X` occurs once in the image, in `InputDevicesServer` (fork offset `0x2368`).
- The client library `System Libraries:InputDevices` imports only `RegLookupEntry` and `RegGetProperty` from the Name Registry. Its exports are `InputDevOpen`, `InputDevGetEvents`, `InputDevGetDeviceData`, …
- `Server Libraries:UserInputServer` imports `InputDevices` routines, not the Name Registry.
- No component looks entries up by `InputDev-N`, so changing the number does not change behaviour beyond uniqueness.

---

## 3. Code, Shim, or Patch Changes

**Binary patch** (`InputDevicesServer`, 2 instruction words). Applied by the local 7100 image builder (step 6), which is not committed and stays local because it handles Apple data:

| Fragment file offset | Code offset | Original | Patched | Meaning |
|---|---|---|---|---|
| `0x76C` | `0x6EC` | `8062FFC0` | `80A100AC` | `lwz r3,-64(r2)` → `lwz r5,172(r1)` (the new device record, from `MemNewFixedClear`) |
| `0x770` | `0x6F0` | `80A30000` | `54A5EA3E` | `lwz r5,0(r3)` → `rlwinm r5,r5,29,8,31` (`(rec >> 3) & 0xFFFFFF`) |

- Image offset in the 7100 variant: `0x2306D6C`. The builder finds the 20-byte context `388200bc 30840278 8062ffc0 80a30000 386100b0` and asserts that it occurs exactly once.
- `r3` is reloaded at `0x6F4` (`addi r3,r1,176`), so dropping the `&gDeviceCount` load has no effect beyond the name.
- The name `InputDev-` plus at most 6 hex digits plus NUL is 16 bytes, which fits the `sprintf` buffer at `0xB0(r1)` (16 bytes; `local_20` follows at `0xC0`).
- Device records are 8-byte aligned, and live records lie well within 128 MB of each other (`0x50xxxxxx` pool), so the 24-bit value is unique among live devices.
- What the patch does not change: `gDeviceCount`, its increment (still after the lock), and the lock leak on a genuine `RegCreateEntry` failure. Those remain D11E4 behaviour; only the cause of the failure is removed.

**Local tooling** (not committed; `build/pm7100_tools/`, git-ignored): `build_pm7100.sh`, the 7100 variant builder with steps 1–7; `of7100c.sh` + `nubbridge2.py`, a boot with the OF console on ESCC B and a nub bridge on ESCC A that captures the halted context; `gi7100.sh`, used for F-27.

**Emulator changes** (§2.1, owner option 1): `tools/scripts/dingusppc_copland.patch`, B3 note of 2026-12-06. No C source in `copland-os` changed for F-26.

---

## 4. Verification Matrix

All runs:
- DingusPPC `-m pm7100`, ROM `9B7A3AAD` unless noted, `--rambank1_size 64 --rambank2_size 64`;
- serial ESCC A = TLLNub, answered like the harness (ACK each sequence once; `0x0451` → Continue; `0x044d` → ACK + Continue-propagate); ESCC B = Open Firmware console;
- every image is a scratch copy of a local 7100 variant. The promoted golden `af44b020…` is unchanged.
- Run `223437` used the emulator fixes switched on by environment; the other Copland runs from `225421` onward used the permanent build with no switches.

| Run | Image | Signature | Screenshot (`screenshots/2026-12-06/<run>/`) | Verdict |
|---|---|---|---|---|
| `20261206_223437_pm7100_v2native` | `pm7100_b3_v2.img` (`ceccfebd…`) | `0x0451` seq 5: `Assert Failed, Component "InDv" … "createEntryErr" … InputDevicesServer.c; Line 236`; pointer, click and key without effect | `t01_60s.png` (desktop), `t03_move.png`, `t04_rel.png`, `t05_key_t.png` | **FAIL (baseline)** |
| `20261206_223852_pm7100_s75native` | `pm7100_s75_installed.img` (System 7.5), ROM `9FEB69B3` | Finder; stepped moves move the pointer | `n75_move.png` | **PASS (control: emulator input works)** |
| `20261206_225421_pm7100_indvcap2` | `pm7100_b3_v2.img`, permanent emulator build | same assert; captured status `−2558`, name `InputDev-0` (§2.4) | `c110.png` | **FAIL (dissection)** |
| `20261206_225848_pm7100_v3indv` | `pm7100_b3_v3indv.img` (`76761567…`, v2 + F-26 by hand) | 0 nub events; pointer moves; File menu opens on a click, Label submenu on a click, item choice closes it; `t` selects Trash; Command-O opens Copland HD | `v3_move.png`, `v3_filemenu.png`, `v3_click2.png`, `v3_key_t3.png`, `v3_cmdo.png` | **PASS** |
| `20261206_230328_pm7100_v3build` | `pm7100_b3_v3.img` (`843956ac…`, fresh builder output, steps 1–6) | no assert; pointer, `c` + Command-O; File drag highlights Get Info while held | `b_move.png`, `b_cmdo.png`, `b_drag_held.png` | **PASS** (releasing on Get Info → F-27) |

Regression scope: the patch touches only the 7100 variant so far. The `pm7500`/`pmg3dt` goldens are unchanged, and no CST was run (CST is paused by the owner). Adoption into those images goes through the full CST at the next promotion (owner option 1).

---

## 5. Synchronized Documentation & Next Failure Isolation

- [`documentation/testing/B2S_Standardized_Stress_Failure_Ledger.md`](../../testing/B2S_Standardized_Stress_Failure_Ledger.md): added **Failure F-26** (DISSECTED & CLEARED LIVE, 2026-12-06).
- [`documentation/research/Copland_Project_Chronological_History.md`](../Copland_Project_Chronological_History.md): appended **Stage 36** (F-26 and F-27, Power Mac 7100).
- [`documentation/progress/current-status.md`](../../progress/current-status.md), [`documentation/progress/development-log.md`](../../progress/development-log.md), [`documentation/README.md`](../../README.md) (index link), `CHANGELOG.md` (Unreleased).
- Screenshots for the runs above are archived in `screenshots/2026-12-06/` with rows in `screenshots/index.csv`.
- **Next failure: F-27.** On the same image, choosing Get Info for Copland HD crashes the Finder (`MACS`, `kUnmappedMemoryException` at `0xC02593E0`; run `20261206_230328_pm7100_v3build`). See the [F-27 Deep Dive](Copland_PM7100_Failure_F27_Deep_Dive.md).

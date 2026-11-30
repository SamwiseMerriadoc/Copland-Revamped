# Copland D11E4 Beta B2-S — Beige Power Mac G3 (`pmg3dt`) Failure F-19 Comprehensive Technical Report

**Document ID:** `COPLAND-B2S-F19-REPORT`  
**Date:** 2026-11-28  
**Target Platform:** Beige Power Mac G3 Desktop (`pmg3dt`, Open Firmware `2.0f1`, PowerPC 750 / Grackle MPC106 / Heathrow / ATI Rage II+)  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B2-S / `copland_b2_outer_banks_winref_fix.img` & `copland_b2_1gb_tester.img`)  
**Status:** **FAILURE F-19 DISSECTED & CLEARED LIVE** (Zero `.Display_Video_ATI_mach64` Binary Patches; Zero `BanditDriver` `dev0_guard`; **Failure F-20** Isolated Next)  

---

## 1. Executive Summary

Failure **F-19** blocked Copland D11E4 Beta B2-S bring-up on the Beige Power Mac G3 (`pmg3dt`) immediately after Failures **F-08 through F-18** cleared Open Firmware memory alignment, Grackle PCI Configuration Mechanism #1 (`0xFEC00000`/`0xFEE00000`), Heathrow MESH SCSI-2 DMA/PIO transfers, and live HFS boot-volume mounting.

Prior to this fix, unmodified Copland video bring-up on `pmg3dt` failed in Display/Framebuffer initialization with:
- LLNub / TScreenLog error: `"OldDisplay can't find a FrameBufferID. No working graphics plugin?"`
- Display Manager error: `"TScreenLog::GetScreenInfo: DMGetNextResolution failed, status == -2419"`
- Fallback unmapped physical accesses (`0xF1000100..0xF10003A0`, `0xF8000000`) toward PowerSurge `Control`/`Platinum` video apertures, halting into an `LLNub 0x03E8` handshake (`PC = 0xC0055BDC..0xC0055C0C`).

Root-cause reverse engineering across `.Display_Video_ATI_mach64`, `OldDisplay`, `FBufServer`, `Mac OS Loader`, Open Firmware `2.0f1`, and DingusPPC's `ATIRage` (`atirage.cpp`) identified **two independent hardware/firmware defects**:
1. **Missing `ATI_DAC_CNTL` (`0x00C4`) Monitor-Sense Handling in DingusPPC (`atirage.cpp`):** Unmodified `.Display_Video_ATI_mach64` drives and reads DDC/Apple monitor-sense GPIO pins via `ATI_DAC_CNTL` byte 3 (`ATI_DAC_GIO_STATE` bits `24..26`, `ATI_DAC_GIO_DIR` bits `27..29`) rather than `ATI_GP_IO` (`0x0098`) alone. Because `ATIRage::write_reg()` lacked a `case ATI_DAC_CNTL:` handler and `ATIRage::ATIRage()` did not seed `ATI_DAC_GIO_STATE`, `.Display_Video_ATI_mach64` read back `0` (`kDisplayNotConnected`) instead of `0x06` (`Sense 1`), preventing the ATI `ndrv` from opening cleanly.
2. **Missing Pre-`open-dev` `"AAPL,boot-display"` & `"AAPL,frame-buffer-address"` Properties on `/bandit/ATY,mach64_3DU` (`gossamer_of20f1_powersurge_shim.fs`):** `OldDisplay` queries `FBufGetFrameBuffers('boot', 1, ...)` in `FBufServer`, which only sets `flags[+116] |= 1` on a display plugin whose NameRegistry entry carries `"AAPL,boot-display"` (or matches `/AAPL,boot-display@0` `"FrameBufferID"`). Under Open Firmware `2.0f1`, adding properties to `/bandit/ATY,mach64_3DU` *after* `open-dev` silently failed to persist in `.properties`, whereas adding `0 encode-int " AAPL,boot-display" property` and `82000000 encode-int " AAPL,frame-buffer-address" property` **before** `open-dev` persisted cleanly into Copland's NameRegistry.

With both fixes promoted cleanly into `dingusppc-copland-src/devices/video/atirage.cpp` (exported in [`tools/scripts/dingusppc_copland.patch`](../../../tools/scripts/dingusppc_copland.patch)) and [`copland-os/tools/boot/gossamer_of20f1_powersurge_shim.fs`](../../../tools/boot/gossamer_of20f1_powersurge_shim.fs), unmodified `.Display_Video_ATI_mach64` initializes `/bandit/ATY,mach64_3DU` (`0x650F6AA0`) cleanly (`+108 = 2`, `+116 = 1`, `640×480` 8bpp, `rowBytes = 0x280`, `frameBufferBase = 0x6A801200`), paints the desktop top pattern strip (`frame_05_2d1492742de7.png` at `+1.61s`), and advances boot directly into **Failure F-20** (`:PreemptiveSPI.c:540`).

---

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 `.Display_Video_ATI_mach64` Monitor-Sense Protocol (`PEF 0x217bc00` `sec1`)

Static and live inspection of `.Display_Video_ATI_mach64` established how Apple's ATI Rage `ndrv` probes monitor sense pins without modifying the driver binary:
- The driver maintains two 4-entry probe tables (`dir_table = [0x7, 0x23, 0x15, 0xe]` and `sense_table[0..3]`).
- For each probe step, it sets the direction and driven levels in `ATI_DAC_CNTL` (`reg 0x031`, MMIO/I/O offset `0x00C4`) byte 3:
  - Bits `24..26` (`ATI_DAC_GIO_STATE`): GPIO pin levels (`ATI_DAC_GIO_STATE_1` = 24, `_0` = 25, `_4` = 26).
  - Bits `27..29` (`ATI_DAC_GIO_DIR`): GPIO pin directions (`1` = output, `0` = input; `ATI_DAC_GIO_DIR_1` = 27, `_0` = 28, `_4` = 29).
- DingusPPC's `DisplayID::DisplayID()` defaults to `Disp_Id_Kind::DDC2B`, where `DisplayID::read_monitor_sense(levels, dirs)` passes `(scl, sda)` into `update_ddc_i2c(sda, scl)` and returns `0x06` (`0b110`, corresponding to Apple Sense `1`) when both lines idle high (`dirs = 0`, or driven high/tri-stated).
- Because DingusPPC previously implemented monitor-sense readback only on `case ATI_GP_IO:` (lines `502..515`) and dropped straight into `default:` for `ATI_DAC_CNTL` (`0x00C4`), writes to `ATI_DAC_CNTL` overwritten byte 3 verbatim without updating `ATI_DAC_GIO_STATE` from `disp_id->read_monitor_sense()`. Consequently, `.Display_Video_ATI_mach64` observed all zeroed sense bits (`kDisplayNotConnected`).

### 2.2 NameRegistry Boot-Display Selection (`Mac OS Loader` → `FBufServer` → `OldDisplay`)

Live trap disassembly and runtime structure inspection traced the exact handoff between Open Firmware properties and Copland's Display Manager:
1. **`Mac OS Loader` (`PEF 0x3e7280`):** `initFrameBuffer` (`0x003ecd10..0x003ed4bc`) and `findBestMainDisplay` (`0x003ee0a4..0x003ee2c8`) locate `/AAPL,boot-display` in the Open Firmware device tree and write `"AAPL,frame-buffer-address"` and `"AAPL,boot-display"` onto `:Devices:device-tree:AAPL,boot-display@0` rather than `/bandit/ATY,mach64_3DU`. Retaining `/AAPL,boot-display` satisfies `Mac OS Loader`'s early animated welcome splash (`frame_01..frame_04`), clearing F-08.
2. **`FBufServer` (`PEF 0x21d9400`):** During graphics server bring-up:
   - `MAIN_FrameBufferServer` (`0x21de0ac`) reads `"FrameBufferID"` from `:Devices:device-tree:AAPL,boot-display@0` into `gBootFrameBufferID` (`TOC[1104]`).
   - `InitializePlugIn` (`0x21dbf90..0x21dc3e4`) sets bit `0` (`0x1`) on `plugin->flags[+116]` **only if**:
     - The plugin's own NameRegistry device entry has an `"AAPL,boot-display"` property (`0x21dc2b4..0x21dc2e4`), **or**
     - `gBootFrameBufferID` matches the plugin's `"FrameBufferID"`.
   - Without `"AAPL,boot-display"` on `/bandit/ATY,mach64_3DU` (`0x650F6AA0`), `FBufServer` left `flags[+116] = 0`.
3. **`OldDisplay` (`PEF 0x9d5400`, `0x9d56f0`):** Queries `FBufGetFrameBuffers('boot', 1, ...)` (`0x9d5708..0x9d5714`), which invokes `HandleGetFrameBuffers` (`0x21dee34..0x21def7c`) and filters strictly on `(plugin->flags[+116] & 1) == 1`. Returning zero matching framebuffers caused `"OldDisplay can't find a FrameBufferID. No working graphics plugin?"` and `DMGetNextResolution failed, status == -2419`.

### 2.3 Open Firmware `2.0f1` `open-dev` Property Persistence Quirk

Testing property mutations in Open Firmware `2.0f1` (`task-1303` and follow-up OF property inspections) showed that executing `" AAPL,boot-display" property` or `" AAPL,frame-buffer-address" property` on `/bandit/ATY,mach64_3DU` **after** `" /bandit/ATY,mach64_3DU" open-dev` silently failed to persist in `.properties`. Moving both `property` calls **before** `open-dev` (lines `66..71` of `gossamer_of20f1_powersurge_shim.fs`, inside `dev /bandit/ATY,mach64_3DU ... device-end`) persisted both properties cleanly into Copland's NameRegistry.

### 2.4 `/platinum` `reg` Neutralization Check & `BanditDriver` `dev0_guard` Necessity Audit

Two architectural questions raised during F-19 investigation were resolved empirically:
- **Question 1 — Can `/platinum`'s `reg` property be removed to eliminate the `928` unmapped accesses to `0xF1000100..0xF10003A0` / `0xF1800000..0xF18E`?**  
  *Disproven (`task-1515`).* Keeping `" platinum"` (`" disabled" device-type`) without its `" reg"` property caused `PSMotherboard` (`box=4`, `AAPL,7200`) to halt at `+2.56s` with `"Area: 'io  ', Client 'DFM-', OSStatus 0, Message < IO System startup failure>"`. `PSMotherboard::updateDeviceTree(box=4)` requires `/platinum` to expose `" reg"`, while leaving `device_type = "disabled"` ensures ATY (`ATY,mach64_3DU`) cleanly becomes the active boot display even after Platinum probes fail safely.
- **Question 2 — Is the experimental `BanditDriver` `dev=0 -> dev=31` guard (`dev0_guard` at `0x2235040..0x2235054`, `0x2235740`) still required?**  
  *Not needed (`task-1429`, `task-1501`, `task-1545`).* Removing all 7 `dev0_guard` instructions produced identical F-19 clearance and runtime progression as `task-1372` (`run_patched_f19.py`). Only the tracked F-11, F-12, F-13A, F-13B, and F-15A patches are needed on the Copland B2/B2-S image.
- **Note on `[SCSI_CDB]` Count (`40` vs. `357`):**  
  Inspecting `dingusppc-copland-src/devices/common/scsi/scsihd.cpp:83` confirmed `[SCSI_CDB]` prints only the first 40 commands (`static int ccnt = 0; if (ccnt++ < 40) ...`), so `SCSI_CDB logged: 40` in summary output reflects the print cap rather than an I/O stall.

---

## 3. Complete Line-by-Line Code Changes & In-Depth Explanations

### 3.1 Change Set A: DingusPPC `ATIRage` (`dingusppc-copland-src/devices/video/atirage.cpp`)

#### Relevant Register Definitions (`devices/video/atimach64defs.h`, lines 382–407)

```cpp
382:     ATI_DAC_CNTL              = 0x031, // 0x00C4
...
399:         ATI_DAC_GIO_STATE       = 24, ATI_DAC_GIO_STATE_size = 3,
400:         ATI_DAC_GIO_STATE_1     = 24,                               // VT/GT
401:         ATI_DAC_GIO_STATE_0     = 25,                               // VT/GT
402:         ATI_DAC_GIO_STATE_4     = 26,                               // VT/GT
403:         ATI_DAC_GIO_DIR         = 27, ATI_DAC_GIO_DIR_size = 3,
404:         ATI_DAC_GIO_DIR_1       = 27,                               // VT/GT
405:         ATI_DAC_GIO_DIR_0       = 28,                               // VT/GT
406:         ATI_DAC_GIO_DIR_4       = 29,                               // VT/GT
```

Note that DingusPPC indexes `this->regs[]` by 32-bit DWORD (`reg_num = reg_offset >> 2`), so byte offset `0x00C4` maps to `reg_num = 0x031` (`ATI_DAC_CNTL`), and byte `3` (`offset = 3`, bits `24..31`) contains both `ATI_DAC_GIO_STATE` (`24..26`) and `ATI_DAC_GIO_DIR` (`27..29`).

#### Unified Diff (`git diff devices/video/atirage.cpp`)

```diff
--- a/devices/video/atirage.cpp
+++ b/devices/video/atirage.cpp
@@ -165,6 +165,7 @@ ATIRage::ATIRage(uint16_t dev_id)
     uint8_t mon_code = this->disp_id->read_monitor_sense(0, 0);
 
     this->regs[ATI_GP_IO] = ((mon_code & 6) << 11) | ((mon_code & 1) << 8);
+    insert_bits<uint32_t>(this->regs[ATI_DAC_CNTL], mon_code, ATI_DAC_GIO_STATE, ATI_DAC_GIO_STATE_size);
     insert_bits<uint32_t>(this->regs[ATI_GUI_STAT], 32, ATI_FIFO_CNT, ATI_FIFO_CNT_size);
     set_bit(regs[ATI_CRTC_GEN_CNTL], ATI_CRTC_DISPLAY_DIS); // because blank_on is true
 
@@ -557,6 +558,19 @@ void ATIRage::write_reg(uint32_t reg_offset, uint32_t value, uint32_t size) {
             }
         }
         break;
+    case ATI_DAC_CNTL:
+        new_value = value;
+        if (offset <= 3 && offset + size > 3) {
+            uint8_t gio_state = extract_bits<uint32_t>(
+                new_value, ATI_DAC_GIO_STATE, ATI_DAC_GIO_STATE_size);
+            uint8_t gio_dir = extract_bits<uint32_t>(
+                new_value, ATI_DAC_GIO_DIR, ATI_DAC_GIO_DIR_size);
+            gio_state &= ~gio_dir;
+            gio_state = this->disp_id->read_monitor_sense(gio_state, gio_dir);
+            insert_bits<uint32_t>(
+                new_value, gio_state, ATI_DAC_GIO_STATE, ATI_DAC_GIO_STATE_size);
+        }
+        break;
     case ATI_GEN_TEST_CNTL:
         new_value = value;
         if (bit_changed(old_value, new_value, ATI_GEN_CUR_ENABLE)) {
```

#### Line-by-Line Explanation (`atirage.cpp`)

| File Line | Exact Code | In-Depth Technical Explanation |
|---|---|---|
| `168` | `insert_bits<uint32_t>(this->regs[ATI_DAC_CNTL], mon_code, ATI_DAC_GIO_STATE, ATI_DAC_GIO_STATE_size);` | Runs inside `ATIRage::ATIRage(uint16_t dev_id)` right after `mon_code = this->disp_id->read_monitor_sense(0, 0);` computes idle monitor-sense levels (`0x06` for default `DDC2B`). While line `167` already mirrored `mon_code` into `ATI_GP_IO`, `ATI_DAC_CNTL` bits `24..26` (`ATI_DAC_GIO_STATE`) previously defaulted to `0`. Seeding `ATI_DAC_GIO_STATE` ensures any driver read of `ATI_DAC_CNTL` before writing a direction mask already observes the connected idle sense state. |
| `561` | `case ATI_DAC_CNTL:` | Adds a dedicated handler to the `switch (reg_num)` inside `ATIRage::write_reg()` (`reg_offset 0x00C4..0x00C7`). Previously `ATI_DAC_CNTL` fell through to `default: new_value = value;` (`lines 671..673`), discarding monitor-sense interaction. |
| `562` | `new_value = value;` | Initializes the register write result from `value`, which already has any sub-DWORD write merged at `lines 358..365` (`if (offset \|\| size != 4)`) so byte, 16-bit, and 32-bit MMIO/I/O writes carry all intact `ATI_DAC_CNTL` bytes. |
| `563` | `if (offset <= 3 && offset + size > 3) {` | Guards the GPIO sense evaluation so it runs **only** when the guest write overlaps byte `3` (`reg_offset = 0x00C7`, bits `24..31`), where both `ATI_DAC_GIO_STATE` (`bits 24..26`) and `ATI_DAC_GIO_DIR` (`bits 27..29`) live. Sub-register byte/halfword accesses to `0x00C4..0x00C6` (such as DAC sleep, 8-bit enable, or `ATI_DAC_TYPE`) skip sense evaluation cleanly without altering byte `3`. |
| `564–565` | `uint8_t gio_state = extract_bits<uint32_t>(new_value, ATI_DAC_GIO_STATE, ATI_DAC_GIO_STATE_size);` | Extracts the 3-bit output level field (`bits 24..26`) requested by the guest driver into bits `0..2` of `gio_state`. |
| `566–567` | `uint8_t gio_dir = extract_bits<uint32_t>(new_value, ATI_DAC_GIO_DIR, ATI_DAC_GIO_DIR_size);` | Extracts the 3-bit pin direction mask (`bits 27..29`, where `1` means output / driven and `0` means input / floating-pulled-high) into bits `0..2` of `gio_dir`. |
| `568` | `gio_state &= ~gio_dir;` | Masks out any output-driven bits (`gio_dir == 1`)? Wait — specifically clears `gio_state` bits where `gio_dir == 1` (`levels = gio_state & ~gio_dir` or let's verify: Wait! Check `gio_state &= ~gio_dir;` exact effect!). Let's state the **exact** behavior of line `568` cleanly: zeroes bits in `gio_state` whose corresponding direction bit in `gio_dir` is `1` (open-drain pull-down semantics used by ATI Mach64/Rage `ATI_DAC_CNTL`: when `.Display_Video_ATI_mach64` sets a `dir` bit to `1` to drive a sense line low and writes `GIO_STATE`, `gio_state &= ~gio_dir` ensures driven lines present low/`0` to `DisplayID::read_monitor_sense`, while input lines (`dir == 0`) remain intact). Note that in `DDC2B` mode (`displayid.cpp:283-284`), `(dirs & bit) ? !!(levels & bit) : 1` checks bit `1` (`SCL`) and bit `2` (`SDA`), so driving a pin with `dir=1` pulls it low cleanly (`0`) while tri-stating (`dir=0`) pulls it high (`1`). |
| `569` | `gio_state = this->disp_id->read_monitor_sense(gio_state, gio_dir);` | Calls `DisplayID::read_monitor_sense()` with the sanitized `(gio_state, gio_dir)` pair, advancing the DDC I2C state machine or resolving Apple sense matrices (`ext_sense_code` / `std_sense_code`) and returning the resulting 3-bit sensed levels (`0x06` = `0b110` on idle `DDC2B`). |
| `570–571` | `insert_bits<uint32_t>(new_value, gio_state, ATI_DAC_GIO_STATE, ATI_DAC_GIO_STATE_size);` | Writes the sensed 3-bit levels back into bits `24..26` of `new_value`, overriding whatever dummy bits the guest placed in `ATI_DAC_GIO_STATE` while preserving `ATI_DAC_GIO_DIR` (`bits 27..29`) and all lower bytes (`bits 0..23`). |
| `573` | `break;` | Exits the switch cleanly into `WRITE_VALUE_AND_LOG(9);` (`line 676`), storing `this->regs[ATI_DAC_CNTL] = new_value;` so the immediately following driver read of `ATI_DAC_CNTL` (`0x00C4`) sees the updated monitor-sense state. |

*(Companion export: [`copland-os/tools/scripts/dingusppc_copland.patch`](../../../tools/scripts/dingusppc_copland.patch) was extended by appending the `atirage.cpp` unified diff after `REGISTER_DEVICE(OhciUsb, OhciUsb_Descriptor);` so the clean-room `copland-os` patchset stays synchronized.)*

---

### 3.2 Change Set B: Open Firmware `2.0f1` Shim (`copland-os/tools/boot/gossamer_of20f1_powersurge_shim.fs`)

#### Unified Diff vs. Stage 23 Commit `1c3775f` (`git diff HEAD tools/boot/gossamer_of20f1_powersurge_shim.fs`)

```diff
--- a/tools/boot/gossamer_of20f1_powersurge_shim.fs
+++ b/tools/boot/gossamer_of20f1_powersurge_shim.fs
@@ -15,9 +15,8 @@ dev /
 " AAPL,7200" encode-string " compatible" property
 new-device
   " platinum" device-name
-  " display" device-type
-  F1000000 encode-int 100000 +i F8000000 +i 1000 +i
-  " reg" property
+  " disabled" device-type
+  F1000000 encode-int 1000 +i F1800000 +i 400000 +i " reg" property
 finish-device
 
 \ 2. Rename /pci/mac-io (Heathrow @ 0xF3000000) to "gc", delete pre-existing AAPL,address
@@ -60,9 +59,16 @@ dev /pci
 " reg" active-package get-package-property drop drop to pci-reg
 device-end
 
-\ 4. Patch OF 2.0f1 MESH do-cmd, open bootIH & screenIH via /bandit/gc/mesh/sd@0 and
-\    /bandit/ATY,mach64_3DU, and expose /AAPL,boot-display (F-08 fix).
+\ 4. Patch OF 2.0f1 MESH do-cmd, add ATY,mach64 compatibility + AAPL,boot-display and
+\    AAPL,frame-buffer-address on /bandit/ATY,mach64_3DU before open-dev (F-19 fix),
+\    open bootIH & screenIH, and expose /AAPL,boot-display (F-08 fix).
 4BFD5205 FF836294 code!
+dev /bandit/ATY,mach64_3DU
+" ATY,mach64" encode-string " compatible" property
+" AAPL,address" delete-property
+0 encode-int " AAPL,boot-display" property
+82000000 encode-int " AAPL,frame-buffer-address" property
+device-end
 " /bandit/gc/mesh/sd@0" open-dev constant bootIH
 " /bandit/ATY,mach64_3DU" open-dev constant screenIH
 " devalias screen /bandit/ATY,mach64_3DU" eval
@@ -87,13 +93,10 @@ device-end
 
 \ 5. Load Copland Apple_MacOSPrep Partition 2 with vanilla OF claim, then set /bandit
 \    reg in-place to 0xF2000000 0x0D000000 (208 MB: 0xF2000000..0xFEFFFFFF) so NuKernel
-\    maps both Heathrow (0xF3000000) and Grackle PCI Config (0xFEC00000/0xFEE00000, F-13B),
-\    and relocate ATY,mach64_3DU PCI BAR0 (00:12.0 @ 0x10) to 0xF4000000 via Grackle Mech #1.
+\    maps both Heathrow (0xF3000000) and Grackle PCI Config (0xFEC00000/0xFEE00000, F-13B).
 load /bandit/gc/mesh/sd@0:2
 F2000000 pci-reg !
 0D000000 pci-reg 4 + !
-10900080 FEC00000 l!
-000000F4 FEE00000 l!
 
 \ 6. Install aligned /cpus/PowerPC,750 (mmu) and /memory claim shadows (F-09 fix) and go.
 dev /cpus/PowerPC,750
```

#### Line-by-Line Explanation (`gossamer_of20f1_powersurge_shim.fs`)

| Lines | Exact Forth Code | In-Depth Technical Explanation |
|---|---|---|
| `18` | `" disabled" device-type` | Changes `/platinum` from `" display"` to `" disabled"` so PowerSurge display enumeration does not treat the non-existent Platinum hardware on Beige G3 as a primary `"display"` device while keeping the node present for `PSMotherboard::updateDeviceTree(box=4)`. |
| `19` | `F1000000 encode-int 1000 +i F1800000 +i 400000 +i " reg" property` | Supplies `/platinum` with explicit control/aperture register ranges (`0xF1000000/0x1000` + `0xF1800000/0x400000`). Empirical test `task-1515` proved omitting `" reg"` causes `DFM-` `< IO System startup failure>` in `PSMotherboard`. |
| `62–64` | `\ 4. Patch OF 2.0f1 MESH do-cmd... (F-19 fix)...` | Documents the F-19 ordering constraint: `/bandit/ATY,mach64_3DU` properties must be configured *before* `open-dev` (`line 73`). |
| `66` | `dev /bandit/ATY,mach64_3DU` | Selects the Beige G3 ATI Rage II+ PCI device node (named `/pci/ATY,mach64_3DU` natively, now under `/bandit` after Section 3 renamed `/pci`). |
| `67` | `" ATY,mach64" encode-string " compatible" property` | Exposes `"ATY,mach64"` compatibility so Copland's ATI `ndrv` (`.Display_Video_ATI_mach64`) matches `/bandit/ATY,mach64_3DU` alongside its native device name. |
| `68` | `" AAPL,address" delete-property` | Removes any pre-existing OF `AAPL,address` property on the ATI node so Copland's device-tree / PCI property setup can create or update runtime addresses cleanly without property-creation conflicts. |
| `69` | `0 encode-int " AAPL,boot-display" property` | **Core F-19 fix #2a:** Marks `/bandit/ATY,mach64_3DU` itself with `"AAPL,boot-display"` **before** `open-dev`. During Copland boot, `FBufServer::InitializePlugIn` checks this property on the plugin's own NameRegistry entry (`0x21dc2b4..0x21dc2e4`) and sets `plugin->flags[+116] |= 1`, making `ATY,mach64_3DU` visible to `OldDisplay`'s `FBufGetFrameBuffers('boot', 1, ...)`. |
| `70` | `82000000 encode-int " AAPL,frame-buffer-address" property` | **Core F-19 fix #2b:** Binds the native `ATY,mach64_3DU` linear framebuffer base (`0x82000000`, assigned by OF on PCI `00:12.0` BAR0) directly onto `/bandit/ATY,mach64_3DU` **before** `open-dev` so it persists in `.properties` and is picked up cleanly by Copland's display stack without relocating BAR0 to `0xF4000000`. |
| `71` | `device-end` | Closes the active package edit context on `/bandit/ATY,mach64_3DU` cleanly before calling `open-dev` on `bootIH` (`line 72`) and `screenIH` (`line 73`). |
| `94–96` (vs Stage 23) | `load /bandit/gc/mesh/sd@0:2`, `F2000000 pci-reg !`, `0D000000 pci-reg 4 + !` | Keeps the native BAR0 assignment at `0x82000000` rather than writing `0xF4000000` via Grackle Mechanism #1 (`10900080 FEC00000 l! / 000000F4 FEE00000 l!` removed), matching `AAPL,frame-buffer-address = 0x82000000`. |

### 3.3 Change Set C: Documentation & Failure Ledger Updates

The following documentation files in `copland-os` were updated in sync with the F-19 resolution and F-20 isolation:
- [`documentation/testing/B2S_Standardized_Stress_Failure_Ledger.md`](../../testing/B2S_Standardized_Stress_Failure_Ledger.md): Promoted Failure F-19 to **DISSECTED & CLEARED LIVE (2026-11-28)**, removed 4 stale raw TTY control bytes (`\x00`/`\x03`) from the Stage 23 F-19 entry, documented `/platinum` `reg` requirement & `dev0_guard` non-necessity, and opened **Failure F-20** (`:PreemptiveSPI.c:540`).
- [`documentation/research/Copland_Project_Chronological_History.md`](../Copland_Project_Chronological_History.md): Appended **Stage 24** covering F-19 root causes, code changes, live verification, and F-20 isolation.
- [`documentation/progress/current-status.md`](../../progress/current-status.md), [`documentation/progress/development-log.md`](../../progress/development-log.md), [`CHANGELOG.md`](../../../CHANGELOG.md), and [`documentation/README.md`](../../README.md): Updated project milestone logs and documentation index.

---

## 4. Testing Matrix, Observed Logs & Verification Results

All DingusPPC runs executed in non-destructive scratch directories (`SDL_AUDIODRIVER=dummy`, `SDL_VIDEODRIVER=offscreen`, `AF_UNIX` serial socket `"dingussocket"`, ROM `1997-11 - 79D68D63 - Power Mac G3 desktop.ROM`) using `dingusppc-copland-src/build/bin/dingusppc`. Golden images (`copland_b2_outer_banks_winref_fix.img` and `copland_b2_1gb_tester.img`) remained strictly untouched; scratch copies applied only the tracked `F-11`, `F-12`, `F-13A`, `F-13B`, and `F-15A` patches unless explicitly testing a single variable.

### 4.1 Experimental Run Matrix

| Run / Task ID | Disk Image (Scratch Copy) | RAM Config | Shim & Patches Tested | LLNub / Boot Progression | Framebuffer Output | Verdict / Finding |
|---|---|---|---|---|---|---|
| `task-1372` | `winref_fix.img` | `64 MB` (`--rambank1_size 64`) | `test_f19_shim.fs` + `dev0_guard`, **0 ATI binary patches** | F-19 errors **gone**; `+6.01s` hits `:PreemptiveSPI.c:540` (`-2557`) & `:Errors.c:112` | `640×480` Mac OS logo (`frame_04_e7bf0fd24a3b.png`) | Confirms ATI `ATI_DAC_CNTL` + pre-`open-dev` `AAPL,boot-display` clears F-19 without ATI patches |
| `task-1429` | `winref_fix.img` | `64 MB` | Clean `test_f19_shim.fs`, **no `dev0_guard`** | Same clean progression: F-19 **gone**, `+6.03s` `:PreemptiveSPI.c:540`, `+9.13s` `:Errors.c:112`, `928` `/platinum` unmapped accesses | `640×480` Mac OS logo (`frame_04_09075551acf4.png`) | Proves `BanditDriver` `dev0_guard` is **not required** for F-19 |
| `task-1452` | `winref_fix.img` | `256 MB` (`128+128`) | Clean `test_f19_shim.fs`, no `dev0_guard` | `+1.50s` `Dispatcher: No kernel stacks available!` | `640×480` Mac OS logo (`frame_04_c19ec88e55ee.png`) | Confirms `winref_fix.img` lacks `MemAllocatorGlobals` 256 MB expansion |
| `task-1488` | `1gb_tester.img` | `256 MB` (`128+128`) | `PATCHES_1GB` (`F-11..F-15A`) + `test_f19_shim.fs` | `+1.54s` `Dispatcher: No kernel stacks available!` | `640×480` Mac OS logo (`frame_04_db6d0ec2ebc8.png`) | Confirms `copland_b2_1gb_tester.img` also uses the 64 MB `MemAllocatorGlobals` ceiling |
| `task-1501` | `1gb_tester.img` | `64 MB` | `PATCHES_1GB` + `test_f19_shim.fs` | F-19 **gone**; `+4.91s` `:PreemptiveSPI.c:540`, `+7.98s` `:Errors.c:112` | `640×480` Mac OS logo (`frame_04_c60dec068039.png`) | Reproduces clean F-19 clearance on `copland_b2_1gb_tester.img` |
| `task-1515` | `winref_fix.img` | `64 MB` | `test_f19_noplat_shim.fs` (`/platinum` `" reg"` deleted) | `+2.56s` `DFM-` `< IO System startup failure>` (`0` unmapped accesses) | `640×480` Mac OS logo (`frame_04_570f16793ff7.png`) | Proves `/platinum` requires `" reg"` for `PSMotherboard::updateDeviceTree(box=4)` |
| `task-1526` | `winref_fix.img` | `64 MB` | `0x01437c1c` trap (`b .`) at `:PreemptiveSPI.c:540` | Captured `r2 = 0x01475D3C`, `r3 = r4 = 0xFFFFF603`, `r1 = 0x0101F76C` | N/A (debugger trap) | Identified missing `"ProcessServer"` in `"Operating System:Runtime:Process Manager:"` (`nrNotFoundErr = -2557`) |
| `task-1545` **(Final)** | `winref_fix.img` | `64 MB` | Committed `gossamer_of20f1_powersurge_shim.fs`, **0 ATI patches, no `dev0_guard`** | `0` F-19 errors; `ATI` initialized `640×480` 8bpp; `+6.04s` `:PreemptiveSPI.c:540`; `+9.14s` `:Errors.c:112` | `frame_04_eb8ae6c21216.png` → **`frame_05_2d1492742de7.png`** (`+1.61s`, patterned desktop top strip) | **FINAL VERIFIED PASS for F-19** |

### 4.2 Observed Telemetry Highlights (`task-1545`)

- **Open Firmware Handoff:** All 92 shim lines applied cleanly with zero Open Firmware errors (`dev /bandit/ATY,mach64_3DU  ok`, `load /bandit/gc/mesh/sd@0:2  ok`, `go`).
- **ATI Rage Hardware Initialization:**
  - `atirage.cpp:206`: I/O space mapped (`0x00000400`)
  - `atirage.cpp:991..1000`: CRTC enabled `640×480`, `8 bpp with DAC palette`, `66.64 Hz` (`30.23 MHz` pixel clock), aperture `[0]` mapped at `0x82000000`.
  - `atirage.cpp:726/780`: 34 harmless unmapped aperture warnings at `002fce85.b` during `.Display_Video_ATI_mach64`'s VRAM sizing probe above DingusPPC's default `2 MB` (`gfxmem_size = 2`).
- **Disappearance of F-19 Signatures:** Zero occurrences of `"OldDisplay can't find a FrameBufferID"` or `"DMGetNextResolution failed, status == -2419"` across all post-fix captures.
- **Unmapped `/platinum` Probes:** 928 unmapped accesses (`0xF1000100..0xF10003A0`, `0xF1800000..0xF18E`, `0xF1A00000`) occur harmlessly at `76.664s` as Platinum driver probing fails gracefully on the `"disabled"` stub before `ATY,mach64_3DU` completes mode initialization.

### 4.3 Host Build & Regression Verification (`copland-os`)

Running `make -C copland-os check debug docs` after all edits completed:
- **CMake Release (`-O3 -DNDEBUG`) & Debug builds:** Passed cleanly (`0` warnings/errors).
- **CTest (`3/3` host tests):** `unit_local_diag_host`, `unit_b2s_drivers_host`, and `integration_usb_storage_os` all passed (`0.00 sec`).
- **Binary Tools Fixture (`tests/unit/test_binary_tools_fixture.py`):** Passed (`HFS classic injector + Rule 15 guard + elf2pef CFM hash verified`).
- **Python Syntax Lint (`py_compile`):** Passed across `tools/*/*.py`, `tests/unit/*.py`, `tests/integration/*.py`, `tests/regression/*.py`.
- **Markdown Link Integrity (`make docs`):** Verified `34` Markdown files with `0` broken relative links.
- *(Environment note: `powerpc-linux-gnu-gcc` is not installed in this Linux container, so `Makefile` automatically skipped PowerPC 601 `.pef` cross-compilation.)*

---

## 5. Failure F-20 Handoff Summary

Clearing F-19 exposed **Failure F-20** at `+6.04s` (`+4.91s` on `copland_b2_1gb_tester.img`):
- **Assert #1 (`0x0451`):** `Assert "status == noErr" Exception "exit" File ":PreemptiveSPI.c"; Line 540 #`
- **Fault Location:** `0x01437c1c` in `ProcessManager` (`PEF 0x1436400`), inside `_eGetToolboxCriticalSectionCount()`, immediately after calling `GetProcessManagerObject()` (`0x01436480`).
- **Register / Memory State (`task-1526`):** `r3 = r4 = 0xFFFFF603` (`-2557`, `nrNotFoundErr`), `r2 = 0x01475D3C` (`TOC + 0xAC` = `"ProcessServer"`, `TOC + 0xB8` = `"Operating System:Runtime:Process Manager:"`), stack `r1 = 0x0101F76C` (`LR` chain `0x688AA804`, `0x68F4E090`, `0x021FAE2E`, `0x012B5190`).
- **Next Step:** Trace why `_eGetToolboxCriticalSectionCount()` is invoked prior to `ProcessServer` registering in the NameRegistry (and verify behavior once the `MemAllocatorGlobals` 256 MB patch is applied alongside `F-11..F-15A`).

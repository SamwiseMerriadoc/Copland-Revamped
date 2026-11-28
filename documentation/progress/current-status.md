# Current Project Status

- **Date:** 2026-11-28
- **Active Stage:** **Beta Milestone B2 ("Outer Banks") — COMPLETE & CLOSED** | **Beta Milestone B2-S — IN PROGRESS**
- **Latest Verified State:**
  - **Beige G3 (`pmg3dt`, OF `2.0f1`) Failure F-19 Cleared Live (2026-11-28):** Fixed `ATI_DAC_CNTL` (`0x00C4`) monitor sense in DingusPPC (`atirage.cpp`) and added pre-`open-dev` `"AAPL,boot-display"` + `"AAPL,frame-buffer-address"` properties on `/bandit/ATY,mach64_3DU` in [gossamer_of20f1_powersurge_shim.fs](../../tools/boot/gossamer_of20f1_powersurge_shim.fs), clearing `OldDisplay` `-2419` with zero ATI driver binary patches and isolating Failure F-20 (`:PreemptiveSPI.c:540`, `ProcessServer` `-2557`).
  - **Beta B2 Closure:** `copland_b2_outer_banks_winref_fix.img` passed **5/5 consolidated 145 s escalating stress runs** (`601`, `604e`, `750`) with `0` LLNub faults, `5/5` MDB convergence, and `694 -> 752..754` HFS catalog growth (`Copland_Beta_Master_Document_v2.0_Outer_Banks_FINAL.pdf`, `copland_b2_outer_banks_v2.0_FINAL.zip`).
  - **Beta B2-S Progress:**
    - `gossamer_of20f1_boot_shim.fs` boots `pmg3dt` (OF `2.0f1`) cleanly into Copland's `Tertiary Loader`.
    - `B2S_Drivers.pef` (`19,648 B`, `17/17` hash-verified exports) implements MACE Ethernet, USB 1.0–3.1 Host Controller Bridge, and Flash Storage Block FTL.
    - `BlockStorageServer` Mapping Plug-In (`'BSIO'`) + `test_usb_storage_os_integration.c` passes end-to-end host OS integration with `B2S_Drivers`, `DeviceManagerServer`, and `LocalDiagnostics`.
    - DingusPPC `OhciUsb` PCI OHCI 1.0 controller (`devices/common/usb/ohci.{h,cpp}`) with `--usb_msc_img` host-backed write-through persistence passed `13/13` live checks on `pmg3dt` and booted cleanly alongside Copland on `pm7500` (`0` faults).
  - **Audit Remediation & Permanent Rules:** Locked in **19 Permanent Project Rules** (Rules 14–19 added from independent adversarial review); added asset-free synthetic HFS + PEF CI fixture test (`test_binary_tools_fixture.py`), enforced `src != dst` guards in image patchers, removed hardcoded `/working_dir` paths, synced `dingusppc_copland.patch` with GPL-3.0 header, and fixed live stress halt classification.
  - **Verification Gate (`make check` + `make debug`):** `9/9` PPC601 PEFs (`-Werror`), `3/3` host CTests (Release & Debug), synthetic HFS/PEF fixture PASS, Python lint PASS, and `30` Markdown files verified with `0` broken links.

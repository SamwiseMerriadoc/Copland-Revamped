# Copland OS — MVP & Milestone Roadmap

| Milestone | Codename / Focus | Status | Exit Criteria & Verified Proof |
| --- | --- | --- | --- |
| **M0 / Pre-Alpha** | Repository & Baseline (`M1–M4`) | **COMPLETE** | Standalone 60 s boot (`copland_standalone_v3.img`), 694-entry HFS manifest, 15-volume Deconstruction Series (`513 pp.`). |
| **M1 / Alpha** | Toolchain & Diagnostics (`A1–A4`) | **COMPLETE / CLOSED** | 8/8 PPC601 PEFs, `LocalDiagnostics.pef`, 5/5 regression gates, `Copland_Alpha_Master_Document_FINAL.pdf` (`106 pp.`). |
| **M2 / Beta B1** | **Tidewater** | **COMPLETE / CLOSED** | Debugger-free standalone desktop boot + HFS writes (`694->701`), `elf2pef.py v3.0` 56-byte CFM Trampoline entry verified on PPC601. |
| **M3 / Beta B2** | **Outer Banks** | **COMPLETE / CLOSED** | 4-CPU matrix (`601/604/604e/750`), `List.cp` + `FSObject.cp` + `Copy.cp:1463` + `WindowReference.c:328` surgical patches, **5/5 consolidated 145 s stress survival** (`0` LLNub faults, `5/5` MDB sync), 6/6 raw 1 MB BootROMs, `Copland_Beta_Master_Document_v2.0_Outer_Banks_FINAL.pdf`. |
| **M3-S / Beta B2-S** | **Gossamer & Modular I/O Drivers** | **IN PROGRESS** | `gossamer_of20f1_boot_shim.fs` (`Tertiary Loader` reach), `B2S_Drivers.pef` (`17/17` exports: MACE/USB/Flash FTL), `BlockStorageServer` USB-MSC OS integration test, DingusPPC `OhciUsb` PCI OHCI 1.0 controller + `--usb_msc_img` (`13/13` live on `pmg3dt`, clean coexistence on `pm7500`). Next: `B2S_Drivers.pef` MMIO binding to `OhciUsb` `BAR0` & Gossamer `Tertiary Loader -> NuKernel` handoff. |
| **M4 / Beta B3** | **68k Compatibility & System 7.5.5 Apps** | **PLANNED** | Classic 68k execution environment & System 7.5.5 compatibility layer. |
| **M5 / Beta B4** | **Hardware Parity, Isolation & Soak Verification** | **PLANNED** | Full driver parity for target PowerPC hardware; verification of complete memory isolation between the Classic environment and NuKernel; passing an exhaustive stress test suite without a single kernel panic or memory leak; native QuickDraw GX & OpenDoc live document containers. |

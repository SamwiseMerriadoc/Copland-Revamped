# Copland OS MVP Roadmap & Milestones

| Milestone | Name | Status | Summary |
| --- | --- | --- | --- |
| **M0 / Pre-Alpha** | Repository & Baseline (`M1–M4`) | **COMPLETE** | Standalone 60s boot (`copland_standalone_v3.img`), 694-entry HFS manifest, 15-volume Deconstruction Series (`513 pp.`). |
| **M1 / Alpha** | Toolchain & Diagnostics (`A1–A4`) | **COMPLETE / CLOSED** | 8/8 PPC601 PEFs, `LocalDiagnostics.pef`, 5/5 regression gates, `Copland_Alpha_Master_Document_FINAL.pdf` (`106 pp.`). |
| **M2 / Beta B1** | **Tidewater** | **COMPLETE** | Debugger-free standalone desktop boot + HFS writes (`694->701`), `elf2pef.py v3.0` 56B CFM Trampoline live-proven on PPC601. |
| **M3 / Beta B2** | **Outer Banks** (`+ B2-S`) | **IN PROGRESS (Not Closed)** | 4-CPU matrix (`601/604/604e/G3-750`) PASS; `List.cp` + `FSObject.cp` patched (Phase 3 reached); 14/14 G3/G4/G5 PDFs ingested; 6/6 raw 1 MB BootROMs extracted; Gossamer `pmg3dt` test boot logged. |
| **M4 / Beta B3** | 68k Stack & System 7.5.5 Compatibility | **LOCKED / NEXT** | Resolve Phase 3 `TCopy::ResolveDiskSpace()`, stabilize 68k Classic stack & System 7.5.5 app compatibility. |
| **M5 / Beta B4** | Prototype SDK & Soak Test | **LOCKED / NEXT** | Reproducible SDK, cross-platform CI, and long-running soak validation. |

# Outstanding Blockers

> **Beta B2-S closed 2026-11-30 by decision ([ADR-0008](../decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md)).** Items 1–3 are **Beta B3 "Piedmont" closure gates** (all must be completed/solved before B3 can close); item 5 (Failure F-23) is **deferred to Beta B3**; item 4 is carried forward. B3 opens with a standardized **15-stage** stress test suite reproducible by any tester outside the original environment.

1. **[B3 closure gate — PageAllocator swap] `DefaultAllocator.c:168` on Injected `PageAllocator.pef` (`pmg3dt`):** A reconstructed `PageAllocator.pef` injected with [hfs_inject_pef.py](../../tools/image-analysis/hfs_inject_pef.py) into a scratch copy of `copland_b2_1gb_tester.img` loads under Copland's CFM, then hits `0x0451` `Assert "err == noErr"` at `:Allocators:Default:DefaultAllocator.c` line `168`. This reproduces live with both the `elf2pef v3.0` (`4,768 B`) and `v3.1` (`5,264 B`) builds (2026-11-29).
   - **`DISPROVEN`:** the v3.0 Saved-LR rewriter clobber ([ADR-0007](../decisions/architecture-decision-records/ADR-0007-cfm-entry-thunks.md)) as the cause.
   - **`VERIFIED`:** all 15 imports match the ADR-0006 ground truth.
   - **`UNKNOWN`:** which `PageAllocator` call returns the error (for example a `PageAllocatorCreateArgs` layout or expected-export mismatch).
2. **[B3 closure gate — in-guest driver binding] In-Guest `B2S_Drivers.pef` Bind to `OhciUsb`:**
   - **Built:** `B2S_Drivers.pef` (`22,864 B` under `elf2pef v3.1`, `24/24` exports incl. `TheDriverDescription` `'mdev'`, `DoDriverIO`, `B2S_NdrvInit`).
   - **Passing:** hardware `OhciUsb` `BAR0` (`13/13` via [run_b2s_ohci_usb_probe.py](../../tests/integration/run_b2s_ohci_usb_probe.py), `6/6` alongside `pm7500` via [run_b2s_pm7500_ohci_boot.py](../../tests/integration/run_b2s_pm7500_ohci_boot.py)), and live PowerPC `B2S_Drivers.pef <-> OhciUsb BAR0 (0x81800000)` via [run_b2s_pef_ohci_live.py](../../tests/integration/run_b2s_pef_ohci_live.py).
   - **`VERIFIED` live on 2026-11-29 with the uncommitted `B2S_NdrvInit` NameRegistry probe:** Copland's CFM loader resolves the module's `NameRegistryLib`/`Debugger` imports and `DFMInit` calls `B2S_NdrvInit` through its CFM entry thunk. The probe then logs `B2S_NdrvInit lookup err=FFFFF60A` (`-2550`; `nrPathNotFound` per Apple's `NameRegistry.h`, `STRONGLY SUPPORTED`) for both hard-coded paths (`Devices:device-tree:bandit:pci1045,c861` and `…:pci:pci1045,c861`).
   - **`HYPOTHESIS`:** a native driver should take its `RegEntryID` from `DoDriverIO` `kInitializeCommand` `DriverInitInfo` rather than look up a path.
   - **Still open:** NuKernel virtual I/O mapping (`AAPL,address`), `BlockStorageServer` USB-MSC registration.
3. **[B3 closure gate — `BSStoreRW`] Exported 64-bit Argument ABI Mismatch:** `BSStoreRW(BSStoreRecord *, uint64_t, …)` is exported by `BlockStorageServer.pef`, but SysV PPC32 and Apple PowerPC assign `uint64_t` arguments to different GPRs. The CFM entry thunk cannot bridge this ([ADR-0007](../decisions/architecture-decision-records/ADR-0007-cfm-entry-thunks.md)). No CFM caller has been exercised yet.
4. **[Carried forward] CI Parity Pending:** Windows 11 CI workflows remain unexecuted on a native Windows runner. After `main` was pushed to GitHub on 2026-11-29, no Actions runs appeared for any workflow (cause `UNKNOWN`).
5. **[Deferred to Beta B3] F-23 (Candidate) — Monitors CP Colour-Depth Change Crash:** selecting *Grays* in Monitors CP (with GXSlidemaster running) triggers `WindowNudging.c:685/397` asserts and an unhandled `kTrapException (0x700)` loop on both `pm7500` and `pmg3dt` (`STRESS-07`, 2026-11-30). Isolated, not dissected; see the [failure ledger](../testing/B2S_Standardized_Stress_Failure_Ledger.md) and [evidence](../testing/evidence/F23_candidate_2026-11-30.json). Rule 22 deep dive due on dissection/clearance.

> **Cleared Historical Blockers (Superseded 2026-11-29):**
> - Beige G3 `MeshHeathrow` abort (`tools/scripts/dingusppc_copland.patch`).
> - Gossamer OF `2.0f1` `ATY,mach64_3DU` shim (`gossamer_of20f1_powersurge_shim.fs`).
> - Phase 3 `120 MB` `Copy.cp:1463` / `MemoryTempMem.c:96` disk exhaustion (`tools/image-analysis/b2s_golden_patcher.py`).
> - `> 128 MB` `gGrandCentralBase` HTAB eviction (`F-22`).
> - **`pmg3dt` `32 MB` guest RAM floor:** [gossamer_of20f1_powersurge_shim.fs](../../tools/boot/gossamer_of20f1_powersurge_shim.fs) now sets `mem-bump = min(size of the first /memory "reg" bank / 2, 0x02000000)`; `32+0 MB` desktop boot verified with `0` LLNub events.
> - **`pm7500` `STRESS-13` `NB TeardownATConfig - gConfigor is not NULL`:** `BASE-OpenTptATalk-TeardownATConfig` in [b2s_golden_patcher.py](../../tools/image-analysis/b2s_golden_patcher.py) NOPs the `dprintf` call; `STRESS-13` `SURVIVED` with `0` faults on `pm7500` `128 MB` `601`. This suppresses the message; the `gConfigor` state at teardown is not root-caused.
> - **`elf2pef` silent `Kernel` import default, 32-byte import frame and Saved-LR rewriter:** fixed in `elf2pef v3.1` ([ADR-0007](../decisions/architecture-decision-records/ADR-0007-cfm-entry-thunks.md)).

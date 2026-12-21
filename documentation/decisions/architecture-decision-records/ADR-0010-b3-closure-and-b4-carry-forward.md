# ADR-0010: Beta B3 "Piedmont" Closure and Carry-Forward to Beta B4 "Appalachia"

## Status
**Accepted (2026-12-08).** Owner decisions 1–4 and the G3 identity approach (Option B) were all answered on 2026-12-08, and B3 closed the same day: the closure conditions below are met — FBB-10 and FBB-11 fixed and verified on both machines, and the full CST passed on all current builds with 0 unexpected (`pm7500` run `20261208_164256`, `pmg3dt` run `20261208_164450`, `pm7100` run `20261208_164642`). Final images promoted with canonical R1 `68kExceptionVectors.pef` `e9faf417…`: `pm7500` `aa291f15…`, Gossamer `055017bc…`, `pm7100` rebuilt `c617c994…` (pre-closure goldens kept as `*.pre_b3c.img`).

## Context
Beta B3 opened on 2026-11-30 with three closure gates ([ADR-0008](ADR-0008-b2s-closure-and-b3-deferrals.md)), the owner's 68K "done" definition ([blockers.md](../../archive/progress/blockers_to_2026-12-17.md) item 6, archived 2026-12-17) and her rule of 2026-12-03: gates G1–G3 plus a full CST with zero failures on the final images.

On 2026-12-07/08 a closure pass re-ran the native comparison (A-01…A-10) on the promoted images (`pm7500` `83b9a155…`, Gossamer `38e47c13…`). The results are in the [failure ledger](../../failures/LEDGER.md), "B3 Native Comparison", closure-pass table.

## State at the closure pass

### Closure gates (ADR-0008)
| Gate | State | Evidence class |
| --- | --- | --- |
| G1 PageAllocator swap | The rebuilt `PageAllocator.pef` boots with no `DefaultAllocator.c:168` on both machines. It was tested by injection into scratch copies; **the golden builder does not install it**, so the promoted images still run D11E4's own allocator. | `VERIFIED` (runs `20261206_004731`, `20261206_010501`) |
| G2 In-guest driver binding | `B2S_Drivers` binds through `DoDriverIO(kInitializeCommand)` and probes OHCI on `pmg3dt` (B2 tester image and B3 Gossamer image, 128 and 256 MB). **The golden builder does not install it.** | `VERIFIED` (blockers.md item 2) |
| G3 `BSStoreRW` | Full D11E4 rebuild of `BlockStorageServer`, **in the promoted images** since 2026-12-06. | `VERIFIED` |

**Owner decision 1 — answered (2026-12-08):** "Yes they count as passed and can move forward." G1 and G2 count as passed on the strength of the injected-image runs; neither library has to ship in the B3 images.

### 68K / System 7.5.5 comparison (closure pass)
Matches 7.5.5 on both machines: every program launches and quits; ClarisWorks document round trip; TattleTech (names the machine on `pm7500`); BusErrProbe; ResEdit System Copy; recovery after a crash (A-10). Lemmings and MacDraw Pro pass once the harness seeks the arrow pointer before clicking (harness fix, not an OS change).

Open defects found by the pass (numbers are the owner's to give):
- **Disinfectant full scan crashes on `pm7500`** ("error of type 1"); passes on `pmg3dt`. **Root cause in D11E4 (`VERIFIED`):** `Resources` `NewFile` builds each file's classic in-memory ("shadow") resource map with `typeListOffset` = 0 and an uninitialised header, so a program that walks the map itself (Disinfectant) scans heap memory. Whether it crashes depends on heap layout, which the ResEdit shim changed (`STRONGLY SUPPORTED`). A 14-word in-place `Resources` patch that makes the maps valid empty maps passes A-09 on `pm7500` (scratch, run `20261208_050834`). **Owner decision 3 — fix approved (2026-12-08):** "Go ahead with the Disinfectant fix." It is in the golden builder (`install_resources_shadow_map`, under `--classic-compat`); numbered **FBB-10** by the owner (2026-12-08); cleared on the staged images on both machines ([FBB-10 Deep Dive](../../failures/FBB-10_disinfectant-shadow-map.md)).
- **MacDraw Pro: Cancel in the first-launch dialog crashes on both machines** (error −2,418; `pm7500` run `20261208_030820`, `pmg3dt` run `20261208_062456`). Both 7.5.5 references quit cleanly. **Cause (`VERIFIED`):** MacDraw keeps the dialog record in a stack frame and quits with the dialog still open; Copland's quit path (our FBB-6 hide, and without it D11E4's `TERM_Windows`) reads the record after the native `ExitToShell` path has reused that stack memory. **Owner decision 4 — answered (2026-12-08):** numbered **FBB-11**; fix = option B (patch Apple's Windows code so the quit-time window walks skip dead stack-resident windows). Cleared on the release candidates on both machines (`pm7500` run `20261208_111053`, `pmg3dt` run `20261208_113827`; [FBB-11 Deep Dive](../../failures/FBB-11_macdraw-cancel-stack.md)).
- **Beige G3 reported a Power Mac 7200** in Gestalt `'mach'` (108). Cause (`VERIFIED`): the G3 Open Firmware shim replaces the root `compatible` with "AAPL,7200" because D11E4's `PSMotherboard` (`notificationHandler`, code `+0x6C10..0x6CF4`) compares only the first string of the root `compatible` with five PowerSurge names (`CStrCmp`) and otherwise sets board type 0, which ends in "IO System startup failure" (F-10). **Owner decision (2026-12-08): Option B.** The shim keeps the native root `compatible`; `PSMotherboard` on the Gossamer image only also accepts "AAPL,Gossamer" as board type 4 (the type the G3 gets today); `GestaltHardware` reads "AAPL,Gossamer" → 510 directly (the earlier CPU-type rule is dropped). Then the required testing (G3 boot with TattleTech/About naming the machine, and the full CST batch). **Option D** — a project-authored C99 Beige G3 motherboard expert replacing `PSMotherboard` and the shim's PowerSurge renames — is the full fix and goes to B4, because later G3 and G4 models must be supported.

### Carried forward (proposed)
| Item | Proposal |
| --- | --- |
| FBB-9 (TattleTech quit) | Provisional fix; re-run at B4 start as the owner set. **Done: the re-run executed 2026-12-08 (A-04 ×30 on the B4 image, 30/30 CLEAN, P ≈ 1.5%); the owner finalized it CLEARED 2026-12-09 ([FBB-9 Deep Dive](../../failures/FBB-9_tattletech-quit.md)).** |
| HyperCard: System menu difference, late Finder repaint | Known differences; carry to B4. **Update 2026-12-20 (B4 row 3.6):** the late repaint had already been cleared on 2026-12-06 by the per-process Windows-lookup cache (X-HCQ3 `20261206_151835`: fully drawn 2 s after quitting), and it stays cleared on the B4 batch-2 staged image (X-HCD `20261220_161021`). The menu sizing with a nil port is fixed in batch 2 (op `coremenu_nilport_wmgr`). Adding the System menus is built but deferred by the owner until HyperCard's AddColor dialogs have been tested. |
| D10 (Disinfectant disk popup drawn as text) | Known difference (owner 2026-12-04). |
| D11 (Osaka resource fork) | Not a defect: damaged in Apple's own D11E4 archive. |
| D7/D9 (classic control panels) | Dropped (owner 2026-12-02). |
| USB-MSC store publication | **Moved back into B3** (owner 2026-12-08: done before moving to B4). **Done 2026-12-08 (`VERIFIED`, `pmg3dt`):** the USB volume mounts on the Finder desktop ([USB-MSC Block Storage Publication](../../research/findings/USB_MSC_Block_Storage_Publication.md)); opening/copying/eject and `pm7500` go to B4. |
| 68K stub header location | B4 toolchain work (owner decision pending). |
| Machine-model work (6100/8100/7200/8500/9500) | Continues in B4 (item 2). |
| Beige G3 motherboard expert (G3 identity Option D) | **Removed from B4 — demoted to a side project (owner 2026-12-09): to be pursued should resources allow; not B4 scope; no implementation without owner re-authorization.** Was B4 (owner 2026-12-08): own C99 expert replacing `PSMotherboard` on Gossamer; basis for later G3/G4 models. **Update 2026-12-20 (owner): expanded into the Universal Motherboard Expert (UMBE), placed in Gamma Dev GD1 ([study](../../research/findings/Universal_Motherboard_Expert_Feasibility_2026-12-20.md), [phase 0](../../research/findings/Universal_Motherboard_Expert_Phase0_2026-12-20.md)); the study finds an expert necessary but not sufficient for later G3/G4 models.** |

**Owner decision 2 — answered (2026-12-08):** accepted mostly as is; USB storage publication is done before moving to B4. The full CST must include the MacDraw (FBB-11) and Disinfectant (FBB-10) fixes.

## Proposed decision
B3 closes when: (a) the two open defects above are fixed or carried forward by the owner; (b) the G3 Gestalt fix and any shim fix are in images promoted after a full CST on all current builds (`pm7500`, `pmg3dt`, `pm7100`) with 0 unexpected; (c) Owner decisions 1–4 are answered.

## Consequences
- B4 "Appalachia" opens with the carry-forward list above and its own exit gate (ADR-0009, Python removal).
- The F-Series stays one continuous Beta sequence into B4 (owner 2026-11-30).

## References
- [ADR-0008](ADR-0008-b2s-closure-and-b3-deferrals.md), [ADR-0009](ADR-0009-python-deprecation-and-native-tooling.md)
- [blockers.md](../../progress/blockers.md), [failure ledger](../../failures/LEDGER.md), [comparison plan](../../testing/B3_Native_7.5.5_Comparison_Plan.md)

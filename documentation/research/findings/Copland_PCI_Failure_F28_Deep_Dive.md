# Copland D11E4 Beta B3 — PCI Power Mac Failure F-28 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-F28-REPORT`  
**Date:** 2026-12-07  
**Target Platform:** PCI Power Macs on DingusPPC: `pm7500` model rows 7500/100 (601), 8500/120 and 9500/120 (604, 9500 with the stand-in Mach64 FCode ROM), 7200/75 (601); NuBus/PDM machines are not affected below their 264 MB hardware limit  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont", staged image `build/staging_models/gh_pm7500.img` sha256 `3061a7c4…`; local fix candidate `build/staging_models/f28i_pm7500.img` `0a3b821a…`)  
**Status:** **FAILURE F-28 DISSECTED AND CLEARED LIVE (`VERIFIED`)** — owner Option 1, sized per image (owner, 2026-12-07 ~20:55); in `b2s_golden_patcher.py --classic-compat` (1024 MB for the `pm7500` image, 768 MB for the Beige G3 image, `--ram-ceiling-mb` for others) and stripped by the 7100 builder; full CST on all current builds PASS with the updated emulator patch (`88503546…`): `20261207_222520` (`pm7500`), `20261207_222714` (`pmg3dt`), `20261207_222904` (`pm7100`), CST-15 included, UNEXPECTED 0; **promoted** (`pm7500` `83b9a155…`, Gossamer `38e47c13…`, `pm7100` `4a639a07…`). The separate limit above ~600 MB is **F-29** ([deep dive](Copland_PCI_Failure_F29_Deep_Dive.md))  

---

## 1. Executive Summary

**Symptom (VERIFIED).** A PCI Power Mac with more than about 340 MB of RAM does not boot. On the 7500 the
threshold lies between 336 MB (run `20261207_175945`, hardware probe `SUITE END pass=3 fail=0`) and
344 MB (run `20261207_180045`, no `SUITE END`). About 2.2 s into the kernel the nub receives the 0x0451
DebugStr `Dispatcher: No kernel stacks available!`. PC and LR are in `KernelDispatcher` (0xC0005790) and
CTR is the `CreateArea` system-call entry (0xC01D18F8). Then the boot loops on
`ExceptionHandling: No kernel stacks available!` (24,000+ halts). NuBus/PDM machines boot at their
264 MB maximum, so they never reach the threshold.

**Root cause (STRONGLY SUPPORTED mechanism, VERIFIED pieces).** `InitializeMemorySystem` →
`InitializePageMappings` → `MakeStaticMapping` maps every general-purpose RAM page a second time
into the kernel's static window. `AddPageMapping` stores a page's first mapping inline in its
physical-page descriptor. Every extra mapping costs 12-byte records from `PoolAllocateKernel`, and
`PreallocatePageMappings` allocates up to two per page. All of this runs **before `InitializeStacks`**.
The kernel-resident pool's early memory is two **fixed 1 MB static buffers** in the data-only
library `MemAllocatorGlobals`. D11E4 ships them at 256 KB each; the B2-S baseline patch
(`_patch_mem_allocator_globals` / `_patch_mem_allocators`, history Phase 6) already raised all four to 1 MB
after the same `Dispatcher: No kernel stacks available!` stopped 128 MB boots (chronological history,
Phase 6 item 3), so F-28 is the same limit met again at a larger RAM size (VERIFIED from the patcher and history). When they run out, the pool grows through `CreateArea`, which is a
system call. The dispatcher has no kernel stacks yet, so the call fails. 2 MB ÷ 24 B per page ≈
87,381 pages ≈ 341 MB, which matches the measured threshold.

**Fix (owner decision 2026-12-07 18:15: "F-28, go with Option 1").** Enlarge the early pool. Raising
only the size constant is **DISPROVEN** (it overruns the static buffers at every RAM size). The working
fix resizes the buffers in `MemAllocatorGlobals` (section size + export offsets) and raises the
matching size constants in `MemAllocators`. With both kernel-resident buffers at 4 MB, the 7500 boots
at 384, 512 and 1024 MB, and the 8500, 9500 and 7200 boot at their high-RAM sizes (§4). The fix costs
memory that stays reserved, so the owner tied the size to each machine's physical maximum: the
smallest tested sizes are **4+3 MB for 1024 MB** (7500/7200/8500 image, +5 MB), **3+2 MB for 768 MB**
(Beige G3 image, +3 MB) and 4+4 MB for 1280 MB (a future 9500 image, +6 MB). NuBus machines cannot
exceed 264 MB and do not get the fix (the enlarged section would stop them at 24 MB, §5). The 7500 still
boots at its 32 MB minimum.

**Two further limits found while verifying the fix (not part of F-28).**
1. **Above 512 MB:** the File Manager cache creates one kernel event group per buffer-header lock,
   and the kernel's `EVNT` ID category is capped at 32,767. At 1024 MB `CreateLock` returns −108
   (memFullErr) with the category full (VERIFIED). Numbered **F-29** by the owner and fixed by raising
   the maximum to 131,072 ([F-29 Deep Dive](Copland_PCI_Failure_F29_Deep_Dive.md)).
2. **1536 MB (9500 hardware maximum):** the static RAM window starts at 0x70000000 and must end at or
   below kernel code at 0xC0000000. That leaves exactly 1280 MB (VERIFIED by live read at 1280 MB);
   1536 MB stops early in the kernel (STRONGLY SUPPORTED). **1280 MB is the measured practical
   ceiling** of this kernel layout; 1536 MB is out of scope until ports to newer PowerPC processors
   (owner, 2026-12-07).

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

| Hypothesis | Test | Result |
|---|---|---|
| The ">256 MB failure" on PDM machines (6100 at 264 MB) | First PDM rows booted the pm7500 image (no PDM driver partitions); re-run with the 7100-builder image | PDM rows pass at maximum RAM; the PDM failure was an invalid run (DISPROVEN) |
| The limit is 256 MB | 7500 at 288 MB (`20261207_165816`), 320 MB (`165716`) and 336 MB (`175945`) pass | DISPROVEN; the threshold is ~340 MB |
| `InitializeStacks` runs but its pool is too small | gdb hardware watchpoint on the small-stack pool word (physical 0xC86020): at 320 MB the first write is from pc 0xC0018E40 (`InitializeStacks`+0x30, `WRITE val=04000000`); at 384 MB there is no write before the failure (`watch320.log`/`watch384.log`, runs `20261207_174803`/`174336`) | DISPROVEN: `InitializeStacks` never runs at 384 MB |
| Option 1 by size constant only: kernel pool page space 0x100000 → 0x800000 (test A) | `f28a_pm7500.img` at 384 MB (`20261207_183244`, `183945`) and 320 MB (`184144`) | DSI at `FormatChunk`+0x198 writing the `'spec'` end sentinel at 0xC4847000, in `InitializeKernel → PoolInitializeEarly → _eMemAllocatorsInitializeEarly → _eMemCreateAllocator → DefaultAllocator_Create → BigBlockAllocator_Create → FormatChunk`; fails at both sizes (DISPROVEN) |
| Same, 2 MB (test C) | `f28c_pm7500.img` at 384 MB (`20261207_184652`) | `inAllocator->magic == kMemAllocatorMagic` assert storm (4,707 halts): the chunk overruns the next static buffer (DISPROVEN) |
| The 1024 MB failure is the pools' 10 MB growth cap (MemCreateAllocator 0x80000/0xA80000) | Tests F (kernel pool cap 0xA80000 → 0x2080000, `20261207_191207`) and G (both pools, `191956`) | Same `CreateFSLock` failure (DISPROVEN) |
| A smaller fix: enlarge only the page-space buffer, or 6 MB total | Tests J (1+4 MB, `20261207_194740`), K (2+4, `195357`), L (3+3, `195958`) at 1280 MB | Original F-28 signature returns in all three; 4+4 MB passes (minimum for 1280 MB) |

### 2.2 Call chain and the 12-byte mapping records (`VERIFIED`)

Binaries (extracted read-only from the staged image; decompiler output stays in `build/ghidra/`):

| Fragment | SHA-256 prefix | Relevant functions (code-section offsets) |
|---|---|---|
| `KernelCore` | `8181a099…` | `InitializeKernel` (0x16F90; calls the `PoolInitializeEarly` glue at static 0x1005F338 from 0x10017000), `AddPageMapping` 0x25A04, `PreallocatePageMappings` 0x258F4, `PlaceStaticMapping`, `_scCreateEventGroup` 0xB684, `CreateID` 0x199F0, `CreateIDCategory` 0x19DD0 |
| `MemAllocators` | `88fd6242…` | `_eMemAllocatorsInitializeEarly` 0x42A0 (code section at file+0xDA0) |
| `MemAllocatorGlobals` | `85749f21…` | data only, 368 B file |
| `DefaultAllocator` | `09c0c4ee…` | `DefaultAllocator_Create` 0x0 |
| `BigBlockAllocator` | `a0086b73…` | `FormatChunk` 0xC24, `BigBlockAllocator_Create` 0x1FDC |
| `PageAllocator` | `5c736f96…` | `Grow` 0x278, `PageAllocator_AttachSparseArea` 0x1A50, `CreateAreaLocal` 0x0 |

- Runtime: KernelCore code base 0xC0002000, TOC r2 = 0xC4030E90 (physical 0xC76E90), SDR1
  0x0140003F (4 MB HTAB at 20 MB) at both 320 and 384 MB.
- `InitializeKernel` builds `{1, *(r2−2536), *(r2−2532), r2+1080, *(r2−2524)}` and calls
  `PoolInitializeEarly` *before* `InitializeMemorySystem` and `InitializeStacks`.
- `_eMemAllocatorsInitializeEarly` creates two kind-5 (Default) allocators:
  `MemCreateAllocator(5, 0x7C, 0, 0x80000, 0xA80000, 0x1000, {spaceA, 0x100000, 0, 0, spaceB, 0x100000}, name)`
  for the kernel-resident pool, and the same with flags 0x3C for the resident pool.
- `DefaultAllocator_Create` = BigBlock allocator over the first space + `PageAllocator_Create` over
  the second + `SmallBlockAllocator` on top of the page allocator.
- `AddPageMapping`: if the descriptor's inline slot is empty the mapping is stored inline; otherwise
  the inline mapping and the new one move into 12-byte records taken from the caller's preallocated
  list. `PreallocatePageMappings` does `PoolAllocateKernel(0xC, 1)` once, and twice when the page
  already has an inline mapping.
- PC sampler at 384 MB: the kernel is in `InitializePageMappings`/`MakeStaticMapping`/`MapPageSync`
  when the pool runs out (`pc384.txt`); at 1536 MB samples include `MakeStaticMapping` and `MapPageSync`.
- Failure capture (run `20261207_174336`, 8 captures): `Dispatcher: No kernel stacks available!`,
  PC/LR `KernelDispatcher` 0xC0005790, CTR `CreateArea` 0xC01D18F8, process id 0 (kernel, pre-task).

### 2.3 The early pool is static storage in `MemAllocatorGlobals` (`VERIFIED`)

PEF header: one data section, `totalSize` **0x400008** after the B2-S baseline patch (D11E4 original
0x100008 = 4 × 256 KB), `unpackedSize` 4, packed size 1 (zero-fill);
image offset of the fragment in `gh_pm7500.img`: 0xFBB600 (unique match). Loader export table:

| Export | Section offset (B2-S baseline; D11E4 original in brackets) | Size |
|---|---|---|
| `ggDefaultGlobalSysAllocator` | 0x000000 | 8 B |
| `ggKernelResidentBigBlockSpace` | 0x000008 (0x000008) | 1 MB (256 KB) |
| `ggKernelResidentPageSpace` | 0x100008 (0x040008) | 1 MB (256 KB) |
| `ggResidentBigBlockSpace` | 0x200008 (0x080008) | 1 MB (256 KB) |
| `ggResidentPageSpace` | 0x300008 (0x0C0008) | 1 MB (256 KB) |

The `0x100000` arguments in `_eMemAllocatorsInitializeEarly` are the sizes of these buffers, used as
the allocators' first chunks. That is why test A wrote 7 MB past the section (the boot stack is at
≈0xC4498000) and test C overran the neighbouring buffer. Growth beyond the buffers goes through
`PageAllocator` `Grow`/`AttachSparseArea` → `CreateAreaLocal` → `CreateArea`, a system call.

Sizing law (STRONGLY SUPPORTED): B2-S kernel-pool total 2 MB ⇒ 341 MB (D11E4's 512 KB ⇒ ≈ 85 MB, consistent with B2-S's 64 MB pass / 128 MB failure); 4+4 MB passes at 1280 MB, 3+3 / 2+4 / 1+4
fail at 1280 MB ⇒ about 24 B of kernel-resident buffer per RAM page (two 12-byte records), i.e.
≈ 6 KB per MB of RAM plus overhead.

### 2.4 Separate limit above ~600 MB: kernel `EVNT` ID category → F-29

Moved to the [F-29 Deep Dive](Copland_PCI_Failure_F29_Deep_Dive.md): the File Manager cache's buffer locks
fill KernelCore's `'EVNT'` ID category (maximum 32,767) above roughly 600 MB; `CreateLock` returns −108.

### 2.5 Static window placement and the 1280 MB ceiling (`VERIFIED` / `STRONGLY SUPPORTED`)

- `PlaceStaticMapping` reserves one kernel range of exactly the RAM size, trying 256 MB-aligned bases
  from a start value until the address wraps, then falls back to `AddSpaceElementToList`; the chosen
  base is stored in the global behind TOC slot ff34 (runtime pointer 0xC4030B4C → 0xC403F9DC).
- Live read on the 9500 at 1280 MB (probe image from run `20261207_193855`): base **0x70000000**.
  0x70000000 + 0x50000000 = 0xC0000000, the start of kernel code; the stack area begins at 0x60000000.
- At 1536 MB (runs `20261207_190317`, `193955`): no nub traffic at all; PC samples spin in
  `LLNubDriver_SendPacketStart` (0xC0055F24–0xC0055F40) and 0xC0008AE8–AEC after `MakeStaticMapping`. That a
  1.5 GB window cannot be placed in the 1280 MB gap and collides with other kernel mappings is
  STRONGLY SUPPORTED, not traced instruction by instruction.
- Theoretical maximum (owner question): the kernel counts RAM in 32 bits, so the absolute ceiling is
  just under 4 GB (VERIFIED from `CalculatePhysicalRAMSize`); the practical ceiling of the D11E4
  virtual layout is the 1280 MB gap (measured).

## 3. Code, Shim, or Patch Changes

**Golden patcher** (`tools/image-analysis/b2s_golden_patcher.py`, applied under `--classic-compat`):

| Lines | Change |
|---|---|
| 2961–2980 | F-28 comment; `F28_LAYOUTS = {256: (1, 1), 768: (3, 2), 1024: (4, 3), 1280: (4, 4)}` (smallest tested kernel BigBlock + kernel page MB per RAM ceiling); `F28_DEFAULT_CEILING = {"pm7500": 1024, "gossamer": 768}`; MemAllocators early-size sites 0x440C / 0x442C |
| 2982–3016 | `_mag_exports()`, `early_pool_layout()`: read the current `MemAllocatorGlobals` layout from its loader exports and refuse anything that is not whole MB (so D11E4's 256 KB original is refused) |
| 3018–3048 | `set_early_pool_layout(img, krbb_mb, krp_mb)`: rewrites the section `totalSize`, the four export offsets and both `MemAllocators` `lis` sizes together, from any current layout; checks `MemAllocators` agrees with the globals first; `(1, 1)` restores the B2-S layout |
| 3050–3057 | `install_early_pool_for_ceiling()`: smallest tested layout at or above the ceiling (capped at 1280 MB) |
| 3225–3227 | `build_golden_image(…, ram_ceiling_mb=None)`: default ceiling by machine; 256 = no F-28 |
| 3339–3345 | CLI `--ram-ceiling-mb MB` (e.g. 1280 for a 9500 image) |

Unit tests: `EarlyKernelPoolTests` (`tests/unit/test_b2s_golden_patcher.py` line 1464; synthetic disk with
`MemAllocators` at the real code offsets): B2-S layout read, D11E4 layout refused, 4+3 resize (section
0x900008, `lis r6,0x40` / `lis r10,0x30`, other sites unchanged), strip-back restores the bytes, mismatched
`MemAllocators` refused, size bounds, ceiling → layout choice, default ceilings have tested layouts.
Equivalence: the patcher reproduces the hand-made candidate `f28i_pm7500.img` byte for byte (`0a3b821a…`),
and the staged `st_pm7500.img` equals the 1024 MB sizing image `sz43_pm7500.img` (`83b9a155…`).

**7100 builder** (local, git-ignored `build/pm7100_tools/build_pm7100.sh`, step 8): calls
`set_early_pool_layout(img, 1, 1)`; on `f28i_pm7100.img` the result equals the stock 7100 image's
`MemAllocatorGlobals`/`MemAllocators` exactly (VERIFIED). F-29 stays.

**Test harness:** `tests/b2s_stress_env/copland_stress_env.py` `gossamer_ram_bank_args()` (line 382): the
Beige G3 can now be booted at 512 and 768 MB (256 MB DIMMs; 768 MB is the real machine's maximum).

**Candidate configuration used for the first verification, 4/4/1/1 MB (image offsets in `gh_pm7500.img`):**

| Fragment | Image offset | Field | Before | After |
|---|---|---|---|---|
| `MemAllocatorGlobals` | 0xFBB600+0x30 | data section `totalSize` | `00400008` | `00A00008` |
| | +0x158 | `ggKernelResidentBigBlockSpace` value | `00000008` | `00000008` |
| | +0x14E | `ggKernelResidentPageSpace` value | `00100008` | `00400008` |
| | +0x144 | `ggResidentBigBlockSpace` value | `00200008` | `00800008` |
| | +0x13A | `ggResidentPageSpace` value | `00300008` | `00900008` |
| `MemAllocators` code | 0xFC27A0+0x0C (code 0x440C) | `lis r6,0x10` kernel BigBlock space size | `3CC00010` | `3CC00040` |
| | 0xFC27A0+0x2C (code 0x442C) | `lis r10,0x10` kernel page space size | `3D400010` | `3D400040` |

The resident-pool constants (code 0x44C8, 0x44E8) stay at 1 MB. Rationale: the static buffers are the
only memory the pool has before `InitializeStacks`; enlarging them lets `MakeStaticMapping` finish
without a `CreateArea` system call.

The KernelCore `EVNT` maximum (image 0xE8DF04, `38807FFF` → `3C800002`) is F-29; see its report.

## 4. Verification Matrix

All rows: harness hardware probe (`tests/hw_probe/run_hw_probe.sh` via scratch `ram_matrix.sh`), auto-continue
LLNub, decline task exceptions; PCI rows use the pm7500 ROM 9630C68B.

| Run | Model | Image | RAM | Log signature | Verdict |
|---|---|---|---|---|---|
| `20261207_175945` | 7500/100 | staged `3061a7c4` | 336 | `SUITE END pass=3 fail=0`, MB=336 | **PASS** (baseline) |
| `20261207_180045` | 7500/100 | staged | 344 | `Dispatcher: No kernel stacks available!` | **FAIL** (F-28) |
| `20261207_165942` | 7500/100 | staged | 352 | no `SUITE END` | **FAIL** |
| `20261207_183244` | 7500/100 | test A | 384 | DSI `FormatChunk`+0x198 | **FAIL** |
| `20261207_184652` | 7500/100 | test C | 384 | `inAllocator->magic` asserts | **FAIL** |
| `20261207_185505` | 7500/100 | test D (4/4/1/1) | 384 | `SUITE END pass=3 fail=0`, MB=384, mach 68 | **PASS** |
| `20261207_185605` | 7500/100 | test D | 512 | `SUITE END pass=3 fail=0`, MB=512 | **PASS** |
| `20261207_185717` | 7500/100 | test D | 1024 | `CreateFSLock: CreateLock returned error.` | **FAIL** (§2.4) |
| `20261207_192839` | 7500/100 | test H (D + EVNT 65,536) | 1024 | `SUITE END pass=3 fail=0`, MB=1024 | **PASS** |
| `20261207_193009` | 9500/120 | test H | 1024 | `SUITE END pass=3 fail=0`, mach 67 | **PASS** |
| `20261207_193110` | 9500/120 | test H | 1280 | `CreateFSLock` (EVNT full at 0x10000) | **FAIL** (§2.4) |
| `20261207_193855` | 9500/120 | test I = `f28i` (D + EVNT 131,072) | 1280 | `SUITE END pass=3 fail=0`, MB=1280 | **PASS** |
| `20261207_193955` | 9500/120 | `f28i` | 1536 | no nub events, LLNub send spin | **FAIL** (§2.5) |
| `20261207_194740` / `195357` / `195958` | 9500/120 | 1/4, 2/4, 3/3 + EVNT 131,072 | 1280 | `Dispatcher: No kernel stacks available!` | **FAIL** (sizing) |
| `20261207_214833` / `215525` | 7500/100 | 3/3, 3/4 + EVNT 131,072 | 1024 | `Dispatcher: No kernel stacks available!` | **FAIL** (sizing) |
| `20261207_215427` | 7500/100 | **4/3** + EVNT (`sz43` = staged `st_pm7500.img` `83b9a155…`) | 1024 | `SUITE END pass=3 fail=0`, MB=1024 | **PASS** (1024 MB layout) |
| `20261207_220119` | Beige G3 | promoted Gossamer golden `ba449fb4…` (no fix) | 768 | `Dispatcher: No kernel stacks available!` | **FAIL** (F-28 on the G3) |
| `20261207_220711` | Beige G3 | 2/3 + EVNT | 768 | `Dispatcher: No kernel stacks available!` | **FAIL** (sizing) |
| `20261207_221304` / `221401` | Beige G3 | **3/2**, 3/3 + EVNT | 768 | `SUITE END pass=3 fail=0`, MB=768 | **PASS** (768 MB layout = 3/2) |
| `20261207_200625` | 7500/100 | `f28i` | 32 (minimum) | `SUITE END pass=3 fail=0`, MB=32 | **PASS** |
| `20261207_200725` | 7500/100 | `f28i` | 256 | `SUITE END pass=3 fail=0` | **PASS** |
| `20261207_200825` | 7200/75 | `f28i` | 512 (maximum) | `SUITE END pass=3 fail=0`, mach 108 | **PASS** |
| `20261207_200925` | 8500/120 | `f28i` | 1024 (maximum) | `SUITE END pass=3 fail=0`, mach 69 | **PASS** |
| `20261207_202640` / `202840` / `203040` | 7100/80, 6100/60, 8100/80 | stock 7100-builder image `gh_pm7100.img` (`2e47a2d3…`) | 24 (8 board + 8+8) | `SUITE END pass=3 fail=0` | **PASS** (PDM minimum without the fix) |
| `20261207_203255` / `203855` | 7100/80, 6100/60 | `f28i_pm7100.img` (same patches on the 7100-builder image) | 24 | Sad Mac `FATAL Error: Memory allocation failed (10485792) permanent pool` | **FAIL** (regression) |
| `20261207_204632` | 7100/80 | `f28i_pm7100.img` | 40 | `SUITE END pass=3 fail=0`, MB=40 | **PASS** |
| `20261207_204455` | 8100/80 | `f28i_pm7100.img` | 136 | `SUITE END pass=3 fail=0`, mach 65 | **PASS** |

Boot proofs (owner rule: the machine-info window must name the machine). Image `proof_f28i_pm7500.img`
(`abadf096…`, = `f28i` patches + TattleTech 2.84 at the volume root). Scratch driver `tt.py`: boot, open
TattleTech, General Hardware. All 0 task halts; screenshots auto-archived under
`screenshots/2026-12-07/<run>_<machine>/`:

| Run | Model | RAM | TattleTech "Machine =" | Screenshot | Verdict |
|---|---|---|---|---|---|
| `20261207_201048_tt_7200_75_512` | 7200/75 | 512 | Power Mac [7200\|8200] (108) | `tt_7200_75_512_c.png` | **PASS** |
| `20261207_201425_tt_7500_100_1024` | 7500/100 | 1024 | Power Mac [7500\|7600] (68) | `tt_7500_100_1024_c.png` | **PASS** |
| `20261207_201802_tt_8500_120_1024` | 8500/120 | 1024 | Power Mac [85XX\|8600] (69) | `tt_8500_120_1024_c.png` | **PASS** |
| `20261207_202139_tt_9500_120_1280` | 9500/120 | 1280 | Power Mac [9500\|9600] (67) | `tt_9500_120_1280_c.png` | **PASS** |

Sizing pattern (VERIFIED): with the same total, a larger first (BigBlock) buffer is what matters
(4/3 passes and 3/4 fails at 1024 MB; 3/2 passes and 2/3 fails at 768 MB). The Beige G3 golden carries
the same `KernelCore`, `MemAllocators` and `MemAllocatorGlobals` as the `pm7500` golden (hashes equal),
so the same patch applies.

**Full CST on all current builds (VERIFIED, promotion gate):**

| Run | Machine | Image | Result |
|---|---|---|---|
| `20261207_222520` | `pm7500` (128 MB) | `83b9a155…` (4/3) | CST-01…15 PASS, 72 task halts propagated, UNEXPECTED 0 |
| `20261207_222714` | `pmg3dt` (128 MB) | `38e47c13…` (3/2) | CST-01…15 PASS, UNEXPECTED 0 |
| `20261207_222904` | `pm7100` (136 MB) | `4a639a07…` (F-28 stripped) | CST-03…15 PASS (01/02 N/A), UNEXPECTED 0 |

Also before the CST: staged Gossamer at 768 MB (`20261207_221543`, MB=768) and the 7100 image at its 24 MB minimum (`20261207_221640`, MB=24) pass the hardware probe 3/3.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger (F-28 entry), chronological history (new Stage), `current-status.md`, `development-log.md`
  and `documentation/README.md` updated with this report.
- **Owner decisions (2026-12-07 ~20:55):** (1) the `EVNT` limit is F-29, fixed by raising the maximum;
  (2) the supported ceiling follows each machine's physical maximum, up to +6 MB for 1280 MB, sized per
  image; (3) 1536 MB is out of scope until ports to newer PowerPC processors; (4) PCI machines and newer
  get the fix, NuBus machines (≤ 264 MB) do not.
- **Regression found (VERIFIED):** the 0xA00008 section must fit the Mac OS Loader's permanent pool. On PDM machines at 24 MB in total the loader stops with `FATAL Error: Memory allocation failed (10485792) permanent pool` (10,485,792 = 0xA00020); 40 MB passes, and the 7500 at 32 MB passes. PDM hardware maxes out at 264 MB, below the F-28 threshold, so the recommendation is to apply F-28 to the PCI images only and leave the 7100-builder image stock (owner decision).
- **Next failure isolated:** F-29, the `EVNT` ID-category limit ([F-29 Deep Dive](Copland_PCI_Failure_F29_Deep_Dive.md)).
- **Promoted (2026-12-07 night, after the full CST pass above):** `copland_b3_piedmont_256mb_pm7500.img`
  `83b9a155…`, `…_gossamer.img` `38e47c13…`, local `…_pm7100.img` `4a639a07…` (previous kept as `*.pre_f28.img`).

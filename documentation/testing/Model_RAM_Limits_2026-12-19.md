# Model Boots at Minimum and Maximum RAM (2026-12-19)

| Field | Value |
| --- | --- |
| Status | **Done.** All 14 distinct model setups boot at their smallest and largest memory, except the 9500 at 1,536 MB (the known F-28 ceiling). |
| Author | Claude |
| Asked by | Owner, 2026-12-07 (B4 item 2: "boot tests at min AND max RAM"); B4 list row 3.7 |
| Image | The promoted `pm7500` golden (`copland_b3_piedmont_256mb_pm7500.img`), copied per run (Rule 15). Its early kernel pool is sized for 1,024 MB ([F-28](../failures/F-28_pci-boot-above-340mb.md)). |
| Method | `run_cst.py --model <model> --ram <MB> --only 3 --no-build --no-firmware`, with the hardware probe (`HWProbe`, the B3 `tests/hw_probe/` program) installed as the CST runner. One run per row, one emulator at a time, `MemoryMax=3G`. |
| Evidence | Runs under `build/b2s_stress_env/runs/` (git-ignored); the scratch batch is `build/b4_defects_20261219/ram/` |

## 1. What was asked of each boot

The probe reads the machine back from inside Copland:
- Gestalt `'ram '` (bytes), `'mach'` and `'pclk'` (HWP-01);
- the kernel's own count of physical memory, `GetSystemInformation` (HWP-02).

A boot passes when the probe runs and both RAM figures equal what the emulator was given. On the PDM boards (6100, Performa 611x, 7100, 8100) the board has 8 MB soldered on, so the smallest SIMM setup (one 32 MB SIMM) gives 40 MB and the largest gives 8 MB more than the SIMMs. The AV, DOS and other Performa variants share their base board's emulator settings, so 14 setups cover all 24 model names.

## 2. Results

| Model | Asked (MB) | Gestalt `'ram '` (MB) | Kernel physical (MB) | `'mach'` | `'pclk'` (MHz) | Run |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| 6100/60 | 32 | 40 | 40 | 75 | 60.09 | `20261219_153458` |
| 6100/60 | 256 | 264 | 264 | 75 | 60.09 | `20261219_153549` |
| 6100/66 | 32 | 40 | 40 | 100 | 66.09 | `20261219_153643` |
| 6100/66 | 256 | 264 | 264 | 100 | 66.09 | `20261219_153735` |
| Performa 6110CD | 32 | 40 | 40 | 75 | 60.09 | `20261219_153829` |
| Performa 6110CD | 128 | 136 | 136 | 75 | 60.09 | `20261219_153923` |
| 7100/66 | 32 | 40 | 40 | 112 | 66 | `20261219_154018` |
| 7100/66 | 128 | 136 | 136 | 112 | 66 | `20261219_154112` |
| 7100/80 | 32 | 40 | 40 | 47 | 80 | `20261219_154206` |
| 7100/80 | 128 | 136 | 136 | 47 | 80 | `20261219_154258` |
| 8100/80 | 32 | 40 | 40 | 65 | 80.12 | `20261219_154349` |
| 8100/80 | 256 | 264 | 264 | 65 | 80.12 | `20261219_154441` |
| 8100/100 | 32 | 40 | 40 | 55 | 100.11 | `20261219_154532` |
| 8100/100 | 256 | 264 | 264 | 55 | 100.11 | `20261219_154623` |
| 8100/110 | 32 | 40 | 40 | 40 | 110.26 | `20261219_154715` |
| 8100/110 | 256 | 264 | 264 | 40 | 110.26 | `20261219_154809` |
| 7200/75 | 32 | 32 | 32 | 108 | 75 | `20261219_154900` |
| 7200/75 | 512 | 512 | 512 | 108 | 75 | `20261219_154958` |
| 7200/90 | 32 | 32 | 32 | 108 | 90 | `20261219_155056` |
| 7200/90 | 512 | 512 | 512 | 108 | 90 | `20261219_155157` |
| 7500/100 | 32 | 32 | 32 | 68 | 100 | `20261219_153342` |
| 7500/100 | 1024 | 1024 | 1024 | 68 | 100 | `20261219_155255` |
| 8500/120 | 32 | 32 | 32 | 69 | 120 | `20261219_155356` |
| 8500/120 | 1024 | 1024 | 1024 | 69 | 120 | `20261219_155454` |
| 9500/120 | 32 | 32 | 32 | 67 | 120 | `20261219_155555` |
| 9500/120 | 1024 | 1024 | 1024 | 67 | 120 | `20261219_160743` |
| 9500/120 | 1536 | **no boot** | — | — | — | `20261219_155653` |
| 9500/132 | 32 | 32 | 32 | 67 | 132 | `20261219_160147` |
| 9500/132 | 1024 | 1024 | 1024 | 67 | 132 | `20261219_160841` |
| 9500/132 | 1536 | **no boot** | — | — | — | `20261219_160245` |

All `VERIFIED` (read by the probe in each run). The `'mach'` values match the Gestalt machine-type numbers Apple published for these models, and the clocks are each model's rated speed (`STRONGLY SUPPORTED`: from Apple's Gestalt interface constants, not checked against a real machine today).

## 3. The 9500 at 1,536 MB

Both 9500 runs at 1,536 MB stop with a black screen before the probe runs (no `HWP` line, no halt reported to the nub). This is the limit [F-28](../failures/F-28_pci-boot-above-340mb.md) measured on 2026-12-07: the static RAM window starts at `0x70000000` and must end below the kernel code at `0xC0000000`, which leaves room for 1,280 MB. 1,536 MB is out of scope for this kernel layout.
- The end-user patcher already offers the 9500 at most 1,280 MB and builds the image's kernel pool for the memory the user chooses (`gp_core.c`).
- 1,280 MB was not re-run today: it needs an image built for 1,280 MB, and F-28's own runs cover it.
- The harness's model table still lists 1,536 MB as the 9500's maximum (`MODEL_PROFILES`, the hardware figure). That is a label, not a promise; changing it is part of the harness port (ADR-0009 Phase 4).

## 4. Not covered

- The 7500/100's real maximum is 1,024 MB, and the 8500/120's is 1,024 MB in the emulator (512 MB on Apple's list); both pass at 1,024 MB.
- Boot only: the probe proves the system came up and counted the memory. Programs at these sizes were not run.
- `pmg3dt` (Beige G3) is not a model profile; its 768 MB image limit is in F-28.

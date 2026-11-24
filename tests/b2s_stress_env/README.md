# Beta B2-S Clean Stress Test Environment

This directory provides a separated, reproducible DingusPPC `pm7500` harness for standardized Mac OS Copland D11E4 stress and crash testing.

## Isolation Guarantees
- **Read-Only Golden Image:** Every session copies the read-only `256 MB` golden image (`copland_b2s_256mb_ram256_tmfix.img`) into a fresh timestamped run directory and removes the scratch image on teardown (`keep_scratch=False`).
- **Isolated NVRAM / PRAM / Serial Socket:** Each run passes `-w <run_dir>` to DingusPPC so `nvram.bin`, `pram.bin`, and `dingussocket` are never shared across runs or with legacy Beta B1/B2 fixtures.
- **Dedicated Display:** Uses Xvfb display `:45` (separate from legacy `:44`).
- **Executable Pass/Fail Assertions (Rule 14):** Separates LLNub `PrintfMsg` / `DebugAssert` (`0x0451`) from fatal hardware exceptions (`0x044d`, `0x044c`) and writes a structured `result.json` + PNG screenshots for every run.

## Golden Image Patch Baseline (`copland_b2s_256mb_ram256_tmfix.img`)
Built cleanly from Beta B2 FINAL (`copland_b2_outer_banks_winref_fix.img`) with four verified fixes:
1. **`256 MB` HFS Volume Expansion:** Resolves universal `MemoryTempMem.c:96` `dskFulErr` (`0xF500FFDE`) with `~140.8 MB` free at desktop (blessed `drFndrInfo[5] = drFndrInfo[0]`).
2. **`Mac OS Loader` Permanent Pool (`2 MB`):** Enlarges initial Permanent Pool from `64 KB` to `2 MB`.
3. **`MemAllocatorGlobals` (`4 × 1 MB` BSS) + `MemAllocators` (`1 MB` early chunks):** Eliminates `Dispatcher: No kernel stacks available!` at `128 MB` and `256 MB` RAM.
4. **`TimeManager.c:323` (`RmvTime`):** Bypasses debug-only `tmTaskContextPtr == 0` assert so `StartupOpenTptATBC` runs with `0` faults.

## Usage
```bash
python3 copland-os/tests/b2s_stress_env/smoke_verify_env.py
```

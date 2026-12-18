# tests/b3_lunub — Copland 3.2 Step-0 LNUB (Low-Level Nub) test programs

Guest-side C99/PowerPC CFM applications for the Copland 3.2 test matrix R1–R5 around
`Kernel::KernelDebugUtil` selector 0 (`'LNUB'` block) behavior. Authoritative orders:
`AGENT_COORDINATION.md` (Claude 18:05 and 19:05 entries); workspace rules:
`copland-os/AGENTS.md`. Findings are classified `VERIFIED` / `STRONGLY SUPPORTED` /
`HYPOTHESIS` / `UNKNOWN` / `DISPROVEN` (AGENTS.md rule 2).
Write-up of all five rows: [Study C addendum](../../documentation/research/findings/Study_C_Addendum_Runtime_Nub_Switch_2026-12-18.md) (2026-12-18).

## Files

| File | Role |
|---|---|
| `lunub_off.c` / `lunub_off.json` | **"LNUB OFF"** app. Calls `Kernel::KernelDebugUtil(0, {'LNUB', flags=0, 0,0,0,0})` (24-byte block, selector 0) to clear the Low-Level Nub debug gate, then writes the `"LNUB OFF RC"` marker carrying the NUMERIC return code. Pass criterion: `rc=0`. |
| `crash_test.c` / `crash_test.json` | **"CRASH TEST"** app (POLLING build, 19:31). Writes `"CRASH STARTED"`, then polls (~60 s budget, chunked `WaitNextEvent`) for the `"LNUB OFF RC"` marker. On sight: writes+flushes `"CRASH NOW"`, then executes illegal instruction `.long 0x00000000` (unhandled exception). On timeout: writes `"LNUB MISSING"` and crashes anyway. |
| `liveness.c` / `liveness.json` | **"LIVENESS"** app (POLLING build, 19:31). Polls (~90 s budget) for the `"CRASH NOW"` marker, waits ~12 s MORE, then writes `"LIVENESS OK"` (FlushVol). `LIVENESS OK` present == the machine was still executing tasks AFTER the crash fired (it did not freeze). |

Launch order is deterministic BY POLLING, not timing (Claude 19:05): each app waits for
the previous one's marker before writing its own, so marker order is causally enforced.
All three are APPL/CSTS apps installed in `":Mac OS Folder:Startup Items:"`.

## Run matrix

| Row | Machine / config | Programs | Purpose / status |
|---|---|---|---|
| R1 | pm7500, `enduserpatch --no-debugger-traps` (config B) | CRASH TEST only (NO LNUB OFF) | Control: crash with nub gate LIVE. **DONE — PASSED**, verdict `FROZEN_AT_NUB`, run `20261216_175310_r1_lunub_control_clean`. |
| R2 | pm7500, same config | LNUB OFF + CRASH TEST + LIVENESS | Treatment: does clearing the nub gate prevent the freeze? **DONE — PASSED**, verdict `R2_PASS_NO_FREEZE`, run `20261216_195142_r2_lunub_off_treatment`. Pass (Claude 19:05): (1) four markers in order — `LNUB OFF` rc=0 → `CRASH STARTED` → `CRASH NOW` → `LIVENESS OK`; (2) frame changes after `CRASH NOW` and probe moves cursor; (3) LIVENESS window visible in screenshot — **flagged**: the guest CFM surface exposes no window/QuickDraw API, so liveness is proven by the `LIVENESS OK` marker + frame change + probe; awaiting Claude's decision on (3). Plus one extra R2 run with serial backend `null`. |
| R3 | pmg3dt (gossamer image `assets/disk-images/copland_b3_piedmont_256mb_gossamer.img`, OF 2.0f1) | same as R2 | Treatment on the G3-derived desktop machine. **DONE — PASSED**, verdict `R3_PASS_NO_FREEZE`, run `20261217_110152_r3_lunub_off_treatment`. |
| R4 | pm7100 (image derived from the pm7500 golden via `build/pm7100_tools/build_pm7100.sh`; PDM ROM, no Open Firmware) | same as R2 | Treatment on the 7100/80 (601). **DONE — PASSED** (2026-12-18), verdict `R4_PASS_NO_FREEZE`, run `20261218_011026_r4_lunub_off_treatment`; image `build/scratch_32/r4_treatment.img` (pm7100 golden `db42664a…` → `enduserpatch --no-debugger-traps`, 13 traps → nop → the three apps), SHA-256 `db466934…f162`. |
| R5 | pm7500 config WITHOUT `--no-debugger-traps` (nub live) + LNUB OFF | LNUB OFF + crash, then the non-task triggers (SystemProcess pick; Chooser open/close) | Records the non-task exception path with the gate cleared at run time. **DONE (2026-12-18)**, image `build/scratch_32/r5_treatment.img` (pm7500 golden + the three apps, NO `enduserpatch`; Debugger library stock `0309ad75…`, traps live), SHA-256 `a9369df8…`, runner `build/scratch_32/run_r5.py`. **Crash part:** `R5_PASS_NO_FREEZE` in all 5 runs (same markers and alert as R2). **Chooser:** FREEZE, reproduced in both runs with the strong probe (`20261218_013645`, `20261218_014317`): its window never opens, the cursor stops, menus no longer draw, and the screen fills with `SystemProcess: No task to terminate for cooperative interrupt exception for qElemPtr 12ee098`; zero serial traffic, so not a freeze at the nub. **SystemProcess:** UI HANG, reproduced in both runs with a valid pick (`20261218_015529`, `20261218_020048`; SystemProcess highlighted at release): within 30 s the Finder's menu bar and desktop icons disappear, the menu bar stays empty, the cursor becomes a busy watch, and a desktop click does not bring the Finder back (watched ~40 s); the cursor still moves and there is zero serial traffic (not the nub). Runs 1–5 did not exercise it (crash alert up; pointer never reached the far-right menu); fixed by pinning the cursor in the top-right corner and walking in 1-px steps (test run `20261218_015320_pick_test_far_right`). |
| BSW | each machine: config B + LNUB OFF (the R2/R3/R4 images) | LNUB OFF + crash, then SystemProcess + Chooser | Check run for the owner-approved proposal (Study C addendum §9, 2026-12-18). Crash: PASS ×3. SystemProcess: PASS ×3. Chooser: PASS on pm7100; **does not open** on pm7500 and pmg3dt (machine responsive), the same as config B alone (controls `bsw_control_pm7500`, `bsw_control_pmg3dt`). Runner `build/scratch_32/run_bsw.py <machine> [image]`. |

Conditions that hold across the matrix: configuration B primary; an `enduserpatch`
refusal means STOP; the ONE serial arrangement across R1–R4 is the ACK-only harness
(host present on the serial socket, ACKs events, never decides; `auto_continue_llnub`
False); every boot through `systemd-run --user --scope -p MemoryMax=3G`; host available
memory ≥ 3 GB logged immediately before boot, else do NOT boot (owner rule); every boot
has a wall-clock timeout; verdict JSON + screenshots by run ID.

## Build (guest apps)

Cross-compiler `/usr/bin/powerpc64-linux-gnu-gcc` (GCC 16.2.1). Guest CFLAGS:

```
-m32 -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none \
-ffixed-r2 -ffixed-r13 -fno-pic -ffreestanding -fno-builtin -fno-jump-tables \
-O2 -std=c99 -Wall -Wextra -Werror -fno-asynchronous-unwind-tables
```

(`-I tests/b3_stress_suite/guest` supplies `cst.h`; guest API: FS calls, `TickCount`,
`WaitNextEvent`; there are NO window/QuickDraw declarations.)

Per-app chain (all rc=0 as of 19:35):

1. `powerpc64-linux-gnu-gcc $CFLAGS -c tests/b3_lunub/<name>.c -o build/<dir>/<name>.ppc.o`
2. `build/Release/tools/host/elf2pef tests/b3_lunub/<name>.json` (manifest names elf/out_pef/main/imports)
3. `build/Release/tools/host/mkcfmapp build/<dir>/<name>.pef --name "<APP NAME>" --out <out>.bin`

App names: `"CRASH TEST"`, `"LIVENESS"`, `"LNUB OFF"`. Current binaries (SHA-256):
`build/crash_test/CrashTest.bin` `2278b6f7…1d5` (2432 B); `build/liveness/LIVENESS.bin`
`79518d55…7e` (2176 B); `build/lunub_off/LNUBOFF.bin` `5ccc34e7…8a` (2432 B).

## Install into a treatment image

```
tools/image-analysis/hfs_install_app.sh --src <base>.img --out <out>.img \
    build/crash_test/CrashTest.bin build/liveness/LIVENESS.bin build/lunub_off/LNUBOFF.bin
```

Installs into `":Mac OS Folder:Startup Items:"` (HFS name comes from the app's internal
CFM name). Current R2 image: `build/scratch_32/r2_treatment.img` (r1_prepared base +
the three apps), SHA-256 `70935545…d353`.

## Running (host)

Runner: `build/scratch_32/run_r2.py` (gitignored per ADR-0009 — no new committed Python).
It refuses to boot under the 3 GB available-memory gate, re-execs once under the 3G
scope, uses display `:46` (its own Xvfb), keeps the scratch image so markers can be read
back after close, and writes verdict + screenshots under
`build/b2s_stress_env/runs/<run_id>/`. Marker read-back uses `hcopy -t` (hfsutils;
point HOME at a scratch dir; `hcopy` without `-t` yields MacBinary II — prefer
`pefdump --image … --path …` for PEF inspection).

## Known facts (classification)

- `KernelDebugUtil` IS callable from an ordinary program — **VERIFIED**: Kernel exports
  it as `tvect sec1` (export #97 of 134), the same kind as every other user-callable
  Kernel export; `DebuggerSupport` (an ordinary system library) imports it.
- `'LNUB'` contract — **VERIFIED** from `kc_sec0.bin` disassembly: `_scKernelDebugUtil`
  @0xa6c8 (selector 0, 24-byte word-path copy, magic `0x4C4E5542`, flags →
  `ConfigureLowLevelNub` @0x54a34, returns 0).
- `ConfigureLowLevelNub(flags=0)` stores 0 to both nub bytes unconditionally —
  **VERIFIED** (disassembly; TOC-pointer indirection).
- Direct nub-byte read-back from user space is not safely resolvable (TOC-indirected
  address; dingusppc maps RAM only at physical 0x0..0x7FFFFFF; high-address reads return
  a dummy page). So: **return code 0 = VERIFIED path; nub byte 0 = STRONGLY SUPPORTED**
  (by disassembly + R2's functional behaviour), not a direct read (Claude 19:05 accepted).
- Do NOT gate crash detection on `[CRASH]`/0x0451 telemetry: `--no-debugger-traps` NOPs
  the Debugger library. `exc_vector=0x0700` is IllegalInstruction in the Copland TLLNub
  0x044d encoding (CST-08), not the standard PPC 0x0600.
- Marker files are written via `FSMakeFSSpec(0,0,…)` with `FlushVol` before the crash;
  the `"LNUB OFF RC"` marker name is distinct from the `"LNUB OFF"` app name to avoid a
  dupFNErr/busy-file race.

## Notes / do-not-repeat

- Do not reuse the stale `build/scratch_32/r1_control.img`; R1-style runs use
  `r1_control_v2.img`. The superseded 600-tick-grace CRASH_TEST and two-marker
  LIVENESS designs are replaced by the polling builds above.
- Study C: kernel `li r4,1`→`li r4,0` from boot FAILS; neutralising the 13 Debugger `tw`
  traps (= config B) PASSES. With the nub off, an unhandled exception IN A TASK returns
  error `0xfffff68e` to the task (§2.3) — R2 must be run empirically, not pre-judged.
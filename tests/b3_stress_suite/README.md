# B3 "Piedmont" Copland Stress Suite (CST)

Standardized, reproducible 15-test stability suite for Copland D11E4. The normative specification
(test catalogue, pass criteria, protocol, documentation gaps) is
[`documentation/testing/CST_Suite_Specification.md`](../../documentation/testing/CST_Suite_Specification.md).

| Path | Contents |
| --- | --- |
| `firmware/cst_firmware.fs` | CST-01/02 — IEEE 1275 Forth run by Open Firmware at the `0 >` prompt |
| `guest/*.c`, `guest/cst.h` | CST-03..15 — C99 + PowerPC + 68K machine code, built into the "CST Runner" PowerPC application |
| `guest68k/` | CST-15 (revised 2026-12-01) 68K sources: `cst15_guarded.s` (own bus-error handler; words embedded in `guest/cst_bluebox.c`) and `cst15_fault_helper.s` ("CST Fault Helper", unhandled bus error); `build.sh` assembles them with the host's `m68k-linux-gnu` binutils (Ubuntu: `binutils-m68k-linux-gnu`) or, if absent, the `localhost/m68k-binutils:f40` podman image; both give identical bytes |
| `reference/` | CST-15 (ii) screen references cropped from the verified BusErrProbe alert (run `20261201_162200`): stop icon and the "…error of type 1" line |
| `manifests/cst_runner.json` | elf2pef manifest: 83 D11E4 imports (each verified present in D11E4's export tables), stack-argument forwarding, exported kernel callbacks |
| `build_guest.sh` | cross-compile → `ld -r` → `elf2pef` (v3.3) → `make_cfm_app` → `build/cst/CSTRunner.bin` (MacBinary II) |
| `run_cst.py` | host driver: scratch image, firmware phase, boot, live telemetry, Rule-14 classification, `cst_report.json` |

## Run

```bash
python3 tests/b3_stress_suite/run_cst.py --machine pm7500          # everything, one boot
python3 tests/b3_stress_suite/run_cst.py --machine pmg3dt
python3 tests/b3_stress_suite/run_cst.py --machine pm7100          # no Open Firmware: CST-01/02 are N/A
python3 tests/b3_stress_suite/run_cst.py --only 15 --no-firmware   # isolate one in-guest test
```

**"All current builds" = `pm7500`, `pmg3dt` and `pm7100`.** A batch on all current builds is one
full run per machine, one after another; it passes only if all three end `VERDICT PASS`. The
machine list, images, ROMs and the pm7100 specifics (image derived from the pm7500 golden by the
7100 builder `tools/scripts/build_pm7100.sh`, rebuilt at every promotion; 64 + 64 MB SIMMs + 8 MB on the board) are in the
specification, §3.1.

Each in-guest line arrives as `[CST] …` through the Low-Level Nub; the runner also writes
`CST Results` (one line per test, flushed after each) next to itself in `Startup Items`, so a run
can be audited from the disk image alone. A `CST Plan` file (test numbers) restricts a boot to
selected tests.

## Writing a new probe

Use `cst_probe()` / `cst_probe_68k()` (never `CST_TRY` directly unless you also call
`cst_disarm()` before logging), keep probes on foreign memory non-destructive, and bracket any
deliberately unhandled exception in another task with `cst_log("EXPECT … task='XXXX'")` /
`cst_log("EXPECT-END")`. Kernel-invoked callbacks must be exported in the manifest and referenced
through a data pointer.

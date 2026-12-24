# ISO suite: memory isolation proof (ISO-1 to ISO-6)

Design: [B4 Isolation Proof and Soak](../../documentation/testing/B4_Isolation_and_Soak_Design.md), sections 1 and 2.
A separate suite, not CST stages. It reuses the CST in-guest runtime (`../b3_stress_suite/guest/`) without
changing it. Results: [ISO suite results](../../documentation/testing/ISO_Suite_Results.md).

## Build

```bash
bash tests/iso_suite/build_guest.sh      # -> build/iso/ISORunner.bin (also part of `make cst-guest`);
                                         #    ISO_OUT=<dir> builds elsewhere
cmake --build build/Release --target isoreport test_iso
```

## Run

Until the suite has its own host runner, the CST host installs and drives the program (`--runner`). Its own
verdict is meaningless here (it looks for CST-03 to CST-15); the verdict is `isoreport`'s.

```bash
tools/scripts/emu_slot.sh -- python3 tests/b3_stress_suite/run_cst.py --machine pm7500 \
    --runner <path to>/build/iso/ISORunner.bin --only 1 2 3 4 5 6 --no-firmware --timeout 7200 --keep-disk all
build/Release/isoreport <run dir>/cst_report.json
```

`isoreport` exit status: 0 every test PASS or N/A, 1 a FAIL, 2 incomplete, 3 usage, read error, or runs
that may not be merged.

### Splitting the suite over two runs

`isoreport A/cst_report.json B/cst_report.json` merges runs of one machine. It refuses (status 3) when the
machine, RAM, disk hash (`source_image_sha256`), ISO Runner, ROM or emulator differ. The runner of the run
with ISO-6 then says SKIP, "no rest result"; `isoreport` decides it from the run that has ISO-1 (ISO-2 must
be in one of them too), and prints its rules:

- Areas are compared when both runs have them with the same base, length, access, usage and options. An
  area in one run only is listed and is not a failure. A runner without `LAREA` records allows no area
  comparison, and the output says so.
- A file system pass that failed under load fails ISO-6; load tasks that could not be created make it SKIP.
  `isoreport` reads both from the runner's NOTE line, so this also holds for runs of older runners.
- A reported address in one run only fails ISO-6, unless its area is sparse or in one run only.
- A finding list cut off at 100 lines is compared as far as printed, and the output says so.
The C99 runner `cstd` (not yet on `develop`) takes the same `--runner`, `--only`, `--no-firmware` and `--timeout`.

## Options: the optional `ISO Plan` text file beside the program

`highprobe=1` (also load from unmapped addresses at and above 0x80000000), `foreignstore=0` (ISO-3 without
store tries), `budget1= budget2= budget3= budget6=` (seconds; 1800, 600, 600, 900), `skip=<hex>-<hex>`
(never load from this range; up to 8). `--only` takes the place of the `CST Plan` file.

## What is stored, and what is not loaded

- Plain stores go only to areas the suite creates, and to its own heap block and variables.
- ISO-3 tries a value-preserving store on a page that is readable, has no area of the cooperative space, is
  declared not writable and belongs to a RAM area of another space. It is expected to fault (as in CST-11).
- ISO-5 runs CST-15's guarded 68K routine, which installs its own bus error vector (address 8) and restores it.
- Not loaded from, and printed as `COVER` lines: I/O areas the program may read, areas of unknown usage at
  and above 0x80000000, addresses at and above 0x80000000 that belong to no area (`highprobe`), `skip=`
  ranges. The canary hunt also leaves out video RAM and sparse areas beyond 16 MiB.

## Confirming a finding

Areas are made and deleted while a sweep runs (under load, a task's stack lives for milliseconds). A finding of
ISO-1, ISO-3 or ISO-6 about a page therefore counts only after three readings (at once, after 1 s and after 5 s),
each one: look the address up (`GetAreaFromAddress`), probe again, look up again. It stands (`CONFIRM` line with
all readings, then the `FIND` line) when every reading shows what was first judged; otherwise it is printed as
`CHANGED` ("changed while testing", with the last area ID and range) and is not a failure. A leak that lasts
less than five seconds is therefore not counted; the `CHANGED` lines are where to look for one.

## What a PASS does not prove

| Test | Not proved |
| --- | --- |
| ISO-1 | Pages that are neither on the 64 KiB grid nor within 1 MiB of an area boundary; excluded ranges; writability of foreign pages (declared access only). Grid findings are printed as ranges of samples. |
| ISO-2 | A copy that is transformed, shorter than 64 bytes, or split across non-adjacent pages; unreadable, excluded and unsearched parts; a leak that appears later. |
| ISO-3 | Pages between the 64 KiB samples of a foreign area; where the cooperative space has its own area at the same address, whether the two are one physical page (equal bytes are only reported); spaces or areas created later. |
| ISO-4 | Only the one address of the one heap block, from one kind of task (a user task of a new kernel process). Servers and privileged tasks are not tried. |
| ISO-5 | Only longword loads at 256 addresses; no 68K stores or fetches. |
| ISO-6 | The file system load is interleaved with the sweep, not simultaneous; four tasks of atomic increments are a light load; no hours-long behaviour. |

None of them proves that a kernel call cannot be misused to copy data across (design §2: a code review).

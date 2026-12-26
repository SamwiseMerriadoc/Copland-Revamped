# ISO suite: memory isolation proof (ISO-1 to ISO-6) and server requests (ISO-7)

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

## ISO-7: requests the servers must refuse

The checks of failure F-73.

Sends malformed requests to our own File Manager (FSDispatch), BlockStorage, InputDevices, NameRegistry,
Process, Notification, FrameBuffer, EPPC, ADB, SimpleSerial and SCSI servers, and to the repaired NVRAMServer and
DeviceManagerServer (NV-1 to NV-4, DM-1, DM-2: reads and notifications that change no setting on a server
without the check). Each
case needs the status the repaired server gives, no byte written outside the message, and then a normal
request to the same server, a file write and read, and a disk request that still work.

The File Manager cases use a reference to the boot volume that the runner makes itself (a reference belongs to
its process), and the BlockStorage connection cases a connection on the first store that opens. FS-B2, FS-B3,
BS-6 and SND-4 cannot be sent safely to an unrepaired server, which their records say.

**An unrepaired server does real damage with these requests. Run ISO-7 on a scratch disk copy only, and alone
(`--only 7`).** It writes two files in the runner's folder and the volume root (`ISO Check`, deleted again;
`ISO Scratch`, left in place).

| Case | Request | Wanted status | Unrepaired behaviour (expected from the code, not yet run) |
| --- | --- | --- | --- |
| FS-A1, A2, A3 | Resolve with a trailer offset of 0x7000, 0x20 (4 bytes past the end), 0xFFFF | F5000002 | writes its trailer outside the received message, into the server's own memory: seen as a wrong status or no answer, not in `outside=` |
| FS-B1 | Locate with its pathway 0x4000 past its place | F500FFCE | accepted |
| FS-C1 | Locate with name bytes 0x10001 x 0x10000 | F500FFCE | accepted: the product wraps to 0x10000 |
| BS-1, BS-2 | 2-byte message; unknown selector | 64F00001 | answered with success |
| BS-3, 4, 5 | on a store connection: unknown selector, unknown read or write selector, 4-byte flush | 64F00001 | accepted or another status |
| NR-1 | 2 bytes of a path size request (the rest lies behind it, valid) | -50 | answered with success |
| PS-1 | 2 bytes of a request for a process serial number | -50 | answered with success |
| PS-2 | stop of a task no process has | -50 | writes through a nil entry: **not sent** unless PS-1 was refused |
| PS-3 | resume of the check program's own running process | -50 | resumes it: **not sent** unless PS-1 was refused |
| PS-4 | scheduling hint 0x100 | 0 (the hint is left out) | indexes past the queue heads: **not sent** unless PS-1 was refused |
| NV-1 | NVRAM copy read with an 8-byte message | FFFFFFCE (-50) | reads past the message |
| NV-2 | copy read, offset 0xFFFFFFF0, count 0x20 | FFFFFFCE (-50) | the sum wraps below 256: reads in front of the server's copy |
| NV-3, NV-4 | raw read of 257 bytes; raw read with a 12-byte message | FFFFFFCE (-50) | accepted, or reads past the message |
| DM-1, DM-2 | 8-byte admin notification; 3-byte device data request | FFFFFFCE (-50) | reads past the message |
| NS-1 | a selector the Notification Server does not know | -50 | no answer |
| FB-1 | a list request of 4 bytes to the FrameBuffer server (room 0, no output) | -50 | answered with success |
| FB-2 | a FrameBuffer plug-in request with no contents and size 0 | -50 | answers with a word it never set |
| FB-3 | a base address request of 4 bytes (the word behind it is zero) | -50 | hands it to the plug-in |
| EP-1 | request 2 of the EPPC server with 4 of the 8 bytes of a key (all 8 are there) | -50 | answered -600 |
| EP-2 | request 16 with 8 of the 72 bytes of a name | -50 | answered -600 (or 0) |
| AD-1 | ADB device information request of 4 bytes | -50 | answered 0 |
| AD-2 | ADB close request of 4 bytes, handle 0 | -50 | answered -30278 |
| EP-3 | the legal 200-byte registration and the lookup of its key; the session stays until the next start | 0, the name unchanged | the same: a control, not a failing case |
| SS-1, SS-2 | serial send of 4 bytes, bytes-available of 9 bytes | FFFFFFCE | answered -28 (port not open) |
| SND-1, SND-2 | sound setting (unknown selector) of 4 and 24 bytes | FFFFFFCE (-50) | reads past the message; the plug-in does not know the selector |
| SND-3 | 4-byte request to an open output (the code that does nothing) | FFFFFFCE (-50) | answers with a status it never set |
| SC-1, SC-2 | SCSI abort of 15 bytes, bus data of 27 bytes, to the family object | FFFFFFCE | -7856 and a DebugStr |
| FS-B2 | Locate with 0x08000002 pathway entries (x 32 wraps to 0x40) | F500FFCE | walks past the message |
| FS-B3 | Iterate with 0x0924924A descriptors (x 28 wraps to 0x18) | F500FFCE | walks past the message |
| BS-6 | iterator selector 0x01000003 sent to the master object | 64F00001 | the family task faults; no answer |
| IN-1 | GetDeviceData to a null pointer | FFFFFFCE (-50) | writes 300 bytes at address 0 |
| SND-4 | write of 0x1001 bytes of silence to an open output | FFFFFFCE (-50) | accepted: one byte past the plug-in's buffer, a debugger stop for the state. Its normal request after the case also writes one full buffer (0x1000 bytes, wanted 0) |
| SS-3 | serial open of port 2, then bytes available | FFFFFFE4 (-28) | answers 0: the port is marked open, its register pointers moved |
| SC-3 | close sent to one connection of ours, naming the other | FFFFFFCE | answers 0 and frees the named connection, whose object stays |
| NS-2 | reply data for a notification nobody has | -50 | no answer, and the queue lock stays taken |
| FB-4 | a FrameBuffer I/O block (class 0) with no contents, sent without parking the plug-in | -50 | the plug-in is handed a null block: a fault (-2418) or whatever it does with page 0 |
| FB-5 | FrameBuffer plug-in op 23 | -50 | answers twice and ends the plug-in task: no FrameBuffer request is answered afterwards |

The sound cases open an output before and after each case. Its empty notification replaces the Sound Manager's,
so programs have no sound until the next start. SS-3 and SC-3 change a server's state when it is unrepaired
(scratch copy only). SS-3 is SKIP when the port is already open; SC-3 is SKIP when no device entry takes two
connections (not yet tried on any machine).

The order is the table's: the safe cases first, then SC-1 and SC-2, then those that may stop a server, then
SS-3 and SC-3, and last NS-2, FB-4 and FB-5, which may harm an unrepaired machine. A case whose server no longer
answers a normal request is SKIP. Every send is made in its own task and waited for 10 seconds, so a missing
answer is a FAIL and not a hang. The normal file request goes through InterfaceLib, which has no time limit;
it is made only after the File Manager server and the disk request have answered within one. If the whole machine stops, the last
`ISO-7 <case> sending:` note in the log names the case. IN-1 reads the first 304 bytes of memory before the
send and puts changed words back.

Records: `ISO|CASE|ISO-7|<case>|<verdict>|status=... want=... answered=... outside=...|<request>: <outcome>`, a
`FIND ... FAIL` line for each failed case, and `ISO|RESULT|ISO-7|...`. The result is SKIP when a case could not
be sent and none failed. `isoreport` judges ISO-7 only for runs that began it; a run of ISO-7 alone is not
"incomplete" for lacking ISO-1 to ISO-6, and a run without it is judged as before.

A PASS does not prove that other selectors, fields or servers are checked. Not tried: the File Manager's
CatSearch and Move arrays and its stream requests, and the InputDevices count above 65535.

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
| ISO-7 | See the section above: only the listed requests. |
| ISO-6 | The file system load is interleaved with the sweep, not simultaneous; four tasks of atomic increments are a light load; no hours-long behaviour. |

None of them proves that a kernel call cannot be misused to copy data across (design §2: a code review).

# Whole-System Suite (WSS)

The project's second standing test suite, beside the CST: real programs and other people's inputs, from the kernel to the GUI. Adopted 2026-12-19 ([ADR-0012](../../documentation/decisions/architecture-decision-records/ADR-0012-whole-system-test-suite.md)); the design is [B4_Whole_System_Test_Suite_Design.md](../../documentation/testing/B4_Whole_System_Test_Suite_Design.md).

**Built so far:**

| Step | What | Where |
| --- | --- | --- |
| 0a | Survey of the resource types D11E4 reads when a file is opened (the input list for WS-R) | [findings](../../documentation/research/findings/WSS_Step0a_Resource_Types_Parsed_On_Open_2026-12-20.md) |
| 0b | The corpus manifest and its checker | [corpus/manifest.tsv](corpus/manifest.tsv), `tools/host/wsscorpus/`, `tests/unit/test_wsscorpus.c` |
| 0c | WS-L link closure: each PowerPC program's imports against its own folder and the golden's `Mac OS Folder`, the loader's result predicted and compared with `expect` | [findings](../../documentation/research/findings/WSS_Step0c_Link_Closure_2026-12-20.md), `tools/host/wsscorpus/links.c`, `tests/unit/test_wslinks.c` |
| 1 | WS-R, resource fuzzing on file open: 127 synthetic files opened in the guest; first runs on all three builds | [below](#ws-r-resource-fuzzing-on-file-open), [first runs](../../documentation/research/findings/WSS_WS-R_First_Runs_2026-12-20.md), `tools/host/wssrsrc/`, `tests/wss/wsr/`, `tests/unit/test_wssrsrc.c` |

Step 0 and step 1 (WS-R) are built. **WS-R does not pass on any build yet:** it found two ways to bring the system down and four groups of failures, numbered F-35 to F-38 ([first runs](../../documentation/research/findings/WSS_WS-R_First_Runs_2026-12-20.md)). Next by the design: WS-P at P0, then WS-A.

## The corpus manifest

[corpus/manifest.tsv](corpus/manifest.tsv) lists the programs WS-P (the program sweep) and WS-L (link closure) use: **names, versions and the SHA-256 of both forks, never the programs** (owner decision 7, 2026-12-19). It holds 38 programs:

| Group | Programs | Source |
| --- | --- | --- |
| The 7.5.5 comparison set (B3 CMP A-01 … A-10) | 7 | The PowerPC 7.5.5 reference's pre-first-launch image, as `tools/scripts/hfs_sets.sh programs` copies them (ClarisWorks with its Claris folder, tools, fonts and preferences) |
| PPC Testers §1, native programs | 13 | Mac OS 9.2.1 CD, Apple's 1993 RISC SDK, the owner's archive |
| PPC Testers §4, installers | 6 | The owner's archive (as built into the 12-18 installer images) |
| PPC Testers §5, Internet Archive | 7 | The owner-approved Internet Archive downloads (as built into the 12-18 images) |
| Bundled with D11E4 | 4 | The golden image itself |
| Apple's Monitors panel, `MonitorsCP.ppc` | 1 | The original D11E4 files (below). The panel is retired: our "Sounds & Monitors" replaces it and it comes off the disks, so it is a local copy, no longer read from the golden |

By kind: 9 68K, 18 PowerPC, 5 fat, 6 installers. By expected result: 25 run, 3 stop with their own alert, 6 are refused by the loader (a library D11E4 lacks), and 4 bundled programs are not established yet. Six carry an open ledger entry (or an unnumbered failure) in `known`.

### Fields

One program per line, 11 tab-separated fields; `#` starts a comment. `wsscorpus lint` enforces every rule below, and CTest runs it on this file, so a malformed row fails `make check` and CI.

| Field | Values |
| --- | --- |
| `id` | Unique; 1–40 characters of `a-z`, `0-9`, `-`, `.` |
| `kind` | `68k` (68K `CODE`, no `cfrg`); `ppc` (`cfrg`; any 68K code is only a stub of a few KB); `fat` (`cfrg` and a full 68K `CODE` set); `installer` |
| `source` | Where the copy came from: `cmp-ppc-reference`, `os921-cd`, `sdk-1993`, `owner-archive`, `internet-archive`, `d11e4-original`, `bundled` |
| `name`, `version` | The version is the short string of the program's `'vers'` 1 resource where it has one |
| `main` | The program file: a MacBinary path under `assets/corpus/` (`<id>/…/<name>.bin`), or an HFS path on the golden image (`:Folder:File`) for a bundled program |
| `data_sha256`, `rsrc_sha256` | SHA-256 of the data fork and of the resource fork (an empty fork hashes to `e3b0c442…`) |
| `expect` | What a **correct** system does at depth P0: `runs` (in the process list), `alert` (stops with its own alert), `loader` (the Code Fragment Manager refuses it), `crash`, or `unknown` (not established yet) |
| `known` | `-`, or the **open** ledger entries that stop it today (`F-NN`, `FBB-NN`), or `unnumbered` for a failure seen but not numbered |
| `evidence` | Where the expected result was observed |

`expect` and `known` together give the known-failure rule of decision 3: an outcome equal to `expect` passes; a different outcome on a program whose `known` is not `-` is a known failure and does not block a promotion unless it changes; a different outcome on any other program is a new failure.

### Local copies

`assets/corpus/` is git-ignored. `assets/corpus/<id>/` stands for a Copland volume's root: each Mac file is a MacBinary II file `<name>.bin` (the form goldenpatch's `hcopy` port reads), and each folder keeps its Mac name, converted from MacRoman to UTF-8 with `/`, `%` and control characters written as `%XX`. The real Mac name of a file is the one inside its MacBinary header.

The copies were made on 2026-12-20 with hfsutils (`hcopy -m`) from **read-only scratch copies** of the source images; no golden image was written. Three programs taken from the pm7500 Internet Archive image hash the same as the separately built G3 image's copies, so the runs on those images did not change them (`VERIFIED`).

**`monitorscp-ppc`** comes from Apple's D11E4 release, not from a project disk: unpack `Copland D11E4.sit` with `unar`, take `Mac OS 8 D11E4 (Debug)/Mac OS 8 Applications/MonitorsCP.ppc` with its `.rsrc` sidecar (AppleDouble: resource fork and Finder info), and write both forks as MacBinary II (type `APPL`, creator `????`) to `assets/corpus/monitorscp-ppc/MonitorsCP.ppc.bin`. `wsscorpus check` confirms the fork hashes.

### Commands

```bash
make wss-corpus      # check every row: local copies, and the bundled programs on WSS_GOLDEN (default: the pm7500 golden)
build/Release/tools/host/wsscorpus info FILE.bin...          # fork hashes, type/creator, 'vers', cfrg and CODE counts
build/Release/tools/host/wsscorpus check tests/wss/corpus/manifest.tsv [--root DIR] [--golden IMAGE]
build/Release/tools/host/wsscorpus lint tests/wss/corpus/manifest.tsv
build/Release/tools/host/wsscorpus scan (--golden IMAGE | --system DIR) [--verbose] TARGET...   # imports Copland lacks, any program (see WS-L)
```

`check` prints `OK`, `MISMATCH` (a fork hash differs, or a bundled program is missing from the image), `BAD` (not MacBinary II) or `SKIP (asset missing)` for each row, then a loud count of the skips. It exits 0 when every present copy matches, 1 on a mismatch or a bad copy, 2 on a format or usage error. On 2026-12-20 all 38 rows were OK, and the five bundled programs hash the same on all three goldens.

### Adding a program

1. A new download source needs the owner's approval first (decision 7).
2. Put the program, with what it needs, under `assets/corpus/<id>/` as MacBinary II files laid out as on the volume.
3. `wsscorpus info` gives the hashes, the `'vers'` string and the facts that decide `kind`.
4. Add the row, then `wsscorpus lint`, `make wss-corpus` and `make wss-links`.

### Corrections the binaries made

- **Netscape Navigator 3.01 is fat** (a `cfrg` and 38 `CODE` resources), not PowerPC as the PPC Testers §5 table says.
- **MacBench 5.0's program file is 68K** (20 `CODE` resources, no `cfrg`), not PowerPC as the same table says.

Not in the manifest: `BusErrProbe` (the project's own program, built from source) and the TeachText copies that came with the comparison set.

## WS-L: link closure

```bash
make wss-links       # every current golden present (WSS_GOLDENS); a missing golden is a loud SKIP
build/Release/tools/host/wsscorpus links tests/wss/corpus/manifest.tsv --golden IMAGE [--root DIR] [--verbose] [--fragments]
```

For each program with a PowerPC application fragment, `links` follows the imports the way the Code Fragment Manager does: by fragment name, first the program itself, then the files beside it, then every file under `:Mac OS Folder:`, depth first. It prints `LOADS`, or `LOADER` with the message the loader would show (−2804 "Can't load X, from Y, …" or −2807 "Can't resolve S from L"), and compares that with `expect`:

| Row | Passes when |
| --- | --- |
| `expect` = `loader` | a required import is missing |
| `expect` = `runs`, `alert` or `crash` | every required import resolves (weak ones may be missing) |
| `expect` = `unknown` | always: reported as `INFO` |
| No PowerPC application fragment | the manifest's `kind` is `68k` or `installer` |

A copy whose hashes differ from the manifest is refused. Exit status: 0 = no difference, 1 = a difference, 2 = usage or I/O error. `--verbose` lists every missing library and symbol, weak ones included; `--fragments` lists the system's fragments. `--system DIR` takes the system's fragments from a host folder of MacBinary files instead of an image (the unit test uses it).

On 2026-12-20, on all three goldens: 34 rows agree, 4 are `INFO`, none differs. The predictions match all seven loader stops seen in earlier runs (two of them word for word), and the system's 658 importable fragments export 27,153 symbols, of which the corpus imports 2,483 (M3 = 9.1 %).

### `wsscorpus scan`: the import-compatibility scanner (plan item C1)

```bash
build/Release/tools/host/wsscorpus scan (--golden IMAGE | --system DIR) [--verbose] TARGET...
```

`links` needs a manifest row; `scan` takes any PowerPC program and lists what Copland's libraries do not provide, using the same closure (`links.c`: the program's own folder, then the golden's `:Mac OS Folder:` or `--system DIR`, depth first, weak imports tolerated). `TARGET` is a MacBinary II file, a host folder (every MacBinary II file in it, recursively; a file in the folder that is not MacBinary II is skipped and counted), or an HFS path on the golden (`":Folder:File"`, read-only; its HFS folder is its own folder). For each program it prints each `cfrg` member, then, under a heading for the fragment concerned and per import library, the missing symbols (`STRONG` ones apart from `weak` ones, which the loader tolerates) and the libraries that were not found, then the loader result as `links` predicts it: `-2804` / `-2807` with the first fatal name, or `loads`. A program with no PowerPC code is `68K only (no 'cfrg'), nothing to link`. A library scanned on its own cannot import from the application that hosts it, so scanning a folder reports such a library as not loading. `--verbose` also lists the symbols of a library that is not found. Exit status: 0 = every program would load, 1 = at least one would not, 2 = usage or I/O error.

On 2026-12-21, on the pm7500 golden, `scan` agrees with `links` on all 38 manifest rows (the same loads / stops, the same message), apart from Netscape 4's count of resolved imports (19,498 against 19,479: `scan` also walks a second PowerPC member of the file that nothing imports). Internet Explorer 5.1.7 stops at the strong import `OTExitPatchPriv` from `OTClientUtilLib` (the message is the first fatal one, `-2804 Can't load OTInetClientLib, from RadioStream, from MacIE (Release)`, as `links` has it); SoundApp PPC 2.6.1 loads. Tests: `unit_wslinks` (section F, asset-free) and `unit_wsscan_golden` (the two programs on the golden; registered only when the golden and `assets/corpus/` exist).

## WS-R: resource fuzzing on file open

```bash
make wss-r                                   # pm7500, pmg3dt, pm7100 in turn (WSR_MACHINES); emulator
tests/wss/wsr/run_wsr.sh pm7500 [--exclude CASE]...
WSR_IMAGE=build/b4b2_staged/pm7500.img tests/wss/wsr/run_wsr.sh pm7500   # a staged image, not the golden
build/Release/tools/host/wssrsrc list        # the cases
build/Release/tools/host/wssrsrc gen DIR [--seed HEX] [--exclude CASE]...
build/Release/tools/host/wssrsrc verdict DIR/cases.tsv RUN_DIR/cst_report.json
```

D11E4 reads the contents of some resources in every file it opens ([step 0a](../../documentation/research/findings/WSS_Step0a_Resource_Types_Parsed_On_Open_2026-12-20.md)); F-33 (`'lang'`) and F-34 (`FOND`) were both a program's own data under one of those types. WS-R opens files built to break those readers, inside the guest, and checks that the system survives.

- **The cases** (`tools/host/wssrsrc/`): 127 synthetic files, written from the published formats and the two deep dives, never copied from a program. Per type (`'lang'`, `FOND`, `FONT`, `sfnt`, `BNDL`, `FREF` and six icon types) the design's cases (a) empty, (b) shorter than the header, (c) offsets past the end, (d) counts at their maximum, (e) fixed-seed random bytes, (f) plain text or a private record; `FONT` and `sfnt` sit behind a valid `FOND` that names them, as registration needs. 28 cases damage the resource map itself, 19 the header of a compressed resource. A control file is opened before and after. Random bytes are seeded per case by its name (`--seed` changes them all), so a case's bytes never depend on the others.
- **The runner** (`tests/wss/wsr/wsr_runner.c`) runs on the CST runtime in place of the CST's own tests, as the multitasking probe does. For each file named in `:WSR Cases:WSR List` it logs `BEGIN-FILE`, opens the file read-only (`HOpenResFile`), loads every resource (`Get1IndResource`, at most 32 types of 16), closes it, and logs a `FILE` line. A fault in its own task is caught and logged; the loop goes on.
- **`run_wsr.sh`** generates the cases, builds the runner, copies the machine's golden (Rule 15) and puts the files in a root folder `:WSR Cases:`, then runs `run_cst.py --only 1 2 3` on the copy, installing the WS-R runner with `--runner` (`build/cst/CSTRunner.bin` is not touched). The shared build steps run under a lock, so machines may be started together; `WSR_SKIP_BUILD=1` uses the already built runner and host tools. Set `WSR_IMAGE` (a path from the repository root) to copy a staged image instead of the golden; it is only read. `run_cst.py`'s own `VERDICT FAIL` is expected (the CST's IDs are absent); the WS-R verdict is the last line.

| | |
| --- | --- |
| Pass | Every case file has a `FILE … -> PASS` line (any return code from the open is fine; a caught fault is not); WSR-01 and WSR-03 read the control back; `SUITE END`; no task halt reported to the nub; no unexpected unhandled-exception message; no `TCoreServer` line. Debug asserts and other `0x0451` text are not failures (Rule 14): the verdict lists them against the file as notes |
| A file that kills the system | The run ends without its `FILE` line: the verdict names it ("began this file and never finished it"). Rerun with `--exclude` that case to test the rest |
| Not yet built | The second way in (the Finder opening the folder, which adds its bundle reading); a run on an end-user image (`--no-debugger-traps`) |

**First runs (2026-12-20).** On all three builds, every result below was the same:

- A `'lang'` resource that passes F-33's check panics the CoreResources server, and the next file opened dies.
- Eight bad resource maps panic the server or fault inside the open.
- Every `'sfnt'` traps during the open.
- Damaged compressed resources fault the decompressor and damage the heap until the control file no longer reads.

With the two system-killing cases run on their own, 94 of the other 124 files pass on `pm7100` and the G3 ([findings](../../documentation/research/findings/WSS_WS-R_First_Runs_2026-12-20.md)).

## QuickTime: open, draw, play

```bash
tests/wss/qt/run_qt.sh pm7500                                   # emulator; also pmg3dt, pm7100
QT_IMAGE=build/staged/pm7500.img tests/wss/qt/run_qt.sh pm7500  # a staged image, not the golden
QT_PREPARE_ONLY=1 tests/wss/qt/run_qt.sh pm7500                 # build the test disk, no emulator
```

A pass/fail check for every batch: can the image's QuickTime open, draw and play movies? It is not part of ADR-0012's design. Exit status: 0 = PASS, 1 = FAIL, 2 = setup error. It needs an image with D11E4's complete QuickTime library (`goldenpatch --quicktime-library`); on the placeholder it fails at QTM-01. As with every run, start it through `tools/scripts/emu_slot.sh`.

- **The movies** (`tools/host/qtmovies/`, `qtmovies gen DIR`): our own, computed, the same bytes on every host; 160 x 120, 10 frames/s, 2 seconds. `raw ` (24 bit), `rle `, `rpza`, `smc `, `cvid` and one with sound only; 440 Hz `raw ` sound on four. The picture is 4 x 4 fields in the eight corner colours of the RGB cube, changing by a formula; `movies.txt` lists every frame. `smc `, `rpza` and `cvid` follow the period encoders' rules that D11E4's decoders rely on (no run of blocks across a row end; `cvid` keeps 2 strips and sends codebook updates).
- **The runner** (`tests/wss/qt/qt_runner.c`, on the CST runtime): QTM-01 QuickTime is present; QTM-02 each movie's shape, and six frames of the stopped movie read back from the screen; QTM-03 each movie plays to its end in 2 seconds ±10 %, shows at least 3 different frames, and leaves the pixels around its window alone; QTM-04 68K code calls `OpenMovieFile` through trap `$AAAA`: -43 for a missing movie, and for `Animation.mov` a reference number that the native `CloseMovieFile` closes. A colour may differ from the same colour painted with QuickDraw by 20 a channel (24 for `cvid`): just over the one palette step (FF to EE) an 8-bit screen can add to white.
- **The verdict** (`qtmovies verdict`): every movie needs an `OK` line from QTM-02 and QTM-03, all four tests must pass, and no task halt, unhandled exception or server panic may be reported. Debugger text is counted, not failed (Rule 14). The last two lines name the machine and memory and give the verdict.
- Unit test: `tests/unit/test_qtmovies.c` (asset-free) decodes every movie with a decoder of its own.

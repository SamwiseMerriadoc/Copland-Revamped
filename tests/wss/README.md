# Whole-System Suite (WSS)

The project's second standing test suite, beside the CST: real programs and other people's inputs, from the kernel to the GUI. Adopted 2026-12-19 ([ADR-0012](../../documentation/decisions/architecture-decision-records/ADR-0012-whole-system-test-suite.md)); the design is [B4_Whole_System_Test_Suite_Design.md](../../documentation/testing/B4_Whole_System_Test_Suite_Design.md).

**Built so far** (step 0, desk work; nothing runs in the emulator yet):

| Step | What | Where |
| --- | --- | --- |
| 0a | Survey of the resource types D11E4 reads when a file is opened (the input list for WS-R) | [findings](../../documentation/research/findings/WSS_Step0a_Resource_Types_Parsed_On_Open_2026-12-20.md) |
| 0b | The corpus manifest and its checker | [corpus/manifest.tsv](corpus/manifest.tsv), `tools/host/wsscorpus/`, `tests/unit/test_wsscorpus.c` |
| 0c | WS-L link closure: each PowerPC program's imports against its own folder and the golden's `Mac OS Folder`, the loader's result predicted and compared with `expect` | [findings](../../documentation/research/findings/WSS_Step0c_Link_Closure_2026-12-20.md), `tools/host/wsscorpus/links.c`, `tests/unit/test_wslinks.c` |

Step 0 is complete. WS-R is next.

## The corpus manifest

[corpus/manifest.tsv](corpus/manifest.tsv) lists the programs WS-P (the program sweep) and WS-L (link closure) use: **names, versions and the SHA-256 of both forks, never the programs** (owner decision 7, 2026-12-19). It holds 38 programs:

| Group | Programs | Source |
| --- | --- | --- |
| The 7.5.5 comparison set (B3 CMP A-01 … A-10) | 7 | The PowerPC 7.5.5 reference's pre-first-launch image, as `make_copland_programs_image.py` copies them (ClarisWorks with its Claris folder, tools, fonts and preferences) |
| PPC Testers §1, native programs | 13 | Mac OS 9.2.1 CD, Apple's 1993 RISC SDK, the owner's archive |
| PPC Testers §4, installers | 6 | The owner's archive (as built into the 12-18 installer images) |
| PPC Testers §5, Internet Archive | 7 | The owner-approved Internet Archive downloads (as built into the 12-18 images) |
| Bundled with D11E4 | 5 | The golden image itself |

By kind: 9 68K, 18 PowerPC, 5 fat, 6 installers. By expected result: 24 run, 3 stop with their own alert, 7 are refused by the loader (a library D11E4 lacks), and 4 bundled programs are not established yet. Nine carry an open ledger entry (or an unnumbered failure) in `known`.

### Fields

One program per line, 11 tab-separated fields; `#` starts a comment. `wsscorpus lint` enforces every rule below, and CTest runs it on this file, so a malformed row fails `make check` and CI.

| Field | Values |
| --- | --- |
| `id` | Unique; 1–40 characters of `a-z`, `0-9`, `-`, `.` |
| `kind` | `68k` (68K `CODE`, no `cfrg`); `ppc` (`cfrg`; any 68K code is only a stub of a few KB); `fat` (`cfrg` and a full 68K `CODE` set); `installer` |
| `source` | Where the copy came from: `cmp-ppc-reference`, `os921-cd`, `sdk-1993`, `owner-archive`, `internet-archive`, `bundled` |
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

### Commands

```bash
make wss-corpus      # check every row: local copies, and the bundled programs on WSS_GOLDEN (default: the pm7500 golden)
build/Release/tools/host/wsscorpus info FILE.bin...          # fork hashes, type/creator, 'vers', cfrg and CODE counts
build/Release/tools/host/wsscorpus check tests/wss/corpus/manifest.tsv [--root DIR] [--golden IMAGE]
build/Release/tools/host/wsscorpus lint tests/wss/corpus/manifest.tsv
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

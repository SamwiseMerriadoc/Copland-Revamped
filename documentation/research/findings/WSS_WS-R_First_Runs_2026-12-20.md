# WS-R, Resource Fuzzing on File Open: First Runs

| Field | Value |
| --- | --- |
| Date | 2026-12-20 |
| Author | Claude (Opus) |
| For | [Whole-System Suite](../../testing/B4_Whole_System_Test_Suite_Design.md) family WS-R (design §4.2), build step 1 ([ADR-0012](../../decisions/architecture-decision-records/ADR-0012-whole-system-test-suite.md)) |
| Method | 127 synthetic resource files (`tools/host/wssrsrc`, asset-free, fixed seed) opened read-only by an in-guest runner on the CST runtime (`tests/wss/wsr/`), each resource loaded, the file closed; `wssrsrc verdict` judges the run and pins every non-runner nub message and task halt on the file being opened. How to run: [tests/wss/README.md](../../../tests/wss/README.md#ws-r-resource-fuzzing-on-file-open) |
| Images | Copies of the goldens promoted 2026-12-19 (pm7500 `86635e03…`, Gossamer `1b058230…`, pm7100 `20ca8604…`); the goldens are only read |
| Status | Record. **WS-R does not pass on any build.** It finds two ways to bring the system down and four groups of failures. All are new; the owner numbered the four groups F-35 to F-38 the same day; none is dissected |

## 1. Summary

WS-R found:
- **Two ways to bring the system down:** a `'lang'` resource that passes F-33's check, and a run of damaged compressed resources.
- **Four groups of failures:** the `'lang'` panic, bad resource maps, every `'sfnt'`, and compressed resources.

The four groups appear on **all three builds**, at the same code addresses where the system code sits at fixed addresses.

With the two system-killing cases run separately, 94 of the other 124 files pass on `pm7100` and on the G3. Some of those pass only with debug asserts. On `pm7500` the run without those two still died, at the compressed cases.

None of these failures existed in the project's record before today. They are failures of D11E4 itself, not of the project's patches. Each case is a file a program could carry in its own resource fork.

## 2. Pass rule, and one correction made today

A file passes when:
- the runner's open and load finish (any error code is fine);
- no task halt (`0x044d`) and no panic or unhandled-exception line arrive while it is open;
- the run reaches `SUITE END`;
- the control file still reads back afterwards (WSR-03).

This is the design's rule (§4.2) and Rule 14's separation. Debug asserts and other `0x0451` text are **not** failures: the verdict lists them against the file as notes.

The first version of the verdict also failed a file for asserts alone. It was corrected the same day, and the unit test now holds a file that passes with an assert. Every run below was judged again from its saved report with the corrected rule. This needed no new emulator run (`wssrsrc verdict`, deterministic case lists).

## 3. Runs

| Run | Machine | Cases | Result |
| --- | --- | --- | --- |
| `20261220_091713` | `pm7500` | all 126 | died at `lang-d-countmax`, after `lang-c-passff` |
| `20261220_093328` | `pm7500` | all but `lang-d-countmax` | died at `lang-e-rand128`, after `lang-c-passff` |
| `20261220_100029` | `pm7500` | `lang-d-countmax` only | **PASS** (one debug assert) |
| `20261220_100129` | `pm7500` | `lang-c-passff`, then `map-readonly` | died at `map-readonly` |
| `20261220_100725` | `pm7500` | all but those two | 89 passed; died at `cmp8-random`; 10 not reached |
| `20261220_101400` | `pm7500` | the 10 not reached | 8 of 10 passed; WSR-03 failed |
| `20261220_101500` | `pm7500` | `cmp8-random` only | **PASS** (seven heap asserts) |
| `20261220_101600` | `pm7100` | all but `lang-c-passff`, `cmp8-random` | 94 of 124 passed; WSR-03 failed |
| `20261220_101657` | `pm7100` | `lang-c-passff` only | died at WSR-03 (the control file) |
| `20261220_102246` | `pm7100` | `cmp8-random` only | **PASS** (seven heap asserts) |
| `20261220_102340` | `pmg3dt` | all but `lang-c-passff`, `cmp8-random` | 94 of 124 passed; WSR-03 failed |
| `20261220_102438` | `pmg3dt` | `lang-c-passff` only | died at WSR-03 (the control file) |
| `20261220_103033` | `pmg3dt` | `cmp8-random` only | **PASS** (seven heap asserts) |

Run directories are under `build/b2s_stress_env/runs/` (local); screenshots are in `screenshots/2026-12-20/`. Each run was a fresh copy of the golden, with a 300-second timeout, except the first, which had 900 seconds.

## 4. Failures, by group

### 4.1 A `'lang'` resource that passes F-33's check brings the system down (all three builds, `VERIFIED`)

**F-35.** **Case.** `lang-c-passff` is a `'lang'` resource that passes the check added for F-33, with every other byte set to `0xFF`.

**What happens.**
1. Opening it raises the same panic that MacBench raised: `CoreResources PANIC: Unhandled Exception in TCoreServer::HandleRequest`, file `TCoreServer.cp`, line 359.
2. The open itself returns error 708 (on `pm7500`).
3. **The next file opened then dies**, whatever it is: `lang-d-countmax`, `lang-e-rand128`, `map-readonly`, or the control file in WSR-03. Each of those passes on its own.

The death has the same signature on all three builds: `Unhandled non-task exception at 0xC01D7CCC, task 'CSTS', type kStackOverflowException`, followed by an unresolvable page fault at `0xC00143E0`. That is four runs, three machines, four different next files.

**Reading.** F-33's check lets this resource through. The CoreResources server panics while walking it, and after that panic the server's state is damaged enough that the next request overflows a stack. That the panic damages the server is a `HYPOTHESIS`. That the next open dies is `VERIFIED`.

### 4.2 Bad resource maps: the same server panic, and faults inside the open (all three builds, `VERIFIED`)

**F-36.**

| Case | What it has | Result |
| --- | --- | --- |
| `map-tl-off` | type-list offset `0xFFF0` | CoreResources panic (line 359), task halt; the system goes on |
| `map-typecount-max` | 32,767 types, two present | the same |
| `map-reflist-off` | reference-list offset `0xFFF0` | the same |
| `map-ref-data-past` | data offset `0xFFFFF0` | the same |
| `map-random-body` | random bytes after the map header | the same |
| `map-nl-off` | name-list offset `0xFFF0` | panic, then an unmapped-memory fault inside `HOpenResFile`, at address `0x0448F000` (`0x0448F00A` on `pm7500`) |
| `map-reflist-loop` | reference list pointing back at the type list | the same |
| `map-name-off-past` | name offset `0x7FF0` | the same |

Unlike 4.1, these panics did not bring down the next open in these runs. The other 20 map cases pass on all three builds, among them an empty file, a read-only map, duplicate IDs and duplicate types. Two of them pass only with asserts (§5).

### 4.3 Every `'sfnt'` traps during the open (all three builds, `VERIFIED`)

**F-37.** All nine `'sfnt'` cases trap inside `HOpenResFile`, each at `pc = 0xC010C304`. Each case puts its `'sfnt'` behind a valid `FOND` that names it. The cases run from an empty resource, through one byte short of the offset table, to random data.

The one exception is `sfnt-a-empty` on `pm7100`, which faults on unmapped memory at another address. The same address on every machine points at a single place in system code.

That the trap is a deliberate `tw` (a debugger break, like the 13 trap stubs) rather than a fault is a `HYPOTHESIS`. On an end-user image with `--no-debugger-traps` the outcome may differ, and that has not been run.

### 4.4 Compressed resources: decompressor faults, heap damage, a system death (all three builds, `VERIFIED`)

**F-38.** **Version-8 header faults.** Seven of the compressed cases fault while their resource loads, on every build:
- **`cmp8-hlen0`, `cmp8-hlenmax`, `cmp8-usize0`, `cmp8-usizemax`, `cmp8-usizebig`:** a header length of 0 or `0xFFFF`, or a decompressed size of 0, the maximum, or 256 MB. These fault at the same code offset, address `0xFFFF0B54`.
- **`cmp8-trunc`, `cmp8-short`:** faults after heap asserts ("tags == 0" in `MemoryBlock.c`).

**Heap damage that accumulates.** Compressed cases that "pass" still leave heap asserts behind (`MemoryBlock.c`, `MemoryDebug.c`, `BigBlockAllocator.c`). Later loads then fault on addresses such as `0xBBBBBBBF` and `0x0000310C`. The `0xBB` fill looks like freed memory (`HYPOTHESIS`).

After the compressed cases:
- **On all three builds**, the known-good control file no longer reads back (WSR-03 fails).
- **On `pm7500`**, the system died outright at `cmp8-random` (run `100725`).
- **On its own**, `cmp8-random` passes on every build, with seven heap asserts.

So the damage builds up across files, and a program that opens several damaged compressed resources can bring the system down.

**Cases that depend on order.** On `pm7100` and the G3 the later compressed cases fail; run on a fresh system (`pm7500` run `101400`), most of them pass. `cmp-preload` fails on every build. `cmp-notcmp` (the compressed attribute on plain text) fails on `pm7500` and passes with asserts on the other two.

## 5. What passes with debug asserts only (notes, not failures)

| Files | Assert |
| --- | --- |
| All 10 damaged `FOND` cases | `FontFamilyList.c` line 386, `"status"`; `FOND-d-assocmax` also the association-count assert |
| `lang-d-countmax`, `map-zero` | `ResourceDirectory.c` line 1335, `"type != 0"` |
| `cmp8-dcmpid`, `cmp9-dcmpid`, `cmp-ver7`, `cmp-verff` | `ResourceDirectory.c` line 1116 (no such decompressor) |
| `map-name-len-past` (`pm7100` only) | `BigBlockAllocator.c` line 313 |

The `FOND` asserts are most likely D11E4's own refusal path, which F-34's fix now takes (`HYPOTHESIS`). Every `FOND` case, the valid control `FOND-ok` and the style-table case pass.

## 6. What passes cleanly on all three builds

- the control;
- the other `'lang'` cases;
- every `FONT`;
- every `BNDL` and `FREF`;
- all 30 icon cases (`ICN#`, `ics#`, `icl8`, `icl4`, `ics8`, `ics4`, including oversize);
- the other map cases: 19 of the 28 cleanly on `pm7500` and the G3, 18 on `pm7100`.

## 7. Next

1. **Numbers.** The owner numbered the four groups as proposed (2026-12-20): **F-35** `'lang'` (§4.1), **F-36** resource maps (§4.2), **F-37** `'sfnt'` (§4.3), **F-38** compressed resources (§4.4) ([ledger](../../failures/LEDGER.md)). Each gets a deep dive when it is dissected or cleared (rule 6).
2. **The gate.** WS-R joins the promotion gate as built (ADR-0012). The owner decided on 2026-12-19 (design §7, recommendation 3) that open failures do not block. They go on a known-failure list keyed to their ledger numbers, only new or changed failures block, and a fix removes its entry in the same batch. The verdict does not read such a list yet: building it (F-35 to F-38 as the first entries) is the next WS-R step.
3. **Still to build:** the second way in (the Finder opening the folder), and an end-user-image run (`--no-debugger-traps`, where the asserts and the `'sfnt'` trap may behave differently).

# ISO suite results (memory isolation, ISO-1 to ISO-6)

Suite: [tests/iso_suite](../../tests/iso_suite/README.md). Design:
[B4 Isolation Proof and Soak](B4_Isolation_and_Soak_Design.md). Last change: 2026-12-24.

| Machine | ISO-1 | ISO-2 | ISO-3 | ISO-4 | ISO-5 | ISO-6 |
| --- | --- | --- | --- | --- | --- | --- |
| Power Mac 7500 (pm7500) | PASS | PASS | PASS | PASS | PASS | PASS, see below |
| Beige G3 (pmg3dt) | PASS | PASS | PASS | PASS | PASS | PASS, see below |
| Power Mac 7100/80 (pm7100) | not run | not run | not run | not run | not run | not run |

**The two PASS rows are on different disks and runner versions** (7500: batch 13 disk, first version of the runner;
G3: the F-69 repair disk, see below). They will be replaced: the
final set runs on all three machines, with one runner version and on the disks of the next promotion.

## Power Mac 7500, 2026-12-23, 128 MB (batch 13 disk, first version of the runner)

Two runs on the same disk (SHA-256 starting `f9d2fe16625e5947`) with the same ISO Runner (`b2d0d1eb526b7b30`):
ISO-1 alone, and ISO-2 to ISO-6. **VERIFIED** from the two `cst_report.json` files; merged with
`isoreport`.

| Test | Recovered faults | What was seen |
| --- | --- | --- |
| ISO-1 | 41,035 | 573 areas; 62,185 probes; no failure; 2,983 declared-readable pages that did not load |
| ISO-2 | 15,286 | no copy of the canary |
| ISO-3 | 313 | 38 private areas of 7 other spaces, all isolated at the sampled addresses |
| ISO-4 | not recorded here | the program of another kernel process faulted at the load |
| ISO-5 | 292 | 256 addresses, 68K and PowerPC agree |
| ISO-6 | 56,100 | sweep and canary hunt passed with 1,982 load tasks started and 13 file system passes, none failed |

**ISO-6.** The runner itself reported SKIP, because the run that held ISO-6 did not hold ISO-1 (no result at
rest). The load did run and the sweep was complete. The PASS is `isoreport`'s comparison of the two runs.
Its limits: this ISO Runner wrote no area list under load, so areas were not compared; and each run printed
only its first 100 finding lines (of 2,983 and 2,928 counted pages), so only those were compared.

## Beige G3, 2026-12-23, 128 MB

Details and every run: [F-69 report](../failures/F-69_beige-g3-grand-central-user-access.md), section 4.

- **FAIL first** (disk `bbb12662`, runner `b2d0d1eb`; runs `20261223_132251`, `20261223_132515`): ISO-1 and ISO-6
  read `6D000000-6D03FFFF` from user mode. That is [F-69](../failures/F-69_beige-g3-grand-central-user-access.md).
- **PASS with the F-69 repair** (scratch disk `afc559d9`, not promoted): `20261223_141302` (ISO-1) and
  `20261223_142021` (ISO-2 to ISO-6), runner `71287dc2`, merged with `isoreport`; `20261223_185821` (ISO-1, ISO-2
  and ISO-6 in one start), runner `1889a87f`. **VERIFIED** from the ISO Runner's own lines.
- The goldens hold the repair since 2026-12-24 (B4 batch 16); the suite was not run on them.

## Power Mac 7100/80

Not run.

## The "declared readable, load faulted" report

It is the same kind of report in both runs, between `68200000` and `6B50FFFF`.

- **VERIFIED** (area list of the runs): every printed address lies in one of five global, resident, sparse
  areas: one at `68200000` (16 MB, owner 0, user read-only), and four owned by the kernel process at
  `693F9000`, `69A7B000`, `6A1FE000` and `6AB80000` (6.5 to 9.5 MB each).
- **VERIFIED** (Apple, *Microkernel and Core System Services*, 1996-04-19, `kSparseArea` and the unmapped
  memory exception): a sparse area gets memory only as needed, and a load from a page that has none raises
  an unmapped memory exception. So this is how D11E4 is designed to work, not a hole in the protection.
- **Assumed:** that these faults were unmapped memory exceptions. These runs did not record the exception
  kind. The ISO Runner now does: only unmapped faults in sparse areas count as designed.
- **STRONGLY SUPPORTED:** the four kernel areas are memory reserves of kernel allocators (the
  reconstructed `PageAllocator` makes such sparse areas). **UNKNOWN:** what uses the area at `68200000`.
- **UNKNOWN:** whether the pages that were counted but not printed also lie in sparse areas.

Later versions of the runner and `isoreport` fail ISO-6 when a file system pass fails under load; in these
runs none did (13 passes, 0 failed, no create errors).

What a PASS does not prove is listed in the [suite's README](../../tests/iso_suite/README.md).

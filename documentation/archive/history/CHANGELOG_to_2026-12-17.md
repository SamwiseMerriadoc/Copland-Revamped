> **Archived 2026-12-17 ([ADR-0011](../../decisions/architecture-decision-records/ADR-0011-documentation-structure.md), phase P4), verbatim below this note (only relative link targets re-pointed); not maintained.** The current changelog is [CHANGELOG.md](../../../CHANGELOG.md).

# Changelog

## [Unreleased] - 2026-12-17 — Documentation consolidation, phase P3: failure ledger as an index, deep dives in `failures/`, rule 6 to three documents ([ADR-0011](../../decisions/architecture-decision-records/ADR-0011-documentation-structure.md))

### Documented
- **New [failure ledger](../../failures/LEDGER.md):** one row for every numbered failure (F-01…F-29 and FBB-1…FBB-12; F-07 marked never assigned, F-03 isolated). Each row links the failure's deep dive, its dossier in the archived ledger, or both.
- **The old 283 KB ledger is archived verbatim** in `documentation/archive/testing/` (only relative link targets re-pointed). Its path keeps a short redirect page.
- **The 21 deep dives moved to `documentation/failures/` as `<ID>_<slug>.md`** (decision D4). Each old path keeps a one-line redirect stub, so outside links keep working. The stubs keep the old path in use, so git records each move as a new file: the earlier history is under the old path (`git log -- <old path>`).
- **258 relative links in 35 files** were re-pointed. Links to the ledger with no section anchor now go to the new index; links to a ledger section go to the same section in the archive.
- **Rule 6 now asks for three documents plus the index** (decision D3): the deep dive, one ledger row and one CHANGELOG line. The chronology and status page change only when the stage or overall state changes. The change is in `AGENTS.md`, in the `f-series-deep-dive` skill and template, and in its checker, `check_sync.py`, which now also accepts FBB IDs.
- The Discord workflow and `discord_post_docs.sh` watch the new ledger path. Two code comments that cited old paths were updated.
- **No-loss check:** all 22 moved files match their originals line for line, link targets set aside.

## [Unreleased] - 2026-12-17 — Documentation consolidation, phase P2: one-page status, open blockers only ([ADR-0011](../../decisions/architecture-decision-records/ADR-0011-documentation-structure.md))

### Documented
- **`progress/current-status.md` rewritten as one current page** (rewritten, never appended): stage, golden images (`02ecfbb1…` / `fae4d579…` / `db42664a…`, re-hashed `VERIFIED`), what works, and open work. The previous 84-line log is archived verbatim in `documentation/archive/progress/`; only relative link targets were re-pointed.
- **Corrections found while rewriting:** F-03 stays *isolated* (32 MB RAM floor), not cleared. F-07 was never assigned.
- **`progress/blockers.md` reduced to open items:** only item 8, the B4 exit gate (ADR-0009 Phases 4–5), remains open. Item numbers are kept, and the full earlier list (items 1–7, the closed B3 gates) is archived verbatim. Links in ADR-0010 and the F-25 deep dive that cite a specific old item now point to the archive.
- **Item 4 (CI parity) closed:** GitHub Actions runs on Copland-Revamped, and every workflow passed for `b7723da` (`VERIFIED`).
- **`progress/completed.md` folded into the roadmap:** the file moved to `documentation/archive/progress/` (history kept with `git mv`), and the roadmap gained the completion dates and the 2026-11-22 restructuring note.
- `AGENTS.md` repository map, the documentation index, ADR-0011 progress and the `f-series-deep-dive` skill's status-page step updated to match.
- No-loss check: every line of the old pages is present in the archive (with link targets set aside).

## [Unreleased] - 2026-12-17 — Documentation consolidation, phase P1 ([ADR-0011](../../decisions/architecture-decision-records/ADR-0011-documentation-structure.md))

### Documented
- **ADR-0011, "one home per fact":** records the owner's documentation decisions D1–D7 of 2026-12-17 and work phases P1–P7.
- **New `documentation/README.md` index:** every tracked document, one line each, with its status. The failure ledger, the plain-language overview and the 14 previously unlinked documents are now in it.
- **Corrected "not pushed" claims:** in `current-status.md`, the FBB-12 deep dive, the ledger's FBB-12 row and the FBB-12 CHANGELOG entry. Those commits are on Copland-Revamped (`VERIFIED`: `origin/feat/f22-b2s-ndrv-live` = `origin/develop` = `dddea24`).
- **Dated promotion updates** added under the status lines of the FBB-5, FBB-6, FBB-10 and FBB-11 deep dives. The original lines are kept.
- **Banners on historical documents** (not maintained): the Alpha and Beta v2.5 master documents, the restructuring plan and report, the repository audit and the Gossamer B2-S summary.
- **Banners on outdated documents** (refresh planned): the architecture overview, the hardware model and `completed.md`.
- The `f-series-deep-dive` skill's index step now matches the new Failures table. No files were moved; rule 6 is unchanged until phase P3.

## [Unreleased] - 2026-12-16 — FBB-12 promoted: per-process 68K exception-exit cleanup in the goldens

### Changed
- `config/pef/canonical/68kExceptionVectors.pef` pinned to the per-process-cleanup build `fef2a8cd…` (23,072 B; was `e9faf417…`, the 2026-12-08 B3-closure build); its SHA updated in `tools/image-analysis/b2s_golden_patcher.py` and the C99 `tools/host/goldenpatch`, and the CTest golden pin re-pinned.
- Promoted golden images (`VERIFIED`, owner-delegated decision #3): `copland_b3_piedmont_256mb_pm7500.img` `02ecfbb1…`, `copland_b3_piedmont_256mb_gossamer.img` `fae4d579…`, `copland_b3_piedmont_256mb_pm7100.img` `db42664a…` (rebuilt from the staged `pm7500`; the 7100 builder is not bit-reproducible — 6 date bytes). The C `goldenpatch` reproduced the staged `pm7500`/Gossamer builds byte for byte (`build/logs/promotion_gate_20261216.log`, `GATE_EXIT=0`); full CST PASS on all current builds (`20261216_084918`, `20261216_085335`, `20261216_085757`; 0 unexpected); A-05 ×2 `20261216_090211` and A-01 `20261216_090715` PASS on the staged images; post-pin `make check` 26/26 (`EXIT=0`). Previous images kept as `*.pre_fbb12.img`. [FBB-12 Deep Dive](../../failures/FBB-12_exception-exit-cleanup.md)
- Also: `tools/host/goldenpatch --help` and the `tools/host/CMakeLists.txt` comment: the stale "stage 4b+ installs are being ported one by one" warning replaced with the current state — all stages ported 2026-12-15, `--json-report` still refused, stage-4b+ flags required and validated against the golden path.

## [Unreleased] - 2026-12-16 — ADR-0009 Phase 3 recorded complete; equivalence-gate and docs fixes (B4)
### Changed
- `tools/host/check_toolchain_equivalence.sh`: the D11E4-era manifest's canonical comparison now maps `BlockStorageServer_D11E4.pef` to the pinned `config/pef/canonical/BlockStorageServer.pef` (same library, pre-rename name); a manifest whose PEF has no pinned canonical file prints a loud SKIP naming it (was silent). Host gate after the fix: `16 identical, 0 different, 0 skipped` (`build/logs/toolchain_eq_b4_20261216.log`); the container dry run of the new CI job gives `15 identical, 0 different, 1 skipped` on a fresh tree (`cst_hello`'s ELF object is not built by any current script).
### Documented
- PEF count truth-up (12 manifests): `README.md` quick start, `documentation/platforms/debian.md`, `documentation/platforms/fedora.md`, `documentation/development/build-instructions.md`; the build-instructions toolchain line now names the C99 `tools/host/elf2pef` as what `make pef` uses, with the frozen Python kept as the equivalence gate (`make toolchain-eq`).
- ADR-0009 status and `Python_Code_Register.md` §4: Phase 3 (images) recorded complete — the C `goldenpatch` reproduces the pm7500 golden byte-for-byte (`FINAL aa291f15…`, `cmp` identical, re-verified 2026-12-16); the canonical-only input refusal stays, so staged builds with modified PEFs remain the frozen Python's role.

## [Unreleased] - 2026-12-16 — CI: Fedora toolchain-equivalence job; Debian job relabelled (B3)
### Added
- `.github/workflows/build-linux.yml` `fedora-toolchain-eq`: a `fedora:45` container job with the powerpc64 cross gcc that builds the host tools, the 12 PEFs and the CST guest probes, then runs the ADR-0009 equivalence gate (`make toolchain-eq`), recorded honestly either way (OK / NOTE / FAIL; no `continue-on-error`). **Tested by a podman dry run, not GitHub** (the workflow only runs on push/PR): the first dry run caught that `fedora:45` ships without `diffutils`, which made every comparison fail (`0 identical, 48 different`, `cmp: command not found`); the install line now includes it. The second dry run (fixed steps, fresh export): `EXIT=0`, `15 identical, 0 different, 1 skipped` (`build/logs/ci_dryrun_fedora45b_20261216.log`; the failing first run is `build/logs/ci_dryrun_fedora45_20261216.log`).
### Changed
- The workflow's Debian job is now `ubuntu-build` ("Ubuntu 24.04 build (Debian-family proxy)", RV-04) and the workflow name follows — CI no longer claims to be Debian verification; the README's Debian row stays a local-verification record.
- `README.md` Windows row: "VERIFIED (MSVC, 2026-11-22)" → "VERIFIED in CI (MSVC, Windows Server 2022 runner, every push); not yet run on a Windows 11 desktop" — the MSVC lane (`build-windows.yml`) builds and runs the host unit tests on every push, but no Windows 11 desktop run is recorded.

## [Unreleased] - 2026-12-16 — `make check-min` for hosts without the cross toolchain (RV-01, B2)
### Added
- `make check-min`: build, unit tests (CTest and the Python unit tests), lint and docs, ending with a loud SKIP that names the two gates it does not run (`cst-guest` needs a PowerPC cross gcc; `toolchain-eq` needs the canonical PEFs and `assets/`). `make check` stays the full gate on the reference host; `AGENTS.md` §3 names both (owner-delegated decision, 2026-12-16). Evidence: `build/logs/check_min_b2_20261216.log` (`EXIT=0`).

## [Unreleased] - 2026-12-16 — Host tools: `ch_dirname` empty-path heap overflow fixed; `enduserpatch` refuses an empty `--out`
### Fixed
- `libcoplandhost` `ch_dirname("")`: the no-separator branch wrote `"."` (2 bytes) into the one-byte allocation `ch_xstrdup("")` returns — a heap overflow (2026-12-15 repository review, RV-08; reachable from `enduserpatch --out ""`, which passes the empty path to `refuse_golden_dir`). The branch now frees that allocation and returns a fresh `ch_xstrdup(".")`. Everything else is unchanged: `ch_dirname("/")` still returns `"/"` and `ch_dirname("c.json")` still returns `"."`; both are now pinned by tests.
- `tools/host/enduserpatch`: an empty `--out` is refused at argument validation, before any path resolution or image I/O, with `--out requires a non-empty path`.
- Tests: `unit_coplandhost` adds `ch_dirname("")` → `"."` and `ch_dirname("/")` → `"/"`; `unit_enduserpatch` adds case G (`--out ""` refused). Negative check under ASan with the pre-fix code: `heap-buffer-overflow ... WRITE of size 2 ... in ch_dirname` (buf.c:318) and both tests fail; with the fix both pass in the normal build and in `build/asan` (`-fsanitize=address,undefined`). `make check` 26/26.

## [Unreleased] - 2026-12-15 — End-user builds from the `.sit` work again
### Fixed
- `b2s_golden_patcher.py` `add_keepsake_file`: a fresh, never-booted volume, which is what an end-user build from the `.sit` produces, lacks the folders this step writes into, so the build stopped there. The step now creates the missing folders with `hmkdir`, dated like `Mac OS Folder`, and restores every timestamp `hfsutils` takes from the clock. The golden path never takes this branch: both goldens rebuild byte-identical (pm7500 `aa291f15…`, gossamer `055017bc…`). The C99 `goldenpatch` accepts only the canonical B2 source, so it does not need the branch.

## [Unreleased] - 2026-12-15 — End-user stage: debugger assert traps off
### Added
- `tools/host/enduserpatch` (C99), stage `--no-debugger-traps`: owner decision 2026-12-15, Study C option (b).
  - What it does: in `Mac OS Folder:System Libraries:Debugger`, the 13 `tw` trap words behind `DebugStr`/`DebugAssert`/`Debugger`/`SysBreak*` become `nop`. An assert then returns instead of entering the kernel debugger nub, which freezes a machine that has no host on serial.
  - Scope: end-user images only. It refuses any output under `assets/disk-images` and is not part of `goldenpatch`. Developer and CST images keep the nub.
  - Safeguards: it accepts only the exact stock D11E4 library (`0309ad75…`) or the already-patched one (`6f8e74fb…`, which it leaves as is). It checks every old word, the patched hash and the unchanged resource fork.
  - Test `unit_enduserpatch`: runs on the local pm7500 golden; registered only when that image exists. It covers the refusals, a patch that changes exactly 13 words, idempotency and the unknown-library refusal.
  - Live result: no-host pm7100 on the tool's output (SHA-256 `91c2cd9e…`); SystemProcess and Chooser open/close stay responsive.
  - Cost: assert messages are discarded.

## [Unreleased] - 2026-12-15 — Play mode: pm7100 seeding parity
### Fixed
- `copland_play` no longer seeds the pm7500 Open Firmware `nvram.bin`/`pram.bin` on `pm7100`, a PDM board with no Open Firmware. This matches the harness (`copland_stress_env.py` `_seed_nvram_files`) and is logged in the session log.

## [Unreleased] - 2026-12-15 — ADR-0009 Phase 3: `goldenpatch` ops 26–50 (every golden-path op)
### Added
- `tools/host/goldenpatch`: the last three installs ported (`add_vectors_file`, `add_gestalt_library`, `add_keepsake`; pm7500 ops 48–50, gossamer 61–63). The frozen tool makes them with `hfsutils` (`hmount`/`hcopy -m`/`humount`) on the written image; the new `hfs_hcopy.c` reproduces the bytes that sequence leaves (bitmap allocation, fork data, catalog B*-tree insert with node splits, folder valence, MDB rewrite, then the frozen timestamp restore). It is an independent C implementation; no `hfsutils` code is used. **The full per-op list and the FINAL hash now match the frozen Python on both machines** (pm7500 `aa291f15…`, gossamer `055017bc…`). The moved-file test runs all 50 / 63 ops and compares the three added files; the `.partial` test now checks the success path against the pinned pm7500 golden hash and a die-after-staging path. Still not ported: the `--json-report` build report. `make check` 25/25.
- `tools/host/goldenpatch`: `gestalt_hardware_hook` and `block_storage_server` ported (pm7500 ops 46–47, gossamer 59–60).
- `tools/host/goldenpatch`: fourteen more stage-4b+ installs ported (ops 32–45, `patchesserver_nil_guard` through `early_pool_for_ceiling`). The ported prefix now reproduces the reference op-for-op through pm7500 op 45 and gossamer op 58; five ops remain. The moved-file test relocates all 30 files the ported ops patch (was 10) and guards op counts 45 / 58.
- `tools/host/goldenpatch`: six more stage-4b+ installs ported (`aelib_coercion_fix`, `mixedmode_zero_fill`, `textcommon_nil_out_guard`, `menus_nil_out_guard`, `menus_mdef0_menuproc`, `memory_handle_check`). The ported prefix now reproduces the reference op-for-op through pm7500 op 31 and gossamer op 44. `libcoplandhost` gains `ch_pef_fragment_toc` and `ch_pef_loader_last`. The moved-file test's op-count guard is 31 / 44. `make check` 25/25.

## [Unreleased] - 2026-12-15 — FBB-12: 68K Exception-Exit Cleanup per Process
### Fixed
- **FBB-12** (owner numbered 2026-12-15; committed on `feat/f22-b2s-ndrv-live`, pushed to Copland-Revamped): `source/copland/system/blue_box_68k_exception_vectors.c`. The exception exit's once-flag `gExceptionExitStarted` and `HideApplicationLayer`'s `hidden` are now per-process sets (`ExitProcessSet`, `FirstTimeForProcess()`, 8 slots keyed by `CurrentKernelProcessID()`). Every program's 68K exception exit runs on the Blue Box's own library instance, so the plain flags made every crash after the first in a boot skip its cleanup (released-stack range, layer hide, GX disposal, Windows cache). Re-test on `pm7500`: A-05 BusErrProbe ×2 `20261215_060351`, A-01 `20261215_060842`, `make check` PASS. R1 build 22,672 B → 23,040 B; the canonical `68kExceptionVectors.pef` is unchanged until promotion. [FBB-12 Deep Dive](../../failures/FBB-12_exception-exit-cleanup.md)
- **FBB-12 follow-up** (owner decision 2026-12-15): a process's entries in both exit sets are now removed once its exception exit is complete (`ForgetExitProcess()`, called after the last cleanup step and before `ExitTask`; a free slot is taken first). Before this, nothing removed them, so a later program reusing a crashed process's ID would have skipped its cleanup. `HideApplicationLayer`'s set moved to file scope (`gHiddenProcesses`). `make check` 25/25. [FBB-12 Deep Dive §3.1](../../failures/FBB-12_exception-exit-cleanup.md)

## [Unreleased] - 2026-12-14 — ADR-0009 Phase 3: `goldenpatch` C99 Port (B2-S Golden Patcher)
### Added
- `tools/host/goldenpatch`: C99 port of the frozen `b2s_golden_patcher.py` image-patching path (ADR-0009 Phase 3 — the B4 exit gate, Python removal). The ported prefix reproduces the reference op-for-op on both goldens — pm7500 to op 25, gossamer to op 38 — and the stage-4b+ install table ports 11 installs through `windows_dead_stack_windows`; the remaining 25 are unported (production stops at the first), so the FINAL goldens are the next increment.
- New CTests: moved-file (relocates every stage-4b target, compares data + resource forks byte-for-byte, canary-proven non-vacuous), resource-fork guards (from the 10:09 crash fix), generated-table size, and a non-ASCII `--finder-menu-title` refusal check. `libcoplandhost` gains `hfs_expand.{h,c}` and 8 `static inline` PPC helpers. `make check` 17/17; ASan green; MSVC `/W4 /WX` was red in CI on this commit (C4267 in `pef.c`, C4702 in `hfsinject.c`; fixed in the follow-up `fix(b4)` commit).

## [Unreleased] - 2026-12-13 — Interim Developer Play Mode (`copland_play`)
### Added
- Interim developer play mode (ADR-0009 Phase 3 work order, step 3): `tools/host/copland_play/copland_play.c` boots `pm7500`, `pmg3dt` or `pm7100` under the in-repo DingusPPC on a real X display and leaves the machine to the developer. It copies the machine's B3 Piedmont golden to a persistent image with a sha256 sidecar at copy time, spawns dingusppc with the B2-S stress harness's argv and RAM bank maps, types the machine's boot words at the harness's exact pacing (pm7500: P2 words + OFPT script + `setenv load-base` + scsi try; pmg3dt: Gossamer shim with runtime `LEGACY-ROOT-7200` filtering read from the boot image's PSMotherboard; pm7100: none — the ROM self-boots), then serves TLLNub events with a built-in responder (PrintfMsg → continue, TaskHalted → propagate). NVRAM/PRAM are seeded from the stress env's golden seeds on first use only; `--fresh` re-copies and re-seeds, `--ram MB` overrides the bank size. Ctrl-C or closing the window ends the session cleanly; exit status 0 for normal endings, 1 for tool-detected failures. The tool never drives input and spawns no Xvfb — suites stay with the frozen harness / `run_cst.py`. Verified live on all three current builds: each reached the Copland Finder desktop with 0 TLLNub events and 0 serial send timeouts (`build/logs/copland_play_*_20261213_*.log`, `screenshots/2026-12-13/*_play_*/`).
- `documentation/development/build-instructions.md`: "Developer Play Mode (interim)" section (usage, state layout, seeding semantics, exit codes, scope limits); `screenshots/README.md`: play-session captures use run ids `<HHMMSS>_play_<machine>`.
### Fixed
- Four tool-side bugs found by the live runs above (`b9a4989`, `a460f99`): the Open Firmware prompt wait inverted `drain_sec`'s return contract (1 = pattern found, 0 = timeout) while its callers read the opposite, producing both a bogus fatal on a detected prompt and blind boot-word typing on a slow boot (53 serial send timeouts); missing first-use NVRAM/PRAM seeding (unseeded NVRAM makes Open Firmware take a much slower path); a seed-path join that pointed the copier at the golden directory and truncated the destination before failing on an unreadable source, leaving zero-length files later runs treated as seeds; and an exit status of 0 even on failures. `make check` 11/11 after each fix.

## [Unreleased] - 2026-12-13 — Discord Posting Workflows; SHA-256 Padding Fix
### Added
- Discord posting workflows (ADR-0009 Phase 3 work order, step 2): `.github/workflows/discord-docs.yml` (push to `develop` touching any of ten allowlisted documentation files, or manual dispatch) posts one message per changed file — the file attached, plus updated time, revision, diff stat, touched sections and commit subjects (`tools/scripts/discord_post_docs.sh`); `.github/workflows/discord-screenshots.yml` (push to `develop` adding rows to `screenshots/index.csv`, or manual dispatch with optional before/after) posts one message per new run — caption plus the machine-info proof image and the run's last screenshot (`tools/scripts/discord_post_screenshots.sh`). Machine-info captures are detected by ERE pattern (`.github/discord/machine_info_patterns.txt`); going forward they are named `<NN>_machineinfo.png` (`screenshots/README.md`). Both scripts are POSIX sh, refuse to post live without their repository secret (`DISCORD_WEBHOOK_URL` / `DISCORD_SC_URL`; the secrets exist only in GitHub Actions and are never printed), retry once on HTTP 429, and were dry-run tested across 8 scenarios (`build/logs/discord_dryrun_20261213_1612.log`, all EXIT=0). Nothing posts from the development machine; first live posts happen on GitHub after the next push.
### Fixed
- `libcoplandhost` SHA-256 (`594eb79`, `9e97ff6` on `feat/f22-b2s-ndrv-live`): every message length ≡ 63 (mod 64) hashed wrong — `ch_sha256_final` chose `pad_to = 56` when the `0x80` landed exactly on a block boundary (tail length 64; 64 % 64 == 0), emitted no zeros, and wrote the length field at offset 64 with 56 uninitialized bytes after it; latent since the embedded SHA-256 landed, because the 1M-'a' and 256 MiB golden checks are all ≡ 0 (mod 64). Fixed by padding to the next 56-mod-64 tail position; new absolute padding-edge KATs (55/63/64/65-byte runs, 127 B multi-block regression; digests re-verified with `sha256sum` before embedding); lengths 0..1023 swept against Python `hashlib` — 0 mismatches; `make check` 10/10. Golden-path hashing is unaffected (image sizes ≡ 0 mod 64); evidence `build/logs/sha256_padfix_20261213.log`. Also fixed: header guard typo `COPPLANDHOST_SHA256_H`.

## [Unreleased] - 2026-12-13 — ADR-0009 Phase 3: Port Divergences Noted; unit_hfs_writer Hardened
### Added
- Differential test evidence for the HFS write primitives: `ch_hfs_write_fork`/`ch_hfs_align_btree` vs `b2s_golden_patcher.py`'s `write_fork()`/`_align_btree_to_alblk()` on both B3 goldens — 4 ops × 2 images, 8/8 output SHA-256 identical (drivers, runner and both run logs in `build/logs/`, re-runnable via `difftest_run.sh`); the degenerate-input divergences were not exercised; op 3 (align no-op control) reproduces the documented B3 finals (`aa291f15…`, `055017bc…`).
### Changed
- `ch_hfs_align_btree` is now documented as deliberately stricter than `_align_btree_to_alblk()` on degenerate inputs: it rejects `al_blk_siz < 512` and trees shorter than one 512-byte node, both before the already-aligned early return (the Python no-ops an empty tree). Divergences enumerated in `hfs_write.c`; `hfs_write.h` no longer claims a byte-for-byte port. `ch_hfs_write_fork` matches `write_fork()` with no semantic divergence (the Python's `p_off < 0` test is dead code; `ch_die` replaces `ValueError`).
- `unit_hfs_writer` hardened: A2 compares the whole image against a hand-built expected copy (payload memcpy'd by hand) in addition to the range checks; `CHECK(f != NULL)` / `CHECK(f2 != NULL)` after each catalog lookup, with the deref blocks skipped on failure, so a missing file reports FAIL instead of crashing; new B4 (1024 -> 4096 pads six nodes) and B5 (4096-aligned no-op) cases. Test header: the ch_die paths are not covered by any test at this commit (UNKNOWN).

## [Unreleased] - 2026-12-12 — ADR-0009 Phase 3: C99 HFS Write Primitives
### Added
- C99 HFS write primitives in `libcoplandhost` (`9257a05`, on `feat/f22-b2s-ndrv-live`): `ch_hfs_write_fork` and `ch_hfs_align_btree` (`hfs_write.c`/`hfs_write.h`), C ports of `b2s_golden_patcher.py`'s `write_fork()` and `_align_btree_to_alblk()`, mutating a whole-image buffer in place; the read-only layer in `hfs.h` is unchanged. Unit test `unit_hfs_writer` (fork round-trip, multi-extent split, B-tree alignment; `make check` 7/7, `make debug` green). The patch tables and `goldenpatch` are not started, and no tool uses the primitives yet.

## [Unreleased] - 2026-12-11 — B4: CST per Machine Family; ADR-0009 Phase 1 Prune and Phase 2 C99 Toolchain; Run Retention
### Added
- **C99 host toolchain (ADR-0009 Phase 2):** `tools/host/libcoplandhost` and the ports `elf2pef`, `mkcfmapp` and `pefdump`, built by CMake; `make toolchain-eq` (part of `make check`) checks them byte for byte against `elf2pef.py`, `make_cfm_app.py` and `pef_dump.py`; CTests `unit_coplandhost` and `unit_elf2pef_synthetic`.
- **Comparison harness verdict:** `run_compare.py` gives each program and the run a PASS / FAIL / INVALID verdict and exit status; `--model`, `--ram-mb`, `--verdict-only`.
- `tools/image-analysis/hfs_install_app.sh` (POSIX `sh` port of `hfs_install_app.py`).
- Read-only APM/HFS layer in `libcoplandhost` (ADR-0009 Phase 3, first part); `pefdump --image IMG --path P` lists a fragment straight from a disk image (identical to `pef_dump.py --image` for all 428 PEFs of each golden image).
### Fixed
- `libcoplandhost`: allocations sized from file counts use `ch_xmalloc_array` (overflow-checked) and PEF loader counts must fit in the file; `OSStatus` typedef no longer repeated across three headers (C99; clang build); the Makefile host-tool rule no longer recurses under `make -B`; the synthetic `elf2pef` test quotes its command for `cmd.exe` on Windows. Found by ASan fuzzing, clang and a MinGW/Wine run; guest PEFs and tool output unchanged.
- `libcoplandhost`: buffer growth and pidata decoding die cleanly on size overflow instead of wrapping (corrupt or hostile PEF input); `elf2pef` no longer passes a NULL array to `qsort` when nothing is imported. Found by gcc `-fanalyzer` and a UBSan trap build; no output changes (equivalence gate 16/16, 3 858 real-data listings identical).
### Changed
- **Run retention:** `run_compare.py --keep-disks` / `run_cst.py --keep-disk` (default `failed`) keep only FAIL/INVALID post-run disks, as `scratch.img.zst`; source images (`copland_source.img`, `busprobe_source.img`) deleted with SHA-256 recorded; new `make pack-runs` (`tools/scripts/pack_old_runs.sh`) packs old runs, verify-before-delete.
- `make pef` and the CST/probe build scripts use the C99 `elf2pef` and `mkcfmapp`; `make run` points at the CST runner.
- **Run retention:** `run_cst.py` deletes the run's 256 MB `cst_source.img` at the end (its SHA-256 is the provenance `image_sha256`; it is rebuilt from the golden and the runner); `--keep-source-image` keeps it.
### Removed
- ADR-0009 Phase 1: 12 retired Python files (7 ARCHIVE, 4 phase-1 RETIRE, `hfs_install_app.py`); git history keeps them.
### Verified
- Full CST on one machine of each B4 family (Performa 6110CD, 8100/80, 7200/75, 8500/120, 9500/120; 2026-12-11): all PASS, 72 propagated halts, 0 unexpected. Phase 1 gate CST on `pm7500` with the `sh` installer: PASS.

## [Unreleased] - 2026-12-10 — Run Provenance, One Verdict per CST Run, Stale Public Docs Refreshed
### Changed
- **One verdict per CST run:** `run_cst.py` now rewrites the session's `result.json` after the CST verdict is known: `verdict` is the CST verdict (`verdict_source: "cst_report.json"`) and the B2-S classifier's own result is kept as `session_classifier_verdict`, with a note. Before this, every CST run directory held two disagreeing verdicts (`cst_report.json` PASS, `result.json` `FATAL_EXCEPTION`, because that classifier counts the suite's deliberate exceptions as faults). Runs made before 2026-12-10 are not rewritten: for them only `cst_report.json` decides.
- **Run provenance:** `result.json` (stress environment and CST), `cst_report.json` and the comparison harness's `result.json` record a `provenance` block — SHA-256 of the disk image (computed while copying it to the scratch image, so no extra read), ROM, `dingusppc` binary and `dingusppc_copland.patch`, and the git commit, branch and dirty flag. `cst_report.json` adds `source_image_sha256`, the image under test. Golden image paths are reused at every promotion, so a path alone no longer identifies what was tested.
- **CI** runs on pushes to `develop` and `feat/**` and on pull requests to `develop`, not only `main`.
### Fixed
- Stale public documents: README (stage B4 open, B3 closed; 12 PEF libraries; latest full pass 2026-12-08; Blue Box programs; the GPL-3.0 licence of the DingusPPC patch), landing page `index.html`, roadmap B4 row (OPEN since 2026-12-08), CONTRIBUTING (12 PEFs), `make help` (PEF count from `PEF_TARGETS`; `lint` described as the Python syntax check it is), `third_party/README.md` (DingusPPC is GPL-3.0, not GPL-2.0; both cross-compiler names), Python code register (recount note; two unregistered files added as rows 69–70), and the B3 closure CHANGELOG heading (`[beta-b3-closed]`).
### Verified
- Unit tests: `tests/unit/test_cst_host.py` 7/7 (new: verdict reconcile, copy-with-hash, provenance). Live check: CST-01..03 on `pm7500` (run `20261210_015842_cst_pm7500_only_3`) PASS; `result.json` and `cst_report.json` both say PASS; `source_image_sha256` `aa291f15…` matches the promoted `pm7500` golden.

## [Unreleased] - 2026-12-09 (evening) — Option D Removed from the B4 Timeline; Demoted to a Side Project
### Changed
- **Option D scope (owner decision, 2026-12-09 evening):** the project-authored C99 Beige G3 motherboard expert prototype (authorized the same morning) is removed from the B4 timeline. It becomes a side project to be pursued **should resources allow** — not B4 scope; no prototype implementation proceeds without owner re-authorization. Design/state artifacts preserved in the gitignored `build/d_prototype/` (`DESIGN.md`, `STATE.md`, `psmotherboard_data.bin`), valid for a future resumption; nothing was committed (the prototype was never committed, per the authorization's terms). B4 otherwise unchanged: evidence-gathering first; exit gate ADR-0009 (Python removal). Synced: `documentation/progress/current-status.md`, `documentation/progress/development-log.md`, history Stage 43, ADR-0010 carry-forward row.

## [Unreleased] - 2026-12-09 (morning) — FBB-9 Finalized CLEARED; Owner Decisions Recorded
### Documented
- FBB-9 (TattleTech 2.84 quit-time 68K exception) finalized CLEARED by the owner on the 30-run confirmation of 2026-12-08: A-04 ×30 on the B4 image `b4_pm7500_programs.img` (`3ac82237…`, derived from the promoted `pm7500` golden `aa291f15…`), 30/30 CLEAN — 0 exception exits, 0 task halts, no "unexpectedly quit" alerts; P(0 in 30 at the 18/138 historical rate) = 1.5%, below the deep dive's 5% "make it final" threshold. The cause stays `STRONGLY SUPPORTED`; the trace alternative remains unrun. Ledger row, [FBB-9 deep dive](../../failures/FBB-9_tattletech-quit.md), FBB-8 deep dive, `documentation/README.md`, current status, development log, history Stage 42 and ADR-0010 carry-forward synced; the 30 run screenshot directories and `screenshots/index.csv` rows committed as evidence.
- Owner decisions recorded 2026-12-09 (decision memo `B4_FBB9_DECISION_MEMO.md`, outside the repo): Performa naming rule 12 — the generic "Power Mac [6100 | 6150] (75)" line satisfies "shows the machine"; CST §8.1 item 2 minimum-RAM boot tests retired, the test model saved for future use; remote `develop` fast-forwarded `6899163` → `cc3939a` on both GitHub remotes (done, verified); Option D (project-authored C99 Beige G3 motherboard expert) authorized as a prototype on scratch images, not committed, with deep web research of all G3/G4 Macintosh machine identifiers granted.

## [beta-b3-closed] - 2026-12-08 (afternoon) — Beta B3 "Piedmont" Closed
### Changed
- Canonical `config/pef/canonical/68kExceptionVectors.pef` promoted to the FBB-11 build with `MarkReleasedStackForWindows()` (`e9faf4178fd28c6c6db3dfa51fac1fa9fa04802e7320bb9b5f71bfbb9086563f`, 22,672 B); `CANONICAL_68K_VECTORS_SHA256` in `b2s_golden_patcher.py` updated to match.
- Golden images promoted (`assets/disk-images/`): `pm7500` `aa291f15…`, Gossamer `055017bc…`, local `pm7100` `c617c994…` (rebuilt from the new 7500 golden); the previous images are kept as `*.pre_b3c.img`.
### Verified
- Regression re-runs on the release candidates, both machines, all PASS against the 2026-12-07/08 baselines: `pm7500` `20261208_121729`/`130215`/`130730`, `pmg3dt` `20261208_153948`/`162505`/`163056`. G3 boot proof A-04 `pmg3dt` `20261208_163402`: TattleTech General "Machine = Power Mac G3 (510)".
- Full CST on all current builds PASS: `20261208_164256` (`pm7500`), `20261208_164450` (`pmg3dt`, `"native_g3_root": true`), `20261208_164642` (`pm7100`, CST-01/02 N/A) — 0 unexpected.
### Documented
- B3 closed under the owner's permission (closure condition "no tests fail" met 2026-12-08): [ADR-0010](../../decisions/architecture-decision-records/ADR-0010-b3-closure-and-b4-carry-forward.md) accepted; ledger closure re-runs and boot proof; FBB-11 deep dive closed; history Stage 41; roadmap, current status, development log, setup guide and blockers updated. Carry-forwards into B4 "Appalachia": G3 motherboard expert (option D), F-28 on a future 9500 image, the option-3 dead-stack gap, and ADR-0009 (Python removal) as the B4 exit gate.

## [Unreleased] - 2026-12-08 — B3 Closure Pass; FBB-10, FBB-11, G3 Identity (Option B), USB Storage Publication
### Added
- `b2s_golden_patcher.py` (`--classic-compat`): `install_windows_dead_stack_windows` (**FBB-11**, owner option B). `Windows` skips windows whose port lies in a `[low, high)` range at six quit-time walk sites (`TerminateAction`, `ShowHideLayer` hide loop, `CalculateLayerAggregate`, `SET_NextWindowData` ×2, `GET_NextWindowData`); the range is a new zero-filled data slot at TOC + `0x8E90`. Unit tests `WindowsDeadStackTests`.
- `68kExceptionVectors` (R1): `MarkReleasedStackForWindows()` sets that range to the quitting task's stack (`GetTaskInformation`) at `ExitToShell` and at the 68K exception exit (FBB-11); imports `CurrentTaskID`, `GetTaskInformation`.
- `b2s_golden_patcher.py` (`--gossamer`): `install_psmotherboard_gossamer_compatible` (G3 identity, owner option B). D11E4 `PSMotherboard` also accepts a root `compatible` of "AAPL,Gossamer" as board type 4 (stub at the box-0 store `+0x6CEC`) and its `TheFamilyDescription` lists "AAPL,Gossamer" in place of "AAPL,7300"; new `pidata_encode` / `pef_replace_last_pidata` helpers. Unit tests `PSMotherboardGossamerTests`, `PidataEncodeTests`.
- USB-MSC storage publication (B3, owner 2026-12-08): new C99 Block Storage mapping plug-in `BSUSBMassStorage` (`source/copland/drivers/bs_usb_mass_storage.c`, `config/pef/bs_usb_mass_storage.json`, Makefile target); `B2S_Drivers` publishes a "BSUSBMassStorage" child entry and calls `DevNNotifyEvents(kDevNAdded)`. `add_library_file` takes a `file_type` (`'ndrv'` for Hardware Support plug-ins).
- Harnesses: `run_b2s_ndrv_autoload.py` `B2S_NDRV_USB_IMG`, `B2S_NDRV_NATIVE_ROOT`, `B2S_NDRV_FRAME_OUT`; the stress environment leaves out the G3 shim's `LEGACY-ROOT-7200` block for images whose `PSMotherboard` accepts Gossamer (`native_g3_root` in result.json); X-MDPC's Cancel click uses the arrow-shape seek.
- `b2s_golden_patcher.py` (`--classic-compat`): `install_resources_shadow_map` (owner-approved 2026-12-08). D11E4 `Resources` `NewFile` now builds every file's classic in-memory resource map as a valid empty map (`typeListOffset` 28, `nameListOffset` 30, header copy zeroed; 14 words at code `+0xA9C0`, no size change), so Disinfectant's full scan no longer reads heap memory as a type list. Unit tests `ResourcesShadowMapTests`.
- Comparison harness: register-relative and frame-code halt captures (`capture_reg_reads`, `capture_frame_code`); `macpoint.py` waypoint (`X Y act VIAX VIAY`) and the `"click@x,y"` click suffix for the PPC reference; X-MDPC probe (MacDraw Pro Cancel); Lemmings and MacDraw dialog clicks seek the arrow first.
### Fixed
- The Beige G3 reported Gestalt `'mach'` 108 (Power Mac 7200), because the G3 boot shim renamed the root `compatible` to "AAPL,7200" for `PSMotherboard`. With option B the shim keeps the native root ("AAPL,Gossamer", "MacRISC"; its rename is now the `LEGACY-ROOT-7200` block, used only for older images), and the unchanged `GestaltHardware` maps "AAPL,Gossamer" to 510. An earlier `GestaltHardware` CPU-type rule was reverted.
- **FBB-10** Disinfectant full scan crash on `pm7500` (`install_resources_shadow_map`, above).
- **FBB-11** MacDraw Pro Cancel crash on both machines (above).
### Documented
- Failure ledger: B3 closure-pass section (A-01…A-10 on the final images, both machines; D-series status refresh; Disinfectant and MacDraw Pro Cancel dissections). Draft [ADR-0010](../../decisions/architecture-decision-records/ADR-0010-b3-closure-and-b4-carry-forward.md) (B3 closure); owner decision on gates G1/G2 recorded in `blockers.md`.
- [FBB-10](../../failures/FBB-10_disinfectant-shadow-map.md) and [FBB-11](../../failures/FBB-11_macdraw-cancel-stack.md) deep dives; [USB-MSC Block Storage Publication](../../research/findings/USB_MSC_Block_Storage_Publication.md); ledger rows FBB-10/FBB-11; blockers item 2 (USB publication done); ADR-0010 updated.

## [Unreleased] - 2026-12-07 (late night) — Standard MIT Licence
### Changed
- `LICENSE` now holds the standard MIT License text (owner decision), including the "IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE…" paragraph, so GitHub can detect it. Its custom grant scope moved to the README's new License section: third-party code keeps its own licence, and Apple software is not part of the repository or covered by the licence.

## [Unreleased] - 2026-12-07 (night) — F-28 and F-29 in the Golden Patcher; B3 Images Promoted
### Promoted
- B3 golden images after a full CST pass on all current builds (`20261207_222520`, `20261207_222714`, `20261207_222904`, UNEXPECTED 0): `copland_b3_piedmont_256mb_pm7500.img` `83b9a155…`, `copland_b3_piedmont_256mb_gossamer.img` `38e47c13…`, local `pm7100` image `4a639a07…`. Canonical `config/pef/canonical/GestaltHardware.pef` updated to the per-model build (`5fa73677…`); fingerprints updated in `tests/b2s_stress_env/README.md`, the Windows setup guide and the CST specification.
### Added
- `b2s_golden_patcher.py` (`--classic-compat`): F-28 early kernel pool sized per image (`set_early_pool_layout`, `install_early_pool_for_ceiling`, `F28_LAYOUTS`; default 1024 MB for the `pm7500` image, 768 MB with `--gossamer`; new `--ram-ceiling-mb`, 256 = off) and F-29 KernelCore `'EVNT'` ID maximum 32,767 → 131,072 (`install_kernelcore_evnt_max`, pinned to the D11E4 KernelCore).
- Unit tests `EarlyKernelPoolTests` and `KernelCoreEvntMaxTests`; the synthetic disk can place `MemAllocators` sites at their real code offsets.
- Test harness: the Beige G3 (`pmg3dt`) boots at 512 and 768 MB (`gossamer_ram_bank_args`).
### Fixed
- `make pef` reported "All 9" PEFs; it now counts `PEF_TARGETS` (11).
### Changed
- `tools/scripts/dingusppc_copland.patch` brought up to date with the emulator used for B3 machine-model work: CPU clock-speed emulation (`--cpu-mhz`, `--cpu-ns-per-mhz`), PDM RAM layout per model and the Power Mac 8100's internal Fast SCSI chip. Its diagnostics are now opt-in (`COPLAND_PC_SAMPLE`, `COPLAND_SERIAL_LOG`, `COPLAND_SERIAL_B`); by default the emulator no longer prints `[PC]` samples or writes `/tmp/serial_*.log`. `.gitattributes` keeps the patch byte-exact (`-text`), because it carries CRLF lines from two upstream files. `tools/boot/run_gossamer_shim_boot.py` opts in to `[PC]` samples.
### Documented
- [F-29 Deep Dive](../../failures/F-29_pci-high-ram-lock-ids.md); [F-28 Deep Dive](../../failures/F-28_pci-boot-above-340mb.md) updated (owner decisions, per-image sizes, B2-S buffer history corrected). Fedora guide PEF count corrected.

## [Unreleased] - 2026-12-07 (late evening) — B4 68K Toolchain Plan Adopted
### Documented
- [B4 68K Toolchain Research Brief](../../development/B4_68K_Toolchain_Research_Brief.md) revised after a feasibility review and adopted by the owner: Track 1 with GNU binutils and a C99 `stub2h` emitter (byte-exact, stubs stay writable); Track 2 `gcc-m68k-linux-gnu` first, Retro68 only if needed; CFM-68K capability checked before Target B. Roadmap B4 row, current status and development log updated.

## [Unreleased] - 2026-12-07 (evening) — Failure F-28 Dissected (PCI Boot above ~340 MB)
### Documented
- [F-28 Deep Dive](../../failures/F-28_pci-boot-above-340mb.md): the static RAM mapping exhausts the kernel pool's fixed 1 MB early buffers in `MemAllocatorGlobals` before `InitializeStacks`. The owner chose Option 1. The fix (resized buffers plus matching `MemAllocators` constants) is verified on a local candidate image at 32–1280 MB. It is not yet in `b2s_golden_patcher.py` and no golden image changed. A separate `EVNT` ID-category limit above 512 MB is isolated, and 1280 MB is measured as the ceiling. Ledger, history Stage 38, status, development log and README updated. No repository code changed.

## [Unreleased] - 2026-12-07 (afternoon) — Golden Patcher Test Coverage
### Changed
- `b2s_golden_patcher.py`: the hfsutils copy with timestamp restore is now `_hcopy_macbinary_keep_dates` (used by `add_library_file`); HFS paths are passed to hfsutils as Mac Roman bytes. The build still reproduces the promoted `pm7500` golden `cd70858f…` (verified).
### Fixed
- `tests/unit/test_b2s_golden_patcher.py` called `unittest.main()` part-way through the file, so the 66 tests defined after it never ran under `make check`. It now sits at the end; all tests run and pass.

## [Unreleased] - 2026-12-07 — CST Harness Supports the Power Mac 7100; "All Current Builds" Defined
### Added
- `run_cst.py --machine pm7100` and `copland_stress_env.py` machine `pm7100` (Power Mac 7100/80, PDM, MPC601): default image `assets/disk-images/copland_b3_piedmont_256mb_pm7100.img` (made locally from the pm7500 golden by `build/pm7100_tools/build_pm7100.sh`; never committed), ROM `9B7A3AAD` (7100 "newer"), `--ram-mb` as SIMM total (64 → 32+32, 128 → 64+64; 8 MB on the board added), serial socket backend, no NVRAM seeds. Machines without Open Firmware boot unattended: no `0 >` wait, no boot words, straight to the desktop wait. CST-01/02 are reported `N/A` (`not_applicable` in `cst_report.json`) and not counted as missing. Harness check run `20261207_012042` (`--only 3`): boot, telemetry, CST-03 PASS, 0 unexpected halts.
- **"All current builds" (owner, 2026-12-07)** = every machine in `documentation/testing/CST_Suite_Specification.md` §3.1: `pm7500`, `pmg3dt`, `pm7100`. Recorded in the specification (new §3.1), `AGENTS.md` rule 7, `tests/b3_stress_suite/README.md` and the `copland-stress-run` skill.
### Promoted (owner gate of 2026-12-07: full CST on all current builds)
- B3 golden images `copland_b3_piedmont_256mb_pm7500.img` `cd70858f…` and `copland_b3_piedmont_256mb_gossamer.img` `ba449fb4…` (were `af44b020…` / `aa14d268…`); local `pm7100` image `6a74dfa9…` rebuilt from the new `pm7500` golden. Full CST PASS: `20261207_093753` (`pm7500`), `20261207_093943` (`pmg3dt`), `20261207_094132` (`pm7100`, first full run), 0 unexpected. Deep dives FBB-7, FBB-8, FBB-9 (provisional); ledger, history Stage 37, status, development log, README, CST spec, Windows guide fingerprints.
- DingusPPC: temporary diagnostics removed; the emulator is built from `tools/scripts/dingusppc_copland.patch` only.
### Fixed (golden patcher; promoted 2026-12-07)
- `b2s_golden_patcher.py --classic-compat`: `install_fontobjects_keep_family_set` (owner option 1, 2026-12-07). In `FontObjectsBundle` `NewFontFamilySet` (code `+0x8B54`), the free of the replaced font family record and its TOC reload become two `nop`s. Opening a file that holds fonts (for example, ResEdit opening the 7.5.5 "System Copy") no longer leaves every process's font cache pointing at a freed record, so text drawing keeps finding Copland's fonts. It leaks a few dozen bytes per duplicate family each time such a file is opened, until restart. Byte-identical to scratch build p50 (runs `20261207_024118` trace, `20261207_025046` ResEdit PASS). Unit tests `FontObjectsKeepFamilySetTests`. **FBB-7** (owner numbering, 2026-12-07).
- `b2s_golden_patcher.py --classic-compat`: `install_interrupt_wrappers_full_context` (**FBB-8**, owner Option A, 2026-12-07). D11E4 runs a 68K program's sound callbacks and VBL tasks on the cooperative interrupt task in the program's shared emulator context. `SoundBundle` `SoundCooperativeTaskWrapper` (code `+0xE9CC`, `+0xE9EC`) and `Retrace` `ContextWrapper` (code `+0xC0C`, `+0xC3C`) saved and restored only mask `0x4F0F` (D0–D3, A0–A3, A6) around the callback. The interrupted program then resumed with the interrupt task's PC and A7, so Lemmings died on its first level (68K "error of type 3"). The mask becomes `-1`, which covers all registers (`li r3,0x4F0F` → `li r3,-1`). Byte-identical to scratch build p58: Lemmings Level 1 plays and quits; TattleTech 15/15 clean exits. Unit tests `FBB8InterruptWrapperTests`.
- **FBB-9** (TattleTech quit-time 68K exception): provisionally fixed by FBB-8 (owner 2026-12-07); 0 exception exits in 15 runs on p58, against a base rate of 18 in 138.
- `b2s_golden_patcher.py --classic-compat`: F-26 (`install_inputdevices_name_from_record`, `InputDevicesServer` code `+0x6EC`) and F-27 (`install_devices_refnum0_badunit`, `Devices` code `+0x69C4`) ported from the local 7100 builder (owner option 1, 2026-12-06), so pm7500 and pmg3dt get them at the next promotion. Both outputs are byte-identical to the verified 7100 image; the builder's steps 6–7 already skip a patch that is present. Unit tests `F26F27NativeFixTests`.
- `68kExceptionVectors` (Blue Box R1 library; owner option 1, 2026-12-06 evening): a read-only shim for Resource Manager refNums in 68K `_GetEOF`, `_GetFPos`, `_SetFPos` and `_Read`. On 7.5.5 the refNum from `OpenResFile` is an ordinary file refNum; in D11E4 resource forks have no file control block, so Files answered `rfNumErr` (−51) and ResEdit reported "Error getting/setting end of file. [-51]". Each trap gets a 68K stub that calls D11E4's routine first. Only when that returns −51 on a synchronous call does the stub run `_GetFCBInfo` in the application's context, and the native routine then opens the same resource fork read-only for that one operation. Writes still fail; native programs are untouched. New imports `CurrentKernelProcessID`, `PBHOpenRFSync`, `PBGetEOFSync`, `PBReadSync`, `PBCloseSync`. Verified with ResEdit on scratch build p49 (with FBB-7 on p50). Canonical `config/pef/canonical/68kExceptionVectors.pef` → `2dddd6dd…` (was `520d0b5e…`); `CANONICAL_68K_VECTORS_SHA256` updated.
- `run_cst.py`: a CST-15 that is not in the `--only` plan stays `SKIP`; the host alert check no longer turns it into `FAIL` ("marker not seen") on isolation runs.

## [Unreleased] - 2026-12-06 (evening) — Power Mac 7100 Test Machine; Failures F-26 & F-27 (Local 7100 Builder, Not Promoted)
### Changed
- `tools/scripts/dingusppc_copland.patch` (owner option 1, 2026-12-06): Power Mac 7100 support. HMC `set_pdm_slot_layout()` places SIMMs at `0x01000000 + n·0x04000000` (≤32 MB each) for `pm7100` only, called from `machinepdm.cpp`. AMIC native interrupt mode: `Int_Ctrl` bit 6 is writable both ways, with level-triggered `update_native_cpu_int`, replacing upstream's abort (Copland's `NgaioPDMMotherboard` writes `0x80`). Verified to apply to and build on base `8dcac6fb`.
### Fixed (local 7100 image builder only; golden patcher at the next promotion after full CST, owner option 1)
- **F-26:** `InputDevicesServer` names each input-device registry entry from its device record's address instead of `gDeviceCount`, which is incremented after the write lock is released. Two devices added together no longer collide (`RegCreateEntry` `−2558`), and the lock no longer leaks. Deep dive `Copland_PM7100_Failure_F26_Deep_Dive.md`.
- **F-27:** `Devices:Io_Common` returns `badUnitErr` (−21) for `ioRefNum` 0, so Read/Write/Control/Status no longer search the unit table by an unset `ioNamePtr`. The Finder's Get Info "Where" call faulted on the 7100. Deep dive `Copland_PM7100_Failure_F27_Deep_Dive.md`.
### Added
- Ledger entries F-26/F-27, history Stage 36, status, development log and README index; screenshots of the 7100 runs in `screenshots/2026-12-06/`.

## [Unreleased] - 2026-12-06 — Beta B3 "Piedmont": Closure Gates G1–G3, Type-Select Fix, Images Promoted
### Promoted (owner-delegated, 2026-12-06)
- B3 golden images: `copland_b3_piedmont_256mb_pm7500.img` `af44b020…`, `copland_b3_piedmont_256mb_gossamer.img` `aa14d268…` (were `d9f05ca3…` / `6d8c77ce…`). Built with `--classic-compat --blue-box-68k-vectors … --gestalt-hardware … --block-storage-server …` from the canonical libraries. Full CST PASS on both machines (`20261206_121521`, `20261206_121714`, 0 unexpected); STRESS-07 `SURVIVED (0)` on both.
- `config/pef/canonical/`: `68kExceptionVectors.pef` updated to `520d0b5e…` (FBB fixes), `GestaltHardware.pef` added (`769f19a0…`, `CANONICAL_GESTALT_HW_SHA256` with the same non-canonical warning), `BlockStorageServer.pef` (`7e58519f…`).
- Deep dives FBB-1…FBB-4 (`documentation/research/findings/Copland_B3_Failure_FBB{1..4}_Deep_Dive.md`); README, history Stage 35, status and the Windows guide (Part 9 commands and fingerprints) synchronized.
### Added
- `include/copland/d11e4_kernel_abi.h`: import prototypes as D11E4's own PageAllocator calls them (`CreateArea` 10 words, `DebugAssert` 8, list routines with a link offset, `xKernelControlPagingForRange` data import). A translation unit opts in with `COPLAND_D11E4_KERNEL_ABI`.
- `elf2pef v3.4`: `import_stack_words` (argument words 9+ forwarded to the Apple stack area) and `data_imports` (imported variables loaded through their TOC slot, no call glue); unit test `test_data_import`.
- `elf2pef v3.5`: an `R_PPC_ADDR32` in data that targets a `.text` function (including a static function referenced as section symbol + addend) gets an internal TVector `[CFM entry thunk, TOC]`, so task entry points and message-accept procedures can be handed to the kernel.
- **G3 (full scope, owner 2026-12-06):** `BlockStorageServer_D11E4.pef`, a D11E4-matching rebuild of BlockStorageServer (`include/copland/block_storage_server_d11e4.h`, `source/copland/drivers/block_storage_server_d11e4.c`, `config/pef/block_storage_server_d11e4.json`): D11E4's function set, layouts (compile-time checked), Name Registry protocol, message formats, task layout and assertion lines, the same 60 imports and 22 exports; four memory-safety deviations, each marked. Notes: `documentation/research/findings/BlockStorageServer_D11E4_Rebuild.md`. A/B against the minimal fix (2026-12-06): the rebuild boots, launches and re-saves exactly like D11E4's own server on `pm7500` and `pmg3dt`; the minimal-fix model never reaches the Finder. The rebuild is kept.
### Changed
- **G1:** `PageAllocator` rebuilt to D11E4's ABI (eight-word `PageAllocator_Create`, D11E4 record layouts and assertion lines). Live on `pm7500`: no `DefaultAllocator.c:168` assert, where the previous build asserts on the same image (runs `20261206_004731`, `20261206_005156`).
- **G2:** `B2S_Drivers` binds from `DoDriverIO(kInitializeCommand)`'s `DriverInitInfo` (code 7, RegEntryID at +2, as D11E4's DeviceManagerServer calls it) instead of fixed Name Registry paths. It runs the OHCI probe through the entry's `AAPL,address` (a logical address). Its CFM init reports registry state (diagnostic). Live on `pmg3dt` (B2 tester image 256 MB; promoted B3 Gossamer image 128 MB): bound, OHCI rev 0x10, 2 ports, USB-MSC 128 sectors, 0 faults, desktop.
- `run_b2s_ndrv_autoload.py`: continues each 0x0451 halt (op 105; without it the driver's first `LLDebugStr` parked DFM's task, which is why `DoDriverIO` was never seen), ACKs each guest seq once, propagates 0x044d, ignores the nub's replies and the boot's 0x03e8 frame, prints the driver trace and exception payloads; options `B2S_NDRV_WAIT`, `B2S_NDRV_IMAGE`, `B2S_NDRV_RAM`, and the bisect controls `B2S_NDRV_NO_DRIVER`, `B2S_NDRV_NO_OHCI`, `B2S_NDRV_NO_UPLOAD`.
- **G3 (owner 2026-12-06, "use the rebuild version"):** `b2s_golden_patcher.py --block-storage-server PEF` installs the BlockStorageServer rebuild in place of D11E4's own server (only over the D11E4 original `2fceaa22…`; zero-padded in its allocation, catalog length updated). Canonical build tracked at `config/pef/canonical/BlockStorageServer.pef` (`7e58519f…`); unit tests `BlockStorageServerRebuildTests`.
- `tests/unit/test_usb_storage_os_integration.c` drives the USB-MSC flash driver directly (LocalDiag threshold 6 → 3, as the retired model raised the other three).
- **Open dialog type-select (owner adoption 2026-12-06):** `--classic-compat` also applies `dialogs_focus_refresh_pef`: Dialogs' public `SetDialogKeyboardFocusItem` always does its Unset/Set (code `+0x2DC` `beq` → `nop`), so Navigation's file list receives the keyboard focus when the Open dialog opens and typed names select files, as on 7.5.5. Found with a runtime trace of the focus calls (X-TS); verified with X-TS and A-03 on scratch `s38ts`. Unit tests `DialogsFocusRefreshTests`.
### Removed
- **G3 (owner 2026-12-06, "the old model can be retired now"):** the minimal-fix BlockStorageServer model (`source/copland/drivers/block_storage_server.c`, `include/copland/block_storage_server.h`, `config/pef/block_storage_server.json`, the `BlockStorageServer.pef` make target, the `copland_block_storage_server` CMake library). Its interim fix (exported `BSStoreRW` with D11E4's seven-word signature, internal `BSStoreRWBytes`) goes with it.
- **F-25 (cleared live, 2026-12-06):** `b2s_golden_patcher.py --gossamer` now applies F-22 (PSMotherboard DBAT3 `gGrandCentralBase` trampoline), ported to the `winref` layout in `gossamer_f11_f12_llnub_probe.py` (`0x224F184`, `0x2250A9C`). Without it the Gossamer goldens fault at boot above 128 MB. Staged `g37f22` boots at 256 MB with and without B2S_Drivers bound. Deep dive `Copland_Beige_G3_Failure_F25_Deep_Dive.md`.

## [Unreleased] - 2026-12-05 — Beta B3 "Piedmont": 68K Compatibility Patches (Scratch Images Only, Not Promoted)
### Added
- `b2s_golden_patcher.py --classic-compat` patches since 2026-12-02: D2 (HFSFileSystem mapped fork append), D3 (Files zero-length write; Patches SetTrapAddress mirror hook), D4 (MixedMode debug fill, TextCommon and Menus nil outputs, PatchesServer nil store), D5 (Resources closes forks at termination), D13 (Processes `_eExitToShell` hook), AE coercion-handler entry, QuickTime DIL weak import, classic dialog keyboard focus, FBB-5 (Menus MDEF 0 menuProc; Memory real-handle check), and **FBB-6** (`install_quickdraw_gqg_guard`: `_eGetQDGlobals` returns private, valid QuickDraw globals when the 68K A5 world is unusable; it replaces the earlier backstop E, which guarded only `_eLocalToGlobal`/`_eGlobalToLocal`). D12: `GestaltHardware` library (`source/copland/system/gestalt_hardware.c`) and the Gestalt weak import. Unit tests for each (`tests/unit/test_b2s_golden_patcher.py`, incl. `QuickDrawGlobalsGuardTests`).
- **Navigation fixes, prototyped under owner delegation on scratch `c33`/`c34` and adopted by the owner (2026-12-05):** `install_navigation_default_location` (D8 completion: Navigation's `MetaNavigationPanel::GetDefaultLocation`, which always returned the Desktop, returns the folder named by SFSaveDisk/CurDirStore, validated with `FSMakeFSSpec`) and `install_navigation_putname_select` (Save dialogs: `PutFileDialog::InitDialog` selects the default name, so typing replaces "untitled"). Both are in the `--classic-compat` list. Unit tests `NavigationDefaultLocationTests`, `NavigationPutNameSelectTests`.
- `install_fscommon_trash_closed_buffers` (owner decision 2026-12-05, Option 3): truncate-and-rewrite data loss. FSCommon's `TrashBlockRange` no longer returns early when the fork's buffer queue is empty, so a `_SetEOF` right after `_Open` also discards a closed file's cached buffers and their stale disk addresses (code `+0x17600`, `beq cr1` → `b`). In `--classic-compat`. Unit tests `FSCommonTrashClosedBuffersTests`.
- `tests/b3_native_reference/compare/scenarios.py`: dissection probes `X-HCQ`, `X-HCQ2`, `X-HCQ3` (HyperCard post-quit repaint) and `X-RSV` (ClarisWorks re-save of an existing document).
- `68kExceptionVectors` (R1 library): FBB-2, FBB-3, FBB-4 and **FBB-6 A** (`HideApplicationLayer`: the quitting application's window layer is hidden at `ExitToShell` and at exception exit, before `TERM_Windows` disposes it) (an A5 repair at exception exit, `RepairA5ForTeardown`, was tried and removed: inside the exit, MixedMode's current emulator context is not the application's) and **FBB-6 GX cleanup at exception exit** (D13's GX client disposal is now the shared `DisposeProcessGXClients`, called by `ExitToShell`'s hook and by the exception exit; a guard flag lets the cleanup run once per application). The tracked canonical PEF is unchanged until promotion.
### Changed
- Failure ledger: FBB-5 cleared on scratch image `c27` (deep dive `Copland_B3_Failure_FBB5_Deep_Dive.md`); FBB-6 numbered (TattleTech quit crash), option A, GX cleanup at exception exit and the `_eGetQDGlobals` guard implemented (scratch `c28`…`c32`). Progress documents, history and the FBB-1..6 deep dives are synchronized at promotion.

## [Unreleased] - 2026-12-02 — Beta B3 "Piedmont": 68K TEST WORK (INCOMPLETE, NOT FUNCTIONING PROPERLY)
### Added
- `tests/b3_native_reference/compare/`: B3 native comparison runner (three machines), scenarios A-01..A-10 and X-LP, montages, Copland programs-image builder (`--golden` for staged images).
- `tests/b3_native_reference/launchprobe/`: LaunchProbe (68K), what a classic application sees at launch.
- `b2s_golden_patcher.py --classic-compat` with `install_hilists_menuproc_guard` (D6) and `pef_grow_code_section`; unit tests `HIListsMenuProcGuardTests`.
- `68kExceptionVectors` also completes `_Pack7` selectors 2–4 (FBB-1); not yet tested. The tracked canonical PEF is unchanged until promotion.
### Changed
- Test programs: Glider PRO, After Dark and SoundMaster dropped; scenario A-07 withdrawn (owner decisions).
- Failure ledger: FBB sub-series and the A-01..A-10 defect table; B4 roadmap: control-panel templates; Python register #64–#68.
- Beta B4 exit gate (owner): ADR-0009 completed in full (all Python ported or pruned). ADR-0009, roadmap, blockers item 8, Python register, `AGENTS.md`.
- Ghidra and Claude skill scripts (`.claude/skills/`) exempt from the Python rule for now (owner).

## [Unreleased] - 2026-12-01 — Beta B3 "Piedmont": Canonical F-24 Library Tracked; Windows Guide Updated; R3 Dropped
### Added
- `config/pef/canonical/68kExceptionVectors.pef` (tracked, SHA-256 `00148f22…`) and its README. GCC versions build different bytes, and the golden fingerprints depend on this file (owner decision).
- Patcher warning for a non-canonical `--blue-box-68k-vectors` file; unit test `CanonicalVectorsPefTests`.
### Changed
- `tests/b3_stress_suite/guest68k/build.sh` uses the host's m68k binutils when installed (identical bytes on Ubuntu 24.04), and falls back to the podman image otherwise.
- `documentation/platforms/Beta_B3_Windows_Setup_Guide.md` updated for F-24:
  - `binutils-m68k-linux-gnu`;
  - the canonical PEF in Part 9;
  - new fingerprints, re-checked in Ubuntu 24.04;
  - CST-15 now expected to PASS.
- R3 (report System 7.5.5 to 68K programs) dropped by the owner unless a program's behaviour depends on it. Comparison plan updated.

## [Unreleased] - 2026-12-01 — Beta B3 "Piedmont": Failure F-24 Cleared; CST-15 Revised; B3 Images Promoted
### Added
- **`68kExceptionVectors`** (`source/copland/system/blue_box_68k_exception_vectors.c`, `config/pef/blue_box_68k_exception_vectors.json`, `make pef`): a C99 library whose CFM init installs 68K vectors 2–9 → Mixed Mode descriptors → `DSErrCode` + `ExitTask(0, 7.5.5 error number)` (F-24 R1).
- `b2s_golden_patcher.py --blue-box-68k-vectors PEF`, which:
  - adds the library and a weak `68kEnvironment` import of it;
  - applies `F-24f`.
- New patcher helpers: `pef_add_weak_import_library`, `pef_append_import`, `install_obit_interaction`.
- **CST-15 revision** (owner-approved):
  - `tests/b3_stress_suite/guest68k/` holds the 68K guarded-access routine and "CST Fault Helper", built by `build.sh` in the m68k-binutils podman image;
  - `tests/b3_stress_suite/reference/` holds the alert template crops;
  - `run_cst.py` builds and installs the helper and runs the on-screen alert check (it turns CST-15 into FAIL if the check fails).
- `tests/unit/test_pef_weak_import.py` (5 tests, in `make check`).
- Harness options: `run_cst.py --capture-halts-after/--capture-reads`; `run_busprobe_copland.py --probe/--capture-assert-context/--capture-reads/--capture-resource-chain/--post-action`.
- `documentation/research/findings/Copland_B3_Failure_F24_Deep_Dive.md`.
### Fixed
- **F-24q** (`b2s_golden_patcher.py`): D11E4 QuickDraw `InitializeCursors` no longer writes Fixed 10.0 through a NULL `CG[1]` onto 68K vectors 2/3 (two `stw` → `nop`, code `+0x5F5BC`/`+0x5F5CC`).
- **F-24f** (`b2s_golden_patcher.py`): ProcessServer's `'obit'` now carries interaction level `'alwi'`, so the Finder shows "…has unexpectedly quit, because an error of type N occurred". This uses an appended `AEPutAttributePtr` import, a TOC slot and a `sendAppDiedMessage` rewrite.
- **F-24 cleared:** full CST PASS (0 UNEXPECTED) and STRESS-07 `SURVIVED (0)` on `pm7500` and `pmg3dt`.
- `cst_elapsed_us` no longer saturates beyond 2³² time-base units (it reported `ms=4294967`).
### Changed
- **CST-15 (standard):**
  - 68K protection probes now use the 68K program's own bus-error handler; previously they relied on CST Runner's native handler;
  - a new sub-probe checks that an unhandled 68K fault ends a separate application with the Finder alert.
- CST Runner imports `GetNextProcess`, `GetCurrentProcess`, `GetProcessInformation` and `WaitNextEvent`.
- B3 golden images promoted: `pm7500` `d9f05ca3…` and Gossamer `6d8c77ce…`, bit-reproducible from `04057473…`; the previous ones are kept as `*.pre_f24.img`.
- `blockers.md` item 7 is cleared (R3 still open).

## [Unreleased] - 2026-12-01 — Beta B3 "Piedmont": Native System 7.5.5 Reference Machines; F-24 Re-Scoped
### Added
- **Two native System 7.5.5 reference machines** for the B3 "agnostic" 68K criterion:
  - **PPC reference:** DingusPPC Power Mac 7500.
  - **68K reference:** QEMU 8.2.9 Quadra 800, MC68040.

  Scripts are in `tools/s755-reference/{ppc,m68k}/` (README; location-independent; the work directories under `build/` link to them).
- `tools/qemu-m68k/` (Containerfile + `qemu-8.2.9-q800-icount-no-calibration-hack.patch` + README). With `-icount`, the q800 VIA no longer overwrites the ROM's TimeDBRA/TimeSCCDB; it builds from GPG-verified upstream 8.2.9. The 68K reference runs at `-icount shift=6` (about 15.6 M instr/s, real-time locked; TimeDBRA 15,558 against 10,752 on a real Q800).
- **BusErrProbe** (`tests/b3_native_reference/busprobe/`), a hand-written 68K application:
  - T1 reads vectors `0x8`/`0xC`;
  - T2/T3 perform handled bus errors;
  - T4 performs an unhandled one.

  Also added: `tools/mac68k/mk68kapp.c`, a C99 packager for classic 68K applications (CODE 0/1, SIZE, MacBinary II), and `tests/b3_native_reference/run_busprobe_copland.py`, which runs the probe on Copland through the stress environment.
- `documentation/testing/B3_Native_7.5.5_Comparison_Plan.md` (draft for approval: first-launch baseline, three-machine probe results, proposed scenarios and pass rules).
- `documentation/research/findings/F24_Rescope_Native_7.5.5_Exception_Semantics.md` (proposal for approval).
- `documentation/research/B3_68K_Side_By_Side_Reference_Rationale.md`.
- Python register entries #52–#62.
- 423 reference-machine screenshots archived under `screenshots/2026-12-01/`.
### Changed
- **F-24 fix direction (approved by the owner 2026-12-01):** restore native-equivalent 68K system exception handlers (vectors 2–9) instead of routing 68K faults to native task handlers. BusErrProbe shows that Copland already delivers bus errors to a 68K program's handler (`VERIFIED`).
- `blockers.md` items 6 and 7, and the F-24 ledger entry (new "Native A/B" section).
### Fixed
- `tools/scripts/dingusppc_copland.patch`: 53C94 DMA-mode SELECT buffers the DBDMA command bytes into the FIFO. Apple Drive Setup no longer hangs at "Searching for drives". The Copland regression is identical to baseline.

## [Unreleased] - 2026-11-30 — Beta B3 "Piedmont": Failure F-23 Cleared; Apple-Style Exception Propagation; Assert Triage
### Fixed
- **F-23a** (`b2s_golden_patcher.py`): `DefaultNudgeWindowHandler` (`System Libraries:Windows:Windows` code+0x12b94) now initialises its `ProcessInfoRec` (`processInfoLength = 0x3c`, `processName`/`processAppSpec` = nil) before `GetProcessInformation`. A 56-byte in-place rewrite; all asserts kept (`WindowNudging.c:685`).
- **F-23b**: both nudge-event handlers request `'brgn'`/`'obnd'` as `'rgnc'` (what the senders put) instead of `'type'` (4 immediates; `WindowNudging.c:708`).
- B3 golden images rebuilt and promoted: `pm7500` `43795141…`, Gossamer `178327e8…` (57 bytes changed); the previous images are kept locally as `*.pre_f23.img`.
- `copland_stress_env.snapshot`: the ImageMagick `import` call now times out after 30 s (a hung `import` froze the shared Xvfb).
- `pef-analysis/scripts/tb_names.py`: bounds checks at the end of a code section.
### Changed
- First-chance task exceptions are now passed to the task with **op 105 Continue, `W = 1`** (Power Mac Debugger's "Propagate Exception"; KernelCore `LLNubMain` returns "not handled"). `--task-exception-reply decline` keeps the legacy type-0 reply. CST re-run on both machines: unchanged.
- `KNOWN_BENIGN_PRINTF` (three triaged PrintfMsg texts): recorded as `known_benign`, always continued, not counted in the verdict; `--count-known-benign-asserts` restores counting. STRESS-07 is `SURVIVED (0)` on both machines.
- The F-Series is the Beta-stage failure series (AGENTS.md rule 6, ledger header); F-24 confirmed.
### Added
- `tests/b2s_stress_env/llnub_inspect.py` and `--capture-assert-context REGEX`. While a task is halted on a PrintfMsg, the harness reads registers, the PowerPC back chain, frame bytes and symbols over the nub (opcodes 102/201/210/300). `tests/unit/test_llnub_inspect.py` (fake TLLNub; known-benign patterns), added to `make check`.
- `documentation/research/findings/Copland_B3_Failure_F23_Deep_Dive.md`.

## [Unreleased] - 2026-11-30 — Beta B3 "Piedmont": Standardized 15-Test Copland Stress Suite (CST)
### Added
- **Copland Stress Suite** (`tests/b3_stress_suite/`, spec `documentation/testing/CST_Suite_Specification.md`): 15 reproducible tests that run inside the machine in its own languages — **CST-01/02** IEEE 1275 Forth at the Open Firmware prompt (`firmware/cst_firmware.fs`); **CST-03..15** C99 + PowerPC + hand-assembled 68K code built into the "CST Runner" Copland application (`guest/`, 79 D11E4 imports each verified present in D11E4's export tables) and launched from `Startup Items`. Layers: firmware, microkernel (areas, tasks, IPC, synchronization, timers/software interrupts), protection (exceptions, access levels, guards/code protection/stack overflow, cooperative-space isolation), Toolbox services (Memory/File Manager), Blue Box (68K emulation, 68K access to protected memory). Optional `CST Plan` (per-boot test selection) and guest-written `CST Results` file.
- `tests/b3_stress_suite/run_cst.py` (host driver: scratch image per Rule 15, firmware phase via a new harness `pre_boot_hook`, live telemetry, Rule-14 classification of nub traffic, `cst_report.json`), `build_guest.sh`, manifest, README; `make cst-guest` (in `make check`); `tests/unit/test_cst_host.py` (4 tests).
- `tools/binary-analysis/pef_dump.py` (PEF imports/exports, pattern-initialized data, relocation interpreter incl. `RelocSmRepeat`/`RelocLgRepeat`), `tools/packaging/make_cfm_app.py` (`cfrg`/`SIZE` resource fork, MacBinary II; byte-exact vs. D11E4 applications), `tools/image-analysis/hfs_install_app.py`.
- `documentation/development/Python_Code_Register.md` (all 49 project Python files and their functions, dispositions, migration targets) and `ADR-0009` (**accepted** 2026-11-30: C99 host tools; Python tools stay until each is relegated by its port; B2-S GUI suites kept).
- Candidate **F-24** evidence (`documentation/testing/evidence/F24_candidate_2026-11-30.json`) and ledger entry.
- `documentation/research/Reference_Library_Review_2026-11-30.md` (owner syntheses; D11E4 code compendium Vols 1–15 verified as a pristine-D11E4 hash manifest; USB DDK r26 and ResEdit 3.0 guide) and `documentation/research/findings/Power_Mac_Debugger_2.1d13_Host_Protocol.md` (host side of the nub protocol from the D11E4 CD's Power Mac Debugger: 45 request opcodes with wire formats, notification table, ACK and Continue semantics).
### Changed
- `elf2pef.py` **v3.2** (stack-argument forwarding stubs via `import_stack_words`, e.g. `CreateArea` 10 args, `CreateTask` 9 args) and **v3.3** (TOC-relative data addressing with full `@ha`/`@l` arithmetic, lifting the 32 KiB data limit; the v3.2 encoding is kept when `@ha` is 0, so all 9 project PEFs are byte-identical to v3.2 apart from the header timestamp). New unit tests for both.
### Fixed
- **TLLNub host protocol** in `tests/b2s_stress_env/copland_stress_env.py` (VERIFIED against D11E4 KernelCore `TNubPacket::DoNubTransaction`): ACK and Continue each guest sequence number exactly once (a second ACK for a retransmitted packet failed the next transaction with −27130 and surfaced as "Unhandled task exception … kTrapException"), pace nub replies, and optional `decline_task_exceptions` (seq-matched non-ACK reply to `0x044d` TaskHalted so the kernel runs the task's own exception handler). B2-S default behaviour is unchanged.
- **`0x044c` is TaskCreated, not a fault** (Power Mac Debugger 2.1d13 `TNub::HandleNubPacket`): `copland_stress_env.classify_llnub_events` and `run_b2s_gui_menu_app_audit.classify_events` no longer count it as fatal; added `LLNUB_NOTIFICATION_NAMES`. No retained run recorded a `0x044c`, so no past verdict changes.
### Findings
- Final verification on the B3 golden images: pm7500 run `20261130_163914` and pmg3dt run `20261130_165054` — CST-01..CST-14 PASS on both (132/132 first-chance faults recovered per machine), CST-15 FAIL on both at `Emulator:RunEmulator+0x43C` (provisional F-24).
- Power Mac Debugger passes a first-chance exception to the task with opcode 105 (Continue) final field `W` = 1 ("Propagate Exception"), not the harness's type-0 decline; per owner decision the harness switch is deferred to the F-23 harness work.
- pm7500 (run `20261130_125336`): CST-01..CST-14 PASS; CST-15 FAIL → candidate F-24 (68K store into a user-RO area ends in a recursive `kIllegalInstructionException` at `Emulator:RunEmulator+0x43C`; application killed, system survives); reproduced on pmg3dt.
- Open Firmware 1.0.5 quirks (`0 0 u.r` hangs; `alloc-mem` throws −13 for ≥128 KiB; `next-property` never returns false), D11E4 `figm` Memory Manager assertion on heap exhaustion, application code mapped read-only, and a lead that F-23's trap loop is the fixed harness defect.

## [Unreleased] - 2026-11-30 — Beta B3 "Piedmont" Inauguration
### Added
- `tools/reverse-engineering/patch_finder_menu_title.py`: general, Rule 15-safe rename of the Finder milestone menu title (`fmnu` 512/518 title Pascal string, even-padded), rebuilding the resource fork data and map with the fork's logical length unchanged; generalises `patch_spaz_to_outer_banks.py`.
- `b2s_golden_patcher.py --finder-menu-title TITLE` (records `finder_menu_title` in the JSON build report).
- Asset-free `tests/unit/test_finder_menu_title.py` (5 tests: padding, map rebuild, byte-exact round trip, refusals, Rule 15 CLI guard), wired into `make test-unit`.
### Changed
- Beta B3 golden images built with the Finder menu renamed **"Outer Banks" → "Piedmont"** (`copland_b3_piedmont_256mb_pm7500.img` SHA-256 `72ed9f3880f1b380351b3243de51c783b2c2daa72813ea64fc5298dbe0137655`, `copland_b3_piedmont_256mb_gossamer.img` SHA-256 `b22f9fc0dbd4f59394fcea814d9f72122b2c0c4a30ff0f7bd342acc985b9af05`); every changed byte lies inside the Finder resource fork; `hfsck -v` clean; verified live on `pm7500` and `pmg3dt` (menu bar and opened menu, `0` faults).

## [beta-b2s-closed] - 2026-11-30 — Beta B2-S Closed by Decision
### Changed
- **Beta B2-S (`M3-S`) closed** per `documentation/decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md` (owner declaration recorded verbatim). Failure F-23 (candidate) deferred to Beta B3 "Piedmont" with evidence in `documentation/testing/evidence/F23_candidate_2026-11-30.json`.
- **Beta B3 "Piedmont" (`M4`) opened.** First deliverable: a standardized 15-stage stress test suite reproducible outside the original environment. Mandatory closure gates: in-guest driver binding, PageAllocator swap, `BSStoreRW` 64-bit argument ABI.
- Roadmap, `AGENTS.md`, `README.md`, current status, blockers, completed work, and the failure ledger updated to match.
- Release verification: GitHub Actions produced no runs (repository-level setting outside project access); the Linux CI jobs were reproduced in clean `ubuntu:24.04` and `fedora:40` containers against commit `c1ba45c` and passed (`make check` incl. 9/9 PEFs; CTest 3/3; lint; 39 Markdown files, 0 broken links).

## [Unreleased] - 2026-11-30
### Added
- `tests/b2s_stress_env/copland_stress_env.py`: closed-loop pointer control (`locate_cursor`, `seek_pointer`, `seek_click`, `menu_select`, edge-clamp `home_pointer`), keyboard-only `open_by_name`, `frame_saturation`, and `hfs_catalog_summary` (MDB counters + Catalog paths of a stopped scratch image).
- `target_exercised` evidence in `STRESS-07` (saturation in Grays vs. Colors), `STRESS-08` (dialog open/close + PDD file in catalog), and `STRESS-12` (catalog/MDB create-and-delete proof).
- `B2S_NdrvInit` NameRegistry probe in `source/copland/drivers/b2s_drivers.c` (PPC builds only) with `NameRegistryLib`/`Debugger` imports in `config/pef/b2s_drivers.json`: verified live that D11E4's CFM loader resolves the imports and `DFMInit` runs `B2S_NdrvInit`; the hard-coded registry-path lookup returns `-2550` (work in progress, see `documentation/progress/blockers.md`).
- Ledger entry for **Failure F-23 (candidate)**: Monitors CP depth change → `WindowNudging.c` asserts → unhandled `kTrapException (0x700)` loop (isolated on `pm7500` and `pmg3dt`).

### Fixed
- Stress environment forced onto Xvfb (`SDL_VIDEODRIVER=x11`, `WAYLAND_DISPLAY` dropped); under Wayland every `xdotool` action was silently lost.
- Blocked serial sends are recorded as `SERIAL_SEND_TIMEOUT` (`0xFFFE`) faults instead of crashing the session.
- `STRESS-07`, `STRESS-08`, `STRESS-12` rewritten so they reach their targets (previously "SURVIVED" without exercising them).

## [Unreleased] - 2026-11-29
### Added
- Added `documentation/decisions/architecture-decision-records/ADR-0007-cfm-entry-thunks.md` and the asset-free `tests/unit/test_elf2pef_cfm_abi.py` (6 synthetic-ELF tests, wired into `make test-unit`; all 6 fail against `elf2pef v3.0`).
- Added `BSUInt64ModUInt32()` to `BlockStorageServer` (host-checked against the C `%` operator over 100 operand pairs in `test_usb_storage_os_integration.c`).
- Added reproducible, Rule 15 non-destructive B2-S & Gossamer golden disk image builder `tools/image-analysis/b2s_golden_patcher.py` (lossless `120 MB -> 256 MB` HFS `4096 B` allocation-block expansion with B-tree node alignment + Catalog-resolved patches for `TimeManager.c:323`, `MemAllocatorGlobals` `4x1 MB`, `MemAllocators` `1 MB`, 11 Beta B2 `Finder` debug-assert guards [`7x List.cp`, `3x FSObject.cp`, `Copy.cp:1463`], optional `Mac OS Loader` `2 MB` permanent pool [`--perm-pool-2mb`, off by default], `F-01`, `F-02`, full `F-04` `0`/`-1`/`IsValid`, `F-05`, `F-06`, and `--gossamer` `F-11..F-21`).
- Added asset-free synthetic APM/HFS fixture tests `tests/unit/test_b2s_golden_patcher.py` wired into `make test-unit` / `make check`.
- Added committed verification summary `documentation/testing/Gossamer_B2S_256MB_Verification_Summary.md` recording reproducible build SHA-256 digests, `/usr/bin/hfsck -v` results, **`11/11` `SURVIVED (0)` on `pmg3dt` (`128 MB`: `STRESS-01..03, 06..13`)**, **`13/14` `SURVIVED (0)` on `pm7500` (`STRESS-01..12` across `32 MB`/`128 MB`/`256 MB` `601`/`604e`/`750`; `STRESS-13` hit `NB TeardownATConfig - gConfigor is not NULL`)**, **`13/13` `PASS` on `run_b2s_ohci_usb_probe.py`**, and **`6/6` `PASS` on `run_b2s_pm7500_ohci_boot.py`**.
- Added Beige G3 (`pmg3dt`) machine support, self-contained `artifacts/` fallbacks, `--auto-continue-llnub`, ImageMagick `import` window snapshot capture, and `WHITE_SCREEN_HALT` detection in `tests/b2s_stress_env/` (`copland_stress_env.py`, `run_b2s_standardized_stress.py`, `run_b2s_phase2_stress.py`, `run_b2s_phase3_stress.py`).
- Executed first live Beige G3 (`pmg3dt`, `64 MB` RAM) B2-S standardized stress runs against a non-destructive F-11..F-21 + F-05 (`0xd91a24`/`0xfcdf04`) scratch copy of `copland_b2_outer_banks.img`: `STRESS-02` (`SURVIVED`, `0` faults) and `STRESS-12` (`SURVIVED`, `0` faults) passed; `STRESS-09` passed folder/alias creation and `Cmd+F` before hitting unpatched `WindowReference.c:328` (`F-04`); `STRESS-01`, `STRESS-06`, `STRESS-07`, `STRESS-10`, and `STRESS-13` hit the `120 MB` volume `MemoryTempMem.c:96` (`dskFulErr`) limit; `STRESS-04` (`32 MB`) hit `WHITE_SCREEN_HALT` due to `gossamer_of20f1_powersurge_shim.fs`'s `0x02000000` (`32 MB`) `mem-bump` start.

### Fixed
- Reconciled audit documentation discrepancies in `documentation/testing/B2S_Standardized_Stress_Failure_Ledger.md` (`F-07` unassigned note, `F-13A` PowerPC `BO=4/BI=1` `bge` label, `F-13B-1` `+0x6f4` raw displacement vs `code+0x15f4` PEF-relative, `LLNub` `"L{LLD}W"` 5-field 22-byte `>IIIQH` mapping, `tools/scripts/dingusppc_copland.patch` path references, and `120 MB` vs `256 MB` catalog-resolved offsets).
- Extended `F-04` (`WindowRefToWindowData`) in `tools/image-analysis/b2s_golden_patcher.py` to also guard `windowRef == 0` (`+0x203cc`) and `windowRef == -1` (`+0x203dc`) prior to `WindowReference.c:328`, clearing `STRESS-08` (`SURVIVED`, `0` faults) live on `pmg3dt`.
- Added auto-detection in `Makefile` for Fedora `powerpc64-linux-gnu-gcc -m32` alongside Debian `powerpc-linux-gnu-gcc`, and updated `source/copland/kernel/page_allocator.c` (`BootUtilities` `vsprintf`/`memset` freestanding declarations) and `source/copland/kernel/pool_allocator.c` (removed unused `<string.h>`) so all `9/9` PowerPC 601 CFM PEFs build natively under `-ffreestanding -Werror` on Fedora 45.
- Verified `9/9` PowerPC 601 CFM PEF cross-compilation (`build/pef/B2S_Drivers.pef` `21,872 B`, `21/21` hash-verified exports; `PageAllocator.pef` `4,768 B`, `64B mema ABI PASS`), PPC32 machine-code execution of `b2s_drivers.ppc.o` OHCI MMIO sector read/write under `/usr/bin/qemu-ppc-static` (`exit 0`), and live HFS injection + Copland CFM load of `PageAllocator.pef` on `pmg3dt` (reaches `DefaultAllocator.c:168`).
- Updated `tests/integration/run_b2s_ohci_usb_probe.py` and `tests/integration/run_b2s_pm7500_ohci_boot.py` to resolve workspace `third_party/dingusppc`, `assets/rom/`, `tests/fixtures/ofpt/`, and `build/` paths automatically with headless `Xvfb` fallback and `dingusppc.log` mount checks.
- Updated `tests/b2s_stress_env/copland_stress_env.py` `_seed_nvram_files()` to also copy a sibling `pram.bin` alongside `--nvram-seed`.
- Synced `tools/scripts/dingusppc_copland.patch` to include the previously missing Beige G3 Heathrow MESH SCSI fixes (`F-15B`, `F-16`, `F-17`, `F-18` in `devices/common/scsi/mesh.cpp`, `scsibusctrl.h`, and `scsibusctrl.cpp`).
- Fixed broken relative Markdown link to `atirage.cpp` in `documentation/research/findings/Copland_Beige_G3_Failure_F19_Deep_Dive.md` so `make docs` passes (`36` Markdown files, `0` broken links).

### Changed
- `tools/binary-analysis/elf2pef.py` v3.1 (ADR-0007, amends ADR-0002):
  - Removed the SysV Saved-LR `(N+4)->(N+8)` rewriter, which overwrote intra-module SysV callers' `8(r1)` locals (e.g. `PageAllocator_NewFixed` after `bl SerialLog`).
  - Every exported and `main`/`init`/`term` TVect now targets a 32-byte CFM entry thunk.
  - Raised the import-trampoline frame from 32 B to the Apple PowerPC minimum of 64 B (LR saved at `56(r1)`).
  - Unmapped imports, unsupported relocations or sections, and stack-argument CFM entries are now build errors; `verify_pef` checks every thunk.
- `config/pef/local_diagnostics.json` maps the compiler-generated `memcpy` to `BootUtilities` (ADR-0006).
- `source/copland/kernel/page_allocator.c` `SerialLog()` passes an Apple-style argument block to `BootUtilities` `vsprintf` instead of a SysV `va_list`.
- `tests/b2s_stress_env/copland_stress_env.py` now forces `SDL_VIDEODRIVER=x11` and drops `WAYLAND_DISPLAY`, so DingusPPC stays on the private Xvfb display. Under a Wayland session the window opened on the host desktop and all `xdotool` input was silently lost.
- `.gitignore`: `third_party/dingusppc` (no trailing slash) so a local symlink to the DingusPPC tree is ignored.
- Documentation status reconciled: B2-S is **in closure**, not complete (`AGENTS.md`, `README.md`, `current-status.md`, `blockers.md`).

### Changed
- Named Beta Milestone B3 (`M4`, 68k Compatibility & System 7.5.5 Apps) with its codename **"Piedmont"** across `documentation/mvp/roadmap.md`, `documentation/progress/current-status.md`, `documentation/research/Copland_Project_Overview_Layman_Guide.md`, `documentation/research/findings/Copland_Alpha_Master_Document_FINAL.md`, and `documentation/research/findings/Copland_Beta_Master_Document_v2.5_Outer_Banks_WIP.md` (naming only; no B3 scope or exit-criteria change).

## [Unreleased] - 2026-11-28
### Fixed
- Cleared Beige G3 (`pmg3dt`, OF `2.0f1`) Failures F-20 (`Emulated68KContext` `Init68KEmulator` `+16 -> +40` offset for Beige G3 ROM `79D68D63`) and F-21 (`PSMotherboard::updateDeviceTree` optional `/platinum` + removal of synthetic `/platinum` from `tools/boot/gossamer_of20f1_powersurge_shim.fs`), reaching Copland's live Finder desktop on ATI Rage (`0x82000000`) with `0` LLNub events and `0` unmapped accesses on `copland_b2_1gb_tester.img`.
- Cleared Beige G3 (`pmg3dt`, OF `2.0f1`) Failure F-19 (`OldDisplay` `-2419`) without ATI binary patches by adding `0 encode-int " AAPL,boot-display" property` and `82000000 encode-int " AAPL,frame-buffer-address" property` to `/bandit/ATY,mach64_3DU` before `open-dev` in `tools/boot/gossamer_of20f1_powersurge_shim.fs` and implementing `ATI_DAC_CNTL` (`0x00C4`) monitor-sense handling in `dingusppc` (`devices/video/atirage.cpp`).

### Changed
- Extended `tools/boot/gossamer_f11_f12_llnub_probe.py` with `--target {b2,winref,1gb}`, `--patch-f20`, `--patch-f21`, and `--patch-all`.

## [Unreleased] - 2026-11-22
### Added
- Initialized `copland-os/` structured repository with CMake (`CMakeLists.txt`, `CMakePresets.json`) and root `Makefile`.
- Migrated all 12 Copland C99 kernel/system/driver source files, 13 headers, 9 PEF JSON manifests, `elf2pef.py v3.0`, HFS injector, Finder binary patchers, and test harnesses.
- Exported DingusPPC local emulator patchset (`tools/scripts/dingusppc_copland.patch`).
- Added Architecture Decision Records (`ADR-0001` through `ADR-0005`), MVP roadmap, progress logs, and platform guides (Debian, Fedora, Windows 11).

### Fixed
- Replaced `NDEBUG`-sensitive `assert()` calls in `tests/unit/test_local_diag_host.c` with a Release-safe `CHECK()` macro so `Release` (`-O3 -DNDEBUG -Werror`) builds and passes CTest cleanly.

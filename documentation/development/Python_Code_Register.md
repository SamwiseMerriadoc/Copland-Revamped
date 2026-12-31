# Python Code Register and Migration Preparation (Beta B3 "Piedmont")

| Field | Value |
| --- | --- |
| Document ID | `DEV-PYREG-1.0` |
| Date | 2026-11-30 |
| Scope | Every Python file in `copland-os/` and in the surrounding project workspace (vendored third-party code excluded, see §1) |
| Status | Register complete; ADR-0009 **Accepted** (C99 host tools); migration not yet started (no file removed or rewritten). **Completing the migration is a Beta B4 exit gate (owner, 2026-12-02); Ghidra and Claude skill scripts (`.claude/skills/`) are exempt for now.** |
| Owner direction | "Start pruning and moving away from the use of Python … prepare to begin moving to code that is more directly compatible with the Copland operating system itself, as of B3 Piedmont." |

## 1. Method

The register was produced from the source itself, not from memory: every `*.py` file was parsed
with Python's `ast` module (top-level functions, classes and their methods, module docstring,
imports, line count) and cross-checked against `git ls-files`. Excluded as not project-owned:
the vendored Capstone bindings under `dingusppc-copland-src/thirdparty/` (126 files) and 6 files in
Python package directories / the Antigravity IDE install. Function names below are exactly as
defined in the code.

## 2. Summary

> **Recount 2026-12-10 (senior review §3.7).** The figures below are the register as compiled on 2026-11-30 and are kept as that baseline. Today the repository holds **62 Python files, 18 204 lines** (tracked, excluding `.claude/`): rows 50–68 were appended in later sections, two files were never registered (rows 69–70 below), and several registered files have grown, notably `tools/image-analysis/b2s_golden_patcher.py` (1 204 lines registered, 3 668 now) and `tests/b2s_stress_env/copland_stress_env.py` (now 1 518). By disposition, with today's line counts: PORT 26 files / 9 775 lines, KEEP 8 / 1 158, RETIRE 8 / 1 550 (plus four "RETIRE after …" rows), ARCHIVE 7 / 1 050, FOLD 4 / 655, REPLACE 1 / 60, the CST host runner 1 / 422, and 2 / 357 unclassified. The "42 % removable" estimate below is therefore out of date; recompute it when ADR-0009 phase planning starts.


* **In the `copland-os` repository: 41 files, 10 113 lines** (34 tracked, 7 new in the current
  uncommitted B3 work).
* **In the workspace outside the repository: 8 files, 2 323 lines** (5 archived Alpha toolchain
  copies, the NK64 ledger builder, one upstream DingusPPC script, the Fedora bundle launcher).

| Disposition (repository files) | Files | Lines | Meaning |
| --- | ---: | ---: | --- |
| **PORT** | 18 | 5 435 | still needed; rewrite in the target language (§3) with an output-equivalence gate |
| **FOLD** | 3 | 367 | becomes data or a module inside a ported tool |
| **REPLACE** | 1 | 60 | thin wrapper; replace with a POSIX shell script |
| **RETIRE** | 12 | 3 201 | superseded (mostly by the in-guest CST suite or by newer tools); remove once nothing depends on it |
| **ARCHIVE** | 7 | 1 050 | verification scripts of closed milestones (A1–B2); remove from the tree (git history keeps them) |

So **about 42 % of the repository's Python (4 251 of 10 113 lines) can be removed outright**, with no
port, once the dependencies in §5 are cut. Only the toolchain, the image builder and a reduced host
harness need real ports.

## 3. Target languages ("more directly compatible with Copland")

In order of preference:

1. **Inside the machine, in the platform's own languages** — wherever the work can run on the
   guest: C99 + PowerPC compiled to PEF and run by Copland (as the CST suite already does,
   including runtime CFM introspection that replaces host-side PEF inspection), IEEE 1275 Forth at
   the Open Firmware prompt, and 68K machine code via Mixed Mode.
2. **On the host, where it cannot run in the guest** (building disk images, driving DingusPPC):
   **C99**, the project's existing language (`include/copland`, `source/copland`, CMake/CTest),
   sharing structure definitions with the guest code. Host C tools written freestanding-clean can
   later be rebuilt as PEF tools and run on Copland itself (e.g. a PEF dumper or HFS inspector).
3. **Orchestration glue:** POSIX `sh` plus existing C tools (hfsutils, ImageMagick `import`,
   `xdotool` only while GUI-driven suites survive).

Proposed shared host library, `tools/host/libcoplandhost/` (C99):

| Module | Replaces Python in |
| --- | --- |
| `pef.c` — PEF reader/writer, export hash, pattern-initialized data, relocation interpreter, CFM thunks/glue | `elf2pef.py`, `pef_dump.py`, `run_b2s_pef_ohci_live.py` (relocator) |
| `elf.c` — ELF32-BE relocatable reader | `elf2pef.py` |
| `hfs.c` — APM + classic HFS volume, Catalog/Extents B-trees, fork read/write, volume expansion | `b2s_golden_patcher.py`, `hfs_inject_pef.py`, `hfs_catalog_summary` |
| `rsrc.c` — resource fork parse/build, `cfrg`/`SIZE`/`fmnu`, MacBinary II | `make_cfm_app.py`, `patch_finder_menu_title.py`, `patch_spaz_*` |
| `llnub.c` — TLLNub framing/checksum/escaping, transaction rules (`CST_Suite_Specification.md` §5), `0x0451`/`0x044d` decoders | `copland_stress_env.py`, `copland_a2_harness.py`, `run_a4_side_by_side_stress.py` |
| `ofcon.c` — Open Firmware serial console (prompt sync, line pacing, ANSI line-editor stripping) | `copland_stress_env.py`, `run_cst.py` |

## 4. Phased plan (each phase gated; nothing starts without owner approval)

| Phase | Work | Gate |
| --- | --- | --- |
| 0 — Freeze | No new Python except ports in progress; record the policy as ADR-0009 (proposal, below) | owner approval of ADR-0009 |
| 1 — Prune | Remove the 7 ARCHIVE files and the 4 phase-1 RETIRE files (`patch_finder_copy_resolve.py`, `patch_spaz_to_outer_banks.py`, `patch_spaz_to_tidewater.py`, `run_gossamer_shim_boot.py`); replace `hfs_install_app.py` with shell; repoint `make run`. The three shared libraries marked 1/4 (`copland_a2_harness.py`, `run_a3_stress.py`, `run_a4_side_by_side_stress.py`) stay until Phase 4 because live harnesses still import them | `make check` + `make debug` green; no remaining importer (§5) |
| 2 — Toolchain | C99 `elf2pef`, `pefdump`, `mkcfmapp` on `libcoplandhost` | byte-identical PEFs for all `config/pef/*.json` + CST manifest (as already proven for v3.2→v3.3, header timestamp excluded); synthetic-ELF CTests ported verbatim |
| 3 — Images | C99 `goldenpatch` (HFS + patch tables as data), `hfsinject` | identical SHA-256 for both B3 golden images; synthetic APM/HFS CTests ported |
| 4 — Harness | C99 `cstd` (DingusPPC lifecycle, serial, LLNub, OF phase, report); retire the GUI-driven B2-S suites once CST parity is accepted and the F-23 reproducer exists in-guest | identical CST verdicts on `pm7500` and `pmg3dt` |
| 5 — Driver checks | move OHCI/NDRV checks into Forth (OF) and in-guest C as the B3 driver-binding gate lands | same evidence as today's Python harnesses |

**Phase 1 status (2026-12-11, B4):** done locally. The 7 ARCHIVE and 4 phase-1 RETIRE files are removed from the
tree (git history keeps them); `hfs_install_app.py` is replaced by the POSIX `sh` port
`tools/image-analysis/hfs_install_app.sh` (equivalence: byte-identical output image against the Python version on
the promoted `pm7500` golden, same Rule 15 refusals; callers `run_cst.py` and `run_busprobe_copland.py` switched);
`make run` points at the CST runner. Gate: `make check` + `make debug`, and a full CST on `pm7500` with the `sh`
installer (see the development log, 2026-12-11).

**Phase 2 status (2026-12-11, B4): `elf2pef`, `mkcfmapp` and `pefdump` ported; Phase 2 gate passed (local,
awaiting owner review).** The Python references stay until their remaining importers are ported (below).
`tools/host/libcoplandhost/` (C99: `buf.c` byte buffers/files/paths, `json.c` strict JSON reader, `elf32.c`
ELF32-BE reader, `pef.c` export hash + PEF reader/pidata/relocation interpreter, `rsrc.c` resource fork +
MacBinary II), `tools/host/elf2pef/elf2pef.c`
(port of `elf2pef.py` v3.5, same manifest, same `[PEF PASS]` line; reads `SOURCE_DATE_EPOCH` for the container
timestamp if set) and `tools/host/mkcfmapp/mkcfmapp.c` (port of `make_cfm_app.py`, same arguments and `[APP OK]`
line; names must be ASCII and type/creator exactly 4 characters, where the Python would encode MacRoman or write a
malformed header) and `tools/host/pefdump/pefdump.c` (port of `pef_dump.py`: same text and `--json` output; adds
`--section-image N --out F` and `--import-slots` for the library functions `section_image()`/`import_slots()`;
`--image/--path` (read from a disk image) waits for the Phase 3 HFS layer) are built by CMake
(`tools/host/CMakeLists.txt`). Evidence:

* **Equivalence gate, VERIFIED:** `tools/host/check_toolchain_equivalence.sh` (`make toolchain-eq`, part of
  `make check`) builds every manifest whose ELF exists — the 12 `config/pef/*.json`, `cst_hello`, `cst_runner`,
  `hw_probe`, `mt_probe` — with both tools: **16/16 byte-identical** (timestamp bytes 16..19 masked) with identical
  report lines; the two tracked canonical PEFs (`68kExceptionVectors.pef`, `GestaltHardware.pef`) also match.
  The gate then packages each C-built PEF with both `make_cfm_app.py` and `mkcfmapp`: **16/16 byte-identical
  MacBinary II files** and report lines. The gate was shown to fail (exit 1, 16 different) when the `elf2pef` under
  test corrupts one output byte. A separate `mkcfmapp` sweep (5 PEFs × 6 argument sets: name lengths 1–31 for the
  cfrg padding, sizes 0/1/2048/6144 KiB, other type/creator, `--opt=value` forms) gave 30/30 identical. The gate
  also lists each C-built PEF with `pef_dump.py` and `pefdump` (text and `--json`): identical.
* **C99-only additions (2026-12-18):** the Python references are frozen, so three later options have no Python
  counterpart: `mkcfmapp --size-flags` (Debugger Switch), `mkcfmapp --library`, and the `elf2pef` manifest key
  `"reexports"` (both for OpenCarbon, then called the Carbon proof of concept). The equivalence gate skips manifests that use `"reexports"`
  and says so (2 skipped, 17 identical on 2026-12-18). They are covered instead by `unit_elf2pef_synthetic`,
  `unit_mkcfmapp_flags` and `elf2pef`'s own check of every re-export after writing.
* **`pefdump` on real D11E4 fragments, VERIFIED:** all 430 PEF data forks in the local D11E4 release tree
  (applications, System Libraries, Debugger extensions, QuickTimeLib, Finder, ...) — listings 860/860 identical
  (text + JSON, MacRoman names, weak libraries); `section_image` 1 235/1 235 sections identical (421 of them
  pattern-initialized data); `import_slots` 19 111 slots identical (throwaway scratch verifier, not committed).
* **Synthetic-ELF cases ported verbatim, VERIFIED:** `tests/unit/test_elf2pef_synthetic.c` (CTest
  `unit_elf2pef_synthetic`) runs the 11 cases of `tests/unit/test_elf2pef_cfm_abi.py` against the C binary: 11/11
  pass; it fails (exit 1) against an `elf2pef` with a wrong import-glue frame. Coverage gap carried over from the
  Python test: its "beyond 32 KiB" case has a low half without the sign bit, so it does not exercise the
  `@ha` rounding (a build with the `+ 0x8000` removed still passes); the manifest gate above does exercise it.
  The export-hash part of `test_binary_tools_fixture.py` is covered by `unit_coplandhost`.
* `tests/unit/test_coplandhost.c` (CTest `unit_coplandhost`): export hash against `elf2pef.py` reference values
  (including bytes ≥ 0x80), buffers, resource fork layout, CRC-16/XMODEM check value, MacBinary II header,
  every pidata opcode, JSON
  (including rejection of 12 malformed inputs), paths.
* Builds clean with `gcc -std=c99 -pedantic -Wall -Wextra -Wshadow -Wstrict-prototypes -Werror`. Checked 2026-12-11 with
  gcc 16 `-fanalyzer` over all host C sources; a hardened build (UBSan in trap mode with `bounds-strict`, `_FORTIFY_SOURCE=3`, stack protector) passes the 6 CTests and the 16/16 equivalence gate, and its `pefdump` gives output identical to the release build on all 3 858 real-data runs (430 D11E4 PEFs x text/JSON/import slots, 428 PEFs x text/JSON on each golden image), also with glibc `malloc.perturb`; a mutation fuzz (6 000 PEFs, 3 000 ELF objects, 7 000 HFS images, 4 000 of them aimed at the APM entry, MDB and catalog leaf) gave no crash, trap or hang. Fixed from these checks: `ch_buf_reserve` and the pidata decoder now die cleanly on size overflow (an oversized pidata count in a corrupt PEF could wrap `len + extra` and write past the buffer; valid PEFs never come near it); `elf2pef` no longer calls `qsort(NULL, 0, ...)` when no library is imported, and the synthetic test's `slurp` no longer calls `memcpy(out, NULL, 0)` (both undefined behaviour in C99, harmless on glibc). Second pass the same day, after the owner installed the tools: gcc ASan+UBSan build passes the CTests and the gate and matches the release build on all 3 858 real-data runs; ASan mutation fuzz of 56 000 cases (36 000 PEFs, 13 000 ELF objects, 7 000 HFS images); Valgrind memcheck on the release binaries through the whole gate and on the CTests (library tests with full leak check); clang 23 builds the whole project with the project flags (CTests 6/6, gate 16/16); scan-build, clang-tidy (bugprone/cert/misc) and cppcheck findings triaged (all false positives, mostly `ch_die` not modelled as noreturn, apart from the items fixed below); ShellCheck on the 26 tracked shell scripts; `hfs_install_app.sh` run under `dash` gives an image and listing identical to the bash run; MinGW-w64 build of the tools and tests (`-Werror` clean) passes the 3 CTests and the gate 16/16 under Wine (Wine's own stderr warning dropped and CRLF stdout normalised; PEF and MacBinary bytes compared as is) and matches the Linux `pefdump` on 62 sampled D11E4 PEFs (text and JSON). Fixed in the second pass: an ASan out-of-memory on PEFs with absurd loader counts led to `ch_xmalloc_array` (dies when n x size overflows, which a 32-bit build could otherwise turn into a short allocation) and a check that the library, import, export and relocation-header counts fit in the file; the `OSStatus` typedef repeated by `a3_common.h`, `copland_m3_types.h` and `b2s_drivers.h` (C99 forbids it; clang stopped the build) now sits behind one include guard, and all 12 guest PEFs rebuilt from scratch are byte-identical (timestamp masked); the Makefile's host-tool rule recursed without end under `make -B` (it went through `build`, which runs `pef`) and now calls CMake directly; the synthetic test's `system()` line was broken by `cmd.exe` quote stripping on Windows; a unit-test check that would crash instead of fail. Left as found: exit-time leaks in the one-shot `elf2pef`/`pefdump` (about 129 KB; the library is leak-free under its tests); 3 warnings that only stricter-than-project clang flags give (none a bug); ShellCheck warnings in the 7.5.5 reference-machine helper scripts (`cd` without `|| exit`, intended QEMU option commas); the Makefile does not track header dependencies for most guest objects (a header edit needs `make -B pef`); a native MSVC build is still not done.
* The `Makefile` `pef` rules use the C binary (`ELF2PEF := $(BUILD_DIR)/$(BUILD_TYPE)/tools/host/elf2pef`);
  `elf2pef.py` stays as the equivalence reference (owner decision b). The guest/probe build scripts
  (`build_guest.sh`, `build_hw_probe.sh`, `build_mt_probe.sh`) use it too (override with `ELF2PEF=`; built on
  demand), and `mkcfmapp` likewise (`MKCFMAPP=`), so `run_cst.py` now builds and packages the CST runner with the C
  tools. Python still imported (so the references stay): `run_cst.py` uses `make_cfm_app.macbinary2` for the plan
  file (Phase 4, harness); `b2s_golden_patcher` and the unit tests use `pef_dump` functions (Phase 3).

**Phase 3 status (2026-12-11, B4): started — read-only HFS layer only.** `libcoplandhost/src/hfs.c` reads the
APM, the HFS MDB, forks (three inline extents only, as `b2s_golden_patcher.read_fork`) and the catalog B-tree
(`_parse_catalog_raw` / `_find_catalog_file` semantics), never writing the image; `pefdump --image IMG --path P`
uses it. Evidence (VERIFIED): on the three golden images (`pm7500`, `gossamer`, `pm7100`) the catalog dumps are
identical to the Python's (648 file records each: path, CNID, parent, node/record/data offsets, fork lengths,
extents), and `pefdump --image` equals `pef_dump.py --image` for every PEF data fork in them (428 per image,
2 568/2 568 listings, text and JSON); `make toolchain-eq` repeats three of them when the `pm7500` golden is present.
CTest `unit_hfs_reader` builds the synthetic APM/HFS image of `test_binary_tools_fixture.py` (plus two folder
records for path assembly) and reads it back (the Python reader gives the same catalog dump). The HFS write
primitives landed 2026-12-12 (`9257a05`: `ch_hfs_write_fork`, `ch_hfs_align_btree`); the differential test
against `b2s_golden_patcher.py` on both B3 goldens was 8/8 byte-identical (2026-12-13; evidence and a
re-runnable runner in `build/logs/`). Not started: volume expansion, B-tree insertion, the patch tables and
`goldenpatch` itself, and the injector part of `test_binary_tools_fixture.py` (the Phase 3 gate is identical
golden-image SHA-256s).

**Phase 3 status (2026-12-16, B4): complete — `goldenpatch` builds the full golden path; gate passed.**
Supersedes the "Not started" list above: volume expansion, B-tree insertion, the patch tables and
`goldenpatch` itself all landed (2026-12-14/15), and the injector part of `test_binary_tools_fixture.py`
landed as `hfsinject` with its CTest fixture. The C tool's per-op list and FINAL hash match the frozen
`b2s_golden_patcher.py` on both machines (SHA-256 gate passed 2026-12-14), re-verified locally 2026-12-16:
a canonical-PEF golden-path run reproduced the then-current `pm7500` golden byte-for-byte (`FINAL aa291f15…`, `cmp`
identical; log `build/logs/goldenpath_C_verify_20261216.log`), and at the FBB-12 promotion the same day the C
`goldenpatch` reproduced the newly promoted goldens byte for byte (`pm7500` `02ecfbb1…`, Gossamer `fae4d579…`;
log `build/logs/promotion_gate_20261216.log`). The C tools refuse a non-canonical PEF
before any work (fail-closed), so staged builds with modified PEFs stay the frozen Python's role;
`b2s_golden_patcher.py` remains as that reference (owner decision b).
2026-12-19 (owner decision "Native route"): `goldenpatch` has an end-user mode (`--end-user`), and the end-user
patcher prototype (`tools/power-patcher`) uses it in place of `b2s_golden_patcher.py`, so the patcher runs no
Python. On the patcher's fresh volumes the two give byte-identical images at all 15 memory ceilings it offers (log
`build/logs/goldenpatch_enduser_compare_20261219.log`); the golden path is unchanged (both goldens byte-identical,
`build/logs/goldenpath_C_verify_20261219.log`).

**Owner decisions (2026-11-30, ADR-0009 Accepted):** (a) **C99** host tools; (b) Python tools stay in
use until each is relegated by its port (the Python is the port's equivalence reference); (c) the
B2-S GUI suites are **kept**, and F-23 is dissected next so they can then be retired.

## 5. Dependency graph (project-internal imports)

Removal order must respect these edges (importer → imported):

* `tests/b2s_stress_env/copland_stress_env.py` → `b2s_golden_patcher`, `copland_a2_harness`, `run_a4_side_by_side_stress`
* `tests/b2s_stress_env/run_b2s_phase2_stress.py` → `copland_stress_env`, `run_b2s_standardized_stress`
* `tests/b2s_stress_env/run_b2s_phase3_stress.py` → `copland_stress_env`, `run_b2s_standardized_stress`
* `tests/b2s_stress_env/run_b2s_standardized_stress.py` → `copland_stress_env`
* `tests/b2s_stress_env/smoke_verify_env.py` → `copland_stress_env`
* `tests/b3_stress_suite/run_cst.py` → `copland_stress_env`, `make_cfm_app` (and `hfs_install_app.sh` since 2026-12-11)
* `tests/integration/run_b1_tidewater_verify.py` → `copland_a2_harness`, `run_a3_stress`, `run_a4_side_by_side_stress`
* `tests/integration/run_b2_cpu_matrix.py` → `copland_a2_harness`, `run_a3_stress`, `run_a4_side_by_side_stress`
* `tests/integration/run_b2_gossamer_boot_test.py` → `copland_a2_harness`, `run_a3_stress`
* `tests/integration/run_b2s_gui_menu_app_audit.py` → `copland_a2_harness`, `run_a4_side_by_side_stress`
* `tests/integration/run_b2s_ndrv_autoload.py` → `copland_a2_harness`, `gossamer_f11_f12_llnub_probe`
* `tests/integration/run_b2s_ohci_usb_probe.py` → `copland_a2_harness`
* `tests/integration/run_b2s_pm7500_ohci_boot.py` → `copland_a2_harness`, `run_a3_stress`
* `tests/regression/run_a3_stress.py` → `copland_a2_harness`
* `tests/regression/run_a4_side_by_side_stress.py` → `copland_a2_harness`, `run_a3_stress`
* `tests/regression/run_b2_5x_stress.py` → `copland_a2_harness`, `run_a3_stress`, `run_a4_side_by_side_stress`
* `tests/regression/run_b2s_pmg3dt_soak.py` → `copland_a2_harness`, `gossamer_f11_f12_llnub_probe`
* `tests/unit/test_b2s_golden_patcher.py` → `b2s_golden_patcher`, `patch_finder_fsobj_save`, `patch_finder_list_loops`
* `tests/unit/test_binary_tools_fixture.py` → `elf2pef`, `hfs_inject_pef`
* `tests/unit/test_cst_host.py` → `run_cst`
* `tests/unit/test_elf2pef_cfm_abi.py` → `elf2pef`, `pef_dump`
* `tests/unit/test_finder_menu_title.py` → `patch_finder_menu_title`
* `tools/binary-analysis/pef_dump.py` → `b2s_golden_patcher`
* `tools/image-analysis/b2s_golden_patcher.py` → `gossamer_f11_f12_llnub_probe`, `patch_finder_fsobj_save`, `patch_finder_list_loops`, `patch_finder_menu_title`
* `tools/reverse-engineering/patch_finder_menu_title.py` → `b2s_golden_patcher`

External (non-stdlib) Python dependency: **Pillow (`PIL`)** in `Alpha Files/Alpha OS Files/copland_a2_verification_bundle_v3.0/a2_harness/copland_a2_harness.py`, `tests/b2s_stress_env/copland_stress_env.py`, `tests/integration/copland_a2_harness.py`, `tests/regression/run_a3_stress.py` (frame analysis/screenshots).

## 6. Register

Columns: *Functions / classes defined* lists every top-level definition (methods in braces); *Project deps* are imports of other project modules; *Phase* refers to §4.

### Toolchain (PEF / CFM packaging)

| # | File | Lines | Git | Purpose | Functions / classes defined | Project deps | Disposition | Target | Phase |
| --- | --- | ---: | --- | --- | --- | --- | --- | --- | --- |
| 1 | `tools/binary-analysis/elf2pef.py` | 604 | tracked | Toolchain: ELF32 -> PEF converter (CFM thunks, glue, loader, hash) | `pef_compute_hash_word`, `pef_hash_index`, `parse_elf32_be`, `align16`, `check_register_only_args`, `build_pef`, `verify_pef` | — | **PORT** | C99 host tool `elf2pef` on shared `libcoplandhost` PEF writer; byte-identical output gate on all manifests | 2 |
| 2 | `tools/binary-analysis/pef_dump.py` | 235 | new (uncommitted) | Toolchain/RE: PEF import/export lister, pidata, relocation interpreter | `parse_pef`, `unpack_pidata`, `section_image`, `import_slots`, `load_from_image`, `main` | `b2s_golden_patcher` | **PORT** | C99 host tool `pefdump` (shared PEF reader); in-guest equivalent already exists via CFM (`cst_locate_code`) | 2 |
| 3 | `tools/packaging/make_cfm_app.py` | 121 | new (uncommitted) | Toolchain: PEF -> cfrg/SIZE resource fork -> MacBinary II application | `cfrg_resource`, `size_resource`, `resource_fork`, `_crc_ccitt`, `macbinary2`, `main` | — | **PORT** | C99 host tool `mkcfmapp` (shared resource-fork/MacBinary writer) | 2 |

### Disk-image construction and patching

| # | File | Lines | Git | Purpose | Functions / classes defined | Project deps | Disposition | Target | Phase |
| --- | --- | ---: | --- | --- | --- | --- | --- | --- | --- |
| 4 | `tools/boot/gossamer_f11_f12_llnub_probe.py` | 220 | tracked | Image/Nub: F-11..F-22 + ram256 patch tables (used by golden patcher) and LLNub Continue payload | `build_llnub_continue_payload`, `apply_patches_non_destructive`, `main` | — | **FOLD** | patch tables -> `goldenpatch` data; Continue payload -> `libcoplandhost` nub client | 3 |
| 5 | `tools/boot/run_gossamer_shim_boot.py` | 93 | **removed 2026-12-11 (Phase 1)** | Boot: B2 one-off pmg3dt shim boot | `read_until_ok`, `main` | — | **RETIRE** | superseded by the stress environment / CST runner pmg3dt path | 1 |
| 6 | `tools/image-analysis/b2s_golden_patcher.py` | 1204 | tracked | Image: reproducible golden-image builder (HFS expansion + Catalog-resolved patch set) | `CatalogFileEntry{}`, `HFSVolume{}`, `parse_hfs_volume`, `read_fork`, `write_fork`, `_parse_catalog_raw`, `_align_btree_to_alblk`, `expand_hfs_volume`, `_find_catalog_file`, `_patch_unique_bytes`, `_patch_mem_allocator_globals`, `_patch_mem_allocators`, `apply_b2s_patches`, `_apply_gossamer_prepatches`, `_current_finder_menu_title`, `pef_add_weak_import_library`, `library_cfrg`, `install_blue_box_68k_vectors`, `add_blue_box_68k_vectors_file`, `pef_append_import`, `_obit_region_code`, `install_obit_interaction` (F-24), `build_golden_image`, `main` | `gossamer_f11_f12_llnub_probe`, `patch_finder_fsobj_save`, `patch_finder_list_loops`, `patch_finder_menu_title` | **PORT** | C99 host tool `goldenpatch` (shared HFS layer; patch tables as data); gate = identical golden-image SHA-256 | 3 |
| 7 | `tools/image-analysis/hfs_inject_pef.py` | 190 | tracked | Image: in-place PEF data-fork injection preserving cfrg/resources | `_read_extents`, `inject_pef_into_hfs`, `main` | — | **PORT** | C99 host tool on shared `libcoplandhost` HFS layer | 3 |
| 8 | `tools/image-analysis/hfs_install_app.py` | 60 | **removed 2026-12-11 (Phase 1; replaced by `hfs_install_app.sh`)** | Image: install MacBinary files into an HFS folder (wraps hfsutils) | `install`, `main` | — | **REPLACE** | POSIX shell script around hfsutils (`hmount`/`hcopy -m`), keeping the Rule 15 guard | 1 |
| 9 | `tools/reverse-engineering/patch_finder_copy_resolve.py` | 44 | **removed 2026-12-11 (Phase 1)** | Image: B2 one-off Copy.cp:1463 patch | — (script body only) | — | **RETIRE** | superseded by `b2s_golden_patcher.py` (patch integrated); remove from tree (kept in git history) | 1 |
| 10 | `tools/reverse-engineering/patch_finder_fsobj_save.py` | 67 | tracked | Image: Finder FSObject.cp assert guards (library for golden patcher) | `main` | — | **FOLD** | patch table data inside `goldenpatch` | 3 |
| 11 | `tools/reverse-engineering/patch_finder_list_loops.py` | 80 | tracked | Image: Finder List.cp assert guards (library for golden patcher) | `main` | — | **FOLD** | patch table data inside `goldenpatch` | 3 |
| 12 | `tools/reverse-engineering/patch_finder_menu_title.py` | 163 | new (uncommitted) | Image: Finder milestone menu rename (fmnu 512/518) | `title_pstring`, `_parse_resource_fork`, `rename_menu_title`, `read_finder_title`, `rename_in_image`, `main` | `b2s_golden_patcher` | **PORT** | folded into `goldenpatch` (resource-fork editor in `libcoplandhost`) | 3 |
| 13 | `tools/reverse-engineering/patch_spaz_to_outer_banks.py` | 145 | **removed 2026-12-11 (Phase 1)** | Image: B2 menu rename Spaz->Outer Banks | `patch_finder_rsrc`, `patch_image` | — | **RETIRE** | superseded by `patch_finder_menu_title.py` | 1 |
| 14 | `tools/reverse-engineering/patch_spaz_to_tidewater.py` | 149 | **removed 2026-12-11 (Phase 1)** | Image: B1 menu rename Spaz->Tidewater | `patch_finder_rsrc`, `patch_image` | — | **RETIRE** | superseded by `patch_finder_menu_title.py` | 1 |

### Emulator harnesses and stress suites

| # | File | Lines | Git | Purpose | Functions / classes defined | Project deps | Disposition | Target | Phase |
| --- | --- | ---: | --- | --- | --- | --- | --- | --- | --- |
| 15 | `tests/b2s_stress_env/copland_stress_env.py` | 999 | tracked | Harness core: DingusPPC lifecycle, Xvfb/xdotool, serial, LLNub protocol, OF boot, frame analysis | `_llnub_cksum`, `llnub_frame`, `parse_llnub_frames`, `decode_044d_exception`, `ensure_xvfb`, `xdo`, `_first_existing`, `ram_mb_to_bank_args`, `decode_0451_message`, `analyze_framebuffer`, `detect_framebuffer_freeze`, `classify_llnub_events`, `frame_saturation`, `hfs_catalog_summary`, `add_common_stress_args`, `apply_common_stress_args`, `StressEnvConfig{__post_init__,resolved_rom_path}`, `CoplandStressSession{__init__,_find_dingus_wid,_seed_nvram_files,start_and_boot_desktop,send_bytes,drain,move_to,home_pointer,_grab_frame,_host_step_to,locate_cursor,seek_pointer,seek_click,open_by_name,menu_select,drag_menu,press_keys,cmd_key,snapshot,verdict,save_report,close}` | `b2s_golden_patcher`, `copland_a2_harness`, `run_a4_side_by_side_stress`, `PIL` | **PORT (reduced)** | C99 host driver `cstd` (process + serial + LLNub + OF Forth phases); GUI driving (xdotool) becomes unnecessary once tests run in-guest | 4 |
| 16 | `tests/b2s_stress_env/run_b2s_phase2_stress.py` | 434 | tracked | B2-S STRESS-07..10 (GUI-driven; STRESS-07 reproduces F-23) | `_click_at`, `_dblclick_at`, `run_stress_07_display_depth_torture`, `run_stress_08_gx_print_pddmaker`, `run_stress_09_finder_lifecycle_trash`, `run_stress_10_ot_control_panels_storm`, `main` | `copland_stress_env`, `run_b2s_standardized_stress` | **RETIRE after F-23** | port the F-23 reproducer into an in-guest test (Display Manager depth change) first | 4 |
| 17 | `tests/b2s_stress_env/run_b2s_phase3_stress.py` | 317 | tracked | B2-S STRESS-11..13 (GUI-driven) | `_click_at`, `_dblclick_at`, `run_stress_11_gx_print_to_pdd`, `run_stress_12_trash_files_hfs_delete`, `run_stress_13_control_panels_sound_applemenu`, `main` | `copland_stress_env`, `run_b2s_standardized_stress` | **RETIRE after parity** | superseded by CST | 4 |
| 18 | `tests/b2s_stress_env/run_b2s_standardized_stress.py` | 512 | tracked | B2-S STRESS-01..06 (GUI-driven) | `img_sha256`, `format_fault_summary`, `run_stress_01_concurrent_apps`, `run_stress_02_menu_window_storm`, `run_stress_03_hfs_copy_thrash`, `run_stress_04_low_ram_32mb`, `run_stress_05_high_ram_cpu`, `run_stress_06_input_fuzz`, `main` | `copland_stress_env` | **RETIRE after parity** | superseded by CST (in-guest C/Forth); keep until owner accepts CST parity | 4 |
| 19 | `tests/b2s_stress_env/smoke_verify_env.py` | 109 | tracked | Harness smoke test (128/256 MB boots) | `run_128mb_smoke`, `run_256mb_smoke`, `main` | `copland_stress_env` | **RETIRE** | replaced by `cstd --only` smoke plan | 4 |
| 20 | `tests/b3_stress_suite/run_cst.py` | 350 | new (uncommitted) | CST host driver (scratch image, OF phase, telemetry, Rule-14 classification, report) | `log`, `clean_of_text`, `forth_lines`, `build_helper`, `_find_template`, `check_cst15_alert` (CST-15 revision), `FirmwarePhase{__init__,__call__}`, `build_guest`, `prepare_image`, `read_results_file`, `classify`, `main` | `copland_stress_env`, `hfs_install_app`, `make_cfm_app` | **PORT (first)** | C99 `cstd` — the reference port of the host harness (`tools/host/cstd/`, slices 3 to 5, 2026-12-23; live gate passed on all three machines) | 4 |

### Integration harnesses

| # | File | Lines | Git | Purpose | Functions / classes defined | Project deps | Disposition | Target | Phase |
| --- | --- | ---: | --- | --- | --- | --- | --- | --- | --- |
| 21 | `tests/integration/copland_a2_harness.py` | 406 | tracked | Alpha A2 harness library (LLNub frames, Xvfb, boot) | `llnub_cksum`, `llnub_frame`, `parse_llnub_frames`, `snapshot_mdb`, `ensure_xvfb`, `save_frame_png`, `find_dingus_window`, `xdo`, `run_boot` | `PIL` | **RETIRE** | functions duplicated in `copland_stress_env.py`; remove once dependants are retired | 1/4 |
| 22 | `tests/integration/run_b1_tidewater_verify.py` | 175 | **removed 2026-12-11 (Phase 1)** | B1 milestone verification (historical) | `run_standalone_no_debugger` | `copland_a2_harness`, `run_a3_stress`, `run_a4_side_by_side_stress` | **ARCHIVE** | milestone closed; remove from tree (git history keeps it) | 1 |
| 23 | `tests/integration/run_b2_cpu_matrix.py` | 172 | **removed 2026-12-11 (Phase 1)** | B2 CPU matrix (historical; referenced by `make run`) | `run_cpu_test` | `copland_a2_harness`, `run_a3_stress`, `run_a4_side_by_side_stress` | **ARCHIVE** | update `make run` to the CST runner first | 1 |
| 24 | `tests/integration/run_b2_gossamer_boot_test.py` | 245 | **removed 2026-12-11 (Phase 1)** | B2 pmg3dt boot test (historical) | `run_gossamer_ofw_copland_test` | `copland_a2_harness`, `run_a3_stress` | **ARCHIVE** | milestone closed | 1 |
| 25 | `tests/integration/run_b2s_gui_menu_app_audit.py` | 396 | tracked | B2-S GUI menu/app crash inventory | `find_dingus_wid`, `decode_0451`, `LiveSession{__init__,start_and_boot_desktop,send_bytes,drain,move_to,cmd_key,press_keys,snapshot,close}`, `classify_events`, `run_menubar_sweep`, `run_app_launches`, `main` | `copland_a2_harness`, `run_a4_side_by_side_stress` | **RETIRE after parity** | superseded by CST. Kept as it was, with its MonitorsCP.ppc entry: it boots a fixed B2 image that has no Sounds & Monitors, and it cannot run at all (the modules it imports from `artifacts/` are not there) | 4 |
| 26 | `tests/integration/run_b2s_ndrv_autoload.py` | 181 | tracked | B2-S NDRV NameRegistry autoload check (driver-binding gate evidence) | `send_str`, `drain`, `run_cmd`, `main` | `copland_a2_harness`, `gossamer_f11_f12_llnub_probe` | **PORT** | in-guest C test once driver binding (B3 closure gate) lands | 5 |
| 27 | `tests/integration/run_b2s_ohci_usb_probe.py` | 198 | tracked | OHCI USB + USB-MSC persistence probe via OF | `build_host_hfs_usb_image`, `read_until_ok`, `run_cmd`, `main` | `copland_a2_harness` | **PORT** | Forth (OF) test + in-guest C test | 5 |
| 28 | `tests/integration/run_b2s_pef_ohci_live.py` | 320 | tracked | PEF relocate + PPC stub uploaded through OF; OHCI MMIO check | `build_host_hfs_usb_image`, `parse_and_relocate_pef`, `build_ppc_test_stub`, `read_until_ok`, `run_cmd`, `upload_hex`, `main` | — | **PORT** | Forth loader at OF (no host relocation) + in-guest C | 5 |
| 29 | `tests/integration/run_b2s_pm7500_ohci_boot.py` | 217 | tracked | pm7500 boot with OHCI controller | `build_host_hfs_usb_image`, `main` | `copland_a2_harness`, `run_a3_stress` | **PORT** | CST plan on a `--pci_A1=OhciUsb` machine config | 5 |
| 30 | `tests/integration/test_a1_live.py` | 117 | **removed 2026-12-11 (Phase 1)** | Alpha A1 live check (historical) | `boot_and_monitor` | — | **ARCHIVE** | milestone closed | 1 |

### Regression harnesses

| # | File | Lines | Git | Purpose | Functions / classes defined | Project deps | Disposition | Target | Phase |
| --- | --- | ---: | --- | --- | --- | --- | --- | --- | --- |
| 31 | `tests/regression/run_a3_stress.py` | 247 | tracked | Alpha A3 stress (also a library: catalog counter) | `count_hfs_catalog_records`, `run_stress` | `copland_a2_harness`, `PIL` | **RETIRE** | after dependants retire | 1/4 |
| 32 | `tests/regression/run_a4_side_by_side_stress.py` | 349 | tracked | Alpha A4 stress (also a library: 0x044d decoder) | `decode_044d_exception`, `run_side` | `copland_a2_harness`, `run_a3_stress` | **RETIRE** | decoder lives in `copland_stress_env.py` and will move to `libcoplandhost` | 1/4 |
| 33 | `tests/regression/run_alpha_regression.py` | 68 | **removed 2026-12-11 (Phase 1)** | Alpha A4 regression driver (historical) | `run_cmd` | — | **ARCHIVE** | milestone closed | 1 |
| 34 | `tests/regression/run_b2_5x_stress.py` | 244 | **removed 2026-12-11 (Phase 1)** | B2 5x escalating stress (historical) | `run_one_stress` | `copland_a2_harness`, `run_a3_stress`, `run_a4_side_by_side_stress` | **ARCHIVE** | milestone closed | 1 |
| 35 | `tests/regression/run_b2_5x_stress_list_fsobj_copy_fix.py` | 29 | **removed 2026-12-11 (Phase 1)** | B2 5x stress variant (historical) | — (script body only) | — | **ARCHIVE** | milestone closed | 1 |
| 36 | `tests/regression/run_b2s_pmg3dt_soak.py` | 268 | tracked | pmg3dt 256 MB soak with OhciUsb | `read_hfs_mdb_summary`, `build_usb_msc_img`, `send_str`, `drain`, `main` | `copland_a2_harness`, `gossamer_f11_f12_llnub_probe` | **PORT** | CST plan + soak duration option in `cstd` | 4 |

### Unit tests

| # | File | Lines | Git | Purpose | Functions / classes defined | Project deps | Disposition | Target | Phase |
| --- | --- | ---: | --- | --- | --- | --- | --- | --- | --- |
| 37 | `tests/unit/test_b2s_golden_patcher.py` | 371 | tracked | Unit test (synthetic APM/HFS) for golden patcher | `_make_synthetic_mem_allocator_globals`, `_make_synthetic_mem_allocators`, `_pack_ct_dir_rec`, `_pack_ct_file_rec`, `_build_synthetic_copland_disk`, `B2SGoldenPatcherTests{test_rule15_refuses_in_place_by_default,test_expand_and_apply_all_b2s_patches_on_synthetic_image}` | `b2s_golden_patcher`, `patch_finder_fsobj_save`, `patch_finder_list_loops` | **PORT** | C CTest alongside `goldenpatch` | 3 |
| 38 | `tests/unit/test_binary_tools_fixture.py` | 139 | tracked | Unit test (synthetic HFS + PEF) for injector and elf2pef | `build_synthetic_hfs_image`, `main` | `elf2pef`, `hfs_inject_pef` | **PORT** | C CTest alongside the ports | 2/3 |
| 39 | `tests/unit/test_cst_host.py` | 61 | new (uncommitted) | Unit test for run_cst.py classification/parsing | `ev`, `CstHostTests{test_classify_separates_expected_and_unexpected,test_result_regex,test_forth_lines_strip_comments_and_define_ram,test_clean_of_text_removes_line_editor_sequences}` | `run_cst` | **PORT** | C CTest alongside `cstd` | 4 |
| 40 | `tests/unit/test_elf2pef_cfm_abi.py` | 201 | tracked | Unit test (synthetic ELF) for elf2pef ABI bridging | `build_elf`, `run_elf2pef`, `code_words`, `Elf2PefCfmAbiTests{nonleaf_elf,test_body_unmodified_and_tvect_uses_thunk,test_stack_argument_forwarding_stub,test_toc_relative_data_beyond_32k,test_unmapped_import_rejected,test_function_address_in_code_rejected,test_unknown_alloc_section_rejected,test_stack_passed_arguments_rejected_for_cfm_entry,test_entry_point_gets_thunk}` | `elf2pef`, `pef_dump` | **PORT** | C CTest alongside C `elf2pef`; keep synthetic-ELF cases verbatim | 2 |
| 41 | `tests/unit/test_finder_menu_title.py` | 125 | new (uncommitted) | Unit test for menu-title patcher | `fmnu_title_payload`, `build_fork`, `resources_of`, `FinderMenuTitleTests{fork,test_pstring_padding,test_rename_rebuilds_map_and_keeps_length,test_round_trip_is_byte_exact,test_refusals,test_cli_rule15_guard}` | `patch_finder_menu_title` | **PORT** | C CTest alongside `goldenpatch` | 3 |

### Workspace files outside the copland-os repository

| # | File | Lines | Git | Purpose | Functions / classes defined | Project deps | Disposition | Target | Phase |
| --- | --- | ---: | --- | --- | --- | --- | --- | --- | --- |
| 42 | `Alpha Files/Alpha OS Files/copland_a1_pef_toolchain/elf2pef.py` | 342 | outside repo | Archived Alpha A1/A2 toolchain copies (workspace, not in repo) | `pef_compute_hash_word`, `pef_hash_index`, `parse_elf32_be`, `align16`, `build_pef`, `verify_pef` | — | **OUT OF SCOPE** | historical archive; leave untouched | - |
| 43 | `Alpha Files/Alpha OS Files/copland_a1_pef_toolchain/hfs_inject_pef.py` | 96 | outside repo | Archived Alpha A1/A2 toolchain copies (workspace, not in repo) | `inject_pef_into_hfs` | — | **OUT OF SCOPE** | historical archive; leave untouched | - |
| 44 | `Alpha Files/Alpha OS Files/copland_a1_pef_toolchain_v2.1/a1_toolchain/elf2pef.py` | 407 | outside repo | Archived Alpha A1/A2 toolchain copies (workspace, not in repo) | `pef_compute_hash_word`, `pef_hash_index`, `parse_elf32_be`, `align16`, `build_pef`, `verify_pef` | — | **OUT OF SCOPE** | historical archive; leave untouched | - |
| 45 | `Alpha Files/Alpha OS Files/copland_a1_pef_toolchain_v2.1/a1_toolchain/hfs_inject_pef.py` | 115 | outside repo | Archived Alpha A1/A2 toolchain copies (workspace, not in repo) | `_read_extents`, `inject_pef_into_hfs` | — | **OUT OF SCOPE** | historical archive; leave untouched | - |
| 46 | `Alpha Files/Alpha OS Files/copland_a2_verification_bundle_v3.0/a2_harness/copland_a2_harness.py` | 373 | outside repo | Archived Alpha A1/A2 toolchain copies (workspace, not in repo) | `llnub_cksum`, `llnub_frame`, `parse_llnub_frames`, `ensure_xvfb`, `save_frame_png`, `find_dingus_window`, `xdo`, `run_boot` | `PIL` | **OUT OF SCOPE** | historical archive; leave untouched | - |
| 47 | `NK64 Feasibility Assessment (Out of Plan)/_build_reviewed_ledgers.py` | 256 | outside repo | NK64 ledger rebuild script (workspace) | `note`, `build` | — | **OUT OF SCOPE** | NK64 material is excluded from all plans by owner instruction | - |
| 48 | `dingusppc-copland-src/cpu/ppc/test/genppctests.py` | 452 | outside repo | Upstream DingusPPC test generator | `gen_ppc_opcode`, `gen_rot_opcode`, `extract_imm`, `extract_rot_params` | — | **OUT OF SCOPE** | third-party/upstream | - |
| 49 | `dingusppc_copland_b2s_fedora_x86_64/boot_copland_pm7500.py` | 282 | outside repo | Fedora bundle interactive launcher (workspace bundle) | `llnub_cksum`, `llnub_frame`, `parse_llnub_frames`, `main` | — | **PORT** | POSIX shell + `cstd` (bundle refresh) | 4 |

### Added after the register was compiled (2026-11-30)

| # | File | Lines | Git | Purpose | Functions / classes defined | Project deps | Disposition | Target | Phase |
| --- | --- | ---: | --- | --- | --- | --- | --- | --- | --- |
| 50 | `tools/screenshots/screenshot_archive.py` | 116 | new | Copies every captured screenshot into `screenshots/` and appends `index.csv` (owner directive 2026-11-30) | `archive_root`, `_sha256`, `_run_id_for`, `archive_screenshot` | — | **PORT** | folds into the C99 harness port with the capture code (`copland_stress_env.py`) | 4 |
| 51 | `tests/unit/test_screenshot_archive.py` | 77 | new | Asset-free unit tests for #50 (temporary root) | `ArchiveTests` {5 tests} | #50 | **PORT** | with #50 | 4 |

### Added 2026-12-01: System 7.5.5 reference machines (B3 native comparison)

These are small automation and packaging helpers for the two native System 7.5.5 reference machines (`tools/s755-reference/`) and the Copland leg of the bus-error probe. Under ADR-0009, the new 68K application packager (`tools/mac68k/mk68kapp.c`) was written in C99, not Python.

| # | File | Lines | Git | Purpose | Functions / classes defined | Project deps | Disposition | Target | Phase |
| --- | --- | ---: | --- | --- | --- | --- | --- | --- | --- |
| 52 | `tools/s755-reference/ppc/import_programs.py` | 230 | new | Host-side copy of the owner's 68K test programs into `:Test Programs:` (AppleDouble, MacBinary, Disk Copy 4.2, raw HFS) | `hfs`, `crc16_xmodem`, `macbinary`, `parse_appledouble`, `mac_name`, `put`, `ensure_dir`, `import_host_tree`, `copy_hfs_volume`, `diskcopy_to_raw`, `main` | — | **PORTED 2026-12-23** (now `hfs_sets.sh import`; file kept until the owner approves its removal) | C99 (shares MacBinary code with `tools/mac68k/mk68kapp.c`) | 4 |
| 53 | `tools/s755-reference/ppc/make_floppy_set.py` | 58 | new | Several floppy volumes as partitions of one SCSI disk (old installers) | `main` | — | **PORTED 2026-12-23** (now `hfs_sets.sh floppy-set`; file kept until the owner approves its removal) | C99 | 4 |
| 54 | `tools/s755-reference/ppc/copy_hfs_tree.py` | 32 | new | Copy an HFS folder tree between images (MacBinary via hfsutils) | `hfs`, `walk` | — | **PORTED 2026-12-23** (now `hfs_sets.sh copy-tree`; file kept until the owner approves its removal) | POSIX shell + hfsutils | 4 |
| 55 | `tools/s755-reference/ppc/macpoint.py` | 92 | new | Closed-loop pointer for the DingusPPC reference (template + motion disambiguation) | `sh`, `frame`, `cands`, `locate`, `sweep`, `move` | — | **PORTED 2026-12-23** to `cmprun` (`ref.c`, `cmprun point`); file kept while the Python harness is in use | GUI automation of a guest, like the B2-S GUI suites (ADR-0009 keeps those) | - |
| 56 | `tools/s755-reference/ppc/menu.py` | 20 | new | Menu selection on the DingusPPC reference | `sh` | #55 | **PORTED 2026-12-23** to `cmprun menu`; file kept | with #55 | - |
| 57 | `tools/s755-reference/m68k/qmon.py` | 24 | new | QEMU HMP monitor client (`mon.sock`) | `hmp` | — | **PORTED 2026-12-23** to `cmprun` (`ref.c`); file kept while `k68.sh`, `snap.sh`, `settle.sh` use it | GUI automation | - |
| 58 | `tools/s755-reference/m68k/mp68.py` | 76 | new | Exact pointer control for the QEMU 68K reference | `frame`, `cands`, `locate`, `move`, `main` | #57 | **PORTED 2026-12-23** to `cmprun` (`ref.c`, `cmprun point`); file kept (`launch68.sh`, `lq68.sh`) | GUI automation | - |
| 59 | `tools/s755-reference/m68k/type68.py` | 18 | new | Typing via QEMU `sendkey` | — | #57 | **PORTED 2026-12-23** to `cmprun` (`ref.c`); file kept while the Python harness is in use | GUI automation | - |
| 60 | `tools/s755-reference/m68k/make_update_folder_vol.py` | 41 | new | One HFS volume in Apple's CD/network install layout (disk-named folders) | `hfs`, `export` | #53 | **PORTED 2026-12-23** (now `hfs_sets.sh update-volume`; file kept until the owner approves its removal) | C99 | 4 |
| 61 | `tools/s755-reference/m68k/hfs_thread_check.py` | 37 | new | Read-only HFS catalog check for orphan thread records | `rd`, `cat` | — | **REPLACED 2026-12-23** (by `hfscheck`, which already makes this check; file kept until the owner approves its removal) | C99 (with the other HFS readers) | 4 |
| 62 | `tests/b3_native_reference/run_busprobe_copland.py` | 114 | new | Runs BusErrProbe on Copland B3 through the stress environment (scratch image, Startup Items, log read-back) | `log`, `read_probe_log`, `main` | `copland_stress_env`, `hfs_install_app` | **PORT** | with the harness port (`copland_stress_env.py`) | 4 |
| 63 | `tests/unit/test_pef_weak_import.py` | 141 | new | Asset-free tests for the F-24 R1 PEF helpers in `b2s_golden_patcher.py` (`pef_add_weak_import_library`, `library_cfrg`) and F-24f (`pef_append_import`, `_obit_region_code`) | `AppendImportTests` {2}, `WeakImportTests` {3} | `b2s_golden_patcher` | **PORT** | with the patcher | 4 |

### Added 2026-12-01/02: B3 native comparison runner (plan B3-NATIVE-CMP-01)

GUI automation of three machines (68K reference, PPC reference, Copland) running the same 68K programs, plus image preparation. ADR-0009 keeps guest GUI automation in Python; the image builder is an HFS tool and is ported with the other HFS code. The 68K probe it installs (LaunchProbe) is 68K assembly, not Python.

| # | File | Lines | Git | Purpose | Functions / classes defined | Project deps | Disposition | Target | Phase |
| --- | --- | ---: | --- | --- | --- | --- | --- | --- | --- |
| 64 | `tests/b3_native_reference/compare/run_compare.py` | 187 | new | Runs a comparison scenario (A-01..A-10, X-LP) on one machine; JSON result, screenshots, file read-back | `log`, `run_steps`, `scenario_a01_a02`, `scenario_generic`, `main` | #65, #66 | **PORTED 2026-12-23** to `cmprun` (`tools/host/cmprun/`); live gate open; file kept and still called | GUI automation | - |
| 65 | `tests/b3_native_reference/compare/machines.py` | 519 | new | One interface over the three machines (boot, keys, clicks, settle, shots, installs, nub events) | `HFSImage`, `extract_files`, `Machine`, `Ref68K`, `RefPPC`, `Copland`, `make`, `asset` | `copland_stress_env.py`, `tools/s755-reference/*` | **PORTED 2026-12-23** to `cmprun` (`copland.c`, `ref.c`, `disk.c`); live gate open; file kept | GUI automation | - |
| 66 | `tests/b3_native_reference/compare/scenarios.py` | 143 | new | Recipes (steps, installs, files to read back) | data only | — | **PORTED 2026-12-23** to `scenarios.txt` (file kept while #64 is in use) | data file for #64 | 4 |
| 67 | `tests/b3_native_reference/compare/make_copland_programs_image.py` | 161 | new | Copies the reference's test programs onto a copy of a Copland image (Rule 15) | `h`, `collect`, `main` | — | **PORTED 2026-12-23** (now `hfs_sets.sh programs`; file kept until the owner approves its removal) | C99 (`hfs.c`) | 4 |
| 68 | `tests/b3_native_reference/compare/montage_compare.py` | 66 | new | Side-by-side screenshot sheets per scenario | `shot_order`, `main` | — | **PORTED 2026-12-23** to `cmprun montage` (file kept while #64 is in use) | reporting helper | - |

### Not registered until 2026-12-10 (disposition for the owner to decide)

Both files were committed on 2026-11-30 (commit `36959b5`, F-23 nub assert triage) but missed the register.

| # | File | Lines | Git | Purpose | Functions / classes defined | Project deps | Disposition | Target | Phase |
| --- | --- | ---: | --- | --- | --- | --- | --- | --- | --- |
| 69 | `tests/b2s_stress_env/llnub_inspect.py` | 204 | tracked | Reads a halted task's registers, memory and symbols over the TLLNub (assert triage, F-23) | `parse_0451_header`, `NubInspector`, `_protocol_string` | — (used by `copland_stress_env`) | **UNCLASSIFIED** | with #15 (`cstd`) if kept | - |
| 70 | `tests/unit/test_llnub_inspect.py` | 153 | tracked | Asset-free tests for #69 against a fake nub | `FakeSession`, `FakeNub`, `LLNubInspectTests`, `KnownBenignPrintfTests` | #69 | **UNCLASSIFIED** | with #69 | - |
| 71 | `build/logs/difftest_py_driver.py` | 110 | tracked | Gate evidence: Python-side driver for the re-runnable HFS differential test (4 write/align ops on both B3 goldens); imports the frozen reference | `build_payload`, `bth`, `main` | `tools/image-analysis/b2s_golden_patcher.py` (frozen) | **RETIRE** | removed with the reference after the Phase 3 gate | - |
| 72 | `build/logs/difftest_probe.py` | 47 | tracked | Gate evidence: read-only probe of both B3 goldens selecting differential-test ops; imports the frozen reference | — (flat script) | `tools/image-analysis/b2s_golden_patcher.py` (frozen) | **RETIRE** | removed with the reference after the Phase 3 gate | - |

## 7. Notes on specific files

* `tests/b2s_stress_env/copland_stress_env.py` imports helpers from `copland_a2_harness.py` and
  `run_a4_side_by_side_stress.py` when present; those two must outlive it or be inlined first.
* `tools/image-analysis/b2s_golden_patcher.py` imports patch tables from
  `tools/boot/gossamer_f11_f12_llnub_probe.py` and `tools/reverse-engineering/patch_finder_*`; the
  C port turns all of them into one patch-table data file.
* `build/logs/difftest_py_driver.py` and `build/logs/difftest_probe.py` (#71, #72) are gate evidence
  committed under the build/logs rule (Claude 11:15, 2026-12-13); they import the frozen
  `b2s_golden_patcher` reference and retire with it after the Phase 3 gate (Claude 14:06). Python
  stage drivers for the goldenpatch port stay untracked in `build/goldenpatch_src/`; only their logs
  and hash lists are committed.
* `tests/integration/run_b2s_pef_ohci_live.py` relocates a PEF on the host and uploads a PowerPC stub
  through Open Firmware; its natural replacement is a Forth loader (no host-side relocation).
* `tests/b3_stress_suite/run_cst.py` is the newest and smallest harness; it is the proposed reference
  port for `cstd`.
* The `Makefile` `docs` target ran an inline `python3 -c` link check (never a file, so not in the
  register). It was replaced on 2026-12-17 by the C99 `tools/host/mdlinkcheck` plus the POSIX sh
  gate `tools/host/mdlinkcheck/check_docs.sh` (ADR-0011 phase P6), which also checks `#anchors`.
  `make lint` and the Python unit tests still call `python3`.
* Out of scope by instruction or ownership: `NK64 Feasibility Assessment (Out of Plan)/` (excluded
  from all plans by the owner), `Alpha Files/` (historical archive), and
  `dingusppc-copland-src/cpu/ppc/test/genppctests.py` (upstream DingusPPC).

# Build and Test Logs (Evidence)

| Field | Value |
| --- | --- |
| What | Logs kept as evidence for the B4 host-tool work (2026-12-03 to 2026-12-17): `make check` and `make debug` runs, sanitizer runs, guard tests that must fail, the first play-mode sessions, the Discord workflow trials, the SHA-256 fix and the TLLNub test vectors |
| Moved | 2026-12-19 from `build/logs/` (code review item B6). Documents written before that date cite them at their old path, `build/logs/<name>`; the name is unchanged. |
| Changed in the move | Only one thing: the absolute path of the project's folder on the host is written as `<workspace>`, so no host user name is published. Each copy was checked: putting the path back gives the original byte for byte (21 of 21). The originals are in the repository's history at the old path. |
| Not moved | The differential-test kit (`difftest_run.sh`, `difftest_c_driver.c`, `difftest_py_driver.py`, `difftest_probe.py`) stays in `build/logs/`: it finds the repository from its own folder, and it is removed together with its Python reference ([ADR-0009 plan](../../../development/ADR-0009_Remaining_Python_Plan_2026-12-19.md), group A). |

## The logs

| File | What it shows |
| --- | --- |
| `make_check_1203.log`, `make_check_1217.log` | Full `make check` runs on the reference host |
| `make_check_fbb12_followup_20261215.log` | `make check` after the FBB-12 follow-up fix |
| `make_check_msvcfix_20261215.log` | `make check` after the Windows MSVC fix |
| `make_debug_1217.log` | `make debug` (Debug configuration) |
| `asan_elf2pef_full_20261215.log`, `asan_elf2pef_canfail_20261215.log` | `elf2pef`'s synthetic test under AddressSanitizer (11 cases, clean), and a deliberate mutation (one buffer left unregistered) showing the leak check catches it |
| `goldenpatch_moved_file_opcount_canfail_20261215.log`, `goldenpatch_partial_cleanup_canfail_20261215.log`, `goldenpatch_rsrc_guard_verifier_canfail_20261215.log` | Deliberate mutations, each showing a `goldenpatch` test fails when its check is broken, then the source restored byte for byte |
| `goldenpatch_normal_gate_portability_20261215.log` | The `goldenpatch` stage-4 gate re-run after the portability changes (no hash may change) |
| `goldenpatch_repro_20261213.log` | The Python reference reproducing both golden images, the baseline the C port was held to |
| `difftest_run_20261213.log`, `difftest_rerun_20261213.log` | The HFS differential test, C against Python, and its re-run |
| `copland_play_pm7500_20261213_190024.log`, `copland_play_pmg3dt_20261213_191234.log`, `copland_play_pm7100_20261213_191454.log` | The first play-mode sessions on the three current builds |
| `discord_dryrun_20261213_1612.log`, `discord_e2e_capture_20261213_1719.log` | The Discord workflow trials |
| `sha256_padfix_20261213.log` | The SHA-256 padding fix |
| `tllnub_vectors_20261213_1650.log` | The TLLNub frames `tests/unit/test_tllnub.c` embeds |

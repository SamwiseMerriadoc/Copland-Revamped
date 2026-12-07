# Multitasking probe (research tool)

In-guest probe of the Copland D11E4 scheduler, written for the
[multitasking workup](../../documentation/research/findings/Copland_D11E4_Multitasking_Workup.md)
(2026-12-07). The owner kept it as a research tool. It is **not** part of the CST and not part of
"all current builds".

It reuses the CST runner framework (`tests/b3_stress_suite/guest/`). `mt_probe.c` takes the place of
`cst_suite.c` and defines five tests:

| ID | What it measures |
| --- | --- |
| MTP-01 | Census: every kernel process, address space and task, with priorities |
| MTP-02 | Three preemptive workers at `kTaskAppPriority`: timeslicing |
| MTP-03 | Two workers at `kTaskServerPriority`: run-until-block |
| MTP-04 | The application's own task against workers at Background, AppNonUI and App priority |
| MTP-05 | CPU by task while the application spins, then while it calls `WaitNextEvent` |

## Build and run

```bash
tests/mt_probe/run_mt_probe.sh pm7500     # or pmg3dt, pm7100
```

The script builds `build/mt_probe/MTProbe.bin` (`build_mt_probe.sh`). It copies the probe over
`build/cst/CSTRunner.bin` for one `run_cst.py --no-build --no-firmware` session and restores the real
runner on exit. `run_cst.py` ends `VERDICT FAIL` because the CST IDs are absent; that is expected.
The results are the `[CST] MT-0n …` lines in its output and in the run directory
(`build/b2s_stress_env/runs/<id>/`).

Times are emulated time-base microseconds (`UpTime`), not real-hardware timings.

## Files

- `mt_probe.c`: tests and helpers (worker tasks, gap/slice accounting, census).
- `mt_probe.json`: `elf2pef` manifest. It is the CST runner's, plus the Kernel census imports and the `MT_TaskEntry` export.
- `build_mt_probe.sh`, `run_mt_probe.sh`: build and run.

Reference runs: `20261207_100221_cst_pm7500_all`, `20261207_100336_cst_pmg3dt_all`.

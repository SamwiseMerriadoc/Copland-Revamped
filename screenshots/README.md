# Screenshots

Central repository for screenshots captured from the Copland reconstruction: stress-harness
runs, CST runs, live boot verifications, and manual captures.

## Layout

```
screenshots/
  <YYYY-MM-DD>/
    <run-id>_<machine>/        e.g. 20261130_163914_cst_pm7500
      <NN>_<label>.png         e.g. 02a_finder_front.png
```

* `<run-id>` is the run-directory name the harness creates under `build/b2s_stress_env/runs/`,
  so a screenshot can be matched to its `result.json` / `cst_report.json` and LLNub telemetry.
* Manual captures use `<HHMMSS>_manual_<machine>` as the run id.
* Keep the harness's own file names; do not re-encode images.

## Sources

* Harness captures are first written to `build/b2s_stress_env/runs/<run>/screenshots/` (not
  tracked; `build/` stays out of git).
* Evidence files (for example `documentation/testing/evidence/F23_candidate_2026-11-30.json`)
  refer to run directories by name; the same name is used here.

## Content note

Screenshots of the guest show Apple's pre-release Mac OS 8 ("Copland") software. Until this
folder was created, the project kept screenshots out of git as Apple-derived content (see the
`note` in the F-23 evidence file). Which captures are committed here is the owner's decision.

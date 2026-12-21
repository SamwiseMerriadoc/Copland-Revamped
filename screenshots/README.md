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
* Interim play-mode sessions (`copland_play`, see `documentation/development/build-instructions.md`)
  use `<HHMMSS>_play_<machine>`; the session log goes to `build/logs/copland_play_<machine>_<ts>.log`
  and the `source` column points at the original capture under `copland-os/build/`.
* Machine-info captures (the proof shots the Discord screenshot workflow attaches — About This
  Mac / machine-identity windows) are named `<NN>_machineinfo.png` going forward; the workflow
  detects candidates by pattern (`.github/discord/machine_info_patterns.txt`), so keep that file
  in sync if a new proof-shot name appears.
* Keep the harness's own file names; do not re-encode images.

## Archived dates (2026-11-21 to 2026-12-07)

By the owner's decision of 2026-12-19 ("archive older dates off-tree, keep index + hashes"; cut-off: the dates before B4 opened on 2026-12-08), the folders `2026-11-21` to `2026-12-07` (7,569 files, 175 MB) left the tree on 2026-12-21. Their rows stay in `index.csv`, with each file's SHA-256, so every reference in the documentation can still be checked. The one file of that period without a row is `2026-12-07/pm9500_standin_mach64_v7_desktop.png` (`7c42c27b13e93a6811666c9413b4005f5480d2979839d450c312add4030ca14f`).

To get the files back: they are in the repository's history up to commit `9b13919` (`git checkout 9b13919 -- screenshots/2026-12-05`, for example). The maintainer also keeps a verified off-tree copy (`Screenshots_2026-11-21_to_2026-12-07.tar.zst` with its file list and SHA-256 list), unpacked and checked against `index.csv` on 2026-12-21.

## Index

`index.csv` lists every screenshot: date, run folder, machine, CPU, RAM, the run's verdict, the
file path here, the original source path, and its SHA-256. Rebuild it whenever images are added.

The `cpu` column records the emulated CPU model, taken from the frozen harness's per-machine
mapping (`copland_stress_env.py`: `pmg3dt` → `750`; PDM machines `pm6100`/`pm7100`/`pm8100` →
`601`; `pm8500`/`pm9500` → `604`; everything else, including `pm7500`, defaults to `601`). Do
**not** take it from `copland_play`'s machine table: that table's `cpu` field is the DingusPPC
`--cpu` *flag* value, and it is `0` ("no `--cpu` flag") for `pmg3dt`/`pm7100` even though those
machines still run a 750/601. (2026-12-13: a `191234_play_pmg3dt` row was first written with
`601` copied from the `pm7500` convention; corrected to `750` before the first push.)

Notes on the initial import (2026-11-30, 414 images):

* `_seek_grab.png` in a run folder is the harness's working capture for closed-loop pointer
  seeking (the last grab of that run), kept because every capture taken is preserved.
* `2026-11-21/alpha_a2_v3_verification_bundle/` holds the three screenshots from the Alpha A2 v3
  verification bundle (`Alpha Files/Alpha OS Files/copland_a2_verification_bundle_v3.0/`); the
  date is the files' modification date and the machine is not recorded.
* `<HHMMSS>_manual_<machine>/piedmont_finder_menu.png` are the live B3 "Piedmont" Finder-menu
  verification grabs.
* Many images are byte-identical (for example the same desktop reached by several runs); they are
  kept per run so each run's set is complete.

## Automatic copying

Since 2026-11-30 every screenshot the harnesses capture is copied here as it is taken, and a row
is appended to `index.csv` ([`tools/screenshots/screenshot_archive.py`](../tools/screenshots/screenshot_archive.py)):

* `tests/b2s_stress_env/copland_stress_env.py`: each `snapshot()`, plus the run's final
  `_seek_grab.png` when the session closes (B2-S stress suites, the CST suite, F-series reruns);
* `tests/integration/copland_a2_harness.py` `save_frame_png()`, shared by the older integration
  and regression scripts (machine taken from the run name when it contains one, else `unknown`).

An identical image is never copied twice; a changed image with the same name gets a `_2`, `_3`
suffix. Set `COPLAND_NO_SCREENSHOT_ARCHIVE=1` to disable copying for a run. Copying puts the
files in this folder only; they reach GitHub with the next commit.

## Discord posting

Two GitHub Actions workflows post selected content to the project Discord server:

* [`discord-docs.yml`](../.github/workflows/discord-docs.yml) — on a push to `develop` that
  touches one of ten allowlisted documentation files (or on manual dispatch), one message per
  changed file: the file attached, plus updated time, revision, diff stat, touched sections and
  commit subjects (`tools/scripts/discord_post_docs.sh`).
* [`discord-screenshots.yml`](../.github/workflows/discord-screenshots.yml) — on a push to
  `develop` that adds rows to `index.csv` (or on manual dispatch with optional before/after
  inputs; with no inputs the dispatch posts `HEAD~1..HEAD`, the most recent commit), one
  message per new run: caption plus the machine-info proof image and the run's last screenshot
  (`tools/scripts/discord_post_screenshots.sh`).

Both read their webhook URL from a repository secret (`DISCORD_WEBHOOK_URL` and
`DISCORD_SC_URL`). The secrets exist only in GitHub Actions; they are never printed, committed,
or used from the development machine — nothing posts from here.

## Sources

* Harness captures are first written to `build/b2s_stress_env/runs/<run>/screenshots/` (not
  tracked; `build/` stays out of git).
* Evidence files (for example `documentation/testing/evidence/F23_candidate_2026-11-30.json`)
  refer to run directories by name; the same name is used here.

## Content note

Screenshots of the guest show Apple's pre-release Mac OS 8 ("Copland") software. Until this
folder was created, the project kept screenshots out of git as Apple-derived content (see the
`note` in the F-23 evidence file). On 2026-11-30 the owner directed that all screenshots taken so
far be committed here.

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
* Machine-info captures (About This Mac / machine-identity windows) are named
  `<NN>_machineinfo.png`. The name posts nothing by itself: Discord gets a picture only through
  a row in `discord_picks.csv`, and a machine-info window qualifies only when it shows **both**
  the amount of RAM and the exact machine (see [Discord posting](#discord-posting)).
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
  `develop` that adds rows to [`discord_picks.csv`](discord_picks.csv) (or on manual dispatch
  with optional before/after inputs; with no inputs the dispatch posts `HEAD~1..HEAD`, the most
  recent commit), one message per added row: **one** image and a two-line caption
  (`tools/scripts/discord_post_screenshots.sh`).

### Which screenshots go to Discord

The owner's rule (2026-12-22):

> From here on, only one screenshot per run is to be pushed, and *only* if it shows either
> software running (i.e. programs installers or installed programs) *or* system info that lists
> both the amount of RAM in the machine and the exact machine itself.

All screenshots still go into the repository and `index.csv`; the rule is about Discord only.

A file name cannot tell what a picture shows, so the workflow posts only from the approved list
`discord_picks.csv`. Whoever commits screenshots, person or agent, **looks at the picture** and
then adds at most one row for its run. A run without a row is never posted.

| Column | Content |
|---|---|
| `run` | the run, exactly as in `index.csv` |
| `file` | the image, exactly as in `index.csv` (path relative to `screenshots/`) |
| `kind` | `installer`, `program` or `machineinfo` |
| `shows` | a short plain sentence for the caption, for example `SimpleText 1.3 with a saved document`; no commas, no quotes, at most 120 characters |

For `machineinfo`, `shows` names the RAM the window lists as `<number> MB` and the machine (for
example `Power Mac 7500`, `Power Mac G3` or `Power Mac 7100/80`), and the run's `ram_mb` in
`index.csv` must not be empty. The two numbers need not be equal (on the `pm7100` they can
differ); the log prints both.

What does **not** qualify: a bare desktop or Finder, crash and debugger messages, our own test
tools (CST Runner, probes), and a machine-info window that lacks the RAM or the exact model.

Check the list before committing it (`make docs` does this too):

```sh
sh tools/scripts/discord_post_screenshots.sh --check
```

The check covers the rows' form and their match with `index.csv` and the image file. It cannot
see what a picture shows; that is the job of whoever adds the row. One bad new row stops the
workflow and nothing is posted. Editing the row of an already listed run does not post it again.
At most 20 posts are sent for one push; the log says how many were left out.

If the workflow fails on a bad row, correct the list, push, and then start the workflow by hand
with `before` set to the commit before the first failed push. The correcting push alone does not
post them, because their runs already had a row.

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

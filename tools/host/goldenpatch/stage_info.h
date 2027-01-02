/* stage_info.h — the ONE place that names the stage the project is in (B4 batch 21).
 *
 * Rule 23 (owner decision 2026-12-23): the Finder's milestone menu reads the codename of the current stage. This header
 * holds that codename and, beside it, the two other pieces of the build's name that the About This Macintosh window
 * shows ("Beta 4 Appalachia", "Batch 22"), so the menu and the window can never name different stages. goldenpatch
 * (its --finder-menu-title check, the About op, the log line "STAGE ...") and the Power Patcher (tools/power-patcher/
 * gp_core.c: the option it passes to goldenpatch, its log and its build report) both read these three constants.
 *
 * When the stage changes (Rule 23: "The Fix-Up Edition" after B4, "Dinocephalia" in GD1, ...) or a new batch is cut,
 * this file is the only one to edit; the host test test_goldenpatch_about_layout compares the text found in a
 * finished About window with these constants, so a number that was forgotten somewhere else fails there. */
#ifndef COPLAND_STAGE_INFO_H
#define COPLAND_STAGE_INFO_H

#define CH_STAGE_NAME "Appalachia" /* the codename; also the only --finder-menu-title goldenpatch accepts */
#define CH_STAGE_VERSION "Beta 4"  /* "Beta 4" in B4; the stage's own number */
#define CH_STAGE_BATCH "Batch 22"  /* the batch of the build, as the window shows it */

#endif /* COPLAND_STAGE_INFO_H */

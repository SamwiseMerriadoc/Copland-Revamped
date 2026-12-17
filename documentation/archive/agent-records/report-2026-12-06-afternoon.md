# Report — 6 December 2026 (afternoon, owner away)

**Outcome: the Beta B3 images are promoted and committed.** Every gate passed on both machines. The commit is local (`81e4cb4` on `feat/f22-b2s-ndrv-live`) and **has not been pushed**.

## What you asked for, and what happened

| Your instruction | Result |
| --- | --- |
| "Adopt the type-select fix if s38ts passes" | **Passed and adopted.** In the Open dialog, the file list now has keyboard focus when the dialog opens, and typing a name selects the file, as on System 7.5.5. ClarisWorks and MacDraw Pro documents reopen by typing their names (A-03). |
| "This includes running the CSTs" | **Full CST PASS on both machines**: every test (CST-01 to CST-15) passed, with 0 unexpected events. |
| "Promotion and commitment may both occur if the CSTs are passed fully" | **Promoted and committed** (not pushed). |

## The new B3 images

| Machine | File | Fingerprint (SHA-256) |
| --- | --- | --- |
| Power Mac 7500 | `copland_b3_piedmont_256mb_pm7500.img` | `af44b0207a9bda232cac9582b7457c69c154ca02f4bbcca06f48d54cda122f73` |
| Beige G3 | `copland_b3_piedmont_256mb_gossamer.img` | `aa14d2685202fc037632265b3ea9bd3b0f3995b1de9113226c9f6527e5172746` |

The previous images (`d9f05ca3…`, `6d8c77ce…`) are kept in `assets/disk-images/` as `*.pre_g3.img`.

Compared with the previous images, these add:
- the 68K compatibility fixes, including FBB-1 to FBB-6;
- the hardware information library for 68K programs (`GestaltHardware`);
- F-25 (the Beige G3 now boots at 256 MB);
- the project's rebuild of BlockStorageServer, the disk server (your decision this morning);
- the type-select fix.

They can be rebuilt byte for byte from the libraries stored in the repository (`config/pef/canonical/`).

## Evidence

| Check | Power Mac 7500 | Beige G3 |
| --- | --- | --- |
| Full CST (CST-01 to CST-15) | PASS, run `20261206_121521` | PASS, run `20261206_121714` |
| STRESS-07 (colour-depth torture) | SURVIVED, 0 faults (`20261206_121913`) | SURVIVED, 0 faults (`20261206_122147`) |
| All seven test programs (A-01), with the new disk server | Same as before the change | Same as before the change |
| ClarisWorks re-save | File correct (3,618 / 450 bytes) | File correct |
| Type-select (X-TS) and reopen by name (A-03) | PASS | not run (same code) |

## How the type-select problem was found

A trace of the focus calls showed what goes wrong when the Open dialog opens:
1. Dialogs marks the file list as focused before Navigation has finished setting the list up, so the list is never told.
2. When Navigation then asks for focus, Dialogs sees "already focused" and does nothing.

The fix changes one instruction in Dialogs so that a focus request always takes effect. Only programs that ask for focus explicitly are affected.

## Decisions I made under your permission

All are listed with reasons in `documentation/progress/delegated-decisions-2026-12-06.md` (rows 13–21). The main ones:
- I ran STRESS-07 as an extra check before promotion, as at the last promotion, and would have held the promotion if it had failed.
- The final images use the exact library files that were tested. The build stamps the time into each library, so a fresh build would differ in 4 bytes.
- `GestaltHardware.pef` is now tracked in the repository like the other two libraries. Without it, nobody else could reproduce the image fingerprints.
- I wrote the missing deep dives for FBB-1 to FBB-4 and brought the history, status and index up to date, as the AGENTS.md rules require.

## Things you should know

- **Not pushed.** The commit is only on this computer, waiting for you.
- **Windows guide not re-tested.** Part 9 now has the new build commands and fingerprints, but I did not re-run it in a clean Ubuntu container.
- **One mistake, fully repaired.** A script of mine briefly corrupted the Windows guide. I restored it from git and redid the edit; the final change is a small, checked diff.
- **Local only, not committed:** the emulator's function tracer now has an adjustable line limit (`COPLAND_FNTRACE_MAX`). This is in the local DingusPPC source.
- **Email:** this computer cannot send email, so this report is here, as a private page on claude.ai, and in a push notification.

## Still open (B3 is not closed)

- 68K compatibility is not finished. The remaining differences from System 7.5.5 are listed in the failure ledger, and the HyperCard differences are on hold by your decision.
- The question of whether the Blue Box can start only when a 68K program opens.
- Your decisions: whether to push `81e4cb4`, and when to merge the branch into `main`.

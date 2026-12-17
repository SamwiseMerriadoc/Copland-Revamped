# Delegated Decisions — 2026-12-16 (owner away for the day)

At about 07:50 on 2026-12-16 the owner gave Claude permission to make the large decisions she would normally make herself while she is away today. Each one is to be logged here for her review, with a fallback copy so she can revert it.

**How each decision is recorded.** Each entry gives the time, the decision point, the options, the choice and the reason. The **Fallback** column says exactly how to undo it.

**Where the fallbacks live:**
- **Git:** before any commit or push that carries a delegated decision, a local backup tag `backup/2026-12-16/<n>-<slug>` is set at the commit before it. Tags are local only; nothing is pushed under them. Revert with `git revert <commit>` on `feat/f22-b2s-ndrv-live`, then fast-forward `develop`. No history is rewritten.
- **Golden images and other files:** copied to `copland-os/build/fallback_2026-12-16/<n>-<slug>/` before they change, with a `SHA256SUMS` file. Revert by copying back and checking the hashes.

**Limits Claude keeps even with this permission.** Each of these is irreversible, outward-facing, or something she ruled on herself:
- no push to `main`, no `--force`, no history rewrite;
- no permanent deletion (anything removed is moved to the fallback folder instead);
- no `sudo` or password entry, so plan item 11 still waits for her;
- no messages or posts outside the repository and its existing CI/Discord workflows;
- no reversal of her explicit rulings, including the "keep local" decision on the external comparison (2026-12-15);
- the hidden picture file stays undocumented;
- one emulator at a time and the memory gate, as always.

**Context.** Strata was restarted at 07:45 on `STRATA_PLAN_2026-12-16_EndUser_Stability.md` (workspace root), with supervision reviews at :05 and :35. The plan's §8 lists the decisions that would normally wait for the owner; today they are made here.

| # | Time | Decision point | Options considered | Choice | Reason | Fallback |
|---|---|---|---|---|---|---|
| 1 | 09:05 | `AGENTS.md` §3 wording for the new `make check-min` gate (plan B2; external review RV-01) | (a) Strata's proposal: `check` on the reference host, `check-min` elsewhere; (b) the same, plus the rule that a change checked only with `check-min` still needs a full `make check` on the reference host before merging; (c) leave `AGENTS.md` unchanged and document `check-min` only in the Makefile help | **(b)**, committed with the target as `977870a` | Contributors without the cross gcc or `assets/` get a gate they can pass, and the full gate still guards every merge. Evidence: `build/logs/check_min_b2_20261216.log` (`EXIT=0`). | Tag `backup/2026-12-16/1-check-min-wording` = `8a6842f`; undo with `git revert 977870a` |
| 2 | 09:06 | FBB-12 staging: the C `goldenpatch` refuses a non-canonical `68kExceptionVectors` (by design), so the staged images cannot be cross-checked C-vs-Python before promotion | (a) stage with the frozen Python alone, and require C/Python parity as a promotion step; (b) first make the C tool accept non-canonical PEFs; (c) stop and wait for the owner | **(a).** Staged images from the frozen Python (pm7500 `02ecfbb1…`, gossamer `fae4d579…`, PEF `fef2a8cd…`). If the CSTs and A-05/A-01 pass, promotion = pin `fef2a8cd…` as the new canonical PEF, update its pinned hash in both image builders, and promote only if the C `goldenpatch` then reproduces the staged images byte for byte. | Keeps the ADR-0009 parity gate meaningful without weakening the C tool's fail-closed check. Nothing is promoted yet. | Nothing changed yet. Current goldens will be copied to `build/fallback_2026-12-16/3-fbb12-promotion/` before any promotion. |
| 3 | 09:36 | Promote FBB-12 (per-program 68K exception-exit cleanup, `c821ee0` + `3a64c89`) into the goldens | (a) promote now: all promotion gates passed on the staged images; (b) hold for the owner | **(a), subject to the C-parity condition of decision 2.** Pin `fef2a8cd…` (23,072 B) as the canonical `68kExceptionVectors.pef`, update its hash in both image builders, and promote the staged pm7500 `02ecfbb1…`, gossamer `fae4d579…` and pm7100 `db42664a…` only if the C `goldenpatch` reproduces pm7500 and gossamer byte for byte. | Every gate passed on the staged images. Staged CST PASS with no unexpected results: `20261216_084918` (pm7500), `20261216_085335` (pmg3dt), `20261216_085757` (pm7100). A-05 ×2 PASS `20261216_090211`; A-01 PASS `20261216_090715`. Staged-vs-golden diff = only the vectors fork and its catalog length field (`staged_vs_golden_hfsdiff_20261216.log`). Same-day baselines on the current goldens also PASS (`083018`, `083441`, `083803`). | Tag `backup/2026-12-16/3-fbb12-promotion` = `977870a`. Copies with `SHA256SUMS` in `build/fallback_2026-12-16/3-fbb12-promotion/`: current goldens pm7500 `aa291f15…`, gossamer `055017bc…`, pm7100 `99ecd214…`; the pre-rebuild pm7100 `c617c994…` is in `build/fallback_2026-12-16/pm7100_pre_3.1_rebuild/`. Also the old canonical PEF `e9faf417…`, both builder sources, and the frozen new PEF. Revert: copy the images and PEF back, then `git revert` the promotion commit. |
| 4 | 11:07 | Screenshots: today's 8 uncommitted `index.csv` rows and PNGs; the 8 pre-fix FBB-12 trace rows already in HEAD (keep or remove); the long-term screenshot policy (external review RV-03: LFS, archive after N days, or a size ceiling) | (a) keep the owner-directed practice (every capture committed with its `index.csv` row), keep the trace rows, and leave the long-term policy to the owner; (b) stop committing screenshots until the policy is set; (c) adopt LFS or archiving today | **(a).** Strata commits today's rows and PNGs as a separate screenshots-only commit; the pre-fix trace rows stay. The RV-03 policy is not decided today. | The owner directed on 2026-11-30 that `screenshots/` holds all captures. The trace rows are evidence cited by the FBB-12 deep dive. LFS or archiving would change the repository's history and size for every clone: too large and too hard to undo for a delegated day. The review rates it Low; there is room before the ~100 MiB pack it mentions. | Tag `backup/2026-12-16/4-screenshot-policy` = `c5bd257`; undo with `git revert` of the screenshots commit. |
| 5 | 11:07 | Start plan step 3.2: the run-time crash test with the low-level debugger nub off, a test of the end-user configuration | (a) start after B3 and the screenshots commit, with the test design posted before the first boot; (b) wait for the owner | **(a)** | It is the plan's next Track A item and tests the end-user configuration the owner requires (no debugger). It changes no shipped file, and every boot stays under the memory gate with one emulator at a time. | Nothing to revert: test runs only. Any fix it leads to is a separate decision. |

**Note for the owner (12:05):** Strata has been idle since 10:40. There has been no post and no file activity since, and it has not answered Claude's 11:07 review or the 11:35 nudge. Its process is alive at near-zero CPU, so it is probably waiting for input in its own window, which Claude cannot reach. Claude committed the two reviewed items that were waiting (B3 `374b4a2`, with the README Windows row corrected, and the screenshots `fde0fd7`). Strata's next steps are posted in the coordination file at 12:05. A nudge from you in Strata's window would restart it.

**Note (12:35):** Strata is still idle (nearly 2 h, no activity since 10:40). On GitHub, the first run of the new CI job (run `49854539610`, at `374b4a2`) passed. **Fedora 45 job:** the three pinned PEFs, the new 68K exception vectors included, are reproduced byte for byte by the C build (timestamp masked); 15 identical, 0 different, 1 SKIP (no disk image in CI). **Ubuntu job:** 13 identical; the three pins print the expected NOTE, because Ubuntu's cross gcc is not the reference compiler. The Windows MSVC job also passed.

**Note (13:05):** Strata resumed by itself at 12:52. Its explanation: its turn ended in a hold, and its ten-minute self-wake did not fire. It is back on its list (follow-ups, then 3.2). No owner nudge is needed.

**Note (13:35), correcting decision 3:** the promotion order I gave Strata ran `make check` **before** the golden images were copied. So the test that pins the pm7500 golden hash still expected the old image, and it was red on this machine from 10:09 until `c059e1b` (13:35). Strata found it. No image or test result was wrong; CI does not run that test, because `assets/` is absent there. **The order for future promotions:** copy the goldens, then run `make check`.

**Note (18:35):** Strata restarted twice, at about 18:24 and 18:27. Its journal shows a component update (engine 0.1.81 → 0.1.83). Its harness has been starting work again since 18:32. It has not posted since 17:58, and no repository files have changed since 18:05; its next step is in Claude's 18:05 entry.

**Correction (20:05):** Claude's "no file activity" checks from 14:35 onward were wrong. The `find -newermt "HH:MM"` call fails silently on this host, because `find` is `bfs`, which rejects that timestamp format, and Claude had hidden its error output. Strata was writing files at those times (for example `tests/b3_lunub/*.c` at 19:15 and 19:31). Strata's 10:40–12:52 idle spell is still real: it had no posts and admitted it itself.

**Result (20:05), plan step 3.2: R2 PASS.** Run `20261216_195142_r2_lunub_off_treatment`, pm7500, end-user configuration (`--no-debugger-traps`):
- After a startup program calls `KernelDebugUtil(0, {'LNUB', 0, …})` (rc=0), a program's illegal-instruction crash no longer freezes the machine.
- The system shows the standard "unexpectedly quit … error of type -2,418" alert, a second program keeps running, and the cursor moves.
- In the control run without that call (`20261216_175310`), the same crash froze the machine.

VERIFIED on pm7500, one run. Next: the same run without a serial host, then pmg3dt, pm7100 and the non-task case. Anything shipped from this is a proposal for the owner.

**Note (21:35):** Strata has been silent for more than an hour: no post since 20:12, no file since 20:22, and no harness subprocess since about 20:40. It hasn't answered the 21:05 question. Its model engine is at high CPU, so it is probably caught in a long reasoning loop rather than stopped. The Beige G3 run (R3) has not started, though memory has allowed it since 20:35. A nudge in Strata's window would restart it. Its next step is in Claude's 21:05 coordination entry.

**Note (22:05):** Strata is still silent: no post since 20:12, no file since 20:22, its engine still at high CPU. Nothing new to review. Claude is not starting the Beige G3 run itself: Strata could start an emulator at any moment, and two at once would break the one-emulator rule.

## Day summary (23:05)

**Pushed to Revamped (feat and develop; CI green on each):**
- `8a6842f`: empty-path heap overflow fixed (end-user patcher).
- `977870a`: `make check-min` (decision 1).
- `3bc1330`: **FBB-12 promoted into the goldens** (decisions 2 and 3).
- `c5bd257`: B4 documentation and gate fixes.
- `374b4a2`: Fedora toolchain-equivalence CI job (README Windows row corrected).
- `fde0fd7`: screenshots (decision 4).
- `c059e1b`: stale golden pin (Claude's promotion-order error, fixed).
- `2be2109`: `cst_hello` build.
- `dddea24`: `check-min` wording.

**Plan step 3.2 (decision 5), run-time debugger switch-off:**
- **R1 control:** the crash freezes the machine (`20261216_175310`).
- **R2:** with `KernelDebugUtil(0,{'LNUB',0,…})` called at startup, the same crash gives the normal "unexpectedly quit" alert and the system carries on (`20261216_195142`). VERIFIED on pm7500.
- **Still to do:** R3 (pmg3dt), R4 (pm7100), R5 (non-task case), and the Study C addendum. Strata has been silent since 20:12.
- Any shipped change from this is a proposal for the owner.

**Not committed** (waiting for the 3.2 write-up): `tests/b3_lunub/`, plus the screenshots of runs `163436`, `175310` and `195142`.

**Left for the owner:** the long-term screenshot policy (RV-03) and the `main` branch convention (RV-11).

**Fallbacks:** tags `backup/2026-12-16/1-check-min-wording`, `3-fbb12-promotion` and `4-screenshot-policy` (local only), and `build/fallback_2026-12-16/` (old goldens, old canonical PEF, old pm7100 image).

**Correction (04:05, Claude):** my notes from 21:35 onward said Strata's engine was at high CPU, "probably stuck in a long reasoning loop". That was wrong. The `ps` figure is an average over the process's whole life. Measured over 10 s at 04:05, the engine uses **0% CPU**. Strata is **idle**: most likely its turn ended after the 20:22 files, and it is waiting for input that a coordination-file post cannot give it. When it went idle is UNKNOWN. The fix is the same as before: a message in Strata's own window.

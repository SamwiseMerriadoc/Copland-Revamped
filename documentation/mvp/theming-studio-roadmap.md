# Theming Studio — mini-roadmap to the full version

**Status:** 2026-12-25. Stages TM-0 and TM-1 are built (owner: TM-1 belongs to Beta B4). They ran on emulated machines and are on the disks from B4 batch 20. The owner approved the window and its texts, and the program's place, "Mac OS 8 Applications", on 2026-12-25; batch 20 installed it there. TM-2 (Beta B4) is built and passed on the three emulated machines on 2026-12-25 and 26; it is on no published disk yet. The owner approved its menu items and messages on 2026-12-25. TM-3 to TM-5 belong to GD3 (owner, 2026-12-25) and are not built.

**Goal:** a program inside Copland with which anyone can make a theme of their own, from a new color to new window shapes, without a resource editor and without being able to leave the Mac unusable.

## Where it stands: TM-0 and TM-1, recoloring (built)

- **What it does:** starts from any theme in the Themes folder and recolors it: windows and highlights together, or windows, highlights and text apart. Eight colors, one from Apple's color picker, or the theme's original color; three strengths. The preview can show 256 colors. The result is saved as a new theme; the program never overwrites a file.
- **How a theme is used:** the "Appearance" control panel lists it; it takes effect at the next start.
- **Our control panels follow the theme:** all 14 panel programs take their background and controls from the theme (look approved by the owner, 2026-12-24).

**Results (`VERIFIED`, 2026-12-24 22:53 to 2026-12-25 00:19):** on the batch 18 images with the F-75 repair and the new panel programs, in the emulator, on `pm7500`, `pmg3dt` and `pm7100`. All seven tests ended well on each machine.

| Test | `pm7500` | `pmg3dt` | `pm7100` |
|---|---|---|---|
| Three colors: windows, highlights and text apart | `20261224_225309` | `20261224_231634` | `20261224_230656` |
| Back to the original color | `20261224_225705` | `20261224_232028` | `20261224_233045` |
| Preview in 256 colors | `20261224_230115` | `20261224_232435` | `20261224_233447` |
| Text color refused for "Z Theme" | `20261224_230427` | `20261224_232738` | `20261224_234601` |
| A color from Apple's color picker | `20261224_230757` | `20261224_233748` | `20261225_000124` |
| The new theme chosen in "Appearance" | `20261224_231132` | `20261224_234121` | `20261225_001329` |
| Start with the chosen theme | `20261224_232017` | `20261224_234419` | `20261225_001623` |

After each of the first six, the disk was checked: Apple's two themes are unchanged, no temporary file is left, and `hfscheck` finds 0 problems. A theme whose colors are known equals the host tool's, byte for byte in the resource fork; the picked color is not known in advance, so there only the places that changed were checked.

**Not tried:** real hardware; themes other than Apple's two and those made from them.

**Limits:**

- "Z Theme" cannot take a text color; the program says so. Its color table has no free place for one.
- At 256 colors, several grays share one tint, because the screen has only so many colors.
- In millions of colors, some colors are a little off the chosen one, because they are picked so that they also work at 256.
- Opening Apple's color picker causes one harmless debug message (`DialogItems.c`, line 170).
- **Needs the F-75 repair:** without it, some copied or home-made themes stop the Power Mac 7500 at a gray screen ([F-75](../failures/F-75_component-table-moved.md)). Theming Studio must not be published before that repair.

## TM-2: safety and sharing (built, on no published disk yet)

- **A theme is checked before it is used** (`theme_check.h`): Theming Studio and "Appearance" refuse a damaged one with a reason, and Theming Studio checks a new theme before it gets its name. "Default Theme" can always be chosen in "Appearance", without a check. What the check cannot judge, because its meaning is not known, is listed at the top of that file.
- **Sharing:** "Save for Sharing…" writes a text file of at most 1 KB with only the user's choices (`theme_recipe.h`), no picture or table of Apple's. "Open Shared Theme…" fills the window from it. If the other Mac's base theme is missing or damaged, nothing changes; if it is another version, the choices are taken and a line says so.
- **Way back to "Default Theme":** a chosen theme is on trial at its first start. If that start is not confirmed, the next one takes "Default Theme" until the user chooses again. The count is the first long word of the start-up alias; `goldenpatch` operation `appearance_startup_trial` (12 words in AppearanceBundle) does the counting.
- **What confirms a start:** the same Finder answers two pings, the second reply at least 10 seconds after the first (`finder_watch.h`; on the host every answer time up to 125 s is enough). At Shut Down and Restart one answer is enough.
- **"Revamped Copper"** (owner, 2026-12-25): a third theme in the Themes folder, windows and highlights in Copper at medium strength. `revamped_copper_install` makes it from the disk's own "Default Theme"; the repository holds no byte of it. It is offered, not chosen.

**The first version of the way back was wrong.** It confirmed a theme when a Finder was in the list of programs. With a theme that makes the Finder crash on its first drawing, the Finder is started again every few seconds and is in that list nearly all the time, so the theme was confirmed on a gray screen, on all three machines (runs `20261225_231608`, `20261225_231633`, `20261225_231839`).

**Results (`VERIFIED` in the emulator, 2026-12-25 23:35 to 2026-12-26 00:22):** batch 20 disks with the TM-2 programs. The count was read from the disk; the desktop was judged by the menu bar and the Finder's crashes.

| Test | `pm7500` | `pmg3dt` | `pm7100` |
|---|---|---|---|
| Theme that crashes the Finder: not confirmed | `20261225_233505` | `20261225_233530` | `20261225_233555` |
| The next start: "Default Theme", desktop | `20261225_234026` | `20261225_234050` | `20261225_234109` |
| Start that hangs (test patch), then "Default Theme" | `20261225_234938` | `20261225_234955` | `20261225_234955` |
| Theme the loader refuses: "Default Theme" at once | `20261225_234505` | `20261225_234526` | `20261225_234535` |
| "Revamped Copper" chosen by a click, next start | `20261226_000742` | `20261226_000842` | `20261226_001232` |
| Shut Down while the theme is on trial: off after 2 to 3 s | `20261226_001139` | `20261226_001239` | `20261226_001623` |
| The same, only the Shut Down Helper could confirm (test patch) | `20261226_001220` | `20261226_001308` | `20261226_001654` |
| Sharing, the messages, a damaged theme refused | `20261225_143909` | `20261225_232436` | `20261225_232738` |

- Three rows need a note. The driver called the "Revamped Copper" runs failed because it began to watch the count too late; a further start with the same choice, watched from the beginning, showed the count going to 1 and back to 0. It also called the runs of the row "only the Shut Down Helper could confirm" failed, because it expected a file that is written later than those runs lasted; the count went from 1 to 0, which is what they test. The sharing run on `pm7500` used an earlier build, which still refused a base of another version.
- **Not tried:** real hardware; the messages "The file could not be written.", "There is not enough memory." and "The theme could not be read.".

**Limits:**

- Switching the Mac off during the first start of a theme counts as a failed start; the theme must then be chosen again.
- A restart through the Shutdown Manager (`ShutDwnStart`, `ShutDwnPower`) confirms nothing by itself.
- A Finder that is held by a dialog of its own for more than three minutes leaves a good theme unconfirmed.
- A theme that lets the Finder run but draws badly is confirmed; the user can choose another one in "Appearance".

## What a theme consists of

A theme is a file of type `thme` with resources only, no code. Both themes of D11E4 have about 370.

| Part | Resource | Known today |
|---|---|---|
| Colors | `clut`, tables in `ppat` | Fully; TM-0 changes them |
| Patterns | `ppat` | The format is QuickDraw's own |
| Named patterns and colors | `plut`, `clr#` | 36 patterns and 37 colors, named in Apple's `Appearance.h` |
| Small pictures (buttons, arrows, boxes) | `pxm#` | Sizes explained for 180 of 192; the other 12 hold extra data |
| Frames | `frme` | Rings from outside to inside; fields partly known |
| Window and menu layouts | `layo` | Structure known for all 56 (points, then drawing elements); the meaning of many fields is open |
| Options, movements, table of parts | `cltn`, `trns`, `trak`, `tdat` | Purpose known, fields partly |

## The stages

TM-3 to TM-5 are not started. Each stage is usable on its own and ends with a run on all current builds. Size is compared with TM-0, the first recoloring version.

| Stage | What the user gets | What it takes | Size |
|---|---|---|---|
| **TM-2: safety and sharing** (built) | A theme that is damaged or unreadable is refused with a reason; a way back to Default Theme at start-up; small files for sharing that hold only the changes | A complete theme checker; damaged test themes on real starts; a "recipe" format | About the same |
| **TM-3: patterns and pictures** | Own patterns and own buttons, arrows and boxes, drawn in the program or pasted | A picture editor with every state of a part side by side; the 12 unexplained pictures | About three times |
| **TM-4: frames** | Own shapes for push buttons, pop-up menus and groups | The rest of the `frme` format; a ring editor | About twice |
| **TM-5: windows and menus** | Own title bars, borders and menus | The meaning of the `layo` fields, one by one on a running Copland; a visual editor; resizing and hit areas tested | The largest, about five times; the least certain |

**Order:** TM-2 comes before pictures and shapes, because those are the first changes that can make a theme unusable.

## Owner's decisions

| # | Question | Answer |
|---|---|---|
| 1 | Where do the stages belong? | Decided 2026-12-25: TM-1 and TM-2 in B4, TM-3 to TM-5 in GD3 "Pelycosauria" |
| 2 | The program's name | Decided 2026-12-24: "Theming Studio" |
| 3 | How are themes shared? | Decided 2026-12-25: as small files that hold only the user's choices, so that Apple's pictures are not passed on |
| 4 | Import of Kaleidoscope schemes or Mac OS 8.5 themes | Decided 2026-12-25: no import; the work goes into Theming Studio's own features |
| 5 | The window and its texts; whether the program is installed, and where | Decided 2026-12-25: approved as shown; in "Mac OS 8 Applications" on every disk from batch 20 on |

| 6 | The menu items and messages of TM-2 | Decided 2026-12-25: approved as shown |
| 7 | A theme of our own on the disks | Decided 2026-12-25: "Revamped Copper", offered but not chosen |

The help texts are written by a person, as decided on 2026-12-23; until then the program has none.

## Risks

- **Window layouts (TM-5).** Nothing on them was published that we know of. If some fields stay unexplained, TM-5 offers changed copies of Apple's layouts instead of free ones.
- **A bad theme.** Copland's own code returns to "Default Theme" if the chosen one cannot be loaded at start (seen live, 2026-12-25). A theme that loads and then stops the start is caught by the way back of TM-2; one that only draws badly is not.
- **Old programs** that draw their own windows and buttons do not follow any theme.

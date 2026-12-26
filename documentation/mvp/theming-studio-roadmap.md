# Theming Studio — mini-roadmap to the full version

**Status:** 2026-12-25. Stages TM-0 and TM-1 are built (owner: TM-1 belongs to Beta B4). They ran on emulated machines and are on the disks from B4 batch 20. The owner approved the window and its texts, and the program's place, "Mac OS 8 Applications", on 2026-12-25; batch 20 installed it there. TM-2 belongs to B4 and TM-3 to TM-5 to GD3 (owner, 2026-12-25); none of them is built.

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

These stages are not started. Each is usable on its own and ends with a run on all current builds. Size is compared with TM-0, the first recoloring version.

| Stage | What the user gets | What it takes | Size |
|---|---|---|---|
| **TM-2: safety and sharing** | A theme that is damaged or unreadable is refused with a reason; a way back to Default Theme at start-up; small files for sharing that hold only the changes | A complete theme checker; damaged test themes on real starts; a "recipe" format | About the same |
| **TM-3: patterns and pictures** | Own patterns and own buttons, arrows and boxes, drawn in the program or pasted | A picture editor with every state of a part side by side; the 12 unexplained pictures | About three times |
| **TM-4: frames** | Own shapes for push buttons, pop-up menus and groups | The rest of the `frme` format; a ring editor | About twice |
| **TM-5: windows and menus** | Own title bars, borders and menus | The meaning of the `layo` fields, one by one on a running Copland; a visual editor; resizing and hit areas tested | The largest, about five times; the least certain |

**Order:** TM-2 comes before pictures and shapes, because those are the first changes that can make a theme unusable.

## Owner's decisions

| # | Question | Answer |
|---|---|---|
| 1 | Where do the stages belong? | Decided 2026-12-25: TM-1 and TM-2 in B4, TM-3 to TM-5 in GD3 "Charlotte" |
| 2 | The program's name | Decided 2026-12-24: "Theming Studio" |
| 3 | How are themes shared? | Open. Recommended: as recipes that hold only the user's changes, so that Apple's pictures are not passed on |
| 4 | Import of Kaleidoscope schemes or Mac OS 8.5 themes | Decided 2026-12-25: no import; the work goes into Theming Studio's own features |
| 5 | The window and its texts; whether the program is installed, and where | Decided 2026-12-25: approved as shown; in "Mac OS 8 Applications" on every disk from batch 20 on |

The help texts are written by a person, as decided on 2026-12-23; until then the program has none.

## Risks

- **Window layouts (TM-5).** Nothing on them was published that we know of. If some fields stay unexplained, TM-5 offers changed copies of Apple's layouts instead of free ones.
- **A bad theme.** Copland's own code returns to "Default Theme" if the chosen one cannot be loaded at start (read in the code, not tried). A theme that loads but draws wrongly is not caught; that is what the way back in TM-2 is for.
- **Old programs** that draw their own windows and buttons do not follow any theme.

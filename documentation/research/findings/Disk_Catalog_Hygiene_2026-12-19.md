# Disk-Catalog Hygiene: Start-Block Fields and the `CatalogMoveRename` Lead (2026-12-19)

| Field | Value |
| --- | --- |
| Status | **Lead classified.** The 12-01 `CatalogMoveRename` messages came from Finder renames in a run where HyperCard was not running; they did not recur on today's golden with the same keystrokes, so their link to the start-block fields is not supported. Separately, the start-block fields are the **only** thing Apple's `fsck_hfs` finds wrong with our goldens, and hfsutils is what writes them. A copy with them cleared booted and behaved the same (one pm7500 run). An image-builder step that clears them is proposed to the owner. |
| Author | Claude |
| Asked by | End-user stability plan (2026-12-16) §3.7; B4 list row 4.6 |
| Images | `copland_b3_piedmont_256mb_pm7500.img` (SHA-256 prefix `02ecfbb1`, read only; every test used a scratch copy) |

## 1. What the fields are

An HFS catalog file record carries two 16-bit "start block" fields, `filStBlk` (record offset 24) and `filRStBlk` (offset 34). Apple's file systems do not use them; the real locations are the extent records. Our goldens have them nonzero in **487 of 648** file records (counted again today with a scratch reader whose count matches the 12-15 figure exactly).

## 2. Who writes them (`VERIFIED`)

- The template test of 12-19 put two programs on a scratch disk with hfsutils' `hcopy`. In both, each field equals the first extent of its fork (Example Panel: data 29348, resource 29350; Example Helper: 29351, 29352). So **libhfs writes the fork's start block into these fields.**
- Every file Copland itself created on that disk (two swap-file generations, logs, preferences, a folder's files) has zeros in both fields.
- In the golden, 484 of the 487 nonzero values match no current extent: they are stale, left from earlier builds of the image lineage.

## 3. What `fsck_hfs` says (`VERIFIED`)

`fsck.hfs -n -f` (hfsplus-tools 540.1, read-only) on the HFS partition cut out of a scratch copy (`dd skip=128 count=524160`; hfsutils' `hfsck` cannot read these images):

| Disk | Result |
| --- | --- |
| Golden (copy) | "found corrupt": 487 × "Reserved fields in the catalog record have incorrect data", nothing else; bitmap and hierarchy clean |
| The same copy with the 487 records' fields set to zero (1,839 bytes changed) | **"appears to be OK"** |
| Template disk after two boots, each ended by stopping the emulator (SIGTERM, then SIGKILL) | 489 of the same complaint (the 487 plus the two `hcopy` files), nothing else |

So the goldens are otherwise consistent, and the fields are the whole of what a standard checker objects to.

## 4. The `CatalogMoveRename` lead

- The message ("CatalogMoveRename: invalid catalog entry!", two distinct `0x0451` asserts, each logged twice) appears in **one** of 27 per-boot A-03 runs: `20261201_231033_cmp_20261201_230222_A-03_copland_pm7500`, the HyperCard boot.
- In that boot HyperCard was not running (the FBB-5 "no menus" defect, fixed 12-04). Its screenshot shows the message-box keystrokes going to the Finder: files in the HyperCard folder were renamed to the typed lines ("doMenu New Fi…", "go home"), and a rename field holding "put card field 1" is still open.
- The five later HyperCard boots (12-05 to 12-08) ran the same steps with HyperCard in front: no renames, no message.
- **Replay on today's golden** (run `20261219_172343_cat_orig_pm7500`): the same keystrokes sent to a Finder window renamed "Mac OS Folder" to "put card field 1" and "Mac OS 8 Applications" to `doMenu "New Field"` and made a "go home" alias. **No `CatalogMoveRename` message.** (This run booted the image through a leftover copy because of a path error in the script; its content was a plain copy of the golden. A clean rerun is listed in §5.)
- **Classification:** the messages followed Finder renames in an older image; they do not reproduce on today's golden, and the start-block fields were present both when they appeared and when they did not. A link between the fields and the message is **not supported** (closest class: `DISPROVEN` for today's images; the 12-01 cause itself stays `UNKNOWN`).

## 5. Proposal for the owner

Add one step to the image builders (and the Golden Patcher's image path) that clears `filStBlk` and `filRStBlk` in every catalog file record after the last hfsutils write. It makes our images pass Apple's own checker, so a user who runs Disk First Aid or `fsck_hfs` on one is not told it is damaged. A first check that clearing them changes nothing Copland does (pm7500, same keystroke replay as §4):

| Run (`build/ppc_testers_20261218/drive_runs/`) | Disk | Result |
| --- | --- | --- |
| `20261219_174621_cat_zeroed2_pm7500` | Golden copy with the 487 records' fields cleared | Boots to the desktop; the same renames and alias as on the golden; **no nub events at all** |
| `20261219_175019_cat_orig2_pm7500` | Golden copy (clean rerun of §4's replay) | The same; no nub events |

This is one boot each on one machine. Before the step goes into the builders it would need the usual gate: a full CST on all current builds from images built with it, and a promotion, with the owner's approval.

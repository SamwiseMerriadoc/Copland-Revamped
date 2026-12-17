# Copland D11E4 — Disk-Image Lineage from the Original Release, and Feasibility of an End-User Image Patcher (Fedora)

**Document ID:** `COPLAND-D11E4-LINEAGE-REPORT`  
**Date:** 2026-12-01  
**Target Platform:** Fedora Linux (x86_64) host. The images it describes boot on DingusPPC `pm7500` (Power Mac 7500, OF 1.0.5) and `pmg3dt` (Beige G3, OF 2.0f1).  
**Operating System:** Apple Mac OS Copland D11E4 (Debug), from the original `Copland D11E4.sit` through Alpha `copland_standalone_v3.img`, Beta B2 `copland_b2_outer_banks.img` and Beta B3 "Piedmont".  
**Status:** **Lineage RECONSTRUCTED (`VERIFIED` at file level)**: every step from the original release archive to the B3 images can now be accounted for. **Patcher: FEASIBLE, not started**: this is an assessment only, and no code has been written.

---

## 1. Executive Summary

**Question.** Could one program take the original D11E4 release files and produce a bootable disk image at the latest version in the project repository? It would run on Fedora and come with the patched DingusPPC.

**Problem.** The project never recorded how its first disk image, `copland.img` (SHA-256 `29fb5f26…`), was made from the release archive. That image is no longer in the workspace. The owner confirmed on 2026-12-01 that the workspace documentation is the only surviving record.

**Finding.** The lineage was rebuilt from the bytes themselves. The original archive was compared file by file with the earliest image still present (`copland_standalone_v3.img`, `7ddfb3d1…`) and with the B2 image (`copland_b2_outer_banks.img`, `04057473…`). Result: **there are no hidden steps.**

1. **Unpacking is reproducible.** `unar` turns `Copland D11E4.sit` (`db93f9bb…`) into output byte-identical to the workspace's extracted copy (`VERIFIED`).
2. **The first image is a plain copy of the release's system folder.** The HFS volume's root is the archive's `Mac OS 8 D11E4 (Debug)` folder, copied verbatim.
   - Apple's Installer was not run, and no System 7.5.x is on the volume.
   - All 484 traceable files match the archive in data fork, resource-fork content and type/creator.
   - The only differences are:
     - the Alpha patches P1 and P3;
     - zero padding on 35 resource forks;
     - four names whose `™` is stored as UTF-8 bytes;
     - files the OS created itself at first boot (`VERIFIED`, corrected 2026-12-01).
3. **The boot partition comes from the release.** The `Apple_MacOSPrep` contents are the `'2ldr'` ID 1 "SecondaryLoader" resource of `Mac OS Loader`, copied verbatim. The HFS boot blocks are that file's `'boot'` ID 1 resource with 16 bytes cleared (`VERIFIED`).
4. **B2 differs from Alpha v3 in one place only:** the Finder's resource fork, i.e. the menu-title rename. The partition map, boot partition, boot blocks and volume header are byte-identical (`VERIFIED`).
5. **B2 to B3** was already fully scripted and gives byte-identical output (`VERIFIED`, F-24 report).

**Feasibility.** An end-user patcher for Fedora is **feasible, at an estimated 1–2 weeks** of focused work. The one substantial new component is a builder for the partition map and HFS volume. Everything after it reuses existing, verified tools.

---

## 2. Owner Decisions Recorded (2026-12-01)

| # | Decision | Effect on this design |
| --- | --- | --- |
| D-1 | The GitHub repository will be **public** by the time the patcher is released. | No repository access is needed. The patcher can fetch tagged releases anonymously. Apple-owned inputs (release archive, ROMs) must still come from the user, and the repository must never contain them. |
| D-2 | The golden-image patcher should **drop the "B2S" name** (`tools/image-analysis/b2s_golden_patcher.py`). | Recorded here; the rename itself has **not been done**. The new name is the owner's to choose. The rename also touches the Windows setup guide, the `copland-stress-run` skill, the Python Code Register and any scripts that call the patcher by path. It should be one commit. |
| D-3 | The patcher's output is meant for **general-purpose end-user testing**. It is **not expected to pass the CST suite**, and it is **not how the Golden Master will be distributed**. | Acceptance criteria are boot and file-level checks, not CST verdicts (§6.3). The output must be clearly labelled as an end-user build, never as a golden image. |

---

## 3. Evidence Base

| Item | Location (workspace) | Size (B) | SHA-256 |
| --- | --- | --- | --- |
| Original release archive | `Apple Mac OS 8.0 (''Copland'' 8.0.D11E4)/Copland D11E4.sit` | 25,687,645 | `db93f9bbdf4c68ca870244076cdb51f03d0d246545b7b5022dda4b5d35587ce3` |
| Extracted release (AppleDouble `.rsrc` sidecars) | `Apple Mac OS 8.0 (''Copland'' 8.0.D11E4)/Copland D11E4/` | — | identical to fresh `unar` output (§4.1) |
| Pre-Alpha baseline `copland.img` | **not present** (hash recorded in Pre-Alpha status v2.0–v5.5) | 125,889,536 | `29fb5f26533f6cfa9d0a7505ec6ccea5d1cfca3c724bf5bd52cfa4d6b8aa0d69` |
| Alpha v3 image | `Pre-Alpha Files/copland_standalone_v3.img/copland_standalone_v3.img` (also `ZIPs/copland_standalone_v3.img.zip`) | 125,894,656 | `7ddfb3d18d74cc8d37327750f03a723bca29a80914bb87d063d75168d2bad291` |
| Pre-Alpha component manifest (694 catalog entries of v3) | `Pre-Alpha Files/copland_d11e4_component_manifest.json` | 357,741 | `3baf50cf8df64078529974770fa3e15f2807468add594a48922655086eb3a18c` |
| Beta B2 image | `Beta Files/Beta OS Files/copland_b2_outer_banks.img` (identical copy in the Master Archive) | 125,894,656 | `0405747399943ade7c786b0933dc106cef3345d274137726bd6432c93cef4c78` |
| B3 image, `pm7500` | `copland-os/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img` | — | `d9f05ca3fd2b30d123be6caf3c03f4eb3845f58acb1d9da1d405415a2a6a1d6f` |
| B3 image, `pmg3dt` | `copland-os/assets/disk-images/copland_b3_piedmont_256mb_gossamer.img` | — | `6d8c77ce5253765e25b61517a5d78dadeeac8b74917d23147d290359e7d4cdb4` |

Tools used: `unar`/`lsar` 1.10.8 (Fedora package `unar-1.10.8-17.fc45`). The HFS parsing functions `parse_hfs_volume`, `read_fork` and `_parse_catalog_raw` from `tools/image-analysis/b2s_golden_patcher.py`. Short Python scripts that parse AppleDouble, the resource map, the partition map and the MDB (Appendix A).

---

## 4. Findings

### 4.1 Unpacking the release archive — `VERIFIED`

`unar -k visible -o <empty dir> "Copland D11E4.sit"` writes 931 files: data forks plus AppleDouble `.rsrc` sidecars carrying resource forks and Finder info. `diff -r` against the workspace's extracted copy shows **no differences**, so the patcher can reproduce the extraction the project has always used. `lsar` lists 978 archive entries.

### 4.2 Segment A: release → Alpha v3 image

**4.2.1 File set — `VERIFIED`.** Each of v3's catalog entries (from the component manifest) was mapped to the path under `MacOS8_D11E4_ Folder/Mac OS 8 Runtime SW/Mac OS 8 D11E4 (Debug)/` with the same name.

| Category (v3 has 645 files, 49 directories) | Count |
| --- | --- |
| Runtime files tagged `[R]` (148 `VM Files` swap stores + 1 preference) | 149 |
| Non-runtime files at the **same relative path** as in the release `(Debug)` folder | 480 |
| Same file, but the on-disk name stores `™` as its UTF-8 bytes read as Mac Roman (`QuickDraw‚Ñ¢ 3D`, `… 3D RAVE`, `… 3D Viewer`, `SOMobjects‚Ñ¢ for Copland`). This is a property of the image itself, not a manifest error (corrected 2026-12-01) | 4 |
| Present only on the image (§4.2.3) | 12 |

So **484 image files trace directly to the archive**. The image root is the `(Debug)` folder: `Mac OS Folder`, `Mac OS 8 Applications`, `Stationery` and the rest. These release items were **not** copied: `Installer`, `Install Mac OS` (Installer script), `Optional Pieces/*`, `PowerSurge NVRAM Fixer`, the release notes and install instructions, `Drive Setup`, and `Power Mac Debugger 2.1d13`.

Apple's documented install procedure was not used. *How to Install Mac OS 8 (D11E4)* (rev. 6/13/96) says to install System 7.5.x first and then run the Installer script. The image has no 7.5.x System Folder.

**4.2.2 Fork contents — `VERIFIED`.**
- **Data forks:** of 435 non-runtime files with a data fork, **430 are byte-identical** to the archive. The 5 exceptions are:
  - `Finder` (P3);
  - `System Libraries:HFSFileSystem` (P1);
  - `System Log File`, `SystemLogStore`, `Preferences:ColorSync™ Profiles:Default System Profile` (written by the running system).
- **Resource forks (corrected 2026-12-01 against v3's own catalog):**
  - 445 resource forks are byte-identical to the AppleDouble sidecars.
  - **35 are the original bytes followed by zero padding**, with the logical length set to the allocated size, a multiple of 2,048 B (e.g. Finder 335,769 → 335,872 B; System 169,896 → 172,032 B).
  - The padded files are ones the system opens for writing: System, Finder, Fonts, Themes, Locales and several libraries. That points to runtime state written by Copland, not the copy tool (`HYPOTHESIS`).
  - The B2 Finder rename depends on this padding: `patch_finder_rsrc` grows the fork by 12 B inside it.
- **Type/creator:** matches. The manifest's one mismatch is a decoding error (`ÄNDR` for `ƒNDR`).

**4.2.3 Image-only files — `STRONGLY SUPPORTED` as first-boot state.**
- **The 12 files:** `Desktop`, `Desktop Folder:PDDMaker GX:PDDMaker GX`, `Locales:International Resources`, seven items under `Preferences` (Appearance, ColorSync™ Preferences, ColorSync™ Profiles:Default System Profile, Desktop Animation Prefs, FONDShadow, Locale Preferences, QuickDraw™ GX Preferences), `System Log File` and `SystemLogStore`.
- **Why first-boot state:** all are files that Mac OS creates or rewrites while running.
- **Not checked:** that each one is recreated when a fresh image boots (§7, R-1).

**4.2.4 Partition map and boot partition — `VERIFIED`.**

| # | Type | Name | Start (sector) | Length (sectors) | Notes |
| --- | --- | --- | --- | --- | --- |
| — | Driver Descriptor Map | `ER` | 0 | — | block size 512, 245,888 blocks, 0 drivers |
| 1 | `Apple_partition_map` | `Apple` | 1 | 63 | |
| 2 | `Apple_MacOSPrep` | `MacOSPrep` | 64 | 64 | boot code size **4,637 B**, load address `0x100000` |
| 3 | `Apple_HFS` | `Copland HD` | 128 | 245,760 | |

- **The boot partition's 4,637 bytes** are found verbatim at offset `0x230fe` of the release's `Mac OS Folder/Mac OS Loader.rsrc`. That is resource **`'2ldr'` ID 1, "SecondaryLoader"**, length 4,637.
- **Audit item F-12 (part resolved):** this answers where the boot partition's contents came from. Pre-Alpha `copland.img` held `Apple_Driver43` (54 sectors) with HFS at sector 118. Replacing it with a 64-sector `Apple_MacOSPrep` moves HFS to sector 128, which accounts for the +5,120 B already noted there.

**4.2.5 HFS boot blocks and volume header — `VERIFIED`.**
- **Boot blocks** (HFS sectors 0–1, signature `LK`): byte-identical to `Mac OS Loader` resource **`'boot'` ID 1** (1,024 B), except bytes 154–169. Those 16 bytes are zero on the image and hold code in the resource. Bytes 138–153 hold the Pascal string "Mac OS Loader". Whether clearing bytes 154–169 matters is `UNKNOWN`, so a builder should reproduce it exactly.
- **MDB:**
  - Volume: name "Copland HD", allocation block 2,048 B, 61,435 allocation blocks, clump 8,192 B, first allocation block at sector 18.
  - Extents and catalog B-trees: 980,992 B each.
  - Contents: 645 files, 48 folders.
  - `drFndrInfo` = (16, 0, 0, 0, 0, 16, 0, 0). Element 0 = 16 is patch P4 (blesses `Mac OS Folder`, CNID 16).

**4.2.6 Patches present on v3 — `VERIFIED`.** Only P1 (`HFSFileSystem`) and P3 (`Finder`) change files, and P4 changes the MDB. P2 ("OFW load-base/BARs") is not on the image. This matches the Pre-Alpha status doc v3.5, which places emulator-level fixes in the DingusPPC patch set.

### 4.3 Segment B: Alpha v3 → Beta B2 — `VERIFIED`

All 645 files in both images were catalog-walked and both forks hashed (runtime `VM Files` and logs excluded):
- **One change only:** `Mac OS Folder:Finder`, resource fork. That is the `fmnu` 512/518 menu-title rename done by `tools/reverse-engineering/patch_spaz_to_outer_banks.py`; the intermediate B1 "Tidewater" rename is overwritten by it.
- **Byte-identical:** sectors 0–127 (partition map + boot partition), the HFS boot blocks and the full 162-byte MDB.

### 4.4 Segment C: B2 → B3 — `VERIFIED` (previously documented)

`b2s_golden_patcher.py --finder-menu-title Piedmont --blue-box-68k-vectors` (`--gossamer` for `pmg3dt`) uses the canonical `config/pef/canonical/68kExceptionVectors.pef`. It rebuilds both promoted B3 images byte-identically ([F-24 Deep Dive](../../failures/F-24_blue-box-68k-bus-error.md)).

### 4.5 NVRAM — `UNKNOWN` whether a seed is needed

- **Resource present:** `Mac OS Loader` holds `'nvrm'` ID 0 (8,192 B).
- **Not the same as the seed:** the project's seeded `pm7500` `nvram.bin` files are 8,209 B (a 17-byte `DINGUSPPCNVRAM` header plus 8,192 B). Their 8,192-byte bodies differ from `'nvrm'` 0 by 203 B (Alpha fixture) and 286 B (Fedora bundle), so the seed cannot be taken directly from the release.
- **Open question:** whether an end-user `pm7500` boot needs a seeded NVRAM at all, or whether DingusPPC's default plus the patcher's command-line `--setenv` values are enough. A test boot will tell (§7, R-3).

### 4.6 Effect on the 2026-11 external audit

| Audit item | Status after this report |
| --- | --- |
| F-12 (5,120 B delta, unregistered intermediate image) | **Part resolved.** The delta and the boot partition's contents are explained (§4.2.4). `copland.img` itself is still missing, but it is no longer needed: the archive → v3 relationship is verified directly. |
| F-18(1) / D12 (484 archive files vs. volume file count) | **Resolved for the current manifest (`STRONGLY SUPPORTED`).** 645 files = 484 traced to the archive + 12 first-boot files + 149 runtime `[R]` files. The audit's 649/42 figures came from an earlier ledger revision. |

---

## 5. What This Means

- Rebuilding from the original release needs **no undocumented Apple Installer behaviour**.
- The image the project has used since Pre-Alpha amounts to:
  1. a fresh three-partition disk;
  2. two resources from `Mac OS Loader`, copied into the boot partition and boot blocks;
  3. the release `(Debug)` folder, copied verbatim;
  4. P1, P3 and P4;
  5. one boot's worth of runtime files.
- Every later milestone is a script that already exists.

---

## 6. Proposed End-User Patcher (Fedora)

### 6.1 Inputs (supplied by the user; never distributed by the project)

| Input | Check |
| --- | --- |
| `Copland D11E4.sit` | SHA-256 `db93f9bb…` |
| Power Mac 7500 ROM and/or Beige G3 ROM | the SHA-256 values already listed in the Windows setup guide, Part 15 |
| Target milestone | a tagged release of the public repository (default: latest tag) |

### 6.2 Pipeline

1. **Unpack** with `unar -k visible` into an empty working directory. Check every file against a committed manifest of the release (paths, fork sizes, hashes, type/creator).
2. **Build the disk** (new code, pure Python):
   - Driver Descriptor Map and the three-partition map of §4.2.4.
   - `Apple_MacOSPrep` = `'2ldr'` 1, with boot size and load address set as on v3.
   - HFS volume "Copland HD": boot blocks = `'boot'` 1 with bytes 154–169 cleared; catalog and extents B-trees; volume bitmap.
   - Copy in the `(Debug)` folder tree with both forks and Finder info.
   - Bless `Mac OS Folder` (P4, `drFndrInfo[0]` = `[5]` = its CNID).
3. **Alpha patches.** Re-express P1 (`HFSFileSystem`, `40820014` → `48000014`) and P3 (`Finder`) as catalog-resolved, pattern-checked patches, as `b2s_golden_patcher.py` already does. A fresh volume will not place files at v3's offsets, so the fixed-offset `apply_patches.py` TOML cannot be used.
4. **B2 rename:** `patch_spaz_to_outer_banks.py` logic (resource-level; independent of where files sit on disk).
5. **Milestone patches:** the renamed golden patcher (D-2) at the chosen tag, with the canonical PEF for that tag.
6. **Emulator:** build DingusPPC at the pinned commit with that tag's `dingusppc_copland.patch` (Fedora `cmake`/`SDL2-devel`, as in `build_native_fedora.sh`), or download a matching binary attached to the release.
7. **Output:** the image(s) and a launcher, plus a JSON build report with input hashes, repository tag/commit, applied patch IDs and per-file hashes. The output name must say it is an end-user build (e.g. `…_enduser.img`) so it is never mistaken for a golden image (D-3).

### 6.3 Acceptance criteria (per D-3)

1. **File-level equivalence.** Walk the output catalog and compare every file (both forks, type/creator) with the golden image for the same tag. Allowed differences: runtime `[R]` files, the 12 first-boot files, and timestamps.
   - Byte identity with the golden image is **not** expected: a rebuilt volume lays files out differently.
2. **Boot.** The image boots to the Finder on `pm7500` and `pmg3dt`, and the Finder menu shows the milestone title.
3. **No CST requirement.** CST stays the project's own gate for golden images.

---

## 7. Open Items and Risks

| ID | Item | Classification | How to close |
| --- | --- | --- | --- |
| R-1 | A fresh image lacks the 12 first-boot files and the 149 runtime files every project image has carried since Pre-Alpha. Copland is expected to create them, but no fresh image has ever been booted. | `HYPOTHESIS` | first boot of a builder-made image on both machines |
| R-2 | The D11E4 HFS driver may be sensitive to volume details (B-tree node size, clump sizes, Desktop file, bitmap). P4 exists because of one such sensitivity. | `UNKNOWN` | copy v3's MDB parameters exactly; boot test |
| R-3 | Whether `pm7500` needs a seeded NVRAM for an end-user boot (§4.5). | `UNKNOWN` | boot test with no seed; otherwise ship a generated seed, never Apple's ROM |
| R-4 | What clearing boot-block bytes 154–169 does (§4.2.5). | `UNKNOWN` | reproduce exactly; investigate only if boot fails |
| R-5 | `unar` output may differ between versions (fork/Finder-info handling). | `UNKNOWN` | the per-file manifest check in step 1 catches it |
| R-6 | The golden patcher and canonical PEF change with every fix (F-23, F-24), so the patcher must be pinned to a tag, not a branch. | `VERIFIED` (history) | pin to release tags |

## 8. Feasibility and Effort

| Work item | Estimate |
| --- | --- |
| Release manifest + unpack/check step | 1 day |
| Partition-map + HFS volume builder (main new code) | 3–5 days |
| P1/P3 as catalog-resolved patches; B2 rename; chaining to the golden patcher | 1–2 days |
| Emulator build/download step, launcher, build report | 1–2 days |
| Acceptance runs (file walk + boot on both machines) and fixes for R-1…R-4 | 1–3 days |
| **Total** | **~1–2 weeks** |

Dropping the CST requirement (D-3) takes out the most open-ended part of the earlier estimate.

---

## 9. Synchronized Documentation & Next Steps

- **This report** is indexed in `documentation/README.md` (Research).
- **Not changed:** status files, ledger and chronological history. This is not an F-Series failure, and no milestone state changed.
- **Next steps (owner's call):**
  1. Decide the new name for the golden patcher (D-2) and rename it in one commit.
  2. When the patcher is scheduled, start with a spike: build one fresh image from the archive and boot it on both machines. That retires R-1 to R-3.

---

## Appendix A — Reproduction

All checks are read-only on the source images; work on copies or open files read-only. Workspace-relative paths are as in §3.

1. **Unpack check.**
   ```bash
   unar -q -k visible -o "$WORK/unar_out" "Apple Mac OS 8.0 (''Copland'' 8.0.D11E4)/Copland D11E4.sit"
   diff -r -q "$WORK/unar_out/Copland D11E4" "Apple Mac OS 8.0 (''Copland'' 8.0.D11E4)/Copland D11E4"   # no output
   ```
2. **File-set and data-fork match (§4.2.1–4.2.2).**
   - Load the component manifest.
   - For each non-directory, non-`[R]` entry, strip `:Copland HD:` and map the rest onto `…/Mac OS 8 D11E4 (Debug)/`, replacing the manifest's mis-encoded `‚Ñ¢` with `™`.
   - Compare the manifest's `sha256` with the SHA-256 of the extracted data fork.
   - Read the resource-fork length (AppleDouble entry 2) and type/creator (entry 9) from the `.rsrc` sidecar.
3. **Boot partition and boot blocks (§4.2.4–4.2.5).**
   - Read partition-map entries at sectors 1–3 of v3 and take `Apple_MacOSPrep`'s first 4,637 bytes.
   - Search `Mac OS Loader.rsrc`; the match is at `0x230fe`. Resolve it through the resource map to `'2ldr'` 1.
   - Compare HFS sectors 0–1 (image offset `0x10000`) with `'boot'` 1.
4. **v3 → B2 (§4.3).**
   - With `parse_hfs_volume`, `read_fork` and `_parse_catalog_raw` from `b2s_golden_patcher.py`, list every catalog file in both images and hash both logical forks.
   - Compare by path, excluding `VM Files` and the log files.
   - Compare image bytes `0 … 0x10000` and the 162-byte MDB at `0x10400` directly.

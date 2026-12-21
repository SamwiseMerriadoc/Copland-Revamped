# Plan: HFS+ as Copland's system volume

**Date:** 2026-12-21, 16:33 EST
**Asked by:** the owner, 2026-12-21 ("Plan the system volume"), after the study's §11.
**Status:** plan only. **Owner, 2026-12-21 (about 16:35 EST): the work goes into Gamma Dev GD1 (roadmap row: commit `1527d6b`, pushed to `develop` and the feature branch at her word, 16:39 EST); stage 0 "not yet".** Nothing here is built, booted, staged or committed. Every stage runs on scratch copies and reaches the golden images only through the normal gate and her OK.
**Companion:** the [modern file systems study](Modern_File_Systems_Study_2026-12-21.md). Section numbers below (§) refer to it. Evidence classes are those of `AGENTS.md` rule 2.

---

## 1. Goal

Copland starts from, runs on and writes to an HFS+ volume on all three current builds (`pm7500`, `pmg3dt`, `pm7100`), and reads the other formats of §6 read-only.

**Not goals:**

- Removing classic HFS. Both loaders, the 7100 ROM, floppies, CDs and old images need it (§11.4, N4).
- Changing Apple's `Mac OS Loader` or its Forth script.
- Long or Unicode file names in the Finder. HFS+ stores them; Copland keeps showing 31-character MacRoman names (decision 8 of the study).

## 2. Target design

### 2.1 The disk

| Area | Format | Holds | Read by |
| --- | --- | --- | --- |
| Partition map, `Apple_MacOSPrep`, and on the 7100 the Apple driver partition | as today | as today | firmware |
| One `Apple_HFS` partition: the **wrapper** | classic HFS, 8 to 16 MB of its own files | boot blocks, `Mac OS Loader`, the 85 `'maxb'`/`'krnl'` files of `System Libraries`, `Hardware Support`, the `System` file (7100), a read-me for people who open the disk on an old Mac | 7100 ROM, `2ldr`, `Mac OS Loader` |
| Inside the same partition: the **embedded volume** | HFS+ (not case-sensitive, not journaled) | the complete system, programs and documents, including its own copies of the boot files | the running system only |

The wrapper's master directory block names the embedded volume (`H+` at `+0x7C`, its extent at `+0x7E`). That is the layout Mac OS 8.1 to 9 used (Apple Technical Note TN1150). The test-bed already has one such fixture, which `fsck.hfsplus` accepts and the test-bed reads (`VERIFIED` on the host). That current macOS still mounts a wrapped volume is my recollection, not checked (`HYPOTHESIS`); stage 3 would check it on a Mac if she provides one.

### 2.2 The plug-in: a front agent under the HFS plug-in's own name

This is new since §11 and it replaces the queue trick of the guest prototype.

- **Found today (`VERIFIED`, code read):** `FileManagerCore`'s `InstallHFS` (`+0x1334`) creates a port and an object, registers `FSHFSAgentEntry` as the message handler, calls `InitHFSAgent`, and puts the result on the agent list. Those two names are imported from the fragment called `HFSFileSystem`, and they are the only two symbols that fragment exports.
- **Found today (`STRONGLY SUPPORTED`):** `FileManagerCore` is the only importer. The image holds exactly one import-table mention of the name `HFSFileSystem`.
- **Design (`HYPOTHESIS` until run):**
  1. Apple's HFS plug-in is renamed in its `'cfrg'` resource and file name (for example `HFSClassic`). Its code is not touched.
  2. The project's agent ships as the fragment `HFSFileSystem`, type `'maxb'`, exporting `FSHFSAgentEntry` and `InitHFSAgent`. `FileManagerCore`, unchanged, installs it at exactly the point where it installs HFS today: after the dispatcher, before the expert task offers the first Store.
  3. The project's agent starts Apple's plug-in itself, the same way `InstallHFS` does, and adds it to the list behind itself. Because `FileManagerCore` lists the project's agent only after `InitHFSAgent` returns, Apple's plug-in is added at the first message the project's agent receives.
  4. At each mount the project's agent probes the Store. Classic HFS goes to Apple's plug-in, which then owns that volume as today. HFS+ and the read-only formats stay with the project's agent. A wrapper with an embedded HFS+ volume is mounted as HFS+.
- **Why this is better than the prototype's route:** installation time is no longer a question (it settles N-U1 of §11.6 by construction), no list surgery is needed, and nothing depends on Block Storage calling into the File Manager.
- **What it costs:** the golden images carry a renamed Apple file. The project already ships a modified `HFSFileSystem` (its hash differs from D11E4's), so this file is already project-maintained.

### 2.3 Paging and mapped files

- **Found today (`VERIFIED`, code read):** `FSInstallFileManager` waits for the system volume, then calls `RegisterBackingObjectProvider`. From then on the kernel's virtual memory asks the File Manager for backing store.
- **Found today (`VERIFIED`, names in the binaries):** the HFS plug-in serves `MappedFileOpen` and `MappedFileOpenScratch` and builds the names of the files in `VM Files` (`MakeScratchFileName`). `FSCommon` exports the shared machinery (`CacheCreateBackingObject`, `CacheHandleBackingMessage`, `CacheOpenFork`, `CacheGetForkBlk` and a B-tree module).
- **Consequence:** an agent that only streams files is not enough even for a data disk, because launching a program maps its file. Mapped files belong to stage 4, before the system volume is attempted. How the agent hands block locations to `FSCommon`'s cache is `UNKNOWN` and is part of the protocol recovery.

## 3. Stages

Each stage ends in something that runs and can be kept even if later stages are dropped. Sizes are estimates, not measurements.

| # | Stage | What is built | Evidence that ends it | Size |
| --- | --- | --- | --- | --- |
| 0 | **Wrapper tolerance** | host tool: build a wrapped volume from a file tree (grown from the test-bed's `mkhfsplus_fixture`). Image: today's complete system inside the **wrapper**, embedded volume empty | all three machines reach the Finder from it with Apple's HFS plug-in unchanged; `fsck.hfsplus` and `hfsutils` accept the image. Settles the 7100 ROM path (N-U4) | 3 to 4 days, 3 boots |
| 1 | **Front agent, forwarding only** | the agent shell of §2.2 with no format code: every mount goes to Apple's plug-in. Plus the MBR/GPT partition plug-in (already written as a prototype) | full CST ×3 and WS-R ×3 unchanged against the current goldens; a classic HFS volume on an MBR and on a GPT disk mounts | 1 week |
| 2 | **Protocol recovery, read side; HFS+ read-only** | parameter blocks of the requests the Finder and `Files` send for a read-only volume; the test-bed's HFS+ reader behind them | the test-bed's HFS+ disks open in the Finder; both forks copy off byte-identical; a wrapped disk shows its HFS+ contents | 2 to 3 weeks |
| 3 | **HFS+ writer, host first** | write support in the shared C99 core: catalog and extents B-tree insert, delete and split; allocation bitmap; both forks; rename, move, exchange. Fault injection in the test-bed | `fsck.hfsplus -fn` clean after every operation of a randomized run and after every simulated power cut; the Linux kernel driver and (if she provides one) a Mac read the result | 2 to 3 weeks |
| 4 | **HFS+ read-write and mapped files on a data disk** | the write half of the protocol; `MappedFileOpen` and friends | programs launch from an HFS+ disk; copy, rename, delete, Get Info, Trash work from the Finder and from 68K programs; the disk is clean on the host after each run and after the emulator is killed mid-write | 2 to 3 weeks |
| 5 | **Host image tools** | C99 tools to build a wrapped system image from a tree, to add or replace a file on HFS+ (what hfsutils does for HFS today), and to check that the wrapper's boot files equal the HFS+ copies | a wrapped image built from the current golden's files; byte-for-byte file comparison against the golden | 1 week |
| 6 | **First HFS+ system boot** | the agent claims the embedded volume on the boot Store; scratch files in `VM Files` on HFS+ | `pm7500` reaches the Finder with the HFS+ volume as the start-up disk; then `pmg3dt`; then `pm7100`. Screenshots showing the start-up volume's format, and the log line of `FSSetBootVolumeMapping` | 1 to 2 weeks |
| 7 | **Soak and gate** | Rule 21 stress suite for the new paths: full disk, many small files, paging pressure, power cuts during writes, long uptime | CST ×3, WS-R ×3, the program suite, and a clean `fsck.hfsplus` after every run | 1 to 2 weeks |
| 8 | **Shipping decision** | ADR; image builder target; Power Patcher route for existing users; documents | her decisions in §5 | after the gate |

Stages 0 to 2 are the study's phases 1 to 3 with the front agent in place of the prototype's installer. Stage 4 is N1 of §11.4, stage 6 is N2. In all: roughly 11 to 16 weeks of agent time, spread over several gates.

**Fallback at every stage:** stop after stage 4 and keep the system on a small classic HFS volume with HFS+ for everything else. Nothing from stages 0 to 4 is wasted in that case.

## 4. How it is tested

- **The host is the judge of what the guest wrote.** After every guest run the scratch disk is checked with `fsck.hfsplus -fn` and read back with the test-bed's reader and an independent one. A file system that only its own reader accepts does not pass.
- **Power-cut testing is cheap here:** stop the emulator at a random moment during writes, check the disk on the host, boot again. Hundreds of cycles can run unattended, one emulator at a time.
- **Classic HFS must not move.** Stage 1's gate is the whole existing gate with the front agent installed and no format code behind it. Any difference there is found before HFS+ exists.
- **Each machine has its own first boot** in stage 6, because the three reach the loader differently.
- Failures get no F or FBB number from me; they are described and brought to her.

## 5. Decisions she must make

Recommendation first in each row. None is acted on.

| # | Decision | Recommendation | Why it matters |
| --- | --- | --- | --- |
| P1 | **Where this sits in the roadmap** — **DECIDED by the owner, 2026-12-21: Gamma Dev GD1** | (was: a Gamma Dev item; stages 0 and 1 may start during B4 because they change nothing that ships) | B4's exit gate is ADR-0009, and this is new scope |
| P2 | **The front-agent route** (§2.2): rename Apple's HFS plug-in and put the project's agent under its name | yes | the alternative is the prototype's list reordering, whose timing is unproven, or a patch to `FileManagerCore` |
| P3 | **Journaling** | write only volumes without a journal; mount a journaled volume read-only unless its journal is clean, and then write without journaling it | journal replay and journaled writes are a project of their own. That macOS still writes unjournaled HFS+ is general knowledge, not checked here |
| P4 | **Case-sensitive HFS+ (HFSX)** | read-only | Copland and its programs assume names differ by more than case |
| P5 | **Unix owner and permissions on files Copland creates** | fixed values: owner and group 99 ("unknown"), mode 0644 for files and 0755 for folders | macOS shows files owned by 99 as owned by the current user (general knowledge, not checked here), so the files stay usable there |
| P6 | **How the wrapper's boot files are kept equal to the HFS+ copies** | one host tool and one guest-side check at start-up that warns; no automatic rewriting of the wrapper by the running system at first | a system that rewrites its own boot files can make itself unbootable |
| P7 | **Default format for new images once the gate passes** | keep classic HFS the default for one release and offer HFS+ as a second image, then decide | gives a fallback while real use accumulates |
| P8 | **Existing users** (Power Patcher) | no in-place conversion; the patcher would build a new wrapped image and copy the files across | converting a volume in place is the riskiest operation in this whole plan |
| P9 | **Stage 0 now?** — **ANSWERED by the owner, 2026-12-21: not yet** | (was: yes, when the emulator queue allows: three boots, no new guest code) | it removes the 7100 question and half the risk for three days of work |

## 6. Risks

| Risk | Stage where it shows | Answer |
| --- | --- | --- |
| Apple's plug-in misbehaves when started by the front agent instead of `FileManagerCore` | 1 | the stage-1 gate; fallback is a small patch to `FileManagerCore` instead |
| Something after start-up reopens boot files by catalog number taken from the wrapper (N-U3) | 6 | search the loader's hand-over data and `DriverLoader` first; give the HFS+ copies the same numbers in the builder if needed |
| The cache and backing interface between an agent and `FSCommon` is larger than the request list suggests | 2 and 4 | recover it from `HFSFileSystem`'s calls into `FSCommon` before stage 3 is sized |
| A write bug destroys a system volume | 4 to 7 | host-first writer, `fsck` after every run, power-cut cycles, HFS+ data disks for a full stage before the system volume |
| Old disk utilities in the Blue Box damage a volume they take for classic HFS | 7 | test Norton Disk Doctor 3.x and Disk First Aid 7.2 on scratch disks; the embedded volume is marked as bad blocks in the wrapper, which is what protected it on real Macs |
| The Gamma Dev footprint gate (disk at most 500 MB) | 8 | HFS+ helps: a 500 MB classic HFS volume allocates in 8 KB steps, HFS+ in 4 KB |
| Memory on the 7100 | 6 and 7 | measure the agent's resident size at stage 1 and again at stage 4 |

## 7. Who does what

Per `AGENTS.md` rule 8: Sonnet (or Qwen when active) writes all code; Opus plans, reviews and runs the gates. This plan and the code reading behind it were done in a Fable session the main session started.

## 8. What today's reading does and does not establish

| Statement | Class |
| --- | --- |
| Both loaders read classic HFS only; the loader needs about 4.6 MB of files | `VERIFIED` (§11, A.5) |
| The running system takes its system volume from the boot Store plus `:Mac OS Folder:System Libraries`, whatever the format | `VERIFIED` link by link in code; not run |
| `InstallHFS` installs whatever fragment is named `HFSFileSystem` | `VERIFIED` (code read); the interposition itself is not run |
| Only `FileManagerCore` imports `HFSFileSystem` | `STRONGLY SUPPORTED` (one import-table mention on the image) |
| Paging goes through the File Manager's mapped-file requests after the system volume is mounted | `VERIFIED` for the registration call and the request names; the block-level interface is `UNKNOWN` |
| A wrapped volume starts on all three machines | `HYPOTHESIS`; stage 0 tests it |
| An HFS+ embedded volume can become the system volume | `HYPOTHESIS`; stage 6 tests it |
| The week figures | estimates |

# Reference Library Review — Owner Syntheses (2026-11-30)

Review of three owner-supplied syntheses (`copland_ingested_library_synthesis.md`,
`copland_qdgx_opendoc_architecture_ref.md`, `copland_qdgx_opendoc_types.h`) drawn from a larger
reference compendium. Claims were checked against the B3 golden image and primary documents;
classification per project rules.

## Verified against primary sources

| Claim | Check | Result |
| --- | --- | --- |
| D11E4 library sizes (GXCoreGraphics 1 142 816 B, GXMemory 160 352, GXLayout 207 744, GXBlits 254 320, GXFonts 93 120, GXGraphics 22 528, GXMath 27 424, GXMessages 82 896, QuickDrawGXLib 55 680, QDOffscreen 26 592, ColorSync 137 074, Printing 2 312 480, CollectionsPreemptive 49 168, Editions 88 880, SOMobjects for Copland 78 086, SOMNonBlueSupportLib 12 480, TrueTypeServer 301 024, Type1ScalerServer(Debug) 333 044, QuickDraw GX OT Support 22 864) | `hls -l` on `copland_b3_piedmont_256mb_pm7500.img` (data-fork sizes, types `shlb/maxx` etc.) | **VERIFIED** (all equal) |
| Catalog SHA-256 prefixes of *Mac OS Runtime Architectures* (`34ae813de1ab`) and *Designing PCI Cards and Drivers* (`acea8da63fd2`) | downloaded from the Apple archive URLs in the catalog into `assets/reference/apple_developer/` (git-ignored) | **VERIFIED** |
| PEF `RelocSmRepeat` / `RelocLgRepeat` encodings and replay semantics used by `tools/binary-analysis/pef_dump.py` | *Runtime Architectures* §8, Figures 8-16 and 8-19 | **VERIFIED** (blockCount−1 / repeatCount−1 in the small form; actual repeatCount in the large form; preceding blocks replayed repeatCount times) |
| Driver Services Library prototypes used by the CST suite (`CompareAndSwap`, `IncrementAtomic`, `AddAtomic`, `PoolAllocateResident`, `PoolDeallocate`, `CreateSoftwareInterrupt`, `SendSoftwareInterrupt`, `UpTime`, `DurationToAbsolute`, `DelayFor`) | *Designing PCI Cards and Drivers*, ch. 11 | **VERIFIED** (consistent with the D11E4 call-site/implementation checks already in `cst.h`) |

## Interpretive claims (not yet verified)

* "Copland splits GX into `maxx` shared libraries so NuKernel tasks can run imaging/collection
  work outside the cooperative 68K Blue Box" — the library split and `maxx` creator are VERIFIED;
  the *purpose* is **HYPOTHESIS**. A CST extension could test it directly (Collection Manager calls
  from a preemptive task via `CollectionsPreemptive`).
* `SOMNonBlueSupportLib` as "native (non-Blue-Box) SOM runtime bridge" — **STRONGLY SUPPORTED** by
  the name and by D11E4's wider Blue/NonBlue library naming (see `CST_Suite_Specification.md` §1).
* `copland_qdgx_opendoc_types.h`: opaque handle typedefs and the `gxShapeType` order follow the
  public *Inside Macintosh: QuickDraw GX* API; not checked against D11E4 headers (the owner is
  adding the D11E4 SDK headers, which will settle it). Not adopted into the source tree.
* MIL-STD-1472C latency targets (DIS '97 Table 8) are recorded as candidate B3/B4 UI timing
  targets; not adopted as gates without an owner decision.

## Still missing locally (from the owner's catalog)

* None. Both previously missing items were supplied on 2026-11-30; see Part 3.

---

# Part 2 — D11E4 Deconstruction Code Compendium, Vols 1–15 (ingested 2026-11-30)

Source: `Source Code Compendiums/D11E4 Deconstruction Volumes/copland_d11e4_deconstruction_vols_1_to_15_all_code_v1_0.md`
(owner workspace, outside the repo; 819 code/Forth/disassembly blocks extracted from the 15 volume
PDFs in the same folder). The document identifies itself as machine-generated ("Gemini AI personal
project"), so it is treated as a secondary source: its byte-level data was checked against the
image, and its interpretive content is classified separately below.

## Method

The B3 golden image `copland_b3_piedmont_256mb_pm7500.img` was copied to a read-only scratch file,
so the golden image was never written (Rule 15), and mounted with hfsutils under an isolated
`HOME`. For every catalogued item the checker compared four things against the image: the data-fork
size, the data-fork SHA-256 prefix, the presence of the block's leading code words, and (for
Vol 1) the resource hashes taken from the Mac OS Loader's resource map. Local extractions
(`Debugger`, `DriverSynchronization`, `Kernel`, `KernelFramework` code) were also compared directly.

## Results

| Scope | Result | Class |
| --- | --- | --- |
| Vols 4–14 catalogued items (410) | 404 present on the image. All 404 data-fork sizes match. Of the 404, 394 SHA-256 prefixes match. | **VERIFIED** |
| The 10 hash mismatches (Windows, Finder, Dialogs, Navigation, Quickdraw, Timer, IconServer, MemAllocators, MemAllocatorGlobals, OpenTptAppleTalkLib) | Exactly the files modified by `tools/image-analysis/b2s_golden_patcher.py`. The compendium therefore describes **pristine D11E4**, and its hashes form a reference manifest of unmodified files. | **VERIFIED** |
| Leading code words of every disassembly block whose file was extracted (352) | All found byte-for-byte in the corresponding data fork | **VERIFIED** |
| Vols 2–3 servers (12): full 128-instruction "sec0 entry" windows | All 12 found verbatim (at data-fork offsets 0x80–0xB20). The hashes labelled "512 B" are actually **whole-data-fork** hashes; all 12 match. | **VERIFIED** (label is wrong) |
| Vol 1 resources: `2ldr` 1, `nkld` 128, `boot` 1 and `ofpt` 1/2/3/4/128/129/130/131/4177/−14/−15 | All 14 present in the **Mac OS Loader** resource fork; all hashes match | **VERIFIED** |
| Resource-fork sizes quoted in the headings | Equal to the resource-map end, not the fork EOF. Our image pads fork EOFs to 4 KiB, which explains the `hls` differences; Finder's 8-byte difference is our menu patch. | **VERIFIED** |
| Absent from all project images: Power Mac Debugger 2.1d13 (APPL/R2Db, 2 163 880 B), Drive Setup, Installer, Apple Guide App, PowerSurge NVRAM Fixer, the second QuickTimeLib (808 285 B) | Not on the B3, B2-S, alpha or pre-alpha images checked | **UNKNOWN** (presumably the full D11E4 CD). Update 2026-11-30: the owner supplied the D11E4 CD folder; Power Mac Debugger 2.1d13 matches the manifest (`dbab4037c6dd`) — see `findings/Power_Mac_Debugger_2.1d13_Host_Protocol.md` |

## Interpretive content (not adopted)

* **PPC disassembly of non-PPC bytes is meaningless.** This affects the 68K resources (`nkld`, the
  `boot` block, SANE, the SegLoad tail), Forth text (`2ldr` after its 0x74-byte stub) and ASCII
  tables such as the IntermediateLibsBundle name list. It is **DISPROVEN** as code; the bytes
  themselves are correct.
* The Vol 4–14 "reconstructed headers" (`extern void Name(void);`) are export-name lists, not
  prototypes. The Vol 2–3 server prototypes (e.g. `RegisterServerDescriptor(const void*, ServerRef*)`)
  are **HYPOTHESIS** and need the D11E4 headers.
* The volume's "HFS boot block" is the Loader's `boot` 1 resource. The on-disk boot blocks of
  every project image since pre-alpha `copland_standalone_v3.img` equal it except for bytes
  0x9A–0xA9, which are zeroed. In the original those bytes are the 68K `TST.W ROM85 / MOVEA.L
  ROMBase` version check. That the zeroing is a deliberate early patch is a **HYPOTHESIS**; its
  origin is **UNKNOWN**. No action is needed, since the PPC boot path does not run this code.

## Usable findings

1. **Pristine-file manifest.** The verified hashes allow any image to be audited for which D11E4
   files it modifies. Candidate C99 host tool under ADR-0009: an image-vs-pristine hash audit for
   golden-image hygiene (Rule 15).
2. **F-23 starting point.** The `WindowNudging.c` assert sites live in
   `System Libraries:Windows:Windows`, with 24 assert source strings at data offsets
   0x2A0FB–0x2AA8A. This is the same library `b2s_golden_patcher.py` already patches for F-04
   (`WindowReference.c:328`). **VERIFIED** (location).
3. **F-24 lead.** MixedMode exports `TurnOnWriteHits` / `TurnOffWriteHits` (44 exports in total),
   and Emulator exports exactly `RunEmulator`, `Emulated68KContext`, `Get/SetEmulatorControlRegister`
   and two `BlockMove` glue entries. That write-hit tracking for 68K code is involved in the
   recursive fault after a 68K store into a user-RO area is a **HYPOTHESIS** to test during F-24.
   The exports are **VERIFIED**.
4. **Multiprocessing API on NuKernel.** The `Multiprocessing` library exports 22 MP 1.x calls
   (`MPCreateTask`, `MPCreateQueue`, `MPWaitOnQueue`, `MPCreateSemaphore`,
   `MPEnterCriticalRegion`, …) and imports Kernel/Synchronization primitives.
   - **Error translation (`MPMapErrorCode`, VERIFIED by disassembly):**

     | Kernel code | MP code |
     | --- | --- |
     | −2415 | −29296 |
     | −2419 | −29299 |
     | −2401 | −29295 |
     | −2422 | −50 |
     | −2403 | −50 |
     | anything else | passed through |

   - **Constant names:** −29296 = kMPTimeoutErr, −29299 = kMPInvalidIDErr and −29295 =
     kMPDeletedErr come from the public MP API headers and are **STRONGLY SUPPORTED**; they are
     not yet checked against D11E4 headers. This is consistent with −2415 = kernelTimeoutErr
     (already VERIFIED).
   - **Next step:** a candidate CST extension to stress the MP compatibility layer.
5. **Open Firmware boot scripts carried by the Mac OS Loader (`ofpt`).**
   - **4177** `nvramrc`: the OF 1.0.5 patch set (`BRpatch`/`BLpatch`/`code!` fixes) plus
     `BootMacOS`, which scans `boot-device`, `ata-int/ATA-Disk@0`, `scsi-int/sd@6..0` and
     `scsi/sd@6..0` for an `Apple_MacOSPrep` partition with the valid flag (0x08), then evals
     `boot <dev>:<n>`.
   - **130** `boot-command`: runs `BootMacOS` unless a key (keymap byte 4, bit 0x40) is held.
   - **131** `load-base` = 300000; **128/129** `auto-boot?` / `use-nvramrc?` = true.
   - **1**: adds `AAPL,debug-SCC-registers` (`F3013000/10/20/30` on AAPL,7500/8500/9500/MacRISC;
     `50F04000…` on 6100/7100/8100/5200/5300).
   - **2/3**: the CONTROL and Platinum framebuffer drivers. **4**: imports NVRAM name-registry
     properties.
   - **Relevance to the harness:** id 1 identifies the debug SCC that the low-level nub transport
     uses on both emulated machines (**STRONGLY SUPPORTED**). The 4177 patches redefine OF words
     only after `nvramrc` runs, so the CST-01/02 firmware phase sees them only if `use-nvramrc?`
     is in effect for the boot under test (**HYPOTHESIS**, to check when CST-02 is extended).
6. **`2ldr` (SecondaryLoader, 4 637 B):** a 0x74-byte PPC relocation stub followed by OF Forth
   source. The Forth opens `/AAPL,boot-display`, walks the HFS catalog B-tree to find the
   "Mac OS Loader" (genuine `Apple_HFS` partitions only) and loads it at `load-base`. **VERIFIED**
   (resource hash; text visible in the dump's ASCII column).
7. **Debugger Extensions folder (17 items).** These are `ndcdExport` modules: MADUMP, MALIST,
   MEMORYHEAP*, RD, AEDUMP*, CacheDump, FSDump, SNSCONSUMERS/SNSDISTRIBUTORS, TTRACEDUMP. They
   are on-target debugger commands that could be driven over the nub to inspect heaps, trace
   buffers and the System Notification Service without the GUI suites (**HYPOTHESIS**; useful
   when retiring the B2-S GUI suites).

## Requested from the owner

* ~~Power Mac Debugger 2.1d13~~ — supplied 2026-11-30 and ingested; see
  `findings/Power_Mac_Debugger_2.1d13_Host_Protocol.md`.

---

# Part 3 — USB DDK API Reference r26 and ResEdit 3.0 User's Guide (ingested 2026-11-30)

The owner supplied both items. Local copies are in `assets/reference/apple_developer/` (git-ignored):

* `usb_api_ref_v26.pdf`: *Mac OS USB DDK API Reference*, Preliminary Working Draft r26, 12/23/99, 252 pp., SHA-256 `c2594edf9b01`.
* `ResEdit 3.0 User's Guide.pdf`: WWDC release, May 1996, for version 3.0d1, 25 pp., SHA-256 `d60c4aa6e9da`.

## USB DDK: what applies to this project

| Claim | Check | Class |
| --- | --- | --- |
| D11E4 contains no Mac OS USB stack | No USB Manager, USL, `FamilyExpertLib` or `USB*` strings anywhere in the extracted image. The DDK describes Mac OS 8.1–9 (USB 1.0–1.4, 1998–99), which postdates D11E4. | **VERIFIED** (absence) |
| The DDK's driver-packaging model descends from the D11E4 driver model | The USB Manager ships as an `'expt'` file, and class drivers are CFM fragments of type `'ndrv'` exporting a description structure plus a plug-in dispatch table (DDK ch. 3–4). D11E4 has 14 `expt/maxx` files, all family servers or experts (ADB, BlockStorage, DeviceManager, FrameBuffer, InputDevices, NuBus, NVRAM, PCI, Power, RTC, SCSI, Sound, OT family, motherboard). It also has 41 `ndrv/maxx` drivers; for example, `ADBCudaPlugin` exports `TheDriverDescription` and `ThePluginDispatchTable`. D11E4 `DriverLoader` exports the Driver Loader Library API (`GetDriverForDevice`, `InstallDriverFromFragment`, `FindDriversForDevice`, … 24 symbols). | File types and exports **VERIFIED**; the lineage is **STRONGLY SUPPORTED** |
| Apple's USB stack supports OHCI only, not UHCI (DDK §1 "USB Controller Support") | This matches the B2-S driver's OHCI-only live binding (`source/copland/drivers/b2s_drivers.c`, class `0x0C0310`) | **VERIFIED** (document); consistent with our design choice |
| USL error codes occupy −6900…−6999 (Table 5-2); USB Manager −6948…−6950; HID library −13900…−13950 | Neither range collides with the kernel (−24xx), MP (−292xx) or LLNub (−27130) codes the harness decodes | **VERIFIED** (document); no conflict |
| The USL's debugger-aware mechanism (`USLDebuggerActive`, `kUSBDebugAwareFlag` = 512) holds back non-flagged completions while a low-level debugger is active | A Mac OS 9-era design note, relevant if a USB HID path is ever exercised under the nub. **Not** a D11E4 behaviour. | **HYPOTHESIS** for Copland applicability |

Usable outputs:

1. **Constants and structures for the B3 USB work.** These include the `USBPB` layouts (v1.0 `0x0100`, isoc v1.1 `0x0109`), the descriptor structures, request/recipient/type constants, `USBDriverDescription`, `USBClassDriverPluginDispatchTable`, and the driver-matching rank algorithm (Figures 4-1 and 4-2). If a Copland-native USB family or a compatibility shim is built, these are the reference API. Any such work must be scoped by an owner decision; **nothing is adopted by this review**.
2. **Design guidance consistent with our driver.** Abort pending transactions before finalize, and synchronise the data toggle after any reset, abort or stall-clear.

## ResEdit 3.0 User's Guide: what applies

* **Provenance (VERIFIED, document).** This is Apple's Copland-era ResEdit (3.0d1, WWDC May 1996). It is PowerPC-only, targets "System 7.1 and later, as well as Mac OS 8", and its closing text says it exists to "port your applications to Mac OS 8". It is not on any project image (**UNKNOWN** whether D11E4 shipped it).
* **New in 3.0.** Drag-and-drop, WorldScript (double-byte and right-to-left), inline attribute editing, and a hierarchical type/resource view. The Preferences dialog has *"When Opening Components"* and *"Warn Me Before Creating Component Resources"*. That Copland introduced a "component resource" concept handled specially by tools is a **HYPOTHESIS**; nothing in D11E4 has been matched to it yet.
* **Documentation error (DISPROVEN as written).** Table 1-1 says *Prg: "If this attribute is set, the resource can't be purged"*. That is inverted: `resPurgeable` set means the resource **can** be purged (*Inside Macintosh: More Macintosh Toolbox*). Do not copy the guide's wording into project docs or tools.
* **Use for the C99 host-tool plan (ADR-0009).** Its window model (type list → resource list → per-type editor, plus hex fallback and `TMPL` conversion) is the reference UX for a future host-side resource inspector. It replaces the ad-hoc resource-map parsing used during the compendium check (Part 2). The resource-map format itself comes from *Inside Macintosh*, not this guide.

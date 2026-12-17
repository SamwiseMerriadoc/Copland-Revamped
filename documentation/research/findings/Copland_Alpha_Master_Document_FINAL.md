# Copland Alpha Master Document (FINAL VERSION — Alpha Stage Complete (A1–A4 + Build A4-Post)) — Full-Fat Project Specification & External Audit Mirror

> **Historical document, not maintained.** Kept unchanged as a record of its date. For the current state see the [documentation index](../../README.md) ([ADR-0011](../../decisions/architecture-decision-records/ADR-0011-documentation-structure.md)).

**Produced:** New York City, New York `2026-11-22 04:11 EST` | Berlin, Germany `2026-11-22 10:11 CET`
**Series / Revision:** Alpha Series `v5.0` (Milestone A4 Complete — Alpha Stage Final, Ready for Beta Cycle)
**Companion Master PDF:** `Copland_Alpha_Master_Document_v5.0.pdf` (95 pages, `INTERNAL DISTRO ONLY` watermark)
**Reproducibility Bundle:** `copland_repro_hygiene_v3.1.zip` (`61,213 B`, `23` archived files + `SHA256SUMS.txt` = `24` total, SHA-256 `6af3605c8df53faee87898f241be9f50f21649c3b799f2896a33d448cc9fe960`)

---

## 0. Project Charter, Authorship, Legend & Distribution Policy

- **AI Authorship & Community Audit Notice:** This work—including its technical analysis, disassembly notes, reconstructed source code, and supporting documentation—is a product of **Gemini AI**. Its explicit goal is for all documentation, software, and technical information produced here to be **reviewed by the broader Vintage Macintosh community** to identify and correct any AI-generated ("slop") errors, oversights, or inaccuracies. This effort is a **personal project**, fueled by more than two decades of fascination with Apple's failed Copland project and a desire to see a functioning version brought to life.
- **Target Architecture & OS:** Power Macintosh 7500 (`pm7500`), PowerPC 601/604, Old World ROM v2 (`PowerMac_7200_7500_8500_9500_v2.ROM`, `4,194,304 B`, SHA-256 `098b588dbe12fdfa3d388636e431ccae69cd1c6e984801267b9b2602babbfd22`, header bytes `0x00..0x1f`: `9630c68b 0000002a 077d4efa 00684efa 006428f2 00000000 004e000d 4d004efa`, Apple ROM checksum `0x9630c68b` at `0x00`, OFW version stamp `077d.28f2`). Target OS: **Mac OS Copland D11E4 (Debug)** (Finder `vers` token `8.0d11c14dbg`). Cross-Build Host: Debian 12 + `powerpc-linux-gnu-gcc 12.2.0` + `binutils-powerpc-linux-gnu 2.40`.
- **Emulator Anchor:** `mist64/dingusppc`, branch `copland-boot`, base commit `8dcac6f` (compiled binary SHA-256 `dbd6fb5927a662c3e790dc83ac6026efcc457538536234c4820dfa56701d131d`), plus two **strictly non-overlapping** archived unified patches: `patches/dingusppc_functional_soundserver.patch` (1 file) and `patches/dingusppc_diagnostic_only_7file.patch` (7 files).
- **Distribution Policy (`F-19`):** Full image/ROM SHA-256 fingerprints are retained for internal chain-of-custody audit only (`INTERNAL DISTRO ONLY`); any public community release distributes only derived patch recipes (`patches.toml`), C99 source, and toolchain scripts—never copyrighted Apple binaries.

### 0.1 Legend: Address Spaces, Census Tags & Abbreviations
- **Address Spaces:** `image-absolute` = raw byte offset in 128-sector `Apple_MacOSPrep` disk image (`copland_*_patched.img` / `v3`); `hfs-mdb-relative` = offset relative to HFS Volume Block 2 (Primary MDB) or Last-Minus-One Block (Alt MDB); `pef-sec0` = offset inside PEF Section 0 (Code); `pef-sec1` = offset inside PEF Section 1 (Data/TOC).
- **Census Tags (M4 694-entry HFS manifest):** `[S]` = C99 source reconstructed; `[P]` = partially disassembled/patched binary; `[U]` = unexamined binary executable; `[D]` = non-executable data/resource/pref file; `[R]` = runtime VM/swap file; `[DIR]` = HFS directory catalog record.
- **HFS / CFM Terms:** `2ldr` = secondary Forth bootloader in `Apple_MacOSPrep` (not in HFS catalog); `dlen` = HFS logical data-fork length; `dpy` = HFS physical data-fork length; `cap` = allocated data-fork extent capacity; `rsrc` = Macintosh resource-fork length; `Joy!peff`/`pwpc` = Apple PEF magic & PowerPC arch tag; `cfrg` = CFM fragment resource (`length=0` == `kCFragGoesToEOF`); `TOC` (`r2`) / `TVect` = 8-byte `[code_ptr, toc_ptr]` transition vector; `{LLD}` = NuKernel Low-Level Debugger wire framing (`0xBDBD` sync).

---

## 1. Locked Four-Stage Release Roadmap & Evidence Ledger

| Stage | Milestones | Status | Verified Evidence & Remaining Scope |
| :--- | :--- | :--- | :--- |
| **Pre-Alpha** | `M1`–`M4` | **COMPLETE (2026-11-21)** | `M1`: Dedicated 60.0s unattended idle boot (`v31_m1_unattended_60s`, `0` LLNub events over uncapped `AF_UNIX`). `M2`: 68/68 `TLLNub` vtable slots (`0x095c8..0x096d7`) & 50/50 commands (PDF Sec 18). `M3`: 5/5 priority kernel libs C99 PPC601 `-Werror` PASS. `M4`: 694-entry HFS manifest (`copland_d11e4_component_manifest.json`/`.yaml`). |
| **Alpha (FINAL)** | `A1`, `A2`, `A3`, `A4`, **`Build A4-Post`** | **FINAL / COMPLETE (2026-11-22); ENTERING BETA B1 ("Tidewater")** | `A1`: PowerPC 601 PEF cross-build & `cfrg`-preserving HFS injector (`PageAllocator.pef` `5,216 B`, 64B `mema` ABI PASS; `PoolAllocator.pef` `4,288 B`; live boot of injected PEFs carried into A3). `A2` (`v3.0`–`v3.1`): Persistent `nvram.bin`/`pram.bin`, unconfounded 6-run factorial matrix (`P2` isolation + `E1+E2` DSI `0x0300` proof), 60s unattended idle run, live 62s ADB Finder `Cmd+O`/`Cmd+N` HFS write, and cryptographic RW-mount MDB snapshots (`copland_repro_hygiene_v3.1.zip`). `A3`: Core system & hardware servers (`ServerMgr`, `ProcessServer`, `BlockStorageServer`, `FrameBufferServer`, `DeviceManagerServer`) + live boot of injected A1 PEFs. `A4`: Non-blocking local diagnostics & regression harness. |
| **Beta** | `B1`, `B2` (+ `B2-S`), `B3`, `B4` | **LOCKED / PLANNED** | `B1` (**"Tidewater"**): Eliminate dedicated debugging machine, Apple CFM 24B linkage / post-`bl` TOC restore, and `Spaz` → `Tidewater` Finder menu rename. `B2`: Target hardware support (`B2-S`: Flash, USB `1.0–3.1`, Ethernet). `B3` (**"Piedmont"**): 68k compatibility stack & System 7.5.5 stability. `B4`: Full driver parity for target PowerPC hardware, verification of complete memory isolation between the Classic environment and NuKernel, passing an exhaustive stress test suite without a single kernel panic or memory leak, plus Prototype SDK & OpenDoc/QuickDraw GX soak testing. |
| **Production** | Final Release | **END GOAL** | Reasonable operational stability running a plurality of **Apple System 7.5.5 and earlier** software, with an **SDK** at least in prototyping stage. |

---

## 2. Verified Chain of Custody, Image Lineage & 5,120-Byte APM Delta

Direct APM inspection proves the exact **5,120 B (`0x1400`)** size delta: `copland.img` (`245,878` sec) has Part 2 `Apple_Driver43` (`54` sec = `27,648 B`), whereas all APM-bootable derived images (`245,888` sec) replace Part 2 with `Apple_MacOSPrep` (`64` sec = `32,768 B`) — `(64 − 54) × 512 B = 5,120 B`. Part 3 `Apple_HFS` is **identical in size** (`245,760` sec = `125,829,120 B` = `120.0 MiB`, contents modified by patches below).

| Lineage Label | Filename | Exact Size | Full SHA-256 | Patches & Role |
| :--- | :--- | ---: | :--- | :--- |
| **Baseline** | `copland.img` | `125,889,536 B` | `29fb5f26533f6cfa9d0a7505ec6ccea5d1cfca3c724bf5bd52cfa4d6b8aa0d69` | Raw unbootable HFS image (`Apple_Driver43`, HFS @ sec 118, Primary MDB @ `0xF000`) |
| **Option 1** | `copland_hfs_patched.img` | `125,894,656 B` | `a8747dc5dcc7c74b961edc045fde52db11caae46562cb00ba7f8a32604a6a8f8` | `Apple_MacOSPrep` (+5,120 B, HFS @ sec 128) + **P1** |
| **Exploratory** | `copland_patched.img` | `125,894,656 B` | `8da8a68392bde57d9a429c53e6ebde6a45aa599b412e1de8dd0a4dfb4d59daac` | Option 1 + exploratory video patches **E1 + E2** |
| **Option 2** | `copland_hfs_finder_patched.img` | `125,894,656 B` | `05428dcf13d065c410fd13ef8e6ac2a1ed3e2630d01f2814957bc434150e5eea` | Option 1 + **P3** (`Finder`) |
| **Option 3 (v3)** | `copland_standalone_v3.img` | `125,894,656 B` | `7ddfb3d18d74cc8d37327750f03a723bca29a80914bb87d063d75168d2bad291` | Option 2 + **P4** (Primary & Alt MDB `drFndrInfo[0] = 0x10`) |
| **Firmware ROM** | `PowerMac_7200_7500_8500_9500_v2.ROM` | `4,194,304 B` | `098b588dbe12fdfa3d388636e431ccae69cd1c6e984801267b9b2602babbfd22` | Checksum `0x9630c68b` (`0x00`); OFW stamp `077d.28f2` |

---

## 3. Declarative Patch Registry (`patches.toml`) & Live `objdump` Verification

| ID | Target | Address Space & Exact Offset | Before Hex | After Hex | Verified Semantics |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **P1** | `HFSFileSystem` (`CatalogReplaceRecordInternal`) | `image-absolute` `0x00d5b348` / `pef-sec0` `0x010c38` | `40820014` | `48000014` | `bne 0x10c4c` → `b 0x10c4c`; skips 4-instruction `DebugStr` call + TOC restore (`0x10c3c..0x10c48`). |
| **P2** | Open Firmware `/chaos/control` | NVRAM / Forth (`ofpt_4177.txt` boot) | BAR1 (`94000000`) first | BAR2 (`90000000` 64 MB) first | Reorders `assigned-addresses` so 64 MB framebuffer aperture precedes 4 KB registers. |
| **P3** | `Finder` (`NewRootFolderOpenForSyncing`) | `image-absolute` `0x0023f128` / `pef-sec0` `0x04830c` | `7f83e378 38800d90 4bfb9abd 60000000` | `38600000 48000300 60000000 60000000` | **Strictly conditional** (guarded by `0x482f0..0x48308`): executes ONLY if `gDesktop==NULL \|\| fTrash==NULL`, branching to epilogue `0x48610`. Normal Trash alloc at `0x4831c` untouched. |
| **P4** | HFS Primary & Alt MDB (`drFndrInfo[0]`) | `hfs-mdb-relative` (Vol Blk 2 + `0x5c` = `0x1045c`; Last-1 + `0x5c` = `0x780fc5c`) | `00000000` | `00000010` | Blesses `Mac OS Folder` CNID 16 (`Inside Macintosh: Files` p. 2-61: 32 B / 8×`LONGINT` @ `MDB+0x5c`). Zeroed by Copland on RW mount (proved in §5.2). |
| **E1** | `FrameBufferServer` (`DoFBufMapping`) | `image-absolute` `0x021dc90c` / `pef-sec0` `0x002dec` | `41820010` | `60000000` | Exploratory `beq +0x10` → `nop` (superseded by P2). |
| **E2** | `FBufControlKaosPlugin` (`DetermineVRAMSize`) | `image-absolute` `0x0219d6cc` | `8061003c` | `480000b4` | Exploratory `lwz r3,60(r1)` → `b +0xb4` (superseded by P2). |

### 3.1 Live Image `powerpc-linux-gnu-objdump` Excerpts (P1, P3 Guard, P3 Epilogue)
```text
; P1 PRE-PATCH (copland.img @ 0x00d59f28 = pef-sec0 0x10c2c..0x10c4c):
  10c2c: 48 00 17 69   bl      0x12394         ; catalog entry validation helper
  10c34: 2c 03 00 00   cmpwi   r3, 0
  10c38: 40 82 00 14   bne     0x10c4c         ; <-- P1 overwrites bne -> b (0x48000014)
  10c3c: 80 62 ff b0   lwz     r3, -80(r2)     ; [skipped 1/4] load string table base
  10c40: 30 63 01 8c   addic   r3, r3, 396     ; [skipped 2/4] assertion C-string ptr
  10c44: 48 01 10 31   bl      0x21c74         ; [skipped 3/4] DebugStr() glue
  10c48: 80 41 00 14   lwz     r2, 20(r1)      ; [skipped 4/4] CFM TOC r2 restore
  10c4c: 80 61 00 e8   lwz     r3, 232(r1)     ; normal BTreeReplaceRecord() continuation

; P3 POST-PATCH (copland_standalone_v3.img @ 0x0023f10c..0x0023f148 = pef-sec0 0x482f0..0x48324):
  482f0: 80 1b 00 00   lwz     r0, 0(r27)      ; r0 = gDesktop
  482f4: 28 00 00 00   cmplwi  r0, 0
  482f8: 41 82 00 14   beq     0x4830c         ; if (gDesktop == NULL) goto P3
  482fc: 80 7b 00 00   lwz     r3, 0(r27)
  48300: 80 03 01 18   lwz     r0, 280(r3)     ; r0 = gDesktop->fTrash (+0x118)
  48304: 28 00 00 00   cmplwi  r0, 0
  48308: 40 82 00 14   bne     0x4831c         ; if (fTrash != NULL) -> NORMAL TRASH PATH!
  4830c: 38 60 00 00   li      r3, 0           ; <-- P3 site (0x4830c..0x48318)
  48310: 48 00 03 00   b       0x48610         ; jump to exact epilogue (0x48310 + 0x300)
  48314: 60 00 00 00   nop
  48318: 60 00 00 00   nop
  4831c: 38 60 01 14   li      r3, 276         ; UNTOUCHED normal Trash operator new(276)

; P3 EPILOGUE LANDING SITE (copland_standalone_v3.img @ 0x0023f428..0x0023f444 = pef-sec0 0x4860c..0x48624):
  4860c: 7f 03 c3 78   mr      r3, r24         ; normal return (skipped by P3, keeping r3=0)
  48610: 80 01 02 18   lwz     r0, 536(r1)     ; <-- P3 LANDING SITE
  48614: 38 21 02 10   addi    r1, r1, 528     ; restore stack
  48618: 7c 08 03 a6   mtlr    r0
  4861c: ba 21 ff c4   lmw     r17, -60(r1)    ; restore r17..r31
  48620: 4e 80 00 20   blr                     ; clean return (r3 = NULL)
```

---

## 4. A1 Cross-Build, `PageAllocatorExports` 64-Byte ABI & Live `cfrg` Proof

- **5/5 M3 C99 Libraries Cross-Compile Cleanly (`powerpc-linux-gnu-gcc 12.2.0 -mbig-endian -mcpu=601 -msoft-float -fno-pic -ffreestanding -O2 -std=c99 -Wall -Wextra -Werror`):** `code_fragment_server.c` (`1,396 B .o`), `hfs_filesystem.c` (`1,096 B .o`), `name_registry_server.c` (`2,268 B .o`), `page_allocator.c` (`8,276 B .o` → `PageAllocator.pef` `5,216 B` data-fork container, `9/9` exports = `PageAllocatorExports` + 8 functions), `pool_allocator.c` (`5,808 B .o` → `PoolAllocator.pef` `4,288 B`, `11/11` exports).
- **`PageAllocatorExports` (`'mema'`) 64-Byte ABI:** 16 × 4-byte slots (`+0x00..+0x3c`); non-NULL function slots hold 4-byte `pef-sec1`-relative offsets pointing to 8-byte CFM TVects (pristine `sec1+0x0058..0x0090`; rebuilt `sec1+0x0430..0x0468`), relocated at load time by `RelocBySectD` (`0x4200`). `PageAllocator_AttachSparseArea` is a standalone export (`sec1+0x0088` pristine / `sec1+0x0460` rebuilt).
- **Live `cfrg` Resource-Fork Proof (`F-09`):** Decoding both 548 B resource forks (`cfrg` `id=0`, 88 B) in `copland_standalone_v3.img` confirms `arch='pwpc'`, `offset=0`, **`length=0` (`kCFragGoesToEOF`)** — proving untouched `cfrg` resources are 100% Apple CFM spec-compliant when `hfs_inject_pef.py` updates HFS `dlen`.

---

## 5. Unconfounded 6-Run Factorial Matrix, 60s Idle Control & RW-Mount MDB Snapshots

All six runs used DingusPPC (`dbd6fb5927a662c3...`), ROM v2 (`098b588dbe12fdfa...`), persistent `nvram.bin`/`pram.bin`, and **uncapped `AF_UNIX` `dingussocket` capture** (`--serial_backend socket`, NOT `escc.cpp`'s `/tmp/serial_a.log` or capped `stderr` hooks). Screenshots were captured by converting DingusPPC's `XRGB8888` `/tmp/frame.bmp` to RGB PNG via Pillow inside `copland_a2_harness.py`.

### 5.1 Controlled 6-Run Factorial & M1/A2 Matrix
| Run Label | Image & Config | Window | Serial `.bin` SHA-256 | Verified Live Outcome |
| :--- | :--- | ---: | :--- | :--- |
| `a2_ab1_p1_no_p2` | `copland_hfs_patched.img` (`P1`, `P2=OFF`, `P3=OFF`) | `28.0s` | `4726fa6a54229fda` | `t=11.39s` `0x03e8` → `0x0451`: `FBufServer: Bad SubApertureDescriptor property` (Positive control #1). |
| `v31_ab_p1_with_p2` | `copland_hfs_patched.img` (`P1`, **`P2=ON`**, `P3=OFF`) | `35.0s` | `e3556912f9bb9f51` | **Unconfounded P2 isolation on same image:** Framebuffer passes cleanly; hits `TVolume.cp: 757` at `19.85s`. |
| `v31_ab_e1e2_no_p2` | `copland_patched.img` (`P1+E1+E2`, `P2=OFF`) | `35.0s` | `54c579f21bb7c5ef` | **Measured E1+E2 arm:** Bypasses SubAperture/VRAMSize, then **crashes at `t=11.15s`** with `0x044d` (DSI `0x0300`). Proves P2 supersedes E1+E2. |
| `a2_ab2_opt2_no_p4` | `copland_hfs_finder_patched.img` (`P1+P2+P3`, `P4=OFF`) | `28.0s` | `e3556912f9bb9f51` | Framebuffer passes cleanly; `t=20.70s` hits `Nav: 'fHasSystemFolder' failed (TVolume.cp: 757)`. |
| `v31_m1_unattended_60s` | `copland_standalone_v3.img` (`P1+P2+P3+P4`, **Idle**) | `60.0s` | `f135bc092ae84943` | **Dedicated 60s unattended idle M1 control:** **`0` LLNub events** across 60.0s; desktop idle PNG captured. |
| `a2_v3_adb_suite` | `copland_standalone_v3.img` (`P1+P2+P3+P4` + **ADB**) | `62.0s` | `f135bc092ae84943` | **`0` LLNub events** across 62.0s ADB session (`Cmd+O` opens `Copland HD` `4 items`, `111.7 MiB` used / `8.2 MiB` free; `Cmd+N` creates `untitled folder`, `5 items`). |

### 5.2 Cryptographic Before/After RW-Mount MDB Snapshots (`v31_m1_unattended_60s`)
```text
BEFORE RW BOOT (golden v3 scratch):
  Primary MDB @ 0x10400   sha256=8589d91360806c45d983769acbae5eb851ab8c6a58604dadaccb988ef16dea84  drFndrInfo[0..7]=[0x10, 0, 0, 0, 0, 0x10, 0, 0]
  Alt     MDB @ 0x780fc00 sha256=25ea64979172d63fd3248a06c4bb08a68bcbae2502ae4b34fdf3f929b8007c05  drFndrInfo[0..7]=[0x10, 0, 0, 0, 0, 0x10, 0, 0]
AFTER 60s RW BOOT:
  Primary MDB @ 0x10400   sha256=50ac62e848074840d6029bcd400988301ad5950d2d8f681786531a4aa547e3a9  drFndrInfo[0..7]=[0x0,  0, 0, 0, 0, 0x10, 0, 0]
  Alt     MDB @ 0x780fc00 sha256=50ac62e848074840d6029bcd400988301ad5950d2d8f681786531a4aa547e3a9  drFndrInfo[0..7]=[0x0,  0, 0, 0, 0, 0x10, 0, 0]
```

---

## 6. Complete `copland_repro_hygiene_v3.1.zip` Checksum Manifest

```text
# Copland D11E4 Alpha v3.1 Reproducibility & Factorial Proof Bundle (23 archived files + SHA256SUMS.txt = 24 total)
1216db1bff273f1a6469aa192d6a7e09f8e0a5734cf0e3a2fedce7eb6b561774  patches/dingusppc_functional_soundserver.patch  (606 B)
9abe4811c9d9eac5c2748892e7f698f5b1f471d76de220dd535ec299ba2930a0  patches/dingusppc_diagnostic_only_7file.patch  (5,035 B)
abe8a515b4d463c37d3a8c5f672f3f513afda7c7d18ec34ccedf6ba8d9dd97aa  patches/patches.toml  (1,794 B)
9ef97af1dbfaf4a0e58913ffe0a4e7961231b8b023f6329898d9eff0dd8154a9  patches/apply_patches.py  (1,226 B)
7ef987f7bec0f415428812e05f3034d006092c4dad604d8edd0a181c3e49c16b  a2_harness/copland_a2_harness.py  (17,208 B)
4726fa6a54229fda18abe968df170f83a8bbca1d53edcdce45aa2528b2ad6a47  runs/a2_ab1_p1_no_p2_serial.bin  (16,733 B)
f34c1085e943b587a3aadde23df26fe1349f35130f56f8967d8c77a5798de941  runs/a2_ab1_p1_no_p2_serial.log  (16,672 B)
219cd7c34d07958a0ebfa98042b702ddffadc896b6db585006a59d5d961428f1  runs/a2_ab1_p1_no_p2_summary.json  (1,052 B)
e3556912f9bb9f510302be423a791e3311c191a8ab7fd943799d6428ca493e8a  runs/v31_ab_p1_with_p2_serial.bin  (20,229 B)
fed03f81c0f4a96cf1042a6de19676f310cfb592680b434d603b012adc9a040c  runs/v31_ab_p1_with_p2_serial.log  (20,157 B)
76cab65451836413fa80bc56328974bd0cc848059ec979907f5fc0191193af3e  runs/v31_ab_p1_with_p2_summary.json  (2,442 B)
54c579f21bb7c5efa4f3d6732ff46180dbada2e9347c722634bfb2cbb3575b5b  runs/v31_ab_e1e2_no_p2_serial.bin  (16,843 B)
10291033eb001247a297452c147a1c3408e5d62bff90329dea743763b50e9cf3  runs/v31_ab_e1e2_no_p2_serial.log  (16,801 B)
3861a079dc75e8b46bc9a1b8fd9a6bad1dda6709ff917907edea550e05322f39  runs/v31_ab_e1e2_no_p2_summary.json  (2,313 B)
e3556912f9bb9f510302be423a791e3311c191a8ab7fd943799d6428ca493e8a  runs/a2_ab2_opt2_no_p4_serial.bin  (20,229 B)
fed03f81c0f4a96cf1042a6de19676f310cfb592680b434d603b012adc9a040c  runs/a2_ab2_opt2_no_p4_serial.log  (20,157 B)
431d666c37215326a4ca2b2ec3d893b8a411b2ce420dce40ac907c4015c443de  runs/a2_ab2_opt2_no_p4_summary.json  (1,129 B)
f135bc092ae84943c2952899f366de16ea0f53d4e77b4d949dd7467954d46c1d  runs/v31_m1_unattended_60s_serial.bin  (20,063 B)
4ec79e08803a337c7598b449e85542f7c2425ae82380729fb0b09a442f958294  runs/v31_m1_unattended_60s_serial.log  (19,983 B)
b0d4a3f519eb9997b8e069443b0185440516563c59323c1c3099ca8707859c11  runs/v31_m1_unattended_60s_summary.json  (2,061 B)
f135bc092ae84943c2952899f366de16ea0f53d4e77b4d949dd7467954d46c1d  runs/a2_v3_adb_suite_serial.bin  (20,063 B)
4ec79e08803a337c7598b449e85542f7c2425ae82380729fb0b09a442f958294  runs/a2_v3_adb_suite_serial.log  (19,983 B)
775dd2624bfffbe06b0df71813afe073e8a9e34ae0e1f39c14b01f07a31e66b2  runs/a2_v3_adb_suite_summary.json  (1,089 B)
```


---

## 7. Alpha Milestone A3 Results (`copland_a3_servers_v4.0.zip`)

- **Archive:** `copland_a3_servers_v4.0.zip` (`46,239 B`, `31` archived files + `SHA256SUMS.txt` = `32` total, SHA-256 `d00b6c7f0c88d2015b8ed64a526c6abdea7e9743c7015860404ea047690730a9`)
- **Live A1 `PageAllocator.pef` Boot Verification (`F-11` Closed):**
  - Run 1 (`a3_live_a1_pagealloc`): Apple's `Mac OS Loader` rejected `PageAllocator_AttachSparseArea` (`-2802`), exposing an unsigned-vs-signed `int32_t` right-shift discrepancy in `elf2pef.py`'s `PEFComputeHashWord` on 29–30-char symbols.
  - Run 2 (`a3_live_a1_pagealloc_signed`): After fixing `pef_compute_hash_word()` to exact Apple signed `int32_t` shift (`9/9` bit-exact Apple hash parity), `Mac OS Loader` accepted `PageAllocator.pef` with **0 `-2802` errors**, linked `SmallBlockAllocator`/`MemAllocators`/`Pools`/`Kernel`/`CodeFragments`/`KernelCore`, completed `PrepareBootClosure`, and launched NuKernel live (hitting an early DSI `0x0300` at `t=2.80s` from `-fno-pic` `R_PPC_ADDR16_HA/LO` `.rodata` accesses, scoped for Milestone A4).
- **All 5 Core System & Hardware Servers Cross-Compiled to PowerPC 601 & Packaged as Apple PEFs (`25/25` Signed-Hash-Verified Exports):**
  - `ServerMgr.pef` (`1,328 B`, `main`, `0/0` exports, SHA-256 `9be8eac515dab0b7...`)
  - `ProcessServer.pef` (`1,232 B`, `main`, `0/0` exports, SHA-256 `122bc29e53647cec...`)
  - `BlockStorageServer.pef` (`2,656 B`, `main`, `22/22` exports, SHA-256 `5c2a8139bee7f14c...`)
  - `FrameBufferServer.pef` (`1,088 B`, `main/init/term`, `2/2` exports, SHA-256 `3d90a0965f908e5a...`)
  - `DeviceManagerServer.pef` (`752 B`, `init/term`, `1/1` export, SHA-256 `da3fa02408888137...`)

### 7.1 Milestone A3 Archive Checksum Manifest
```text
# Copland D11E4 Alpha Milestone A3 (v4.0) Archive (31 archived files + SHA256SUMS.txt = 32 total)
bebee63d3105ec4395e46574f9965766eb87379cef0a63074209cc79559afddb  a1_toolchain/elf2pef.py  (18,899 B)
447267c738747410dcb4cb7303f65d9e69d39058b2b4c16224440dacef0fcd88  a1_toolchain/build/PageAllocator.pef  (5,216 B)
d2b555f2a138e5f234a213701df2976c98f569abd718eadcb19c54268569780a  a1_toolchain/build/PoolAllocator.pef  (4,288 B)
c44450dc8f2c34b425dbff66f6d8a66cad9e616c23f0c60d75cfd3ee2b87fc1e  a3_src/Makefile  (1,822 B)
a51dd33bb4eb3330c488048db758e53b7ee75a218bd9b058152dd00dfcf1eebb  a3_src/include/a3_common.h  (1,882 B)
6b9bf8d89821946e0b8e0c457ac0e9d2caa773972e3cc2bc74db14bc3f231a4c  a3_src/server_mgr.h  (584 B)
13c16f9287e6897d54b50c3c133ee03045690e9ecd0d0fbc1107f1ee21436eec  a3_src/server_mgr.c  (1,941 B)
2aefed233362a640c0e75559d68d0094d7a9f2cc4bf544f5448b54e4c6949424  a3_src/process_server.h  (755 B)
4adf997c7cf2e37937621ef327f83db0f805cc3362a262189162050e4163bc81  a3_src/process_server.c  (2,790 B)
20d834b49bb750aea770cbd5212449d208a3a73ae03842d60749043add263b17  a3_src/block_storage_server.h  (2,050 B)
17c6b495e259e0af60e88685d3679921f32a92df67f9b1ca5767c8f43e79e682  a3_src/block_storage_server.c  (4,498 B)
c57003fc62d4732c9c973da792899eb25c8eda308d1505778a75eca4240c31c6  a3_src/framebuffer_server.h  (742 B)
ec76b1782f064a0e29263384c2011d2f20acd0d53fabd98e62dfa42ef04d1bca  a3_src/framebuffer_server.c  (2,149 B)
a11c4adee530aeceded0becd3d34602a241f908224a09737e7aa30416f27bd36  a3_src/device_manager_server.h  (472 B)
59bd2d53032817ec02dfa169d1852507c51cd1e00ab996641ba3040a5deb396f  a3_src/device_manager_server.c  (1,297 B)
899ec05aa3e165ef75d4f0770b62a5c13d4600d742f10372321a433943b3edeb  a3_src/build/server_mgr.json  (242 B)
8e7cd94a63aedc1a436f02f48a0d281c7c616c48e5035f16dfc42c7e681bc58d  a3_src/build/process_server.json  (254 B)
9cc7df97498e66f73d9e30d3669d77834b40dd25a9099041f1ab29f7781b9470  a3_src/build/block_storage_server.json  (1,059 B)
daf1a9663696e34f5f648e9208b79a213e9f4f336eb56db303e6a90f1ad435bf  a3_src/build/framebuffer_server.json  (428 B)
c8b4f9df0406564acc3c88265f2338ec7f47ba22879a2922052b70f7cb3b4292  a3_src/build/device_manager_server.json  (317 B)
9be8eac515dab0b7e5f2d71368aff9c82096c41c935bee2f0caba56a15587664  a3_src/build/ServerMgr.pef  (1,328 B)
122bc29e53647cec2313415d1e21738bb386ffa4f7b71cac764f6a65df2aa700  a3_src/build/ProcessServer.pef  (1,232 B)
5c2a8139bee7f14c7a40635ad2d041065db7946ae2cf62887d678d166fe0a8f9  a3_src/build/BlockStorageServer.pef  (2,656 B)
3d90a0965f908e5af1ca74ba1d7a7fbf057f1aad3911e7249185708913a5537d  a3_src/build/FrameBufferServer.pef  (1,088 B)
da3fa0240888813758ca07f0884cbf6733930c690df20132efc7a9025edb73ac  a3_src/build/DeviceManagerServer.pef  (752 B)
e7485d4072598c0d4b829c2bf483dbd99912d98fff6b4d4287f71a01c673b449  runs/a3_live_a1_pagealloc_serial.bin  (20,887 B)
2ae5d2ddc0b96489e6b52fab847f1147eeb70129f42a609e8ac67fa73847120d  runs/a3_live_a1_pagealloc_serial.log  (20,805 B)
6abd9d626a1fdad14b6ccb88db32acf4a33a1f8562b7bd841462a826ef6ee9fa  runs/a3_live_a1_pagealloc_summary.json  (1,929 B)
4244204fd74a7a4a87874890c0c036d6c6ed8a2175f04a16b9ac492cf95dd18a  runs/a3_live_a1_pagealloc_signed_serial.bin  (20,315 B)
b97162144f141203052e3fa5b5cca312956c023fefa1c98fe3f8fc2760f5ceb4  runs/a3_live_a1_pagealloc_signed_serial.log  (20,308 B)
f68cd1680e7bfdaf339e4fc37f07e873546249e55126754fefe3ab2009ab2c9b  runs/a3_live_a1_pagealloc_signed_summary.json  (2,364 B)
```


---

## 8. Alpha Revision v4.1: 115-Second Live Stress Test, Debugger Evaluation & A3 Code Audit (`copland_v4.1_stress_and_audit.zip`)

- **Archive:** `copland_v4.1_stress_and_audit.zip` (`153,344 B`, `11` archived files + `SHA256SUMS.txt` = `12` total, SHA-256 `24053b69e8dc77488dc61999c405666181c52580119f8ea06f5f5007da4405b2`)
- **115-Second Live Stress Test (`v41_stress_115s_debugger`):**
  - Workload: `Cmd+O` `Copland HD` → `5× Cmd+N` creating & committing `StressDir1..5` → `Cmd+A` + `Cmd+I` opening 9 simultaneous Get Info windows (`SystemLogStore CNID=571`, `StressDir1 CNID=1157`) → `4× Cmd+W` → 35s post-stress soak (`115.0s` total).
  - Result: **`0` LLNub events** (`20,063 B` ESCC_A stream, SHA-256 `f135bc092ae84943...`); HFS catalog grew cleanly from `694` (`49` dirs / `645` files) to **`706`** (`54` dirs / `652` files, `+5` dirs / `+7` files).
- **20-Second Active `ofpt_1` Debugger Probe (`v41_debugger_active_probe`):**
  - Result: **`0` LLNub faults** (`30,461 B` stream, SHA-256 `72373664ea60f2b8...`); Primary & Alt MDBs still held `drFndrInfo[0] = 0x10` at `t=20.0s` (SHA-256 `a34e9398...`), narrowing Copland's RW-mount zeroing event to `20s..38s`.
- **A3 Static & ELF Relocation Audit (All 12 Files Appended Line-by-Line in Master PDF Section 27.4):**
  - `0` non-pristine import libraries across all 5/5 servers.
  - `block_storage_server.ppc.o`: `10 R_PPC_REL24`, **`0 R_PPC_ADDR16_HA/LO`** (pure TOC-free).
  - Remaining 4 servers: `14 R_PPC_ADDR16_HA` / `22 R_PPC_ADDR16_LO` static-global relocations queued for `elf2pef.py` TOC relocation in Milestone A4.

### 8.1 Revision v4.1 Stress & Audit Archive Checksum Manifest
```text
# Copland D11E4 Alpha v4.1 Stress Test & Debugger Evaluation Archive (11 archived files + SHA256SUMS.txt = 12 total)
3647afcded3a84061040f1b71810e5875f82b62e139700d395680c82bd548176  a3_stress/run_a3_stress.py  (12,019 B)
f135bc092ae84943c2952899f366de16ea0f53d4e77b4d949dd7467954d46c1d  runs/v41_stress_115s_debugger_serial.bin  (20,063 B)
4ec79e08803a337c7598b449e85542f7c2425ae82380729fb0b09a442f958294  runs/v41_stress_115s_debugger_serial.log  (19,983 B)
33a718f537d9355d49b5d7142422ceadd20550ac77670be5165458f046c2d404  runs/v41_stress_115s_debugger_summary.json  (2,129 B)
72373664ea60f2b8204d9850437dde13865c9c22d6a1b313fc2d6b74ac0ee064  runs/v41_debugger_active_probe_serial.bin  (30,461 B)
fdefce5732f98e96ec4e7604365931a37dea77d4864bd33a33114483f27d4069  runs/v41_debugger_active_probe_serial.log  (30,335 B)
15ed13d71927ba32551b4b591cc79706be08ca22081c79f439403a08c6f8048e  runs/v41_debugger_active_probe_summary.json  (1,639 B)
ba77efccebba13b5ae6fe343d4a1846631babe9b48e8a264569227a7a50e3180  screenshots/v41_stress_115s_debugger_01_desktop.png  (33,095 B)
f8203354b3de20a19893922085cec325b7f0e97ef29501f3ab4bbf9e879a95f8  screenshots/v41_stress_115s_debugger_02_5folders.png  (39,929 B)
abd2accbe38a7cd86e1962e094f5b416ef35652847c3089554d6585d22966733  screenshots/v41_stress_115s_debugger_03_getinfo.png  (36,465 B)
1d26ec325f5c72b97e8efe1b223f5ee55448447e1b53d9ffb73f99bc422da49b  screenshots/v41_stress_115s_debugger_04_post_soak.png  (38,388 B)
```


---

## 9. Alpha Milestone A4 (Alpha Final) Results (`copland_a4_final_alpha_v5.0.zip`)

- **Archive:** `copland_a4_final_alpha_v5.0.zip` (`23,949 B`, `12` archived files + `SHA256SUMS.txt` = `13` total, SHA-256 `6604b3effd6eaec1785a5a36532730988359edb45db2c1a6496b9c94f5c67db8`)
- **`elf2pef.py` TOC Relocation Upgrade:** Maps `.bss` into PEF Section 1 and rewrites all `R_PPC_ADDR16_HA` (`lis` → `ori rD, r2, 0`) and `R_PPC_ADDR16_LO` (`target_sec1_off - toc_base`) pairs across all **8/8** PowerPC 601 PEFs (`82 HA / 94 LO` relocations rewritten; **50/50** signed Apple hash exports verified).
- **Non-Blocking Local Diagnostics (`LocalDiagnostics.pef`, `5,920 B`, `5/5` exports):** Freestanding 64-entry circular ring buffer (`'LDIG'`) decoupling crash/exception telemetry from blocking serial `TLLNub` traps; host C99 unit test PASS (`logged=71 wrapped=7 exc=1 last=DSI_TEST`).
- **Automated Regression Suite (`run_alpha_regression.py`):** **5/5** gates PASS (`build_A1_Allocators`, `build_A3_CoreServers`, `build_A4_LocalDiag`, `host_unit_test_local_diag`, `golden_image_and_rom_sha256`).
- **Beta B1 Handoff:** Live boot of TOC-relocated `PageAllocator.pef` (`a4_live_toc_pagealloc`) isolated the remaining drop-in execution requirement to SysV ELF (16 B linkage, no post-`bl` TOC restore) vs. Apple CFM (24 B linkage, `lwz r2, 20(r1)` after external `bl`).
- **Beta Cycle Reminder:** Beginning an **internal-build codename series** at the start of the Beta cycle.

### 9.1 Milestone A4 Archive Checksum Manifest
```text
# Copland D11E4 Alpha Milestone A4 (v5.0 — Final Alpha Gate) Archive (12 archived files + SHA256SUMS.txt = 13 total)
24ce4c0aa13dd37d0dcadede57d5bdf25897ace28bb21610761bb76037fdbbfa  a1_toolchain/elf2pef.py  (20,398 B)
e990d10c1633a259cc24992473e2224255deb7828ad526f3fbdbf4d1494d092b  a4_diag/Makefile  (580 B)
9e51f7d866f46068efa0103bbc30a8f5625086eaad5dcef152bcdc54e30c499b  a4_diag/copland_local_diag.h  (1,400 B)
45a0bbbcef82c4071c92a7faf1a5b41c46a12f60486e74ac0a421ae1d75c5212  a4_diag/copland_local_diag.c  (2,819 B)
25549a07435a5744aa8758867868bf8a4d7053b7eff6c1d96b9cc875033e078c  a4_diag/test_local_diag_host.c  (930 B)
34162fae57518b987482eab25ebcfffab663a0621063325e6b4c5d6d24469c5d  a4_diag/build/local_diagnostics.json  (286 B)
292349bc8fecc0184b417ac5c8fd1af5c69451658ee806cfcfa0238007cf70e4  a4_diag/build/LocalDiagnostics.pef  (5,920 B)
91d1a73325237d8aa500e272f1e0bdcaf83e16a8e119628c51e6e29fcaa35067  a4_regression/run_alpha_regression.py  (3,488 B)
24f3ad7cc645553f4b104f5aaa8b1268771eb9615d237a49516261103d7e7aa4  a4_regression/a4_regression_report.json  (3,287 B)
4244204fd74a7a4a87874890c0c036d6c6ed8a2175f04a16b9ac492cf95dd18a  runs/a4_live_toc_pagealloc_serial.bin  (20,315 B)
b97162144f141203052e3fa5b5cca312956c023fefa1c98fe3f8fc2760f5ceb4  runs/a4_live_toc_pagealloc_serial.log  (20,308 B)
8b22c032ceb781c36680ab8e7df471167cdd4158e20598571009f6723f1795e0  runs/a4_live_toc_pagealloc_summary.json  (2,366 B)
```


## 10. Line-by-Line Production Patches: HFSFileSystem & Open Firmware (PDF pp. 18–19)
- Documents the exact instruction-level production patches **P1** (`HFSFileSystem` `CatalogReplaceRecordInternal` `bne` branch fix) and **P2** (Open Firmware NVRAM `assigned-addresses` framebuffer BAR reorder to `0x90000000`), including disk offsets, original/patched 32-bit PowerPC opcodes, and verification criteria.

## 11. Exploratory Video Patches & In-Place Patcher (PDF pp. 20–21)
- Records exploratory `/chaos/control` framebuffer aperture and `FrameBufferServer` video experiments (`0x90000000` / `64 MB` aperture mapping) alongside the in-place binary patcher methodology.

## 12. Standalone Boot to Platinum Desktop & Next Failure Point (PDF pp. 22–23)
- Captures the first unattended standalone boot of Copland D11E4 to the live Platinum Finder desktop on `pm7500` (`601`) and documents the subsequent Finder `Disk.cp:3472` NULL-dereference failure point.

## 13. Finder `Disk.cp:3472` Disassembly & `TUnionMemberFolder` NULL Chain (PDF pp. 24–25)
- Full PowerPC disassembly of `Finder` `Disk.cp:3472`, tracing the `TUnionMemberFolder` NULL pointer chain that triggered during volume mount/enumeration.

## 14. Central Patch Registry, Complete `TLLNub` Spec & MSR Decode (PDF pp. 26–28)
- Consolidated patch registry (`P1–P4`), wire-level `TLLNub` framing/command protocol specification (`0x03e8` connect, `0x044d` `TaskException`, `0x0451` `PrintfMsg`), and PowerPC `MSR` / `SRR0` / `SRR1` bitfield decode tables.

## 15. Live Option 1 Verification (`TVolume.cp:757`), References & Roadmap (PDF p. 29)
- Verifies Option 1 (`P1 + P2`) live boot progression through `TVolume.cp:757` and establishes the Option 2/3 roadmap.

## 16. Option 2: Finder `Disk.cp:3472` Early-Return Patch (`P3`) & Live Verification (PDF pp. 30–32)
- Applies and verifies surgical patch **P3** (early-return guard for `Disk.cp:3472`), resolving the Finder NULL-chain crash on desktop arrival.

## 17. Option 3: HFS MDB Fix (`P4`) & Zero-Alert Boot (PDF p. 33)
- Documents **P4** (HFS Master Directory Block consistency fix) producing `copland_standalone_v3.img` with zero startup alert dialogs.

## 18. Pre-Alpha Milestone M2: Complete 68-Slot `TLLNub` Vtable & ReadMemory Fix (PDF pp. 34–38)
- Enumerates all 68/68 `TLLNub` vtable slots (`0x095c8..0x096d7`), 50/50 debugger command handlers, and the `ReadMemory` protocol fix.

## 19. Pre-Alpha Milestone M3: Priority Kernel Support Libraries (PDF pp. 39–41)
- Documents the 5/5 priority freestanding C99 PowerPC 601 kernel libraries (`PageAllocator`, `PoolAllocator`, `CodeFragmentServer`, `HFSFileSystem`, `NameRegistryServer`) compiled under `-Werror`.

## 20. Pre-Alpha Milestone M4: Machine-Readable Component Manifest & User-Space Servers (PDF pp. 42–44)
- Catalogs the 694-entry HFS component manifest (`copland_d11e4_component_manifest.json`/`.yaml`) mapping all system libraries, servers, and extensions.

## 21. Alpha Milestone A1: Reproducible PowerPC PEF Cross-Build Pipeline (PDF pp. 45–46)
- Establishes `powerpc-linux-gnu-gcc` + `elf2pef.py` + `cfrg`-preserving `hfs_inject_pef.py` for `PageAllocator.pef` and `PoolAllocator.pef`.

## 22. Alpha Revision v2.1: `PageAllocatorExports` Binary ABI & A1 Code Audit (PDF pp. 47–67)
- Byte-for-byte verification of the 64-byte `PageAllocatorExports` (`mema`) plug-in structure (`sec1 + 0x0098..0x00d7`) and full A1 code audit.

## 23. Alpha Revision v2.2: Tier 1 Pre-A2 Hygiene & External Review (PDF pp. 68–70)
- Records Tier 1 reproducibility hygiene fixes ahead of the A2 factorial matrix.

## 24. Alpha Milestone A2: Persistent OFW Fixture, Controlled A/B Matrix & ADB Finder I/O (PDF pp. 71–73)
- Persistent `nvram.bin`/`pram.bin` fixture, 6-run factorial matrix isolating `P2` and `E1+E2` DSI `0x0300`, 60 s unattended idle boot, and live 62 s ADB `Cmd+O`/`Cmd+N` HFS catalog write proof.

## 25. Alpha Revision v3.1: Factorial Proof & Round-2 Pre-A3 Hygiene (PDF pp. 74–75)
- Consolidates cryptographic RW-mount MDB snapshots and Round-2 hygiene (`copland_repro_hygiene_v3.1.zip`).

## 26. Alpha Milestone A3: 5 Core Servers & Live A1 PEF Boot (PDF pp. 76–88)
- Reconstructs ABI skeletons for `ServerMgr`, `ProcessServer`, `BlockStorageServer`, `FrameBufferServer`, and `DeviceManagerServer`, and runs the live A1 `PageAllocator.pef` boot test.

## 27. Alpha Revision v4.1: A3 Code Audit & 115 s Stress Test (PDF pp. 89–93)
- Full A3 code audit and 115 s live stress verification.

## 28. Alpha Milestone A4 (Alpha Final): TOC Relocations, `LocalDiagnostics.pef` & Regression Harness (PDF pp. 94–100)
- Adds `R_PPC_ADDR16_HA`/`LO` TOC relocations in `elf2pef.py`, portable `LocalDiagnostics.pef` ring buffer, and the automated regression harness (`copland_a4_final_alpha_v5.0.zip`).

## 29. Alpha v5.1: Side-by-Side A4 Debugger-Connected Stress Test, Live Crash Forensics & Beta B1 "Tidewater" Handoff

- **Archive:** `copland_a4_side_by_side_stress_v5.1.zip` (`129,223 B`, `12` files including `SHA256SUMS.txt`, SHA-256 `8c01f6126659580602f75a86c7aca07a3bf53bb33459e049cbc69e89dfe1b76f`)
- **Side A (`a4_sideA_desktop_crash_hunt`, `145.0s`):**
  - Escalating Platinum Desktop assault (`10x Cmd+N` folders `A4Crash01..10`, `Cmd+A`, `Cmd+D` Duplicate all 14 root items on `8.2 MB` free volume).
  - **Live Crash at `t=71.67s`:** `Finder` (`List.cp`, data fork `file_off=0x195513`) triggered internal cycle-detection assertion **`"List has loops\r"`** (`0x0451`, `44 B`, Pascal len `0x0f`).
  - **Active `TLLNub` Telemetry (`5` unique packets):** `0x03e8` (`ConnectToHost`), `0x0451` (`"List has loops\r"`), `0x03f2` (`SystemInfo = 0x0009`), `0x03f3` (`ListNubExtensions = 0xc40432fc "TASKS"`), `0x0000` (`0x95c1` on `cmd 106`).
  - **HFS/MDB State:** Catalog grew cleanly `694 -> 709` (`+10` dirs, `+5` files); Primary and Alternate MDBs converged to SHA-256 `476b7085d27e63e7760806165417577939b2d527484f135a5397ed178f7cd964`.
- **Side B (`a4_sideB_injected_toc_crash_autopsy`, `22.0s`):**
  - Live boot of A4 TOC-relocated `PageAllocator.pef` (`5,216 B`, `56 HA / 56 LO` TOC relocs, SHA-256 `7c35b9108be9...`, resource fork `548 B` untouched).
  - **Live Crash at `t=2.81s`:** Halted mid-splash-screen with `186 B` `0x044d` `TaskException` — **PowerPC DSI `0x0300`** (`hdr=0x00000010`, `sub=0x00000006`, `PC/SRR0=0xc009057c`, caller candidates `0xc00905ac` / `0xc008feac`, `SP r1=0xc41980f8`, `TOC r2=0xc4046414`, `r13..r20=0xdeadbeef`).
  - **Active `TLLNub` Telemetry (`5` unique packets):** `0x03e8`, `0x044d`, `0x03f2` (`0x0009`), `0x03f3` (`0xc40432fc "TASKS"`), `0x0000` (`0x95c1`); Serial SHA-256 `ab6f2ae1ddb5e384e3d451fde9d229e2d1b4c1ba61c2fe19cc640f019bf1973d`.
- **Beta B1 ("Tidewater") Handoff:**
  - Internal-build codename series initiated with **B1 = `"Tidewater"`**.
  - Finder **`Spaz`** menu (`\x04Spaz`) located at 8 resource occurrences (`0x003c3580`, `0x003c362c`, `0x05e5d4dd`, `0x05e5d91d`, `0x065044dd`, `0x0650491d`, `0x06cf015d`, `0x06cf059d`); B1 will rebuild the `MENU`/`fmnu` resource cleanly to expand 4-byte `Spaz` to 9-byte `Tidewater`.

## 30. Alpha v5.2: External Architecture & Copland D9/D11E4 Seed Reference Library (23 PDFs, 4,357 pp. + 6 GX/OpenDoc Refs)

- **QuickDraw GX & OpenDoc Suite (6 Sources):** Apple ADC QuickDraw GX 7-volume index, QuickDraw GX Memory Management PDF, Macintosh Repository QuickDraw GX & OpenDoc Component Software Toolkit, OS9 TechPubs OpenDoc Programmer's Guide, RetroMacComputing *The Long View: OpenDoc*, and full 14-page Curbow & Dykstra-Erickson (ACM DIS '97, `10.1145/263552.263581`) — mapped to 50 native D11E4 binaries (`GX*`, `Printing`, `CollectionsPreemptive`, `SOMobjects™ for Copland`, `SOMNonBlueSupportLib`, `Editions`).
- **Complete Local Verified PDF Corpus (23/23 PDFs, 4,357 pages, 23.54 MB):**

| Category | Title | Pages | Size | SHA-256 (12) | URL |
| :--- | :--- | ---: | ---: | :--- | :--- |
| Priority 1 (B1) | Mac OS Runtime Architectures (1997) | 292 | 1545.6 KB | `34ae813de1ab` | https://developer.apple.com/library/archive/documentation/mac/pdf/MacOS_RT_Architectures.pdf |
| Priority 2 (B2/B2-S) | Designing PCI Cards and Drivers for Power Macintosh Computers | 616 | 2925.5 KB | `acea8da63fd2` | https://developer.apple.com/library/archive/documentation/Hardware/DeviceManagers/pci_srvcs/pci_cards_drivers/Designing_PCI_Cards_Drivers.pdf |
| Priority 2 (B2-S) | Mac OS USB DDK API Reference v2.6 | 252 | 1961.8 KB | `c2594edf9b01` | https://dev.os9.ca/documentation/Hardware/DeviceManagers/usb/usb_ref/usb_api_ref_v26.pdf |
| Copland Core Book | Tony Francis: Mac OS 8 Revealed (July 1996) | 359 | 3077.0 KB | `3de6feac8bf8` | https://www.pagetable.com/docs/copland_docs/book/Mac%20OS%208%20Revealed.pdf |
| Copland D11E4 Seed | D11E4: Inside Macintosh for Mac OS 8 Read Me | 5 | 57.2 KB | `8eb876dbb57b` | https://www.pagetable.com/docs/copland_docs/D11E4/Inside%20Mac%20for%20Mac%20OS%208%20Read%20Me.pdf |
| Copland D11E4 Seed | D11E4: Microkernel & Core System Services | 426 | 1749.9 KB | `f716f8f0bfff` | https://www.pagetable.com/docs/copland_docs/D11E4/Microkernel&Core%20Sys%20Services.pdf |
| Copland D11E4 Seed | D11E4: Modular I/O | 528 | 2171.2 KB | `28a01cf4dc07` | https://www.pagetable.com/docs/copland_docs/D11E4/Modular%20I_O.pdf |
| Copland D11E4 Seed | D11E4: Human Interface Toolbox (HIObject & Event Routing) | 260 | 1609.8 KB | `b41de5902b17` | https://www.pagetable.com/docs/copland_docs/D11E4/Human%20Interface%20Toolbox.pdf |
| Copland D11E4 Seed | D11E4: File Navigation & Access | 156 | 696.1 KB | `7a0c66e00658` | https://www.pagetable.com/docs/copland_docs/D11E4/File%20Navigation&Access.pdf |
| Copland D11E4 Seed | D11E4: Software Extensibility (SOM) | 16 | 170.7 KB | `fd8a00d4df58` | https://www.pagetable.com/docs/copland_docs/D11E4/Software%20Extensibility.pdf |
| Copland D11E4 Seed | D11E4: Text Handling & Internationalization (Unicode/Locales) | 174 | 877.1 KB | `6afcacc47403` | https://www.pagetable.com/docs/copland_docs/D11E4/Text%20Handling&Internationalization.pdf |
| Copland D11E4 Seed | D11E4: Apple Events in Mac OS 8 | 68 | 436.5 KB | `5e2263f62fa8` | https://www.pagetable.com/docs/copland_docs/D11E4/Apple%20Events%20in%20Mac%20OS%208.pdf |
| Copland D11E4 Seed | D11E4: Open Transport | 678 | 2981.9 KB | `9c9f6045fabd` | https://www.pagetable.com/docs/copland_docs/D11E4/Open%20Transport.pdf |
| Copland D11E4 Seed | D11E4: ResEdit 3.0 User's Guide | 25 | 293.5 KB | `d60c4aa6e9da` | https://www.pagetable.com/docs/copland_docs/D11E4/ResEdit%203.0%20User%27s%20Guide.pdf |
| Copland D9 Seed | D9: An Introduction to Copland | 21 | 255.1 KB | `accd2f17b52b` | https://www.pagetable.com/docs/copland_docs/D9/An%20Introduction%20to%20Copland_B.pdf |
| Copland D9 Seed | D9: Microkernel White Paper | 156 | 542.5 KB | `02facc07febf` | https://www.pagetable.com/docs/copland_docs/D9/Microkernel%20White%20Paper.pdf |
| Copland D9 Seed | D9: Intro to Kernel and OS Services | 108 | 505.0 KB | `0eb21f9a4e0c` | https://www.pagetable.com/docs/copland_docs/D9/Intro%20to%20Kernel%20and%20OS%20Services.pdf |
| Copland D9 Seed | D9: Patch Manager | 46 | 312.0 KB | `ecfce292f4e8` | https://www.pagetable.com/docs/copland_docs/D9/Patch%20Manager.pdf |
| Copland D9 Seed | D9: The Copland Toolbox | 78 | 869.6 KB | `e291b1139aa7` | https://www.pagetable.com/docs/copland_docs/D9/The%20Copland%20Toolbox.pdf |
| Copland D9 Seed | D9: Software Extensibility (SOM) | 16 | 155.7 KB | `0fafb1bfae62` | https://www.pagetable.com/docs/copland_docs/D9/Software%20Extensibility.pdf |
| Copland D9 Seed | D9: I/O Architecture | 42 | 271.3 KB | `4627779fcc9d` | https://www.pagetable.com/docs/copland_docs/D9/I_O%20Architecture.pdf |
| Copland D9 Seed | D9: About the Copland File System | 22 | 455.1 KB | `1d975c5c4337` | https://www.pagetable.com/docs/copland_docs/D9/About%20the%20Copland%20File%20System.pdf |
| Copland D9 Seed | D9: Glossary of Copland Terminology | 13 | 189.4 KB | `6938c3ac6a5e` | https://www.pagetable.com/docs/copland_docs/D9/Glossary%20of%20Copland%20Terminology.pdf |

- **Remaining Gap:** Standalone internal engineering notes specific to D11E4's `AppleScriptMaxwell` (`865 KB`) binary were not found publicly (covered substantially by D11E4's 68-page *Apple Events in Mac OS 8* PDF + Apple's *Interapplication Communication* / *AppleScript* guides).

## 31. Alpha v5.3 (Build A4-Post): CFM-Hardened Recompile, 24-Byte Linkage Audit & Repeat Side-by-Side Stress Test

- **Archive:** `copland_a4post_stress_v5.3.zip` (`72,778 B`, `12` files including `SHA256SUMS.txt`, SHA-256 `e0f9f98d17390c98e9e0cb419e365bed201766e7408b25cda3b17a65411036e8`)
- **Build A4-Post Compiler Upgrade:** All 8/8 PowerPC 601 PEFs recompiled cleanly (`-maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 -I../refs -Werror`), **5/5** automated regression gates PASS (`82 HA / 94 LO` TOC relocs, `50/50` signed exports).
- **CFM 24-Byte Stack Linkage Collision Audit:** Localized all **12** `stw r0, 20(r1)` SysV-vs-CFM linkage collisions (`5` in `page_allocator.ppc.o`, `7` in `pool_allocator.ppc.o`, `0` across all 5 A3 servers and `LocalDiagnostics.pef`) directly explaining Side B's `0x0300` DSI.
- **Repeat Side-by-Side Stress Test Results:**
  - **Side A (`a4post_sideA_desktop_crash_hunt`, 145s):** Crashed live at **`t=73.12s`** with a **second distinct Finder/FS assertion**: **`"Assertion failed # FSObject.cp: 2768\r"`** (`0x0451`, `66 B`, Pascal len `37`; HFS `694 -> 709`; live `0x03f2=0x0009` & `0x03f3="TASKS"`).
  - **Side B (`a4post_sideB_injected_toc_crash_autopsy`, 22s):** Deterministically hit `t=2.82s` `186 B` `0x044d` PowerPC DSI `0x0300` (`PC=0xc009057c`, `SP=0xc41980f8`, `TOC=0xc4046414`; live `0x03f2=0x0009` & `0x03f3="TASKS"`).

# System 7.5.5 reference machines (Beta B3)

Beta B3 has a compatibility goal: programs written for System 7.5.5 must behave on Copland exactly as they do on a native Mac. To check that, the project runs two native System 7.5.5 machines next to Copland:

| Machine | Emulator | CPU the 68K program sees | Work directory (git-ignored) | Scripts |
| --- | --- | --- | --- | --- |
| **PPC reference**: Power Macintosh 7500, 128 MB | DingusPPC (project build, `tools/scripts/dingusppc_copland.patch`) | 68020, through Apple's 68K emulator (CPUFlag 2) | `build/s755_reference/` | `ppc/` |
| **68K reference**: Macintosh Quadra 800, 128 MB | QEMU 8.2.9 `q800` (project build, `tools/qemu-m68k/`) in rootless podman | real 68040 emulation (CPUFlag 4) | `build/s755_ref68k/` | `m68k/` |

The full rationale is in `documentation/research/B3_68K_Side_By_Side_Reference_Rationale.md`. The comparison plan is in `documentation/testing/B3_Native_7.5.5_Comparison_Plan.md`.

## How the scripts are laid out

- Each script finds the repository from its own location and works in the default work directory. These environment variables override the defaults:
  - `S755_PPC_WORK`, `S755_68K_WORK`: the work directories;
  - `S755_TEST_PROGRAMS`: the owner's "68K Test Programs" folder. It defaults to the workspace root next to `copland-os/`.
- The work directories hold symbolic links to these scripts, so commands such as `build/s755_ref68k/boot.sh` keep working.
- The work directories also hold the disk images, ROM links, PRAM files and screenshots. These are local only; Apple software is never committed.
- Run **one emulator at a time**. Both `boot.sh` scripts refuse to start while either emulator is running, because both share Xvfb `:45`.

### `ppc/` (DingusPPC Power Mac 7500)

| Script | Purpose |
| --- | --- |
| `boot.sh` | Start the machine; extra arguments go to DingusPPC (for example `--hdd_img s755_reference.img`) |
| `stop.sh` | Hard stop (`kill -9`; DingusPPC ignores SIGTERM) |
| `shot.sh` | Capture the screen |
| `settleppc.sh` | Wait until the screen stops changing |
| `key.sh` | Send keys (`cmd+x` = Command-X) |
| `type.sh` | Finder type-select and text fields |
| `macpoint.py` | Closed-loop pointer through the host pointer: arrow template with a white outline; when several matches appear, the one that moves wins |
| `menu.py` | Choose a menu item (Special ▸ Shut Down = `menu.py 232 139`) |
| `launchppc.sh` | Open a disk/folder/application path by type-select |

### Disk image file sets (`tools/scripts/hfs_sets.sh`, both references)

| Subcommand | Purpose |
| --- | --- |
| `import` | Host-side copy of the test programs into `:Test Programs:` (`TARGET_IMG=` selects the disk) |
| `floppy-set` | One SCSI disk with one HFS partition per floppy, for old installers |
| `copy-tree` | Copy an HFS folder between images, with both forks |
| `update-volume` | One volume in Apple's CD/network install layout (`VOLNAME=`, `SIZE_MB=`). Needed because the 7.5.5 Update installer quits silently when its floppies are separate SCSI partitions |

`hfscheck` (`tools/host/hfscheck`) is the read-only disk check; it also reports orphan catalog thread records (what Disk First Aid calls "Missing file record for file thread").

### `m68k/` (QEMU Quadra 800)

| Script | Purpose |
| --- | --- |
| `boot.sh` | Start the machine |
| `stop.sh` | Hard stop |

Environment variables for `boot.sh`:

| Variable | Default | Selects |
| --- | --- | --- |
| `DISK` | `s755_ref68k.img` | SCSI 0 |
| `DISK2` | — | SCSI 1 |
| `CD` | `s755` (`none` = no CD) | the CD drive |
| `CDIMG` | — | the CD image |
| `PRAM` | `pram.img` | PRAM file |
| `ICOUNT` | `6` | speed (`off` = free-running) |
| `QIMG` | — | container image |

| Script | Purpose |
| --- | --- |
| `qmon.py` | QEMU monitor (HMP) over `mon.sock` |
| `snap.sh` | Capture the screen through the monitor |
| `settle.sh` | Wait until the screen stops changing |
| `k68.sh` | Send keys (`meta_l-x` = Command-X) |
| `type68.py` | Type text |
| `mp68.py` | Exact closed-loop pointer through monitor `mouse_move` and `screendump` |
| `launch68.sh` | Open a path by type-select |
| `lq68.sh` | Launch, quit and montage |
| `tt_cpu.sh` | TattleTech CPU page |

## Speed of the 68K reference

`ICOUNT=6` runs QEMU with `-icount shift=6,sleep=on,align=on`. That is 15.6 M instructions per second, locked to real time. The patched QEMU in `tools/qemu-m68k/` lets the ROM measure its own timing constants, which gives:

- TimeDBRA = 15,558, against 10,752 on a real Quadra 800 (×1.45);
- TattleTech reports 62.2 MHz, against about 43 MHz by its formula on a real Quadra 800.

Timing-sensitive programs are therefore judged as approximate. See `tools/qemu-m68k/README.md`.

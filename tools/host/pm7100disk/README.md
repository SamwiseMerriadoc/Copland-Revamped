# pm7100disk: the Power Macintosh 7100/80 disk image

The Copland images that `goldenpatch` builds are for PCI machines, which start them from Open Firmware. The Power
Macintosh 7100/80 (NuBus) has no Open Firmware: its ROM starts a disk the classic way, and the disk needs a few
things more. `pm7100disk` adds them to a finished Power Macintosh 7500 image.

## What it changes, and why

| change | why |
|---|---|
| The `Apple_Driver43` partitions of a Mac OS 7.5.5 disk are appended and listed in block 0 and the partition map | the ROM loads the disk driver from the disk |
| `System` gets `itlc` 0 and `KCHR` 0 from the Mac OS 7.5.5 `System` | the ROM's start-up code needs them |
| `nvrm` 0 of the Mac OS Loader gets the loader's own boot settings (its `ofpt` resources) | these machines keep no Open Firmware settings |
| Boot block, offset 0x1B0 of the HFS partition | skips a check that stops the start |
| `pmBootSize` of the `Apple_MacOSPrep` entry | so that it includes the boot script's closing NUL |
| The two early buffers of the kernel-resident pool go back to 1 MB each | the larger ones ([F-28](../../../documentation/failures/F-28_pci-boot-above-340mb.md)) do not fit on this machine, which cannot hold enough memory to need them |
| `filStBlk` and `filRStBlk` of the catalog's file records are cleared | as the last step of `goldenpatch` does |

The files are rewritten inside the image without `hfsutils`, and their dates stay. The same inputs give the same
output.

## What you bring

- A Power Macintosh 7500 Copland image, as `goldenpatch` or the project's patcher makes it.
- A disk image of your own Mac OS 7.5.5 disk, with an Apple partition map, an Apple disk driver (`Apple_Driver43`)
  and a System Folder. It is only read.

No Apple code or data is part of this program or of this repository.

## Use

```bash
make build
tools/scripts/build_pm7100.sh <pm7500 image> <Mac OS 7.5.5 disk image> <out image>
```

The script refuses to write over one of its inputs and puts the output in place only when it is complete. The
program itself (`build/Release/tools/host/pm7100disk`) takes the same three names and never replaces a file.

Tests: `tests/unit/test_pm7100disk.c` (made-up data, no images needed).

# What a disk built by Power Patcher starts with

The built form of the two 68K programs in [`source/boot/selfstart/`](../../../source/boot/selfstart/),
our own code (MIT licence). Power Patcher downloads them with its other patch files and puts them on
every disk it builds. They hold no Apple bytes.

| File | Bytes | SHA-256 | What it is |
|---|---|---|---|
| `SelfStartLoader.bin` | 776 | `7e64e0ec90947ce302bb9d7f886066d25ae23ca323dde076c6e95e29a22d6b04` | the type-1 driver the ROM calls; it loads the SCSI Manager 4.3 driver of the same disk |
| `SelfStartBoot2.bin` | 1,616 | `50c7499e8920f07f904fbc57ffac722814638622610a5fe17bdecb00b0e77a03` | the code of `'boot'` 2 (Open Firmware Macs), without the settings table: Power Patcher appends the table when it builds a disk |

Build them (needs the m68k binutils, `m68k-linux-gnu-as`; a normal build of Power Patcher does not):

```
make -C tools/power-patcher selfstart
```

After a change, update the two SHA-256 values here and in `tools/power-patcher/gp_core.c`.

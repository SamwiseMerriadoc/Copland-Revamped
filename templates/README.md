# Developer templates

Two starting points for native programs on Copland D11E4, as the B4 plan asks (owner decision, 2026-12-02). Both are C99 for the PowerPC 601. They are built the same way as the project's own system programs: a cross-compiler makes an ELF object, `elf2pef` turns it into a PEF fragment, and `mkcfmapp` packages that as a Macintosh program.

| Template | What it is | Modelled on | Where it goes |
| --- | --- | --- | --- |
| [`control-panel-program/`](control-panel-program/) | A settings panel: a dialog with a checkbox, Save and Cancel, and a settings file in the Preferences folder | Power Debugger (`source/copland/system/power_debugger.c`) | `Mac OS Folder:Control Panels` |
| [`background-helper/`](background-helper/) | A faceless helper (`'appe'`) that starts at boot, runs a kernel task and a cooperative loop, and writes a log | Debugger Switch (`source/copland/system/debugger_switch.c`) | `Mac OS Folder:Extensions` |

The two work as a pair: the panel writes `enabled=0|1` to "Example Panel Preferences", and the helper reads it at start-up.

## Why a control panel is an ordinary program

D11E4 has no control-panel shell. Its Control Panels folder is empty, and its Finder does not open a classic `'cdev'`. So a control panel on D11E4 is a normal program (`'APPL'`) kept in the Control Panels folder. It builds its dialog in memory, so it needs no resource file.

## Building

```bash
make templates
```

This writes `build/pef/templates/ExamplePanel.pef` and `ExampleHelper.pef`. `make pef` (and so `make check`) builds them too, so the templates keep compiling as the project changes.

Package each one as a program with the C99 `mkcfmapp`:

```bash
build/Release/tools/host/mkcfmapp build/pef/templates/ExamplePanel.pef --name "Example Panel" --creator XPnl --out ExamplePanel.bin
```

```bash
build/Release/tools/host/mkcfmapp build/pef/templates/ExampleHelper.pef --name "Example Helper" --type appe --creator XHlp --size-kb 256 --size-flags 0x1480 --out ExampleHelper.bin
```

The output is MacBinary. Copy it into the folder named in the table above, on a **scratch copy** of a disk image (never on a golden image, Rule 15), for example with hfsutils: `hcopy -m ExampleHelper.bin ":Mac OS Folder:Extensions:"`.

## Building through the developer kit

Each template also has a small description file (`*.sdk.json`) for the developer kit's one-command build, [`sdkbuild`](../sdk/README.md), which checks every outside call on the way. `make sdk-templates` builds both that way and compares the results byte for byte with the steps above.

## Making your own

1. Copy the template's folder and rename the `.c` and `.json` files.
2. Change every line marked `CHANGE` in the `.c` file: the title, the file names, the settings keys, the texts and the work itself.
3. In the `.json` manifest, set `elf`, `out_pef` and `main`, and list every D11E4 function you call under `imports`, with the library that exports it (most are in `InterfaceLib`; kernel calls are in `Kernel`). A function with more than eight arguments needs an `import_stack_words` entry.
4. Pick your own four-letter creator code for `mkcfmapp --creator`.

## Rules the helper template follows

- **Kernel task versus cooperative side.** Code that must run while other programs hold the cooperative scheduler goes in a kernel task (`CreateTask`). The Toolbox and the File Manager are called only from the cooperative side, the `WaitNextEvent` loop. The two halves share plain variables: the task writes and the loop reads. The kernel must never wait for the cooperative side: in the Debugger Switch's development, a debugger that answered from the cooperative side stopped every program launch.
- **Function pointers.** A kernel task's entry point is passed as a transition vector. Store the function in a global (`TaskProc volatile g_tv_task = ExampleHelperTask;`) and list it under `exports` in the manifest; `elf2pef` turns the global into a TVect address.
- **Background only.** SIZE flags `0x1480` mark the program as background-only, as D11E4's own NotificationServer is. SystemProcess starts every `'appe'` in Extensions at boot.

## Verification

Both templates were built with `make templates` and run on `pm7500` from a scratch copy of the golden image, on 2026-12-19:

| Run | What was done | What the disk showed afterwards |
| --- | --- | --- |
| `20261219_162243_tmpl_panel_pm7500` | Booted with the helper in Extensions and the panel in Control Panels; opened the panel, unticked its box, closed it | The helper had started (log line "Example Helper started") and written its kernel task's count every 10 s, up to 700. The settings file held `enabled=0`. |
| `20261219_163552_tmpl_reboot_pm7500` | Booted the same disk again; panel not opened | The settings file still held `enabled=0`; the helper did not start: its log was unchanged (one "started" line, 1,764 bytes). |

So both the on and the off paths work, and the setting survives a restart. The helper's seconds are the emulated machine's (700 of them passed in about three minutes of real time on this host). Not yet tested: the Beige G3 and the 7100, and real hardware.

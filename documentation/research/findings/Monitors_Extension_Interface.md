# The interface of a video card maker's extension (the Monitors "Options..." code)

What a card maker's file holds and how its code is called, so that "Sounds & Monitors" can offer the same as
Apple's old Monitors control panel. Written 2026-12-24. Source: D11E4's `MonitorsCP.ppc` (decompiled and
disassembled; `FindAndOpenCardFile`, `FindExtension`, `FindCardMatch`, `LocalAppendDITL`, `DoExtension`,
`ConfigureDialog`) and the message names in the D11E4 header `Devices.h`. The project has no document from
Apple that describes the interface and no third-party card file.

`MonitorsCP.ppc` itself is retired and comes off the images built from 2026-12-24 (`goldenpatch` operation
`old_monitors_panel_remove`). To study it again, take it from Apple's `Copland D11E4` release:
`Mac OS 8 D11E4 (Debug)/Mac OS 8 Applications/MonitorsCP.ppc` (data fork SHA-256 `62368b3e…`).

## The file

| Item | Finding | Class |
| --- | --- | --- |
| Where | A file of type `INIT` or `cdev` in Extensions, Control Panels or the System Folder | VERIFIED (code) |
| Match | One of its `card` resources (a Pascal string) equals the card's name, `DMGetNameByAVID` | VERIFIED (code) |
| Numbers | In such a file the other resources are numbered -4096, whatever the `card` resource's number. Only a match in the System file takes the `card` resource's number (with the low five bits cleared) | VERIFIED (code) |
| Resources | `mntr` (code), `DITL` (dialog items), `CNTL` for its control items, `RECT` (optional, joined to the dialog's rectangle), `gama` (gamma tables) | VERIFIED (code) |
| Card name in D11E4 | "Display" on the emulated pm7500 and pm7100 | VERIFIED (earlier panel probe) |

## The call

A Pascal function, called through `CallUniversalProc` with procInfo `0x00FBFAB0` on the bare address of the
`mntr` resource (so as 68K code):

```
function(message, item, numItems: integer; value: longint; dialog: DialogPtr; var event: EventRecord;
         screen: integer; screens; var screensChanged: boolean): longint
```

The nine sizes are VERIFIED (the procInfo); which value goes where is VERIFIED (the calling code). The names of
`screens` and `screensChanged` are STRONGLY SUPPORTED (from their use).

| Message | When the old panel sends it | `item` |
| --- | --- | --- |
| 12 `startupMsg` | code loaded, before the dialog exists (`dialog` is nil) | 1 with the advanced controls, else 0 |
| 1 `initMsg` | dialog built, not yet shown | 0 |
| 10 `superMsg` / 11 `normalMsg` | right after set-up | 0 |
| 4 `hitMsg` | an item above the panel's own 10 was clicked | the dialog's item number; `item - numItems` is the extension's own, from 1 |
| 5 `nulMsg` | each pass of the loop | 0 |
| 6 `updateMsg` | the dialog is redrawn | 0 |
| 9 `keyEvtMsg` | a key | 0 |
| 2 `okMsg` / 3 `cancelMsg` | the button | 0 |

- A result of 1 to 255 is a failure and ends the calls; any other result is the new `value` (VERIFIED).
- `value` is 0 before the first call (VERIFIED).
- `screen` counts from 1; `screens` points at the panel's own table, 44 bytes for each monitor with the
  GDevice handle at offset 8 (VERIFIED for those two facts). The other 40 bytes are UNKNOWN. An extension that
  reads them gets zeros from our panel.
- The extension's items go below the panel's own, moved down by the dialog's height; a control's `CNTL`
  rectangle is moved with it (VERIFIED, `LocalAppendDITL`).

## What "Sounds & Monitors" does

`source/copland/system/sm_options.h` follows the above, with these differences: its dialog has 3 items of its
own (OK, Cancel, the card's name), which it passes as `numItems`; it never sends `superMsg`; it does not read
`RECT` and sizes the dialog from the items. The maker's file is open and current only while the dialog is up.

The test piece is `tests/card_extension/`: our own 68K extension and the tool that packs it
(`build.sh`). Its calling convention passes under `qemu-m68k` for the messages that make no Toolbox call.

- **VERIFIED** (2026-12-24, `pm7500` in DingusPPC, our test extension): D11E4 runs 68K code called this way
  from the PowerPC panel; the extension's dialog opens and answers, its gamma table is offered and set, and a
  failing extension is handled. No card maker's real extension has been tried.
- **Risk, not removable:** a maker's code runs inside the panel. If it crashes, the panel goes with it (and in
  Copland's shared space possibly more). It runs only when the user presses "Options...".

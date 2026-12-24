# The recording window of `SndRecord` and `SndRecordToFile`

What System 7.5.5 does, what Inside Macintosh says, and what our window does. The code is
`source/copland/system/sound_recorder.c` (states, storage, drawing; host tests in
`tests/unit/test_sound_recorder.c`) and `sound_recorder_mac.c` (the Toolbox side).

**Status (2026-12-24): in the library `SoundInput` (batch 18, promoted 18:06).** The batch 18 gate ran the window on all three machines (`20261224_133255` `pm7500`, `20261224_133258` `pmg3dt`, `20261224_133441` `pm7100`, which has no sound input: the error for that is checked), recording into a file on `pm7500` and `pmg3dt` (`20261224_133706`, `20261224_133712`) and recordings from a tone file on all three (`20261224_142013`, `20261224_142031`, `20261224_142034`); all passed, in the emulator only. The first runs on `pm7500`
(`20261224_074612`) and `pmg3dt` (`20261224_075711`) found that an empty handle answered -108; this is repaired (for later runs see "Repair" below).
The owner approved the look on 2026-12-24 (the host drawing of `sound_recorder.c`). The window is a colour dialog
(`NewColorDialog`) so that the greys of that drawing stay.

## Recording into a file: what was wrong (2026-12-24)

Unnumbered (the number is the owner's).

**Seen (`VERIFIED`, emulator runs).** Every run of the window's "into a file" step logged hundreds to thousands of
`Assert Failed ... File ":Device7API.c"; Line 607 ... "PBWriteSync"`, about one for each 280 bytes written. Each
halts the task in the debugger for a moment: the machine crawls while it records. The bytes in the file were right.
The test drivers judged the file and the log, and did not count assert events; they do now.

**Cause (`VERIFIED` by disassembly of D11E4's "Devices" and "Kernel").** `PBWriteSync` asks
`IsCurrentExecutionSafe(8)`: the program's own cooperative task only. `PBWriteAsync` asks
`IsCurrentExecutionSafe(0x18)`: that task or the program's cooperative interrupt task. `SoundInput` moves a
recording on from the cooperative interrupt and wrote the file there with `FSWrite`. The published library
(`SPBRecordToFile`, asynchronous; batches 16 and 17) has the same write. No earlier test recorded into an open
file through `SPBRecordToFile`: the probe's calls with a file number were all refusals.

**Repair** (`sound_input_core.c`, `sound_input_copland.c`; host tests). The build before the review repairs passed on the emulated machines: recording into a file `20261224_122906` (`pm7500`) and `20261224_123103` (`pmg3dt`), recording window `20261224_123051` (`pm7500`), `20261224_123246` (`pmg3dt`) and `20261224_123330` (`pm7100`, which has no sound input: the correct error is checked), 0 asserts in all. The build with the review repairs is not covered by those runs; its runs belong to the batch's full test.

- The samples go into a buffer of 3 s at the recording's rate (2 s or else 64 KB if memory is
  short), taken from the program's memory when the recording starts. 64 KB is 0.37 s at 176,400 bytes a second.
  Known cost: the buffer stays until `SPBCloseDevice`.
- One `PBWriteAsync` at a time, no completion routine: the File Manager's server puts the result into the
  parameter block (read from the code of "Files"), and the library looks at it each time it moves the recording on.
  Writes are 4 KB to 32 KB and end on a 512-byte boundary of the file, but for the last one and at the end of the
  buffer.
- A program that only runs its event loop loses nothing: the driver's messages keep coming, and each starts the
  next write.
- A recording that ends on the cooperative interrupt (its count reached, or stopped from a routine there) is not
  over until its last byte is written: the status still says recording, the input runs on and is thrown away, and
  the completion routine comes afterwards. `SPBStopRecording` and `SPBCloseDevice` from the program's own task
  return with everything written.
- A disk that does not keep up until the buffer is full ends the recording with -36 (`ioErr`, `HYPOTHESIS` for
  the code); what is counted is in the file. A full volume ends it with -34 as before.
- At the end of a program a write under way is waited for (10 s at most); nothing is called back. A write that is
  left under way keeps its parameter block: that slot is not handed out again until the File Manager has finished
  with it.
- After a write error the status call, like the parameter block, counts what is in the file.
- `SPBStopRecording` called on the cooperative interrupt returns before the bytes are written.
- No memory for even 64 KB: the recording does not start (-108). The next recording started from a completion
  routine uses the buffer of the one before; no memory is asked for there.

**Not covered.** An input that stops delivering while a program only runs its event loop sends no more messages,
so such a recording ends when the program next calls the library (as before).

## Measured on System 7.5.5 (`VERIFIED`)

A 68K program on the Power Mac 7500 reference with a tone as input, 2026-12-24.

| What | Result |
|---|---|
| `SndRecordToFile(nil, {50,50}, 'best', file)` | shows a window; Cancel gives -128 |
| The file after Cancel (it was new and empty) | 0 bytes |
| `SndRecord(nil, {50,50}, 'best', handle)` with the handle variable 0, called right after | -108, the variable stays 0. Why: see the code below |

The window, from the screenshot of the `SndRecordToFile` call:

- A dialog without a title bar, its content's top left at the corner given (50, 50), about 305 by 100 points.
- Four square buttons with their names under them: Record, Stop, Pause, Play.
- A loudspeaker picture to their right (the level).
- Cancel, and under it Save as the default button, dimmed while nothing is recorded.
- A bar with "0" under its left end, a unit in the middle ("hours") and the longest possible time under its right
  end ("14:51:27"); to its right the elapsed time, "00:00:00".

`14:51:27` is 53,487 s. At 22,050 bytes a second (8-bit mono) that is about 1.18 GB, which fits the free space of
that disk; so `'best'` records 8-bit mono there (`STRONGLY SUPPORTED`).

## Read from 7.5.5's code (`VERIFIED` by disassembly, not by a run)

The window is the 68K code resource `'proc'` -16497 of the System file (it opens `'DLOG'` -16482).

- **Handle variable 0:** it calls `MaxMem` and ignores the number of bytes the heap could still grow. If that is
  30,804 or less it answers -108; otherwise the handle is `MaxMem` less 30,720 bytes. A program that has not
  grown its heap (`MaxApplZone`) can therefore get -108 although there is room: the measured case above.
- **The program's own handle:** -108 unless it is larger than 84 bytes.
- **The bar:** the filled part is the bar's width times `recorded * 200 / room` divided by 200, both cut off
  to whole numbers. There is no smallest width: under a two-hundredth of the room the bar is empty.

## What Copland's Memory Manager does (`VERIFIED` by decompiling D11E4's "Memory" library)

`MaxBlock` looks only at the heap as it is. `MaxMem` compacts, gives the largest block, and reports in `grow` how
far the application heap can still grow (to the program's limit).

## From Inside Macintosh: Sound

Written from memory of the book; there is no copy in the workspace (`HYPOTHESIS` until checked against one).

- `SndRecord(filterProc, corner, quality, VAR sndHandle)`: records into memory, makes a format 1 `'snd '`
  resource, synchronous. `corner` is the top left of the window in global coordinates. A handle that is not nil
  gives the longest recording by its size; with nil the call makes the handle as large as it can. On Save the handle
  is cut to the sound; on Cancel the result is `userCanceledErr` and the variable is unchanged.
- `SndRecordToFile(filterProc, corner, quality, fRefNum)`: the same window; writes AIFF or AIFF-C into a file that
  is open for writing.
- `quality`: `'cd  '` 44.1 kHz 16-bit stereo; `'best'` 22 kHz 8-bit mono; `'betr'` and `'good'` the same, compressed
  with MACE 3:1 and 6:1.
- `filterProc`: a filter like `ModalDialog`'s; it sees each event before the window does.

## What ours does where nothing above says (`HYPOTHESIS`, open for the owner or a further measurement)

| Case | Ours |
|---|---|
| A Mac without an input | -220 (`siNoSoundInHardware`), no window |
| The input in use (by this program or another) | -227 (`siDeviceBusyErr`), no window |
| Record when there is already a sound | the new recording replaces it (open question below) |
| Record cannot start | a beep; the sound that was there stays |
| `'betr'`, `'good'` | recorded uncompressed, as `'best'` (we have no MACE compressor) |
| Handle variable 0 | what `NewHandle` grants, the heap's growth included (unlike 7.5.5, on purpose), less 30,720 bytes (7.5.5's figure); less than 22,050 sample bytes: -108; at most 8 MB |
| The program's own handle too small for the header and one sample | -108 (7.5.5: 84 bytes or less) |
| File number 0 | -51 (measured for `SPBRecordToFile` only) |
| File volume too full | -34 |
| Save into a file | the file ends with the new sound; anything after it is cut off |
| Cancel | the file gets its old length and position back; bytes already written over are not restored |
| The input stops delivering | a beep; what was recorded stays |
| Recording into the program's handle, then Cancel | the handle keeps its size; its contents were used |
| Playing a long recording made into a file | as much of it as fits into memory |
| Keys | Return and Enter: Save; Esc and Command-period: Cancel |
| Item numbers a filter sees | 1 Save, 2 Cancel, 3 Record, 4 Stop, 5 Pause, 6 Play |
| A corner partly off the screen | taken as it is |

## Later

Compressed recording (IMA 4:1) is on B4's list and MP3 saving and playing comes after it in a later stage
(owner, 2026-12-24; [roadmap](../../mvp/roadmap.md)). The window records uncompressed sound only.

## Open: Record after Stop (for the next 7.5.5 run)

**Question:** in the window of `SndRecord`, after Record and Stop, does pressing Record again **replace** the
sound or **add to the end** of it? Ours replaces (`HYPOTHESIS`); the whole decision is the function `record()` in
`sound_recorder.c`.

**How to measure:** run the test program `RecWin68K755` (a local build, not in git) on the 7.5.5 reference.
That build calls `MaxApplZone` at its start; without it 7.5.5 answers -108 to the first window (see above). In its first window: Record, wait 3 s, Stop, wait 2 s, Record, wait 3 s, Stop, Save. The log gives the handle's
size: at 22,050 bytes a second, about 66,000 means "replaced", about 132,000 means "added". The elapsed time in
the window shows the same before Save. The same run shows the item positions, and, on a set-up without an input,
what `SndRecord` answers there.

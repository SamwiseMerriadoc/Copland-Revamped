# Sound: Requests Checked Before Their Fields Are Used

**Failure:** F-73. **State:** promoted in B4 batch 20. The evidence below is host tests and disassembly; the live ISO-7 runs on test disks are in the F-73 report. None of
the faults below was seen on a running system.

**Changes:** `goldenpatch` `soundfamily_request_checks`, on top of `sound_family_output_info` (input `cfd5100f…`,
output `45cc2cbd…`, SHA-256 of the data fork; the same input is on all three current builds), and a new
`AwacsGCPlugIn.pef` (`a7597914…`). Offsets are in the code section of `SoundFamily`.

## 1. Faults and checks

The faults are `VERIFIED` by disassembly and by reading the project's source. Their effect on a running system is
a `HYPOTHESIS`.

| Where | Before | Now |
| --- | --- | --- |
| `HandleWriteOutputMsg` (`0x43C`), then `SoundPlugInPlayData` | the sender's length is read twice (once to map, once to play), mapped and copied into one 4,096-byte output buffer; neither server nor plug-in looks | the length is read once (`0x48C`), kept at `112(r1)` and the same value maps and plays; above `0x1000` the mapping is removed and the answer is -50 |
| `awacs_plugin.c` `SoundPlugInPlayData` (7500, G3) | the same copy | refused at the top with `paramErr`, before an interrupt is disabled |
| family port (`0x1814`) | words read whatever the message size; the object without a plug-in record led to a call through address 24 | 28 bytes and a record, else -50 |
| assembler port (`0x9A8`) | the same, no size check | 28 bytes, else -50 |
| code 2, remove generator (`0x9F8`) | sent to the assembler's own object it unlinks a null node | -50 |
| `HandleRemoveGeneratorMsg` (`0x684`) | the next node keeps the removed node as predecessor; a later removal writes into freed memory | predecessor set |

The state of the output is looked at only after the plug-in has taken the data, so a write reaches the plug-in in
any state. Any program can get an output with `SoundFamilyOpenOutput` and write to it.

**Power Mac 7100:** the plug-in is D11E4's `AwacsPlugIn` (`3667f459…`, unchanged). Its `SoundPlugInPlayData`
(`0x4E4`) copies the given length into a 4,096-byte buffer of an 8,192-byte area without looking. The check in the
server covers it.

**Corrected after the first live run.** The first version of the check kept the length at `56(r1)`. That word is
the ninth argument of `CreateAreaForRange` (where the mapped address is returned), so every write, legal or not,
faulted: `VERIFIED` by the disassembly and the run logs. In the Kernel library the stub reads and writes back the
word the argument points to before its system call (`CreateAreaForRange` + `0x10`, `0xC01D697C` in the runs); with
the length as the pointer that is page 0. The sender of the request got `0xFFFFF69E` and, in the later runs, the
system then stopped with a page fault at interrupt level. The host test now sets the two argument words and
requires them unchanged.

## 2. Legal requests

- `SoundFPI` is the only fragment on the three builds that names the family's object; `SoundBundle` alone imports
  its output calls. Every `SoundFPI` message is 28 bytes, and so is the one the family sends to the assembler.
- The one write call in `SoundBundle` is in `InterruptRoutine` (`0xEE78`): at most 1,024 frames, shifted by one for
  stereo and one for 16 bits, so at most 4,096 bytes. Both plug-ins report 1,024 frames to the family.
- Recording requests are 28 bytes (`SoundFamilyRecord`).
- Timeouts are unchanged.

## 3. Recording entries

No pointer of a sender is used by either input driver: a `read` is copied into the driver's own reply buffer,
bounded by the sender's reply room and by 4,080 bytes; gains are clamped; the rate is one of a fixed set. The DMA
command list is the driver's own. The notification queue and the program word are the sender's own say.

## 4. Open

- A run on the three machines.
- Remove generator (code 2) has no sender in the system; close (code 3) does nothing, so generators stay.
- Writes are taken in any output state; more than two queued buffers only give a debugger message.
- A new output's notification replaces the one before (shared output).
- A write with a bad address, an unknown code and several other requests stop in the debugger (`DebugStr`).
- A device notification (message type `0x08000000`) is trusted; whether a program can send one is `UNKNOWN`.
- The kernel notification a program names for an output or for recording is delivered as given.

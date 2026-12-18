# Study C: Running Copland With No Debugger Host — Three Options Compared

| Field | Value |
| --- | --- |
| Document ID | `STUDY-C-OPTIONS-2026-12-15` |
| Date | 2026-12-15 |
| Requested by | Owner, 2026-12-15: "Study all three first" (the options listed in [Menu_Bar_Sweep_2026-12-15.md](../../testing/Menu_Bar_Sweep_2026-12-15.md) §4) |
| Target | Power Mac 7100/80 (`pm7100`) under DingusPPC, **nothing on the serial port** (`--serial_backend` left at its default, `null`) |
| Operating system | Copland D11E4, Beta B3 "Piedmont" `pm7100` golden (SHA-256 prefix `c617c9945d1f58fe`, unchanged); every test ran on a patched **scratch copy** |
| Binaries | KernelCore 431,232 B, SHA-256 `c254b84dc28ff712…`; Debugger library 4,432 B, SHA-256 `0309ad75601d87f1…` |
| Status | **Owner decision 2026-12-15: option (b) adopted for end-user images only** (§7). Goldens are unchanged. |
| Addendum | [2026-12-18: switching the nub off at run time](Study_C_Addendum_Runtime_Nub_Switch_2026-12-18.md) (task 3.2): it ends crashing programs cleanly on all three builds, but does not replace (b) |

## 1. Executive summary

**The problem.** A D11E4 assert is a `tw` trap that enters the kernel's low-level debugger nub. With no host on serial, the machine freezes, and in this build the freeze is permanent. Two menu actions are enough to cause it: choosing SystemProcess, and closing the Chooser.

**The cause.** The nub's first act is `ConnectToHost`, which waits for a reply byte. In D11E4 that wait never times out: the timeout flag starts at 0, and its only writer, `ConfigureSCC`, also stores 0 (VERIFIED).

The three options, each tested live with the owner's trigger (SystemProcess, then Chooser open/close):

| Option | What was changed on the scratch copy | Live result (no host) |
| --- | --- | --- |
| **(a) Switch the nub off** (what `KernelDebugUtil(0, {'LNUB', 0, …})` does) | KernelCore, nub-enable instruction `li r4,1` → `li r4,0` (from boot, earlier than any program could make the call) | **FAILS**: freezes in the same place. The kernel turns the nub back on by itself (forced break). |
| **(b) Neutralise the assert traps** | Debugger library: the 13 `tw` traps in its `DebugStr`/`DebugAssert`/`Debugger`/`SysBreak` stubs → `nop` | **PASSES**: SystemProcess and Chooser open/close leave the Finder responsive. |
| **(c) Let the nub give up** | KernelCore `ConfigureSCC`: timeout flag `li r4,0` → `li r4,1` | **FAILS as a single patch**: no freeze in the strict sense (retries advance), but there was no recovery within 6.5 minutes. Making it work needs further KernelCore patches. |

**Best-supported route.** If the owner wants a debugger-free user image, option (b) is the only one that worked: one 4 KB library, 13 instructions, no KernelCore change. It costs every assert message, and it does not cover kernel-internal breaks (§5). Options (a) and (c) each need more KernelCore surgery before they could work.

## 2. Diagnostic findings

### 2.1 Where the machine freezes (VERIFIED, live)

Stack walked from a DingusPPC debugger dump at the freeze (run `build/scratch_studyc/c1e_pm7100_155049/`).

Address mapping: KernelCore runtime code base `0xC0002000`. Ghidra = runtime − `0xC0002000` + `0x10000000`.

```
LLNubMain+0x58
 └ HandleException (TLLNub)+0x2f0
    └ ReportLLException (TLLNub)+0x78
       └ ConnectToHost (TNubClient)+0x68
          └ DoNubTransaction (TNubPacket)+0xfc
             └ WaitForPacket (TPacket)+0x34
                └ WaitForByte (LLNubIOPrimitives)+0x2c
                   └ LLNubDriver_WaitForByte   (PC C0055BD0…C0055C08 across runs)
```

The same stack appeared in every unpatched freeze, including the owner's 14:18 one (PC `C0055BD8`).

### 2.2 Why it never returns (VERIFIED, static, Ghidra on KernelCore)

- `LLNubDriver_WaitForByte` (`0x10053b98`) applies its millisecond deadline only when a flag byte is non-zero:
  - The TOC slot at `0x1005fbc8` points to that byte, at `0x10068acc`.
  - The byte's initial value is `00`.
  - Only two functions read the slot: `ConfigureSCC` (`0x100536e0`) and `WaitForByte` itself.
  - `ConfigureSCC` stores `0` to it (`li r4,0` at `0x100536f0`, file offset `0x54a60`).
- So every byte wait polls the SCC forever.
- Above that, `DoNubTransaction` and `WaitForRequest` do have retry limits, taken from a 6-word `NubRetryParams` copied into the packet at `+0x650…+0x658`. With byte timeouts off, those limits are never reached.

### 2.3 What the switch in (a) does (VERIFIED, static)

`_scKernelDebugUtil` (`0x1000a6c8`, the `KernelDebugUtil` system call; exported to programs by the `Kernel` library and imported by `DebuggerSupport` and `DriverSupport`):
- With selector 0 and a block whose first word is `'LNUB'`, it calls `ConfigureLowLevelNub(flags)`.
- It does so **before** the privilege checks.
- `ConfigureLowLevelNub` sets the nub-enabled byte from bit 0 of `flags`.

`RunExceptionHandler` (`0x1000c068`) with the nub off:
- An unhandled exception in a task returns error `0xfffff68e`.
- A non-task exception calls `FUN_10003d54`, which sets the nub-enabled byte back to 1 and traps. More than 30 kernel-fatal paths do the same.

### 2.4 Who uses the Debugger library (VERIFIED, image scan)

- 283 of the 428 PEF fragments on the image import from the `Debugger` library. The imports are:

  | Symbol | Importers |
  | --- | --- |
  | `DebugAssert` | 171 |
  | `DebugStr` | 136 |
  | `LLDebugStr` | 23 |
  | `dprintf` | 22 |
  | `Debugger` | 17 |
  | `debugstr` | 8 |
  | `LLDebugger` | 4 |
  | others | 1 each |

- Its 13 trap stubs all have the form `[li r3,0 | cmpwi/beq/lbzx] ; tw ; blr`, so replacing `tw` with `nop` makes each stub return normally. The traps:
  - 10 × `tw 20,r1,r1` (`7e810808`) at code offsets `0x004, 0x010, 0x01c, 0x028, 0x048, 0x068, 0x088, 0x0a8, 0x0c8, 0x124`;
  - 3 × `tw 28,r1,r1` (`7f810808`) at `0x130, 0x150, 0x1ac`;
  - file offset = code offset + `0x300`.
- Trap instructions elsewhere (`tw` or `twi`), which (b) does not touch:

  | Fragment | `tw` | `twi` | Notes |
  | --- | --- | --- | --- |
  | KernelCore | 4 | 7 | `tw` are TO=28 |
  | Synchronization | 7 | 0 | TO=28 |
  | SANE | 1 | 48 | |
  | IntermediateLibsBundle | 0 | 27 | |
  | Emulator | 3 | 1 | |
  | NuCPlusLib | 2 | 1 | |
  | about ten other fragments | — | — | 1–10 `twi` each |

  Many of the `twi` are likely data words decoded as code (UNKNOWN which).

## 3. Patches made for the study (scratch images only)

| Image (`build/scratch_studyc/`) | File in image | File offset | Old → new | Fork SHA-256 after |
| --- | --- | --- | --- | --- |
| `opt_a.img` (image `3c4168ca…`) | `System Libraries:KernelCore` | `0x4e7f8` (Ghidra `0x1004d488`) | `38800001` → `38800000` | `59efb41a7636337a…` |
| `opt_b.img` (image `91c2cd9e…`) | `System Libraries:Debugger` | `0x304 0x310 0x31c 0x328 0x348 0x368 0x388 0x3a8 0x3c8 0x424` (`7e810808`), `0x430 0x450 0x4ac` (`7f810808`) | → `60000000` | `6f8e74fb9f9a0044…` |
| `opt_c.img` (image `becd30c9…`) | `System Libraries:KernelCore` | `0x54a60` (Ghidra `0x100536f0`) | `38800000` → `38800001` | `5280f05c4a4f7ae2…` |

**Load check.** At the freeze, the debugger disassembled `C004F488` as `li r4,0x0` on `opt_a` and `C00556F0` as `li r4,0x1` on `opt_c`. So the on-disk KernelCore is the one that runs (VERIFIED).

## 4. Verification matrix

All runs used pm7100 with no host, on hidden display `:48`, one emulator at a time, under the memory gate and a 3 GB scope.

| Run | Image | Boot | SystemProcess | Chooser open/close | Evidence |
| --- | --- | --- | --- | --- | --- |
| `c1b_pm7100_145528`, `c1e_pm7100_155049` | golden copy | responsive | **freeze** (stack §2.1) | — | probe AE 3713.8 against the reference frame, frame unchanged |
| `c1c_pm7100_151953` | golden copy | responsive | — | **freeze on close** (PC `C0055C08`) | `bgrid.png` |
| `optb_pm7100_155639` | `opt_b.img` | responsive | **responsive** (probe at +30 s) | **responsive** | `RESULT systemprocess OK`, `RESULT chooser OK` |
| `opta2_pm7100_161309`, `opta3_pm7100_162641` | `opt_a.img` | responsive | **freeze**, same stack as §2.1 | not reached | patched `li r4,0` confirmed live |
| `optc_pm7100_163154` | `opt_c.img` | responsive | **no recovery after 150 s** | not reached | PC in the clock code outside KernelCore, called from `GetMsecs` ← `LLNubDriver_WaitForByte+0x7c` |
| `optc2_pm7100_163925` | `opt_c.img` | responsive | **progressing, but no recovery when stopped at 16:49:33, 6 min after the pick (about a minute of it halted in the debugger)** | not reached | two stack snapshots: `DoNubTransaction` retry word 5 → 9; WaitForByte deadline words `0x000C6AFB` → `0x000C7332` (guest ms: about 2.1 s of guest time per about 60 s of wall time) |

**An invalid run, disclosed.** `opta_pm7100_160232` is not counted. The option (b) emulator had not finished exiting, so that run shared display `:48` with it ("XIO: fatal IO error" in its log). The runner now refuses to start while any `dingusppc` or test Xvfb is up.

## 5. Assessment

| | (a) Nub switch | (b) Trap stubs → `nop` | (c) Nub timeouts |
| --- | --- | --- | --- |
| Works for the owner's case | **No** (VERIFIED) | **Yes** (VERIFIED, 2 triggers) | **No**, as one patch (VERIFIED) |
| Size | 1 KernelCore instruction, or a startup program calling `KernelDebugUtil` | 13 instructions in one 4 KB library | 1 instruction so far; at least 2 more needed |
| KernelCore touched | Yes (or a new startup program) | **No** | Yes |
| What the user loses | Nothing visible, if it worked | Every assert and `DebugStr` message, which runs on silently. A real bug then continues without warning (data-loss risk). | Minutes of stall per assert, even when finished |
| Still freezes on | Kernel forced breaks, which re-enable the nub (seen live) | Kernel-internal breaks (`FUN_10003d54`, KernelCore's own traps), traps in Synchronization and other fragments that do not go through the Debugger library, and real crashes (unhandled exceptions) | Nothing, in principle, if completed |
| What would make it work | Also stopping `FUN_10003d54` from re-enabling the nub. Several KernelCore sites; risk HIGH. | Already works for library asserts. Optional: write the message to the system log instead of discarding it (`SystemLogLib` exists on the image; feasibility UNKNOWN). | Make `LLNubMain` treat a failed `ConnectToHost` as Continue, stop the forced-break loop, and shorten the retry limits. Several KernelCore sites; risk HIGHEST; still slow. |
| Keeps the debugger for developers | No | Only on images without the patch: needs a separate user image or build stage | Yes |

**Overall (STRONGLY SUPPORTED by the matrix):**
- (b) is the only option that delivers a usable debugger-free machine now.
- (b) should be applied only to end-user images (for example as a Golden Patcher stage for play builds), so developer and CST images keep the nub.
- Kernel-level breaks would still hang a user machine, but those are genuine crashes, where a hang is no worse than on a real 1996 Mac.

## 6. Open questions

- The retry limits in `NubRetryParams` (where the values are set), and how long a finished option (c) would stall per assert. UNKNOWN.
- Which fragment owns the clock code at `C01EFEB0`–`C01F1644` that `LLNubGetTime` calls. UNKNOWN.
- Whether the `PrintfMsg` "NB TeardownATConfig…" also goes through the Debugger library (then (b) covers it) or through the high-level nub. UNKNOWN. Under (b), Chooser open/close passed.
- How (b) affects the CST, which counts nub events. Not run: CSTs go through the owner.
- Whether (b) holds across a wider program sweep. Only the two known triggers were tested.

## 7. Decision and implementation (2026-12-15)

The owner chose option (b) as a stage for end-user images only ("Yes, build (b) stage").

**Implementation:** `tools/host/enduserpatch --no-debugger-traps` (C99, libcoplandhost).
- It patches exactly the 13 words in §3.
- It accepts only the stock or the already-patched library, by full SHA-256.
- It refuses to write under `assets/disk-images`.
- It is not part of `goldenpatch`, so goldens, CST images and play mode keep the nub.
- The end-user patcher runs it on each image after its B3 step.

**Verification:**

| Check | Result |
| --- | --- |
| `unit_enduserpatch` | PASS, 6 cases |
| Tool output for the pm7100 golden | SHA-256 `91c2cd9eea626f73…`, byte-identical to `opt_b.img` (§4) |
| Live no-host run `enduser_pm7100_165803` | SystemProcess and Chooser open/close responsive |

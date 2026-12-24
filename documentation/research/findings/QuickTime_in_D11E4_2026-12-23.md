# QuickTime in D11E4: the complete library was in the release

**Date:** 2026-12-23. **Work item:** L14 (the QuickTime library behind the "QuickTime Settings" control panel). **State:** built and tried on scratch disks; not promoted.
Evidence classes: `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`.

## 1. Result

- Copland D11E4 installs only a placeholder `QuickTimeLib`: 971 calls that print a debugger message and do nothing (`VERIFIED`).
- The same release holds a complete, native QuickTime for Copland in its folder "Optional Pieces". It was never copied to the project's images (`VERIFIED`).
- With that library in place, movies play on all three machines, in native programs and in 68K programs (`VERIFIED`, §4).
- Apple's file is not in this repository. The image build reads it from the user's own D11E4 release.

## 2. The library

| | Placeholder | Complete library |
| --- | --- | --- |
| File | `Mac OS Folder:System Libraries:QuickTimeLib` | `Optional Pieces/QuickTimeLib` |
| Data fork | 178,736 bytes, SHA-256 `1e9fed93…` | 808,285 bytes, `04904fa5…` |
| Resource fork | 455 bytes | 2,290,079 bytes, `620c9639…` |
| Version text | 8.0.0d11 | "8.0d11c3878dbg WarholProj, © Apple Computer, Inc. 1995-96" |
| Code and data once loaded | 156,870 bytes | 660,132 bytes |

- **Three fragments** in the data fork: `QuickTimeLib` (the front, mostly re-exports), `QuickTimeComponentsLib` and `QuickTimeInternalLib` (429,800 bytes of code).
- **79 native components** in the resource fork: picture and sound formats, movie import, the player with its controls, music, capture. On a running system the Component Manager reports 130 components in all.
- **Imports:** all 2,402 resolve against D11E4's own libraries. One component, audio CD import, misses `HoldMemory` and `UnholdMemory`.
- **68K programs:** `QuickTimeLibDIL`, the bridge for 68K calls, imports 878 calls. 430 of them are missing from the placeholder, none from the complete library.
- **11 calls of the placeholder are missing** from the complete library. Four were renamed (`GetVideoMediaGraphicsMode` is `VideoMediaGetGraphicsMode`, and so on; same parameters and selectors 257, 258, 261, 262). Seven are old music calls; in QuickTime 3.0 they only return "not supported" (`0x80008002`).
- **Which QuickTime it is:** its texts name QuickTime 2.0 and 2.1, and it has sprites, tweens and MPEG. The exact level is `UNKNOWN`. It reports version 8.0.0d11 to programs that ask, so a program that asks for "3.0 or later" gets a yes.

A pre-release of QuickTime 3.0 for System 7 (3.0d37e1, April 1997) was examined first. It cannot serve as the library: it holds no source, 1,649 of the 1,670 calls of its PowerPC part only hand over to 68K code that patches System 7, and it lacks two calls that D11E4's `Quickdraw` needs to load (`VERIFIED`).

## 3. The change

1. **`quicktime_library_install`** (`goldenpatch`, last operation): replaces both forks of the placeholder. New option `--quicktime-library PATH` (data fork; `PATH.rsrc` the resource fork). Anything but the two exact files, or a disk without the known placeholder, is refused. The front fragment gets the 11 missing names; everything else stays byte for byte. The Power Patcher takes the library from the user's release itself.
2. **`68kExceptionVectors`** no longer switches the QuickTime traps `$AAA3`, `$AAAA` and `$ABC2` off. It had done so since 2026-12-04, because the bridge could not load against the placeholder. The two changes belong together: with the library alone, 68K programs find QuickTime and then fail on its first call (run `ctl75`).

## 4. Tests

Test program: MovieProbe, a native program that opens every movie in a folder, plays it, and reads 16 points of the picture back from the screen. "Pictures" is how many different sets of points it saw, asked every 10 ticks. All times are in ticks of 1/60 second; the six own movies last 4 seconds. A run's result and screenshots are in the local, git-ignored folder `build/b2s_stress_env/runs/<date_time>_cmp_<run>/`; the test program's own log is in `build/qt_work/out_<name>/log.txt`, where `<name>` is the last part of the run's name.

| Run | Machine | Movies | Result |
| --- | --- | --- | --- |
| `20261223_144659_f75` | `pm7500`, 128 MB | six own movies (Animation, Cinepak, Graphics, Video, Video without sound, sound only) | all six to the end in 239 to 240 ticks, no QuickTime error, no task halt |
| `20261223_170849_fg3` | `pmg3dt`, 128 MB | the same | the same |
| `20261223_171228_f71` | `pm7100`, 128 MB in SIMMs | the same | the same |
| `20261223_170505_per75` | `pm7500` | two Cinepak movies (Adobe), two Graphics movies (Adobe, Apple) | clean pictures; of the Cinepak movies 36 and 32 pictures seen, where they have 21 and 19 key pictures. Three play to the end. The PhotoDeluxe tour lasts 187 s and was stopped by the test program's 25 s limit (`done=0` in its log): correct up to there, the rest not tested |
| all four of these | | Apple's "QuickTime Logo Movie" in MoviePlayer 2.5 (68K) | opens, plays to its end, MoviePlayer quits normally |
| `20261223_171604_f75m32` | `pm7500`, **32 MB** | six own movies, logo movie | as with 128 MB |
| `20261223_172326_snd75` | `pm7500`, sound output recorded | six own movies, logo movie | a clean 440 Hz tone for 20.25 s (five movies with sound, 4 s each), then 6.4 s of music (the logo movie lasts 6.2 s) |
| `20261223_171945_ctl75` | `pm7500`, library in, **68K traps still off** | the same | native movies play; MoviePlayer 2.5 says "Couldn't open the file … error 496" and the debugger reports four calls as unimplemented |

**Debugger message:** QuickTime calls `DisposeGWorld` with no picture, and the debug build of `QDOffscreen` says so (line 2046; the call returns and nothing else happens). It appears two or three times in a run on some disks. Disks for users do not show it.

### Two oddities that come from the test files

- **Graphics:** the own movie, made with a current ffmpeg, plays scrambled and leaves stripes outside its window. In that file 785 of 12,858 block runs cross the end of a row of blocks; in Apple's and Adobe's movies 0 of about 370,000 do. Those play cleanly (`VERIFIED`).
- **Cinepak:** of the own movie only the 4 key pictures are shown. Between them it changes the number of strips and sends whole tables; Adobe's movies keep two strips and send updates, and play fully (`VERIFIED`). Which of the two differences matters is `UNKNOWN`.

Movies made by the project's own tool `qtmovies`, which keeps the period rules, show every picture in both formats (`VERIFIED`).

**Check for every batch:** `tests/wss/qt/run_qt.sh` ([description](../../../tests/wss/README.md)). First runs: PASS on `pm7500` (`20261223_175307`), `pmg3dt` (`20261223_175113`) and `pm7100` (`20261223_175213`), 128 MB; FAIL on the batch 13 golden without the library (`20261223_175408`), as it should.

A damaged or unusual Graphics movie can therefore draw outside its window. Whether QuickTime 2.5 on System 7.5.5 does the same is not tested (`UNKNOWN`).

## 5. Open

- The placeholders `Movies`, `ImageCompression`, `MediaHandlers` and `QuickTimeComponents` are unchanged. No D11E4 library uses them; a program built against them would still reach placeholders.
- Capture, music, printing and QuickTime's own file conversions are not tested.
- QuickTime's preview works in the Open window of MoviePlayer (seen in run `20261223_141948_x68a`).

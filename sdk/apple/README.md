# Apple's header files

This folder is where Apple's Copland headers (`copland/`) and the SOM headers (`som/`) go. They are not in the repository; `.gitignore` here keeps the build from adding them.

| List | Files | Where the originals are |
| --- | --- | --- |
| `copland.sha256` | 314 | The DDK 0.4 disc, `Mac OS 8 Dev. Env. SW:Interfaces:CIncludes:` |
| `som.sha256` | 9 | The SOMobjects for Mac OS additions, `CIncludes`, on an Apple developer disc of 1996 |

Copy the originals, unchanged (data forks, `hcopy -r`), from a **copy** of the disc into a folder of your own, then:

```bash
build/Release/tools/host/sdkheaders install --list sdk/apple/copland.sha256 --from RAWDIR --to sdk/apple/copland --pad sdk/apple/odd_structures.txt
```

```bash
build/Release/tools/host/sdkheaders install --list sdk/apple/som.sha256 --from RAWDIR2 --to sdk/apple/som
```

Each file's SHA-256 is checked before anything is written. Line ends become LF, alignment pragmas are replaced (see below) and MacRoman text becomes UTF-8; inside character and string literals the original bytes are kept as octal escapes.

Many of the headers set structure alignment with `#pragma options align=...`, which our compiler does not know. The tool replaces each such line with an include of the project's own [`sdk/include/sdk/align_*.h`](../include/sdk/), which says the same with `#pragma pack`; `make sdk-layout-check` checks the result. Two differences between the pragmas were searched for in every header that could be made to compile, alone or after another (2026-12-23):

- Apple's compilers round a `mac68k` structure of single bytes up to an even size; `#pragma pack(2)` does not. Six structures are affected, and `--pad` ([`odd_structures.txt`](odd_structures.txt)) marks them: `CMMultichannel5Color`, `CMMultichannel7Color`, `NBPEntity`, `Level1VersionTuple`, `LinkTargetTuple`, `SoftwareInterleaveTuple`. A structure of your own of this kind needs the same mark.
- In PowerPC-aligned structures Apple aligns a `double` or 64-bit number that is not first to 4, GCC to 8. No structure in these headers is affected.

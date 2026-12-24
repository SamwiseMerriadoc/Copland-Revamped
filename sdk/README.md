# Developer kit (base)

The start of a kit for writing programs, servers and drivers for Copland D11E4. It grows from [`templates/`](../templates/README.md). What is here builds on Linux with the project's toolchain. **Nothing that the kit adds beyond the two templates has run on a machine yet** (see [`tests/sdk_probes/`](../tests/sdk_probes/README.md)).

| Part | What it does |
| --- | --- |
| `tools/host/sdkindex` | Lists what every code fragment of a disk image imports and exports, and makes the kit lists |
| `tools/sdk/make_kits.sh` | One command from a disk image and Apple's link libraries to the export index and all kit lists |
| `tools/host/sdkbuild` | One command from C sources and a small description to a program, server or library, with the kit check |
| `tools/host/sdkheaders` | Checks header files read from original discs by SHA-256 and converts them |
| `sdk/rules/` | Calling rules: how each call must be made |
| `sdk/additions/` | Calls that Apple's link libraries do not list, added by the project |
| `sdk/include/` | The compatibility header that lets Apple's headers compile with GCC, and a small `string.h` |
| `sdk/lib/` | Helper code: `SDK_CallTVector`, for calls through a pointer from Apple's code |
| `sdk/apple/` | The place for Apple's header files ([about it](apple/README.md)) |
| `tools/host/sdkrules`, `tools/sdk/make_rules.sh` | Work out calling rules from Apple's headers |
| `sdk/samples/` | A server with its client library, a program with a worker task, Copland's push button ([about them](samples/README.md)) |

## Kits

Each source file is compiled for one kit. A call that the kit's list does not hold stops the build, and the message names the file, the call and the kits that have it.

| Kit | For | Made from Apple's list |
| --- | --- | --- |
| `application` | Programs with windows, control panels, background programs | `AppMacOS8` together with `AppSystem7orMacOS8` |
| `application-macos8` | The same, without the older libraries such as `InterfaceLib` | `AppMacOS8` |
| `server` | Servers | `Server` |
| `worker` | Kernel tasks inside a program (the project's own kit) | `Server` |
| `driver-*` | Plug-ins, one kit per family | `Plugin*` |

A list holds only the calls that D11E4 really exports, because its exports decide what loads. The lists hold Apple's names in bulk, so they are not in the repository. Make your own:

```bash
tools/sdk/make_kits.sh IMAGE STUBDIR build/sdk_kits
```

`IMAGE` is a D11E4 disk image (only read). `STUBDIR` holds the link libraries of Apple's DDK 0.4 disc as MacBinary files. `make sdk-templates` uses the lists in `build/sdk_kits` (or `SDK_KITS=DIR`); without them it skips the kit check and says so.

Some calls that D11E4's own servers and programs use (`ServerCreated`, `LookupServer`) are in none of Apple's lists, and `FindFolderFSObject` is not in its server list. The project adds them in [`sdk/additions/`](additions/); the lists are refused if D11E4 does not export one of their calls.

**Text objects in a server.** Apple's server link library lists the text object calls under the library `TextObjects`. In D11E4 that library imports Quickdraw, Fonts, Memory and MixedMode, so a server that imports it pulls the Toolbox into its address space. The server and worker kits list the same calls under `TextObjectsNonBlue`, which Apple's `ProcessServer` uses.

**File names in a server.** The File Manager's preemptive calls (`FSObjectCreateRef` and its relatives) take a name as a TextObject, and it must be a *persistent* one: give it memory of your own with `InitPersistentTextObject`, then put the characters in with `InstallTextIntoTextObject`. Both come from `TextObjectsNonBlue`. A TextObject made another way (for example by `ConvertCStringToTextObject`) is refused with the debugger message `invalid object name text object` (seen on a machine; the check is `IsPersistentTextObject`, read from the File Manager's code). `tests/sdk_probes/echo_server.c` shows it.

**What a server cannot load.** `LowMem`'s start-up routine crashes in a server's task (seen on a machine: a server that imported `TextObjects`, which leads to `LowMem`, stopped there while its libraries were being loaded, and its client got no answer). So `sdkbuild` refuses a server whose calls come from `LowMem` or from any library that needs it, and names the way from the one to the other. `make_kits.sh` writes the whole list (`server.unsafe`) from the disk image; `TextObjects` and `LowMem` are refused even without it. Weak imports count too. Without `server.unsafe` in the kit folder, `sdkbuild` warns that only those two names are checked. A few of D11E4's own programs with "Server" in their name do import such libraries; why that works for them is not known.

## Windows

Copland's own controls (`HIPushButton` and the others in `HIControls`) need Copland's own kind of window. In a window made with `NewCWindow`, `GetHIWindow` returns 0 and the system asserts that the window was not created with the new interface (seen on a machine).

- **Use:** an `HIWindow` object, set up with its `InitWindow` method, which Apple's `HIWindows.h` declares. In D11E4 that method makes its window with `NewBackingWindowRefIn` (read in the library's code). Pass `kHIWindowDefaultRootPanel`, so that controls have somewhere to go.
- **A control must be in a panel.** `InitPushButton` makes the control in the window but adds it to no panel, and the window's update draws only the panels in its root panel: on a machine every call succeeded and the button did not appear. Get the root panel with `GetRootPanel` and add the button with `AddSubPanel` (read in the code of `HIWindows` and `HIEmbeddingPanels`; with this step the button was drawn on a machine).
- **The classic calls** get the window's `WindowRef` as the current port after the object's `SetPort`. Hand an update event to the object's `HandleUpdate` and a click to its `HandleMouseDown`; the sample passes no Apple events, which the library's code does not need for an update or a click in the contents.
- **On the disk:** the Finder and a few system libraries use `NewWindowRef` and `NewWindowRefIn` of `Windows` instead. Apple's headers on the disc do not declare those, so the kit does not use them.

See [`samples/button/`](samples/button/push_button.c). On a machine (pm7500) the sample's button was drawn under its text.

## Apple's headers

With `--sdk sdk`, `sdkbuild` compiles C sources against the installed headers ([how to install them](apple/README.md)) behind [`include/sdk/compat.h`](include/sdk/compat.h). Sources of a server or a driver are compiled with `BUILDING_PREEMPTIVE_CODE`. 265 of 296 headers compile when included on their own in a program's source (2026-12-23; a few fewer in a server's); the others need another header first, or one that the disc does not have. `make sdk-layout-check` compares the sizes and offsets of common structures with the Macintosh's published ones. The structures that needed extra padding are listed in [`apple/README.md`](apple/README.md).

## Calls through a pointer

A pointer from Apple's code to a routine is a transition vector, not a code address. Call it with `SDK_CallTVector` ([`lib/sdk_call.h`](lib/sdk_call.h)), up to eight argument words (`SDK_CallTVector9` for nine). `make sdk-call-test` checks it on a PowerPC user-mode emulator.

## Waiting

A kernel wait that does not block (time limit 0) answers `kernelIncompleteErr` (-2401) when nothing is there, and a timed wait that runs out answers `kernelTimeoutErr` (-2415), so a poll must accept the first (seen on a machine with `WaitOnKernelQueue`; see [`samples/worker/worker_wait.h`](samples/worker/worker_wait.h)).

## Building a program

```bash
build/Release/tools/host/sdkbuild --kits build/sdk_kits templates/control-panel-program/example_panel.sdk.json
```

The description is JSON; its members are listed at the top of [`tools/host/sdkbuild/sdkbuild.c`](../tools/host/sdkbuild/sdkbuild.c). The result is a MacBinary file in `build/sdk/`, ready to copy onto a scratch copy of a disk image. Without kit lists, `--no-check` builds with the libraries that the description or the rules name.

## Calling rules

Our compiler and Apple's libraries pass some arguments differently, and a wrong call compiles without a warning. So every call needs a line `library name rule`:

| Rule | Meaning |
| --- | --- |
| `plain` | At most 8 words of arguments, nothing passed specially |
| `stack=N` | N more words (1 to 8) go on the stack |
| `data` | A data symbol, such as a class data block |
| `no=REASON` | The toolchain cannot make this call yet |

A structure passed by value (a `Point`, for example), a 64-bit number, floating point and a variable number of arguments are such cases. A 4-byte structure can be declared as a 32-bit number. The check does not read your declarations: a rule says what the call needs, and the declaration has to follow it.

For `Kernel`, `Synchronization`, `Timing` and `MemAllocators` the rules are worked out from Apple's headers, with the compiler's own view of each argument, for the calls that D11E4 exports:

```bash
tools/sdk/make_rules.sh build/sdk_kits
```

This writes `build/sdk_kits/headers.rules`, which `sdkbuild` reads with the lists (local, as the lists are). Calls that return a structure (most of `Timing`, such as `UpTime`) are marked `no=`: the two compilers may well agree there, but it has not been tried. A rule does not cover a routine that you pass to Apple's code, such as a task's entry: it has to be a transition vector (see the worker sample).

A `Point` passed by value is the common case outside these libraries: [`include/sdk/points.h`](include/sdk/points.h) declares those Toolbox calls with a 32-bit number and makes Apple's names unusable in that file.

[`rules/base.rules`](rules/base.rules) covers the two templates and [`rules/som.rules`](rules/som.rules) the few SOM calls; each sample has its own small file.

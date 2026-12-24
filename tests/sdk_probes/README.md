# Developer kit: test programs

`make sdk-probes` builds MacBinary files into `build/pef/sdk_probes/`.

**So far on a machine (pm7500, emulator):** the first echo server, started at start-up, ended in an unmapped memory access in a server task, and the Mac did not reach a usable desktop. The likely cause, read from D11E4's import tables and not yet confirmed by a run: it imported `TextObjects`, which brings the Toolbox into a server. The server now imports `TextObjectsNonBlue` and is started on demand. The changed programs have **not run yet**.

| File | Goes to | Question |
| --- | --- | --- |
| `EchoServer.bin` | `Mac OS Folder:Server Libraries` | Does D11E4 start a server that we add? |
| `EchoServerMinimal.bin` | instead of `EchoServer.bin` | The same with only the kernel calls and `ServerCreated`: no file, no log |
| `EchoClient.bin` | a folder `SDK` on the start disk | Does a program find the server by name and get an answer? |

The programs write their logs into `SDK`. The server writes to `SDK:Server Log`, which must exist before the start (an empty text file). Use a scratch copy of a disk image (Rule 15).

The server follows Apple's sample server, `SimpleSerialServer`, read from D11E4: a library with a `'srvr'` resource (options 0x04: found by name, started when a program first looks for it, not privileged), which calls `ServerCreated` with an object. The client calls `LookupServer` and `SendMessageSync`. `mkcfmapp --server` writes the resource.

The push button test is now the sample [`sdk/samples/button`](../../sdk/samples/README.md), built with Apple's headers; the offsets that the first version took from the class descriptions inside D11E4's libraries agree with those headers.

`layout_check.c` (`make sdk-layout-check`) and `call_test.c` (`make sdk-call-test`) are compile and user-mode checks of the kit's headers and call helper; they are not programs for Copland.

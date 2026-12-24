# Samples

Programs to copy. Each builds against Apple's headers with the kit check: `make sdk-samples` (needs the [headers](../apple/README.md), the kit lists and `headers.rules`; see the [kit's page](../README.md)). The three samples have run on a machine (pm7500). The results go to `build/sdk/samples/` as MacBinary files. The programs write their logs into a folder `SDK` on the start disk, which must exist.

| Sample | What it shows | How you see that it works |
| --- | --- | --- |
| [`echo/`](echo/) | A server and a client library (`echo_lib.h`) that hides `LookupServer` and `SendMessageSync`, with an error for each way it can fail | The window says the server answered; `SDK:Echo Log` ends `RESULT: YES` |
| [`worker/`](worker/) | A long calculation in a second task (`CreateTask`), its end reported to a kernel queue, the window staying usable | `SDK:Worker Log` holds a line about once a second with the passes of the event loop while the task runs, and ends `primes 283146`, `RESULT: YES`. Click and drag the window while it counts, or close it: the task is asked to stop and waited for (see below) |
| [`button/`](button/) | One `HIPushButton` in the root panel of an `HIWindow` object, called from C through the class data blocks | The button is drawn under the line of text; `SDK:Button Log` |

**What stopping a worker means here.** Stopping is by agreement: the program sets a flag, the worker looks at it before each number it tests, and the program waits for the kernel's notification that the task has ended. A task with a long step between two looks at the flag stops that much later. If the notification has not come after a second, the program calls `TerminateTask` once and goes on waiting; it never ends while the task may still run on its variables. The flag has stopped the sample's worker on a machine; the `TerminateTask` path has never run.

The echo server goes into `Mac OS Folder:Server Libraries`; the programs anywhere on the start disk. `make sdk-echo-lib-test` checks the client library's error handling on a PowerPC user-mode emulator with a made-up server; which errors Copland's kernel really gives for a server that has ended is not known yet.

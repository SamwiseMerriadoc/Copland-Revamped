# Contributing to the Copland Revamped Project

Thank you for wanting to help. This page says how a contribution gets in, what we need with it, and what we can't accept.

## The short version

1. For anything bigger than a small fix, open an issue first and say what you plan to do.
2. Fork the repository and work on a branch of your fork.
3. Keep to one topic for each pull request.
4. Run the checks, and test on a machine or emulator if your change affects the system.
5. Open a pull request against `develop` and fill in the form.

The project owner reads and decides every pull request. That can take a while, and not everything will fit the current stage. The [roadmap](documentation/mvp/roadmap.md) shows what is planned when, and the [status page](documentation/progress/current-status.md) shows where things stand now.

## What we can't accept

- **Apple's ROMs, disk images, programs, libraries, fonts, pictures or source code**, whole or in part. This includes disassembly listings and decompiled code. A few instructions quoted to explain a finding are fine.
- **Leaked or confidential material**, from anyone.
- **Code you have no right to give away.** If part of your work comes from another project, say which one and under what license.
- **Anything that records or sends what people do on their computer**, such as logs of network connections.
- **Serial numbers, passwords, and personal details**, including those visible in screenshots or logs.

If you aren't sure about a file, describe it in an issue before you upload it. Removing something from a public repository afterward is hard.

See also the [security and provenance policy](SECURITY.md) and the [code of conduct](CODE_OF_CONDUCT.md).

## License and credit

The project uses the [MIT License](LICENSE). By opening a pull request you confirm that you have the right to contribute the work, and that it may be published under that license. Changes to the DingusPPC emulator patch are under GPL-3.0, like DingusPPC itself.

Tell us in the pull request how you want to be credited: by name, by a nickname, or not at all. Your Git commits are public and show the name and email address set in Git. If you don't want them seen, change them before your first commit.

## Code

- **Language:** C99. Please add no new Python; we are replacing what is left.
- **Style:** the [`.editorconfig`](.editorconfig) file, which means 4 spaces in C and Markdown, and tabs in the `Makefile`.
- **Compilers:** code that runs on the host has to build without warnings with GCC and with Microsoft's compiler.
- **Tests:** a new function or a repair comes with a unit test that fails without it. Tests must run without Apple files, so use small made-up data.

Build instructions are [here](documentation/development/build-instructions.md). Before you open a pull request, run:

```bash
make check-min
```

It builds everything, runs the unit tests and checks the documentation, and it says which parts it skipped. If you have the PowerPC cross-compiler installed, run `make check` instead.

## Patches to Copland's own code

Our patches change Apple's libraries on the user's own disk. Every one has to be readable and checkable:

- **The source in assembly**, in [`patch_source`](tools/host/goldenpatch/patch_source/README.md), with an entry in its [coverage list](tools/host/goldenpatch/patch_source/COVERAGE.md). Patches of one or two instructions go in the [list of small patches](tools/host/goldenpatch/patch_source/SMALL_PATCHES.md) instead.
- **Which file it changes**, where, and the SHA-256 of the original file.
- **A check of the original bytes** before anything is written. If they don't match, the patcher must refuse.
- **Never change a disk image in place.** Work on a copy.

## Testing on a machine

If your change affects the running system, tell us:

- **The machine:** the exact model, processor and amount of RAM, and whether it is a real Mac or an emulator, with its version.
- **The disk:** which image or Power Patcher version you started from, and every change made to it.
- **What you did and what happened,** including what didn't work.
- **A picture.** For a start on a new machine, show About This Macintosh.

Report what you saw, not what you expect. "Starts to the desktop, then freezes" is a useful result. Before a change goes onto our disks, we test it on all three supported machines: the Power Macintosh 7500, the Beige G3 and the Power Macintosh 7100/80.

## Ports to other machines

Ports are welcome, and they are best grown in your own fork. Please open an issue early, so that two people don't do the same work. We list a machine as working only after:

1. we have seen the evidence above,
2. someone other than the author has repeated the result from written steps, and
3. the three supported machines still pass their tests with the change.

Parts that help every machine can come in earlier, as small pull requests of their own.

## Work made with AI tools

It is allowed, and much of this project was made that way. Say so in the pull request, and check the result yourself: you answer for it as for your own work. Never submit a test result that nobody ran.

## Reporting a problem

Open an issue with the machine, the disk or Power Patcher version, the steps, and what you saw. A screenshot helps. Please don't attach disk images or ROMs.

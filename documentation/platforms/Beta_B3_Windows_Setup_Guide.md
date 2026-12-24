# Beta B3 "Piedmont" — Setting Up the Emulated Macs on a Windows PC

> **This guide is ONLY for Beta B3 "Piedmont".**
> It sets up the two emulated Macs exactly as the project ran them for Beta B3 (repository state of
> 1 December 2026, with Failure F-24 cleared, or later on `main` while Beta B3 is the current milestone).
> When the project moves to a later milestone, this guide will be out of date. Do not use it for
> Beta B2, Beta B2-S, any Alpha stage or any later stage.

**Who this is for:** someone with a Windows PC who has never done this before. You do not need to
know how to program. You will copy and paste commands, one at a time, exactly as written.

**How long it takes:** about 1 to 2 hours the first time, most of it waiting for downloads and
builds.

**What you will have at the end:** two emulated Power Macintosh computers running Apple's
unreleased "Copland" operating system (Mac OS 8, developer release D11E4), as patched by this project
for Beta B3:

| Emulated Mac | Short name used everywhere | Disk image it boots |
| --- | --- | --- |
| Power Mac 7500 | `pm7500` | `copland_b3_piedmont_256mb_pm7500.img` |
| Beige Power Mac G3 | `pmg3dt` | `copland_b3_piedmont_256mb_gossamer.img` |

The emulator does not open a window on your screen. It runs out of sight and saves pictures of the
Mac's screen ("screenshots") into a folder, which you open in Windows to see what happened. This is
deliberate: it is how the project runs its tests.

---

## Contents

1. [Before you start: what you need](#part-1-before-you-start-what-you-need)
2. [How to type commands (read this once)](#part-2-how-to-type-commands-read-this-once)
3. [Install Ubuntu inside Windows (WSL)](#part-3-install-ubuntu-inside-windows-wsl)
4. [Put the five private files in a folder on Windows](#part-4-put-the-five-private-files-in-a-folder-on-windows)
5. [Install the tools](#part-5-install-the-tools)
6. [Download the project from GitHub](#part-6-download-the-project-from-github)
7. [Build the emulator](#part-7-build-the-emulator)
8. [Copy the private files into the project](#part-8-copy-the-private-files-into-the-project)
9. [Build the two Beta B3 disk images](#part-9-build-the-two-beta-b3-disk-images)
10. [Start the two Macs](#part-10-start-the-two-macs)
11. [Look at the results](#part-11-look-at-the-results)
12. [Optional: the full 15-test stress suite](#part-12-optional-the-full-15-test-stress-suite)
13. [If something goes wrong](#part-13-if-something-goes-wrong)
14. [Rules to keep](#part-14-rules-to-keep)
15. [Reference: exact versions and fingerprints](#part-15-reference-exact-versions-and-fingerprints)

---

## Part 1. Before you start: what you need

### 1.1 Your computer

- Windows 11, or Windows 10 version 22H2. Check: press the **Windows key**, type `winver`, press
  **Enter**. A box shows your version.
- A 64-bit Intel or AMD processor (almost every Windows PC from the last ten years).
- At least **8 GB of memory** (16 GB is better).
- At least **15 GB of free disk space** on drive C:.
- An internet connection.
- You must be able to sign in to Windows as an **administrator** (an account that can install
  programs).

### 1.2 A GitHub account with access to the project

The project's code is kept on GitHub in a **private** repository:
`https://github.com/jrpflight/Copland-Restore`.

1. If you do not have a GitHub account, make one at `https://github.com/signup`.
2. Send your GitHub user name to the project owner and ask to be added to **Copland-Restore**.
3. GitHub sends you an email invitation. Open it and click **Accept invitation**.

You cannot continue past Part 6 without this.

### 1.3 Five private files from the project owner

Some files cannot be published on GitHub because Apple owns them (or because they hold machine
settings that go with them). Ask the project owner for these **five** files, and make sure each name
is **exactly** as shown, including spaces, dashes and the `&` signs:

| # | Exact file name | What it is |
| --- | --- | --- |
| 1 | `1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM` | Start-up chip contents ("ROM") of the Power Mac 7500 |
| 2 | `1997-11 - 79D68D63 - Power Mac G3 desktop.ROM` | ROM of the Beige Power Mac G3 |
| 3 | `copland_b2_outer_banks.img` | The starting Copland hard-disk image (about 120 MB) |
| 4 | `nvram.bin` | Saved firmware settings for the Power Mac 7500 (8 KB) |
| 5 | `pram.bin` | Saved parameter memory for the Power Mac 7500 (less than 1 KB) |

Part 8 shows you how to check that each file is the correct, undamaged copy.

**Keep these files private.** Do not post them anywhere and never add them to GitHub.

---

## Part 2. How to type commands (read this once)

Most of this guide happens in a black text window called a **terminal**. You give the computer
instructions by typing a **command** and pressing **Enter**.

- In this guide, every command is in a grey box like this:

  ```bash
  echo hello
  ```

- **Copy and paste instead of typing.** Select the text in the grey box, press **Ctrl+C**, click
  inside the terminal window, then **right-click** once. Right-click pastes in the Ubuntu window.
  Then press **Enter**.
- **One box at a time.** Paste one box, press **Enter**, and **wait** until the computer has
  finished. You know it has finished when you see the **prompt** again at the bottom: a line that
  ends with `$`, for example `alex@MYPC:~$`. Only then paste the next box.
- **Passwords are invisible.** When the terminal asks for your password, nothing appears on the
  screen as you type. That is normal. Type it and press **Enter**.
- **Capital letters, spaces and symbols matter.** Copy them exactly.
- **Lots of text scrolling past is normal.** Only stop if you see the word `error` near the end
  or the prompt does not come back. Part 13 lists common problems.
- `~` means "my home folder" in Ubuntu. You do not need to replace it.

---

## Part 3. Install Ubuntu inside Windows (WSL)

The project's tools need Linux. Windows has a built-in, free feature called **WSL** (Windows
Subsystem for Linux) that runs Ubuntu Linux inside Windows. You install it once.

1. Click the **Start** button, type `PowerShell`.
2. In the results, **right-click** **Windows PowerShell** and choose **Run as administrator**.
   Click **Yes** if Windows asks for permission.
3. In the blue PowerShell window, paste this and press **Enter**:

   ```powershell
   wsl --install -d Ubuntu-24.04
   ```

4. Wait until it says the installation is complete. If it asks you to **restart** the computer, do
   so now.
5. After the restart, an **Ubuntu** window may open on its own. If it does not, click **Start**,
   type `Ubuntu 24.04`, and open it.
6. The first time, Ubuntu asks you to create a **user name** and **password**:
   - User name: one word, lower-case letters only, for example `alex`.
   - Password: choose one and **write it down**. You will need it in Part 5.
     (Remember: nothing appears on screen while you type it.)
7. When you see the prompt ending in `$`, Ubuntu is ready.

**From now on, "the Ubuntu window" means this window.** To open it again later: **Start**, type
`Ubuntu 24.04`, press **Enter**.

> If `wsl --install` says WSL is already installed, run `wsl --install -d Ubuntu-24.04` anyway; it
> adds Ubuntu 24.04. If it says "Ubuntu-24.04 is already installed", simply open it from the Start
> menu.

---

## Part 4. Put the five private files in a folder on Windows

1. Open **File Explorer** (the yellow folder icon).
2. Click **This PC**, then double-click **Local Disk (C:)**.
3. Make a new folder: right-click an empty space, **New**, **Folder**, and name it exactly:

   ```text
   CoplandFiles
   ```

4. Put the five files from Part 1.3 into `C:\CoplandFiles`. Do not put them in sub-folders and do not
   rename them.

Ubuntu sees this folder as `/mnt/c/CoplandFiles`.

---

## Part 5. Install the tools

In the **Ubuntu window**, paste each box, press **Enter**, and wait for the `$` prompt each time.
The first command asks for the Ubuntu password you created in Part 3.

```bash
sudo apt update
```

```bash
sudo apt install -y git gh build-essential cmake pkg-config libsdl2-dev libasound2-dev python3 python3-pil xvfb xdotool imagemagick hfsutils gcc-powerpc-linux-gnu binutils-powerpc-linux-gnu binutils-m68k-linux-gnu
```

This downloads and installs about 1 GB and can take 5 to 15 minutes.

What these are, in case you are curious: `git` and `gh` download code from GitHub; `build-essential`,
`cmake`, `pkg-config`, `libsdl2-dev` and `libasound2-dev` build the emulator (the last one is its sound support); `python3` and `python3-pil` run the
project's scripts; `xvfb`, `xdotool` and `imagemagick` give the emulator an invisible screen, move
its mouse and take its screenshots; `hfsutils` reads Macintosh disks; the two `powerpc` packages
build the small test program that runs inside the emulated Mac; `binutils-m68k-linux-gnu` builds the
small 68K (older Mac) test program used by the last stress test in Part 12.

---

## Part 6. Download the project from GitHub

### 6.1 Sign in to GitHub from Ubuntu

```bash
gh auth login
```

It asks several questions. Use the **arrow keys** to choose and **Enter** to confirm:

1. "Where do you use GitHub?" → choose **GitHub.com**.
2. "What is your preferred protocol for Git operations?" → choose **HTTPS**.
3. "Authenticate Git with your GitHub credentials?" → type **Y** and press **Enter**.
4. "How would you like to authenticate GitHub CLI?" → choose **Login with a web browser**.
5. It shows a **one-time code** such as `ABCD-1234`. Write it down, then press **Enter**.
6. If no web browser opens by itself, open your normal Windows web browser and go to
   `https://github.com/login/device`.
7. Sign in to GitHub if asked, type the one-time code, and click **Continue** and **Authorize**.
8. Back in the Ubuntu window, wait until it says **Logged in as** your user name.

### 6.2 Download the project

```bash
cd ~
```

```bash
gh repo clone jrpflight/Copland-Restore
```

This creates the folder `~/Copland-Restore`. If it says "Could not resolve to a Repository", your
invitation from Part 1.2 has not been accepted yet.

> Important: keep the project inside Ubuntu's home folder (`~`), exactly as above. Do **not** put it
> under `/mnt/c/...` (your Windows drive). The emulator's connections do not work there.

---

## Part 7. Build the emulator

The emulator is **DingusPPC**, a free Power Mac emulator. The project uses one specific version of
it plus the project's own changes (a "patch" file stored in the project). These commands download
that exact version, apply the changes, and build it.

```bash
cd ~
```

```bash
git clone https://github.com/mist64/dingusppc.git
```

```bash
cd ~/dingusppc
```

```bash
git checkout 8dcac6fb160adfd8860c2252fba321d412b2c8a6
```

(It prints a message about a "detached HEAD". That is normal.)

The emulator uses two helper libraries that are downloaded separately. This fetches the exact
versions that belong to this emulator version:

```bash
git submodule update --init --recursive
```

```bash
git apply ~/Copland-Restore/tools/scripts/dingusppc_copland.patch
```

(This prints nothing if it worked. If it prints `error`, see Part 13.)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build -j 4
```

The last command takes several minutes. When the prompt returns, check that the emulator was built:

```bash
ls -l ~/dingusppc/build/bin/dingusppc
```

It should print one line ending in `dingusppc`. If it says `No such file or directory`, see Part 13.

Now connect the emulator to the project (the project looks for it at `third_party/dingusppc`):

```bash
ln -s ~/dingusppc ~/Copland-Restore/third_party/dingusppc
```

---

## Part 8. Copy the private files into the project

Make the folders the files go into:

```bash
mkdir -p ~/Copland-Restore/assets/rom ~/Copland-Restore/assets/disk-images ~/Copland-Restore/build/b2s_stress_env/golden ~/CoplandSource
```

Copy the two ROM files:

```bash
cp /mnt/c/CoplandFiles/*.ROM ~/Copland-Restore/assets/rom/
```

Copy the starting disk image (it is kept outside the project, in `~/CoplandSource`):

```bash
cp /mnt/c/CoplandFiles/copland_b2_outer_banks.img ~/CoplandSource/
```

Copy the two settings files:

```bash
cp /mnt/c/CoplandFiles/nvram.bin /mnt/c/CoplandFiles/pram.bin ~/Copland-Restore/build/b2s_stress_env/golden/
```

### 8.1 Check that every file is the correct copy

Each file has a unique "fingerprint" (called a SHA-256 checksum). If even one byte is different,
the fingerprint is completely different.

```bash
cd ~/Copland-Restore
```

```bash
sha256sum assets/rom/*.ROM ~/CoplandSource/copland_b2_outer_banks.img build/b2s_stress_env/golden/*.bin
```

Compare the long numbers with this list. **The first 16 characters are enough** to compare by eye:

| File | Fingerprint must start with |
| --- | --- |
| `1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM` | `098b588dbe12fdfa` |
| `1997-11 - 79D68D63 - Power Mac G3 desktop.ROM` | `024a58cbd78d2f01` |
| `copland_b2_outer_banks.img` | `0405747399943ade` |
| `nvram.bin` | `894bb45ce96971d0` |
| `pram.bin` | `9a5497e53f70d4e5` |

The full fingerprints are in Part 15. If any file does not match, stop and ask the project owner for
a fresh copy of that file.

---

## Part 9. Build the two Beta B3 disk images

The project never edits Apple's original disk image. Instead, a script makes **new** disk images
from it, with all of the project's fixes applied (for Beta B3 this includes the Finder menu named
**"Piedmont"**, the fixes for Failures F-23, F-24 and F-25, and the 68K compatibility fixes). There is
one image for each Mac.

Three small libraries made by the project go into the images: `68kExceptionVectors` (68K
compatibility), `GestaltHardware` (hardware information for 68K programs) and the project's rebuild
of `BlockStorageServer` (the disk server). The exact copies that the project uses are stored in the
repository (`config/pef/canonical/`), and the commands below use them. Do not build your own copies
for this step: the build stamps the time into each library, and a different compiler version makes
different bytes, so the fingerprints below could not match.

```bash
cd ~/Copland-Restore
```

Image for the Power Mac 7500 (takes about a minute):

```bash
python3 tools/image-analysis/b2s_golden_patcher.py --src ~/CoplandSource/copland_b2_outer_banks.img --finder-menu-title Piedmont --classic-compat --blue-box-68k-vectors config/pef/canonical/68kExceptionVectors.pef --gestalt-hardware config/pef/canonical/GestaltHardware.pef --block-storage-server config/pef/canonical/BlockStorageServer.pef --out assets/disk-images/copland_b3_piedmont_256mb_pm7500.img > /dev/null
```

Image for the Beige G3 (note the extra word `--gossamer`):

```bash
python3 tools/image-analysis/b2s_golden_patcher.py --src ~/CoplandSource/copland_b2_outer_banks.img --gossamer --finder-menu-title Piedmont --classic-compat --blue-box-68k-vectors config/pef/canonical/68kExceptionVectors.pef --gestalt-hardware config/pef/canonical/GestaltHardware.pef --block-storage-server config/pef/canonical/BlockStorageServer.pef --out assets/disk-images/copland_b3_piedmont_256mb_gossamer.img > /dev/null
```

Check that both images came out exactly right:

```bash
sha256sum assets/disk-images/*.img
```

| File | Fingerprint must start with |
| --- | --- |
| `copland_b3_piedmont_256mb_gossamer.img` | `fae4d579852f1426` |
| `copland_b3_piedmont_256mb_pm7500.img` | `02ecfbb1f60a6238` |

If both match, your disk images are **byte-for-byte identical** to the project's Beta B3 images of 2026-12-16.
If they do not match, see Part 13.

> **Newer project images (2026-12-22).** The project's own images now carry more fixes: F-31 (Disk Copy 6), F-33 (Apple Printer Utility) and F-34 (MacBench) since 2026-12-19, F-30 (Chooser), F-32 (Apple Events), FBB-13, About This Macintosh and the "Appalachia" menu since 2026-12-20, and FBB-18 (HyperCard's dividers), the BlockStorageServer fixes, `NewGestaltValue` and `TEGetHiliteRgn`, FBB-15 to FBB-17 (GraphicConverter, Speedometer and SimpleText), FBB-19 (MacDraw Pro on the 7100) and F-39 (`PBHGetDirAccess`) since 2026-12-21, and FBB-20 (resource file lengths and dates), F-40 (Apple events with an empty target), F-35 to F-37 (damaged resource files and fonts), FBB-14 (the QuickTime 2.5 installer), FBB-21 (SimpleText's lost events), FBB-22 and FBB-23 (two kinds of 68K system call) since 2026-12-22. Only the project's C tool `goldenpatch` applies them; the Python command above stops at the 2026-12-16 images. Those are complete for everything this guide does. The newer images start with `e90a158b130484ed` (Power Mac 7500) and `033a1349f8e04e01` (Beige G3).

---

## Part 10. Start the two Macs

> **Note (2026-12-24).** STRESS-07 of the current project tree opens the "Sounds & Monitors" panel. The disks
> that Part 9 makes do not have it, so the current test reports `PANEL_NOT_OPENED` on them. Before the two test
> commands, switch the project folder to the tree that fits this guide (13 December 2026):
>
> ```bash
> cd ~/Copland-Restore && git checkout da12cef1
> ```
>
> Git prints a note about a "detached HEAD"; that is expected. After Part 11, go back with `git checkout -`.

Each command below starts one emulated Mac, boots Copland to the desktop, opens the Monitors control
panel and changes the screen's colour depth several times (this is stress test "STRESS-07"), takes
screenshots, and then shuts the Mac down. Each one takes about **3 minutes**. Nothing appears on
your screen while it runs; that is normal.

**Run them one at a time.** Wait for the first to finish before starting the second.

```bash
cd ~/Copland-Restore
```

Power Mac 7500:

```bash
python3 tests/b2s_stress_env/run_b2s_phase2_stress.py --tests 7 --machine pm7500 --golden-img assets/disk-images/copland_b3_piedmont_256mb_pm7500.img
```

Beige G3:

```bash
python3 tests/b2s_stress_env/run_b2s_phase2_stress.py --tests 7 --machine pmg3dt --golden-img assets/disk-images/copland_b3_piedmont_256mb_gossamer.img
```

**What success looks like.** Near the end of each run you see a line like:

```text
[STRESS-07    ] verdict=SURVIVED           faults=0 (Display Color-Depth & Resolution Switching Torture ...)
```

`verdict=SURVIVED` and `faults=0` mean the Mac booted, ran the test and kept working. The next line
may say `target_exercised=False`; that is a known limitation of the test's own picture check and does
**not** mean failure.

---

## Part 11. Look at the results

Every run makes a new folder named after the date and time, for example
`20261130_190519_STRESS_07_display_depth_torture`. To open it from Windows:

1. Open **File Explorer**.
2. Click in the address bar at the top, paste this, and press **Enter** (replace `YOURNAME` with
   the Ubuntu user name you chose in Part 3):

   ```text
   \\wsl.localhost\Ubuntu-24.04\home\YOURNAME\Copland-Restore\build\b2s_stress_env\runs
   ```

3. Open the newest folder, then the **screenshots** folder inside it. Double-click the pictures:

   | Picture | What it should show |
   | --- | --- |
   | `00_desktop.png` | The Copland desktop: purple pattern, menu bar `File  Edit  View  Piedmont`, icons `Copland HD` and `Trash` |
   | `01_gx_active.png` | The GX Slidemaster demo running |
   | `02_monitors_open.png` | The Monitors control panel open |
   | `03_grays.png` | The screen switched to shades of grey |
   | `04_colors.png` | The screen switched back to colour |
   | `06_after_depth_storm.png` | The desktop still working after the colour changes |

The same folder holds `result.json` (the machine-readable result) and `dingusppc.log` (the
emulator's own log). Copies of the screenshots are also placed in
`~/Copland-Restore/screenshots/<date>/`.

To see the Beta B3 Finder menu named **Piedmont**, look at the top menu bar in `00_desktop.png`.

---

## Part 12. Optional: the full 15-test stress suite

Beta B3's main deliverable is a 15-test "Copland Stress Suite" (CST). It runs tests at the
firmware level and inside Copland. Each machine takes about **20 to 25 minutes**. Run one at a time.

```bash
cd ~/Copland-Restore
```

```bash
python3 tests/b3_stress_suite/run_cst.py --machine pm7500
```

```bash
python3 tests/b3_stress_suite/run_cst.py --machine pmg3dt
```

**Expected result for Beta B3** (this is what the project itself gets):

- `CST-01` to `CST-15`: **PASS**, and the last line says `VERDICT PASS`.
- During `CST-15` (the last test) an alert briefly appears on the emulated Mac: **"The application
  "CST Fault Helper" has unexpectedly quit, because an error of type 1 occurred."** That is the test
  working: a small 68K program crashes on purpose, exactly as it would on a real Mac with System 7.5.5.
  The script checks the alert and clicks **OK** by itself. Do not touch the emulated Mac while it runs.
- Each machine takes a few minutes (about 2 minutes on the project's computer, after the Mac has
  started).

---

## Part 13. If something goes wrong

| What you see | What to do |
| --- | --- |
| `wsl --install` says virtualization is not enabled | Virtualization must be turned on in your PC's BIOS/UEFI settings ("Intel VT-x" / "AMD-V" / "SVM"). Search the web for your PC model plus "enable virtualization", or ask someone who knows your PC. |
| `sudo: ... incorrect password` | Type the Ubuntu password from Part 3 (not your Windows password). |
| `E: Unable to locate package` during Part 5 | Run `sudo apt update` again, then repeat the install command. Check that you are on **Ubuntu 24.04**: `lsb_release -a`. |
| `gh repo clone` says it could not find the repository | Accept the GitHub invitation (Part 1.2), then run `gh auth login` again. |
| `cmake` says `thirdparty/cubeb does not contain a CMakeLists.txt file` | The helper libraries were not downloaded. Run `cd ~/dingusppc && git submodule update --init --recursive`, then repeat the two `cmake` commands. |
| `git apply` prints `error: patch failed` | You are not on the right DingusPPC version. Run `cd ~ && rm -rf ~/dingusppc` and repeat Part 7 from the start. |
| `cmake` says `Could not find a package configuration file provided by "SDL2"` | Part 5 did not finish. Repeat the Part 5 install command. |
| `ln: failed to create symbolic link ... File exists` | The link already exists from an earlier try. That is fine; continue. |
| `cp: cannot stat '/mnt/c/CoplandFiles/...'` | The file is not in `C:\CoplandFiles`, or its name is not exact. Compare with Part 1.3. |
| A fingerprint in Part 8 does not match | That file is the wrong version or damaged. Get a fresh copy from the owner. |
| A fingerprint in Part 9 does not match | First make sure every Part 8 fingerprint matched. Then make sure your project copy is up to date: `cd ~/Copland-Restore && git pull`, and repeat Part 9. If it still does not match, tell the owner the fingerprint you got. |
| Part 9 prints `WARNING: ... is not the canonical 68kExceptionVectors.pef` | The command did not use the project's stored copy of the library. Copy the Part 9 commands again exactly (they name `config/pef/canonical/68kExceptionVectors.pef`). |
| `golden image not found` or `ROM missing` | A file is in the wrong folder. Repeat Part 8 and Part 9. |
| The run prints `verdict=BOOT_FAILED` | Check that `~/Copland-Restore/build/b2s_stress_env/golden/nvram.bin` and `pram.bin` exist (Part 8). Make sure no other run is going at the same time, then try again. |
| A run seems stuck for more than 30 minutes | Press **Ctrl+C** in the Ubuntu window to stop it. Then run `pkill -f dingusppc` and `pkill Xvfb`, and start again. |
| The Beige G3 run says `IO System startup failure` | It was started with the Power Mac 7500 image. Use the Beige G3 command from Part 10 exactly (it names the `gossamer` image). |

If you are still stuck, send the owner the **last 30 lines** of the Ubuntu window (select them with the
mouse, right-click to copy) and the name of the run folder.

---

## Part 14. Rules to keep

1. **One Mac at a time.** Never start a second run while one is still going. They share an invisible
   screen and get in each other's way.
2. **Never change the disk images by hand.** Every run copies the image first and works on the copy.
   If you think an image is damaged, delete it and rebuild it with Part 9.
3. **Never upload the private files** (ROMs, disk images, `nvram.bin`, `pram.bin`) anywhere, and never
   add them to GitHub. The project is already set up to ignore them.
4. **Do not run `git commit` or `git push`** unless the project owner asks you to.

### Coming back another day

Open the Ubuntu window and type:

```bash
cd ~/Copland-Restore
```

Then start the Macs as in Part 10. You do not need to repeat Parts 3 to 9.

### Getting the latest project version (while still on Beta B3)

```bash
cd ~/Copland-Restore && git pull
```

If the owner tells you the disk images changed, repeat Part 9. If they tell you the emulator patch
changed, delete the emulator (`rm -rf ~/dingusppc`) and repeat Part 7.

---

## Part 15. Reference: exact versions and fingerprints

| Item | Exact value |
| --- | --- |
| Milestone | Beta B3 "Piedmont" (opened 2026-11-30) |
| Project repository | `https://github.com/jrpflight/Copland-Restore`, at the Beta B3 image promotion of 6 December 2026 or later (branch `feat/f22-b2s-ndrv-live` until it is merged into `main`) |
| Linux | Ubuntu 24.04 LTS under WSL 2 |
| Emulator source | `https://github.com/mist64/dingusppc.git`, commit `8dcac6fb160adfd8860c2252fba321d412b2c8a6` (branch `copland-boot`) |
| Emulator patch | `tools/scripts/dingusppc_copland.patch`, SHA-256 `f39993536d036a4edc2d27e5a2128720d012ace4639c16a1cf85590949f855c9` |
| Emulator helper libraries | git submodules pinned by that commit: `thirdparty/cubeb` `f8633c0c9217ed5499fdda391946d416c52e6809`, `thirdparty/capstone` `ab8892658790eb44f03b9047c6765bc3812d1ae1` |
| Emulator build | CMake, `Release`, default options; ALSA sound backend |
| Power Mac 7500 ROM | SHA-256 `098b588dbe12fdfa3d388636e431ccae69cd1c6e984801267b9b2602babbfd22` |
| Beige G3 ROM | SHA-256 `024a58cbd78d2f019b36cf7c043e4e0c9a493935fed5b8b835279d8496b4aedb` |
| Source disk image `copland_b2_outer_banks.img` | SHA-256 `0405747399943ade7c786b0933dc106cef3345d274137726bd6432c93cef4c78` |
| `nvram.bin` (Power Mac 7500 firmware settings) | SHA-256 `894bb45ce96971d03d7a2e6b78de495a3ed5035139dd6768fbf8c2806f336678` |
| `pram.bin` | SHA-256 `9a5497e53f70d4e5ca8307855c1ab709b255889d6c31603d9d098a42cb10026f` |
| Project libraries (stored in the repository) | `config/pef/canonical/68kExceptionVectors.pef` SHA-256 `aab5f07d9c5c6f6f7274fba28642718b8690c16f5191b1b36def674558a89dc8`; `GestaltHardware.pef` `5fa7367745283bb68dfce6b5fab5eb45c2fe91e71440d3ad643a807ff6127198`; `BlockStorageServer.pef` `6432923d6dec8ae44ee3430b4d6ff2bd2b0a1af33ce2ca2fdd5ceaf31ae88bc6` |
| Beta B3 Power Mac 7500 image | `copland_b3_piedmont_256mb_pm7500.img`, SHA-256 `02ecfbb1f60a623824f56ccca556a4c510ead36d5c65e0582801c0170afb0ee2` (2026-12-16; the project's current image, with the B4 fixes of 2026-12-19 and 2026-12-20, is `76b242e75fc9381b88b178980ea34459586f00123c9122edb6abd7379c1e2ff4`) |
| Beta B3 Beige G3 image | `copland_b3_piedmont_256mb_gossamer.img`, SHA-256 `fae4d579852f1426d20034dd85bbab3ab841b3e374249308fe5d1616c80b276d` (2026-12-16; current: `6b13605cda1a0649b5febc504b29e3b07d93532184974b1cd30b3c3a0641ea59`) |
| Emulated memory | 128 MB (the scripts' default) |

**What "exact" means here.** The disk images, ROMs, firmware settings, emulator source code and test
scripts are identical to the project's: the fingerprints prove it. The emulator program itself is
built on your computer, so its file is not byte-identical to the project's build (a different
compiler version), but it is built from the identical source code with the same settings.

**How this guide was checked.** On 30 November 2026 every command box in Parts 5 to 10 was copied
out of this file and run unchanged in a fresh Ubuntu 24.04 system (a container), using a fresh copy
of the repository at commit `36959b5` and the five private files placed at `/mnt/c/CoplandFiles`.
The only steps left out were the GitHub sign-in and download (Part 6), which need a personal account.
Results:
- every fingerprint in Parts 8 and 9 matched;
- STRESS-07 gave `verdict=SURVIVED faults=0` on both the Power Mac 7500 and the Beige G3; the
  Beige G3 desktop showed the **Piedmont** menu;
- a short run of the Part 12 suite (`--only 14`) passed, which confirms the PowerPC test program
  builds.

**Re-checked on 1 December 2026 for the F-24 update** (fresh Ubuntu 24.04 containers, with Ubuntu's
own `hfsutils` and `binutils-m68k-linux-gnu` 2.42): both Part 9 commands, run exactly as
written, gave the two fingerprints above; and the 68K test program for Part 12 came out byte-identical
to the project's. Parts 7 and 10 did not change in this update and were not repeated.

**24 December 2026:** the note in Part 10 was added. The `git checkout da12cef1` step has not been run in the
test container, and the results above are from the trees of the dates given.

See the notes in [`development-log.md`](../progress/development-log.md). The full Part 12 suite was
not run inside the test container; its expected result is the project's own (runs `20261201_164300`
and `20261201_164506`). Parts 3, 4 and 11 use standard Windows features and were written from
Microsoft's documented procedure; they have not been carried out on a Windows PC by the project.

Related technical documents (not needed to follow this guide): the
[CST suite specification](../testing/CST_Suite_Specification.md), the
[stress-environment README](../../tests/b2s_stress_env/README.md) and the
[Beta stress failure ledger](../failures/LEDGER.md).

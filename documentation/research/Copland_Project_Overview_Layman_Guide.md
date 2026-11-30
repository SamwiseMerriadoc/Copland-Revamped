# Reviving Mac OS Copland — Plain-Language Project Overview

- **Current Stage:** Beta Milestone B2-S (In Progress)
- **Target System:** Apple Copland Build D11E4 (1996)
- **Timestamp (NYC):** 2026-11-24 13:23 EST
- **Timestamp (Berlin):** 2026-11-24 19:23 CET
- **Distribution:** INTERNAL DISTRO ONLY

## Section 0 — Project Charter & Scope Disclosure
This is an independent historical preservation, reverse-engineering, and clean-room reconstruction project. Its goal is to study, stabilize, document, and keep alive Apple's cancelled 1996 Mac OS Copland prototype (developer build D11E4) so it can boot and run reliably on modern computers. Original 1996 Apple system files are kept strictly separate from our newly written open-source code, hardware drivers, and emulator improvements. Every milestone is verified through automated live testing on real emulated hardware.

## 1. What Was Mac OS Copland?
In the mid-1990s, Apple's classic Macintosh operating system was showing its age. If a single program froze, the entire computer often froze with it, and running several heavy apps at once could quickly overwhelm the machine. To fix this, Apple launched an ambitious internal rewrite codenamed **Copland**, planned as "Mac OS 8."

Copland was designed to be a clean-sheet modern operating system underneath a familiar Macintosh desktop. It introduced a new microkernel called **NuKernel** (the core traffic controller that keeps apps isolated from one another), a crisp gray-and-cobalt visual theme called **Platinum**, and forward-looking graphics and document technologies known as **QuickDraw GX** and **OpenDoc**.

However, Copland grew too complex and fell behind schedule. In August 1996, Apple cancelled the project and eventually acquired NeXT instead — which became the foundation of modern macOS. Only a handful of fragile internal developer prototypes survived, the most famous being build **D11E4**. Left untouched, D11E4 is notoriously unstable: it struggles to boot, crashes when opening windows or menus, and halts when launching its own built-in apps.

## 2. Why This Project Exists & Core Goals
- **Digital Preservation:** Keep Apple's 1996 Copland prototype alive and bootable on everyday modern computers (starting with Fedora Linux and expanding cross-platform) instead of letting it vanish with failing vintage hardware.
- **Real-World Stability:** Track down and fix the unfinished 1996 prototype bugs that originally caused Copland to freeze at startup, crash inside the desktop Finder, or halt whenever a user launched an application.
- **Open Understanding:** Map out how Copland's internal pieces actually work and rebuild key system services from scratch in clean, readable C code — turning a mysterious black box into open engineering documentation.
- **Modern Hardware Reach:** Teach Copland to use capabilities that were unfinished or nonexistent in 1996: larger hard drives, up to 256 MB of memory, virtual USB storage drives, and faster PowerPC G3 machines.

## 3. How It Works: Three Layers in Plain English
1. **Layer 1 — The Virtual Macintosh (DingusPPC Emulator):** Recreates a 1995 Power Macintosh 7500 (and a 1997 Beige Power Mac G3) in software on modern Fedora Linux, enhanced with our virtual PCI USB 1.0 controller (`OhciUsb`).
2. **Layer 2 — The Restored Operating System (Copland D11E4):** Starts from the genuine 1996 prototype and applies minimal, verified repairs where unfinished code breaks — such as expanding the virtual hard drive to 256 MB and enlarging early memory pools to support up to 256 MB of RAM.
3. **Layer 3 — Clean-Room Services & Automated Test Lab:** Clean-room C99 replacements for core system components (storage, display, device management, and USB/Ethernet drivers), paired with an isolated test lab that boots Copland, clicks menus, launches apps, captures screenshots, and flags any crash or warning automatically.

## 4. What We Have Accomplished So Far
| Milestone | Status | Plain-Language Breakthroughs |
| :--- | :--- | :--- |
| **Alpha Stage** | Complete | Catalogued the 1996 disk image, documented how Copland boots and organizes its system services, and achieved our first repeatable desktop boots under emulation. |
| **Beta B1 ("Tidewater")** | Complete | Stabilized the core boot path and built the first clean-room replacements for core storage, display, and process services. |
| **Beta B2 ("Outer Banks")** | Complete | Fixed four severe Finder desktop crashes (file lists, copying, and window handling), verified across 5 consecutive escalating stress runs with zero crashes. |
| **Beta B2-S (Current)** | In Progress | Added a working virtual USB controller, delivered a native Fedora Linux boot kit, fixed the 120 MB disk-space trap, broke the 64 MB RAM ceiling up to 256 MB, got 5/5 native apps running cleanly, and built a separated stress-test lab. |

### Three Recent Breakthroughs Explained Simply
- **Solving the Universal App Crash (Disk Space):** Copland's virtual memory creates ~56 MB of swap files on every boot, leaving only 8 MB free on the original 120 MB virtual hard drive. Expanding the drive to **256 MB** solved the crash across the board with zero binary hacks.
- **Breaking the 64 MB Memory Ceiling (Now 128 MB & 256 MB):** Four internal startup buffers were hardcoded to 256 KB each — too small to track the memory map for 128 MB or more. Expanding those buffers to 1 MB each unlocked clean desktop boots at both **128 MB and 256 MB of RAM**.
- **5 out of 5 Built-In Apps Launching Cleanly:** After bypassing one leftover 1996 debug warning in the Time Manager, all five native Copland applications (*AppleTalk Setup*, *GXSlidemaster*, *MonitorsCP*, *Chooser*, and *StartupOpenTptATBC*) launch cleanly with zero faults.

## 5. Long-Term Scope & Roadmap
- **Near Term (Closing Beta B2-S):** Design and run a new standardized stress-test suite inside our isolated lab (sustained multi-app multitasking, rapid menu/window stress, 128–256 MB endurance runs, and strict automated pass/fail verification).
- **Medium Term (Beta B3 "Piedmont" & B4):** Complete 68k compatibility and System 7.5.5 stability (B3), then achieve full driver parity for target PowerPC hardware, verify complete memory isolation between the Classic environment and NuKernel, pass an exhaustive stress test suite without a single kernel panic or memory leak, and validate QuickDraw GX / OpenDoc and the Prototype SDK (B4).
- **Long Term (Preservation & SDK):** Package a turnkey, reproducible preservation kit for modern Linux, Windows, and macOS hosts paired with complete clean-room documentation and a lightweight developer toolkit.

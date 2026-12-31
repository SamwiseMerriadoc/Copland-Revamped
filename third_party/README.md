# Third-Party Dependencies

| Dependency | Purpose | License | Integration |
| --- | --- | --- | --- |
| **DingusPPC** | PowerPC Macintosh hardware emulator (`pm7500`, `pmg3dt`, `pm7100` and the other model machines) | GPL-3.0 (upstream `LICENSE`); the project patch `tools/scripts/dingusppc_copland.patch` is a derivative and is GPL-3.0 too | External checkout + `tools/scripts/dingusppc_copland.patch` |
| **SDL2** | Video/input/audio backend for DingusPPC | zlib | System package (`libsdl2-dev` / `SDL2-devel` / `vcpkg`) |
| **GNU Binutils / GCC (`powerpc-linux-gnu-gcc`, or `powerpc64-linux-gnu-gcc -m32` on Fedora; the Makefile detects either)** | PowerPC 601 big-endian freestanding C99 cross-compiler | GPL-3.0 | Host toolchain package |
| **GNU libhfs (hfsutils 3.2.6)** | Writes the HFS disk in the end-user patcher prototype (`tools/power-patcher/`) | GPL-2.0-or-later; the prototype links it, so that directory is GPL-2.0-or-later too | Not in this repository: `tools/power-patcher/fetch_libhfs.sh` fetches Fedora's source package at build time and checks its SHA-256 |
| **GTK 4 and GLib (GIO)** | Window and HTTPS download of the end-user patcher prototype | LGPL-2.1-or-later | System packages (`gtk4-devel`, `glib2-devel`; TLS from `glib-networking`) |
| **lwIP 2.2.1** | TCP/IP stack for Copland (IPv4 core: IP, ICMP, ARP, DHCP, DNS, UDP, TCP); later wrapped as an Open Transport module | BSD, 3-clause (`third_party/lwip/2.2.1/COPYING`; the notice stays in every file) | In-tree copy of unmodified upstream files + patches; see third_party/lwip/README.md |

#!/bin/sh
# Start DingusPPC with a second display card in slot A1 (two windows), for tests with two monitors:
#   dingusppc_second_screen.sh DINGUSPPC [DingusPPC arguments...]
# The card is the emulator's ATI Mach64 GX with the project's stand-in ROM (tools/pci-display, no Apple code),
# which is written into the current folder, where DingusPPC looks for it. That ROM was written for Open
# Firmware 1.0.5 (-m pm7500).
set -eu
emulator=$1
shift
here=$(cd "$(dirname "$0")" && pwd)
made=$(mktemp -d)
trap 'rm -rf "$made"' EXIT
${CC:-cc} -std=c99 -O2 -o "$made/rom" "$here/../pci-display/mach64_fcode_rom.c"
"$made/rom" 113-32900-004_Apple_MACH64.bin >/dev/null
rm -rf "$made"
trap - EXIT
exec "$emulator" --pci_A1 AtiMach64Gx "$@"

#!/usr/bin/env bash
# boot.sh [extra qemu args...]: start the 68K System 7.5.5 reference (QEMU q800 = Quadra 800, MC68040)
# in a rootless podman container, displayed on Xvfb :45. Disk: s755_ref68k.img (SCSI 0); CD: 7.5.5 CD (SCSI 3).
# QIMG= selects the QEMU container image (default: patched 8.2.9 from tools/qemu-m68k; stock Fedora = localhost/s755-qemu68k:f40); PRAM= selects the PRAM file (default pram.img); CD=none to boot without the CD; DISK= to override the SCSI-0 disk image; DISK2= adds a SCSI-1 disk.
T=$(dirname "$(readlink -f "$0")"); REPO=$(cd "$T/../../.." && pwd); cd "${S755_68K_WORK:-$REPO/build/s755_ref68k}"
if pgrep -x dingusppc >/dev/null || pgrep -x qemu-system-m68 >/dev/null; then
  echo "boot.sh: an emulator is already running; shut it down or run stop.sh first" >&2; exit 1; fi
P=$(dirname "$REPO")   # workspace root (ROM symlink targets live here)
H=$PWD
CDARGS=()
if [ "${CD:-s755}" != none ]; then
  CDARGS=(-drive "file=${CDIMG:-$REPO/build/s755_reference/s755_cd.iso},format=raw,media=cdrom,if=none,id=cd0,readonly=on"
          -device scsi-cd,scsi-id=3,drive=cd0)
fi
# PRAM: 256-byte file backing the Quadra's parameter RAM (VIA1), so control-panel settings persist
PRAMF=${PRAM:-pram.img}
[ -f "$PRAMF" ] || truncate -s 256 "$PRAMF"
# ICOUNT=N: QEMU instruction counting, each guest instruction = 2^N ns; align=on keeps guest time locked to real time
# Default ICOUNT=6 (15.6 M instr/s, calibrated 2026-12-01 as closest to a real 33 MHz Quadra 800); ICOUNT=off = free-running.
ICOUNT=${ICOUNT:-6}; ICARGS=(); [ "$ICOUNT" != off ] && ICARGS=(-icount "shift=$ICOUNT,sleep=on,align=on")
HDARGS2=()
if [ -n "${DISK2:-}" ]; then   # optional second disk on SCSI 1 (used while installing from a helper boot disk)
  HDARGS2=(-drive "file=$H/$DISK2,format=raw,media=disk,if=none,id=hd1" -device scsi-hd,scsi-id=1,drive=hd1)
fi
rm -f qemu.log mon.sock
nohup podman run --rm --name s755-ref68k --userns=keep-id --security-opt label=disable \
  -v "$P:$P" -v /tmp/.X11-unix:/tmp/.X11-unix -e DISPLAY=:45 -e SDL_VIDEODRIVER=x11 -w "$H" \
  "${QIMG:-localhost/s755-qemu68k:8.2.9-cal}" qemu-system-m68k -M q800 -cpu m68040 -m 128 \
  -bios "$H/quadra800.rom" -g 640x480x8 -display sdl -name "s755 68K reference" \
  -drive "file=$H/${DISK:-s755_ref68k.img},format=raw,media=disk,if=none,id=hd0" -device scsi-hd,scsi-id=0,drive=hd0 \
  "${ICARGS[@]}" -drive "file=$H/$PRAMF,format=raw,if=mtd" "${HDARGS2[@]}" "${CDARGS[@]}" -monitor "unix:$H/mon.sock,server,nowait" -D "$H/qemu.log" "$@" > emu_stdout.log 2>&1 &
echo "started (podman pid $!)"

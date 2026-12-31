# fake_repo.sh — sourced by test_cstd.sh and test_cmprun.sh: a small made-up repository with fake_dingus in
# DingusPPC's place and a one-partition golden image. Needs $work, $src and $fake; sets $repo, $image and
# $before (the image's checksum).
rm -rf "$work"
repo=$work/repo
mkdir -p "$repo/tests/b3_stress_suite/firmware" "$repo/tools/image-analysis" "$repo/assets/rom" \
    "$repo/assets/disk-images" "$repo/build/cst" "$repo/build/cst68k" \
    "$repo/third_party/dingusppc/build/bin" "$repo/build/b2s_stress_env/golden" "$work/home" "$work/tmp"
cp "$src/tests/b3_stress_suite/firmware/cst_firmware.fs" "$repo/tests/b3_stress_suite/firmware/"
cp "$src/tools/image-analysis/hfs_install_app.sh" "$repo/tools/image-analysis/"
cp "$fake" "$repo/third_party/dingusppc/build/bin/dingusppc"
for n in "1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM" \
    "1995-01 - 9B7A3AAD - Power Mac 7100 (newer).ROM" "1997-11 - 79D68D63 - Power Mac G3 desktop.ROM"; do
    echo rom >"$repo/assets/rom/$n"
done
echo nvram >"$repo/build/b2s_stress_env/golden/nvram.bin"
echo pram >"$repo/build/b2s_stress_env/golden/pram.bin"
HOME=$work/home TMPDIR=$work/tmp
export HOME TMPDIR
# the screen code must never reach a real emulator's window or the real screenshots/ folder
COPLAND_EMU_DISPLAY=:9999
DISPLAY=:9999
export COPLAND_EMU_DISPLAY DISPLAY
unset COPLAND_SCREENSHOT_ROOT COPLAND_NO_SCREENSHOT_ARCHIVE XAUTHORITY || true
mkdir -p "$repo/tests/b3_stress_suite/reference"
cp "$src/tests/b3_stress_suite/reference/"*.png "$repo/tests/b3_stress_suite/reference/"

# 32-bit big-endian number at byte $2 of file $1
be32() {
    printf "$(printf '\\%03o\\%03o\\%03o\\%03o' $(($3 >> 24 & 255)) $(($3 >> 16 & 255)) \
        $(($3 >> 8 & 255)) $(($3 & 255)))" | dd of="$1" bs=1 seek="$2" conv=notrunc status=none
}
put() { printf '%s' "$3" | dd of="$1" bs=1 seek="$2" conv=notrunc status=none; }
# golden image: a one-partition Apple disk with the Startup Items folder and a CST Results file
mkimg() {
    vol=$work/vol.img
    dd if=/dev/zero of="$vol" bs=1k count=1024 status=none
    hformat -l Test "$vol" >/dev/null
    hmount "$vol" >/dev/null
    hmkdir ":Mac OS Folder" ":Mac OS Folder:Startup Items" ":Hardware Support" \
        ":Mac OS Folder:Control Panels" ":Mac OS 8 Applications"
    printf 'panel' >"$work/panel"
    hcopy -r "$work/panel" ":Mac OS Folder:Control Panels:Sounds & Monitors"
    hcopy -r "$work/panel" ":Mac OS 8 Applications:MonitorsCP.ppc"
    printf 'CST results from the disk\n' >"$work/results"
    hcopy -r "$work/results" ":Mac OS Folder:Startup Items:CST Results"
    printf 'xxAAPL,Gossamer\000' >"$work/psm"
    hcopy -r "$work/psm" ":Hardware Support:PSMotherboard"
    printf 'program' >"$work/program"
    hcopy -r "$work/program" ":program"
    hcopy -m ":program" "$repo/build/cst/CSTRunner.bin"
    hcopy -m ":program" "$repo/build/cst68k/CSTFaultHelper.bin"
    hdel ":program"
    humount >/dev/null
    map=$work/map.img
    dd if=/dev/zero of="$map" bs=512 count=64 status=none
    put "$map" 0 ER
    be32 "$map" 2 $((0x02000000 + 0))   # block size 512, then the block count
    be32 "$map" 4 $((64 + 2048))
    put "$map" 512 PM
    be32 "$map" 516 1
    be32 "$map" 520 64
    be32 "$map" 524 2048
    put "$map" 528 Test
    put "$map" 560 Apple_HFS
    be32 "$map" 596 2048
    be32 "$map" 600 51
    cat "$map" "$vol" >"$1"
}
image=$repo/assets/disk-images/golden.img
mkimg "$image"
# a fault that is already in the source image: the free block count of its volume, one too high
plant_old_fault() {
    at=$((64 * 512 + 1024 + 34))
    set -- $(dd if="$image" bs=1 skip=$at count=2 status=none | od -An -tu1)
    v=$(($1 * 256 + $2 + 1))
    printf "\\$(printf '%03o' $((v / 256)))\\$(printf '%03o' $((v % 256)))" |
        dd of="$image" bs=1 seek=$at conv=notrunc status=none
}
before=$(cksum <"$image")

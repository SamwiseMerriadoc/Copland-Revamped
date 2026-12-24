#!/bin/sh
# Makes the developer kit's export index and kit lists from a D11E4 disk image and Apple's link libraries.
#
#   make_kits.sh IMAGE STUBDIR OUTDIR [SDKINDEX]
#
# Run it from the repository's root (it reads sdk/additions/*.list, the project's own additions).
# IMAGE    a D11E4 disk image (only read)
# STUBDIR  the link libraries of the DDK 0.4 disc, each as a MacBinary file <name>.bin (AppMacOS8.bin,
#          Server.bin, Plugin*.bin), copied from "Mac OS 8 Dev. Env. SW:Libraries:MacOS8Libraries:"
# OUTDIR   receives d11e4.tsv (exports), d11e4_imports.tsv, d11e4_kinds.tsv (each export with the lists
#          that hold it), server.unsafe (what a server cannot load) and <kit>.kit / <kit>.missing
#
# The results hold Apple's names in bulk: they stay on the local computer and are never committed.
set -eu
[ $# -ge 3 ] || { echo "usage: make_kits.sh IMAGE STUBDIR OUTDIR [SDKINDEX]" >&2; exit 2; }
image=$1 stubs=$2 out=$3
sdkindex=${4:-build/Release/tools/host/sdkindex}
mkdir -p "$out"
"$sdkindex" image "$image" --out "$out/d11e4.tsv" --imports "$out/d11e4_imports.tsv"
set --
for pair in AppMacOS8:application-macos8 AppMacOS8Transitional:application-transitional AppSystem7:system7 \
    AppSystem7orMacOS8:system7-or-macos8 Server:server PluginADB:driver-adb \
    PluginBlockStorage:driver-blockstorage PluginNuBus:driver-nubus PluginNVRAM:driver-nvram \
    PluginOpenTransport:driver-opentransport PluginPCI:driver-pci; do
    lib=${pair%:*} kit=${pair#*:}
    [ -f "$stubs/$lib.bin" ] || { echo "make_kits.sh: no $stubs/$lib.bin" >&2; exit 1; }
    "$sdkindex" files "$stubs/$lib.bin" --out "$out/stub_$lib.tsv" >/dev/null
    printf '%s: ' "$kit"
    opts=""
    if [ "$kit" = server ]; then
        # D11E4's "TextObjects" library imports the Toolbox (Quickdraw, Fonts, Memory, MixedMode), so a
        # server gets the same calls from TextObjectsNonBlue, as Apple's ProcessServer does.
        opts="--require sdk/additions/server.list --replace TextObjects=TextObjectsNonBlue"
    fi
    # shellcheck disable=SC2086  # the options are two or four words
    "$sdkindex" kit --index "$out/d11e4.tsv" --list "$out/stub_$lib.tsv" $opts --out "$out/$kit.kit" \
        --missing "$out/$kit.missing"
    set -- "$@" --list "$kit=$out/stub_$lib.tsv"
done
# A program's kit: Apple's Mac OS 8 list (the new libraries) together with its list for programs that
# run on both (InterfaceLib and others); D11E4 exports both, and the project's own programs use InterfaceLib.
printf 'application: '
"$sdkindex" kit --index "$out/d11e4.tsv" --list "$out/stub_AppMacOS8.tsv" \
    --list "$out/stub_AppSystem7orMacOS8.tsv" --require sdk/additions/application.list \
    --out "$out/application.kit" --missing "$out/application.missing"
set -- "$@" --list "application=$out/stub_AppMacOS8.tsv" --list "application=$out/stub_AppSystem7orMacOS8.tsv"
# What a server cannot load: every library that needs LowMem (sdkbuild reads server.unsafe).
"$sdkindex" needs --imports "$out/d11e4_imports.tsv" --library LowMem --out "$out/server.unsafe"
# A kernel task inside a program ("worker", ours) may call what a server may call.
cp "$out/server.kit" "$out/worker.kit"
"$sdkindex" mark --index "$out/d11e4.tsv" "$@" --out "$out/d11e4_kinds.tsv"

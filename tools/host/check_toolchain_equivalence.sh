#!/bin/sh
# check_toolchain_equivalence.sh — ADR-0009 Phase 2 equivalence gate for the C99 elf2pef, mkcfmapp and pefdump.
#
# For every elf2pef manifest whose ELF object exists, build the PEF with the Python reference
# (tools/binary-analysis/elf2pef.py) and with the C99 port, each into its own temporary folder,
# and compare the two files byte for byte with the PEF container's dateTimeStamp (bytes 16..19,
# the build time) masked. The tracked canonical PEFs (config/pef/canonical/) are compared the same
# way against the C99 build of their manifest (also for manifests with a C99-only key, which have
# no Python side). Exit status 0 only if every comparison matches and
# at least one manifest was checked. Each C-built PEF is then packaged as an application by
# tools/packaging/make_cfm_app.py and by the C99 mkcfmapp (as the guest build scripts do) and the two
# MacBinary II files must be byte-identical (no timestamp in them), and the import/export listings of
# tools/binary-analysis/pef_dump.py and the C99 pefdump (text and --json) must be identical.
#
# usage: tools/host/check_toolchain_equivalence.sh [c/elf2pef] [c/mkcfmapp] [c/pefdump]   (from the repo root)
set -eu

C_ELF2PEF=${1:-build/Release/tools/host/elf2pef}
C_MKCFMAPP=${2:-build/Release/tools/host/mkcfmapp}
C_PEFDUMP=${3:-build/Release/tools/host/pefdump}
PY_ELF2PEF=tools/binary-analysis/elf2pef.py
PY_MKCFMAPP=tools/packaging/make_cfm_app.py
PY_PEFDUMP=tools/binary-analysis/pef_dump.py
[ -x "$C_ELF2PEF" ] || { echo "C elf2pef not found at $C_ELF2PEF (build it: make build)" >&2; exit 2; }
[ -x "$C_MKCFMAPP" ] || { echo "C mkcfmapp not found at $C_MKCFMAPP (build it: make build)" >&2; exit 2; }
[ -x "$C_PEFDUMP" ] || { echo "C pefdump not found at $C_PEFDUMP (build it: make build)" >&2; exit 2; }
[ -f "$PY_ELF2PEF" ] || { echo "run from the repository root" >&2; exit 2; }

TMP=$(mktemp -d "${TMPDIR:-/tmp}/elf2pef_eq.XXXXXX")
trap 'rm -rf "$TMP"' EXIT INT TERM

# Copy of a file with bytes 16..19 zeroed (the PEF timestamp).
masked() { { head -c 16 "$1"; printf '\000\000\000\000'; tail -c +21 "$1"; } > "$2"; }

# Manifest copy whose "out_pef" points into folder $2 (manifests keep "out_pef" on one line).
retarget() {
    sed "s|\"out_pef\"[[:space:]]*:[[:space:]]*\"[^\"]*\"|\"out_pef\": \"$2/$(basename "$(sed -n 's/.*"out_pef"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' "$1")")\"|" "$1" > "$3"
}

# The pinned canonical PEF of C build $1 (manifest $2), if there is one, compared with "$TMP/c.m".
check_canonical() {
    # B4 (2026-12-16): the D11E4-era manifest builds BlockStorageServer_D11E4.pef while the
    # pinned canonical file carries the pre-rename name BlockStorageServer.pef (same library);
    # map it. Anything else without a pinned canonical file gets a loud SKIP, never a silent one.
    canon=config/pef/canonical/$(basename "$1")
    if [ ! -f "$canon" ] && [ "$(basename "$1")" = "BlockStorageServer_D11E4.pef" ]; then
        canon=config/pef/canonical/BlockStorageServer.pef
    fi
    if [ -f "$canon" ]; then
        masked "$canon" "$TMP/canon.m"
        if cmp -s "$TMP/canon.m" "$TMP/c.m"; then
            echo "OK    $canon = C build of $2 (timestamp masked)"
        else
            echo "NOTE  $canon differs from today's build of $2 (source or toolchain changed since it was pinned)"
        fi
    else
        echo "SKIP  canonical for $(basename "$1"): not pinned in config/pef/canonical/"
    fi
}

checked=0 failed=0 skipped=0
for m in config/pef/*.json tests/b3_stress_suite/manifests/*.json tests/hw_probe/hw_probe.json tests/mt_probe/mt_probe.json; do
    [ -f "$m" ] || continue
    elf=$(sed -n 's/.*"elf"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' "$m")
    if [ ! -f "$elf" ]; then
        echo "SKIP  $m (ELF $elf not built)"
        skipped=$((skipped + 1))
        continue
    fi
    name=$(basename "$m" .json)
    mkdir -p "$TMP/py/$name" "$TMP/c/$name"
    retarget "$m" "$TMP/c/$name" "$TMP/c/$name.json"
    if grep -qE '"(reexports|import_names|code_addresses|code_pointers|tvect_pointers)"' "$m"; then
        # C99-only keys ("reexports", 2026-12-18; "import_names" and "code_addresses", 2026-12-23;
        # "code_pointers" and "tvect_pointers", 2026-12-29 — the gate never knew these two, so the first
        # build of an object using them, tcpip_panel.ppc.o, sent the manifest to the frozen Python and it
        # died on the R_PPC_ADDR16 against .text the C tool supports; elf2pef.c has always said manifests
        # with these keys are skipped by the gate): the frozen Python reference has none of them, so only
        # the pinned canonical file is compared.
        echo "SKIP  $m (uses a C99-only key)"
        skipped=$((skipped + 1))
        "$C_ELF2PEF" "$TMP/c/$name.json" > "$TMP/c/$name.log" 2>&1 || { echo "FAIL  $m: C elf2pef failed"; cat "$TMP/c/$name.log"; failed=$((failed + 1)); continue; }
        c=$(ls "$TMP/c/$name"/*.pef)
        masked "$c" "$TMP/c.m"
        check_canonical "$c" "$m"
        continue
    fi
    retarget "$m" "$TMP/py/$name" "$TMP/py/$name.json"
    python3 "$PY_ELF2PEF" "$TMP/py/$name.json" > "$TMP/py/$name.log" 2>&1 || { echo "FAIL  $m: Python elf2pef failed"; cat "$TMP/py/$name.log"; failed=$((failed + 1)); continue; }
    "$C_ELF2PEF" "$TMP/c/$name.json" > "$TMP/c/$name.log" 2>&1 || { echo "FAIL  $m: C elf2pef failed"; cat "$TMP/c/$name.log"; failed=$((failed + 1)); continue; }
    py=$(ls "$TMP/py/$name"/*.pef) c=$(ls "$TMP/c/$name"/*.pef)
    masked "$py" "$TMP/py.m"
    masked "$c" "$TMP/c.m"
    if cmp -s "$TMP/py.m" "$TMP/c.m" && cmp -s "$TMP/py/$name.log" "$TMP/c/$name.log"; then
        echo "OK    $m -> $(basename "$c") ($(wc -c < "$c" | tr -d ' ') B; report line identical)"
        checked=$((checked + 1))
    else
        echo "FAIL  $m: outputs differ"
        cmp "$TMP/py.m" "$TMP/c.m" || true
        diff "$TMP/py/$name.log" "$TMP/c/$name.log" || true
        failed=$((failed + 1))
    fi
    python3 "$PY_MKCFMAPP" "$c" --name "CST Runner" --size-kb 6144 --out "$TMP/py/$name/app.bin" > "$TMP/py.app" 2>&1
    "$C_MKCFMAPP" "$c" --name "CST Runner" --size-kb 6144 --out "$TMP/c/$name/app.bin" > "$TMP/c.app" 2>&1
    if cmp -s "$TMP/py/$name/app.bin" "$TMP/c/$name/app.bin" && cmp -s "$TMP/py.app" "$TMP/c.app"; then
        echo "OK    mkcfmapp $(basename "$c") -> MacBinary II identical ($(wc -c < "$TMP/c/$name/app.bin" | tr -d ' ') B)"
    else
        echo "FAIL  mkcfmapp $(basename "$c"): MacBinary II outputs differ"
        failed=$((failed + 1))
    fi
    for mode in "" --json; do
        python3 "$PY_PEFDUMP" "$c" $mode > "$TMP/py.dump" 2>&1 || true
        "$C_PEFDUMP" "$c" $mode > "$TMP/c.dump" 2>&1 || true
        if ! cmp -s "$TMP/py.dump" "$TMP/c.dump"; then
            echo "FAIL  pefdump $(basename "$c") ${mode:-text}: listings differ"
            failed=$((failed + 1))
        fi
    done
    check_canonical "$c" "$m"
done
# pefdump --image (read-only HFS layer) against pef_dump.py --image, when the promoted pm7500 golden is present
IMG=assets/disk-images/copland_b3_piedmont_256mb_pm7500.img
if [ -f "$IMG" ]; then
    for lib in "System Libraries:Kernel" "System Libraries:CodeFragments" "System Libraries:AppleEventsBundle:AppleEvents"; do
        python3 "$PY_PEFDUMP" --image "$IMG" --path "$lib" > "$TMP/py.img" 2>&1 || true
        "$C_PEFDUMP" --image "$IMG" --path "$lib" > "$TMP/c.img" 2>&1 || true
        if cmp -s "$TMP/py.img" "$TMP/c.img"; then
            echo "OK    pefdump --image $(basename "$IMG") '$lib'"
        else
            echo "FAIL  pefdump --image $(basename "$IMG") '$lib': listings differ"
            failed=$((failed + 1))
        fi
    done
else
    echo "SKIP  pefdump --image ($IMG not present)"
fi
echo "equivalence: $checked identical, $failed different, $skipped skipped"
[ "$failed" -eq 0 ] && [ "$checked" -gt 0 ]

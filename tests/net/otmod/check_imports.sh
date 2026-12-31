#!/bin/sh
# check_imports.sh ROOT OUTDIR -- static import check of NetNames and OTInetClientLib (needs the built objects/PEFs in OUTDIR/otmod from otmod.mk):
#  1. every undefined symbol of the object is a key of "imports" in the program's json (nothing missing, nothing libc/libgcc);
#  2. every key of "imports" is really used by the object (no stale entry);
#  3. imports from OTInetClientLib are a subset of the "exports" of otinetclient.json, and every export is defined in otinetclient.ppc.o;
#  4. imports from libraries listed in the export list OT_EXPORTS (default ROOT/../net_work/ot_exports.txt, symbols of the D11E4 libraries) exist there;
#     without that file step 4 is skipped with a message (the file is local data, not part of the repository).
set -eu
root=$1; out=$2
src=$root/source/copland/net/otmod
exports=${OT_EXPORTS:-$root/../net_work/ot_exports.txt}
fail=0
nm=powerpc64-linux-gnu-nm
command -v "$nm" >/dev/null 2>&1 || nm=powerpc-linux-gnu-nm
tmp=$(mktemp -d "${TMPDIR:-/tmp}/chkimp.XXXXXX"); trap 'rm -rf "$tmp"' EXIT INT TERM

# json_imports FILE -> "symbol lib" lines (one "key": "value" per line inside "imports")
json_imports() { awk '/"imports"/{on=1;next} on&&/}/{on=0} on{gsub(/[",:]/,""); if (NF>=2) print $1, $2}' "$1"; }
json_exports() { awk '/"exports"/{on=1} on{ if ($0 ~ /\]/) on=0; s=$0; gsub(/.*\[/,"",s); gsub(/\].*/,"",s); gsub(/[",]/," ",s); n=split(s,a," "); for(i=1;i<=n;i++) if (a[i]!="" && a[i]!="exports:") print a[i]}' "$1"; }

check_prog() {   # name object json
    name=$1; obj=$2; js=$3
    [ -f "$obj" ] || { echo "check_imports: FAIL $name: $obj not built"; fail=1; return; }
    "$nm" -u "$obj" | awk '/^ +U /{print $2}' | sort -u > "$tmp/$name.undef"
    json_imports "$js" > "$tmp/$name.imp"
    awk '{print $1}' "$tmp/$name.imp" | sort -u > "$tmp/$name.keys"
    if comm -23 "$tmp/$name.undef" "$tmp/$name.keys" | grep . > "$tmp/$name.miss"; then echo "check_imports: FAIL $name: undefined in the object but not imported in the json:"; cat "$tmp/$name.miss"; fail=1; fi
    if comm -13 "$tmp/$name.undef" "$tmp/$name.keys" | grep . > "$tmp/$name.stale"; then echo "check_imports: FAIL $name: imported in the json but not used by the object:"; cat "$tmp/$name.stale"; fail=1; fi
    echo "check_imports: $name: $(wc -l < "$tmp/$name.undef" | tr -d ' ') undefined symbols, $(wc -l < "$tmp/$name.keys" | tr -d ' ') json imports"
}
check_prog NetNames "$out/otmod/netnames.ppc.o" "$src/netnames.json"
check_prog OTInetClientLib "$out/otmod/otinetclient.ppc.o" "$src/otinetclient.json"
check_prog NetColdRead "$out/otmod/netcoldread.ppc.o" "$src/netcoldread.json"
check_prog TCPIPHolder "$out/otmod/tcpip_holder.ppc.o" "$src/tcpip_holder.json"
check_prog NetPriv "$out/otmod/netpriv.ppc.o" "$src/netpriv.json"
# NetColdRead is a READ-ONLY measurement: no call that writes, creates, resizes or flushes may be imported
if awk '{print $1}' "$tmp/NetColdRead.imp" | grep -E '^(FSWrite|PBWrite|PBHWrite|SetEOF|FSpCreate|FSpDelete|FSDelete|FlushVol|PBSetEOF|PBAllocate|PBHCreate|PBCreate|PBSetCatInfo|FSpOpenRF|PBOpenRF|PBHOpenRF|PBHOpenDF)' ; then echo "check_imports: FAIL NetColdRead imports a call that writes"; fail=1; else echo "check_imports: NetColdRead imports no write call"; fi

# 3. NetNames <-> OTInetClientLib
json_exports "$src/otinetclient.json" | sort -u > "$tmp/lib.exports"
"$nm" "$out/otmod/otinetclient.ppc.o" | awk '$2=="T" || $2=="D"{print $3}' | sort -u > "$tmp/lib.defined"
awk '$2=="OTInetClientLib"{print $1}' "$tmp/NetNames.imp" | sort -u > "$tmp/nn.fromlib"
if comm -23 "$tmp/nn.fromlib" "$tmp/lib.exports" | grep . > "$tmp/x"; then echo "check_imports: FAIL NetNames imports from OTInetClientLib what it does not export:"; cat "$tmp/x"; fail=1; fi
if comm -23 "$tmp/lib.exports" "$tmp/lib.defined" | grep . > "$tmp/x"; then echo "check_imports: FAIL OTInetClientLib exports (json) not defined in the object:"; cat "$tmp/x"; fail=1; fi
awk '$2=="OTInetClientLib"{print $1}' "$tmp/TCPIPHolder.imp" "$tmp/NetPriv.imp" | sort -u > "$tmp/th.fromlib"
if comm -23 "$tmp/th.fromlib" "$tmp/lib.exports" | grep . > "$tmp/x"; then echo "check_imports: FAIL TCPIPHolder imports from OTInetClientLib what it does not export:"; cat "$tmp/x"; fail=1; fi
[ -s "$tmp/nn.fromlib" ] || { echo "check_imports: FAIL NetNames imports nothing from OTInetClientLib"; fail=1; }

# 4. against the D11E4 export list
if [ -f "$exports" ]; then
    for p in NetNames OTInetClientLib TCPIPHolder NetPriv; do
        while read -r sym lib; do
            # Kernel and NameRegistryLib are not in the export list (it holds the Open Transport libraries). Their names are VERIFIED elsewhere: NameRegistryLib exports RegCreateEntry, RegLookupEntry, RegDeleteEntry, RegCreateProperty, RegSetProperty (pefdump of build/snd/pef/NameRegistryLib.pef); the Kernel names are the ones power_server.c / input_devices_library.c already import and run with.
            case $lib in OTInetClientLib|InterfaceLib|Debugger|Timing|Kernel|NameRegistryLib) continue ;; esac
            if ! awk -v L="## $lib " -v S="$sym" 'index($0,L)==1{want=1;next} /^##/{want=0;next} want{n=split($0,a," "); for(i=1;i<=n;i++) if (a[i]==S) {found=1}} END{exit found?0:1}' "$exports"; then
                echo "check_imports: FAIL $p imports $sym from $lib, which is not in the export list"; fail=1
            fi
        done < "$tmp/$p.imp"
    done
    echo "check_imports: imports checked against $exports"
else
    echo "check_imports: step 4 skipped (no export list at $exports; set OT_EXPORTS)"
fi
[ "$fail" = 0 ] && echo "check_imports: ok" || exit 1

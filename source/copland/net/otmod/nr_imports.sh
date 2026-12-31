#!/bin/sh
# nr_imports.sh - filter: reads an elf2pef program manifest (JSON) on stdin, writes it on stdout with the imports netresult.h (nr_report) needs added, each only if it is
# not listed yet.  Used by otmod.mk only for the TEST-program builds with NR_ALL=1 (and the NetEchoP/NetEchoS rules); a build without it uses the manifest unchanged.
# Test programs only: nothing here touches a shipping manifest.
set -eu
extra=""
for s in NewWindow SetPort MoveTo DrawString FSMakeFSSpec FSpCreate FSpOpenDF FSWrite SetEOF FSClose FlushVol; do
    extra="$extra $s"
done
tmp=$(mktemp)
trap 'rm -f "$tmp"' EXIT
cat > "$tmp"
add=""
for s in $extra; do
    if ! grep -q "\"$s\"" "$tmp"; then add="$add    \"$s\": \"InterfaceLib\",\\n"; fi
done
# put the new lines right after the opening of the imports object
awk -v add="$add" 'BEGIN { gsub(/\\n/, "\n", add) } { print } /"imports"[ \t]*:[ \t]*\{/ && !done { printf "%s", add; done = 1 }' "$tmp"

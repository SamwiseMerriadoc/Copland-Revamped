#!/bin/sh
# pack_old_runs.sh — pack the large files of old test runs losslessly (run retention, 2026-12-11).
#
#   tools/scripts/pack_old_runs.sh [--days N] [--dry-run] RUNS_DIR ARCHIVE_DIR
#   make pack-runs            (both build/b2s_stress_env/runs and build/compare/runs, --days 3)
#
# A run folder is <YYYYMMDD>_<HHMMSS>_<kind>[_<machine>...]. Folders whose day is at least N days old (default 3)
# are grouped into one batch per day and kind (comparison runs "…_cmp_<id>_…" form one batch per day), and each
# batch's disk images (*.img) and logs over 20 MB go into ARCHIVE_DIR/<day>_<kind>[_N].tar.zst (zstd -12
# --long=31; related images differ in a few blocks, so a batch packs about 100x). Everything else (JSON,
# screenshots, small logs, compressed *.img.zst disks the harnesses keep) stays where it is.
#
# Per batch: SHA-256 of every original -> tar | zstd to <name>.part -> the archive is streamed back and every
# member's SHA-256 must equal the original's (same set of names) -> rename, manifest <name>.manifest.tsv, an
# ARCHIVED.txt note in each run folder -> an original is deleted only if its size and mtime are unchanged since
# it was hashed. Any failure removes the partial archive and keeps every original.
# Restore: zstd -d --long=31 -c ARCHIVE_DIR/<name>.tar.zst | tar -C RUNS_DIR -xf - [member ...]
# Needs GNU tar (--to-command), zstd and sha256sum. Never run it on a folder a running test is writing to.
set -eu

days=3 dry=0
usage() { echo "usage: $0 [--days N] [--dry-run] RUNS_DIR ARCHIVE_DIR" >&2; exit 2; }
while [ $# -gt 0 ]; do
    case $1 in
        --days) [ $# -ge 2 ] || usage; days=$2; shift 2 ;;
        --dry-run) dry=1; shift ;;
        -*) usage ;;
        *) break ;;
    esac
done
[ $# -eq 2 ] || usage
runs=$1 arch=$2
[ -d "$runs" ] || { echo "$0: no folder $runs" >&2; exit 1; }
case $days in ''|*[!0-9]*) usage ;; esac
for t in zstd sha256sum tar; do command -v $t >/dev/null 2>&1 || { echo "$0: $t not found" >&2; exit 1; }; done
tar --version 2>/dev/null | grep -q 'GNU tar' || { echo "$0: GNU tar is required (--to-command)" >&2; exit 1; }

cutoff=$(date -d "-$days days" +%Y%m%d)
work=$(mktemp -d "${TMPDIR:-/tmp}/pack_runs.XXXXXX")
trap 'rm -rf "$work"' EXIT INT TERM

# batch key of a run folder name, or nothing when it is not a dated run folder
batch_of() {
    printf '%s\n' "$1" | sed -n -e 's/^\([0-9]\{8\}\)_[0-9]\{6\}_.*cmp_[0-9]\{8\}_[0-9]\{6\}_.*/\1_cmp/p' \
        -e 't' -e 's/^\([0-9]\{8\}\)_[0-9]\{6\}_\(.*\)$/\1 \2/p' |
        sed -e 's/^\([0-9]\{8\}\) \(.*\)_\(pm[0-9][0-9a-z]*\|pmg3dt\|gossamer\|performa[0-9]*\)\(_.*\)\{0,1\}$/\1_\2/' \
            -e 's/^\([0-9]\{8\}\) /\1_/'
}

# list "batch<TAB>relative path" of the files to pack
: > "$work/all"
for d in "$runs"/*/; do
    d=${d%/}; name=${d##*/}
    case $name in [0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]_*) ;; *) continue ;; esac
    [ "${name%%_*}" -le "$cutoff" ] || continue
    b=$(batch_of "$name"); [ -n "$b" ] || continue
    find "$d" -type f \( -name '*.img' -o \( -name '*.log' -size +20M \) \) -print |
        while IFS= read -r f; do printf '%s\t%s\n' "$b" "${f#"$runs"/}"; done >> "$work/all"
done
batches=$(cut -f1 "$work/all" | sort -u)
[ -n "$batches" ] || { echo "nothing to pack in $runs (runs older than $days days)"; exit 0; }
[ "$dry" = 1 ] || mkdir -p "$arch"

ok=0 bad=0 freed=0
for b in $batches; do
    awk -F'\t' -v b="$b" '$1 == b { print $2 }' "$work/all" | sort > "$work/files"
    n=$(wc -l < "$work/files"); raw=0
    while IFS= read -r f; do raw=$((raw + $(stat -c %s "$runs/$f"))); done < "$work/files"
    if [ "$dry" = 1 ]; then echo "would pack $b: $n files, $raw bytes"; continue; fi
    name=$b k=2
    while [ -e "$arch/$name.tar.zst" ]; do name=${b}_$k; k=$((k + 1)); done
    part="$arch/$name.tar.zst.part"
    # originals: size, mtime, SHA-256
    : > "$work/orig"
    while IFS= read -r f; do
        printf '%s\t%s\t%s\t%s\n' "$f" "$(stat -c %s "$runs/$f")" "$(sha256sum < "$runs/$f" | cut -d' ' -f1)" \
            "$(stat -c %Y "$runs/$f")" >> "$work/orig"
    done < "$work/files"
    if ! { tar -C "$runs" -cf - --verbatim-files-from -T "$work/files" | nice -n 15 zstd -q -12 --long=31 -T3 -o "$part"; }; then
        rm -f "$part"; bad=$((bad + 1)); echo "FAIL $b: tar | zstd failed (originals kept)"; continue
    fi
    # stream back: "sha256<TAB>name" for every member
    # shellcheck disable=SC2016  # tar's own shell expands this, once per member
    if ! zstd -q -d --long=31 -c "$part" |
        tar -xf - --to-command='printf "%s\t%s\n" "$(sha256sum | cut -d" " -f1)" "$TAR_FILENAME"' |
        sort -t "$(printf '\t')" -k2 > "$work/back"; then
        rm -f "$part"; bad=$((bad + 1)); echo "FAIL $b: archive could not be read back (originals kept)"; continue
    fi
    awk -F'\t' '{ print $3 "\t" $1 }' "$work/orig" | sort -t "$(printf '\t')" -k2 > "$work/want"
    if ! cmp -s "$work/want" "$work/back"; then
        rm -f "$part"; bad=$((bad + 1)); echo "FAIL $b: archive does not match the originals (originals kept)"; continue
    fi
    mv "$part" "$arch/$name.tar.zst"
    { printf '# path (relative to the runs folder)\tsize\tsha256\tmtime\n'; cat "$work/orig"; } > "$arch/$name.manifest.tsv"
    cut -d/ -f1 "$work/files" | sort -u | while IFS= read -r run; do
        {
            echo "Packed $(date +%F) into $arch/$name.tar.zst (SHA-256 in $name.manifest.tsv):"
            awk -v r="$run/" 'index($0, r) == 1 { print "  " $0 }' "$work/files"
            echo "Restore: zstd -d --long=31 -c '$arch/$name.tar.zst' | tar -C '$runs' -xf - '$(awk -v r="$run/" 'index($0, r) == 1 { print; exit }' "$work/files")'"
            echo
        } >> "$runs/$run/ARCHIVED.txt"
    done
    while IFS="$(printf '\t')" read -r f size _sha mtime; do
        if [ "$(stat -c %s "$runs/$f")" = "$size" ] && [ "$(stat -c %Y "$runs/$f")" = "$mtime" ]; then
            rm -f "$runs/$f"; freed=$((freed + size))
        else
            echo "CHANGED since hashing, kept: $f"
        fi
    done < "$work/orig"
    ok=$((ok + 1))
    echo "OK $b -> $name.tar.zst: $n files, $raw bytes -> $(stat -c %s "$arch/$name.tar.zst") bytes"
done
[ "$dry" = 1 ] && exit 0
echo "packed $ok batch(es), $bad failed; freed $freed bytes"
[ "$bad" -eq 0 ]

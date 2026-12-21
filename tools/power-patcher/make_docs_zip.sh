#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# make_docs_zip.sh — release step: ZIP all tracked project documentation at HEAD (owner decision
# 2026-12-02, Option A: everything, including the development log, the failure ledgers and the
# research findings with Apple disassembly excerpts).
#
# Contents: documentation/ plus every other tracked Markdown file (READMEs etc.), from the commit,
# never from uncommitted work. Relative links that point outside the ZIP (to code, configs, ...)
# are rewritten to GitHub links at the same commit.
#
# usage: make_docs_zip.sh <copland-os checkout> <output dir>
set -eu
REPO=$(cd "${1:?usage: make_docs_zip.sh <repo> <outdir>}" && pwd)
OUTDIR=$(mkdir -p "${2:?usage: make_docs_zip.sh <repo> <outdir>}" && cd "$2" && pwd)
GITHUB=${GITHUB_BLOB:-https://github.com/SamwiseMerriadoc/Copland-Revamped/blob}

commit=$(git -C "$REPO" rev-parse HEAD)
short=$(git -C "$REPO" rev-parse --short=12 HEAD)
name="Copland_Documentation_$short"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT INT TERM

git -C "$REPO" ls-files -- documentation >"$tmp/list"
git -C "$REPO" ls-files -- '*.md' | grep -v '^documentation/' >>"$tmp/list" || true
mkdir "$tmp/$name"
while IFS= read -r f; do # from the commit, not the working tree (handles spaces and binaries)
    mkdir -p "$tmp/$name/$(dirname "$f")"
    git -C "$REPO" show "HEAD:$f" >"$tmp/$name/$f"
done <"$tmp/list"

rewritten=0
while IFS= read -r md; do
    case "$md" in *.md) ;; *) continue ;; esac
    awk -v self="$md" -v base="$GITHUB/$commit" -v listfile="$tmp/list" '
        function norm(p,   n, i, a, k, s, out) {
            n = split(p, a, "/"); k = 0
            for (i = 1; i <= n; i++) {
                if (a[i] == "" || a[i] == ".") continue
                if (a[i] == "..") { if (k == 0) return ""; k--; continue }
                s[++k] = a[i]
            }
            out = ""
            for (i = 1; i <= k; i++) out = out (i > 1 ? "/" : "") s[i]
            return out
        }
        function inzip(p,   f) {
            if (p in have) return 1
            for (f in have) if (index(f, p "/") == 1) return 1
            return 0
        }
        BEGIN {
            while ((getline l < listfile) > 0) have[l] = 1
            dir = self; sub(/[^\/]*$/, "", dir)
        }
        {
            line = $0; out = ""
            while (match(line, /\]\([^)]+\)/)) {
                tgt = substr(line, RSTART + 2, RLENGTH - 3)
                anchor = ""
                if ((h = index(tgt, "#")) > 0) { anchor = substr(tgt, h); tgt = substr(tgt, 1, h - 1) }
                repl = substr(line, RSTART, RLENGTH)
                if (tgt != "" && tgt !~ /^[a-z]+:/) {
                    p = norm(dir tgt)
                    if (p != "" && !inzip(p)) { repl = "](" base "/" p anchor ")"; n++ }
                }
                out = out substr(line, 1, RSTART - 1) repl
                line = substr(line, RSTART + RLENGTH)
            }
            print out line
        }
        END { if (n) printf "%d\n", n > "/dev/stderr" }
    ' "$tmp/$name/$md" >"$tmp/out.md" 2>"$tmp/count"
    mv "$tmp/out.md" "$tmp/$name/$md"
    c=$(cat "$tmp/count")
    [ -n "$c" ] && rewritten=$((rewritten + c))
done <"$tmp/list"

printf 'Copland OS reconstruction project documentation\ncommit %s\nlinks outside this ZIP point to %s/%s\n' \
    "$commit" "$GITHUB" "$commit" >"$tmp/$name/ZIP_VERSION.txt"
rm -f "$OUTDIR/$name.zip"
(cd "$tmp" && zip -q -r -X "$OUTDIR/$name.zip" "$name")
echo "$OUTDIR/$name.zip ($(wc -l <"$tmp/list") files, $rewritten links rewritten to GitHub @ $short)"

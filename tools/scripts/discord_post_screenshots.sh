#!/bin/sh
# discord_post_screenshots.sh — post new screenshot runs to Discord (A2 workflow support).
#
#   tools/scripts/discord_post_screenshots.sh [BEFORE] [AFTER]
#
# Called by .github/workflows/discord-screenshots.yml. Reads the NEW rows of
# screenshots/index.csv added in BEFORE..AFTER (GitHub push event, or workflow_dispatch
# inputs; with no arguments it defaults to HEAD~1..HEAD), groups them by run (field 2) in
# first-appearance order, and posts ONE message per run: a three-line caption plus two
# attachments — the machine-info proof image (when found) first, then the run's last
# screenshot whose basename is not *_seek_grab.png. When no machine-info row exists, or it
# is the same file as the last image, only the last image is attached. If BEFORE is empty
# or all zeros (new branch / no previous tip), or is not an ancestor of AFTER, nothing is
# posted and the reason is logged.
#
# Machine-info candidates: basenames matching an ERE in .github/discord/machine_info_patterns.txt
# (grep -E -i, one pattern per line; the traps cmp_tt_a01_launch.png / cmp_tt_a02_launch.png,
# p2_after_about.png and after_chooser_about.png must NOT match). The CSV `file` field is a
# path relative to screenshots/. Rows naming a file that is missing from the checkout are
# skipped with a log line. MAX_RUNS (default 20) caps how many
# runs are posted; the remainder get one summary message pointing at screenshots/index.csv.
# Posts wait 2 s between each other.
#
# Secrets: DISCORD_SC_URL (repository secret; exists only in GitHub Actions). Same rules as
# discord_post_docs.sh: never print the URL, never `set -x`, refuse to post live when the
# variable is empty, exit non-zero on any HTTP error, and on HTTP 429 wait the body's
# retry_after and retry exactly once. DRY_RUN=1 prints the plan (captions + attachment
# paths) plus the exact outbound request (curl argv with the URL shown as <WEBHOOK>, and
# the payload_json body) and validates the payload with `jq -e .`; it calls nothing and
# fails on invalid JSON. Needs: git, curl, awk, sed, mktemp; additionally jq when
# DRY_RUN=1. POSIX sh.
set -eu

INDEX=screenshots/index.csv
PATTERNS=.github/discord/machine_info_patterns.txt
MSG_LIMIT=2000
ZERO_SHA="0000000000000000000000000000000000000000"
HEADER='date,run,machine,cpu,ram_mb,verdict,file,source,sha256'
DRY=${DRY_RUN:-0}
MAX_RUNS=${MAX_RUNS:-20}

log() { printf '%s\n' "$*"; }
die() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }

# ---- arguments ---------------------------------------------------------------
before="" after=""
if [ $# -eq 2 ]; then
    before=$1 after=$2
elif [ $# -ne 0 ]; then
    log "usage: $0 [BEFORE AFTER]" >&2
    exit 2
fi
if [ -z "$before" ] && [ -z "$after" ]; then
    after=$(git rev-parse HEAD 2>/dev/null || true)
    before=$(git rev-parse 'HEAD~1' 2>/dev/null || true)
    if [ -z "$before" ] || [ -z "$after" ]; then
        log "No BEFORE/AFTER given and HEAD~1..HEAD is unavailable — posting nothing."
        exit 0
    fi
    log "No arguments given — defaulting to HEAD~1..HEAD."
fi
if [ -z "$before" ] || [ -z "$after" ]; then
    log "BEFORE and AFTER must both be given (or both omitted) — posting nothing." >&2
    exit 2
fi

if [ "$before" = "$ZERO_SHA" ]; then
    log "BEFORE is all zeros (new branch or no previous tip) — posting nothing."
    exit 0
fi
if ! git cat-file -e "${before}^{commit}" 2>/dev/null ||
   ! git cat-file -e "${after}^{commit}" 2>/dev/null; then
    die "BEFORE ($before) or AFTER ($after) is not a known commit — checkout needs fetch-depth: 0."
fi
if ! git merge-base --is-ancestor "$before" "$after"; then
    log "BEFORE ($before) is not an ancestor of AFTER ($after) — posting nothing."
    exit 0
fi
if [ ! -f "$INDEX" ]; then
    log "$INDEX not in the checkout — posting nothing."
    exit 0
fi

# ---- live-post guard ---------------------------------------------------------
sc_url=${DISCORD_SC_URL:-}
if [ "$DRY" != 1 ] && [ -z "$sc_url" ]; then
    die "DISCORD_SC_URL is empty — refusing to post live."
fi
# The dry run's whole point is validating the exact payload bytes (Claude 16:36:
# a dry run must fail on invalid JSON), so jq is a hard requirement there.
if [ "$DRY" = 1 ] && ! command -v jq >/dev/null 2>&1; then
    die "DRY_RUN=1 validates the payload with jq; jq is not installed."
fi

# ---- temp files --------------------------------------------------------------
workdir=$(mktemp -d)
trap 'rm -rf "$workdir"' EXIT INT TERM
rows=$workdir/rows.txt
runs_tsv=$workdir/runs.tsv
nrun_file=$workdir/nrun
run_rows=$workdir/run_rows.tsv
content_file=$workdir/content.txt
body_file=$workdir/body.json
# Unit separator (0x1F) as the internal field delimiter: it is never IFS whitespace, so
# empty CSV fields (e.g. a run's empty verdict) survive read-splitting intact. A TAB would
# collapse them (IFS-whitespace runs are one delimiter), misaligning every later field.
us=$(printf '\037')

# ---- new rows, grouped by run (first-appearance order) ------------------------
git diff --unified=0 "$before" "$after" -- "$INDEX" |
    grep '^+[^+]' | sed 's/^+//' |
    grep -v "^$HEADER\$" > "$rows" || true

awk -F, -v nargs="$nrun_file" '
NF == 0 { next }
NF != 9 {
    printf "WARNING: skipping malformed index.csv row: %s\n", $0 > "/dev/stderr"
    next
}
{
    run = $2
    if (!(run in seen)) { seen[run] = ++n; order[n] = run }
    printf "%d\037%s\037%s\037%s\037%s\037%s\037%s\n", seen[run], $2, $3, $4, $5, $6, $7
}
END { print n + 0 > nargs }
' "$rows" > "$runs_tsv"
nrun=$(cat "$nrun_file")

if [ "$nrun" -eq 0 ]; then
    log "No new screenshots/index.csv rows in $before..$after — posting nothing."
    exit 0
fi
log "New rows group into $nrun run(s) (MAX_RUNS=$MAX_RUNS)."

# matches_machine_info BASENAME — true when BASENAME matches any ERE in the patterns file.
matches_machine_info() {
    base=$1
    [ -r "$PATTERNS" ] || return 1
    while IFS= read -r pat; do
        case $pat in ''|\#*) continue ;; esac
        if printf '%s\n' "$base" | grep -E -i -q -- "$pat"; then
            return 0
        fi
    done < "$PATTERNS"
    return 1
}

# json_escape_file FILE — print the file's contents as one complete JSON string
# INCLUDING the surrounding double quotes (the old version printed only the closing
# quote, producing invalid JSON — Claude 16:36). Backslash and double-quote are
# escaped, real newlines become \n, tabs \t, carriage returns \r, and every other
# control byte below 0x20 becomes \u00xx; all other bytes (including UTF-8) pass
# through. printf "%s" keeps awk's replacement escaping out of it: "\\\\" is the
# two-char string \\ and "\\\"" is \".
json_escape_file() {
    awk '
    function ord(c,   i) {
        for (i = 1; i < 32; i++)
            if (sprintf("%c", i) == c) return i
        return 0
    }
    BEGIN { printf "\"" }
    {
        line = $0
        n = length(line)
        if (NR > 1) printf "\\n"
        for (i = 1; i <= n; i++) {
            c = substr(line, i, 1)
            if (c == "\\")        printf "%s", "\\\\"
            else if (c == "\"")   printf "%s", "\\\""
            else if (c == "\t")   printf "%s", "\\t"
            else if (c == "\r")   printf "%s", "\\r"
            else if (c < " ")     printf "%s", sprintf("\\u00%02x", ord(c))
            else                  printf "%s", c
        }
    }
    END { printf "\"" }
    ' "$1"
}

# ---- posting (globals: a1, a2, payload -> run_curl sets rc and code) ----------
# build_payload — build the exact multipart payload_json body for $content_file
# into $payload. The live post and the dry run both use this, so the dry run
# exercises the exact bytes that would go on the wire (Claude 16:36).
build_payload() {
    content_json=$(json_escape_file "$content_file")
    payload="{\"content\": $content_json}"
}

# shquote TOKEN — print TOKEN single-quoted for the shell (used to print the
# curl argv exactly, with the secrets-free <WEBHOOK> placeholder).
shquote() {
    printf "'%s'" "$(printf '%s' "$1" | sed "s/'/'\\\\''/g")"
}

run_curl() {
    rc=0
    # Remove any body from an earlier message first: when curl fails before the
    # response (HTTP 000) it does not create $body_file, and a stale body from
    # the previous POST would otherwise be reported as this error's body.
    rm -f "$body_file"
    if [ -n "$a1" ] && [ -n "$a2" ]; then
        code=$(curl --fail-with-body -sS -o "$body_file" -w '%{http_code}' \
            -X POST "$sc_url" \
            --form-string "payload_json=$payload" \
            -F "files[0]=@$a1" \
            -F "files[1]=@$a2") || rc=$?
    elif [ -n "$a1" ]; then
        code=$(curl --fail-with-body -sS -o "$body_file" -w '%{http_code}' \
            -X POST "$sc_url" \
            --form-string "payload_json=$payload" \
            -F "files[0]=@$a1") || rc=$?
    else
        code=$(curl --fail-with-body -sS -o "$body_file" -w '%{http_code}' \
            -X POST "$sc_url" \
            --form-string "payload_json=$payload") || rc=$?
    fi
}

# dry_request — print the exact outbound curl argv for the current $a1/$a2 (URL
# shown as <WEBHOOK>) and validate the payload with jq -e .. A dry run must fail
# on invalid JSON: that is the bug class that broke live posts (missing opening
# quote), and printing captions alone could not catch it.
dry_request() {
    build_payload
    log "----- DRY-RUN outbound request -----"
    log "curl --fail-with-body -sS -o <body_file> -w %{http_code} -X POST <WEBHOOK> \\"
    log "  --form-string $(shquote "payload_json=$payload")"
    if [ -n "$a1" ] && [ -n "$a2" ]; then
        log "  -F $(shquote "files[0]=@$a1") \\"
        log "  -F $(shquote "files[1]=@$a2")"
    elif [ -n "$a1" ]; then
        log "  -F $(shquote "files[0]=@$a1")"
    fi
    log "payload_json: $(printf '%s' "$payload" | wc -c | tr -d ' ') bytes"
    if ! printf '%s' "$payload" | jq -e . >/dev/null 2>&1; then
        die "DRY-RUN: payload_json is not valid JSON — fix the escaper before going live."
    fi
    log "payload_json: jq -e . -> valid JSON"
}

# post_message [ATTACH1] [ATTACH2] — message text comes from $content_file; with no
# attachment arguments the message is text-only.
post_message() {
    a1=${1:-} a2=${2:-}
    build_payload
    run_curl
    if [ "$rc" -ne 0 ]; then
        if [ "$code" = "429" ]; then
            retry_after=$(sed -n 's/.*"retry_after"[[:space:]]*:[[:space:]]*\([0-9][0-9]*\.\?[0-9]*\).*/\1/p' "$body_file" | head -n 1)
            [ -n "$retry_after" ] || die "HTTP 429 without retry_after — not retrying."
            log "HTTP 429 — waiting ${retry_after}s, then one retry."
            sleep "$retry_after"
            run_curl
            [ "$rc" -eq 0 ] || die "HTTP $code on retry — giving up."
        else
            die "HTTP $code — not retrying. Body: $(head -c 200 "$body_file")"
        fi
    fi
}

# ---- per-run processing -------------------------------------------------------
posted_runs=0
unposted=0
i=1
while [ "$i" -le "$nrun" ]; do
    awk -F"$us" -v id="$i" '$1 == id' "$runs_tsv" > "$run_rows"
    run_name=$(head -n 1 "$run_rows" | awk -F"$us" '{print $2}')
    if [ "$posted_runs" -ge "$MAX_RUNS" ]; then
        unposted=$((unposted + 1))
        i=$((i + 1))
        continue
    fi
    last_machine="" last_cpu="" last_ram="" last_verdict=""
    last_img="" mi_img=""
    while IFS="$us" read -r _idx rname rmachine rcpu rram rverdict rfile; do
        [ -n "$rmachine" ] && last_machine=$rmachine
        [ -n "$rcpu" ] && last_cpu=$rcpu
        [ -n "$rram" ] && last_ram=$rram
        [ -n "$rverdict" ] && last_verdict=$rverdict
        base=${rfile##*/}
        case $base in
            *_seek_grab.png) continue ;;
        esac
        # The CSV `file` field is a path relative to screenshots/ (e.g.
        # 2026-12-11/<run>/cmp_mdp_a01_launch.png), not to the repo root.
        fpath=screenshots/$rfile
        if [ ! -f "$fpath" ]; then
            log "SKIP: missing file $fpath (run $rname)"
            continue
        fi
        last_img=$fpath
        if matches_machine_info "$base"; then
            mi_img=$fpath
        fi
    done < "$run_rows"
    if [ -z "$last_img" ]; then
        log "SKIP: run $run_name has no eligible screenshot file — not posted."
        i=$((i + 1))
        continue
    fi
    [ -n "$last_verdict" ] || last_verdict="n/a"
    {
        printf '**%s** · %s · CPU %s · %s MB · verdict %s\n' \
            "$run_name" "$last_machine" "$last_cpu" "$last_ram" "$last_verdict"
        if [ -n "$mi_img" ]; then
            printf 'Machine info: %s\n' "${mi_img##*/}"
        else
            printf 'Machine info: none captured\n'
        fi
        printf 'Last: %s\n' "${last_img##*/}"
    } > "$content_file"
    size_msg=$(wc -c < "$content_file")
    [ "$size_msg" -lt "$MSG_LIMIT" ] || die "caption for run $run_name is $size_msg bytes (>= $MSG_LIMIT)."
    fsize=$(wc -c < "$last_img")
    [ "$fsize" -lt 10485760 ] || die "$last_img is $fsize bytes (>= 10 MB) — refusing to post."
    if [ -n "$mi_img" ]; then
        fsize=$(wc -c < "$mi_img")
        [ "$fsize" -lt 10485760 ] || die "$mi_img is $fsize bytes (>= 10 MB) — refusing to post."
    fi
    if [ "$DRY" = 1 ]; then
        log "----- DRY-RUN run $i/$nrun -----"
        cat "$content_file"
        if [ -n "$mi_img" ] && [ "$mi_img" != "$last_img" ]; then
            a1=$mi_img
            a2=$last_img
            log "attachment 1: $mi_img"
            log "attachment 2: $last_img"
        else
            a1=$last_img
            a2=""
            log "attachment 1: $last_img (single attachment)"
        fi
        dry_request
    else
        if [ "$posted_runs" -gt 0 ]; then
            sleep 2
        fi
        if [ -n "$mi_img" ] && [ "$mi_img" != "$last_img" ]; then
            post_message "$mi_img" "$last_img"
        else
            post_message "$last_img"
        fi
        log "POSTED run $run_name"
    fi
    posted_runs=$((posted_runs + 1))
    i=$((i + 1))
done

# ---- overflow summary message -------------------------------------------------
if [ "$unposted" -gt 0 ]; then
    short_after=$(git rev-parse --short "$after")
    printf '%d more runs in this push were not posted — see screenshots/index.csv @ %s\n' \
        "$unposted" "$short_after" > "$content_file"
    if [ "$DRY" = 1 ]; then
        log "----- DRY-RUN overflow message -----"
        cat "$content_file"
        a1=""
        a2=""
        dry_request
    else
        if [ "$posted_runs" -gt 0 ]; then
            sleep 2
        fi
        post_message
        log "POSTED overflow summary ($unposted run(s))"
    fi
fi

if [ "$DRY" = 1 ]; then
    log "Done (DRY_RUN): $posted_runs run(s) planned$([ "$unposted" -gt 0 ] && printf ', plus 1 overflow message') — nothing was sent."
else
    log "Done: $posted_runs run(s) posted$([ "$unposted" -gt 0 ] && printf ', plus 1 overflow message')."
fi
exit 0
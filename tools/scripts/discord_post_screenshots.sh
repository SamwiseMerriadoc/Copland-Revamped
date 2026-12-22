#!/bin/sh
# discord_post_screenshots.sh — post the approved screenshots to Discord.
#
#   tools/scripts/discord_post_screenshots.sh [BEFORE AFTER]
#   tools/scripts/discord_post_screenshots.sh --check
#
# Owner's rule (2026-12-22): "From here on, only one screenshot per run is to be pushed, and
# *only* if it shows either software running (i.e. programs installers or installed programs)
# *or* system info that lists both the amount of RAM in the machine and the exact machine
# itself." A file name cannot tell what a picture shows, so only the rows of the approved list
# screenshots/discord_picks.csv (run,file,kind,shows) are ever posted. Whoever commits
# screenshots adds a row after looking at the picture; see screenshots/README.md.
#
# Called by .github/workflows/discord-screenshots.yml. Posts the rows that BEFORE..AFTER added
# to the list: one message per row with ONE image and a two-line caption. A row for a run that
# already had a row at BEFORE (an edited caption or a swapped picture) is not posted again.
# With no arguments BEFORE..AFTER is HEAD~1..HEAD. If BEFORE is all zeros (new branch / no
# previous tip), or is not an ancestor of AFTER, nothing is posted and the reason is logged.
# Every added or changed row is checked before the first post; one bad row stops the script
# and nothing at all is posted. MAX_POSTS (default 20) caps the posts of one call; rows over
# the cap are counted in the log and are not posted. Posts wait 2 s between each other.
#
# --check runs the same checks on every row of the list in the working tree and posts nothing.
# It needs no git, network, jq or secret (`make docs` calls it).
#
# Secrets: DISCORD_SC_URL (repository secret; exists only in GitHub Actions). Same rules as
# discord_post_docs.sh: never print the URL, never `set -x`, refuse to post live when the
# variable is empty, exit non-zero on any HTTP error, and on HTTP 429 wait the body's
# retry_after and retry exactly once. DRY_RUN=1 prints the plan (captions + attachment
# paths) plus the exact outbound request (curl argv with the URL shown as <WEBHOOK>, and
# the payload_json body) and validates the payload with `jq -e .`; it calls nothing and
# fails on invalid JSON. Needs: awk, sed, od, tr, mktemp, sha256sum or shasum; to post also
# git and curl; additionally jq when DRY_RUN=1. POSIX sh. Run from the repository root.
set -eu

PICKS=screenshots/discord_picks.csv
INDEX=screenshots/index.csv
PICKS_HEADER='run,file,kind,shows'
MAX_SHOWS=120
MAX_BYTES=10485760
ZERO_SHA="0000000000000000000000000000000000000000"
DRY=${DRY_RUN:-0}
MAX_POSTS=${MAX_POSTS:-20}

log() { printf '%s\n' "$*"; }
die() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }

# ---- arguments ---------------------------------------------------------------
check_only=0
before="" after=""
if [ $# -eq 1 ] && [ "$1" = --check ]; then
    check_only=1
elif [ $# -eq 2 ]; then
    before=$1 after=$2
elif [ $# -ne 0 ]; then
    printf 'usage: %s [BEFORE AFTER | --check]\n' "$0" >&2
    exit 2
fi

# ---- temp files --------------------------------------------------------------
workdir=$(mktemp -d)
trap 'rm -rf "$workdir"' EXIT
trap 'exit 1' INT TERM
all_rows=$workdir/all_rows.csv       # the whole list
old_rows=$workdir/old_rows.csv       # the list at BEFORE
todo=$workdir/todo.csv               # rows to check
post=$workdir/post.csv               # rows to post
index_csv=$workdir/index.csv
content_file=$workdir/content.txt
body_file=$workdir/body.json

# ---- checks ------------------------------------------------------------------
if command -v sha256sum >/dev/null 2>&1; then
    sha256_of() { sha256sum < "$1" | awk '{print $1}'; }
else
    sha256_of() { shasum -a 256 < "$1" | awk '{print $1}'; }
fi

bad=0
reject() { printf 'ERROR: %s: %s\n' "$PICKS" "$*" >&2; bad=$((bad + 1)); }

machine_words() {
    case $1 in
        pm7500) printf 'Power Mac 7500' ;;
        pmg3dt) printf 'Beige Power Mac G3' ;;
        pm7100) printf 'Power Mac 7100/80' ;;
        *) printf '%s' "$1" ;;
    esac
}

# shows_names_machine SHOWS MACHINE — true when SHOWS names the machine of index.csv.
shows_names_machine() {
    case $2 in
        pm7100*) model='7100/80' ;;
        pmg3dt*) model='G3' ;;
        pm[0-9][0-9][0-9][0-9]*) model=$(printf '%s\n' "$2" | cut -c3-6) ;;
        *) printf '%s\n' "$1" | grep -F -q -- "$2"; return ;;
    esac
    printf '%s\n' "$1" | grep -E -q -- "Power Mac(intosh)? $model([^0-9]|\$)"
}

# index_row RUN FILE — print the index.csv row for that run and file (empty when none).
index_row() {
    R=$1 F=$2 awk -F, 'NF == 9 && $2 == ENVIRON["R"] && $7 == ENVIRON["F"] { row = $0 }
                       END { if (row != "") print row }' "$index_csv"
}

# field N LINE — print comma-separated field N of LINE.
field() { printf '%s\n' "$2" | cut -d, -f"$1"; }

# check_row LINE — check one row of the list; every problem found is reported by reject.
check_row() {
    line=$1
    if [ "$(printf '%s\n' "$line" | awk -F, '{print NF}')" -ne 4 ]; then
        reject "not four fields: $line"
        return 0
    fi
    run=$(field 1 "$line")
    file=$(field 2 "$line")
    kind=$(field 3 "$line")
    shows=$(field 4 "$line")
    if printf '%s' "$line" | LC_ALL=C grep -q '[[:cntrl:]]'; then
        reject "control character (tab, CR, ...) in the row for run $run"
    fi
    if [ -z "$run" ] || [ -z "$file" ]; then
        reject "empty run or file: $line"
        return 0
    fi
    case $kind in
        installer|program|machineinfo) ;;
        *) reject "unknown kind '$kind' (installer, program or machineinfo) for run $run" ;;
    esac
    case $shows in
        *[![:space:]]*) ;;
        *) reject "empty 'shows' for run $run" ;;
    esac
    case $shows in
        *\"*) reject "quote in 'shows' for run $run" ;;
    esac
    # characters, not bytes: drop the UTF-8 continuation bytes before counting
    nchars=$(printf '%s' "$shows" | LC_ALL=C tr -d '\200-\277' | wc -c | tr -d ' ')
    [ "$nchars" -le "$MAX_SHOWS" ] ||
        reject "'shows' is $nchars characters (at most $MAX_SHOWS) for run $run"
    n=$(R=$run awk -F, '$1 == ENVIRON["R"]' "$all_rows" | wc -l | tr -d ' ')
    [ "$n" -eq 1 ] || reject "run $run has $n rows — only one screenshot per run"
    n=$(F=$file awk -F, '$2 == ENVIRON["F"]' "$all_rows" | wc -l | tr -d ' ')
    [ "$n" -eq 1 ] || reject "file $file is named by $n rows"
    case $file in
        *_seek_grab.png) reject "$file is a pointer-seek grab, not a screenshot to post" ;;
    esac
    case $file in
        /*|*..*|*\;*) reject "unsafe file path: $file"; return 0 ;;
    esac

    irow=$(index_row "$run" "$file")
    if [ -z "$irow" ]; then
        reject "no row in $INDEX for run $run and file $file"
        return 0
    fi
    machine=$(field 3 "$irow")
    ram=$(field 5 "$irow")

    path=screenshots/$file
    if [ ! -f "$path" ]; then
        reject "image missing: $path"
    else
        [ "$(sha256_of "$path")" = "$(field 9 "$irow")" ] ||
            reject "SHA-256 of $path differs from $INDEX"
        magic=$(od -An -tx1 -N8 "$path" | tr -d ' \n')
        [ "$magic" = 89504e470d0a1a0a ] || reject "$path is not a PNG"
        size=$(wc -c < "$path" | tr -d ' ')
        [ "$size" -lt "$MAX_BYTES" ] || reject "$path is $size bytes (>= 10 MB)"
    fi

    if [ "$kind" = machineinfo ]; then
        said=$(printf '%s\n' "$shows" | grep -E -o '(^|[^0-9.,])[0-9]+ MB([^A-Za-z]|$)' |
            grep -E -o '[0-9]+ MB' | head -n 1 || true)
        [ -n "$said" ] ||
            reject "machineinfo 'shows' must name the RAM as '<number> MB' (run $run)"
        shows_names_machine "$shows" "$machine" ||
            reject "machineinfo 'shows' must name the machine, $(machine_words "$machine") (run $run)"
        [ -n "$ram" ] || reject "machineinfo needs ram_mb in $INDEX (run $run)"
        log "machineinfo run $run: $INDEX ram_mb=${ram:-empty}, 'shows' says ${said:-nothing}"
    fi
}

# data_rows FILE — the rows of a list without its header and empty lines.
data_rows() { awk -v h="$PICKS_HEADER" 'NF && !(NR == 1 && $0 == h)' "$1"; }

check_header() {
    [ "$(head -n 1 "$1")" = "$PICKS_HEADER" ] ||
        die "$PICKS: the first line must be exactly '$PICKS_HEADER'."
}

check_rows() { # check_rows FILE
    while IFS= read -r row; do
        check_row "$row"
    done < "$1"
    [ "$bad" -eq 0 ] || die "$bad problem(s) in $PICKS — nothing was posted."
}

if [ "$check_only" = 1 ]; then
    [ -f "$PICKS" ] || die "$PICKS is missing."
    [ -f "$INDEX" ] || die "$INDEX is missing."
    check_header "$PICKS"
    data_rows "$PICKS" > "$all_rows"
    cp "$INDEX" "$index_csv"
    check_rows "$all_rows"
    log "Discord picks: $(wc -l < "$all_rows" | tr -d ' ') row(s), all pass."
    exit 0
fi

# ---- commit range ------------------------------------------------------------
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
if ! git cat-file -e "$after:$PICKS" 2>/dev/null; then
    log "$PICKS not in $after — posting nothing."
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

# ---- added rows --------------------------------------------------------------
git show "$after:$PICKS" > "$workdir/picks_after.csv"
check_header "$workdir/picks_after.csv"
data_rows "$workdir/picks_after.csv" > "$all_rows"
: > "$old_rows"
if git cat-file -e "$before:$PICKS" 2>/dev/null; then
    git show "$before:$PICKS" > "$workdir/picks_before.csv"
    data_rows "$workdir/picks_before.csv" > "$old_rows"
fi
# todo: rows that are new or changed. FILENAME, not NR==FNR: the old list may be empty.
awk 'FILENAME == ARGV[1] { old[$0]++; next } old[$0]-- <= 0' "$old_rows" "$all_rows" > "$todo"
if [ ! -s "$todo" ]; then
    log "No new $PICKS rows in $before..$after — posting nothing."
    exit 0
fi
git show "$after:$INDEX" > "$index_csv" || die "$INDEX is not in $after."
check_rows "$todo"

awk -F, 'FILENAME == ARGV[1] { had[$1] = 1; next }
         $1 in had { printf "NOTE: run %s already had a row — not posted again.\n", $1 > "/dev/stderr"; next }
         { print }' "$old_rows" "$todo" > "$post"
total=$(wc -l < "$post" | tr -d ' ')
if [ "$total" -eq 0 ]; then
    log "No newly picked run in $before..$after — posting nothing."
    exit 0
fi
log "$total newly picked run(s) (MAX_POSTS=$MAX_POSTS)."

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

# ---- posting (globals: a1, payload -> run_curl sets rc and code) --------------
# build_payload — build the exact multipart payload_json body for $content_file
# into $payload. The live post and the dry run both use this, so the dry run
# exercises the exact bytes that would go on the wire (Claude 16:36).
# allowed_mentions: a caption can never ping anyone.
build_payload() {
    content_json=$(json_escape_file "$content_file")
    payload="{\"content\": $content_json, \"allowed_mentions\": {\"parse\": []}}"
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
    code=$(curl --fail-with-body -sS -o "$body_file" -w '%{http_code}' \
        -X POST "$sc_url" \
        --form-string "payload_json=$payload" \
        -F "files[0]=@$a1") || rc=$?
}

# dry_request — print the exact outbound curl argv for the current $a1 (URL
# shown as <WEBHOOK>) and validate the payload with jq -e .. A dry run must fail
# on invalid JSON: that is the bug class that broke live posts (missing opening
# quote), and printing captions alone could not catch it.
dry_request() {
    build_payload
    log "----- DRY-RUN outbound request -----"
    log "curl --fail-with-body -sS -o <body_file> -w %{http_code} -X POST <WEBHOOK> \\"
    log "  --form-string $(shquote "payload_json=$payload") \\"
    log "  -F $(shquote "files[0]=@$a1")"
    log "payload_json: $(printf '%s' "$payload" | wc -c | tr -d ' ') bytes"
    if ! printf '%s' "$payload" | jq -e . >/dev/null 2>&1; then
        die "DRY-RUN: payload_json is not valid JSON — fix the escaper before going live."
    fi
    log "payload_json: jq -e . -> valid JSON"
}

# post_message — text from $content_file, the one attachment from $a1.
post_message() {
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
            die "HTTP $code — not retrying. Body: $(head -c 200 "$body_file" 2>/dev/null)"
        fi
    fi
}

# ---- one message per row ------------------------------------------------------
posted=0
left_out=0
while IFS= read -r row; do
    if [ "$posted" -ge "$MAX_POSTS" ]; then
        left_out=$((left_out + 1))
        continue
    fi
    run=$(field 1 "$row")
    file=$(field 2 "$row")
    irow=$(index_row "$run" "$file")
    ram=$(field 5 "$irow")
    {
        printf '**%s**\n' "$(field 4 "$row")"
        # some index.csv rows have no ram_mb: leave the amount out rather than print "MB" alone
        printf '%s · %srun %s\n' "$(machine_words "$(field 3 "$irow")")" "${ram:+$ram MB · }" "$run"
    } > "$content_file"
    a1=screenshots/$file
    if [ "$DRY" = 1 ]; then
        log "----- DRY-RUN post $((posted + 1)) -----"
        cat "$content_file"
        log "attachment: $a1"
        dry_request
    else
        if [ "$posted" -gt 0 ]; then
            sleep 2
        fi
        post_message
        log "POSTED run $run"
    fi
    posted=$((posted + 1))
done < "$post"

if [ "$left_out" -gt 0 ]; then
    log "Safety cap of $MAX_POSTS posts reached: $left_out row(s) left out and not posted."
fi
if [ "$DRY" = 1 ]; then
    log "Done (DRY_RUN): $posted post(s) planned — nothing was sent."
else
    log "Done: $posted post(s) sent."
fi
exit 0

#!/bin/sh
# discord_post_docs.sh — post documentation updates to Discord (A1 workflow support).
#
#   tools/scripts/discord_post_docs.sh BEFORE AFTER    push mode: one message per changed file
#   tools/scripts/discord_post_docs.sh --all           manual mode: all ten allowlisted files
#
# Called by .github/workflows/discord-docs.yml. In push mode BEFORE..AFTER is the GitHub push
# range; if BEFORE is empty/all zeros (new branch or no previous tip) or is not an ancestor of
# AFTER, nothing is posted and the reason is logged. Manual mode summarises each allowlisted
# file's most recent commit and labels every message "(manual post)".
#
# The ten files below are a fixed allowlist (no wildcards). One Discord message per file:
#   - the file itself as the single attachment (must be < 10 MB; refuse loudly otherwise),
#   - a summary <= 2000 chars as the message text (the commit list is truncated first).
# Summary fields: basename + repo path; Updated date (America/New_York); revision N
# (git rev-list --count AFTER -- path); short sha of the last commit touching the file;
# +/- line counts from git diff --numstat; up to five section headings taken from the hunk
# headers of `git -c core.attributesFile=<temp> diff -U0` (git's built-in markdown xfunc —
# the attributes file is temporary; nothing is added to the repo); up to five commit subjects,
# oldest first, then "...and <k> more"; and a link to the file's history on develop.
#
# Secrets: DISCORD_WEBHOOK_URL (repository secret; exists only in GitHub Actions). This
# script never prints the URL, never uses `set -x`, refuses to post live when the variable
# is empty, exits non-zero on any HTTP error, and on HTTP 429 waits the body's retry_after
# and retries exactly once. DRY_RUN=1 prints every message body in full plus the exact
# outbound request (curl argv with the URL shown as <WEBHOOK>, and the payload_json body)
# and validates the payload with `jq -e .`; it calls nothing and fails on invalid JSON.
# Needs: git, curl, awk, sed, mktemp; additionally jq when DRY_RUN=1. POSIX sh.
set -eu

REPO_SLUG="SamwiseMerriadoc/Copland-Revamped"
HISTORY_BASE="https://github.com/$REPO_SLUG/commits/develop/"
MSG_LIMIT=2000        # Discord message cap; the commit list is truncated to stay under it
MAX_SUBJECTS=5        # most commit subjects shown under "What changed:"
MAX_SECTIONS=5        # most section headings shown in the summary line
ZERO_SHA="0000000000000000000000000000000000000000"
DRY=${DRY_RUN:-0}

# The ten allowlisted files (A1 spec, coordination 2026-12-13 14:55). One per line; the
# paths contain no spaces, so word-splitting this list at the loop is safe.
ALLOWLIST="README.md
documentation/README.md
documentation/progress/current-status.md
documentation/progress/development-log.md
CHANGELOG.md
documentation/mvp/roadmap.md
documentation/research/Copland_Project_Chronological_History.md
documentation/testing/B2S_Standardized_Stress_Failure_Ledger.md
documentation/testing/CST_Suite_Specification.md
documentation/decisions/architecture-decision-records/ADR-0009-python-deprecation-and-native-tooling.md"

log() { printf '%s\n' "$*"; }
die() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }

# ---- arguments ---------------------------------------------------------------
mode=push
before="" after=""
if [ $# -eq 1 ] && [ "$1" = "--all" ]; then
    mode=all
    after=$(git rev-parse HEAD)
elif [ $# -eq 2 ]; then
    before=$1 after=$2
else
    log "usage: $0 [--all | BEFORE AFTER]" >&2
    exit 2
fi

if [ "$mode" = push ]; then
    if [ -z "$before" ] || [ "$before" = "$ZERO_SHA" ]; then
        log "BEFORE is empty or all zeros (new branch or no previous tip) — posting nothing."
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
fi

# ---- live-post guard ---------------------------------------------------------
webhook_url=${DISCORD_WEBHOOK_URL:-}
if [ "$DRY" != 1 ] && [ -z "$webhook_url" ]; then
    die "DISCORD_WEBHOOK_URL is empty — refusing to post live."
fi
# The dry run's whole point is validating the exact payload bytes (Claude 16:36:
# a dry run must fail on invalid JSON), so jq is a hard requirement there.
if [ "$DRY" = 1 ] && ! command -v jq >/dev/null 2>&1; then
    die "DRY_RUN=1 validates the payload with jq; jq is not installed."
fi

# ---- temp files --------------------------------------------------------------
workdir=$(mktemp -d)
trap 'rm -rf "$workdir"' EXIT INT TERM
attrs=$workdir/gitattributes
printf '*.md diff=markdown\n' > "$attrs"
content_file=$workdir/content.txt
body_file=$workdir/body.json
changed_files=$workdir/changed.txt

if [ "$mode" = push ]; then
    git diff --name-only "$before" "$after" > "$changed_files"
fi

# changed_has FILE — true when FILE was changed in BEFORE..AFTER (always true in --all mode)
changed_has() {
    [ "$mode" = push ] || return 0
    grep -qxF -- "$1" "$changed_files"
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

# ---- per-file data and message body ------------------------------------------
# Filled by collect_data for the file in $path, then consumed by build_content.
bbase="" bupdated="" brevision="" blast="" badds=0 bdels=0 bsections="" bcommits="" btotal=0

collect_data() {
    path=$1
    bbase=${path##*/}
    blast=$(git log -1 --format=%h "$after" -- "$path")
    if [ -z "$blast" ]; then
        return 1
    fi
    bupdated=$(TZ=America/New_York git log -1 --date=format-local:'%Y-%m-%d %H:%M %Z' --format=%cd "$after" -- "$path")
    brevision=$(git rev-list --count "$after" -- "$path")
    if [ "$mode" = push ]; then
        numstat=$(git diff --numstat "$before" "$after" -- "$path")
        sec_raw=$(git -c core.attributesFile="$attrs" diff -U0 "$before" "$after" -- "$path")
        bcommits=$(git log --reverse --format='%s%x09%h' "$before..$after" -- "$path")
    else
        numstat=$(git show --numstat --format= "$after" -- "$path")
        sec_raw=$(git -c core.attributesFile="$attrs" show -U0 --format= "$after" -- "$path")
        bcommits=$(git log -1 --format='%s%x09%h' "$after" -- "$path")
    fi
    tot=$(printf '%s\n' "$numstat" | awk -F'\t' '
        { a = ($1 == "-" ? 0 : $1); d = ($2 == "-" ? 0 : $2); s += a; t += d }
        END { printf "%d %d", s, t }')
    badds=${tot% *}; bdels=${tot#* }
    if [ "$DRY" = 1 ]; then
        # Evidence for the sections field: show the raw hunk headers the
        # extraction below reads (Claude's 16:05 review request).
        log "----- DRY-RUN raw hunk headers for $path (max 5) -----"
        printf '%s\n' "$sec_raw" | sed -n 's/^\(@@ [^@]*@@.*\)$/raw: \1/p' | head -n 5
    fi
    # Headings are kept with their "#" prefix for the level test below, then the
    # prefixes are stripped for display. Claude 16:36: if the only heading git's
    # markdown xfunc found is the document's H1, the sections field is meaningless —
    # show "—" (the empty-string case below covers it the same way).
    bsections=$(printf '%s\n' "$sec_raw" |
        sed -n 's/^@@ [^@]*@@ *//p' |
        awk 'NF && !seen[$0]++' |
        head -n "$MAX_SECTIONS" |
        awk '
            { raw[n++] = $0 }
            END {
                if (n == 0) { print ""; exit }
                for (i = 0; i < n; i++)
                    if (raw[i] !~ /^#[^#]/) break
                if (i == n) { print ""; exit }   # H1-only: every heading is "# ..."
                s = ""
                for (i = 0; i < n; i++) {
                    h = raw[i]
                    sub(/^#+[[:space:]]*/, "", h)
                    s = (s == "" ? h : s ", " h)
                }
                print s
            }
        ')
    [ -n "$bsections" ] || bsections="—"
    btotal=$(printf '%s\n' "$bcommits" | grep -c . || true)
    return 0
}

build_content() {
    bshown=$1
    tab=$(printf '\t')
    # shellcheck disable=SC2016  # the backticks below are literal markdown, not command substitution
    {
        if [ "$mode" = all ]; then
            printf '📄 **%s** (`%s`) — (manual post)\n' "$bbase" "$path"
        else
            printf '📄 **%s** (`%s`)\n' "$bbase" "$path"
        fi
        printf '**Updated:** %s · **revision %s** · commit `%s`\n' "$bupdated" "$brevision" "$blast"
        printf '**Changes:** +%s / −%s lines · sections: %s\n' "$badds" "$bdels" "$bsections"
        printf '**What changed:**\n'
        if [ "$btotal" -gt 0 ]; then
            printf '%s\n' "$bcommits" | head -n "$bshown" |
            while IFS=$tab read -r subj shorth; do
                [ -n "$subj" ] || continue
                printf '• %s (`%s`)\n' "$subj" "$shorth"
            done
            if [ "$btotal" -gt "$bshown" ]; then
                printf '• …and %d more\n' "$((btotal - bshown))"
            fi
        fi
        printf '**History:** %s%s\n' "$HISTORY_BASE" "$path"
    } > "$content_file"
}

# ---- outbound request construction (shared by the live post and the dry run) --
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

# dry_post ATTACH — print the exact outbound request and validate the payload.
# A dry run must fail on invalid JSON: that is the bug class that broke live
# posts (missing opening quote), and printing the message text alone could not
# catch it.
dry_post() {
    attach=$1
    build_payload
    log "----- DRY-RUN outbound request for $attach -----"
    log "curl --fail-with-body -sS -o <body_file> -w %{http_code} -X POST <WEBHOOK> \\"
    log "  --form-string $(shquote "payload_json=$payload")"
    log "  -F $(shquote "files[0]=@$attach")"
    log "payload_json: $(printf '%s' "$payload" | wc -c | tr -d ' ') bytes"
    if ! printf '%s' "$payload" | jq -e . >/dev/null 2>&1; then
        die "DRY-RUN: payload_json for $attach is not valid JSON — fix the escaper before going live."
    fi
    log "payload_json: jq -e . -> valid JSON"
    log "--- payload_json ---"
    log "$payload"
    log "--- end payload_json ---"
}

# ---- live posting ------------------------------------------------------------
post_message() {
    attach=$1
    build_payload
    rc=0
    # Remove any body from an earlier attachment first: when curl fails before
    # the response (HTTP 000) it does not create $body_file, and a stale body
    # from the previous POST would otherwise be reported as this error's body.
    rm -f "$body_file"
    code=$(curl --fail-with-body -sS -o "$body_file" -w '%{http_code}' \
        -X POST "$webhook_url" \
        --form-string "payload_json=$payload" \
        -F "files[0]=@$attach") || rc=$?
    if [ "$rc" -ne 0 ]; then
        if [ "$code" = "429" ]; then
            retry_after=$(sed -n 's/.*"retry_after"[[:space:]]*:[[:space:]]*\([0-9][0-9]*\.\?[0-9]*\).*/\1/p' "$body_file" | head -n 1)
            [ -n "$retry_after" ] || die "HTTP 429 for $attach without retry_after — not retrying."
            log "HTTP 429 for $attach — waiting ${retry_after}s, then one retry."
            sleep "$retry_after"
            rc=0
            rm -f "$body_file"
            code=$(curl --fail-with-body -sS -o "$body_file" -w '%{http_code}' \
                -X POST "$webhook_url" \
                --form-string "payload_json=$payload" \
                -F "files[0]=@$attach") || rc=$?
            [ "$rc" -eq 0 ] || die "HTTP $code on retry for $attach — giving up."
        else
            # curl may have failed before the response (e.g. HTTP 000): no body
            # file exists, so guard the head (Claude, 2026-12-13 17:37).
            if [ -f "$body_file" ]; then
                die "HTTP $code for $attach — not retrying. Body: $(head -c 200 "$body_file")"
            fi
            die "HTTP $code for $attach — not retrying. (No response body: curl failed before a response.)"
        fi
    fi
    log "POSTED $attach (HTTP $code)"
}

# ---- main loop ---------------------------------------------------------------
nmsg=0 posted=0
process_file() {
    posted=0
    path=$1
    if [ ! -f "$path" ]; then
        log "SKIP: $path is not in the checkout (deleted?) — not posted."
        return 0
    fi
    size=$(wc -c < "$path")
    if [ "$size" -ge 10485760 ]; then
        die "$path is $size bytes (>= 10 MB) — refusing to post."
    fi
    if ! collect_data "$path"; then
        log "SKIP: $path has no commit at $after — not posted."
        return 0
    fi
    shown=$btotal
    [ "$shown" -gt "$MAX_SUBJECTS" ] && shown=$MAX_SUBJECTS
    while :; do
        build_content "$shown"
        size_msg=$(wc -c < "$content_file")
        [ "$size_msg" -lt "$MSG_LIMIT" ] && break
        [ "$shown" -le 1 ] && break
        shown=$((shown - 1))
    done
    if [ "$size_msg" -ge "$MSG_LIMIT" ]; then
        log "WARNING: message for $path is still $size_msg bytes (>= $MSG_LIMIT) with one subject — Discord may reject it."
    fi
    if [ "$DRY" = 1 ]; then
        log "----- DRY-RUN message -----"
        log "file: $path ($size bytes, single attachment)"
        log "--- message text ---"
        cat "$content_file"
        log "--- end message text ---"
        dry_post "$path"
        posted=1
        return 0
    fi
    post_message "$path"
    posted=1
}

# shellcheck disable=SC2086  # word-splitting the newline-separated allowlist is intended
for path in $ALLOWLIST; do
    if ! changed_has "$path"; then
        continue
    fi
    process_file "$path"
    [ "$posted" -eq 1 ] && nmsg=$((nmsg + 1))
done

if [ "$DRY" = 1 ]; then
    log "Done (DRY_RUN): $nmsg message(s) planned — nothing was sent."
else
    log "Done: $nmsg message(s) posted."
fi
exit 0
#!/bin/sh
# discord_post_pdfs.sh — post new and changed PDF documents to Discord.
#
#   tools/scripts/discord_post_pdfs.sh BEFORE AFTER   one message per PDF added or changed
#                                                     under documentation/ in BEFORE..AFTER
#   tools/scripts/discord_post_pdfs.sh --file PATH    one message for that PDF at HEAD
#
# Called by .github/workflows/discord-pdf.yml. The attachment and the facts in the message come
# from the git objects of the commit, not from the working tree. A pure rename is not posted.
#
# DISCORD_PDF_URL is a repository secret; it is never printed. DRY_RUN=1 prints every message
# and request (URL shown as <WEBHOOK>) and sends nothing.
# Needs git, jq, curl; pdfinfo is optional (page count). POSIX sh.
set -eu

BLOB_BASE="https://github.com/SamwiseMerriadoc/Copland-Revamped/blob/develop/"
MAX_BYTES=10485760
DRY=${DRY_RUN:-0}
webhook=${DISCORD_PDF_URL:-}
export GIT_LITERAL_PATHSPECS=1

log() { printf '%s\n' "$*"; }
die() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }

is_doc_pdf() {
    case $1 in
        ../*|*/../*|*/..) return 1 ;;
        documentation/*.pdf) return 0 ;;
        *) return 1 ;;
    esac
}

commit_id() {
    git rev-parse --verify --quiet --end-of-options "$1^{commit}" || die "unknown commit: $1"
}

# ---- arguments ---------------------------------------------------------------
[ $# -eq 2 ] || die "usage: $0 BEFORE AFTER | --file PATH"
for tool in git jq curl; do
    command -v "$tool" >/dev/null 2>&1 || die "$tool is not installed."
done
top=$(git rev-parse --show-toplevel)
cd "$top"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' INT TERM

if [ "$1" = "--file" ]; then
    is_doc_pdf "$2" || die "not a PDF under documentation/ (or contains ..): $2"
    after=$(commit_id HEAD)
    [ -n "$(git ls-tree --name-only "$after" -- "$2")" ] || die "not tracked at HEAD: $2"
    printf '%s\n' "$2" > "$work/list"
else
    case $1 in
        *[!0]*) ;;
        *) log "BEFORE is empty or all zeros (no previous tip) — posting nothing."; exit 0 ;;
    esac
    before=$(commit_id "$1")
    after=$(commit_id "$2")
    if ! git merge-base --is-ancestor "$before" "$after"; then
        log "BEFORE ($1) is not an ancestor of AFTER ($2) — posting nothing."
        exit 0
    fi
    git diff --name-only -z --find-renames=100% --diff-filter=AM "$before" "$after" \
        -- documentation/ > "$work/names"
    # NUL-separated names become lines; a newline inside a name becomes byte 001.
    tr '\n\0' '\001\n' < "$work/names" > "$work/list"
fi

if [ "$DRY" != 1 ] && [ -z "$webhook" ]; then
    die "DISCORD_PDF_URL is empty — refusing to post."
fi

# ---- message -----------------------------------------------------------------
# build_payload PATH SIZE — write $work/payload.json (limit: 2000 characters, not bytes).
build_payload() {
    name=${1##*/}
    if [ "$2" -ge 1048576 ]; then
        size_text=$(awk -v b="$2" 'BEGIN { printf "%.1f MB", b / 1048576 }')
    else
        size_text="$((($2 + 1023) / 1024)) KB"
    fi
    if command -v pdfinfo >/dev/null 2>&1; then
        pages=$(pdfinfo "$work/attach.pdf" 2>/dev/null | awk '/^Pages:/ { print $2 }') || pages=""
        [ -z "$pages" ] || size_text="$pages pages, $size_text"
    fi
    git log -1 --format=%b "$after" -- "$1" > "$work/body"
    grep -a -v -i -E '^(co-authored-by|signed-off-by|reviewed-by|acked-by|tested-by|claude-session):|^🤖 Generated with ' \
        "$work/body" > "$work/summary" || true
    jq -n --arg name "$name" --arg path "$1" --arg size "$size_text" --arg base "$BLOB_BASE" \
        --rawfile summary "$work/summary" '
        ("📄 **" + ($name | rtrimstr(".pdf") | gsub("_"; " ")) + "**") as $head
        | ("**Pages/size:** " + $size + "\n**On GitHub:** " + $base
           + ($path | split("/") | map(@uri) | join("/"))) as $tail
        | ($summary | gsub("\r"; "") | sub("^\\s+"; "") | sub("\\s+$"; "")) as $s
        | (2000 - ($head | length) - ($tail | length) - 2) as $room
        | (if ($s | length) <= $room then $s
           elif $room > 1 then $s[0:$room - 1] + "…"
           else "" end) as $cut
        | {content: ([$head, $cut, $tail] | map(select(. != "")) | join("\n") | .[0:2000]),
           allowed_mentions: {parse: []}}' > "$work/payload.json"
}

# ---- sending -----------------------------------------------------------------
send() {
    code=$(curl -sS -g --connect-timeout 20 --max-time 120 -o "$work/answer" -w '%{http_code}' \
        -X POST "$webhook" --form-string "payload_json=$1" -F "$2" 2>/dev/null) && rc=0 || rc=$?
}

post() {
    rm -f "$work/answer"
    send "$1" "$2"
    if [ "$rc" -eq 0 ] && [ "$code" = 429 ]; then
        wait_s=$(jq -r '.retry_after | numbers | ceil' "$work/answer" 2>/dev/null) || wait_s=""
        [ -n "$wait_s" ] || die "HTTP 429 without retry_after — not retrying."
        log "HTTP 429 — waiting ${wait_s}s, then one retry."
        sleep "$wait_s"
        rm -f "$work/answer"
        send "$1" "$2"
    fi
    case $rc:$code in
        0:2??) return 0 ;;
    esac
    answer=""
    if [ -f "$work/answer" ]; then
        if grep -q -F -- "$webhook" "$work/answer"; then
            answer="(withheld: it repeats the webhook URL)"
        else
            answer=$(head -c 200 "$work/answer")
        fi
    fi
    die "post failed: HTTP $code, curl exit $rc. Answer: $answer"
}

# ---- main loop ---------------------------------------------------------------
count=0 refused=0
while IFS= read -r path <&3; do
    is_doc_pdf "$path" || continue
    case $path in
        *"$(printf '\001')"*)
            printf 'ERROR: a PDF name contains a newline — not posted.\n' >&2
            refused=$((refused + 1))
            continue ;;
    esac
    entry=$(git ls-tree "$after" -- "$path")
    case $entry in
        "100"*) ;;
        *) log "SKIP: $path is not a regular file."; continue ;;
    esac
    size=$(git cat-file -s "$after:$path")
    if [ "$size" -ge "$MAX_BYTES" ]; then
        printf 'ERROR: %s is %s bytes (10 MB or more) — not posted.\n' "$path" "$size" >&2
        refused=$((refused + 1))
        continue
    fi
    # Attach a copy with a plain path, so -F cannot misread the real name.
    git cat-file blob "$after:$path" > "$work/attach.pdf"
    build_payload "$path" "$size"
    payload=$(cat "$work/payload.json")
    fname=$(printf '%s' "${path##*/}" | tr -d '\001-\037' | sed 's/[\\"]/\\&/g')
    part="files[0]=@$work/attach.pdf;type=application/pdf;filename=\"$fname\""
    if [ "$DRY" = 1 ]; then
        log "----- DRY-RUN: $path ($size bytes) -----"
        log "--- message text ---"
        jq -r .content "$work/payload.json"
        log "--- curl arguments ---"
        printf '  %s\n' -X POST '<WEBHOOK>' --form-string "payload_json=(below)" -F "$part"
        log "--- payload_json ---"
        jq -e . "$work/payload.json" || die "payload_json is not valid JSON."
    else
        [ "$count" -eq 0 ] || sleep 2
        post "$payload" "$part"
        log "POSTED $path (HTTP $code)"
    fi
    count=$((count + 1))
done 3< "$work/list"

if [ "$DRY" = 1 ]; then
    log "Done (DRY_RUN): $count message(s) planned — nothing was sent."
else
    log "Done: $count message(s) posted."
fi
[ "$refused" -eq 0 ] || die "$refused file(s) not posted, see above."

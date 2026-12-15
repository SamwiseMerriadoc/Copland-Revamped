#!/bin/sh
# goldenpatch_finder_title_reject.sh — expect-fail CTest wrapper (ADR-0009 Phase 3).
#
# Claude ruling 2026-12-14 (moved-file CTest gap list, item on the golden-path guards):
# "--finder-menu-title with a non-ASCII title must exit non-zero with your message. Add it
# as a CTest case (WILL_FAIL or an expect-fail wrapper)."
#
# This wrapper runs goldenpatch with the non-ASCII title "Pièdmont" (the golden-path title
# with the ASCII 'e' replaced by U+00E8; UTF-8 bytes 50 69 C3 A8 64 6D 6F 6E 74) and requires
# BOTH:
#   1. a non-zero exit status (ch_die exits 1 per buf.h; a crash would be 128+signal), and
#   2. the frozen refusal text "--finder-menu-title must be" on the output.
# A plain non-zero exit is not enough: an unrelated argument error or a crash would also be
# non-zero, and WILL_FAIL alone could not tell them apart from the clean refusal.
#
# goldenpatch refuses the title in its golden-path validation before any image is opened
# (goldenpatch.c, the --finder-menu-title exact-match check), so the B2 source image passed
# as $2 is never read; it is only there to satisfy the required --src option.
#
# The title is built from POSIX octal printf escapes so the check is locale-independent.
#
# Usage: sh goldenpatch_finder_title_reject.sh <goldenpatch-binary> <b2-source-image>
set -u

if [ "$#" -ne 2 ]; then
    echo "usage: $0 <goldenpatch-binary> <b2-source-image>" >&2
    exit 2
fi

GP="$1"
SRC="$2"

# "Pièdmont": UTF-8 50 69 C3 A8 64 6D 6F 6E 74 (è = U+00E8 = octal \303\250).
TITLE=$(printf 'Pi\303\250dmont')

OUT=$("$GP" --src "$SRC" --finder-menu-title "$TITLE" 2>&1)
RC=$?

if [ "$RC" -eq 0 ]; then
    echo "FAIL: goldenpatch accepted the non-ASCII title (exit 0); expected a non-zero exit"
    if [ -n "$OUT" ]; then
        echo "--- goldenpatch output ---"
        echo "$OUT"
    fi
    exit 1
fi

case "$OUT" in
    *"--finder-menu-title must be"*)
        echo "PASS: goldenpatch rejected the non-ASCII title with exit $RC and the expected message"
        exit 0
        ;;
    *)
        echo "FAIL: goldenpatch exited $RC but without the refusal message; output was:"
        echo "$OUT"
        exit 1
        ;;
esac
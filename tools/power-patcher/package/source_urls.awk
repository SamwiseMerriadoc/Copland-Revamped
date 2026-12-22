# SPDX-License-Identifier: GPL-2.0-or-later
# source_urls: the addresses of a package's source in its recipe (info/recipe): every "url:" entry,
# written on the line or as a list below it; the channel's own packages (build tools) are left out
/^[ \t]*(- )?url:/ {
    v = $0; sub(/^[ \t]*(- )?url:[ \t]*/, "", v); gsub(/["\047]/, "", v); list = (v == "")
    if (v ~ /^(https?|ftp):/) print v
    next
}
list && /^[ \t]*- / {
    v = $0; sub(/^[ \t]*- [ \t]*/, "", v); gsub(/["\047]/, "", v); sub(/[ \t]+#.*$/, "", v)
    if (v ~ /^(https?|ftp):/) { print v; next }
}
{ list = 0 }

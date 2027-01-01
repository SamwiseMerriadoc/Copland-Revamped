/* csttext.c — libcoplandhost: see include/coplandhost/csttext.h. Python's regular expressions are matched
 * by hand. */
#include <coplandhost/csttext.h>

#include <stdio.h>
#include <string.h>

/* str.isspace() for latin1 */
static int is_space(unsigned char c)
{
    return (c >= 0x09 && c <= 0x0D) || (c >= 0x1C && c <= 0x20) || c == 0x85 || c == 0xA0;
}

static int is_break(unsigned char c)
{
    return c == '\n' || c == '\r' || c == 0x0B || c == 0x0C || (c >= 0x1C && c <= 0x1E) || c == 0x85;
}

int ch_cst_next_line(const char *s, size_t n, size_t *pos, const char **line, size_t *len)
{
    size_t i = *pos, a = *pos;
    if (a >= n)
        return 0;
    while (i < n && !is_break((unsigned char)s[i]))
        i++;
    *line = s + a;
    *len = i - a;
    if (i < n) {
        if (s[i] == '\r' && i + 1 < n && s[i + 1] == '\n')
            i++;
        i++;
    }
    *pos = i;
    return 1;
}

size_t ch_cst_rstrip(const char *s, size_t len)
{
    while (len && is_space((unsigned char)s[len - 1]))
        len--;
    return len;
}

int ch_cst_forth_lines(const void *src, size_t n, unsigned long long ram_bytes, ch_buf *out)
{
    const char *s = (const char *)src;
    const char *line;
    size_t pos = 0, len, i;
    char head[64];
    for (i = 0; i < n; i++)
        if ((unsigned char)s[i] >= 0x80)
            return -1;
    snprintf(head, sizeof head, "decimal %llu value cst-ram\n", ram_bytes);
    ch_buf_put(out, head, strlen(head));
    while (ch_cst_next_line(s, n, &pos, &line, &len)) {
        size_t a = 0;
        while (a < len && is_space((unsigned char)line[a]))
            a++;
        if (a == len || line[a] == '\\')
            continue;
        /* re.sub(r"\s\\\s.*$", "", ln): the first space, backslash, space ends the line */
        for (i = 0; i + 2 < len; i++) {
            if (line[i + 1] == '\\' && is_space((unsigned char)line[i]) && is_space((unsigned char)line[i + 2])) {
                len = i;
                break;
            }
        }
        ch_buf_put(out, line, ch_cst_rstrip(line, len));
        ch_buf_u8(out, '\n');
    }
    return 0;
}

static int is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static int is_alpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

void ch_cst_clean_of_text(const void *raw, size_t n, ch_buf *out)
{
    const char *s = (const char *)raw;
    ch_buf first;
    const char *p;
    size_t i, len;
    ch_buf_init(&first);
    /* ANSI_INSERT: ESC [ digits @ c  ->  c */
    for (i = 0; i < n; ) {
        if (s[i] == 0x1B && i + 1 < n && s[i + 1] == '[') {
            size_t j = i + 2;
            while (j < n && is_digit(s[j]))
                j++;
            if (j + 1 < n && s[j] == '@') {
                ch_buf_u8(&first, (uint8_t)s[j + 1]);
                i = j + 2;
                continue;
            }
        }
        ch_buf_u8(&first, (uint8_t)s[i]);
        i++;
    }
    /* ANSI_OTHER: ESC [ digits and ';' letter  ->  nothing; then every '\r' goes */
    p = (const char *)first.p;
    len = first.len;
    for (i = 0; i < len; ) {
        if (p[i] == 0x1B && i + 1 < len && p[i + 1] == '[') {
            size_t j = i + 2;
            while (j < len && (is_digit(p[j]) || p[j] == ';'))
                j++;
            if (j < len && is_alpha(p[j])) {
                i = j + 1;
                continue;
            }
        }
        if (p[i] != '\r')
            ch_buf_u8(out, (uint8_t)p[i]);
        i++;
    }
    ch_buf_free(&first);
}

const char *ch_cst_known_benign(const char *msg)
{
    const char *p, *q;
    if (!msg || !*msg)
        return NULL;
    /* ^about to adjust$ ($ also matches before one final newline) */
    if (strcmp(msg, "about to adjust") == 0 || strcmp(msg, "about to adjust\n") == 0)
        return "DM_RedrawAll-about-to-adjust";
    p = strstr(msg, "\"!EmptyRgn(rgnToUpdate)\"");
    if (p) {
        p = strstr(p + 24, "exception_PostUpdateEvent_rgnToUpdate");
        if (p && strstr(p + 37, ":Source:WindowEvents.c\"; Line 976 "))
            return "WindowEvents.c-976-empty-update-rgn";
    }
    /* Assert\s+"false".*:CoreClassicButtons\.c"; Line 590 */
    for (p = strstr(msg, "Assert"); p; p = strstr(p + 1, "Assert")) {
        q = p + 6;
        while (is_space((unsigned char)*q))
            q++;
        if (q > p + 6 && strncmp(q, "\"false\"", 7) == 0 &&
            strstr(q + 7, ":CoreClassicButtons.c\"; Line 590 "))
            return "CoreClassicButtons.c-590-hilite-1";
    }
    return NULL;
}

/*
 * sdkheaders.c -- prepares header files read from original discs for the developer kit (C99, ADR-0009).
 *
 *   sdkheaders list --from DIR --out LIST
 *       one line "sha256  name" for every file of DIR, sorted by name.
 *   sdkheaders install --list LIST --from DIR --to OUTDIR [--pad FILE]
 *       every file named in LIST: its SHA-256 is checked first, then the copy is converted and written
 *       to OUTDIR. One wrong or missing file stops everything before anything is written.
 *
 * DIR holds the raw data forks (for example copied with "hcopy -r"). The originals are only read.
 * Conversion: line ends CR or CR LF become LF. A byte above 0x7F (MacRoman) becomes UTF-8, except inside
 * a character or string literal, where it becomes an octal escape of the same byte, so that a constant
 * such as a four-character type code keeps its value. A line "#pragma options align=mac68k" (or power,
 * or reset), which GCC does not know, becomes "#include <sdk/align_mac68k.h>" (or ..._power, ..._reset),
 * the project's own headers that say the same with "#pragma pack". --pad FILE names structures, one a
 * line "header structure", whose definition gets an alignment of 2 (see sdk/apple/odd_structures.txt); a
 * named structure that the header does not define stops the install.
 */
#include "coplandhost/buf.h"
#include "coplandhost/pef.h"
#include "coplandhost/sha256.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
    fprintf(stderr, "usage: sdkheaders list --from DIR --out LIST\n"
                    "       sdkheaders install --list LIST --from DIR --to OUTDIR [--pad FILE]\n");
    exit(2);
}

static void convert(const uint8_t *s, size_t n, ch_buf *out)
{
    enum { CODE, LINE_COMMENT, BLOCK_COMMENT, STRING, CHARS } state = CODE;
    for (size_t i = 0; i < n; i++) {
        uint8_t c = s[i];
        uint8_t next = i + 1 < n ? s[i + 1] : 0;
        if (c == '\r') {
            if (next == '\n')
                continue;
            c = '\n';
        }
        if (c >= 0x80) {
            if (state == STRING || state == CHARS) {
                char esc[8];
                snprintf(esc, sizeof esc, "\\%03o", (unsigned)c);
                ch_buf_put(out, esc, 4);
            } else {
                char *u = ch_macroman_to_utf8(&c, 1);
                ch_buf_put(out, u, strlen(u));
                free(u);
            }
            continue;
        }
        ch_buf_u8(out, c);
        switch (state) {
        case CODE:
            if (c == '/' && (next == '/' || next == '*')) {
                state = next == '/' ? LINE_COMMENT : BLOCK_COMMENT;
                ch_buf_u8(out, next);
                i++;
            } else if (c == '"') {
                state = STRING;
            } else if (c == '\'') {
                state = CHARS;
            }
            break;
        case LINE_COMMENT:
            if (c == '\n')
                state = CODE;
            break;
        case BLOCK_COMMENT:
            if (c == '*' && next == '/') {
                ch_buf_u8(out, '/');
                i++;
                state = CODE;
            }
            break;
        default: /* in a literal */
            if (c == '\\' && next && next < 0x80 && next != '\r' && next != '\n') {
                ch_buf_u8(out, next);
                i++;
            } else if (c == '\n' || c == (state == STRING ? '"' : '\'')) {
                state = CODE; /* a line end closes a stray quote, as in an #error text */
            }
            break;
        }
    }
}

static const char *skip_blanks(const char *p, const char *end)
{
    while (p < end && (*p == ' ' || *p == '\t'))
        p++;
    return p;
}

/* Past word (after blanks) if the line holds it there, else NULL. */
static const char *after_word(const char *p, const char *end, const char *word)
{
    size_t n = strlen(word);
    if (!p)
        return NULL;
    p = skip_blanks(p, end);
    return (size_t)(end - p) >= n && memcmp(p, word, n) == 0 ? p + n : NULL;
}

static void alignment_pragmas(const ch_buf *in, ch_buf *out)
{
    static const char *const kinds[] = {"mac68k", "power", "reset"};
    const char *p = (const char *)in->p, *end = p + in->len;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        const char *stop = nl ? nl : end;
        const char *q = after_word(after_word(after_word(after_word(after_word(p, stop, "#"), stop, "pragma"), stop,
                                                        "options"),
                                              stop, "align"),
                                   stop, "=");
        const char *kind = NULL;
        for (size_t k = 0; q && !kind && k < 3; k++)
            if (after_word(q, stop, kinds[k]))
                kind = kinds[k];
        if (kind) {
            char line[64];
            int n = snprintf(line, sizeof line, "#include <sdk/align_%s.h>", kind);
            ch_buf_put(out, line, (size_t)n);
        } else {
            ch_buf_put(out, p, (size_t)(stop - p));
        }
        if (nl)
            ch_buf_u8(out, '\n');
        p = stop + 1;
    }
}

static void read_from(const char *dir, const char *name, ch_buf *out)
{
    char *path = ch_path_join(dir, name);
    if (ch_read_file(path, out) != 0)
        ch_die("cannot read %s", path);
    free(path);
}

static int list_folder(const char *from, const char *out_path)
{
    char **files = NULL;
    long n = ch_list_dir(from, &files);
    if (n < 0)
        ch_die("cannot read the folder %s", from);
    ch_buf list;
    ch_buf_init(&list);
    for (long i = 0; i < n; i++) {
        ch_buf data;
        char hex[65];
        read_from(from, files[i], &data);
        ch_sha256_hex(data.p, data.len, hex);
        ch_buf_put(&list, hex, 64);
        ch_buf_put(&list, "  ", 2);
        ch_buf_put(&list, files[i], strlen(files[i]));
        ch_buf_u8(&list, '\n');
        ch_buf_free(&data);
    }
    if (ch_write_file(out_path, list.p ? (const void *)list.p : "", list.len) != 0)
        ch_die("cannot write %s", out_path);
    printf("sdkheaders: %ld files listed\n", n);
    ch_buf_free(&list);
    ch_free_names(files, n);
    return 0;
}

/* A line that opens the definition of "struct TAG" (nothing after the name but blanks and "{"): the
 * position of the name in it, else NULL. */
static const char *definition_of(const char *p, const char *end, const char *tag)
{
    const char *q = after_word(p, end, "struct");
    if (!q || q >= end || (*q != ' ' && *q != '\t'))
        return NULL;
    const char *name = skip_blanks(q, end);
    const char *rest = after_word(name, end, tag);
    if (!rest)
        return NULL;
    rest = skip_blanks(rest, end);
    if (rest < end && *rest == '{')
        rest = skip_blanks(rest + 1, end);
    return rest == end ? name : NULL;
}

/* Gives every "struct TAG" of pads ("file tag" lines) that is named for this file an alignment of 2. */
static void pad_structures(ch_buf *text, const char *file, const char *pads)
{
    for (const char *line = pads; line && *line; line = strchr(line, '\n'), line = line ? line + 1 : NULL) {
        char header[128], tag[128];
        if (*line == '#' || sscanf(line, "%127s %127s", header, tag) != 2 || strcmp(header, file) != 0)
            continue;
        ch_buf out;
        ch_buf_init(&out);
        int found = 0;
        const char *p = (const char *)text->p, *end = p + text->len;
        while (p < end) {
            const char *nl = memchr(p, '\n', (size_t)(end - p));
            const char *stop = nl ? nl : end;
            const char *name = definition_of(p, stop, tag);
            if (name) {
                static const char mark[] = "__attribute__((aligned(2))) ";
                ch_buf_put(&out, p, (size_t)(name - p));
                ch_buf_put(&out, mark, sizeof mark - 1);
                p = name;
                found++;
            }
            ch_buf_put(&out, p, (size_t)(stop - p));
            if (nl)
                ch_buf_u8(&out, '\n');
            p = stop + 1;
        }
        if (found != 1)
            ch_die("%s: %d definitions of struct %s, expected one", file, found, tag);
        ch_buf_free(text);
        *text = out;
    }
}

static int install(const char *list_path, const char *from, const char *to, const char *pad_path)
{
    ch_buf list;
    if (ch_read_file(list_path, &list) != 0)
        ch_die("cannot read %s", list_path);
    ch_buf_u8(&list, 0);
    char **names = NULL;
    ch_buf *files = NULL;
    size_t n = 0;
    char *p = (char *)list.p;
    while (*p) {
        char *end = p + strcspn(p, "\r\n");
        char next = *end;
        *end = '\0';
        if (*p && *p != '#') {
            if (strlen(p) < 67 || p[64] != ' ' || p[65] != ' ')
                ch_die("%s: not a line \"sha256  name\": %s", list_path, p);
            const char *name = p + 66;
            if (strchr(name, '/') || strchr(name, '\\') || strchr(name, ':') || name[0] == '.')
                ch_die("%s: not a plain file name: %s", list_path, name);
            names = (char **)ch_xrealloc(names, (n + 1) * sizeof *names);
            files = (ch_buf *)ch_xrealloc(files, (n + 1) * sizeof *files);
            names[n] = ch_xstrdup(name);
            read_from(from, name, &files[n]);
            char hex[65];
            ch_sha256_hex(files[n].p, files[n].len, hex);
            if (memcmp(hex, p, 64) != 0)
                ch_die("%s: not the listed file (SHA-256 differs)", name);
            n++;
        }
        p = next ? end + 1 : end;
    }
    ch_buf pads;
    ch_buf_init(&pads);
    if (pad_path && ch_read_file(pad_path, &pads) != 0)
        ch_die("cannot read %s", pad_path);
    ch_buf_u8(&pads, 0);
    if (ch_mkdirs(to) != 0)
        ch_die("cannot create %s", to);
    for (size_t i = 0; i < n; i++) {
        ch_buf text, out;
        ch_buf_init(&text);
        ch_buf_init(&out);
        convert(files[i].p, files[i].len, &text);
        alignment_pragmas(&text, &out);
        ch_buf_free(&text);
        pad_structures(&out, names[i], (const char *)pads.p);
        char *path = ch_path_join(to, names[i]);
        if (ch_write_file(path, out.p ? (const void *)out.p : "", out.len) != 0)
            ch_die("cannot write %s", path);
        free(path);
        ch_buf_free(&out);
        ch_buf_free(&files[i]);
        free(names[i]);
    }
    printf("sdkheaders: %lu files checked and written\n", (unsigned long)n);
    free(names);
    free(files);
    ch_buf_free(&pads);
    ch_buf_free(&list);
    return 0;
}

int main(int argc, char **argv)
{
    ch_set_progname("sdkheaders");
    if (argc < 2)
        usage();
    const char *list = NULL, *from = NULL, *to = NULL, *out = NULL, *pad = NULL;
    for (int i = 2; i < argc; i += 2) {
        if (i + 1 >= argc)
            usage();
        if (strcmp(argv[i], "--list") == 0)
            list = argv[i + 1];
        else if (strcmp(argv[i], "--from") == 0)
            from = argv[i + 1];
        else if (strcmp(argv[i], "--to") == 0)
            to = argv[i + 1];
        else if (strcmp(argv[i], "--out") == 0)
            out = argv[i + 1];
        else if (strcmp(argv[i], "--pad") == 0)
            pad = argv[i + 1];
        else
            usage();
    }
    if (strcmp(argv[1], "list") == 0 && from && out && !list && !to && !pad)
        return list_folder(from, out);
    if (strcmp(argv[1], "install") == 0 && from && to && list && !out)
        return install(list, from, to, pad);
    usage(); /* does not return */
}

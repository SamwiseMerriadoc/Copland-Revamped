/*
 * mkicon.c — one 32 x 32 picture as the resources of a classic Mac OS icon family: 'ICN#' (1 bit and
 * mask), 'icl4' (16 colours) and 'icl8' (256 colours) of 32 x 32, and 'ics#', 'ics4' and 'ics8' of 16 x 16.
 *
 * usage: mkicon --pam FILE.pam OUTDIR
 *        mkicon --png FILE.png OUTDIR
 *        mkicon --list LIST.txt DIR OUT.h
 *
 * --pam and --png write OUTDIR/ICN#.dat (256 bytes: 128 of picture, 128 of mask), icl4.dat (512),
 * icl8.dat (1,024), ics#.dat (64: 32 + 32), ics4.dat (128) and ics8.dat (256): raw resource data, for
 * mkcfmapp --resource ICN# 128 ... and so on.
 *
 * Input: Netpbm PAM (P7), WIDTH 32, HEIGHT 32, MAXVAL 255, DEPTH 4 with TUPLTYPE RGB_ALPHA or DEPTH 3
 * with TUPLTYPE RGB, then exactly 32 x 32 x DEPTH bytes; or a PNG of 32 x 32 pixels, 8 bits, RGB or RGBA,
 * not interlaced (png_read.c). Anything else is refused.
 *
 * THE RULES (the drawing itself is never touched; the same rules for every picture):
 *   - A pixel with alpha below 128 is transparent (RGB input has no transparent pixel).
 *   - 256 colours: the nearest entry of the standard Mac 256 table, Euclidean distance in RGB, ties to the
 *     lowest index (so an exact match gives that entry). The table is colours256() below.
 *   - 16 colours: the nearest entry of the standard Mac 16 table (kColours16), the same way.
 *   - 1 bit: black when 30 R + 59 G + 11 B < 12800; the mask is the set of opaque pixels.
 *   - The 16 x 16 family is DERIVED, not drawn: a small pixel is made from the 2 x 2 block of the 32 x 32
 *     picture above it. It is opaque when at least two of the four have alpha 128 or more (a block of
 *     alpha 255 and 0 has the alpha average 127.5, which counts as 128); its colour is the average of the
 *     opaque pixels of the block, each channel rounded to the nearest (half up). Then the rules above.
 *     Transparent pixels are 0 in the colour bitmaps.
 *
 * --list reads LIST.txt, one row to a line, fields separated by '|': file|panel name|creator|contributor|
 * sha256 ('#' starts a comment line, blank lines are skipped). Each file is read from DIR, its SHA-256 is
 * compared with the row (a different hash or a missing file stops the program, naming the file), and it is
 * converted. OUT.h is a C header with one panel_icon_row for each row (see panel_icon_header()).
 */
#include "coplandhost/buf.h"
#include "coplandhost/sha256.h"
#include "icon_derive.h"
#include "png_read.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


/* A header number: digits only, at most five. */
static long header_number(const char *key, const char *v)
{
    size_t n = strlen(v);
    if (n < 1 || n > 5 || strspn(v, "0123456789") != n)
        ch_die("PAM header: %s is not a number: %s", key, v);
    return strtol(v, NULL, 10);
}

/* The pixels as RGBA. */
static void read_pam(const uint8_t *p, size_t len, uint8_t rgba[kPixels * 4])
{
    static const char *const keys[] = {"WIDTH", "HEIGHT", "DEPTH", "MAXVAL", "TUPLTYPE"};
    char values[5][16];
    int seen[5] = {0, 0, 0, 0, 0};
    size_t at = 3;
    if (len < 3 || memcmp(p, "P7\n", 3) != 0)
        ch_die("not a PAM file (P7)");
    for (;;) {
        char line[64];
        size_t n = 0;
        while (at < len && p[at] != '\n' && n + 1 < sizeof line)
            line[n++] = (char)p[at++];
        if (at >= len || p[at] != '\n')
            ch_die("PAM header: no ENDHDR, or a line too long");
        at++;
        line[n] = '\0';
        if (strlen(line) != n)
            ch_die("PAM header: a NUL byte");
        if (strcmp(line, "ENDHDR") == 0)
            break;
        char *v = strchr(line, ' ');
        if (v)
            *v++ = '\0';
        int k = 0;
        while (k < 5 && strcmp(line, keys[k]) != 0)
            k++;
        if (k == 5 || !v || seen[k] || strlen(v) >= sizeof values[0])
            ch_die("PAM header: unexpected line: %s", line);
        memcpy(values[k], v, strlen(v) + 1);
        seen[k] = 1;
    }
    for (int k = 0; k < 5; k++)
        if (!seen[k])
            ch_die("PAM header: %s is missing", keys[k]);
    if (header_number("WIDTH", values[0]) != kSide || header_number("HEIGHT", values[1]) != kSide)
        ch_die("the picture must be 32 x 32");
    if (header_number("MAXVAL", values[3]) != 255)
        ch_die("MAXVAL must be 255 (magick art.png -depth 8 art.pam)");
    long depth = header_number("DEPTH", values[2]);
    if (!((depth == 4 && strcmp(values[4], "RGB_ALPHA") == 0) || (depth == 3 && strcmp(values[4], "RGB") == 0)))
        ch_die("need DEPTH 4 RGB_ALPHA or DEPTH 3 RGB (magick art.png -type TrueColorAlpha -depth 8 art.pam)");
    if (len - at != (size_t)kPixels * (size_t)depth)
        ch_die("the pixel data must be %d bytes, not %u", kPixels * (int)depth, (unsigned)(len - at));
    for (int i = 0; i < kPixels; i++, at += (size_t)depth) {
        rgba[4 * i] = p[at];
        rgba[4 * i + 1] = p[at + 1];
        rgba[4 * i + 2] = p[at + 2];
        rgba[4 * i + 3] = depth == 4 ? p[at + 3] : 255;
    }
}

static void write_out(const char *dir, const char *name, const uint8_t *data, size_t n)
{
    char path[1024];
    int len = snprintf(path, sizeof path, "%s/%s", dir, name);
    if (len < 0 || (size_t)len >= sizeof path)
        ch_die("path too long: %s", dir);
    if (ch_write_file(path, data, n) != 0)
        ch_die("cannot write %s", path);
}

static void read_png_file(const char *path, uint8_t rgba[kPixels * 4])
{
    ch_buf in;
    char why[256];
    if (ch_read_file(path, &in) != 0)
        ch_die("cannot read %s", path);
    if (png_read_32(in.p, in.len, rgba, why, sizeof why) != 0)
        ch_die("%s: %s", path, why);
    ch_buf_free(&in);
}

/* ---- --list: the table of icons for goldenpatch ---- */

enum { kMaxRows = 64, kNameMax = 64 };

typedef struct {
    char file[256], panel[kNameMax], creator[5], contributor[kNameMax], sha[65];
    icon_set set;
} list_row;

static int is_hex64(const char *s)
{
    size_t i;
    if (strlen(s) != 64)
        return 0;
    for (i = 0; i < 64; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
            return 0;
    return 1;
}

/* Text without characters that could end a C string or comment early: printable ASCII except " \ and the
 * pipe, 1 to max-1 characters. */
static int plain_text(const char *s, size_t max)
{
    size_t n = strlen(s), i;
    if (n == 0 || n >= max)
        return 0;
    for (i = 0; i < n; i++)
        if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] > 0x7E || s[i] == '"' || s[i] == '\\' || s[i] == '*' ||
            s[i] == '?')
            return 0;
    return 1;
}

static void hex_array(FILE *f, const char *name, const uint8_t *p, size_t n)
{
    size_t i;
    fprintf(f, "    { /* %s */", name);
    for (i = 0; i < n; i++)
        fprintf(f, "%s0x%02X,", i % 16 == 0 ? "\n      " : " ", p[i]);
    fprintf(f, "\n    },\n");
}

static void panel_icon_header(FILE *f, const char *list_name, const list_row *rows, int n)
{
    int i;
    fprintf(f,
            "/*\n * panel_icons_data.h: GENERATED by tools/host/mkicon (mkicon --list %s ...). DO NOT EDIT.\n"
            " * The icons of control panels that people drew for this project, as the resources of icon families\n"
            " * ('ICN#', 'icl4', 'icl8' of 32 x 32; 'ics#', 'ics4', 'ics8' of 16 x 16; rules in mkicon.c). The\n"
            " * list that made it, tools/host/goldenpatch/contributed_icons/%s, holds one row for each picture:\n",
            list_name, list_name);
    for (i = 0; i < n; i++)
        fprintf(f, " *   %s | %s | %s | %s | %s\n", rows[i].file, rows[i].panel, rows[i].creator, rows[i].contributor,
                rows[i].sha);
    fprintf(f,
            " * To add a picture: put the PNG into that folder, add a row to the list, run mkicon --list again\n"
            " * (see tests/unit/test_mkicon_png.c, which fails while this file is out of date).\n */\n"
            "#ifndef COPLAND_GOLDENPATCH_PANEL_ICONS_DATA_H\n#define COPLAND_GOLDENPATCH_PANEL_ICONS_DATA_H\n\n"
            "#include <stdint.h>\n\n"
            "typedef struct {\n"
            "    const char *panel;       /* the control panel's file name */\n"
            "    char creator[5];         /* its creator code, then NUL */\n"
            "    const char *contributor; /* who drew the icon */\n"
            "    const char *file;        /* the picture file in contributed_icons/ */\n"
            "    const char *sha256;      /* of that file */\n"
            "    uint8_t icn[256], icl4[512], icl8[1024], ics[64], ics4[128], ics8[256];\n"
            "} panel_icon_row;\n\n"
            "#define PANEL_ICON_ROW_COUNT %d\n\n"
            "static const panel_icon_row panel_icon_rows[PANEL_ICON_ROW_COUNT] = {\n",
            n);
    for (i = 0; i < n; i++) {
        const list_row *r = &rows[i];
        fprintf(f, "  {\n    \"%s\", \"%s\", \"%s\", \"%s\", \"%s\",\n", r->panel, r->creator, r->contributor, r->file,
                r->sha);
        hex_array(f, "ICN#", r->set.icn, sizeof r->set.icn);
        hex_array(f, "icl4", r->set.icl4, sizeof r->set.icl4);
        hex_array(f, "icl8", r->set.icl8, sizeof r->set.icl8);
        hex_array(f, "ics#", r->set.ics, sizeof r->set.ics);
        hex_array(f, "ics4", r->set.ics4, sizeof r->set.ics4);
        hex_array(f, "ics8", r->set.ics8, sizeof r->set.ics8);
        fprintf(f, "  },\n");
    }
    fprintf(f, "};\n\n#endif\n");
}

static int split_row(char *line, char *field[5])
{
    int n = 0;
    char *p = line;
    for (;;) {
        field[n++] = p;
        p = strchr(p, '|');
        if (p == NULL)
            return n;
        *p++ = '\0';
        if (n == 5)
            return 6; /* too many */
    }
}

static char *trim(char *s)
{
    size_t n;
    while (*s == ' ' || *s == '\t')
        s++;
    n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        s[--n] = '\0';
    return s;
}

static int run_list(const char *list_path, const char *dir, const char *out_path)
{
    static list_row rows[kMaxRows];
    static uint8_t rgba[kPixels * 4];
    ch_buf in;
    char *text, *line, *next;
    int n = 0, lineno = 0, i;
    FILE *f;

    if (ch_read_file(list_path, &in) != 0)
        ch_die("cannot read %s", list_path);
    text = ch_xmalloc(in.len + 1);
    memcpy(text, in.p, in.len);
    text[in.len] = '\0';
    if (strlen(text) != in.len)
        ch_die("%s: a NUL byte", list_path);
    ch_buf_free(&in);
    for (line = text; *line; line = next) {
        char *field[5], *t;
        int count, k;
        char path[1024];
        ch_buf pic;
        char sha[65];
        next = strchr(line, '\n');
        if (next)
            *next++ = '\0';
        else
            next = line + strlen(line);
        lineno++;
        t = trim(line);
        if (*t == '\0' || *t == '#')
            continue;
        count = split_row(t, field);
        if (count != 5)
            ch_die("%s:%d: a row has five fields (file|panel|creator|contributor|sha256), not %d", list_path, lineno,
                   count);
        for (k = 0; k < 5; k++)
            field[k] = trim(field[k]);
        if (n == kMaxRows)
            ch_die("%s: more than %d rows", list_path, kMaxRows);
        if (!plain_text(field[0], sizeof rows[n].file) || strchr(field[0], ':') != NULL || strchr(field[0], '/') != NULL ||
            strstr(field[0], "..") != NULL)
            ch_die("%s:%d: the file name is not a plain name", list_path, lineno);
        if (!plain_text(field[1], kNameMax) || strchr(field[1], ':') != NULL)
            ch_die("%s:%d: the panel name is not plain text (1 to %d characters, no : / \\ \" * ?)", list_path, lineno,
                   kNameMax - 1);
        if (strlen(field[2]) != 4 || !plain_text(field[2], 5))
            ch_die("%s:%d: the creator must be exactly four plain characters, not \"%s\"", list_path, lineno,
                   field[2]);
        if (!plain_text(field[3], kNameMax))
            ch_die("%s:%d: the contributor is not plain text", list_path, lineno);
        if (!is_hex64(field[4]))
            ch_die("%s:%d: the SHA-256 must be 64 lower-case hex digits", list_path, lineno);
        for (i = 0; i < n; i++)
            if (strcmp(rows[i].panel, field[1]) == 0 || strcmp(rows[i].creator, field[2]) == 0 ||
                strcmp(rows[i].file, field[0]) == 0)
                ch_die("%s:%d: the file, panel name or creator is already in row %d", list_path, lineno, i + 1);
        if (snprintf(path, sizeof path, "%s/%s", dir, field[0]) >= (int)sizeof path)
            ch_die("path too long: %s", dir);
        if (ch_read_file(path, &pic) != 0)
            ch_die("%s: the picture file is missing (list row %d)", field[0], lineno);
        ch_sha256_hex(pic.p, pic.len, sha);
        if (strcmp(sha, field[4]) != 0)
            ch_die("%s: SHA-256 is %s, the list says %s; refusing to use a picture that is not the one named", field[0],
                   sha, field[4]);
        {
            char why[256];
            if (png_read_32(pic.p, pic.len, rgba, why, sizeof why) != 0)
                ch_die("%s: %s", field[0], why);
        }
        ch_buf_free(&pic);
        strcpy(rows[n].file, field[0]);
        strcpy(rows[n].panel, field[1]);
        strcpy(rows[n].creator, field[2]);
        strcpy(rows[n].contributor, field[3]);
        strcpy(rows[n].sha, sha);
        icon_make_set(rgba, &rows[n].set);
        n++;
    }
    free(text);
    if (n == 0)
        ch_die("%s: no rows", list_path);
    f = fopen(out_path, "wb");
    if (f == NULL)
        ch_die("cannot write %s", out_path);
    panel_icon_header(f, ch_basename(list_path), rows, n);
    if (fclose(f) != 0)
        ch_die("cannot write %s", out_path);
    printf("[ICON LIST OK] %d icons -> %s\n", n, out_path);
    return 0;
}

int main(int argc, char **argv)
{
    static uint8_t rgba[kPixels * 4];
    static icon_set set;
    ch_set_progname("mkicon");
    if (argc == 5 && strcmp(argv[1], "--list") == 0)
        return run_list(argv[2], argv[3], argv[4]);
    if (argc != 4 || (strcmp(argv[1], "--pam") != 0 && strcmp(argv[1], "--png") != 0)) {
        fprintf(stderr, "usage: mkicon --pam FILE.pam OUTDIR\n       mkicon --png FILE.png OUTDIR\n"
                        "       mkicon --list LIST.txt DIR OUT.h\n");
        return 2;
    }
    if (strcmp(argv[1], "--png") == 0) {
        read_png_file(argv[2], rgba);
    } else {
        ch_buf in;
        if (ch_read_file(argv[2], &in) != 0)
            ch_die("cannot read %s", argv[2]);
        read_pam(in.p, in.len, rgba);
        ch_buf_free(&in);
    }
    icon_make_set(rgba, &set);

    if (ch_mkdirs(argv[3]) != 0)
        ch_die("cannot create %s", argv[3]);
    write_out(argv[3], "ICN#.dat", set.icn, sizeof set.icn);
    write_out(argv[3], "icl4.dat", set.icl4, sizeof set.icl4);
    write_out(argv[3], "icl8.dat", set.icl8, sizeof set.icl8);
    write_out(argv[3], "ics#.dat", set.ics, sizeof set.ics);
    write_out(argv[3], "ics4.dat", set.ics4, sizeof set.ics4);
    write_out(argv[3], "ics8.dat", set.ics8, sizeof set.ics8);
    printf("[ICON OK] %s: ICN# 256 B, icl4 512 B, icl8 1,024 B, ics# 64 B, ics4 128 B, ics8 256 B\n", argv[3]);
    return 0;
}

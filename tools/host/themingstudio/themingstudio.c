/*
 * themingstudio.c — recolour a Copland theme on the host, with the code of the program "Theming Studio"
 * (source/copland/system/theme_recolor.h).
 *
 * usage: themingstudio --in FILE --out FILE --name NAME [--color RRGGBB] [--windows RRGGBB]
 *                   [--highlights RRGGBB] [--text RRGGBB] [--strength 0..100]
 *        themingstudio --check FILE
 *        themingstudio --recipe FILE --in FILE --out FILE
 *        themingstudio --write-recipe FILE --in FILE --name NAME [colors, --strength, --base NAME]
 *
 * A --recipe base of another sum than the file's is used, with a warning.
 *
 * --check says whether a theme is sound (theme_check.h); exit status 1 if not. --recipe makes the theme a
 * shared theme file asks for (theme_recipe.h) from its base; both themes are checked. --write-recipe writes
 * such a file from the options instead of a theme; the base's name is that in the MacBinary file, else the
 * file's own, or --base.
 * FILE in: a raw resource fork, an AppleDouble file or a MacBinary file of a theme. FILE out: MacBinary II,
 * type 'thme', with an empty data fork and the creator of the input ('tthm' if the input does not say).
 * --in is only read; an existing --out, --in among them, is refused. NAME: 1..31 printable ASCII
 * characters without ':', also written into the theme. --color is --windows and --highlights in one; a part
 * that is not named stays as it is. --strength (55 if not given) is for the windows. Nothing here touches a
 * disk image.
 */
#include "coplandhost/buf.h"
#include "coplandhost/rsrc.h"

#include "../../../source/copland/system/theme_check.h"
#include "../../../source/copland/system/theme_recipe.h"
#include "../../../source/copland/system/theme_recolor.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
    fprintf(stderr, "usage: themingstudio --in FILE --out FILE --name NAME [--color RRGGBB] [--windows RRGGBB]\n"
                    "                  [--highlights RRGGBB] [--text RRGGBB] [--strength 0..100]\n"
                    "       themingstudio --check FILE\n"
                    "       themingstudio --recipe FILE --in FILE --out FILE\n"
                    "       themingstudio --write-recipe FILE --in FILE --name NAME [colors] [--strength N] [--base NAME]\n");
    exit(2);
}

typedef struct {
    const uint8_t *fork;
    size_t len;
    char creator[4];
    char name[64]; /* from a MacBinary file */
} Theme;

/* 1 if the file is AppleDouble; then its resource fork and, from the Finder info, its creator. */
static int apple_double(const uint8_t *p, size_t len, Theme *t)
{
    if (len < 26 || ch_rd32(p) != 0x00051607u)
        return 0;
    size_t n = ch_rd16(p + 24);
    if (n > (len - 26) / 12)
        ch_die("AppleDouble: the entry list is cut off");
    for (size_t i = 0; i < n; i++) {
        const uint8_t *e = p + 26 + 12 * i;
        uint32_t id = ch_rd32(e), at = ch_rd32(e + 4), size = ch_rd32(e + 8);
        if (at > len || size > len - at)
            ch_die("AppleDouble: an entry reaches past the end of the file");
        if (id == 2) {
            t->fork = p + at;
            t->len = size;
        } else if (id == 9 && size >= 8 && ch_rd32(p + at + 4) != 0) {
            memcpy(t->creator, p + at + 4, 4);
        }
    }
    if (!t->fork)
        ch_die("AppleDouble: no resource fork");
    return 1;
}

/* 1 if the file is MacBinary (I, II or III) with a resource fork. */
static int mac_binary(const uint8_t *p, size_t len, Theme *t)
{
    if (len < 128 || p[0] != 0 || p[74] != 0 || p[82] != 0 || p[1] < 1 || p[1] > 63)
        return 0;
    size_t dlen = ch_rd32(p + 83), rlen = ch_rd32(p + 87);
    if (dlen > len - 128)
        return 0;
    size_t at = 128 + ((dlen + 127) & ~(size_t)127);
    if (at > len || rlen > len - at || rlen == 0)
        return 0;
    t->fork = p + at;
    t->len = rlen;
    memcpy(t->creator, p + 69, 4);
    memcpy(t->name, p + 2, p[1]);
    t->name[p[1]] = 0;
    return 1;
}

static int hex_color(const char *s, TrColor *c)
{
    uint32_t v = 0;
    if (strlen(s) != 6)
        return -1;
    for (int i = 0; i < 6; i++) {
        int d = s[i] >= '0' && s[i] <= '9' ? s[i] - '0'
                : s[i] >= 'a' && s[i] <= 'f' ? s[i] - 'a' + 10
                : s[i] >= 'A' && s[i] <= 'F' ? s[i] - 'A' + 10
                                             : -1;
        if (d < 0)
            return -1;
        v = v * 16u + (uint32_t)d;
    }
    c->r = (uint16_t)(((v >> 16) & 0xFFu) * 257u);
    c->g = (uint16_t)(((v >> 8) & 0xFFu) * 257u);
    c->b = (uint16_t)((v & 0xFFu) * 257u);
    return 0;
}

static void check_name(const char *name)
{
    size_t n = strlen(name);
    if (n < 1 || n > 31)
        ch_die("--name: 1 to 31 characters");
    for (size_t i = 0; i < n; i++)
        if (name[i] == ':' || (unsigned char)name[i] < 0x20 || (unsigned char)name[i] > 0x7E)
            ch_die("--name: printable ASCII characters without ':'");
}

static void option_color(const char *option, const char *text, TrColor *c)
{
    if (hex_color(text, c) != 0)
        ch_die("%s: six hexadecimal digits, not '%s'", option, text);
}

/* The theme in the file at path; *file keeps the bytes t points into. */
static void read_theme(const char *path, ch_buf *file, Theme *t)
{
    static const Theme none = {NULL, 0, {'t', 't', 'h', 'm'}, {0}};
    if (ch_read_file(path, file) != 0)
        ch_die("cannot read %s", path);
    *t = none;
    if (!apple_double(file->p, file->len, t) && !mac_binary(file->p, file->len, t)) {
        t->fork = file->p;
        t->len = file->len;
    }
    if (t->len == 0 || t->len > 0x1000000u)
        ch_die("%s: no resource fork of a theme's size", path);
}

/* 1 if the fork is sound; else says what was found where. */
static int sound(const char *path, const uint8_t *fork, size_t len)
{
    TcWhere where;
    int reason = tc_check(fork, (uint32_t)len, &where);
    if (reason == kTcOk)
        return 1;
    fprintf(stderr, "themingstudio: %s: %s", path, tc_reason_text(reason));
    if (where.type)
        fprintf(stderr, " ('%c%c%c%c' %d)", (int)(where.type >> 24), (int)(where.type >> 16 & 0xFF),
                (int)(where.type >> 8 & 0xFF), (int)(where.type & 0xFF), (int)(int16_t)where.id);
    fputc('\n', stderr);
    return 0;
}

static const char *base_name(const char *path, const Theme *t)
{
    if (t->name[0])
        return t->name;
    const char *s = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\')
            s = p + 1;
    return s;
}

int main(int argc, char **argv)
{
    ch_set_progname("themingstudio");
    const char *in_path = NULL, *out_path = NULL, *name = NULL, *strength_text = NULL;
    const char *color = NULL, *windows = NULL, *highlights = NULL, *text = NULL;
    const char *check_path = NULL, *recipe_path = NULL, *write_path = NULL, *base = NULL;
    for (int i = 1; i < argc; i += 2) {
        const char *a = argv[i];
        const char **slot = strcmp(a, "--in") == 0           ? &in_path
                            : strcmp(a, "--out") == 0        ? &out_path
                            : strcmp(a, "--name") == 0       ? &name
                            : strcmp(a, "--color") == 0      ? &color
                            : strcmp(a, "--windows") == 0    ? &windows
                            : strcmp(a, "--highlights") == 0 ? &highlights
                            : strcmp(a, "--text") == 0       ? &text
                            : strcmp(a, "--strength") == 0   ? &strength_text
                            : strcmp(a, "--check") == 0      ? &check_path
                            : strcmp(a, "--recipe") == 0     ? &recipe_path
                            : strcmp(a, "--write-recipe") == 0 ? &write_path
                            : strcmp(a, "--base") == 0       ? &base
                                                             : NULL;
        if (!slot || *slot || i + 1 >= argc)
            usage();
        *slot = argv[i + 1];
    }
    int choices = color || windows || highlights || text || strength_text;
    if (check_path) {
        if (in_path || out_path || name || choices || recipe_path || write_path || base)
            usage();
        ch_buf file;
        Theme t;
        read_theme(check_path, &file, &t);
        int ok = sound(check_path, t.fork, t.len);
        if (ok)
            printf("themingstudio: %s: sound\n", check_path);
        ch_buf_free(&file);
        return ok ? 0 : 1;
    }
    if (recipe_path ? (!in_path || !out_path || name || choices || write_path || base)
                    : (!in_path || !name || (write_path ? out_path != NULL : !out_path || base != NULL)))
        usage();
    if (color && (windows || highlights))
        ch_die("--color is --windows and --highlights: give it or them");

    TrScheme scheme = {0, 55, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    if (color) {
        option_color("--color", color, &scheme.windows);
        scheme.highlights = scheme.windows;
        scheme.parts |= kTrWindows | kTrHighlights;
    }
    if (windows) {
        option_color("--windows", windows, &scheme.windows);
        scheme.parts |= kTrWindows;
    }
    if (highlights) {
        option_color("--highlights", highlights, &scheme.highlights);
        scheme.parts |= kTrHighlights;
    }
    if (text) {
        option_color("--text", text, &scheme.text);
        scheme.parts |= kTrText;
    }
    if (strength_text) {
        char *end;
        long strength = strtol(strength_text, &end, 10);
        if (!*strength_text || *end || strength < 0 || strength > 100)
            ch_die("--strength: a number from 0 to 100, not '%s'", strength_text);
        scheme.strength = (int)strength;
    }
    TpRecipe recipe;
    memset(&recipe, 0, sizeof recipe);
    if (recipe_path) {
        ch_buf shared;
        if (ch_read_file(recipe_path, &shared) != 0)
            ch_die("cannot read %s", recipe_path);
        if (!tp_parse((const char *)shared.p, (long)shared.len, &recipe))
            ch_die("%s: not a shared theme", recipe_path);
        ch_buf_free(&shared);
        scheme = tp_scheme(&recipe);
        name = recipe.name;
    } else if (!write_path) {
        check_name(name);
    }
    const char *target = write_path ? write_path : out_path;
    if (strcmp(in_path, target) == 0)
        ch_die("--in and %s are the same file", write_path ? "--write-recipe" : "--out");
    if (ch_path_exists(target))
        ch_die("%s exists already", target);

    ch_buf file;
    Theme t;
    read_theme(in_path, &file, &t);

    if (write_path) {
        if (!base)
            base = base_name(in_path, &t);
        if (strlen(name) > kTpNameMax || strlen(base) > kTpNameMax)
            ch_die("--name and --base: 1 to 31 bytes");
        recipe.name_len = (int)strlen(name);
        recipe.base_len = (int)strlen(base);
        memcpy(recipe.name, name, (size_t)recipe.name_len);
        memcpy(recipe.base, base, (size_t)recipe.base_len);
        recipe.basesum = tp_crc32(t.fork, (uint32_t)t.len);
        recipe.set[0] = (scheme.parts & kTrWindows) != 0;
        recipe.set[1] = (scheme.parts & kTrHighlights) != 0;
        recipe.set[2] = (scheme.parts & kTrText) != 0;
        recipe.color[0] = scheme.windows;
        recipe.color[1] = scheme.highlights;
        recipe.color[2] = scheme.text;
        recipe.strength = scheme.strength;
        char out[kTpMax];
        int n = tp_write(&recipe, out);
        if (n < 0)
            ch_die("--name and --base: 1 to 31 bytes without ':' and control characters");
        if (!sound(in_path, t.fork, t.len))
            return 1;
        if (ch_write_file(write_path, (const uint8_t *)out, (size_t)n) != 0) {
            remove(write_path);
            ch_die("cannot write %s", write_path);
        }
        printf("themingstudio: %s: shared theme \"%s\" from \"%s\"\n", write_path, recipe.name, recipe.base);
        ch_buf_free(&file);
        return 0;
    }
    if (recipe_path) {
        if (!sound(in_path, t.fork, t.len))
            return 1;
        if (tp_crc32(t.fork, (uint32_t)t.len) != recipe.basesum)
            fprintf(stderr, "themingstudio: warning: %s: the theme it starts with is different: %s\n", in_path,
                    recipe.base);
    }

    uint8_t *fork = ch_xmalloc(t.len);
    memcpy(fork, t.fork, t.len);
    TrResult result;
    int err = tr_recolor(fork, (uint32_t)t.len, &scheme, (const uint8_t *)name, (int)strlen(name), &result);
    if (err != kTrOk)
        ch_die("%s: %s", in_path, tr_error_text(err));
    if (recipe_path && !sound(out_path, fork, t.len))
        return 1;

    ch_buf out;
    static const uint8_t none[1] = {0};
    if (ch_macbinary2(name, "thme", t.creator, none, 0, fork, t.len, &out) != 0)
        ch_die("--name: 1 to 31 characters");
    if (ch_write_file(out_path, out.p, out.len) != 0) {
        remove(out_path);
        ch_die("cannot write %s", out_path);
    }
    printf("themingstudio: %s: %u 'clut', %u 'ppat', %u entries, %u changed, %u skipped, %u text slots, "
           "highlight color %s, name in the theme %s\n",
           name, (unsigned)result.cluts, (unsigned)result.ppats, (unsigned)result.seen, (unsigned)result.changed,
           (unsigned)result.skipped, (unsigned)result.text_slots, result.highlight ? "changed" : "kept",
           result.named ? "written" : "kept");
    free(fork);
    ch_buf_free(&out);
    ch_buf_free(&file);
    return 0;
}

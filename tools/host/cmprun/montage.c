/* montage.c — cmprun montage: the same screenshots of several runs side by side, one row per screenshot name
 * and one column per run (montage_compare.py). ImageMagick puts the sheet together. */
#include "cmprun.h"

#include <coplandhost/cstfiles.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LABEL 16

typedef struct {
    char **v;
    size_t n;
} strs;

static void add(strs *a, const char *s)
{
    a->v = (char **)ch_xrealloc(a->v, (a->n + 1) * sizeof *a->v);
    a->v[a->n++] = s ? ch_xstrdup(s) : NULL;
}

static void addf(strs *a, const char *fmt, int x, int y, int x2, int y2)
{
    char t[128];
    snprintf(t, sizeof t, fmt, x, y, x2, y2);
    add(a, t);
}

static void text(strs *a, int x, int y, const char *s)
{
    char t[512];
    snprintf(t, sizeof t, "text %d,%d '%s'", x, y + 11, s); /* convert places the baseline */
    add(a, "-fill");
    add(a, "black");
    add(a, "-draw");
    add(a, t);
}

static void clear(strs *a)
{
    size_t i;
    for (i = 0; i < a->n; i++)
        free(a->v[i]);
    free(a->v);
}

static cj_value *result_of(const char *run)
{
    char *path = ch_path_join(run, "result.json"), err[128];
    ch_buf b;
    cj_value *v = NULL;
    ch_buf_init(&b);
    if (ch_read_file(path, &b) == 0)
        v = cj_parse((const char *)b.p, b.len, err, sizeof err);
    if (!v)
        fprintf(stderr, "cmprun: cannot read %s\n", path);
    ch_buf_free(&b);
    free(path);
    return v;
}

int cmp_montage(const char *repo, int argc, char **argv)
{
    const char *out = NULL, *prefix = "";
    double scale = 0.5;
    strs runs = { NULL, 0 }, names = { NULL, 0 }, machines = { NULL, 0 }, cmd = { NULL, 0 };
    char *outdir = NULL, *name = NULL, *file = NULL;
    size_t i, k, c, row, len;
    int w, h, rc = 1;

    for (i = 0; i < (size_t)argc; i++) {
        if (strcmp(argv[i], "--out") == 0 && i + 1 < (size_t)argc)
            out = argv[++i];
        else if (strcmp(argv[i], "--prefix") == 0 && i + 1 < (size_t)argc)
            prefix = argv[++i];
        else if (strcmp(argv[i], "--scale") == 0 && i + 1 < (size_t)argc)
            scale = strtod(argv[++i], NULL);
        else if (argv[i][0] != '-')
            add(&runs, argv[i]);
        else
            runs.n = 0, i = (size_t)argc;
    }
    w = (int)(640 * scale);
    h = (int)(480 * scale);
    if (!runs.n || w < 1 || h < 1 || w > 4000) {
        fprintf(stderr, "usage: cmprun montage RUN_DIR... [--out DIR] [--prefix P] [--scale F]\n");
        clear(&runs);
        return 2;
    }
    /* the screenshot names, in step order, over all runs */
    for (c = 0; c < runs.n; c++) {
        cj_value *r = result_of(runs.v[c]);
        const cj_value *progs = cj_get(r, "programs"), *machine = cj_get(r, "machine");
        if (!r)
            goto done;
        add(&machines, cj_str(machine) ? cj_str(machine) : "?");
        for (i = 0; progs && progs->type == CJ_OBJECT && i < progs->count; i++) {
            const cj_value *steps = cj_get(&progs->items[i], "steps");
            for (k = 0; steps && steps->type == CJ_ARRAY && k < steps->count; k++) {
                const char *s = cj_str(cj_get(&steps->items[k], "step")), *at;
                char full[256];
                size_t n;
                if (!s || !(at = strstr(s, ":shot:")))
                    continue;
                snprintf(full, sizeof full, "%.*s_%s", (int)(at - s), s, at + 6);
                for (n = 0; n < names.n && strcmp(names.v[n], full) != 0; n++) {
                }
                if (n == names.n && strncmp(full, prefix, strlen(prefix)) == 0)
                    add(&names, full);
            }
        }
        cj_free(r);
    }
    outdir = out ? ch_xstrdup(out) : ch_path_join(repo, "build/compare/montage");
    name = ch_xstrdup(prefix);
    for (len = strlen(name); len && name[len - 1] == '_';)
        name[--len] = 0;
    file = (char *)ch_xmalloc(strlen(outdir) + strlen(name) + 16);
    sprintf(file, "%s/%s.png", outdir, len ? name : "all");

    add(&cmd, ch_on_path("magick") ? "magick" : "convert"); /* ImageMagick 7, 6 */
    add(&cmd, "-size");
    addf(&cmd, "%dx%d", (int)runs.n * (w + 4) + 4, (int)names.n * (h + LABEL + 4) + LABEL + 4, 0, 0);
    add(&cmd, "xc:white");
    add(&cmd, "-pointsize");
    add(&cmd, "11");
    for (c = 0; c < runs.n; c++)
        text(&cmd, 4 + (int)c * (w + 4), 2, machines.v[c]);
    for (row = 0; row < names.n; row++) {
        int y = LABEL + 4 + (int)row * (h + LABEL + 4);
        text(&cmd, 4, y, names.v[row]);
        for (c = 0; c < runs.n; c++) {
            int x = 4 + (int)c * (w + 4);
            char png[CMP_PATH];
            snprintf(png, sizeof png, "%s/screenshots/%s.png", runs.v[c], names.v[row]);
            if (ch_path_exists(png)) {
                add(&cmd, "(");
                add(&cmd, png);
                add(&cmd, "-resize");
                addf(&cmd, "%dx%d!", w, h, 0, 0);
                add(&cmd, ")");
                add(&cmd, "-geometry");
                addf(&cmd, "+%d+%d", x, y + LABEL, 0, 0);
                add(&cmd, "-composite");
            } else {
                add(&cmd, "-fill");
                add(&cmd, "rgb(160,160,160)");
                add(&cmd, "-draw");
                addf(&cmd, "rectangle %d,%d %d,%d", x, y + LABEL, x + w, y + LABEL + h);
                text(&cmd, x + 8, y + LABEL + 8, "no frame");
            }
        }
    }
    add(&cmd, "-depth");
    add(&cmd, "8");
    add(&cmd, file);
    add(&cmd, NULL);
    if (ch_mkdirs(outdir) != 0 || ch_proc_run((const char *const *)cmd.v, NULL, NULL, NULL) != 0) {
        fprintf(stderr, "cmprun: cannot write %s\n", file);
    } else {
        printf("%s\n", file);
        rc = 0;
    }
done:
    clear(&runs);
    clear(&names);
    clear(&machines);
    clear(&cmd);
    free(outdir);
    free(name);
    free(file);
    return rc;
}

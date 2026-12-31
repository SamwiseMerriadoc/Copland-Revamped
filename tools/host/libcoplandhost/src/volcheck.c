#include <coplandhost/volcheck.h>

#include <coplandhost/buf.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The next number in *p, or 0 when there is none left. */
static long long next_number(const char **p)
{
    const char *s = *p;
    long long v = 0;
    while (*s && (*s < '0' || *s > '9'))
        s++;
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    *p = s;
    return v;
}

void ch_vol_problem_key(const ch_hfs_msg *m, char *out, size_t cap)
{
    /* "says A, but there are B": the same fault as long as A - B stays */
    static const char *const PAIR[] = { "bitmap-count", "mdb-count", "btree-free", "leaf-count" };
    /* "A blocks are ...": the same fault as long as A stays */
    static const char *const ONE[] = { "bitmap-used", "bitmap-free" };
    char words[240];
    const char *p = m->text;
    size_t i, n = 0;
    int pair = 0, one = 0, digits = 0;
    long long size;
    for (i = 0; i < sizeof PAIR / sizeof PAIR[0]; i++)
        pair |= strcmp(m->code, PAIR[i]) == 0;
    for (i = 0; i < sizeof ONE / sizeof ONE[0]; i++)
        one |= strcmp(m->code, ONE[i]) == 0;
    if (!pair && !one) {
        snprintf(out, cap, "%s %s", m->code, m->text);
        return;
    }
    for (i = 0; m->text[i] && n + 1 < sizeof words; i++) {
        int d = m->text[i] >= '0' && m->text[i] <= '9';
        if (!d)
            words[n++] = m->text[i];
        else if (!digits)
            words[n++] = '#';
        digits = d;
    }
    words[n] = 0;
    size = next_number(&p);
    if (pair)
        size -= next_number(&p);
    snprintf(out, cap, "%s %s %lld", m->code, words, size);
}

static void add_new(ch_vol_check *out, const ch_hfs_msg *m)
{
    out->n_new++;
    if (out->n_lines < CH_VOL_LINES)
        snprintf(out->lines[out->n_lines++], sizeof out->lines[0], "[%s] %s", m->code, m->text);
}

void ch_vol_compare(const ch_hfs_check *source, const ch_hfs_check *disk, ch_vol_check *out)
{
    unsigned char *used = (unsigned char *)ch_xmalloc(source->n_problems + 1);
    size_t i, k, before = ch_hfs_check_total(source), after = ch_hfs_check_total(disk);
    memset(out, 0, sizeof *out);
    memset(used, 0, source->n_problems + 1);
    out->source_problems = before;
    out->disk_problems = after;
    for (i = 0; i < disk->n_problems; i++) {
        char key[280], old[280];
        ch_vol_problem_key(&disk->problems[i], key, sizeof key);
        for (k = 0; k < source->n_problems; k++) {
            if (used[k])
                continue;
            ch_vol_problem_key(&source->problems[k], old, sizeof old);
            if (strcmp(key, old) == 0)
                break;
        }
        if (k < source->n_problems)
            used[k] = 1;
        else
            add_new(out, &disk->problems[i]);
    }
    /* problems past the list's limit cannot be compared: more of them than before is new damage */
    if (disk->n_dropped && after > before && out->n_new < after - before)
        out->n_new = after - before;
    free(used);
    out->ok = out->n_new == 0;
}

void ch_vol_check_images(const char *source, const char *disk, ch_vol_check *out)
{
    ch_hfs_check a, b;
    memset(out, 0, sizeof *out);
    if (ch_hfs_check_image(source, &a) != 0) {
        snprintf(out->error, sizeof out->error, "source image: %.200s", a.error);
    } else {
        if (ch_hfs_check_image(disk, &b) != 0)
            snprintf(out->error, sizeof out->error, "disk after the run: %.200s", b.error);
        else
            ch_vol_compare(&a, &b, out);
        ch_hfs_check_free(&b);
    }
    ch_hfs_check_free(&a);
}

void ch_vol_write(ch_jsonw *w, const ch_vol_check *v)
{
    size_t i;
    ch_jw_obj(w);
    ch_jw_key(w, "ok");
    ch_jw_bool(w, v->ok);
    ch_jw_key(w, "source_problems");
    ch_jw_int(w, (long long)v->source_problems);
    ch_jw_key(w, "disk_problems");
    ch_jw_int(w, (long long)v->disk_problems);
    ch_jw_key(w, "new");
    ch_jw_int(w, (long long)v->n_new);
    ch_jw_key(w, "new_lines");
    ch_jw_arr(w);
    for (i = 0; i < v->n_lines; i++)
        ch_jw_latin1(w, v->lines[i], strlen(v->lines[i]));
    ch_jw_end_arr(w);
    if (v->error[0]) {
        ch_jw_key(w, "error");
        ch_jw_str(w, v->error);
    }
    ch_jw_end_obj(w);
}

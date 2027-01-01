/* cmpverdict.c — see cmpverdict.h. */
#include "coplandhost/cmpverdict.h"

#include <stdio.h>
#include <string.h>

const char *const ch_cmp_result_names[3] = { "PASS", "INVALID", "FAIL" };

static void text(ch_buf *b, const char *s)
{
    ch_buf_put(b, s, strlen(s));
}

static void reason(ch_cmp_verdict *v, const char *s)
{
    ch_buf_put(&v->reasons, s, strlen(s) + 1);
    v->nreasons++;
}

/* "what ['a.png', 'b.png']", as Python prints a list; n names, NUL-separated */
static void list_reason(ch_cmp_verdict *v, const char *what, const ch_buf *names, size_t n)
{
    ch_buf b;
    const char *p = (const char *)names->p;
    size_t i;
    ch_buf_init(&b);
    text(&b, what);
    text(&b, "[");
    for (i = 0; i < n; i++, p += strlen(p) + 1) {
        text(&b, i ? ", '" : "'");
        text(&b, p);
        text(&b, "'");
    }
    ch_buf_put(&b, "]", 2);
    reason(v, (const char *)b.p);
    ch_buf_free(&b);
}

static int truth(const cj_value *v)
{
    return v && (v->type == CJ_TRUE || (v->type == CJ_NUMBER && v->number != 0) ||
                 (v->type == CJ_STRING && *v->string) ||
                 ((v->type == CJ_ARRAY || v->type == CJ_OBJECT) && v->count));
}

static long long number(const cj_value *v)
{
    return v && v->type == CJ_NUMBER ? (long long)v->number : 0;
}

/* 1 when a file record says its file holds text, 0 when none does, -1 when no record was searched for it.
 * "^text" asks that every searched file begin with text: a log that lost its start is not that log. A record
 * of a stored run that was not searched for the text is searched now, through find. */
static int holds(const cj_value *files, const char *text_, ch_cmp_find_fn find, void *user)
{
    int found = -1;
    size_t i;
    for (i = 0; files && files->type == CJ_ARRAY && i < files->count; i++) {
        const cj_value *m = cj_get(cj_get(&files->items[i], "markers"), text_);
        const char *stored = cj_str(cj_get(&files->items[i], "macbinary"));
        int has = m ? truth(m) : find && stored ? find(user, stored, text_) : -1;
        if (has < 0)
            continue;
        found = found < 0 ? has : text_[0] == '^' ? found && has : found || has;
    }
    return found;
}

int ch_cmp_program_verdict(const char *key, const cj_value *entry, const char *contains, const char *machine,
                           ch_cmp_shot_fn shot, ch_cmp_find_fn find, void *user, ch_cmp_verdict *v)
{
    const cj_value *steps = cj_get(entry, "steps"), *error = cj_get(entry, "error"), *volume;
    ch_buf missing, invalid, file;
    size_t i, k, nmissing = 0, ninvalid = 0, nfails;
    long long unhandled = 0;
    int booted = 0, rc = 0;
    char t[64];
    memset(v, 0, sizeof *v);
    ch_buf_init(&v->reasons);
    ch_buf_init(&v->alert_shots);
    ch_buf_init(&missing);
    ch_buf_init(&invalid);
    ch_buf_init(&file);
    v->crash_expected = strcmp(key, "bep") == 0 || strcmp(key, "bep_cw") == 0;
    for (i = 0; steps && steps->type == CJ_ARRAY && i < steps->count; i++) {
        const cj_value *st = &steps->items[i], *notable = cj_get(st, "notable");
        const char *name = cj_str(cj_get(st, "step")), *shot_at;
        v->task_halts += number(cj_get(st, "task_halts"));
        for (k = 0; notable && notable->type == CJ_ARRAY && k < notable->count; k++) {
            const char *msg = cj_str(cj_get(&notable->items[k], "msg"));
            if (msg && strstr(msg, "Unhandled"))
                unhandled += number(cj_get(&notable->items[k], "count"));
        }
        if (!name)
            continue;
        if (strcmp(name, "boot") == 0 && truth(cj_get(st, "booted")))
            booted = 1;
        if ((shot_at = strstr(name, ":shot:")) != NULL) {
            int got;
            file.len = 0;
            ch_buf_put(&file, name, (size_t)(shot_at - name));
            text(&file, "_");
            text(&file, shot_at + 6);
            ch_buf_put(&file, ".png", 5);
            got = shot(user, (const char *)file.p);
            /* a picture that is meant to show a Stop alert (D11E4 itself refuses the command) */
            if (strstr((const char *)file.p, "expected_stop") && got >= 0) {
                if (got == 0) {
                    char line[160];
                    snprintf(line, sizeof line, "expected Stop alert missing on %.100s", (const char *)file.p);
                    reason(v, line);
                }
            } else if (got == -1) {
                ch_buf_put(&missing, file.p, file.len);
                nmissing++;
            } else if (got == 1) {
                ch_buf_put(&v->alert_shots, file.p, file.len);
                v->nalerts++;
            } else if (got < 0) {
                rc = -1;
            }
        }
    }
    /* damage to the disk fails a program whatever it did on screen, an expected crash included */
    volume = cj_get(entry, "volume_check");
    if (volume && !truth(cj_get(volume, "ok"))) {
        const cj_value *lines = cj_get(volume, "new_lines");
        const char *first = lines && lines->type == CJ_ARRAY && lines->count ? cj_str(&lines->items[0]) : NULL;
        const char *why = cj_str(cj_get(volume, "error"));
        char line[400];
        if (why)
            snprintf(line, sizeof line, "volume check: %.300s", why);
        else
            snprintf(line, sizeof line, "volume check: %lld new problem(s): %.300s", number(cj_get(volume, "new")),
                     first ? first : "");
        reason(v, line);
    }
    /* a document that was read back without its text: the program did not do its work */
    if (contains && truth(cj_get(entry, "completed")) && !cj_get(entry, "extract_error") &&
        truth(cj_get(entry, "files"))) {
        int found = holds(cj_get(entry, "files"), contains, find, user), start = contains[0] == '^';
        char line[200];
        snprintf(line, sizeof line, "%s '%.120s'",
                 found   ? "the files were not searched for"
                 : start ? "not every extracted file begins with"
                         : "no extracted file holds",
                 contains + start);
        if (found == 0) {
            reason(v, line);
        } else if (found < 0) {
            ninvalid++;
            ch_buf_put(&invalid, line, strlen(line) + 1);
        }
    }
    /* the reasons: failures first, then why the run does not count */
    if (!truth(cj_get(entry, "completed"))) {
        const char *s = cj_str(error);
        ninvalid++;
        text(&invalid, "did not complete: ");
        text(&invalid, s ? s : error ? "None" : "no error recorded");
        ch_buf_u8(&invalid, 0);
    }
    else { /* the files a recipe asks for: not read, or none there, is not a finished test */
        const cj_value *files = cj_get(entry, "files"), *why = cj_get(entry, "extract_error");
        if (why || (files && files->type == CJ_ARRAY && !files->count)) {
            const char *s = cj_str(why);
            ninvalid++;
            text(&invalid, why ? "files not read back: " : "none of the files asked for is on the disk");
            if (why)
                text(&invalid, s ? s : "no reason recorded");
            ch_buf_u8(&invalid, 0);
        }
    }
    if (strncmp(machine, "copland_", 8) == 0 && !booted) {
        ninvalid++;
        ch_buf_put(&invalid, "no successful boot recorded", 28);
    }
    if (!v->crash_expected) {
        if (v->task_halts) {
            snprintf(t, sizeof t, "%lld task halts", v->task_halts);
            reason(v, t);
        }
        if (unhandled) {
            snprintf(t, sizeof t, "%lld unhandled-exception nub messages", unhandled);
            reason(v, t);
        }
        if (v->nalerts)
            list_reason(v, "Stop alert on ", &v->alert_shots, v->nalerts);
    } else if (!v->nalerts && !ninvalid && !nmissing) {
        reason(v, "expected crash alert never appeared");
    }
    nfails = v->nreasons;
    if (ninvalid) {
        ch_buf_put(&v->reasons, invalid.p, invalid.len);
        v->nreasons += ninvalid;
    }
    if (nmissing) {
        list_reason(v, "screenshots missing: ", &missing, nmissing);
        ninvalid++;
    }
    v->result = nfails ? CH_CMP_FAIL : ninvalid ? CH_CMP_INVALID : CH_CMP_PASS;
    ch_buf_free(&missing);
    ch_buf_free(&invalid);
    ch_buf_free(&file);
    return rc;
}

void ch_cmp_verdict_free(ch_cmp_verdict *v)
{
    ch_buf_free(&v->reasons);
    ch_buf_free(&v->alert_shots);
}

static void str_list(ch_jsonw *w, const ch_buf *names, size_t n)
{
    const char *p = (const char *)names->p;
    size_t i;
    ch_jw_arr(w);
    for (i = 0; i < n; i++, p += strlen(p) + 1)
        ch_jw_str(w, p);
    ch_jw_end_arr(w);
}

void ch_cmp_verdict_write(ch_jsonw *w, const ch_cmp_verdict *v)
{
    ch_jw_obj(w);
    ch_jw_key(w, "verdict");
    ch_jw_str(w, ch_cmp_result_names[v->result]);
    ch_jw_key(w, "reasons");
    str_list(w, &v->reasons, v->nreasons);
    ch_jw_key(w, "task_halts");
    ch_jw_int(w, v->task_halts);
    ch_jw_key(w, "stop_alert_shots");
    str_list(w, &v->alert_shots, v->nalerts);
    ch_jw_key(w, "crash_expected");
    ch_jw_bool(w, v->crash_expected);
    ch_jw_end_obj(w);
}

void ch_cmp_reasons(const ch_cmp_verdict *v, ch_buf *out)
{
    const char *p = (const char *)v->reasons.p;
    size_t i;
    for (i = 0; i < v->nreasons; i++, p += strlen(p) + 1) {
        text(out, i ? "; " : "");
        text(out, p);
    }
}

/* what the pictures prove, and what they do not */
#define CHECKS                                                                                              \
    "the files, their 'contains' text and the 'changed' and 'shows' steps the recipe asks for; a pointer " \
    "step proves only the mouse; a guest that hangs after the last compared picture is not noticed"

const char *ch_cmp_basis(const char *machine)
{
    return strncmp(machine, "copland_", 8) == 0
               ? "completion, boot, screenshots present, Stop-alert template on every screenshot, LLNub task "
                 "halts and unhandled-exception messages, new HFS volume problems on the post-run disk, and "
                 CHECKS
               : "completion, boot, screenshots present, Stop-alert template on every screenshot, and " CHECKS;
}

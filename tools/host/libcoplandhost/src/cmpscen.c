/* cmpscen.c — see cmpscen.h. */
#include "coplandhost/cmpscen.h"
#include "coplandhost/buf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const ch_cmp_op_names[CH_CMP_NOPS] = { "open", "key", "text", "click", "drag", "wiggle", "wait",
                                                   "settle", "shot", "changed", "shows" };

static void push(ch_cmp_steps *l, const ch_cmp_step *st)
{
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 16;
        l->s = (ch_cmp_step *)ch_xrealloc(l->s, l->cap * sizeof *l->s);
    }
    l->s[l->n++] = *st;
}

/* "a | b | c" in place. Returns the number of parts, 0 when one is empty or there are too many. */
static size_t split(char *arg, const char **part, size_t max)
{
    size_t n = 0;
    for (;;) {
        char *bar = strstr(arg, " | ");
        if (bar)
            *bar = 0;
        if (!*arg || n == max)
            return 0;
        part[n++] = arg;
        if (!bar)
            return n;
        arg = bar + 3;
    }
}

/* up to max blank-separated integers from *arg; returns how many, *arg left at the rest */
static int numbers(char **arg, int *n, int max)
{
    int got = 0;
    while (got < max) {
        char *end;
        long v = strtol(*arg, &end, 10);
        if (end == *arg || (*end && *end != ' ') || v < 0 || v > 1000000)
            break;
        n[got++] = (int)v;
        *arg = *end ? end + 1 : end;
    }
    return got;
}

/* a pointer target off the guest's 640x480 screen is a mistake in the recipe: the window would clamp it
 * silently and the click would land somewhere else */
static int on_screen(const int *xy)
{
    return xy[0] >= 0 && xy[0] < 640 && xy[1] >= 0 && xy[1] < 480;
}

/* "click", "arrow@200,334", ...: any other word would move the pointer and press nothing */
static int click_word(const char *how)
{
    static const char *const words[] = { "click", "home", "arrow", "double", "down", "up" };
    size_t n = strcspn(how, "@"), i;
    int x, y;
    char rest;
    if (how[n] == '@' && sscanf(how + n + 1, "%d,%d%c", &x, &y, &rest) != 2)
        return 0;
    for (i = 0; i < sizeof words / sizeof words[0]; i++)
        if (strlen(words[i]) == n && memcmp(how, words[i], n) == 0)
            return 1;
    return 0;
}

static int step_line(ch_cmp_step *st, char *word, char *arg)
{
    size_t len = strlen(arg);
    int op, got;
    memset(st, 0, sizeof *st);
    for (op = 0; op < CH_CMP_NOPS && strcmp(word, ch_cmp_op_names[op]) != 0; op++) {
    }
    if (op == CH_CMP_NOPS)
        return -1;
    st->op = (ch_cmp_opcode)op;
    switch (op) {
    case CH_CMP_OPEN:
        st->nparts = split(arg, st->part, CH_CMP_PARTS);
        return st->nparts ? 0 : -1;
    case CH_CMP_TEXT:
        if (len >= 2 && arg[0] == '"' && arg[len - 1] == '"') {
            arg[len - 1] = 0;
            arg++;
        }
        /* fall through */
    case CH_CMP_KEY:
    case CH_CMP_SHOT:
        st->part[0] = arg;
        st->nparts = 1;
        return *arg ? 0 : -1;
    case CH_CMP_CHANGED:
    case CH_CMP_SHOWS:
        st->nparts = 2;
        for (got = 0; got < 2; got++) {
            st->part[got] = arg;
            arg += strcspn(arg, " \t");
            if (*arg)
                *arg++ = 0;
            arg += strspn(arg, " \t");
        }
        if (op == CH_CMP_SHOWS)
            return *st->part[1] && !*arg ? 0 : -1;
        return *st->part[1] && numbers(&arg, st->n, 1) == 1 && !*arg && st->n[0] > 0 ? 0 : -1;
    case CH_CMP_CLICK:
        if (numbers(&arg, st->n, 2) != 2 || !on_screen(st->n))
            return -1;
        if (*arg) {
            st->part[0] = arg;
            st->nparts = 1;
        }
        return !*arg || click_word(arg) ? 0 : -1;
    default:
        got = numbers(&arg, st->n, 4);
        if (*arg)
            return -1;
        if (op == CH_CMP_DRAG && got == 4 && (!on_screen(st->n) || !on_screen(st->n + 2)))
            return -1;
        return got == (op == CH_CMP_DRAG ? 4 : op == CH_CMP_SETTLE ? 2 : op == CH_CMP_WAIT ? 1 : 0) ? 0 : -1;
    }
}

const ch_cmp_program *ch_cmp_program_find(const ch_cmp_scen *s, const char *key)
{
    size_t i;
    for (i = 0; i < s->nprog; i++)
        if (strcmp(s->prog[i].key, key) == 0)
            return &s->prog[i];
    return NULL;
}

int ch_cmp_has_scenario(const ch_cmp_scen *s, const char *id)
{
    size_t i;
    for (i = 0; i < s->nboot; i++)
        if (strcmp(s->boot[i].scenario, id) == 0)
            return 1;
    return 0;
}

int ch_cmp_scen_parse(ch_cmp_scen *s, const char *data, size_t len, char *err, size_t errlen)
{
    const char *scenario = NULL;
    ch_cmp_program *p = NULL;
    ch_cmp_boot *b = NULL;
    ch_cmp_steps *list = NULL; /* where step lines go */
    char *line, *next;
    size_t i;
    int no = 0;
    memset(s, 0, sizeof *s);
    s->text = (char *)ch_xmalloc(len + 1);
    memcpy(s->text, data, len);
    s->text[len] = 0;
    for (line = s->text; line; line = next) {
        char *word, *arg;
        size_t n;
        ch_cmp_step st;
        no++;
        next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        n = strlen(line);
        if (n && line[n - 1] == '\r')
            line[n - 1] = 0;
        word = line + strspn(line, " ");
        if (!*word || *word == '#')
            continue;
        arg = word + strcspn(word, " ");
        if (*arg)
            *arg++ = 0;
        if (strcmp(word, "define") == 0 && *arg) {
            s->def = ch_xrealloc(s->def, (s->ndef + 1) * sizeof *s->def);
            memset(&s->def[s->ndef], 0, sizeof *s->def);
            s->def[s->ndef].name = arg;
            list = &s->def[s->ndef++].steps;
        } else if (strcmp(word, "end") == 0) {
            list = NULL;
        } else if (strcmp(word, "program") == 0 && *arg) {
            char *title = arg + strcspn(arg, " ");
            if (*title)
                *title++ = 0;
            s->prog = (ch_cmp_program *)ch_xrealloc(s->prog, (s->nprog + 1) * sizeof *s->prog);
            p = &s->prog[s->nprog++];
            memset(p, 0, sizeof *p);
            p->key = arg;
            p->title = title;
            b = NULL;
            list = NULL;
        } else if (strcmp(word, "path") == 0 && p && step_line(&p->open, "open", arg) == 0) {
            list = NULL;
        } else if (strcmp(word, "first") == 0 && p) {
            list = &p->first;
        } else if (strcmp(word, "again") == 0 && p) {
            list = &p->again;
        } else if (strcmp(word, "scenario") == 0 && *arg) {
            scenario = arg;
            p = NULL;
            b = NULL;
            list = NULL;
        } else if (strcmp(word, "boot") == 0 && scenario && *arg) {
            s->boot = (ch_cmp_boot *)ch_xrealloc(s->boot, (s->nboot + 1) * sizeof *s->boot);
            b = &s->boot[s->nboot++];
            memset(b, 0, sizeof *b);
            b->scenario = scenario;
            b->name = arg;
            list = &b->steps;
        } else if (strcmp(word, "install") == 0 && b && b->ninstall < CH_CMP_EXTRAS) {
            const char *part[3] = { NULL, NULL, NULL };
            if (split(arg, part, 3) < 2)
                goto bad;
            b->install[b->ninstall].asset = part[0];
            b->install[b->ninstall].folder = part[1];
            b->install[b->ninstall++].new_name = part[2];
        } else if (strcmp(word, "extract") == 0 && b && *arg && b->nextract < CH_CMP_EXTRAS) {
            b->extract[b->nextract++] = arg;
        } else if (strcmp(word, "contains") == 0 && b && *arg) {
            b->contains = arg;
        } else if (strcmp(word, "use") == 0 && list) {
            for (i = 0; i < s->ndef && strcmp(s->def[i].name, arg) != 0; i++) {
            }
            if (i == s->ndef || &s->def[i].steps == list)
                goto bad;
            for (n = 0; n < s->def[i].steps.n; n++)
                push(list, &s->def[i].steps.s[n]);
        } else {
            int on = strcmp(word, "copland") == 0 ? CH_CMP_COPLAND : strcmp(word, "ref") == 0 ? CH_CMP_REF : 0;
            if (on) {
                word = arg;
                arg = word + strcspn(word, " ");
                if (*arg)
                    *arg++ = 0;
            }
            if (!list || step_line(&st, word, arg) != 0)
                goto bad;
            st.on = on;
            push(list, &st);
        }
    }
    for (i = 0; i < s->nprog; i++) {
        size_t k;
        p = &s->prog[i];
        if (!p->open.nparts || !p->first.n) {
            snprintf(err, errlen, "program %s needs a path and first steps", p->key);
            return -1;
        }
        if (!p->again.n)
            for (k = 0; k < p->first.n; k++)
                push(&p->again, &p->first.s[k]);
    }
    return 0;
bad:
    snprintf(err, errlen, "line %d: cannot read '%s'", no, line);
    return -1;
}

void ch_cmp_scen_free(ch_cmp_scen *s)
{
    size_t i;
    for (i = 0; i < s->nprog; i++) {
        free(s->prog[i].first.s);
        free(s->prog[i].again.s);
    }
    for (i = 0; i < s->nboot; i++)
        free(s->boot[i].steps.s);
    for (i = 0; i < s->ndef; i++)
        free(s->def[i].steps.s);
    free(s->prog);
    free(s->boot);
    free(s->def);
    free(s->text);
    memset(s, 0, sizeof *s);
}

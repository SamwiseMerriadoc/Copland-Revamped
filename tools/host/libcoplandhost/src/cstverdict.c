/*
 * cstverdict.c — libcoplandhost: CST run classification and verdict (ADR-0009 Phase 4, first slice of
 * `cstd`; Claude, 2026-12-19). Port of classify(), RESULT_RE and the verdict block of
 * tests/b3_stress_suite/run_cst.py; see include/coplandhost/cstverdict.h.
 *
 * Port notes (the reference's regular expressions, matched by hand):
 *   - EXPECT window: re.match(r"\[CST\] EXPECT (\S+) task='(\w{4})'"): "[CST] EXPECT ", one or more
 *     non-space characters, one space, "task='", exactly four word characters, "'". Anything may follow.
 *   - RESULT_RE: r"^\[CST\] (CST-\d\d) RESULT (PASS|FAIL|SKIP)\b(.*)$", detail .strip()ed. `.` does not
 *     match a newline, so a line with a newline before its last character does not match (as in Python,
 *     where `$` also accepts one final newline).
 *   - \w and \S: ASCII. Bytes 0x80..0xFF count as word characters (Python's \w is Unicode-aware, and a
 *     decoded MacRoman letter is a word character there); \S treats them as non-space, as Python does.
 */
#include <coplandhost/cstverdict.h>

#include <string.h>

static int starts(const char *s, const char *prefix)
{
    return s && strncmp(s, prefix, strlen(prefix)) == 0;
}

static int is_word(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c >= 0x80;
}

static int is_space(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

/* "[CST] EXPECT <token> task='xxxx'" at the start of msg: copies xxxx into task[5] and returns 1. */
static int parse_expect(const char *msg, char task[5])
{
    static const char kHead[] = "[CST] EXPECT ";
    if (!starts(msg, kHead))
        return 0;
    const unsigned char *p = (const unsigned char *)msg + sizeof kHead - 1;
    if (!*p || is_space(*p))
        return 0;
    while (*p && !is_space(*p))
        p++;
    if (*p != ' ' || strncmp((const char *)p + 1, "task='", 6) != 0)
        return 0;
    p += 7;
    for (int k = 0; k < 4; k++) {
        if (!is_word(p[k]))
            return 0;
        task[k] = (char)p[k];
    }
    if (p[4] != '\'')
        return 0;
    task[4] = 0;
    return 1;
}

void ch_cst_classify(const ch_cst_event *ev, size_t n, ch_cst_ev_class *out, ch_cst_counts *counts)
{
    char window[5] = {0};
    int in_expect = 0;
    ch_cst_counts c = {0, 0, 0, 0, 0, 0};
    for (size_t i = 0; i < n; i++) {
        ch_cst_ev_class k = CH_CST_EV_IGNORED;
        const ch_cst_event *e = &ev[i];
        if (e->type == CH_CST_TYPE_HALT) {
            if (!e->duplicate) {
                k = CH_CST_EV_HALT;
                c.halts++;
                c.halts_declined += e->declined != 0;
            }
        } else if (e->type == CH_CST_TYPE_PRINTF && !e->duplicate) {
            const char *msg = e->msg ? e->msg : "";
            char task[5];
            if (starts(msg, "[CST]")) {
                k = CH_CST_EV_TELEMETRY;
                c.telemetry++;
                if (parse_expect(msg, task)) {
                    memcpy(window, task, sizeof window);
                    in_expect = 1;
                } else if (starts(msg, "[CST] EXPECT-END")) {
                    in_expect = 0;
                }
            } else if (starts(msg, "Unhandled task exception") || starts(msg, "Unhandled non-task exception")) {
                char needle[12] = "task 'xxxx'";
                if (in_expect)
                    memcpy(needle + 6, window, 4);
                if (in_expect && strstr(msg, needle)) {
                    k = CH_CST_EV_EXPECTED;
                    c.expected++;
                } else {
                    k = CH_CST_EV_UNEXPECTED;
                    c.unexpected++;
                }
            } else {
                k = CH_CST_EV_OTHER;
                c.other++;
            }
        }
        if (out)
            out[i] = k;
    }
    if (counts)
        *counts = c;
}

int ch_cst_parse_result(const char *line, int *stage, ch_cst_result *result, const char **detail,
                        size_t *detail_len)
{
    char suite[4];
    if (!starts(line, "[CST] CST-"))
        return 0;
    return ch_cst_parse_suite_result(line, suite, stage, result, detail, detail_len);
}

int ch_cst_parse_suite_result(const char *line, char suite[4], int *stage, ch_cst_result *result,
                              const char **detail, size_t *detail_len)
{
    int i;
    if (!starts(line, "[CST] "))
        return 0;
    const char *p = line + 6;
    for (i = 0; i < 3; i++) {
        if (!(p[i] >= 'A' && p[i] <= 'Z'))
            return 0;
        suite[i] = p[i];
    }
    suite[3] = 0;
    if (p[3] != '-')
        return 0;
    p += 4;
    if (!(p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9'))
        return 0;
    int n = (p[0] - '0') * 10 + (p[1] - '0');
    p += 2;
    if (strncmp(p, " RESULT ", 8) != 0)
        return 0;
    p += 8;
    ch_cst_result r;
    if (strncmp(p, "PASS", 4) == 0)
        r = CH_CST_PASS;
    else if (strncmp(p, "FAIL", 4) == 0)
        r = CH_CST_FAIL;
    else if (strncmp(p, "SKIP", 4) == 0)
        r = CH_CST_SKIP;
    else
        return 0;
    p += 4;
    if (*p && is_word((unsigned char)*p)) /* \b */
        return 0;
    const char *nl = strchr(p, '\n');
    if (nl && nl[1] != 0) /* `.` stops at a newline that is not the last character */
        return 0;
    const char *end = p + strlen(p);
    while (p < end && is_space((unsigned char)*p))
        p++;
    while (end > p && is_space((unsigned char)end[-1]))
        end--;
    if (stage)
        *stage = n;
    if (result)
        *result = r;
    if (detail)
        *detail = p;
    if (detail_len)
        *detail_len = (size_t)(end - p);
    return 1;
}

void ch_cst_set_result(ch_cst_results *res, int stage, ch_cst_result result, const char *detail, size_t detail_len)
{
    static const char kNotInPlan[] = "not in plan"; /* cst_runtime.c */
    res->r[stage] = result;
    res->not_in_plan[stage] = result == CH_CST_SKIP && detail_len >= sizeof kNotInPlan - 1 &&
                              memcmp(detail, kNotInPlan, sizeof kNotInPlan - 1) == 0;
}

int ch_cst_record(ch_cst_results *res, const char *line)
{
    int stage;
    ch_cst_result r;
    const char *detail;
    size_t len;
    if (!ch_cst_parse_result(line, &stage, &r, &detail, &len))
        return 0;
    ch_cst_set_result(res, stage, r, detail, len);
    return 1;
}

void ch_cst_verdict_compute(ch_cst_results *res, int suite_end, int skip_firmware, const int *plan, size_t plan_len,
                            size_t unexpected, int alert_check_pass, ch_cst_verdict *v)
{
    int other = res->suite[0] != 0, executed = 0;
    memset(v, 0, sizeof *v);
    /* revised CST-15 (2026-12-01): part (ii) is completed by the host alert check */
    if (!other && res->r[15] != CH_CST_NONE && res->r[15] != CH_CST_SKIP && alert_check_pass != 1) {
        res->r[15] = CH_CST_FAIL;
        v->cst15_alert_failed = 1;
    }
    for (int k = 1; k < CH_CST_NUMBERS; k++) {
        int expected;
        if (!other && k <= 2) {
            expected = !skip_firmware;
        } else if (!plan || plan_len == 0) {
            /* `not args.only`: an empty plan means every stage, as in the reference */
            expected = k <= (other ? res->declared : CH_CST_STAGES);
        } else {
            expected = 0;
            for (size_t i = 0; i < plan_len; i++)
                expected |= plan[i] == k;
        }
        executed += expected && (res->r[k] == CH_CST_PASS || res->r[k] == CH_CST_FAIL);
        if (expected && (res->r[k] == CH_CST_NONE || (res->r[k] == CH_CST_SKIP && res->not_in_plan[k]))) {
            v->missing[k] = 1;
            v->n_missing++;
        }
    }
    for (int k = 0; k < 100; k++) {
        if (res->r[k] == CH_CST_FAIL) {
            v->failed[k] = 1;
            v->n_failed++;
        }
    }
    v->pass = suite_end && v->n_missing == 0 && v->n_failed == 0 && unexpected == 0 && executed > 0;
    v->executed = (size_t)executed;
}

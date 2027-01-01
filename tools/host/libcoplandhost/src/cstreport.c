/* cstreport.c — libcoplandhost: see include/coplandhost/cstreport.h. */
#include <coplandhost/cstreport.h>

#include <coplandhost/csttext.h>
#include <coplandhost/jsonw.h>
#include <coplandhost/rsrc.h>
#include <coplandhost/tllnub.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char SESSION_NOTE[] =
    "B2-S session fault classifier (copland_stress_env). It does not know the CST's EXPECT windows, so "
    "the suite's deliberate exceptions count as faults here. The CST verdict (cst_report.json) is the "
    "verdict of this run.";

/* ------------------------------------------------------------- events */

double ch_cst_round2(double t)
{
    char s[64];
    snprintf(s, sizeof s, "%.2f", t);
    return strtod(s, NULL);
}

void ch_cst_log_free(ch_cst_log *log)
{
    size_t i;
    for (i = 0; i < log->n; i++) {
        free(log->ev[i].msg);
        free(log->ev[i].pay);
        cj_free(log->ev[i].halt_context);
    }
    free(log->ev);
    memset(log, 0, sizeof *log);
}

static ch_cst_rec *new_rec(ch_cst_log *log)
{
    ch_cst_rec *r;
    if (log->n == log->cap) {
        log->cap = log->cap ? log->cap * 2 : 256;
        log->ev = (ch_cst_rec *)ch_xrealloc(log->ev, log->cap * sizeof *log->ev);
    }
    r = &log->ev[log->n++];
    memset(r, 0, sizeof *r);
    return r;
}

ch_cst_rec *ch_cst_log_nub(ch_cst_log *log, double t, const uint8_t *pay, size_t pay_len)
{
    ch_cst_rec *r = new_rec(log);
    r->t = t;
    r->seq = pay_len >= 2 ? ch_rd16(pay) : 0;
    r->type = pay_len >= 4 ? ch_rd16(pay + 2) : 0;
    r->len = (uint32_t)pay_len;
    if (r->type == CH_CST_TYPE_PRINTF) {
        char msg[CH_TLLNUB_MAX_PAYLOAD + 1];
        r->msg_len = ch_tllnub_decode_0451(pay, pay_len, msg, sizeof msg);
        r->msg = (char *)ch_xmalloc(r->msg_len + 1);
        memcpy(r->msg, msg, r->msg_len);
        r->msg[r->msg_len] = 0;
        r->known_benign = ch_cst_known_benign(r->msg);
    } else if (r->type == CH_CST_TYPE_HALT) {
        r->pay = (uint8_t *)ch_xmalloc(pay_len);
        memcpy(r->pay, pay, pay_len);
    }
    return r;
}

void ch_cst_log_timeout(ch_cst_log *log, double t, size_t len)
{
    ch_cst_rec *r = new_rec(log);
    r->t = t;
    r->type = CH_CST_TYPE_SERIAL_TIMEOUT;
    r->len = (uint32_t)len;
}

/* 0 task exception, 1 debug assert, 2 serial timeout, -1 no fault */
static int fault_class(const ch_cst_rec *r)
{
    if (r->type == CH_CST_TYPE_HALT)
        return 0;
    if (r->type == CH_CST_TYPE_PRINTF && !r->known_benign)
        return 1;
    if (r->type == CH_CST_TYPE_SERIAL_TIMEOUT)
        return 2;
    return -1;
}

/* A picture with a freeze is a fault, and so is one that does not show the desktop. */
static int shot_faults(const ch_shot *s)
{
    return (s->freeze != 0) + (strcmp(s->fb.status, "DESKTOP_OK") != 0);
}

/* the framebuffer verdicts, gravest first; NO_MENU_BAR_STALL stands for everything else */
static const char *picture_verdict(const ch_shot *shots, size_t n)
{
    static const char *const order[] = { "SAD_MAC_HALT", "BLACK_SCREEN_HALT", "WHITE_SCREEN_HALT",
                                         "FRAMEBUFFER_FREEZE" };
    size_t i, k;
    for (k = 0; k < sizeof order / sizeof order[0]; k++)
        for (i = 0; i < n; i++)
            if ((shots[i].freeze && strcmp(order[k], "FRAMEBUFFER_FREEZE") == 0) ||
                strcmp(shots[i].fb.status, order[k]) == 0)
                return order[k];
    return "NO_MENU_BAR_STALL";
}

const char *ch_cst_session_verdict(const ch_cst_log *log, const ch_shot *shots, size_t nshots,
                                   size_t *faults, size_t *n_faults)
{
    static const char *const names[] = { "FATAL_EXCEPTION", "DEBUG_ASSERT_HALT", "SERIAL_SEND_TIMEOUT" };
    const char *verdict = NULL;
    size_t i, n = 0;
    int k;
    for (k = 0; k < 3; k++) {
        for (i = 0; i < log->n; i++) {
            if (fault_class(&log->ev[i]) != k)
                continue;
            if (!verdict)
                verdict = names[k];
            if (faults)
                faults[n] = i;
            n++;
        }
    }
    if (n_faults)
        *n_faults = n;
    for (i = 0; !verdict && i < nshots; i++)
        if (shot_faults(&shots[i]))
            verdict = picture_verdict(shots, nshots);
    return verdict ? verdict : "SURVIVED";
}

/* ------------------------------------------------------------- one event */

static void hex_value(ch_jsonw *w, const char *key, int width, unsigned long v)
{
    char t[24];
    snprintf(t, sizeof t, "0x%0*lx", width, v);
    ch_jw_key(w, key);
    ch_jw_str(w, t);
}

static void write_044d(ch_jsonw *w, const uint8_t *p, size_t n, int words)
{
    static const char hx[] = "0123456789abcdef";
    char *hex = (char *)ch_xmalloc(n * 2 + 1);
    size_t i, off;
    for (i = 0; i < n; i++) {
        hex[2 * i] = hx[p[i] >> 4];
        hex[2 * i + 1] = hx[p[i] & 15];
    }
    hex[2 * n] = 0;
    ch_jw_obj(w);
    ch_jw_key(w, "raw_len");
    ch_jw_int(w, (long long)n);
    ch_jw_key(w, "raw_hex");
    ch_jw_str(w, hex);
    free(hex);
    if (n >= 14) {
        ch_jw_key(w, "seq");
        ch_jw_int(w, ch_rd16(p));
        hex_value(w, "ptype", 4, ch_rd16(p + 2));
        hex_value(w, "hdr_word0", 8, ch_rd32(p + 4));
        hex_value(w, "exc_vector", 4, ch_rd16(p + 8));
        hex_value(w, "sub_code", 8, ch_rd32(p + 10));
    }
    if (!words) { /* they only spell out raw_hex again */
        ch_jw_end_obj(w);
        return;
    }
    ch_jw_key(w, "words_off6");
    ch_jw_arr(w);
    for (off = 6; off + 3 < n; off += 4) {
        char o[24];
        snprintf(o, sizeof o, "+0x%02lx", (unsigned long)off);
        ch_jw_obj(w);
        ch_jw_key(w, "off");
        ch_jw_str(w, o);
        hex_value(w, "val", 8, ch_rd32(p + off));
        ch_jw_end_obj(w);
    }
    ch_jw_end_arr(w);
    ch_jw_end_obj(w);
}

static void write_event(ch_jsonw *w, const ch_cst_rec *r, int words)
{
    ch_jw_obj(w);
    ch_jw_key(w, "t");
    ch_jw_double(w, r->t);
    if (r->type == CH_CST_TYPE_SERIAL_TIMEOUT) {
        char detail[64];
        snprintf(detail, sizeof detail, "TimeoutError: %lu B send blocked > 5 s", (unsigned long)r->len);
        ch_jw_key(w, "type_hex");
        ch_jw_str(w, "0xFFFE");
        ch_jw_key(w, "status");
        ch_jw_str(w, "SERIAL_SEND_TIMEOUT");
        ch_jw_key(w, "detail");
        ch_jw_str(w, detail);
        ch_jw_end_obj(w);
        return;
    }
    ch_jw_key(w, "seq");
    ch_jw_int(w, r->seq);
    hex_value(w, "type_hex", 4, r->type);
    ch_jw_key(w, "len");
    ch_jw_int(w, r->len);
    if (r->type == CH_CST_TYPE_PRINTF) {
        ch_jw_key(w, "msg");
        ch_jw_latin1(w, r->msg, r->msg_len);
        if (r->known_benign) {
            ch_jw_key(w, "known_benign");
            ch_jw_str(w, r->known_benign);
        }
    } else if (r->type == CH_CST_TYPE_HALT) {
        ch_jw_key(w, "decoded_044d");
        write_044d(w, r->pay, r->len, words);
    }
    if (r->duplicate) {
        ch_jw_key(w, "duplicate");
        ch_jw_bool(w, 1);
    }
    if (r->halt_context) {
        /* at a halt "halt_context", at a message "assert_context" (the names the Python harness used) */
        ch_jw_key(w, r->type == CH_CST_TYPE_PRINTF ? "assert_context" : "halt_context");
        ch_jw_value(w, r->halt_context);
    }
    if (r->declined) {
        ch_jw_key(w, "declined_to_task_handler");
        ch_jw_bool(w, 1);
        ch_jw_key(w, "task_exception_reply");
        ch_jw_str(w, r->reply);
    }
    ch_jw_end_obj(w);
}

/* ------------------------------------------------------------- evaluation */

static void add_result(ch_cst_eval *e, const char *line)
{
    int stage;
    ch_cst_result r;
    const char *detail;
    size_t len;
    char suite[4];
    if (!ch_cst_parse_suite_result(line, suite, &stage, &r, &detail, &len) ||
        strcmp(suite, e->res.suite[0] ? e->res.suite : "CST") != 0)
        return;
    if (e->res.r[stage] == CH_CST_NONE)
        e->order[e->n_order++] = stage;
    ch_cst_set_result(&e->res, stage, r, detail, len);
    e->detail[stage].detail = detail;
    e->detail[stage].len = len;
}

/* 1 PASS, 0 anything else, -1 no record (marker not seen) */
static int alert_state(const cj_value *check)
{
    const char *v;
    if (!check)
        return -1;
    v = cj_str(cj_get(check, "verdict"));
    return v && strcmp(v, "PASS") == 0;
}

void ch_cst_evaluate(const ch_cst_run *run, const ch_cst_log *log, ch_cst_eval *e)
{
    ch_cst_event *ev = (ch_cst_event *)ch_xmalloc_array(log->n, sizeof *ev);
    size_t i;
    memset(e, 0, sizeof *e);
    e->cls = (ch_cst_ev_class *)ch_xmalloc_array(log->n, sizeof *e->cls);
    for (i = 0; i < log->n; i++) {
        ev[i].type = log->ev[i].type;
        ev[i].msg = log->ev[i].msg;
        ev[i].duplicate = log->ev[i].duplicate;
        ev[i].declined = log->ev[i].declined;
    }
    ch_cst_classify(ev, log->n, e->cls, &e->counts);
    free(ev);
    /* which tests ran: CST's own, or those of another runner (the ISO suite, the launch probe) */
    for (i = 0; i < log->n; i++) {
        char suite[4];
        const char *msg = log->ev[i].msg;
        if (e->cls[i] != CH_CST_EV_TELEMETRY)
            continue;
        if (strncmp(msg, "[CST] SUITE BEGIN tests=", 24) == 0)
            e->res.declared = atoi(msg + 24);
        if (ch_cst_parse_suite_result(msg, suite, NULL, NULL, NULL, NULL)) {
            if (strcmp(suite, "CST") != 0)
                strcpy(e->res.suite, suite);
            break;
        }
    }
    for (i = 0; i < run->fw_n; i++) {
        int stage;
        ch_cst_result r;
        const char *detail;
        size_t len;
        add_result(e, run->fw_lines[i]);
        /* the firmware stage is CST's own: its failure counts whatever suite runs in the guest */
        if (e->res.suite[0] && ch_cst_parse_result(run->fw_lines[i], &stage, &r, &detail, &len) &&
            stage <= CH_CST_STAGES && r == CH_CST_FAIL) {
            e->n_fw_fail += !e->fw_fail[stage].seen;
            e->fw_fail[stage].seen = 1;
            e->fw_fail[stage].detail = detail;
            e->fw_fail[stage].len = len;
        }
    }
    for (i = 0; i < log->n; i++)
        if (e->cls[i] == CH_CST_EV_TELEMETRY)
            add_result(e, log->ev[i].msg);
    ch_cst_verdict_compute(&e->res, run->suite_end, run->skip_firmware, run->plan, run->plan_n,
                           e->counts.unexpected, alert_state(run->alert_check), &e->v);
    /* the guest writes "CST Results" as it goes: after SUITE END it must be there to read */
    e->no_results_file = run->suite_end && !(run->results_file && run->results_file_len);
    e->pass = e->v.pass && !e->n_fw_fail && !run->host_error && (!run->volume || run->volume->ok) &&
              !e->no_results_file;
}

void ch_cst_eval_free(ch_cst_eval *e)
{
    free(e->cls);
    e->cls = NULL;
}

/* ------------------------------------------------------------- shared parts */

static void str_member(ch_jsonw *w, const char *key, const char *value)
{
    ch_jw_key(w, key);
    ch_jw_str(w, value);
}

static void provenance_body(ch_jsonw *w, const ch_cst_provenance *p)
{
    ch_jw_key(w, "schema");
    ch_jw_int(w, 1);
    str_member(w, "image", p->image);
    str_member(w, "image_sha256", p->image_sha256);
    str_member(w, "rom", p->rom);
    str_member(w, "rom_sha256", p->rom_sha256);
    str_member(w, "emulator", p->emulator);
    str_member(w, "emulator_sha256", p->emulator_sha256);
    str_member(w, "emulator_patch_sha256", p->patch_sha256);
    ch_jw_key(w, "git");
    ch_jw_obj(w);
    str_member(w, "commit", p->commit);
    str_member(w, "branch", p->branch);
    ch_jw_key(w, "dirty");
    if (p->dirty < 0)
        ch_jw_null(w);
    else
        ch_jw_bool(w, p->dirty);
    ch_jw_end_obj(w);
    str_member(w, "recorded", p->recorded);
}

void ch_cst_write_provenance(ch_jsonw *w, const ch_cst_provenance *p)
{
    ch_jw_obj(w);
    if (p->image)
        provenance_body(w, p);
    ch_jw_end_obj(w);
}

static void class_list(ch_jsonw *w, const char *key, const ch_cst_log *log, const ch_cst_eval *e,
                       ch_cst_ev_class k)
{
    size_t i;
    ch_jw_key(w, key);
    ch_jw_arr(w);
    for (i = 0; i < log->n; i++)
        if (e->cls[i] == k)
            ch_jw_latin1(w, log->ev[i].msg, log->ev[i].msg_len);
    ch_jw_end_arr(w);
}

static void stage_name(char out[16], const ch_cst_eval *e, int stage)
{
    snprintf(out, 16, "%s-%02d", e->res.suite[0] ? e->res.suite : "CST", stage);
}

/* ------------------------------------------------------------- cst_report.json */

void ch_cst_write_report(const ch_cst_run *run, const ch_cst_log *log, const ch_cst_eval *e, ch_buf *out)
{
    ch_jsonw w;
    char id[16];
    size_t i;
    int k;
    ch_jw_init(&w, out);
    ch_jw_obj(&w);
    str_member(&w, "suite", "CST");
    str_member(&w, "standard", "B3 Piedmont 15-test suite");
    str_member(&w, "machine", run->machine);
    str_member(&w, "model", run->model);
    ch_jw_key(&w, "ram_mb");
    ch_jw_int(&w, run->ram_mb);
    str_member(&w, "golden_image", run->golden_image);
    ch_jw_key(&w, "plan");
    if (run->plan) {
        ch_jw_arr(&w);
        for (i = 0; i < run->plan_n; i++)
            ch_jw_int(&w, run->plan[i]);
        ch_jw_end_arr(&w);
    } else {
        ch_jw_null(&w);
    }
    str_member(&w, "run_dir", run->run_dir);
    str_member(&w, "task_exception_reply", run->reply);
    if (run->no_firmware) {
        ch_jw_key(&w, "not_applicable");
        ch_jw_obj(&w);
        str_member(&w, "CST-01", run->no_firmware);
        str_member(&w, "CST-02", run->no_firmware);
        ch_jw_end_obj(&w);
    }
    if (run->cpu_mhz != 0) {
        ch_jw_key(&w, "cpu_mhz");
        if (run->cpu_mhz_is_int)
            ch_jw_int(&w, (long long)run->cpu_mhz);
        else
            ch_jw_double(&w, run->cpu_mhz);
    }
    if (run->ram_note)
        str_member(&w, "ram_note", run->ram_note);
    ch_jw_key(&w, "provenance");
    ch_jw_obj(&w);
    provenance_body(&w, &run->prov);
    str_member(&w, "source_image", run->golden_image);
    str_member(&w, "source_image_sha256", run->source_image_sha256);
    if (run->runner) {
        str_member(&w, "runner", run->runner);
        str_member(&w, "runner_sha256", run->runner_sha256);
    }
    ch_jw_end_obj(&w);
    ch_jw_key(&w, "firmware_lines");
    ch_jw_arr(&w);
    for (i = 0; i < run->fw_n; i++)
        ch_jw_latin1(&w, run->fw_lines[i], strlen(run->fw_lines[i]));
    ch_jw_end_arr(&w);
    ch_jw_key(&w, "firmware_transcript");
    ch_jw_latin1(&w, run->transcript, run->transcript_len);
    class_list(&w, "telemetry", log, e, CH_CST_EV_TELEMETRY);
    class_list(&w, "expected_unhandled", log, e, CH_CST_EV_EXPECTED);
    class_list(&w, "unexpected", log, e, CH_CST_EV_UNEXPECTED);
    class_list(&w, "other_nub_messages", log, e, CH_CST_EV_OTHER);
    ch_jw_key(&w, "task_halts_reported");
    ch_jw_int(&w, (long long)e->counts.halts);
    ch_jw_key(&w, "task_halts_declined");
    ch_jw_int(&w, (long long)e->counts.halts_declined);
    /* the host check belongs to a CST-15 that ran */
    if (e->res.r[15] != CH_CST_NONE && e->res.r[15] != CH_CST_SKIP) {
        ch_jw_key(&w, "cst15_alert_check");
        ch_jw_value(&w, run->alert_check);
    }
    ch_jw_key(&w, "results");
    ch_jw_obj(&w);
    for (k = 0; k <= CH_CST_STAGES; k++) {
        if (!e->fw_fail[k].seen)
            continue;
        snprintf(id, sizeof id, "CST-%02d", k);
        ch_jw_key(&w, id);
        ch_jw_obj(&w);
        str_member(&w, "verdict", "FAIL");
        ch_jw_key(&w, "detail");
        ch_jw_latin1(&w, e->fw_fail[k].detail, e->fw_fail[k].len);
        ch_jw_end_obj(&w);
    }
    for (k = 0; k < 100; k++) {
        ch_buf detail;
        if (e->res.r[k] == CH_CST_NONE)
            continue;
        stage_name(id, e, k);
        ch_jw_key(&w, id);
        ch_jw_obj(&w);
        str_member(&w, "verdict", e->res.r[k] == CH_CST_PASS ? "PASS"
                                 : e->res.r[k] == CH_CST_FAIL ? "FAIL" : "SKIP");
        ch_buf_init(&detail);
        ch_buf_put(&detail, e->detail[k].detail, e->detail[k].len);
        if (k == 15 && e->v.cst15_alert_failed) {
            const char *why = run->alert_check ? cj_str(cj_get(run->alert_check, "verdict")) : "marker not seen";
            const char *reason = cj_str(cj_get(run->alert_check, "reason"));
            char note[256];
            snprintf(note, sizeof note, " [host alert check: %s]", reason ? reason : why ? why : "FAIL");
            ch_buf_put(&detail, note, strlen(note));
        }
        ch_jw_key(&w, "detail");
        ch_jw_latin1(&w, detail.p, detail.len);
        ch_buf_free(&detail);
        ch_jw_end_obj(&w);
    }
    ch_jw_end_obj(&w);
    ch_jw_key(&w, "suite_end_seen");
    ch_jw_bool(&w, run->suite_end);
    ch_jw_key(&w, "results_file");
    if (run->results_file)
        ch_jw_macroman(&w, run->results_file, run->results_file_len);
    else
        ch_jw_null(&w);
    str_member(&w, "verdict", e->pass ? "PASS" : "FAIL");
    ch_jw_key(&w, "missing");
    ch_jw_arr(&w);
    for (k = 1; k < CH_CST_NUMBERS; k++) {
        if (!e->v.missing[k])
            continue;
        stage_name(id, e, k);
        ch_jw_str(&w, id);
    }
    ch_jw_end_arr(&w);
    ch_jw_key(&w, "failed");
    ch_jw_arr(&w);
    for (k = 0; k <= CH_CST_STAGES; k++) {
        if (!e->fw_fail[k].seen)
            continue;
        snprintf(id, sizeof id, "CST-%02d", k);
        ch_jw_str(&w, id);
    }
    for (i = 0; i < e->n_order; i++) {
        if (e->res.r[e->order[i]] != CH_CST_FAIL)
            continue;
        stage_name(id, e, e->order[i]);
        ch_jw_str(&w, id);
    }
    ch_jw_end_arr(&w);
    ch_jw_key(&w, "post_run_disk");
    if (run->disk.present) {
        ch_jw_obj(&w);
        str_member(&w, "disk", run->disk.disk);
        str_member(&w, "sha256", run->disk.sha256);
        ch_jw_key(&w, "size");
        ch_jw_int(&w, (long long)run->disk.size);
        if (run->disk.kept)
            str_member(&w, "kept", run->disk.kept);
        if (run->disk.note)
            str_member(&w, "note", run->disk.note);
        if (run->disk.deleted) {
            ch_jw_key(&w, "deleted");
            ch_jw_bool(&w, 1);
        }
        if (run->disk.error)
            str_member(&w, "error", run->disk.error);
        ch_jw_end_obj(&w);
    } else {
        ch_jw_null(&w);
    }
    if (run->volume) {
        ch_jw_key(&w, "volume_check");
        ch_vol_write(&w, run->volume);
    }
    if (run->host_error)
        str_member(&w, "host_error", run->host_error);
    ch_jw_end_obj(&w);
    ch_buf_u8(out, '\n');
}

/* ------------------------------------------------------------- pictures */

static void write_metrics(ch_jsonw *w, const ch_fb *fb)
{
    int k;
    ch_jw_key(w, "metrics");
    ch_jw_obj(w);
    for (k = 0; k < CH_FB_METRICS; k++) {
        ch_jw_key(w, ch_fb_metric_names[k]);
        ch_jw_double(w, fb->metric[k]);
    }
    ch_jw_end_obj(w);
}

static void write_shot(ch_jsonw *w, const ch_shot *s)
{
    ch_jw_obj(w);
    str_member(w, "path", s->path);
    str_member(w, "status", s->fb.status);
    str_member(w, "frame_sha16", s->fb.sha16);
    write_metrics(w, &s->fb);
    ch_jw_key(w, "t");
    ch_jw_double(w, s->t);
    str_member(w, "name", s->name);
    if (s->freeze) {
        ch_jw_key(w, "freeze_detected");
        ch_jw_bool(w, 1);
    }
    ch_jw_end_obj(w);
}

static void open_fault(ch_jsonw *w, const ch_shot *s, const char *type, const char *status)
{
    ch_jw_obj(w);
    ch_jw_key(w, "t");
    ch_jw_double(w, s->t);
    str_member(w, "type_hex", type);
    str_member(w, "status", status);
    str_member(w, "snapshot", s->name);
}

static void write_shot_faults(ch_jsonw *w, const ch_shot *shots, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        const ch_shot *s = &shots[i];
        if (s->freeze) {
            open_fault(w, s, "0xFB02", "FRAMEBUFFER_FREEZE");
            str_member(w, "frame_sha16", s->fb.sha16);
            ch_jw_end_obj(w);
        }
        if (strcmp(s->fb.status, "DESKTOP_OK") != 0) {
            open_fault(w, s, "0xFB01", s->fb.status);
            write_metrics(w, &s->fb);
            ch_jw_end_obj(w);
        }
    }
}

/* ------------------------------------------------------------- the compact form */

#define VECTORS_MAX 32

typedef struct {
    char name[24]; /* "" before the first BEGIN */
    size_t total, repeats, declined, seen, halts; /* halts: without repeats */
    unsigned vector[VECTORS_MAX];
    size_t n_vector[VECTORS_MAX], n_vectors, other_vectors;
} test_halts;

typedef struct {
    test_halts *t;
    size_t n, cap;
    unsigned char *keep; /* one per event */
    size_t omitted, type0;
} compaction;

/* "[CST] <test> BEGIN ..." */
static int begin_name(const char *msg, char *name, size_t cap)
{
    const char *s, *e;
    if (!msg || strncmp(msg, "[CST] ", 6) != 0)
        return 0;
    s = msg + 6;
    e = strchr(s, ' ');
    if (!e || (size_t)(e - s) >= cap || strncmp(e, " BEGIN", 6) != 0)
        return 0;
    memcpy(name, s, (size_t)(e - s));
    name[e - s] = 0;
    return 1;
}

static size_t test_slot(compaction *c, const char *name)
{
    size_t i;
    for (i = 0; i < c->n; i++)
        if (strcmp(c->t[i].name, name) == 0)
            return i;
    if (c->n == c->cap) {
        c->cap = c->cap ? c->cap * 2 : 32;
        c->t = (test_halts *)ch_xrealloc(c->t, c->cap * sizeof *c->t);
    }
    memset(&c->t[c->n], 0, sizeof *c->t);
    snprintf(c->t[c->n].name, sizeof c->t[c->n].name, "%s", name);
    return c->n++;
}

static void count_vector(test_halts *t, unsigned v)
{
    size_t i;
    for (i = 0; i < t->n_vectors; i++)
        if (t->vector[i] == v) {
            t->n_vector[i]++;
            return;
        }
    if (t->n_vectors == VECTORS_MAX) {
        t->other_vectors++;
        return;
    }
    t->vector[t->n_vectors] = v;
    t->n_vector[t->n_vectors++] = 1;
}

/* First pass counts each test's halts, the second marks what is kept (the last N need the totals). */
static void compact_plan(compaction *c, const ch_cst_log *log)
{
    size_t i, now = 0;
    int pass;
    memset(c, 0, sizeof *c);
    c->keep = (unsigned char *)ch_xmalloc(log->n ? log->n : 1);
    for (pass = 0; pass < 2; pass++) {
        char name[24] = "";
        for (i = 0; i < log->n; i++) {
            const ch_cst_rec *r = &log->ev[i];
            if (r->type == CH_CST_TYPE_PRINTF && !r->duplicate && begin_name(r->msg, name, sizeof name))
                now = 0; /* looked up again at the next halt */
            if (r->type != CH_CST_TYPE_HALT) {
                c->keep[i] = r->type != 0;
                if (pass == 0 && r->type == 0)
                    c->type0++;
                continue;
            }
            now = test_slot(c, name);
            if (pass == 0) {
                test_halts *t = &c->t[now];
                t->total++;
                if (r->duplicate) {
                    t->repeats++;
                } else {
                    t->halts++;
                    t->declined += r->declined != 0;
                    if (r->len >= 14 && r->pay)
                        count_vector(t, ch_rd16(r->pay + 8));
                }
            } else {
                test_halts *t = &c->t[now];
                size_t k = r->duplicate ? 0 : t->seen++;
                c->keep[i] = !r->duplicate && (!r->declined || r->halt_context != NULL ||
                                               k < CH_CST_COMPACT_HALTS || k + CH_CST_COMPACT_HALTS >= t->halts);
                c->omitted += !c->keep[i];
            }
        }
    }
}

static void compact_write(ch_jsonw *w, const compaction *c)
{
    size_t i, k;
    ch_jw_key(w, "compact");
    ch_jw_obj(w);
    ch_jw_key(w, "halts_kept_first_and_last");
    ch_jw_int(w, CH_CST_COMPACT_HALTS);
    ch_jw_key(w, "halts_omitted");
    ch_jw_int(w, (long long)c->omitted);
    ch_jw_key(w, "type_0000_events");
    ch_jw_int(w, (long long)c->type0);
    ch_jw_end_obj(w);
    ch_jw_key(w, "halt_counts");
    ch_jw_arr(w);
    for (i = 0; i < c->n; i++) {
        const test_halts *t = &c->t[i];
        ch_jw_obj(w);
        str_member(w, "test", t->name);
        ch_jw_key(w, "total");
        ch_jw_int(w, (long long)t->total);
        ch_jw_key(w, "repeats");
        ch_jw_int(w, (long long)t->repeats);
        ch_jw_key(w, "declined");
        ch_jw_int(w, (long long)t->declined);
        ch_jw_key(w, "by_exception_vector");
        ch_jw_obj(w);
        for (k = 0; k < t->n_vectors; k++) {
            char v[16];
            snprintf(v, sizeof v, "0x%04x", t->vector[k]);
            ch_jw_key(w, v);
            ch_jw_int(w, (long long)t->n_vector[k]);
        }
        if (t->other_vectors) {
            ch_jw_key(w, "other");
            ch_jw_int(w, (long long)t->other_vectors);
        }
        ch_jw_end_obj(w);
        ch_jw_end_obj(w);
    }
    ch_jw_end_arr(w);
}

/* ------------------------------------------------------------- result.json */

void ch_cst_write_result(const ch_cst_run *run, const ch_cst_log *log, const char *cst_verdict, ch_buf *out)
{
    ch_jsonw w;
    size_t *faults = (size_t *)ch_xmalloc_array(log->n, sizeof *faults);
    size_t i, n_faults = 0, n_shot_faults = 0;
    const char *session = ch_cst_session_verdict(log, run->shots, run->nshots, faults, &n_faults);
    compaction cut;
    for (i = 0; i < run->nshots; i++)
        n_shot_faults += (size_t)shot_faults(&run->shots[i]);
    memset(&cut, 0, sizeof cut);
    if (run->compact_result)
        compact_plan(&cut, log);
    ch_jw_init(&w, out);
    ch_jw_obj(&w);
    str_member(&w, "run_name", run->run_name);
    str_member(&w, "machine", run->machine);
    ch_jw_key(&w, "ram_mb");
    ch_jw_int(&w, run->ram_mb);
    str_member(&w, "cpu", run->cpu);
    str_member(&w, "golden_img", run->prepared_image);
    ch_jw_key(&w, "provenance");
    ch_cst_write_provenance(&w, &run->prov);
    ch_jw_key(&w, "native_g3_root");
    ch_jw_bool(&w, run->native_g3_root);
    str_member(&w, "verdict", cst_verdict ? cst_verdict : session);
    ch_jw_key(&w, "fault_count");
    ch_jw_int(&w, (long long)(n_faults + n_shot_faults));
    ch_jw_key(&w, "faults");
    ch_jw_arr(&w);
    for (i = 0; i < n_faults; i++)
        if (!cut.keep || cut.keep[faults[i]])
            write_event(&w, &log->ev[faults[i]], !cut.keep);
    write_shot_faults(&w, run->shots, run->nshots);
    ch_jw_end_arr(&w);
    ch_jw_key(&w, "events");
    ch_jw_arr(&w);
    for (i = 0; i < log->n; i++)
        if (!cut.keep || cut.keep[i])
            write_event(&w, &log->ev[i], !cut.keep);
    ch_jw_end_arr(&w);
    if (cut.keep)
        compact_write(&w, &cut);
    ch_jw_key(&w, "snapshots");
    ch_jw_arr(&w);
    for (i = 0; i < run->nshots; i++)
        write_shot(&w, &run->shots[i]);
    ch_jw_end_arr(&w);
    ch_jw_key(&w, "fb_faults");
    ch_jw_arr(&w);
    write_shot_faults(&w, run->shots, run->nshots);
    ch_jw_end_arr(&w);
    str_member(&w, "probe", run->probe ? run->probe : "cst");
    if (run->probe_run)
        str_member(&w, "run", run->probe_run);
    if (cst_verdict) {
        str_member(&w, "session_classifier_verdict", session);
        str_member(&w, "session_classifier_note", SESSION_NOTE);
        str_member(&w, "verdict_source", "cst_report.json");
    }
    ch_jw_end_obj(&w);
    free(faults);
    free(cut.keep);
    free(cut.t);
}

/* ------------------------------------------------------------- names and the plan */

void ch_cst_run_name(const char *machine, const int *plan, size_t plan_n, ch_buf *out)
{
    size_t i;
    char t[32];
    ch_buf_put(out, "cst_", 4);
    ch_buf_put(out, machine, strlen(machine));
    if (!plan || plan_n == 0) {
        ch_buf_put(out, "_all", 4);
    } else {
        ch_buf_put(out, "_only", 5);
        for (i = 0; i < plan_n; i++) {
            snprintf(t, sizeof t, "_%d", plan[i]);
            ch_buf_put(out, t, strlen(t));
        }
    }
    ch_buf_u8(out, 0);
    out->len--;
}

int ch_cst_plan_file(const int *plan, size_t plan_n, ch_buf *out)
{
    ch_buf text;
    size_t i;
    char t[32];
    int rc;
    ch_buf_init(&text);
    for (i = 0; i < plan_n; i++) {
        snprintf(t, sizeof t, "%s%d", i ? " " : "", plan[i]);
        ch_buf_put(&text, t, strlen(t));
    }
    ch_buf_u8(&text, '\r');
    rc = ch_macbinary2("CST Plan", "TEXT", "CSTS", text.p, text.len, NULL, 0, out);
    ch_buf_free(&text);
    return rc;
}

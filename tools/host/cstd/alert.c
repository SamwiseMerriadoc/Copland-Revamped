/* alert.c — the CST-15 (ii) screen check of cstd: see alert.h. */
#include "alert.h"

#include <coplandhost/jsonw.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ALERT_TRIES 6
#define ALERT_DISMISS_TRIES 3
/* the centre of the alert's OK button, from the top left of the stop icon */
#define OK_DX 311
#define OK_DY 69

static const char *const REF_NAMES[2] = { "stop_icon", "type1_line" };
static const char *const REF_PATHS[2] = {
    "tests/b3_stress_suite/reference/cst15_alert_stop_icon.png",
    "tests/b3_stress_suite/reference/cst15_alert_type1_line.png",
};

static int load(const char *path, ch_image *img)
{
    ch_buf b;
    int rc = -1;
    ch_buf_init(&b);
    memset(img, 0, sizeof *img);
    if (ch_read_file(path, &b) == 0)
        rc = ch_image_decode(b.p, b.len, img);
    ch_buf_free(&b);
    return rc;
}


typedef struct {
    int found, x, y;
} place;

static void write_place(ch_jsonw *w, const place *p)
{
    if (!p->found) {
        ch_jw_null(w);
        return;
    }
    ch_jw_arr(w);
    ch_jw_int(w, p->x);
    ch_jw_int(w, p->y);
    ch_jw_end_arr(w);
}

static void place_text(char *out, size_t cap, const place *p)
{
    if (p->found)
        snprintf(out, cap, "(%d, %d)", p->x, p->y);
    else
        snprintf(out, cap, "None");
}

int screen_check_alert(ch_screenio *s, ch_buf *record)
{
    ch_image refs[2], frame;
    place at[2];
    char last[64] = "", after[64] = "", t0[40], t1[40];
    int i, k, shown = 0, dismissed = 0, tries = 0, rc = 0;
    ch_jsonw w;

    memset(at, 0, sizeof at);
    for (k = 0; k < 2; k++) {
        char *path = ch_path_join(s->repo, REF_PATHS[k]);
        if (load(path, &refs[k]) != 0) {
            s->say("cannot read %s", path);
            rc = -1;
        }
        free(path);
    }
    for (i = 0; rc == 0 && i < ALERT_TRIES; i++) {
        char name[32];
        const ch_shot *shot;
        snprintf(name, sizeof name, "cst15_alert_%d", i);
        if (!(shot = ch_scr_snapshot(s, name, 0)) || load(shot->path, &frame) != 0) {
            rc = -1;
            break;
        }
        for (k = 0; k < 2; k++)
            at[k].found = ch_screen_find(&frame, &refs[k], &at[k].x, &at[k].y);
        ch_image_free(&frame);
        snprintf(last, sizeof last, "%s.png", name);
        shown = at[0].found && at[1].found;
        if (shown)
            break;
        s->wait(s->user, 2.0 * s->pace);
    }
    if (rc == 0 && at[0].found) {
        while (rc == 0 && !dismissed && tries < ALERT_DISMISS_TRIES) { /* a busy host can make one click miss */
            const ch_shot *shot;
            char name[40] = "cst15_alert_dismissed";
            tries++;
            if (tries > 1)
                snprintf(name, sizeof name, "cst15_alert_dismissed_%d", tries);
            ch_scr_click(s, at[0].x + OK_DX, at[0].y + OK_DY, 2.0);
            if (!(shot = ch_scr_snapshot(s, name, 0)) || load(shot->path, &frame) != 0) {
                rc = -1;
            } else {
                int x, y;
                dismissed = !ch_screen_find(&frame, &refs[0], &x, &y);
                ch_image_free(&frame);
                snprintf(after, sizeof after, "%s.png", name);
            }
        }
    }
    for (k = 0; k < 2; k++)
        ch_image_free(&refs[k]);
    if (rc != 0)
        return -1;

    ch_jw_init(&w, record);
    ch_jw_obj(&w);
    ch_jw_key(&w, "refs");
    ch_jw_obj(&w);
    for (k = 0; k < 2; k++) {
        ch_jw_key(&w, REF_NAMES[k]);
        ch_jw_str(&w, REF_PATHS[k]);
    }
    ch_jw_end_obj(&w);
    ch_jw_key(&w, "snapshot");
    ch_jw_str(&w, last);
    ch_jw_key(&w, "found");
    ch_jw_obj(&w);
    for (k = 0; k < 2; k++) {
        ch_jw_key(&w, REF_NAMES[k]);
        write_place(&w, &at[k]);
    }
    ch_jw_end_obj(&w);
    ch_jw_key(&w, "alert_shown");
    ch_jw_bool(&w, shown);
    ch_jw_key(&w, "dismissed");
    ch_jw_bool(&w, dismissed);
    ch_jw_key(&w, "dismiss_tries");
    ch_jw_int(&w, tries);
    if (after[0]) {
        ch_jw_key(&w, "snapshot_after");
        ch_jw_str(&w, after);
    }
    ch_jw_key(&w, "verdict");
    ch_jw_str(&w, shown && dismissed ? "PASS" : "FAIL");
    ch_jw_end_obj(&w);
    place_text(t0, sizeof t0, &at[0]);
    place_text(t1, sizeof t1, &at[1]);
    s->say("CST-15 alert check: shown=%s {'stop_icon': %s, 'type1_line': %s} dismissed=%s tries=%d -> %s",
           shown ? "True" : "False", t0, t1, dismissed ? "True" : "False", tries,
           shown && dismissed ? "PASS" : "FAIL");
    return 0;
}

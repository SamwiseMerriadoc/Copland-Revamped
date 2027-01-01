/* screenio.c — see screenio.h. */
#define _DEFAULT_SOURCE 1 /* usleep */
#define _DARWIN_C_SOURCE 1
#include "coplandhost/screenio.h"

#include <coplandhost/cstfiles.h>
#include <coplandhost/jsonw.h>
#include <coplandhost/shotarchive.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PATHLEN 4096
#define SCREEN_W 640
#define SCREEN_H 480
#define BMP_MIN 921600 /* a whole 640x480 frame */
#define TOOL_LIMIT 30.0
#define NEAR 100 /* how far from the host pointer the guest cursor is looked for first */
#define LOST_ROUNDS 1 /* re-homes of one seek for a cursor that is nowhere on the screen */

/* ------------------------------------------------------------- the external programs */

/* xdotool with up to 7 arguments (NULL ends them); its messages are dropped, as in the reference. */
int ch_scr_xdo(ch_buf *out, const char *a1, const char *a2, const char *a3, const char *a4, const char *a5,
               const char *a6)
{
    const char *argv[8];
    ch_buf o, e;
    int rc;
    argv[0] = "xdotool";
    argv[1] = a1;
    argv[2] = a2;
    argv[3] = a3;
    argv[4] = a4;
    argv[5] = a5;
    argv[6] = a6;
    argv[7] = NULL;
    ch_buf_init(&o);
    ch_buf_init(&e);
    rc = ch_proc_run_limited(argv, NULL, out ? out : &o, &e, TOOL_LIMIT);
    ch_buf_free(&o);
    ch_buf_free(&e);
    return rc;
}

static int import_window(const ch_screenio *s, const char *png)
{
    const char *argv[5];
    ch_buf o, e;
    int rc;
    argv[0] = "import";
    argv[1] = "-window";
    argv[2] = s->wid;
    argv[3] = png;
    argv[4] = NULL;
    ch_buf_init(&o);
    ch_buf_init(&e);
    /* never unbounded: `import` grabs the X server and once hung for 20 minutes */
    rc = ch_proc_run_limited(argv, NULL, &o, &e, TOOL_LIMIT);
    ch_buf_free(&o);
    ch_buf_free(&e);
    return rc;
}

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

/* ------------------------------------------------------------- pointer */

void ch_scr_attach(ch_screenio *s)
{
    ch_buf out;
    s->wid[0] = 0;
    s->cur_x = s->cur_y = 15;
    ch_buf_init(&out);
    if (ch_scr_xdo(&out, "search", "--name", "DingusPPC", NULL, NULL, NULL) == 0 && out.len) {
        /* the last line that says something */
        const char *p = (const char *)out.p;
        size_t end = out.len, start;
        while (end && (p[end - 1] == '\n' || p[end - 1] == ' ' || p[end - 1] == '\r'))
            end--;
        for (start = end; start && p[start - 1] != '\n'; start--) {
        }
        if (end - start > 0 && end - start < sizeof s->wid) {
            memcpy(s->wid, p + start, end - start);
            s->wid[end - start] = 0;
        }
    }
    ch_buf_free(&out);
    if (!s->wid[0])
        return;
    ch_scr_xdo(NULL, "windowactivate", "--sync", s->wid, NULL, NULL, NULL);
    ch_scr_xdo(NULL, "mousemove", "--window", s->wid, "15", "15", NULL);
    s->wait(s->user, 0.4);
}

static void pointer_to(ch_screenio *s, int x, int y)
{
    char a[16], b[16];
    snprintf(a, sizeof a, "%d", x);
    snprintf(b, sizeof b, "%d", y);
    ch_scr_xdo(NULL, "mousemove", "--window", s->wid, a, b, NULL);
}

static int toward(int from, int to, int step)
{
    int d = to - from;
    return from + (d > step ? step : d < -step ? -step : d);
}

/* small, hardly accelerated steps */
void ch_scr_step_to(ch_screenio *s, int hx, int hy, int step)
{
    int cx = s->cur_x, cy = s->cur_y;
    while (cx != hx || cy != hy) {
        cx = toward(cx, hx, step);
        cy = toward(cy, hy, step);
        pointer_to(s, cx, cy);
        usleep(20000);
    }
    s->cur_x = hx;
    s->cur_y = hy;
}

void ch_scr_move_to(ch_screenio *s, int tx, int ty, int step)
{
    int cx = s->cur_x, cy = s->cur_y;
    if (!s->wid[0])
        return;
    while (cx != tx || cy != ty) {
        cx = toward(cx, tx, step);
        cy = toward(cy, ty, step);
        pointer_to(s, cx, cy);
        usleep(15000);
    }
    s->cur_x = tx;
    s->cur_y = ty;
    s->wait(s->user, 0.15);
}

/* sweep to the far corner and back: the guest pointer clamps at the edges, which removes its offset */
void ch_scr_home(ch_screenio *s)
{
    if (!s->wid[0])
        return;
    ch_scr_step_to(s, SCREEN_W - 1, SCREEN_H - 1, 8);
    s->wait(s->user, 0.2);
    ch_scr_step_to(s, 0, 0, 8);
    s->wait(s->user, 0.3);
}

int ch_scr_grab(ch_screenio *s, ch_image *img)
{
    char path[PATHLEN];
    snprintf(path, sizeof path, "%s/_seek_grab.png", s->run_dir);
    memset(img, 0, sizeof *img);
    return import_window(s, path) == 0 ? load(path, img) : -1;
}

/* the guest cursor from three frames around a sideways nudge */
static int locate_cursor(ch_screenio *s, int radius, int *x, int *y)
{
    const int nudge = 6;
    int x0 = s->cur_x - radius, y0 = s->cur_y - radius, x1 = s->cur_x + radius, y1 = s->cur_y + radius;
    ch_image a, b, c;
    int rc, found = 0;
    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;
    x1 = x1 > SCREEN_W ? SCREEN_W : x1;
    y1 = y1 > SCREEN_H ? SCREEN_H : y1;
    memset(&b, 0, sizeof b);
    memset(&c, 0, sizeof c);
    rc = ch_scr_grab(s, &a);
    if (rc == 0) {
        ch_scr_step_to(s, s->cur_x + nudge, s->cur_y, nudge);
        s->wait(s->user, 0.25);
        rc = ch_scr_grab(s, &b);
        ch_scr_step_to(s, s->cur_x - nudge, s->cur_y, nudge); /* undo the nudge */
        s->wait(s->user, 0.25);
    }
    if (rc == 0 && ch_scr_grab(s, &c) == 0)
        found = ch_screen_cursor(&a, &b, &c, x0, y0, x1, y1, x, y);
    ch_image_free(&a);
    ch_image_free(&b);
    ch_image_free(&c);
    return found;
}

/* closed loop: the guest cursor drifts from the host pointer (mouse acceleration) */
int ch_scr_seek(ch_screenio *s, int tx, int ty)
{
    const int tol = 2;
    int i, lost = 0;
    if (!s->wid[0])
        return 0;
    ch_scr_move_to(s, tx, ty, 4);
    for (i = 0; i < 6; i++) {
        int px, py, ex, ey, hx, hy;
        if (!locate_cursor(s, NEAR, &px, &py)) {
            /* a busy host: the guest may lag far behind; wait, then search the whole screen */
            s->wait(s->user, 1.5 * s->pace);
            if (!locate_cursor(s, SCREEN_W, &px, &py)) {
                if (++lost > LOST_ROUNDS)
                    return 0;
                ch_scr_home(s);
                ch_scr_move_to(s, tx, ty, 4);
                continue;
            }
        }
        ex = tx - px;
        ey = ty - py;
        if (abs(ex) <= tol && abs(ey) <= tol)
            return 1;
        hx = s->cur_x + ex;
        hy = s->cur_y + ey;
        if (hx < 0 || hx >= SCREEN_W || hy < 0 || hy >= SCREEN_H) {
            ch_scr_home(s);
            ch_scr_move_to(s, tx, ty, 4);
            continue;
        }
        ch_scr_step_to(s, hx, hy, 2);
        s->wait(s->user, 0.2);
    }
    return 0;
}

/* a held press: a busy program misses a quick click */
void ch_scr_click(ch_screenio *s, int x, int y, double settle)
{
    ch_scr_seek(s, x, y);
    ch_scr_xdo(NULL, "mousedown", "1", NULL, NULL, NULL, NULL);
    s->wait(s->user, 0.3);
    ch_scr_xdo(NULL, "mouseup", "1", NULL, NULL, NULL, NULL);
    s->wait(s->user, settle);
}

/* ------------------------------------------------------------- pictures */

static void archive(const ch_screenio *s, const char *png)
{
    char ram[32], dest[PATHLEN];
    char *root = ch_path_join(s->repo, "screenshots");
    ch_shot_meta meta;
    snprintf(ram, sizeof ram, "%ld", s->ram_mb);
    meta.cpu = s->cpu;
    meta.ram_mb = ram;
    meta.verdict = NULL;
    ch_shot_archive(png, ch_basename(s->run_dir), s->machine, &meta, root, s->workspace, dest, sizeof dest);
    free(root);
}

/* The emulator's own frame: ask with F12 and wait until the file is whole. */
static int frame_from_emulator(const ch_screenio *s, const char *png)
{
    struct stat st;
    long long prev = -1;
    ch_image img;
    int i, rc = -1;
    unlink(s->bmp_path);
    ch_scr_xdo(NULL, "key", "F12", NULL, NULL, NULL, NULL);
    for (i = 0; i < 60; i++) {
        if (stat(s->bmp_path, &st) == 0) {
            if (st.st_size >= BMP_MIN && (long long)st.st_size == prev)
                break;
            prev = (long long)st.st_size;
        }
        usleep(50000);
    }
    if (load(s->bmp_path, &img) == 0) {
        ch_buf out;
        ch_buf_init(&out);
        ch_png_encode(&img, &out);
        rc = ch_write_file(png, out.p, out.len);
        ch_buf_free(&out);
    }
    ch_image_free(&img);
    return rc;
}

static int all_black(const ch_image *img)
{
    size_t i, n = (size_t)img->w * (size_t)img->h * 3;
    for (i = 0; i < n; i++)
        if (img->rgb[i])
            return 0;
    return 1;
}

const ch_shot *ch_scr_snapshot(ch_screenio *s, const char *name, int expect_change)
{
    char dir[PATHLEN], png[PATHLEN];
    ch_image img;
    ch_shot *shot;
    int captured = 0;
    snprintf(dir, sizeof dir, "%s/screenshots", s->run_dir);
    if (ch_mkdirs(dir) != 0 || snprintf(png, sizeof png, "%s/%s.png", dir, name) >= (int)sizeof png)
        return NULL;
    if (s->wid[0])
        captured = import_window(s, png) == 0 && ch_path_exists(png);
    if (!captured && frame_from_emulator(s, png) != 0) {
        s->say("no picture for snapshot %s: the emulator did not write %s", name, s->bmp_path);
        return NULL;
    }
    archive(s, png);
    if (load(png, &img) != 0) {
        s->say("cannot read %s", png);
        return NULL;
    }
    /* The window grab can be all black while the guest shows its picture (seen on the Beige G3 after a
     * program launch): then the emulator's own frame is the picture. */
    if (captured && all_black(&img)) {
        ch_image_free(&img);
        if (frame_from_emulator(s, png) == 0)
            s->say("snapshot %s: the window grab is black, took the emulator's frame", name);
        if (load(png, &img) != 0) {
            s->say("cannot read %s", png);
            return NULL;
        }
    }
    s->shots = (ch_shot *)ch_xrealloc(s->shots, (s->nshots + 1) * sizeof *s->shots);
    shot = &s->shots[s->nshots++];
    memset(shot, 0, sizeof *shot);
    snprintf(shot->path, sizeof shot->path, "%s", png);
    snprintf(shot->name, sizeof shot->name, "%s", name);
    ch_fb_analyze(&img, &shot->fb);
    ch_image_free(&img);
    shot->t = s->since_boot(s->user);
    shot->freeze = expect_change && s->nshots > 1 && strcmp(shot[-1].fb.sha16, shot->fb.sha16) == 0;
    return shot;
}

void ch_scr_close(ch_screenio *s)
{
    char path[PATHLEN];
    snprintf(path, sizeof path, "%s/_seek_grab.png", s->run_dir);
    if (ch_path_exists(path))
        archive(s, path);
}

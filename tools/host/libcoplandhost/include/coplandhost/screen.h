/*
 * screen.h — libcoplandhost: what the CST host reads from a picture of the guest screen (ADR-0009 Phase 4,
 * `cstd` slice 5). Port of analyze_framebuffer() and detect_framebuffer_freeze() of
 * tests/b2s_stress_env/copland_stress_env.py, of its locate_cursor() image arithmetic, and of
 * _find_template() of tests/b3_stress_suite/run_cst.py. Pure logic.
 */
#ifndef COPLANDHOST_SCREEN_H
#define COPLANDHOST_SCREEN_H

#include <coplandhost/image.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CH_FB_METRICS 6

typedef struct {
    const char *status;           /* DESKTOP_OK, SAD_MAC_HALT, BLACK_SCREEN_HALT, ... */
    char sha16[17];               /* of the RGB bytes: equal frames, equal text */
    double metric[CH_FB_METRICS]; /* rounded to 3 places, named by ch_fb_metric_names */
} ch_fb;

extern const char *const ch_fb_metric_names[CH_FB_METRICS];

/* img must have pixels. */
void ch_fb_analyze(const ch_image *img, ch_fb *out);

/* One captured picture of a run, as result.json lists it. */
typedef struct {
    char path[4096];
    char name[64];
    double t;    /* seconds since the boot words */
    int freeze;  /* a change was expected and the frame equals the one before */
    ch_fb fb;
} ch_shot;

/* The first place (top to bottom, left to right) where tmpl occurs exactly in frame, both reduced to
 * dark (luminance < 128) and light. Returns 1 with *x, *y, or 0. */
int ch_screen_find(const ch_image *frame, const ch_image *tmpl, int *x, int *y);

/* The guest cursor's hotspot from three frames of the same size: before a sideways nudge (a), after it
 * (b) and after undoing it (c), looking only inside [x0,x1) x [y0,y1). Returns 1 with *x, *y, or 0. */
int ch_screen_cursor(const ch_image *a, const ch_image *b, const ch_image *c, int x0, int y0, int x1, int y1,
                     int *x, int *y);

/* Places where the classic arrow cursor's tip may be, by its shape: rows of 1..8 dark pixels under the tip,
 * a light pixel after each, and a light outline above and to the left (tools/s755-reference/ppc/macpoint.py
 * and Copland._arrow_cands). Row by row. Returns the count and a malloc'd list in *xy (x, y pairs). */
size_t ch_screen_arrows(const ch_image *img, int **xy);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_SCREEN_H */

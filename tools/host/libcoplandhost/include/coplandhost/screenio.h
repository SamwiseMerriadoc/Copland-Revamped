/*
 * screenio.h — libcoplandhost: a host's eyes and hand on the emulator's window (ADR-0009 Phase 4, slice 5): captures with
 * ImageMagick `import` (else F12 and the emulator's frame.bmp), pointer and button with xdotool, the
 * pointer placed by what the screen shows, and the screenshot archive. Shared by cstd and cmprun. Port of
 * snapshot(), seek_pointer(), seek_click() and what they use in tests/b2s_stress_env/copland_stress_env.py.
 * The external programs are the Python harness's. POSIX only.
 */
#ifndef COPLANDHOST_SCREENIO_H
#define COPLANDHOST_SCREENIO_H

#include <coplandhost/buf.h>
#include <coplandhost/screen.h>

#include <coplandhost/image.h>

#include <stddef.h>

typedef struct {
    /* set by the caller */
    const char *run_dir, *repo, *workspace, *machine, *cpu;
    long ram_mb;
    double pace;                                 /* scales the waits between tries; 1 */
    const char *bmp_path;                        /* where the emulator writes its fallback frame */
    void (*wait)(void *user, double seconds);    /* wait while the serial line stays served */
    double (*since_boot)(void *user);
    void (*say)(const char *fmt, ...);
    void *user;
    /* state */
    char wid[32];                                /* the emulator's window, or "" */
    int cur_x, cur_y;                            /* the host pointer in it */
    ch_shot *shots;
    size_t nshots;
} ch_screenio;

/* After the desktop wait: finds the window, activates it and puts the pointer at (15, 15). */
void ch_scr_attach(ch_screenio *s);
/* Captures <run_dir>/screenshots/<name>.png, archives and analyses it. Returns the entry (valid until the
 * next capture), or NULL when no picture could be had. */
const ch_shot *ch_scr_snapshot(ch_screenio *s, const char *name, int expect_change);
/* Archives the last picture the pointer search took. */
void ch_scr_close(ch_screenio *s);

/* xdotool with up to 6 arguments (NULL ends them); out may be NULL. Returns its exit status. */
int ch_scr_xdo(ch_buf *out, const char *a1, const char *a2, const char *a3, const char *a4, const char *a5,
               const char *a6);
/* A picture of the window (also left in <run_dir>/_seek_grab.png). 0 or -1. */
int ch_scr_grab(ch_screenio *s, ch_image *img);
/* Moves the host pointer in steps of `step`, 20 ms apart. */
void ch_scr_step_to(ch_screenio *s, int hx, int hy, int step);
/* Moves in steps of `step`, 15 ms apart, then waits 0.15 s. Nothing without a window. */
void ch_scr_move_to(ch_screenio *s, int tx, int ty, int step);
/* Pins the guest pointer to the corners, which removes its offset; ends at (0, 0). */
void ch_scr_home(ch_screenio *s);
/* Closed-loop pointer placement. 1 when the guest cursor is within 2 pixels of the target. */
int ch_scr_seek(ch_screenio *s, int tx, int ty);
/* Seek, press for 0.3 s, then wait `settle` seconds. */
void ch_scr_click(ch_screenio *s, int x, int y, double settle);

#endif /* COPLANDHOST_SCREENIO_H */

/* ---------------------------------------------------------------------------------------------------
 * control_strip_clock.h: where the menu bar clock stands and when it is drawn again, with no Toolbox call
 * of its own, so that the host tests run it on a made-up screen.
 *
 * Every program has its menu bar in a layer of its own, of the same priority ('menu') as the clock's. The
 * layer made last stands in front: the clock is over the bar of an older program (the Finder) and under
 * the bar of a program started after the helper. The helper, which is background-only, has no menu list
 * to ask where the menus are. So it reads the screen, and brings its layer to the front when it places
 * the clock:
 *   - after each drawing it keeps a few pixels of its own text; while they are there the clock is intact;
 *   - when most of them are gone, a program's bar is over the clock. The clock then goes to the right end of the rightmost free stretch of the bar that is wide enough:
 *     left of the keyboard menu, Help and the application menu. With no such stretch it is hidden.
 *   - when another program comes to the front, the clock may be standing on that program's menus, which
 *     cannot be read through it. It is taken out, and placed again once the bar has been drawn.
 * The bar is read only where the clock is not: it is covered, or hidden.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_CONTROL_STRIP_CLOCK_H
#define COPLAND_CONTROL_STRIP_CLOCK_H

#include "control_strip_logic.h"

enum {
    kCsBarRows = 6,      /* rows of the bar that are looked at */
    kCsBarGap = 6,       /* free pixels on each side of the clock */
    kCsBarLeft = 120,    /* the clock never stands left of this */
    kCsBarCorner = 12,   /* the screen's rounded corner at the right end */
    kCsWitness = 24,     /* pixels of the clock's own text */
    kCsBarSettle = 2     /* looks left out after another program came to the front */
};

/* The colour of the screen's pixel (v, h), as any number that is equal for equal colours. */
typedef uint32_t (*CsPixel)(void *ctx, int v, int h);

typedef struct {
    int n;
    int16_t v[kCsWitness], h[kCsWitness];
    uint32_t colour[kCsWitness];
} CsWitness;

typedef struct {
    CsPixel pixel;
    /* moves the window there, shows it and brings it in front of every menu bar; also when it is shown */
    void (*show)(void *ctx, const CsRect *r);
    void (*hide)(void *ctx);
    void (*draw)(void *ctx, const CsRect *r, uint32_t bg); /* the text on the bar's colour */
    void (*erase)(void *ctx, const CsRect *r, uint32_t bg);
    void *ctx;
} CsClockOps;

typedef struct {
    int shown;
    CsRect rect;
    int pending; /* the right edge the last look found; acted on when the next one agrees */
    int settle;  /* looks still to leave out */
    uint32_t bg;
    CsWitness witness;
} CsBarClock;

/* The right edge the clock may have (need: its width), or 0 for no room. *bg: the bar's colour. */
static inline int cs_bar_room(const CsClockOps *o, const CsRect *screen, int mbar, int need, uint32_t *bg)
{
    int row[kCsBarRows], right = screen->right - kCsBarCorner, left = screen->left + kCsBarLeft, run = 0;
    uint32_t back[kCsBarRows];
    if (mbar < 16 || need <= 0 || right - left < need + 2 * kCsBarGap)
        return 0;
    for (int k = 0; k < kCsBarRows; k++) { /* the rows between the bar's top and bottom lines */
        int votes = 0;
        row[k] = screen->top + 3 + k * (mbar - 8) / (kCsBarRows - 1);
        back[k] = 0;
        for (int h = left; h < right; h += 8) { /* the bar's colour is the commonest one in a row */
            uint32_t c = o->pixel(o->ctx, row[k], h);
            if (!votes)
                back[k] = c;
            votes += c == back[k] ? 1 : -1;
        }
    }
    *bg = back[kCsBarRows / 2];
    for (int h = right - 1; h >= left; h--) {
        int free = 1;
        for (int k = 0; k < kCsBarRows && free; k++)
            free = o->pixel(o->ctx, row[k], h) == back[k];
        run = free ? run + 1 : 0;
        if (run == need + 2 * kCsBarGap)
            return h + run - kCsBarGap;
    }
    return 0;
}

/* Keeps pixels of the text just drawn in r: those that differ from the bar's colour. */
static inline void cs_witness_take(const CsClockOps *o, const CsRect *r, uint32_t bg, CsWitness *w)
{
    int count = 0, seen = 0;
    w->n = 0;
    for (int v = r->top; v < r->bottom; v++)
        for (int h = r->left; h < r->right; h++)
            count += o->pixel(o->ctx, v, h) != bg;
    for (int v = r->top; v < r->bottom && w->n < kCsWitness; v++)
        for (int h = r->left; h < r->right && w->n < kCsWitness; h++) {
            uint32_t c = o->pixel(o->ctx, v, h);
            if (c == bg)
                continue;
            /* spread evenly over the text */
            if (seen++ * (count < kCsWitness ? count : kCsWitness) >= w->n * count) {
                w->v[w->n] = (int16_t)v;
                w->h[w->n] = (int16_t)h;
                w->colour[w->n++] = c;
            }
        }
}

/* 1 while most of the pixels are still there: the pointer over the clock hides only a few of them. */
static inline int cs_witness_intact(const CsClockOps *o, const CsWitness *w)
{
    int same = 0;
    for (int i = 0; i < w->n; i++)
        same += o->pixel(o->ctx, w->v[i], w->h[i]) == w->colour[i];
    return 2 * same > w->n;
}

static inline void cs_bar_clock_draw(CsBarClock *c, const CsClockOps *o)
{
    o->draw(o->ctx, &c->rect, c->bg);
    cs_witness_take(o, &c->rect, c->bg, &c->witness);
}

/* One look, at least twice a second. text_width: of the widest time; changed: the time's text differs. */
static inline void cs_bar_clock_step(CsBarClock *c, const CsClockOps *o, const CsRect *screen, int mbar,
                                     int text_width, int changed)
{
    CsRect r;
    int right;
    uint32_t bg = 0;
    if (c->shown && cs_witness_intact(o, &c->witness)) {
        if (changed)
            cs_bar_clock_draw(c, o);
        c->pending = -1;
        return;
    }
    if (c->settle) { /* the program that came to the front is still drawing its bar */
        c->settle--;
        return;
    }
    right = cs_bar_room(o, screen, mbar, text_width + 2 * kCsClockPad, &bg);
    if (right != c->pending) { /* the bar may be only half drawn: look once more before drawing on it */
        c->pending = right;
        return;
    }
    if (!right || !cs_clock_rect(screen, mbar, text_width, right, &r)) {
        if (c->shown)
            o->hide(o->ctx);
        c->shown = 0;
        return;
    }
    if (c->shown && (r.left != c->rect.left || r.right != c->rect.right)) {
        o->hide(o->ctx); /* a shown window that moves would take its old pixels along */
        c->shown = 0;
    }
    c->rect = r;
    c->bg = bg;
    o->show(o->ctx, &c->rect); /* also in the same place: a newer menu bar may be over it */
    c->shown = 1;
    cs_bar_clock_draw(c, o);
}

/* Takes the clock out of the bar (turned off, or its width changes). */
static inline void cs_bar_clock_remove(CsBarClock *c, const CsClockOps *o)
{
    if (!c->shown)
        return;
    if (cs_witness_intact(o, &c->witness))
        o->erase(o->ctx, &c->rect, c->bg); /* nobody else draws the bar under the window again */
    o->hide(o->ctx);
    c->shown = 0;
}

/* Another program came to the front. */
static inline void cs_bar_clock_front_changed(CsBarClock *c, const CsClockOps *o)
{
    cs_bar_clock_remove(c, o);
    c->pending = -1;
    c->settle = kCsBarSettle;
}

#endif /* COPLAND_CONTROL_STRIP_CLOCK_H */

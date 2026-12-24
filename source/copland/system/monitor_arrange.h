/* ---------------------------------------------------------------------------------------------------
 * monitor_arrange.h: the arrangement of two or more monitors, without any drawing (the "Arrange" page of
 * "Sounds & Monitors"). Plain C99, no Toolbox types: the PowerPC panel and the host test share it.
 *
 * Monitors are rectangles in screen dots. A good arrangement: the main monitor (the one with the menu bar)
 * has its top left corner at (0,0); no two overlap; all hang together through shared edges.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_MONITOR_ARRANGE_H
#define COPLAND_MONITOR_ARRANGE_H

#include <stdint.h>

#ifndef MA_FN
#define MA_FN static inline
#endif

enum { kMaMost = 6, kMaBarHeight = 5 };

typedef struct {
    int32_t left, top, right, bottom;
} MaRect;

typedef struct {
    int count, main;
    MaRect r[kMaMost];
} MaLayout;

/* Field by field: the panel has no memcpy. */
MA_FN void ma_copy(MaLayout *to, const MaLayout *from)
{
    int i;

    to->count = from->count, to->main = from->main;
    for (i = 0; i < kMaMost; i++) {
        to->r[i].left = from->r[i].left, to->r[i].top = from->r[i].top;
        to->r[i].right = from->r[i].right, to->r[i].bottom = from->r[i].bottom;
    }
}

MA_FN int ma_overlap(const MaRect *a, const MaRect *b)
{
    return a->left < b->right && b->left < a->right && a->top < b->bottom && b->top < a->bottom;
}

/* 1 if the two share a piece of an edge (a corner alone does not count: the pointer could not cross). */
MA_FN int ma_touch(const MaRect *a, const MaRect *b)
{
    int beside = (a->right == b->left || b->right == a->left) && a->top < b->bottom && b->top < a->bottom;
    int above = (a->bottom == b->top || b->bottom == a->top) && a->left < b->right && b->left < a->right;
    return beside || above;
}

MA_FN void ma_move(MaRect *r, int32_t dx, int32_t dy)
{
    r->left += dx, r->right += dx, r->top += dy, r->bottom += dy;
}

MA_FN int32_t ma_clamp(int32_t v, int32_t low, int32_t high)
{
    return v < low ? low : v > high ? high : v;
}

MA_FN int ma_valid(const MaLayout *l)
{
    unsigned seen;
    int i, j, pass;

    if (l->count < 1 || l->count > kMaMost || l->main < 0 || l->main >= l->count || l->r[l->main].left != 0 ||
        l->r[l->main].top != 0)
        return 0;
    for (i = 0; i < l->count; i++)
        for (j = i + 1; j < l->count; j++)
            if (ma_overlap(&l->r[i], &l->r[j]))
                return 0;
    seen = 1u << l->main;
    for (pass = 0; pass < l->count; pass++)
        for (i = 0; i < l->count; i++)
            for (j = 0; j < l->count; j++)
                if ((seen >> i & 1u) && ma_touch(&l->r[i], &l->r[j]))
                    seen |= 1u << j;
    return seen == (1u << l->count) - 1u;
}

/* The place nearest to where r[who] is now that touches a monitor of `set` and overlaps none of them.
 * Returns the squared distance to it and fills *out. There is always one: right of the rightmost. */
MA_FN int64_t ma_nearest(const MaLayout *l, unsigned set, int who, MaRect *out)
{
    const MaRect *r = &l->r[who];
    int32_t w = r->right - r->left, h = r->bottom - r->top;
    int64_t best = -1;
    int s, side, t;

    for (s = 0; s < l->count; s++) {
        const MaRect *a = &l->r[s];
        if (!(set >> s & 1u))
            continue;
        for (side = 0; side < 4; side++) {
            /* along the edge: where it is now, or flush with an edge of any monitor of the set */
            for (t = -1; t < 2 * l->count; t++) {
                MaRect c;
                int32_t x, y, low, high, want;
                int k, clash = 0;
                int64_t dx, dy, d;

                if (t >= 0 && !(set >> (t / 2) & 1u))
                    continue;
                if (side < 2) { /* left of a, right of a */
                    x = side == 0 ? a->left - w : a->right;
                    low = a->top - h + 1, high = a->bottom - 1;
                    want = t < 0 ? r->top : t % 2 ? l->r[t / 2].bottom : l->r[t / 2].top - h;
                    y = ma_clamp(want, low, high);
                } else { /* above a, below a */
                    y = side == 2 ? a->top - h : a->bottom;
                    low = a->left - w + 1, high = a->right - 1;
                    want = t < 0 ? r->left : t % 2 ? l->r[t / 2].right : l->r[t / 2].left - w;
                    x = ma_clamp(want, low, high);
                }
                c.left = x, c.top = y, c.right = x + w, c.bottom = y + h;
                for (k = 0; k < l->count; k++)
                    if ((set >> k & 1u) && ma_overlap(&c, &l->r[k]))
                        clash = 1;
                if (clash)
                    continue;
                dx = (int64_t)x - r->left, dy = (int64_t)y - r->top;
                d = dx * dx + dy * dy;
                if (best < 0 || d < best)
                    best = d, *out = c;
            }
        }
    }
    return best;
}

/* The menu bar goes to monitor `main`: that one moves to (0,0), the others with it. */
MA_FN void ma_set_main(MaLayout *l, int main)
{
    int32_t dx = -l->r[main].left, dy = -l->r[main].top;
    int i;

    for (i = 0; i < l->count; i++)
        ma_move(&l->r[i], dx, dy);
    l->main = main;
}

/* After monitor `moved` was let go anywhere: the others are pulled together first (nearest first, starting
 * with the main one, or with another if the main one was moved), then the moved one is set beside them. */
MA_FN void ma_settle(MaLayout *l, int moved)
{
    int first = l->main, i;
    unsigned set, all = (1u << l->count) - 1u, others;

    if (l->count < 2)
        return;
    if (first == moved)
        first = moved == 0 ? 1 : 0;
    set = 1u << first;
    others = all & ~(1u << moved);
    while (set != others) {
        int64_t best = -1;
        int who = -1;
        MaRect at = l->r[first], c = l->r[first];

        for (i = 0; i < l->count; i++) {
            int64_t d;
            if (!(others >> i & 1u) || (set >> i & 1u))
                continue;
            d = ma_nearest(l, set, i, &c);
            if (who < 0 || d < best)
                best = d, who = i, at = c;
        }
        l->r[who] = at;
        set |= 1u << who;
    }
    {
        MaRect c = l->r[moved];
        (void)ma_nearest(l, set, moved, &c);
        l->r[moved] = c;
    }
    ma_set_main(l, l->main);
}

/* ---- the miniatures ---- */
typedef struct {
    int32_t scale;             /* screen dots per dot of the picture */
    int32_t dx, dy;            /* picture = screen / scale + (dx, dy) */
} MaView;

/* Fit the arrangement into box, centred, never larger than 1:8. Room is left to drag around it. */
MA_FN MaView ma_view(const MaLayout *l, const MaRect *box)
{
    MaRect u = l->r[0];
    MaView v;
    int32_t bw = box->right - box->left, bh = box->bottom - box->top, sx, sy;
    int i;

    for (i = 1; i < l->count; i++) {
        const MaRect *r = &l->r[i];
        u.left = r->left < u.left ? r->left : u.left, u.top = r->top < u.top ? r->top : u.top;
        u.right = r->right > u.right ? r->right : u.right, u.bottom = r->bottom > u.bottom ? r->bottom : u.bottom;
    }
    sx = (u.right - u.left + bw - 1) / bw * 5 / 4 + 1;
    sy = (u.bottom - u.top + bh - 1) / bh * 5 / 4 + 1;
    v.scale = sx > sy ? sx : sy;
    if (v.scale < 8)
        v.scale = 8;
    v.dx = box->left + (bw - (u.right - u.left) / v.scale) / 2 - u.left / v.scale;
    v.dy = box->top + (bh - (u.bottom - u.top) / v.scale) / 2 - u.top / v.scale;
    return v;
}

MA_FN MaRect ma_mini(const MaView *v, const MaRect *r)
{
    MaRect m;
    m.left = r->left / v->scale + v->dx, m.top = r->top / v->scale + v->dy;
    m.right = r->right / v->scale + v->dx, m.bottom = r->bottom / v->scale + v->dy;
    return m;
}

/* The monitor under a point of the picture, or -1. *bar: the point is on the miniature menu bar. */
MA_FN int ma_hit(const MaLayout *l, const MaView *v, int32_t x, int32_t y, int *bar)
{
    int i;

    *bar = 0;
    for (i = 0; i < l->count; i++) {
        MaRect m = ma_mini(v, &l->r[i]);
        if (x >= m.left && x < m.right && y >= m.top && y < m.bottom) {
            *bar = i == l->main && y < m.top + kMaBarHeight;
            return i;
        }
    }
    return -1;
}

/* A miniature dragged by (dx, dy) dots of the picture and let go. */
MA_FN void ma_drag(MaLayout *l, const MaView *v, int who, int32_t dx, int32_t dy)
{
    if (who < 0 || who >= l->count || (dx == 0 && dy == 0))
        return;
    ma_move(&l->r[who], dx * v->scale, dy * v->scale);
    ma_settle(l, who);
}

/* ---- making it real ---- */
/* The calls the panel gives: each returns 0 when it worked. set_main puts the menu bar on a monitor (the
 * system then shifts every monitor so that this one is at (0,0)); move_to places one that is not the main one. */
typedef struct {
    int (*begin)(void *ctx);
    int (*set_main)(void *ctx, int who);
    int (*move_to)(void *ctx, int who, int32_t left, int32_t top);
    int (*end)(void *ctx);
    int (*save)(void *ctx);
} MaCalls;

/* The panel defines these as direct calls before including this file: its build turns a function's address in
 * data into a CFM routine vector, which C cannot call. */
#ifndef MA_BEGIN
#define MA_BEGIN(c, ctx) (c)->begin(ctx)
#define MA_SET_MAIN(c, ctx, who) (c)->set_main(ctx, who)
#define MA_MOVE_TO(c, ctx, who, left, top) (c)->move_to(ctx, who, left, top)
#define MA_END(c, ctx) (c)->end(ctx)
#define MA_SAVE(c, ctx) (c)->save(ctx)
#endif

enum { kMaDone = 0, kMaUndone, kMaUndoFailed, kMaNotSaved, kMaRefused };

/* The calls that lead from *now to *want; stops at the first that fails. *at is what has been done. */
MA_FN int ma_steps(const MaCalls *c, void *ctx, MaLayout *at, const MaLayout *want)
{
    int i;

    (void)c;   /* unused where the calls are direct */
    (void)ctx;
    if (at->main != want->main) {
        if (MA_SET_MAIN(c, ctx, want->main))
            return 1;
        ma_set_main(at, want->main);
    }
    for (i = 0; i < want->count; i++) {
        if (i == want->main || (at->r[i].left == want->r[i].left && at->r[i].top == want->r[i].top))
            continue;
        if (MA_MOVE_TO(c, ctx, i, want->r[i].left, want->r[i].top))
            return 1;
        ma_move(&at->r[i], want->r[i].left - at->r[i].left, want->r[i].top - at->r[i].top);
    }
    return 0;
}

/* Change the arrangement from *now to *want between one begin and one end, and keep it. If a call fails, the
 * old arrangement is put back. */
MA_FN int ma_apply(const MaCalls *c, void *ctx, const MaLayout *now, const MaLayout *want)
{
    MaLayout at;
    int failed, undo_failed = 0;

    (void)c;   /* unused where the calls are direct */
    (void)ctx;

    ma_copy(&at, now);
    if (now->count != want->count || !ma_valid(want))
        return kMaRefused;
    if (MA_BEGIN(c, ctx))
        return kMaRefused;
    failed = ma_steps(c, ctx, &at, want);
    if (failed)
        undo_failed = ma_steps(c, ctx, &at, now);
    if (MA_END(c, ctx) && !failed) {
        /* the change is made but not closed: put the old one back in a new pair */
        failed = 1;
        undo_failed = 1;
        if (!MA_BEGIN(c, ctx)) { /* once begun it is ended, whether the steps work or not */
            undo_failed = ma_steps(c, ctx, &at, now);
            if (MA_END(c, ctx))
                undo_failed = 1;
        }
    }
    if (failed)
        return undo_failed ? kMaUndoFailed : kMaUndone;
    return MA_SAVE(c, ctx) ? kMaNotSaved : kMaDone;
}

#endif

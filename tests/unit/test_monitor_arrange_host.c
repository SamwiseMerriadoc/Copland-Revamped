/* test_monitor_arrange_host.c: the arrangement logic of "Sounds & Monitors" (monitor_arrange.h). Asset-free. */
#include <stdio.h>
#include <string.h>

#include "../../source/copland/system/monitor_arrange.h"

static int checks, failures;

#define CHECK(c, what)                                                                                          \
    do {                                                                                                        \
        checks++;                                                                                               \
        if (!(c)) {                                                                                             \
            failures++;                                                                                         \
            printf("FAIL %s (line %d)\n", what, __LINE__);                                                      \
        }                                                                                                       \
    } while (0)

static MaRect rect(int32_t left, int32_t top, int32_t w, int32_t h)
{
    MaRect r;
    r.left = left, r.top = top, r.right = left + w, r.bottom = top + h;
    return r;
}

static MaLayout two(void)
{
    MaLayout l;
    memset(&l, 0, sizeof l);
    l.count = 2;
    l.r[0] = rect(0, 0, 640, 480);
    l.r[1] = rect(640, 0, 832, 624);
    return l;
}

/* a system that keeps its own arrangement; call number `fail` (from 1) fails */
typedef struct {
    MaLayout sys;
    int calls, fail, fail_from, fail_too, begins, ends, end_calls, saved;
} Fake;

static int bad(Fake *f)
{
    f->calls++;
    return f->calls == f->fail || f->calls == f->fail_too || (f->fail_from && f->calls >= f->fail_from);
}
static int f_begin(void *c) { Fake *f = c; if (bad(f)) return 1; f->begins++; return 0; }
static int f_end(void *c) { Fake *f = c; f->end_calls++; if (bad(f)) return 1; f->ends++; return 0; }
static int f_save(void *c) { Fake *f = c; if (bad(f)) return 1; f->saved++; return 0; }
static int f_main(void *c, int who) { Fake *f = c; if (bad(f)) return 1; ma_set_main(&f->sys, who); return 0; }
static int f_move(void *c, int who, int32_t x, int32_t y)
{
    Fake *f = c;
    if (bad(f) || who == f->sys.main)
        return 1;
    ma_move(&f->sys.r[who], x - f->sys.r[who].left, y - f->sys.r[who].top);
    return 0;
}
static const MaCalls calls = { f_begin, f_main, f_move, f_end, f_save };

static int same(const MaLayout *a, const MaLayout *b)
{
    return a->main == b->main && memcmp(a->r, b->r, (size_t)a->count * sizeof a->r[0]) == 0;
}

static void test_valid(void)
{
    MaLayout l = two();
    CHECK(ma_valid(&l), "side by side");
    l.r[1] = rect(641, 0, 832, 624);
    CHECK(!ma_valid(&l), "gap");
    l.r[1] = rect(639, 0, 832, 624);
    CHECK(!ma_valid(&l), "overlap");
    l.r[1] = rect(640, 480, 832, 624);
    CHECK(!ma_valid(&l), "corner only");
    l = two();
    l.main = 1;
    CHECK(!ma_valid(&l), "main not at the origin");
}

static void test_settle(void)
{
    static const int32_t drop[][2] = { { 3000, 0 },    { -3000, 10 }, { 100, 100 }, { 0, -2000 }, { 50, 2000 },
                                       { 640, 480 },   { -832, -624 }, { 1, 1 },    { 9999, 9999 } };
    MaLayout l, m;
    int i, moved, n;

    l = two();
    l.r[1] = rect(700, 30, 832, 624);
    ma_settle(&l, 1);
    CHECK(ma_valid(&l) && l.r[1].left == 640 && l.r[1].top == 30, "a gap is closed, the height kept");
    l = two();
    l.r[1] = rect(-900, 100, 832, 624);
    ma_settle(&l, 1);
    CHECK(ma_valid(&l) && l.r[1].right == 0 && l.r[1].top == 100, "to the left of the main one");
    l = two();
    l.r[0] = rect(2000, 0, 640, 480); /* the main one is moved */
    ma_settle(&l, 0);
    CHECK(ma_valid(&l) && l.r[0].left == 0 && l.r[1].left == -832, "main dragged past the other");

    for (n = 2; n <= kMaMost; n++)
        for (i = 0; i < (int)(sizeof drop / sizeof drop[0]); i++)
            for (moved = 0; moved < n; moved++) {
                int k;
                memset(&m, 0, sizeof m);
                m.count = n;
                for (k = 0; k < n; k++)
                    m.r[k] = rect(k * 640, 0, 640, k % 2 ? 624 : 480);
                m.r[moved] = rect(drop[i][0], drop[i][1], 640, k % 2 ? 624 : 480);
                ma_settle(&m, moved);
                CHECK(ma_valid(&m), "any drop settles");
            }
}

static void test_picture(void)
{
    MaRect box = { 100, 20, 412, 180 };
    MaLayout l = two();
    MaView v = ma_view(&l, &box);
    MaRect a = ma_mini(&v, &l.r[0]), b = ma_mini(&v, &l.r[1]);
    int bar;

    CHECK(v.scale >= 8 && a.left >= box.left && b.right <= box.right && a.top >= box.top && b.bottom <= box.bottom,
          "the miniatures fit");
    CHECK(a.right == b.left, "they touch in the picture");
    CHECK(ma_hit(&l, &v, a.left + 2, a.top + 1, &bar) == 0 && bar, "menu bar");
    CHECK(ma_hit(&l, &v, a.left + 2, a.top + 20, &bar) == 0 && !bar, "first monitor");
    CHECK(ma_hit(&l, &v, b.left + 2, b.top + 1, &bar) == 1 && !bar, "no bar on the second");
    CHECK(ma_hit(&l, &v, box.left, box.top, &bar) == -1, "outside");
    ma_drag(&l, &v, 1, -200, 0);
    CHECK(ma_valid(&l) && l.r[1].right == 0, "dragged across");
    ma_set_main(&l, 1);
    CHECK(ma_valid(&l) && l.r[0].left == 832, "the menu bar moves");
}

static void test_apply(void)
{
    MaLayout now = two(), want = two();
    Fake f;
    int k, r;

    want.r[1] = rect(-832, 0, 832, 624);
    ma_set_main(&want, 1);
    memset(&f, 0, sizeof f);
    f.sys = now;
    CHECK(ma_apply(&calls, &f, &now, &want) == kMaDone && same(&f.sys, &want) && f.saved == 1 && f.begins == f.ends,
          "applied and saved");
    for (k = 1; k <= 8; k++) {
        memset(&f, 0, sizeof f);
        f.sys = now;
        f.fail = k;
        r = ma_apply(&calls, &f, &now, &want);
        if (r == kMaDone)
            CHECK(same(&f.sys, &want), "nothing failed");
        else if (r == kMaNotSaved)
            CHECK(same(&f.sys, &want), "only the record failed");
        else if (r == kMaRefused)
            CHECK(same(&f.sys, &now) && f.begins == 0, "nothing begun");
        else
            CHECK(r == kMaUndone && same(&f.sys, &now) && !f.saved, "put back");
    }
    memset(&f, 0, sizeof f);
    f.sys = now;
    f.fail_from = 3; /* the second change and everything after it */
    CHECK(ma_apply(&calls, &f, &now, &want) == kMaUndoFailed && !f.saved, "undo failed too");
    /* the end fails and then a step of the way back: the second change is ended all the same */
    memset(&f, 0, sizeof f);
    f.sys = now;
    (void)ma_apply(&calls, &f, &now, &want);
    k = f.calls - 1; /* the call before "save" is the end */
    memset(&f, 0, sizeof f);
    f.sys = now;
    f.fail = k;
    f.fail_too = k + 2; /* begin again works, the first step back does not */
    CHECK(ma_apply(&calls, &f, &now, &want) == kMaUndoFailed && f.begins == 2 && f.end_calls == 2,
          "no change is left open");
    want.r[1] = rect(5000, 0, 640, 480);
    memset(&f, 0, sizeof f);
    CHECK(ma_apply(&calls, &f, &now, &want) == kMaRefused && f.calls == 0, "a bad arrangement is not applied");
}

int main(void)
{
    test_valid();
    test_settle();
    test_picture();
    test_apply();
    printf("monitor arrangement: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

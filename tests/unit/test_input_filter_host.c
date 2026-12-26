/*
 * Host test of what the InputDevices library does to the input records
 * (source/copland/system/input_filter_logic.h), of the input settings and of their preferences text.
 * Asset-free.
 */
#ifdef _MSC_VER
#pragma warning(disable : 4127) /* constant CHECK()s are meant */
#endif
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* FixMath's FixMul and FixDiv: rounded to the nearest. */
static int32_t fix_mul(int32_t a, int32_t b)
{
    int64_t p = (int64_t)a * (int64_t)b;
    return (int32_t)((p + (p < 0 ? -0x8000 : 0x8000)) / 0x10000);
}

static int32_t fix_div(int32_t a, int32_t b)
{
    int64_t n = (int64_t)a * 0x10000;
    int64_t half = (b < 0 ? -(int64_t)b : (int64_t)b) / 2;
    return (int32_t)((n + (n < 0 ? -half : half)) / b);
}

#define IF_FIXMUL(a, b) fix_mul(a, b)
#define IF_FIXDIV(a, b) fix_div(a, b)
#include "../../source/copland/system/input_filter_logic.h"
#include "../../source/copland/system/input_prefs.h"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static IfShared gS;
static IfConn gC, gC2;
static uint32_t gNow;

static void reset(void)
{
    if_shared_reset(&gS);
    if_conn_reset(&gC);
    if_conn_reset(&gC2);
    gNow = 1000;
}

static IfTime now(void)
{
    IfTime t;
    t.hi = 0;
    t.lo = gNow * 100u;
    t.ticks = gNow;
    return t;
}

static int key_on(IfConn *c, uint32_t code, uint32_t state)
{
    uint32_t w[8] = {0};
    IfTime t = now();
    w[0] = kIfKeyBytes;
    w[1] = t.hi;
    w[2] = t.lo;
    w[3] = kIfKey;
    ((uint8_t *)w)[16] = (uint8_t)code;
    ((uint8_t *)w)[17] = (uint8_t)state;
    if_settle(&gS, c, &t);
    return if_feed(&gS, c, w, &t);
}

static int key(uint32_t code, uint32_t state)
{
    return key_on(&gC, code, state);
}

static void tick(uint32_t ticks)
{
    uint32_t i;
    for (i = 0; i < ticks; i++) {
        IfTime t;
        gNow++;
        t = now();
        if_settle(&gS, &gC, &t);
        if_poll(&gS, &gC, &t);
    }
}

/* What is queued, as text: "d61" a key down of 0x61, "u38" up, "r00" repeat, "B1"/"B0" button,
 * "M(x,y)" motion in whole pixels times 256. Empties the queue. */
static const char *out_of(IfConn *c)
{
    static char text[1024];
    uint32_t buf[8], rest, n;
    int at = 0;
    text[0] = 0;
    while ((n = if_take(c, buf, kIfMotionBytes, &rest)) != 0) {
        uint32_t i, off = 0;
        for (i = 0; i < n; i++) {
            const uint32_t *w = buf + off / 4u;
            const uint8_t *b = (const uint8_t *)w;
            if (w[3] == kIfKey)
                at += snprintf(text + at, sizeof text - (size_t)at, "%c%02X ", "udr"[b[17]], b[16]);
            else if (w[3] == kIfButton)
                at += snprintf(text + at, sizeof text - (size_t)at, "B%d ", b[16]);
            else
                at += snprintf(text + at, sizeof text - (size_t)at, "M(%d,%d) ", (int)(int32_t)w[4] / 256,
                               (int)(int32_t)w[5] / 256);
            off += w[0];
        }
    }
    return text;
}

static const char *out(void)
{
    return out_of(&gC);
}

#define OUT(want) do { const char *got = out(); gChecks++; if (strcmp(got, want) != 0) { gFailures++; \
    printf("FAIL line %d: got \"%s\", want \"%s\"\n", __LINE__, got, want); } } while (0)

/* D11E4's ADB mouse curve, written out from the plug-in: g = 1 below 4 pixels, else 2 - 4/m. */
static void d11e4_curve(int rx, int ry, int32_t *dx, int32_t *dy)
{
    int32_t x = rx * 0x10000, y = ry * 0x10000;
    int32_t ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    int32_t m = ay < ax ? ax + fix_div(ay, 0x20000) : ay + fix_div(ax, 0x20000);
    int32_t g = m < 0x40000 ? 0x10000 : 0x20000 - fix_div(0x40000, m);
    *dx = fix_mul(x, g);
    *dy = fix_mul(y, g);
}

static void test_curve(void)
{
    InputSettings s;
    int rx, ry, stop, differ = 0;
    is_defaults(&s);
    for (rx = -64; rx <= 63; rx++)
        for (ry = -64; ry <= 63; ry++) {
            int32_t x = rx * 0x10000, y = ry * 0x10000, wx, wy;
            d11e4_curve(rx, ry, &wx, &wy);
            if_curve(&s, &x, &y);
            differ += x != wx || y != wy;
        }
    CHECK(differ == 0);
    for (stop = 0; stop < kIpTrackStops; stop++) {
        int32_t before = 0, bad = 0;
        ip_set_track(&s, stop);
        CHECK(ip_track_stop(&s) == stop);
        for (rx = 0; rx <= 400; rx++) { /* monotonic, no overflow */
            int32_t x = rx * 0x10000, y = 0;
            if_curve(&s, &x, &y);
            bad += x < before || y != 0;
            before = x;
        }
        CHECK(bad == 0);
    }
    ip_set_track(&s, 0); /* half speed keeps halves of pixels */
    {
        int32_t x = 0x10000, y = -0x10000;
        if_curve(&s, &x, &y);
        CHECK(x == 0x8000 && y == -0x8000);
    }
    ip_set_track(&s, kIpTrackDefault);
    CHECK(s.baseGain == 0x10000 && s.maxGain == 0x20000 && s.threshold == 0x40000);
    reset();
    { /* a motion record goes through the curve, a button and an absolute one do not */
        uint32_t w[8] = {kIfMotionBytes, 1, 2, kIfMotion, 8u * 0x10000u, 0};
        uint32_t got[8];
        IfTime t = now();
        (void)if_feed(&gS, &gC, w, &t);
        CHECK(if_take(&gC, got, 100, 0) == 1 && got[0] == 24 && got[1] == 1 && got[2] == 2);
        CHECK((int32_t)got[4] == 12 * 0x10000 && got[5] == 0);
        w[3] = kIfMotionAbsolute;
        (void)if_feed(&gS, &gC, w, &t);
        CHECK(if_take(&gC, got, 100, 0) == 1 && got[4] == 8u * 0x10000u);
    }
}

static void test_repeat(void)
{
    uint32_t due = 0;
    reset();
    CHECK(!if_next_deadline(&gC, &due));
    key(0x00, 1);
    OUT("d00 ");
    CHECK(if_next_deadline(&gC, &due) && due == gNow + 30);
    tick(29);
    OUT("");
    tick(1);
    OUT("r00 ");
    tick(3);
    OUT("");
    tick(1);
    OUT("r00 ");
    key(0x0B, 1); /* the last key down wins */
    OUT("d0B ");
    key(0x00, 0); /* releasing the earlier one does not stop it */
    OUT("u00 ");
    tick(30);
    OUT("r0B ");
    key(0x0B, 0);
    OUT("u0B ");
    CHECK(!if_next_deadline(&gC, &due));
    tick(100);
    OUT("");
    key(kIfShift, 1); /* modifiers, Caps Lock and Clear never repeat */
    key(kIfCapsLock, 1);
    key(kIfClear, 1);
    tick(100);
    OUT("d38 d39 d47 ");
    key(0x00, 1); /* a late call makes one repeat, not a burst */
    (void)out();
    gNow += 1000;
    tick(1);
    OUT("r00 ");
    reset();
    gNow = 0xFFFFFFF0u; /* across the wrap of the tick count */
    key(0x00, 1);
    (void)out();
    tick(29);
    OUT("");
    tick(1);
    OUT("r00 ");
    reset();
    gS.set.repeatDelay = 0;
    key(0x00, 1);
    CHECK(!if_next_deadline(&gC, &due));
    reset();
    gS.set.repeatRate = 0;
    key(0x00, 1);
    CHECK(!if_next_deadline(&gC, &due));
    reset();
    key(0x00, 1);
    gS.set.repeatDelay = 0; /* switched off while the key is down */
    (void)out();
    tick(60);
    OUT("");
}

static void test_sticky(void)
{
    reset();
    gS.set.repeatDelay = 0;
    gS.set.stickyOn = 1;
    key(kIfShift, 1);
    key(kIfShift, 0); /* alone: latched */
    OUT("d38 ");
    key(0x00, 1);
    key(0x00, 0);
    OUT("d00 u00 u38 ");
    key(0x00, 1);
    key(0x00, 0);
    OUT("d00 u00 ");
    key(kIfShift, 1); /* twice: locked */
    key(kIfShift, 0);
    key(kIfShift, 1);
    key(kIfShift, 0);
    OUT("d38 ");
    key(0x00, 1);
    key(0x00, 0);
    OUT("d00 u00 ");
    key(kIfShift, 1); /* a third press unlocks */
    OUT("");
    key(kIfShift, 0);
    OUT("u38 ");
    key(kIfShift, 1); /* held with a key: nothing changes */
    key(0x00, 1);
    key(0x00, 0);
    key(kIfShift, 0);
    OUT("d38 d00 u00 u38 ");
    key(kIfShift, 1); /* two modifiers latch, both come up after the key */
    key(kIfShift, 0);
    key(kIfCommand, 1);
    key(kIfCommand, 0);
    OUT("d38 d37 ");
    key_on(&gC2, 0x00, 1); /* typed on a second keyboard */
    key_on(&gC2, 0x00, 0);
    CHECK(strcmp(out_of(&gC2), "d00 u00 u37 u38 ") == 0);
    key(kIfOption, 1);
    key(kIfOption, 0);
    (void)out();
    gS.set.stickyOn = 0; /* switched off: what is held comes up */
    {
        IfTime t = now();
        if_settle(&gS, &gC, &t);
    }
    OUT("u3A ");
    key(kIfShift, 1);
    key(kIfShift, 0);
    OUT("d38 u38 ");
}

static void test_slow(void)
{
    uint32_t due = 0;
    reset();
    gS.set.slowOn = 1;
    gS.set.repeatDelay = 0;
    key(0x00, 1);
    OUT("");
    CHECK(if_next_deadline(&gC, &due) && due == gNow + 30);
    tick(10);
    key(0x00, 0); /* let go too soon */
    OUT("");
    tick(60);
    OUT("");
    key(0x00, 1);
    tick(29);
    OUT("");
    tick(1);
    OUT("d00 ");
    key(0x00, 0);
    OUT("u00 ");
    key(kIfShift, 1); /* modifiers too */
    OUT("");
    tick(30);
    OUT("d38 ");
    key(kIfShift, 0);
    OUT("u38 ");
    gS.set.repeatDelay = 30; /* the repeat counts from the acceptance */
    key(0x00, 1);
    tick(30);
    OUT("d00 ");
    tick(30);
    OUT("r00 ");
    {
        int i;
        reset();
        gS.set.slowOn = 1;
        for (i = 0; i < kIfSlowKeys; i++)
            key((uint32_t)i, 1);
        OUT("");
        key(20, 1); /* more than can be held back go through */
        OUT("d14 ");
    }
}

static void test_mouse_keys(void)
{
    static const struct {
        uint32_t code;
        int x, y;
    } dirs[8] = {{0x53, -1, 1}, {0x54, 0, 1}, {0x55, 1, 1}, {0x56, -1, 0},
                 {0x58, 1, 0},  {0x59, -1, -1}, {0x5B, 0, -1}, {0x5C, 1, -1}};
    char want[64];
    int i;
    uint32_t due = 0;

    for (i = 0; i < 8; i++) {
        int32_t step = (int32_t)(300u * (4u * 65536u) / 60u / 8u);
        reset();
        gS.set.mouseKeysOn = 1;
        key(dirs[i].code, 1);
        CHECK(if_next_deadline(&gC, &due) && due == gNow + 15);
        tick(14);
        OUT("");
        tick(1);
        snprintf(want, sizeof want, "M(%d,%d) ", (int)(dirs[i].x * step) / 256, (int)(dirs[i].y * step) / 256);
        OUT(want);
        key(dirs[i].code, 0);
        tick(20);
        OUT("");
        CHECK(!if_next_deadline(&gC, &due));
    }
    reset(); /* the speed rises over eight steps to 300 pixels a second = 20 pixels a step */
    gS.set.mouseKeysOn = 1;
    key(0x58, 1);
    tick(15 + 4 * 9);
    (void)out();
    tick(4);
    OUT("M(5120,0) ");
    key(0x58, 0);
    key(kIfKp5, 1);
    key(kIfKp5, 0);
    OUT("B1 B0 ");
    key(kIfKp0, 1);
    key(kIfKp0, 0);
    OUT("B1 ");
    key(kIfKpDecimal, 1);
    key(kIfKpDecimal, 0);
    OUT("B0 ");
    key(kIfKp0, 1);
    gS.set.mouseKeysOn = 0; /* switched off with the button down: it comes up */
    {
        IfTime t = now();
        if_settle(&gS, &gC, &t);
    }
    OUT("B1 B0 ");
    key(kIfKp0, 0); /* the release of a swallowed key stays swallowed */
    OUT("");
    gS.set.repeatDelay = 0;
    key(0x58, 1);
    key(0x58, 0);
    OUT("d58 u58 ");
    /* Shift-Command-Clear */
    CHECK(!key(kIfClear, 1));
    CHECK(!key(kIfClear, 0));
    OUT("d47 u47 ");
    gS.set.mouseKeysShortcut = 1;
    CHECK(!key(kIfShift, 1) && !key(kIfCommand, 1));
    CHECK(key(kIfClear, 1) == 1);
    CHECK(!key(kIfClear, 0));
    OUT("d38 d37 ");
}

static void test_queue(void)
{
    uint32_t buf[25], rest = 0, n;
    int i;
    reset();
    gS.set.repeatDelay = 0;
    for (i = 0; i < 12; i++)
        key((uint32_t)i, 1);
    n = if_take(&gC, buf, 100, &rest);
    CHECK(n == 5 && rest == 7 * 20);
    CHECK(((const uint8_t *)buf)[16] == 0 && ((const uint8_t *)buf)[4 * 20 + 16] == 4);
    n = if_take(&gC, buf, 100, &rest);
    CHECK(n == 5 && rest == 2 * 20 && ((const uint8_t *)buf)[16] == 5);
    CHECK(if_take(&gC, buf, 100, &rest) == 2 && rest == 0);
    for (i = 0; i < 2 * kIfFifo; i++)
        key(1, 1);
    CHECK(gC.count == kIfFifo);
    {
        uint32_t good[11] = {20, 0, 0, 1, 0, 24, 0, 0, 4, 0, 0};
        CHECK(if_well_formed(good, 44, 2));
        CHECK(!if_well_formed(good, 40, 2));
        good[0] = 0;
        CHECK(!if_well_formed(good, 44, 2));
        good[0] = 100;
        CHECK(!if_well_formed(good, 100, 1));
        good[0] = 18;
        CHECK(!if_well_formed(good, 44, 1));
    }
}

static void test_settings_and_prefs(void)
{
    InputSettings s;
    char buf[kIpEasyPrefsBytes];
    int n;
    is_defaults(&s);
    CHECK(sizeof s == 48 && s.repeatDelay == 30 && s.repeatRate == 4 && !s.stickyOn && !s.slowOn && !s.mouseKeysOn);
    s.maxGain = 0x7FFFFFFF;
    s.baseGain = 0;
    s.repeatDelay = 1;
    s.repeatRate = 100;
    s.mouseKeysSpeed = 1;
    s.stickyOn = 7;
    is_clamp_all(&s);
    CHECK(s.maxGain == kIsMaxGainMax && s.baseGain == kIsBaseGainMin && s.repeatDelay == 6 && s.repeatRate == 30);
    CHECK(s.mouseKeysSpeed == 50 && s.stickyOn == 1);

    is_defaults(&s);
    CHECK(!ip_apply_mouse("doubletime=32\n", 14, &s));
    CHECK(ip_apply_mouse("doubletime=32\ntracking=0\n", 25, &s) && s.maxGain == 0x10000 && s.baseGain == 0x8000);
    CHECK(!ip_apply_mouse("tracking=6\n", 11, &s));
    n = ip_format_keyboard(buf, 0, 0);
    CHECK(n == 21 && memcmp(buf, "keyrate=0\nkeydelay=0\n", 21) == 0);
    CHECK(ip_apply_keyboard(buf, n, &s) && s.repeatDelay == 0 && s.repeatRate == 0);
    n = ip_format_keyboard(buf, 4, 1);
    CHECK(ip_apply_keyboard(buf, n, &s) && s.repeatDelay == 60 && s.repeatRate == 2);
    CHECK(ip_key_stop(kIpKeyDelay, 0) == 0 && ip_key_stop(kIpKeyDelay, 30) == 3 && ip_key_stop(kIpKeyRate, 1) == 4);

    is_defaults(&s);
    s.mouseKeysOn = s.mouseKeysShortcut = s.slowOn = s.stickyOn = 1;
    s.mouseKeysDelay = 60;
    s.mouseKeysSpeed = 800;
    s.slowDelay = 120;
    n = ip_format_easy(buf, &s);
    CHECK(n < kIpEasyPrefsBytes);
    {
        InputSettings back;
        is_defaults(&back);
        CHECK(ip_apply_easy(buf, n, &back) && memcmp(&back, &s, sizeof s) == 0);
    }
    /* "Control Panels Startup": with no file the settings stay, and KeyThresh and KeyRepThresh still say them. */
    is_defaults(&s);
    CHECK(ip_startup_plan(0, &s) == kIpSetKeys);
    CHECK(ip_startup_plan(1, &s) == (kIpSetLibrary | kIpSetKeys));
    n = ip_format_keyboard(buf, 0, 0); /* the test disks' file: repeat off, the low-memory values are left */
    CHECK(ip_apply_keyboard(buf, n, &s) && ip_startup_plan(1, &s) == kIpSetLibrary);
    CHECK(ip_startup_plan(0, &s) == 0);
    CHECK(IP_KEYBOARD_PREFS_NAME[0] == (char)strlen(IP_KEYBOARD_PREFS_NAME + 1));
    CHECK(IP_EASY_PREFS_NAME[0] == (char)strlen(IP_EASY_PREFS_NAME + 1));
}

int main(void)
{
    test_curve();
    test_repeat();
    test_sticky();
    test_slow();
    test_mouse_keys();
    test_queue();
    test_settings_and_prefs();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}

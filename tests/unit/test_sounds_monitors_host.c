/*
 * Host test of the decision logic of "Sounds & Monitors" (source/copland/system/sounds_monitors.c built
 * with SM_HOST_TEST, which leaves out every Toolbox call): volumes and balance, the sliders, the mode list,
 * the two lists, the strip of buttons,
 * the repeat of a held scroll arrow, the 15-second rule and the preferences text.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SM_HOST_TEST
#include "../../source/copland/system/sounds_monitors.c"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static void test_volume(void)
{
    int v = -1, b = 50;
    CHECK(sm_level_from_percent(0) == 0 && sm_level_from_percent(50) == 128 && sm_level_from_percent(100) == 256);
    CHECK(sm_level_from_percent(-3) == 0 && sm_level_from_percent(200) == 256);
    CHECK(sm_percent_from_level(0) == 0 && sm_percent_from_level(128) == 50 && sm_percent_from_level(0x200) == 100);
    for (int i = 0; i <= 100; i++) /* what was set reads back as itself */
        CHECK(sm_percent_from_level(sm_level_from_percent(i)) == i);
    CHECK(sm_volume_pack(100, 50) == 0x01000100u);
    CHECK(sm_volume_pack(100, 0) == 0x00000100u);   /* left only: the right one is the high word */
    CHECK(sm_volume_pack(100, 100) == 0x01000000u); /* right only */
    CHECK(sm_volume_pack(100, 25) == 0x00800100u);
    CHECK(sm_volume_pack(50, 75) == 0x00800040u);
    CHECK(sm_volume_pack(0, 20) == 0);
    sm_volume_unpack(0x00800100u, &v, &b);
    CHECK(v == 100 && b == 25);
    sm_volume_unpack(0x00800040u, &v, &b);
    CHECK(v == 50 && b == 75);
    sm_volume_unpack(0, &v, &b); /* silence keeps the balance */
    CHECK(v == 0 && b == 75);
    sm_volume_unpack(0x00800080u, &v, &b);
    CHECK(v == 50 && b == 50);
    for (int i = 0; i <= 100; i += 2) { /* a balance set at full volume reads back within one step */
        sm_volume_unpack(sm_volume_pack(100, i), &v, &b);
        CHECK(v == 100 && b >= i - 1 && b <= i + 1);
    }
    CHECK(sm_slider_value(-9, 0) == 0 && sm_slider_value(180, 0) == 100 && sm_slider_value(47, 0) == 47);
    CHECK(sm_slider_value(46, 1) == 50 && sm_slider_value(54, 1) == 50);
    CHECK(sm_slider_value(45, 1) == 45 && sm_slider_value(55, 1) == 55);
    CHECK(sm_grays_allowed(1) && sm_grays_allowed(8) && !sm_grays_allowed(16) && !sm_grays_allowed(32));
    CHECK(sm_scroll_delta(20) == -1 && sm_scroll_delta(23) == 1 && sm_scroll_delta(129) == 0);
}

static void test_repeat(void)
{
    int repeating = 0;
    uint32_t last = 12345; /* whatever the previous click left */
    CHECK(sm_repeat_due(&repeating, &last, 1000)); /* at once */
    CHECK(!sm_repeat_due(&repeating, &last, 1000));
    CHECK(!sm_repeat_due(&repeating, &last, 1023));
    CHECK(sm_repeat_due(&repeating, &last, 1024)); /* after 24 ticks */
    CHECK(!sm_repeat_due(&repeating, &last, 1031));
    CHECK(sm_repeat_due(&repeating, &last, 1032)); /* then every 8 */
    CHECK(sm_repeat_due(&repeating, &last, 1040));
    repeating = 0;
    CHECK(sm_repeat_due(&repeating, &last, 1041)); /* a new click steps at once */
    repeating = 0;
    CHECK(sm_repeat_due(&repeating, &last, 0xFFFFFFF0u));
    CHECK(!sm_repeat_due(&repeating, &last, 0x00000007u)); /* 23 ticks across the wrap */
    CHECK(sm_repeat_due(&repeating, &last, 0x00000008u));
}

static void test_modes(void)
{
    SMModeList list;
    char text[48];

    CHECK(sm_mode_class(1, 3) == 3 && sm_mode_class(1, 7) == 3); /* valid and safe: recommended */
    CHECK(sm_mode_class(1, 1) == 1);                             /* valid only: under "All" */
    CHECK(sm_mode_class(1, 2) == 0 && sm_mode_class(0, 3) == 0);
    CHECK(sm_hertz(0x0042AAAAu) == 67);
    CHECK(sm_hertz(0x003C0000u) == 60);

    memset(&list, 0, sizeof list);
    CHECK(sm_add_mode(&list, 6, 640, 480, 67) != 0);
    CHECK(sm_add_mode(&list, 7, 640, 480, 67) == 0); /* same size and rate */
    CHECK(sm_add_mode(&list, 8, 640, 480, 60) != 0);
    CHECK(sm_add_mode(&list, 9, 0, 480, 60) == 0);
    for (uint32_t i = 0; i < 20; i++)
        (void)sm_add_mode(&list, 100 + i, 800 + i, 600, 75);
    CHECK(list.count == kMaxModes);
    CHECK(sm_mode_index(&list, 6) == 0);
    CHECK(sm_mode_index(&list, 8) == 1);
    CHECK(sm_mode_index(&list, 999) == -1);

    CHECK(sm_mode_label(text, 640, 480, 67) == 16);
    CHECK(strcmp(text, "640 x 480, 67 Hz") == 0);
    (void)sm_mode_label(text, 1024, 768, 0);
    CHECK(strcmp(text, "1024 x 768") == 0);
}

static void test_depth(void)
{
    SMMode m;
    memset(&m, 0, sizeof m);
    CHECK(sm_pick_depth(&m, 8) == -1);
    m.ndepth = 3;
    m.depth_bits[0] = 8, m.depth_bits[1] = 16, m.depth_bits[2] = 32;
    CHECK(sm_pick_depth(&m, 32) == 2);
    CHECK(sm_pick_depth(&m, 16) == 1);
    CHECK(sm_pick_depth(&m, 24) == 1);
    CHECK(sm_pick_depth(&m, 1) == 0); /* nothing as low: the lowest offered */
    CHECK(kDepthBits[0] == 1 && strcmp(kDepthNames[0], "Black & White") == 0);
    CHECK(kDepthBits[5] == 32 && strcmp(kDepthNames[5], "Millions") == 0);
}

static void test_keep(void)
{
    CHECK(!sm_keep_expired(1000, 1000));
    CHECK(!sm_keep_expired(1000, 1899));
    CHECK(sm_keep_expired(1000, 1900));
    CHECK(!sm_keep_expired(0xFFFFFF00u, 0x00000100u)); /* the tick count wraps */
    CHECK(sm_keep_expired(0xFFFFFF00u, 0x00000284u));
}

static void test_lists(void)
{
    CHECK(sm_list_max(3, 5) == 0 && sm_list_max(5, 5) == 0 && sm_list_max(9, 5) == 4);
    CHECK(sm_list_first(-1, 0, 3, 5) == 0);
    CHECK(sm_list_first(7, 0, 9, 5) == 3);  /* scrolled down to the choice */
    CHECK(sm_list_first(1, 4, 9, 5) == 1);  /* and up */
    CHECK(sm_list_first(-1, 9, 9, 5) == 4); /* never past the end */
    CHECK(sm_list_first(2, -3, 9, 5) == 0);
    CHECK(sm_list_row_at(86, 86, 0, 3, 5) == 0);
    CHECK(sm_list_row_at(97, 86, 0, 3, 5) == 0);
    CHECK(sm_list_row_at(98, 86, 0, 3, 5) == 1);
    CHECK(sm_list_row_at(85, 86, 0, 3, 5) == -1);
    CHECK(sm_list_row_at(125, 86, 0, 3, 5) == -1); /* below the last entry */
    CHECK(sm_list_row_at(86, 86, 4, 9, 5) == 4);
    CHECK(sm_list_row_at(146, 86, 0, 9, 5) == -1); /* below the last row of the box */
    CHECK(sm_list_step(-1, 1, 3) == 0 && sm_list_step(0, -1, 3) == 0);
    CHECK(sm_list_step(1, 1, 3) == 2 && sm_list_step(2, 1, 3) == 2);
    CHECK(sm_list_step(0, 1, 0) == -1);
}

static void test_strip(void)
{
    CHECK(sm_strip_hit(78, 9) == kPageMonitor && sm_strip_hit(113, 44) == kPageMonitor);
    CHECK(sm_strip_hit(114, 20) == -1);
    CHECK(sm_strip_hit(126, 20) == kPageSound && sm_strip_hit(200, 20) == kPageAlerts);
    CHECK(sm_strip_hit(90, 45) == -1 && sm_strip_hit(90, 8) == -1);
    CHECK(sm_strip_hit(400, 9) == kPages && sm_strip_hit(417, 26) == kPages);
    CHECK(sm_strip_hit(418, 20) == -1 && sm_strip_hit(400, 27) == -1);
    CHECK(sm_ramp(0, 140) == 0 && sm_ramp(139, 140) == 0xFFFFu && sm_ramp(0, 1) == 0);
}

static void parse(const char *s, SMPrefs *p)
{
    sm_prefs_parse(s, (int)strlen(s), p);
}

static void test_prefs(void)
{
    SMPrefs p, q;
    char text[100];
    int n;

    sm_prefs_parse("", 0, &p);
    CHECK(p.page == kPageMonitor && p.show == kShowRecommended);
    CHECK(p.main == -1 && p.balance == -1 && p.mute == -1 && p.alert == -1);
    parse("page=2\rshow=1\rmain=100\rbalance=0\rmute=1\ralert=43\r", &p);
    CHECK(p.page == kPageAlerts && p.show == kShowAll);
    CHECK(p.main == 100 && p.balance == 0 && p.mute == 1 && p.alert == 43);
    parse("page=3\rshow=2\rmain=101\rmute=2\ralert=99999\r", &p); /* bad values are ignored */
    CHECK(p.page == kPageMonitor && p.show == kShowRecommended && p.main == -1 && p.mute == -1 && p.alert == -1);
    parse("xpage=1\nnote\nshow=1\n", &p);
    CHECK(p.page == kPageMonitor && p.show == kShowAll);
    parse("page=", &p);
    CHECK(p.page == kPageMonitor);
    parse("main=", &p);
    CHECK(p.main == -1);

    p.page = kPageSound, p.show = kShowAll, p.main = p.balance = p.mute = p.alert = -1;
    n = sm_prefs_format(text, &p);
    CHECK(n == 14 && memcmp(text, "page=1\rshow=1\r", 14) == 0);
    p.page = kPageAlerts, p.show = kShowRecommended, p.main = 100, p.balance = 50, p.mute = 0, p.alert = 100;
    n = sm_prefs_format(text, &p);
    CHECK(n < (int)sizeof text);
    sm_prefs_parse(text, n, &q);
    CHECK(q.page == 2 && q.show == 0 && q.main == 100 && q.balance == 50 && q.mute == 0 && q.alert == 100);
    CHECK(q.depth == -1 && q.bw == -1 && q.rate == -1); /* a file from before "rate=" */
    p.depth = 32, p.bw = 1, p.rate = 44; /* the longest file */
    p.page = kPages - 1, p.show = 1, p.main = p.balance = p.alert = 100, p.mute = 1;
    n = sm_prefs_format(text, &p);
    CHECK(n < (int)sizeof text);
    sm_prefs_parse(text, n, &q);
    CHECK(q.depth == 32 && q.bw == 1 && q.rate == 44);
    parse("rate=22\r", &p);
    CHECK(p.rate == 22);
    parse("rate=45\r", &p);
    CHECK(p.rate == -1);
    parse("depth=33\rbw=2\r", &p);
    CHECK(p.depth == -1 && p.bw == -1);
}

/* Black & White by colour table (display_bw.h). */
static void test_two_colours(void)
{
    DBWSpec ramp[4] = {{0, 0xFFFF, 0xFFFF, 0xFFFF}, {1, 0x8080, 0x8080, 0x8080},
                       {2, 0x7F7F, 0x7F7F, 0x7F7F}, {3, 0, 0, 0}};
    DBWSpec two[4];
    CHECK(!dbw_only_two(ramp, 4));
    dbw_make_two(ramp, two, 4);
    CHECK(two[0].red == 0xFFFF && two[1].red == 0xFFFF && two[2].red == 0 && two[3].red == 0);
    CHECK(two[1].green == 0xFFFF && two[1].blue == 0xFFFF && two[3].value == 3);
    CHECK(dbw_only_two(two, 4) && !dbw_only_two(two, 0));
    two[1].blue = 0; /* a colour is not one of the two */
    CHECK(!dbw_only_two(two, 4));
}

int main(void)
{
    test_volume();
    test_repeat();
    test_modes();
    test_depth();
    test_keep();
    test_lists();
    test_strip();
    test_prefs();
    test_two_colours();
    printf("sounds_monitors host test: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}

/*
 * Power-cut safety of "TCP/IP Preferences" (sf_write does SetEOF(0), FSWrite, FSClose, FlushVol in place, so a
 * power cut can leave any PREFIX of the new text on the disk). This test takes every file tc_format can
 * produce for a wide set of settings, feeds EVERY prefix (length 0..n-1) to tc_load and th_should_start and
 * classifies what it means against the full file:
 *   SAME   every field equals the full file's (a cut that lost only the line end, or nothing that matters)
 *   OFF    th_should_start() is 0: nothing is started (the safe outcome: the user switches it on again)
 *   BAD    th_should_start() is 1 but the settings differ from the full file's (TCP/IP would start with other
 *          numbers, or at all when the full file says off): THIS MUST NEVER HAPPEN
 * Round 55: tc_format now writes "format=2" first and an end line "end=<n>:<crc>" last; a prefix of such a file never reaches its end line and reads as off.
 * The other half of the power-cut story, the new text followed by the tail of an older one, is tests/unit/test_tcpip_torn_host.c.
 * It also lists what the other sf_write users (Shut Down State, Shut Down Warning Preferences, the clock
 * preferences) read from their prefixes.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../../source/copland/system/tcpip_holder_logic.h"
#include "../../source/copland/system/small_panel_rules.h"
#include "../../source/copland/system/control_strip_logic.h"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static int same(const TcSettings *a, const TcSettings *b)
{
    int i;
    if (a->connect != b->connect || a->configure != b->configure || a->load != b->load || a->nsearch != b->nsearch) return 0;
    if (a->configure == TC_CONFIGURE_MANUAL && (a->address != b->address || a->mask != b->mask || a->router != b->router)) return 0;
    for (i = 0; i < TC_MAX_DNS; i++) if (a->dns[i] != b->dns[i]) return 0;
    for (i = 0; i < a->nsearch; i++) if (strcmp(a->search[i], b->search[i])) return 0;
    return 1;
}

static long nfiles, nprefix, nsame, noff, nbad, nflagged;

static void one_file(const TcSettings *want)
{
    char text[TC_FORMAT_MAX + 8];
    TcSettings full, p;
    size_t n = tc_format(text, want), len;
    (void)tc_load(text, n, &full);
    nfiles++;
    CHECK(same(&full, want) && tc_validate(&full) == TC_OK);
    for (len = 0; len < n; len++) {
        int bad = tc_load(text, len, &p);
        nprefix++;
        if (bad) nflagged++;
        if (same(&p, &full)) nsame++;
        else if (!th_should_start(&p)) noff++;
        else {
            nbad++;
            if (nbad <= 12) printf("  BAD prefix %zu/%zu of [%.*s]: start=%d configure=%d address=%08x\n", len, n, (int)n - 1, text, th_should_start(&p), p.configure, (unsigned)p.address);
        }
        CHECK(tc_validate(&p) == TC_OK);          /* a prefix never leaves a configuration the panel cannot show */
        if (!th_should_start(&full)) CHECK(!th_should_start(&p));   /* full says off: no prefix switches it on */
    }
}

static void all_files(void)
{
    static const uint32_t addr[] = { 0x0A000009u, 0x0A000063u, 0xC0A80164u, 0xC0A8010Au };      /* 10.0.0.9, 10.0.0.99, 192.168.1.100, 192.168.1.10 */
    static const uint32_t dnsv[] = { 0, 0x0A000035u, 0x08080808u };
    static const char *const sname[] = { "lan.test", "a", "example.test" };
    int conn, cfg, ai, rt, d0, d1, ns, ld;
    for (conn = 0; conn < 2; conn++)
    for (cfg = 0; cfg < 2; cfg++)
    for (ai = 0; ai < (cfg ? 4 : 1); ai++)
    for (rt = 0; rt < (cfg ? 2 : 1); rt++)
    for (d0 = 0; d0 < 3; d0++)
    for (d1 = 0; d1 < 3; d1++)
    for (ns = 0; ns < 4; ns++)
    for (ld = 0; ld < 2; ld++) {
        TcSettings s;
        int i;
        tc_defaults(&s);
        s.connect = conn ? TC_CONNECT_ETHERNET : TC_CONNECT_OFF;
        s.configure = cfg ? TC_CONFIGURE_MANUAL : TC_CONFIGURE_DHCP;
        if (cfg) { s.address = addr[ai]; s.mask = 0xFFFFFF00u; s.router = rt ? (addr[ai] & 0xFFFFFF00u) | 1u : 0; if (s.router == s.address) continue; }
        s.dns[0] = dnsv[d0]; s.dns[1] = dnsv[d1];
        if (!s.dns[0] && s.dns[1]) continue;           /* the panel never saves a gap */
        s.nsearch = ns;
        for (i = 0; i < ns; i++) { memcpy(s.search[i], sname[i], strlen(sname[i]) + 1u); }
        s.load = ld ? TC_LOAD_WHEN_NEEDED : TC_LOAD_ALWAYS;
        one_file(&s);
    }
}

/* ---- the other users of sf_write: what a prefix reads */
static void others(void)
{
    static const char *const keys[][2] = { { "running=1\n", "running" }, { "running=0\n", "running" }, { "warn=1\n", "warn" }, { "warn=0\n", "warn" } };
    unsigned k;
    int len;
    printf("== Shut Down State / Shut Down Warning Preferences (sp_prefs_value on every prefix)\n");
    for (k = 0; k < sizeof keys / sizeof keys[0]; k++) {
        const char *t = keys[k][0];
        int n = (int)strlen(t), full = sp_prefs_value(t, n, keys[k][1]);
        printf("  [%.*s] full=%d prefixes:", n - 1, t, full);
        for (len = 0; len < n; len++) {
            int v = sp_prefs_value(t, len, keys[k][1]);
            printf(" %d", v);
            CHECK(v == -1 || v == full);              /* unknown, or exactly the full meaning */
        }
        printf("\n");
    }
    {   /* the clock's file (mc_set keeps the other lines): every prefix = a value of the full file or the default; never anything else */
        static const char t[] = "seconds=1\nweekday=1\nh24=1\nflash=0\nclock=0\n";
        CsClockPrefs full, d, p;
        int n = (int)strlen(t), clock_off_prefixes = 0, odd = 0;
        cs_clock_parse(t, n, &full);
        cs_clock_parse("", 0, &d);
        for (len = 0; len < n; len++) {
            cs_clock_parse(t, len, &p);
            if (p.clock == 0) clock_off_prefixes++;
            odd += !((p.seconds == full.seconds || p.seconds == d.seconds) && (p.weekday == full.weekday || p.weekday == d.weekday) && (p.h24 == full.h24 || p.h24 == d.h24)
                     && (p.flash == full.flash || p.flash == d.flash) && (p.clock == full.clock || p.clock == d.clock));
        }
        printf("  Date & Time Preferences [seconds=1 weekday=1 h24=1 flash=0 clock=0]: %d prefixes, %d show the clock hidden (full), the rest the defaults for the missing lines; mixed/odd values: %d\n", n, clock_off_prefixes, odd);
        CHECK(odd == 0);
    }
}

int main(void)
{
    printf("== TCP/IP Preferences: every prefix of every file tc_format writes\n");
    all_files();
    printf("files %ld, prefixes %ld: SAME %ld, OFF(safe) %ld, BAD(starts with other settings) %ld; flagged as damaged by tc_load: %ld\n", nfiles, nprefix, nsame, noff, nbad, nflagged);
    CHECK(nbad == 0);
    others();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures ? 1 : 0;
}

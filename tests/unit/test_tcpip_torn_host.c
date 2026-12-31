/*
 * Torn write of "TCP/IP Preferences": the new text followed by the TAIL OF A LONGER OLD TEXT (and every other mix of the two).
 *
 * sf_write does SetEOF(0), FSWrite, FSClose, FlushVol in place. A power cut can leave the NEW text in the first k bytes and the
 * rest of the OLD text behind it (the catalog may not have been updated: the old length is still the file's length), for any k.
 * The text fits one 512-byte sector. This test takes a set of valid files (both formats: the OLD one with connect= first, the
 * NEW one with connect= last), builds for EVERY ordered pair (old, new) and EVERY k from 0 to max(len):
 *       torn = new[0..min(k,len_new)) followed by old[k..len_old)
 * and classifies what tc_load + th_should_start make of it:
 *   SAME   the settings equal the old file's or the new file's (same meaning), and TCP/IP starts only where that file starts it
 *   OFF    th_should_start() is 0: nothing is started (the safe outcome)
 *   BAD    TCP/IP starts although (a) the settings are neither all-old nor all-new (a hybrid: a mixed address, a mixed
 *          configure/address pair, ...) or (b) the new file says off (and the torn bytes are not simply the old file untouched)
 * BAD must be 0. A second run draws random pairs from all files tc_format can write (1,008 settings, both formats) the same way.
 * The rule that makes it so is in tcpip_settings.h (tc_parse / tc_load): more than one line of a single-valued key (connect first
 * of all), or more dns= / search= lines than the file can hold, is damage and reads as connect=off; and a file in the current
 * format (it starts with the line "format=2") is only read as a whole: its last line "end=<n>" must give the number of bytes
 * before it, and the sum over those bytes, else connect=off.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../../source/copland/system/tcpip_holder_logic.h"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

#define MAXTXT 600
typedef struct { char text[MAXTXT]; size_t n; TcSettings meaning; char fmt; char name[40]; } File;   /* fmt: 'L' older (connect= first), 'C' connect last without end line, 'V' current (format=2 ... end=) */

static int same(const TcSettings *a, const TcSettings *b)
{
    int i;
    if (a->connect != b->connect || a->configure != b->configure || a->load != b->load || a->nsearch != b->nsearch) return 0;
    if (a->configure == TC_CONFIGURE_MANUAL && (a->address != b->address || a->mask != b->mask || a->router != b->router)) return 0;
    for (i = 0; i < TC_MAX_DNS; i++) if (a->dns[i] != b->dns[i]) return 0;
    for (i = 0; i < a->nsearch; i++) if (strcmp(a->search[i], b->search[i])) return 0;
    return 1;
}

/* the three formats, made from what tc_format (the current one, 'V') writes: 'C' = the text of the round before (no format= and no end= line, connect= last),
 * 'L' = the older one (connect= first, no end line). */
static size_t make_text(char *out, const TcSettings *s, char fmt)
{
    char cur[TC_FORMAT_MAX + 8];
    size_t n = tc_format(cur, s), body0 = 9, endat, last, at;
    if (fmt == 'V') { memcpy(out, cur, n + 1); return n; }
    endat = n - 1; while (endat > 0 && cur[endat - 1] != '\r') endat--;             /* start of the end line */
    memcpy(out, cur + body0, endat - body0); at = endat - body0;                     /* C: body and connect line */
    if (fmt == 'C') { out[at] = '\0'; return at; }
    last = at - 1; while (last > 0 && out[last - 1] != '\r') last--;                 /* L: move the last line (connect=) to the front */
    memcpy(cur, out + last, at - last); memcpy(cur + (at - last), out, last);
    memcpy(out, cur, at); out[at] = '\0';
    return at;
}

static File gF[96];
static int gNF, gSetNo;

static void add(int conn, int manual, uint32_t addr, uint32_t router, uint32_t d0, uint32_t d1, int nsearch, int whenneeded)
{
    static const char *const sn[] = { "lan.test", "a", "example.test" };
    static const char fm[3] = { 'L', 'C', 'V' };
    TcSettings s;
    int q, i;
    gSetNo++;
    for (q = 0; q < 3; q++) {
        File *f = &gF[gNF++];
        tc_defaults(&s);
        s.connect = conn ? TC_CONNECT_ETHERNET : TC_CONNECT_OFF;
        s.configure = manual ? TC_CONFIGURE_MANUAL : TC_CONFIGURE_DHCP;
        if (manual) { s.address = addr; s.mask = 0xFFFFFF00u; s.router = router; }
        s.dns[0] = d0; s.dns[1] = d1; s.nsearch = nsearch;
        for (i = 0; i < nsearch; i++) memcpy(s.search[i], sn[i], strlen(sn[i]) + 1u);
        s.load = whenneeded ? TC_LOAD_WHEN_NEEDED : TC_LOAD_ALWAYS;
        f->fmt = fm[q];
        f->n = make_text(f->text, &s, f->fmt);
        snprintf(f->name, sizeof f->name, "%c%d", f->fmt, gSetNo);
        (void)tc_load(f->text, f->n, &f->meaning);
        CHECK(same(&f->meaning, &s) && tc_validate(&f->meaning) == TC_OK);       /* a valid file means what it was made from, in all three formats */
        CHECK(f->n < TC_FORMAT_MAX);
    }
}

static void build_set(void)
{
    add(0, 0, 0, 0, 0, 0, 0, 0);                                                        /* the default file: off, DHCP */
    add(1, 0, 0, 0, 0, 0, 0, 0);                                                        /* on, DHCP */
    add(1, 1, 0x0A000009u, 0x0A000001u, 0x0A000035u, 0x0A000036u, 2, 1);                /* on, manual 10.0.0.9, router, two dns, two search, whenneeded */
    add(1, 1, 0xC0A80164u, 0, 0, 0, 0, 0);                                              /* on, manual 192.168.1.100, no router, nothing else */
    add(1, 0, 0, 0, 0x0A000035u, 0x08080808u, 3, 0);                                    /* on, DHCP, two dns, three search */
    add(0, 1, 0x0A000063u, 0x0A000001u, 0, 0, 1, 0);                                    /* OFF, manual 10.0.0.99, router, one search */
    add(1, 0, 0, 0, 0, 0, 0, 1);                                                        /* on, DHCP, whenneeded */
    add(0, 0, 0, 0, 0x0A000035u, 0, 0, 1);                                              /* off, DHCP, one dns, whenneeded */
    add(1, 1, 0xC0A8010Au, 0xC0A80101u, 0x08080808u, 0, 1, 0);                          /* on, manual 192.168.1.10 */
    add(1, 0, 0, 0, 0, 0, 1, 0);                                                       /* on, DHCP, one search */
    add(0, 1, 0x0A000009u, 0, 0x0A000035u, 0x0A000036u, 0, 1);                         /* off, manual 10.0.0.9 (the address of 3 and 12: a mixed address must show) */
    add(1, 1, 0x0A00003Fu, 0x0A000001u, 0x0A000035u, 0, 3, 0);                         /* on, manual 10.0.0.63 */
    add(1, 1, 0x0A000009u, 0, 0, 0, 0, 0);                                             /* on, manual 10.0.0.9 without router: differs from 3 in the later lines only */
}

static long nS, nO, nB, nT, nHyb;
static int gLoud = 1;      /* print the first BAD cases: only for the groups that must be zero */

/* classify the torn bytes of (old, new, k, cut); prints the first few BAD ones.  torn = new[0..k) + old[k..old_len); cut = 1: the catalog still says the OLD length, so only that many bytes are read */
static void torn1(const File *o, const File *n, size_t k, int cut)
{
    char buf[2 * MAXTXT];
    size_t len, i, nl = n->n, ol = o->n;
    TcSettings r;
    int start, untouched_old, whole_new, ok_old, ok_new;
    if (k > nl) k = nl;
    memcpy(buf, n->text, k);
    len = k;
    for (i = k; i < ol; i++) buf[len++] = o->text[i];
    if (cut && len > ol) len = ol;
    nT++;
    (void)tc_load(buf, len, &r);
    start = th_should_start(&r);
    if (!start) { nO++; return; }
    untouched_old = (len == ol && memcmp(buf, o->text, ol) == 0);
    whole_new = (len == nl && memcmp(buf, n->text, nl) == 0);
    ok_old = same(&r, &o->meaning); ok_new = same(&r, &n->meaning);
    if (untouched_old) { nS++; return; }                      /* nothing of the new text arrived: it is the old file */
    if (whole_new) { nS++; return; }                          /* all of it arrived */
    if (ok_new && th_should_start(&n->meaning)) { nS++; return; }       /* a torn file that means the new file, which starts */
    if (ok_old && th_should_start(&o->meaning) && th_should_start(&n->meaning)) { nS++; return; }   /* the old meaning, and the new file starts too */
    nB++;
    if (!ok_old && !ok_new) nHyb++;
    if (nB <= 12 && gLoud) {
        printf("  BAD %s %s -> %s k=%zu cut=%d: configure=%d address=%08x connect=%d\n    [", (!ok_old && !ok_new) ? "(hybrid)" : "(new says off / not allowed)", o->name, n->name, k, cut, r.configure, (unsigned)r.address, r.connect);
        for (i = 0; i < len; i++) putchar(buf[i] == '\r' ? '|' : buf[i]);
        printf("]\n");
    }
}
static void torn(const File *o, const File *n, size_t k) { torn1(o, n, k, 0); torn1(o, n, k, 1); }

static uint32_t rng = 12345u;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

/* the settings tc_format can write, as in test_tcpip_prefix_host.c: a pool for the random pairs, all three formats */
static File gBig[3 * 1100];
static int gNB;
static void big_set(void)
{
    static const uint32_t addr[] = { 0x0A000009u, 0x0A000063u, 0xC0A80164u, 0xC0A8010Au };
    static const uint32_t dnsv[] = { 0, 0x0A000035u, 0x08080808u };
    static const char *const sname[] = { "lan.test", "a", "example.test" };
    static const char fm[3] = { 'L', 'C', 'V' };
    int conn, cfg, ai, rt, d0, d1, ns, ld, q, i;
    for (conn = 0; conn < 2; conn++) for (cfg = 0; cfg < 2; cfg++) for (ai = 0; ai < (cfg ? 4 : 1); ai++) for (rt = 0; rt < (cfg ? 2 : 1); rt++)
    for (d0 = 0; d0 < 3; d0++) for (d1 = 0; d1 < 3; d1++) for (ns = 0; ns < 4; ns++) for (ld = 0; ld < 2; ld++) {
        TcSettings s;
        if (!dnsv[d0] && dnsv[d1]) continue;
        tc_defaults(&s);
        s.connect = conn ? TC_CONNECT_ETHERNET : TC_CONNECT_OFF;
        s.configure = cfg ? TC_CONFIGURE_MANUAL : TC_CONFIGURE_DHCP;
        if (cfg) { s.address = addr[ai]; s.mask = 0xFFFFFF00u; s.router = rt ? (addr[ai] & 0xFFFFFF00u) | 1u : 0; if (s.router == s.address) continue; }
        s.dns[0] = dnsv[d0]; s.dns[1] = dnsv[d1]; s.nsearch = ns;
        for (i = 0; i < ns; i++) memcpy(s.search[i], sname[i], strlen(sname[i]) + 1u);
        s.load = ld ? TC_LOAD_WHEN_NEEDED : TC_LOAD_ALWAYS;
        for (q = 0; q < 3; q++) {
            File *f = &gBig[gNB++];
            f->fmt = fm[q]; f->n = make_text(f->text, &s, f->fmt);
            snprintf(f->name, sizeof f->name, "big%d%c", gNB / 3, f->fmt);
            (void)tc_load(f->text, f->n, &f->meaning);
        }
    }
}

/* one group: every old file of format `of` (any format: '*') against every new file of format `nf`; the counters are reset and returned in the line */
static void group(const char *label, char of, char nf, int must_be_zero)
{
    long s0 = nS, o0 = nO, b0 = nB, t0 = nT;
    int a, b;
    gLoud = must_be_zero;
    size_t k, mx;
    for (a = 0; a < gNF; a++) for (b = 0; b < gNF; b++) {
        if (gF[a].fmt != of || gF[b].fmt != nf) continue;
        mx = gF[a].n > gF[b].n ? gF[a].n : gF[b].n;
        for (k = 0; k <= mx + 1; k++) torn(&gF[a], &gF[b], k);
    }
    printf("  old %c -> new %c: %ld torn files: SAME %ld, OFF(safe) %ld, BAD %ld%s\n", of, nf, nT - t0, nS - s0, nO - o0, nB - b0, must_be_zero ? "" : "   (information only)");
    if (must_be_zero) { gChecks++; if (nB - b0) { gFailures++; printf("FAIL %s\n", label); } }
}
static void big_group(char of, char nf, int pairs, int must_be_zero)
{
    long s0 = nS, o0 = nO, b0 = nB, t0 = nT;
    int i;
    size_t k, mx;
    gLoud = must_be_zero;
    for (i = 0; i < pairs; i++) {
        const File *o, *n;
        do { o = &gBig[rnd() % (uint32_t)gNB]; } while (o->fmt != of);
        do { n = &gBig[rnd() % (uint32_t)gNB]; } while (n->fmt != nf);
        mx = o->n > n->n ? o->n : n->n;
        for (k = 0; k <= mx + 1; k++) torn(o, n, k);
    }
    printf("  old %c -> new %c, %d random pairs of %d files: %ld torn files: SAME %ld, OFF(safe) %ld, BAD %ld%s\n", of, nf, pairs, gNB, nT - t0, nS - s0, nO - o0, nB - b0, must_be_zero ? "" : "   (information only)");
    if (must_be_zero) { gChecks++; if (nB - b0) { gFailures++; printf("FAIL random %c -> %c\n", of, nf); } }
}

#define LOADS(text, sp) tc_load((text), strlen(text), (sp))
/* the rules one by one, on written-out texts */
static void rules(void)
{
    TcSettings s, w;
    char v2[TC_FORMAT_MAX + 8], cut[TC_FORMAT_MAX + 8];
    size_t n, i;
    printf("== the rules on single texts\n");
    /* 1. more than one connect= line: off, whichever comes first and whichever value (the end of a longer old text behind a new one) */
    CHECK(LOADS("connect=off\rconnect=ethernet\r", &s) > 0 && s.connect == TC_CONNECT_OFF);
    CHECK(LOADS("connect=ethernet\rconfigure=dhcp\rconnect=ethernet\r", &s) > 0 && s.connect == TC_CONNECT_OFF);       /* even two equal lines */
    CHECK(LOADS("connect=ethernet\rconnect=off\rconnect=ethernet\r", &s) > 0 && s.connect == TC_CONNECT_OFF);          /* a third one does not undo it */
    CHECK(LOADS("configure=manual\raddress=10.0.0.9\rmask=255.255.255.0\rconfigure=dhcp\rconnect=ethernet\r", &s) > 0 && s.connect == TC_CONNECT_OFF && tc_validate(&s) == TC_OK);   /* a repeated configure= */
    CHECK(LOADS("address=10.0.0.9\raddress=10.0.0.10\rconnect=ethernet\r", &s) > 0 && s.connect == TC_CONNECT_OFF);
    CHECK(LOADS("load=always\rload=whenneeded\rconnect=ethernet\r", &s) > 0 && s.connect == TC_CONNECT_OFF);
    CHECK(LOADS("mask=255.255.255.0\rmask=255.255.0.0\rconnect=ethernet\r", &s) > 0 && s.connect == TC_CONNECT_OFF);
    CHECK(LOADS("router=10.0.0.1\rrouter=10.0.0.2\rconnect=ethernet\r", &s) > 0 && s.connect == TC_CONNECT_OFF);
    /* a damaged file gives the defaults, not a mixture */
    CHECK(LOADS("configure=manual\raddress=10.0.0.9\rmask=255.255.255.0\rdns=10.0.0.53\rconnect=off\rconnect=ethernet\r", &s) > 0 && s.configure == TC_CONFIGURE_DHCP && s.dns[0] == 0 && s.connect == TC_CONNECT_OFF);
    /* dns= and search= may repeat (up to their limits); older files without format= load as before */
    CHECK(LOADS("connect=ethernet\rdns=10.0.0.1\rdns=10.0.0.2\rsearch=a\rsearch=b\rsearch=c\r", &s) == 0 && s.connect == TC_CONNECT_ETHERNET && s.dns[1] == 0x0A000002u && s.nsearch == 3);
    CHECK(LOADS("configure=dhcp\rload=always\rconnect=ethernet\r", &s) == 0 && s.connect == TC_CONNECT_ETHERNET);       /* the text of the round before: still read */
    CHECK(LOADS("connect=ethernet", &s) == 0 && s.connect == TC_CONNECT_ETHERNET);
    /* 2. format=2: only whole */
    tc_defaults(&w); w.connect = TC_CONNECT_ETHERNET; w.configure = TC_CONFIGURE_MANUAL; w.address = 0x0A000009u; w.mask = 0xFFFFFF00u; w.router = 0x0A000001u; w.dns[0] = 0x0A000035u; w.nsearch = 1; memcpy(w.search[0], "lan.test", sizeof "lan.test");
    n = tc_format(v2, &w);
    CHECK(strncmp(v2, "format=2\r", 9) == 0 && v2[n - 1] == '\r' && strstr(v2, "\rend=") != NULL);
    CHECK(tc_load(v2, n, &s) == 0 && same(&s, &w));
    CHECK(tc_load(v2, n - 1, &s) == 0 && same(&s, &w));                           /* the final CR missing: still the whole file */
    for (i = 0; i < n - 1; i++) { (void)tc_load(v2, i, &s); CHECK(!th_should_start(&s)); }   /* every shorter prefix: nothing starts */
    memcpy(cut, v2, n); cut[n] = '\0';
    memcpy(cut + n, "address=10.9.9.9\rconnect=off\r", 30);                       /* the tail of an older, longer text behind a whole new one: ignored, the new file is read */
    CHECK(tc_load(cut, n + 30, &s) == 0 && same(&s, &w));
    memcpy(cut, v2, n); cut[n] = '\0'; cut[20] ^= 1;                                              /* one changed byte inside */
    CHECK(tc_load(cut, n, &s) > 0 && s.connect == TC_CONNECT_OFF && s.configure == TC_CONFIGURE_DHCP);
    memcpy(cut, v2, n); cut[n] = '\0'; { char *e = strstr(cut, "end="); e[4] = (char)(e[4] == '9' ? '1' : e[4] + 1); }       /* a changed length */
    CHECK(tc_load(cut, n, &s) > 0 && s.connect == TC_CONNECT_OFF);
    memcpy(cut, v2, n); cut[n] = '\0'; { char *e = strstr(cut, "end="); e[strlen(e) - 2] = (char)(e[strlen(e) - 2] == '0' ? '1' : '0'); }    /* a changed CRC digit */
    CHECK(tc_load(cut, n, &s) > 0 && s.connect == TC_CONNECT_OFF);
    CHECK(LOADS("format=2\rconnect=ethernet\r", &s) > 0 && s.connect == TC_CONNECT_OFF);                 /* format=2 without an end line */
    CHECK(LOADS("format=2\rconnect=ethernet\rend=0:00000000\r", &s) > 0 && s.connect == TC_CONNECT_OFF);   /* a wrong end line */
    CHECK(LOADS("fonfigure=dhcp\rload=always\rconnect=ethernet\r", &s) > 0 && s.connect == TC_CONNECT_OFF);   /* 'f' at the front, not format=2: torn off */
    CHECK(LOADS("format=3\rconnect=ethernet\r", &s) > 0 && s.connect == TC_CONNECT_OFF);                /* a format this program does not know */
    CHECK(tc_crc32("123456789", 9) == 0xCBF43926u);                                 /* the CRC-32 check value */
    {   /* the longest file fits the sector: three search names of 63 characters, everything else at its longest */
        TcSettings m; char big[TC_FORMAT_MAX + 8]; size_t k;
        tc_defaults(&m); m.connect = TC_CONNECT_ETHERNET; m.configure = TC_CONFIGURE_MANUAL; m.address = 0xC0A8FF09u; m.mask = 0xFFFFFFFCu; m.router = 0xC0A8FF0Au; m.dns[0] = 0xDEADBEEFu & 0x7FFFFFFFu; m.dns[1] = 0x7F7F7F7Fu - 0x01000000u; m.load = TC_LOAD_WHEN_NEEDED;
        m.nsearch = 3; for (k = 0; k < 3; k++) { memset(m.search[k], 'a' + (int)k, 63); m.search[k][63] = '\0'; }
        n = tc_format(big, &m);
        printf("  the longest file is %zu bytes (limit %d)\n", n, TC_FORMAT_MAX);
        CHECK(n < TC_FORMAT_MAX && n <= 512);
    }
}

int main(void)
{
    rules();
    build_set();
    big_set();
    printf("== torn write: new[0..k) + old[k..) for every ordered pair and every k; %d files of 13 settings in the formats L (older, connect first), C (connect last, no end line), V (current)\n", gNF);
    printf("the writer is V: the old file may be L or V (the file of an earlier version of the panel, or of this one)\n");
    group("L -> V", 'L', 'V', 1);
    group("V -> V", 'V', 'V', 1);
    printf("C is the text of the round before this one (never in a promoted image); it is covered too\n");
    group("C -> V", 'C', 'V', 1);
    printf("what the old writer (C, connect last, no end line) would give without the end line, for the record\n");
    group("L -> C", 'L', 'C', 0);
    group("C -> C", 'C', 'C', 0);
    group("V -> C", 'V', 'C', 0);
    printf("== random pairs from all %d settings tc_format can write\n", gNB / 3);
    big_group('L', 'V', 30000, 1);
    big_group('V', 'V', 30000, 1);
    big_group('C', 'V', 30000, 1);
    big_group('C', 'C', 30000, 0);
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures ? 1 : 0;
}

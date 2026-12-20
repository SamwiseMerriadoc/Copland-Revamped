/*
 * test_goldenpatch_rsrc_guard.c — malformed-fork CTests for goldenpatch's resource-fork parsers.
 *
 * Claude ruling 2026-12-14 15:35: direct tests of the guards added after the 2026-12-14 10:09
 * crash. Each case hand-builds a classic resource fork that trips exactly ONE bounds guard in
 * rsrc_parse / rename_menu_title and asserts:
 *   - the process exited normally with rc == 1 (ch_die),
 *   - stderr carries the frozen "out of range" message,
 *   - no ASan / LSan / SEGV output (i.e. it did not crash).
 * Plus one positive rename control (well-formed fork, rename succeeds, rc == 0) so the harness is
 * shown to distinguish success from the guard trips.
 *
 * Child-process form (Claude 2026-12-15 08:50 item 4): ONE case per CTest, run as
 * `test_goldenpatch_rsrc_guard --child <case>` — no fork/pipe harness. The child redirects its
 * own stderr into a tmpfile (dup2), and an atexit handler — which runs after ch_die's exit(1)
 * but before the process is gone — verifies the captured message and the absence of sanitizer
 * output, then lets the exit code stand. CTest inverts the expected failure with WILL_FAIL.
 * A crash is NOT inverted by WILL_FAIL (a signal raises a CTest exception, which counts as
 * FAILED even under WILL_FAIL — verified 2026-12-15 with a throwaway two-test project), so a
 * segfaulting guard fails its test instead of passing. A guard that returns without dying, or
 * dies with the wrong message, is reported by the handler as a forced exit(0): under WILL_FAIL
 * exit 0 counts as FAILED. The positive control needs no inversion: rc 0 passes, and any
 * verifier failure forces exit(1).
 *
 * LeakSanitizer does not interfere: the guards ch_die while the fork buffer is still on the
 * stack, so the only unfreed blocks are reachable and LSan stays silent (verified by probe at
 * -O0 and -O2 under the old fork harness; the child form keeps the same liveness).
 *
 * The forks are built by a C port of build_fork() from tests/unit/test_finder_menu_title.py (the
 * frozen Python reference), so the well-formed baseline is the one that test already uses.
 * rsrc_parse / rename_menu_title stay static; the test reaches them through the GOLDENPATCH_RSRC_TEST
 * hooks declared in stage4b_test.h — the production functions are not copied here.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
# include <io.h> /* _dup, _dup2, _close */
# define fd_dup(f)    _dup(f)
# define fd_dup2(a, b) _dup2(a, b)
# define fd_close(f)  _close(f)
# define fd_fileno(f) _fileno(f) /* MSVC: fileno is a deprecated POSIX name (C4996); _fileno is declared in <stdio.h> */
#else
# include <unistd.h> /* dup, dup2, close */
# define fd_dup(f)    dup(f)
# define fd_dup2(a, b) dup2(a, b)
# define fd_close(f)  close(f)
# define fd_fileno(f) fileno(f)
#endif

#include "../../tools/host/goldenpatch/stage4b_test.h"

/* ------------------------------------------------------------------ big-endian helpers
 * Resource forks are big-endian; ch_rd16/ch_rd32 in the tool read them the same way. */
static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}
static uint32_t get32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/* ------------------------------------------------------------------ Pascal-string title
 * Port of patch_finder_menu_title.title_pstring: one length byte + chars, padded with a single
 * trailing \0 when the total (1 + len) is odd, i.e. when len is even. */
static size_t title_pstring(const char *title, uint8_t *out)
{
    size_t len = strlen(title);
    size_t total;
    out[0] = (uint8_t)len;
    memcpy(out + 1, title, len);
    total = 1 + len;
    if (len % 2 == 0)
        out[total++] = 0;
    return total;
}

/* ------------------------------------------------------------------ fmnu payload
 * Port of test_finder_menu_title.fmnu_title_payload: 12-byte menu header + Pascal title +
 * "empty item\x80\x00". The title appears exactly once, which is what rename_menu_title expects. */
static size_t fmnu_title_payload(const char *title, uint8_t *out)
{
    static const uint8_t menu_hdr[12] = {
        0x01, 0x00, 0x0a, 0x00, 0x00, 0x01, 0xf9, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    static const uint8_t tail[] = { 'e', 'm', 'p', 't', 'y', ' ', 'i', 't', 'e', 'm', 0x80, 0x00 };
    size_t o = 0;
    memcpy(out + o, menu_hdr, sizeof menu_hdr);
    o += sizeof menu_hdr;
    o += title_pstring(title, out + o);
    memcpy(out + o, tail, sizeof tail);
    o += sizeof tail;
    return o;
}

/* ------------------------------------------------------------------ resource-fork builder
 * C port of test_finder_menu_title.build_fork. Layout:
 *   header(16) + 240 zero bytes + data + map_body + slack
 *   data:     per resource, u32 length prefix + payload (resource order)
 *   map_body: header copy(16) + u32(0) + u16(0) + u16(0) + u16 tlist_off + u16 reflist_end
 *             + type list + resource refs
 *   type list: u16 (ntypes-1), then per type: type[4] + u16 (ncnt-1) + u16 reflist_off
 *   refs:     per resource: i16 id + u16 0xFFFF + u32 (0x20<<24 | rel_off) + 4 zero bytes
 * Returns the fork size; *out receives a malloc'd buffer the caller frees. */
typedef struct {
    char type[4];
    int32_t id;
    const uint8_t *payload;
    size_t plen;
} tf_res;

#define TF_MAX_TYPES 8
#define TF_MAX_REFS 32

static size_t build_fork(const tf_res *res, size_t n, size_t slack, uint8_t **out_buf)
{
    uint32_t off[TF_MAX_REFS];
    char types[TF_MAX_TYPES][4];
    uint8_t tlist[2 + 8 * TF_MAX_TYPES];
    uint8_t refs[12 * TF_MAX_REFS];
    size_t ntypes = 0, i, t, tlen = 0, rlen = 0, dlen = 0;
    uint32_t tlist_off = 28, reflist_base, mlen, doff = 256, moff;
    size_t total;
    uint8_t *f, *p;

    if (n == 0 || n > TF_MAX_REFS) {
        fprintf(stderr, "build_fork: bad resource count %lu\n", (unsigned long)n);
        exit(2);
    }
    for (i = 0; i < n; i++) {
        off[i] = (uint32_t)dlen;
        dlen += 4 + res[i].plen;
    }
    for (i = 0; i < n; i++) {
        int seen = 0;
        for (t = 0; t < ntypes; t++)
            if (memcmp(types[t], res[i].type, 4) == 0) {
                seen = 1;
                break;
            }
        if (!seen) {
            if (ntypes >= TF_MAX_TYPES) {
                fprintf(stderr, "build_fork: too many types\n");
                exit(2);
            }
            memcpy(types[ntypes++], res[i].type, 4);
        }
    }

    reflist_base = (uint32_t)(2 + 8 * ntypes);
    put16(tlist + tlen, (uint32_t)(ntypes - 1));
    tlen += 2;
    for (t = 0; t < ntypes; t++) {
        uint32_t cnt = 0, reflist_off;
        for (i = 0; i < n; i++)
            if (memcmp(types[t], res[i].type, 4) == 0)
                cnt++;
        reflist_off = reflist_base + (uint32_t)rlen;
        memcpy(tlist + tlen, types[t], 4);
        tlen += 4;
        put16(tlist + tlen, cnt - 1);
        tlen += 2;
        put16(tlist + tlen, reflist_off);
        tlen += 2;
        for (i = 0; i < n; i++) {
            if (memcmp(types[t], res[i].type, 4) != 0)
                continue;
            put16(refs + rlen, (uint32_t)res[i].id);
            rlen += 2;
            put16(refs + rlen, 0xFFFF);
            rlen += 2;
            put32(refs + rlen, (0x20u << 24) | off[i]);
            rlen += 4;
            refs[rlen++] = 0;
            refs[rlen++] = 0;
            refs[rlen++] = 0;
            refs[rlen++] = 0;
        }
    }

    mlen = (uint32_t)(16 + 12 + tlen + rlen);
    moff = doff + (uint32_t)dlen;
    total = 16 + 240 + dlen + mlen + slack;
    f = calloc(1, total);
    if (!f) {
        fprintf(stderr, "build_fork: out of memory\n");
        exit(2);
    }
    p = f;
    put32(p, doff);
    put32(p + 4, moff);
    put32(p + 8, (uint32_t)dlen);
    put32(p + 12, mlen);
    p += 16 + 240; /* zero gap between header and data */
    for (i = 0; i < n; i++) {
        put32(p, (uint32_t)res[i].plen);
        p += 4;
        memcpy(p, res[i].payload, res[i].plen);
        p += res[i].plen;
    }
    memcpy(p, f, 16); /* map_body begins with a copy of the header */
    p += 16;
    put32(p, 0);
    p += 4;
    put16(p, 0);
    p += 2;
    put16(p, 0);
    p += 2;
    put16(p, tlist_off);
    p += 2;
    put16(p, tlist_off + (uint32_t)tlen + (uint32_t)rlen);
    p += 2;
    memcpy(p, tlist, tlen);
    p += tlen;
    memcpy(p, refs, rlen);
    p += rlen;
    /* trailing slack is already zero (calloc) */
    *out_buf = f;
    return total;
}

/* ------------------------------------------------------------------ child harness
 * One case per process. The child redirects its own stderr into a tmpfile, runs the case (the
 * guard ch_dies, i.e. exit(1), or returns for the positive control), and the atexit handler
 * verifies the verdict once exit() has flushed but before the process is gone. */
static const char *g_case_name;
static int g_expect_rc;        /* 1 = the guard must ch_die; 0 = positive control */
static const char *g_expect_msg; /* NULL for the positive control */
static int g_hook_returned;    /* set when the guarded call returns without ch_die */
static int g_capture_failed;
static FILE *g_errfile;
static int g_saved_fd2 = -1;

static void capture_stderr_start(void)
{
    /* Never exit on a capture failure: set the flag and let main register the verdict anyway,
     * so a broken setup produces a FAIL verdict and a forced failing exit instead of silently
     * exiting 0 under WILL_FAIL (which would invert a broken setup into a pass). */
    g_errfile = tmpfile();
    if (!g_errfile) {
        g_capture_failed = 1;
        return;
    }
    g_saved_fd2 = fd_dup(fd_fileno(stderr));
    if (g_saved_fd2 < 0) {
        fclose(g_errfile);
        g_errfile = NULL;
        g_capture_failed = 1;
        return;
    }
    if (fd_dup2(fd_fileno(g_errfile), 2) < 0) {
        g_capture_failed = 1; /* fd 2 is still the real stderr; the verdict reports on it */
    }
}

static void verdict_atexit(void)
{
    char buf[16384];
    size_t got = 0;
    size_t n;
    int ok = 1;

    if (g_capture_failed || g_errfile == NULL) {
        /* fd 2 is still the real stderr on every capture-failure path (dup2 never ran, or ran
         * and failed), so the report below lands in the CTest log. */
        fprintf(stderr, "FAIL %s: stderr capture failed\n", g_case_name);
        ok = 0;
    } else {
        fflush(NULL); /* make sure everything written sits in the capture file */
        rewind(g_errfile);
        while (got < sizeof buf - 1
               && (n = fread(buf + got, 1, sizeof buf - 1 - got, g_errfile)) > 0)
            got += n;
        buf[got] = '\0';
        /* Close the capture and restore the real stderr BEFORE evaluating: the verdict
         * diagnostics must land in the CTest log, not in the (now unread) capture file. */
        fclose(g_errfile);
        g_errfile = NULL;
        if (g_saved_fd2 >= 0) {
            fd_dup2(g_saved_fd2, 2);
            fd_close(g_saved_fd2);
            g_saved_fd2 = -1;
        }

        if (g_expect_rc == 1) {
            if (g_hook_returned) {
                fprintf(stderr, "FAIL %s: guard did not fire (call returned)\n", g_case_name);
                ok = 0;
            } else if (g_expect_msg != NULL && strstr(buf, g_expect_msg) == NULL) {
                fprintf(stderr, "FAIL %s: stderr missing '%s'; got: %s\n", g_case_name,
                        g_expect_msg, buf);
                ok = 0;
            }
        } else if (!g_hook_returned) {
            fprintf(stderr, "FAIL %s: positive control died (a guard fired where none must)\n",
                    g_case_name);
            ok = 0;
        }
        if (strstr(buf, "AddressSanitizer") != NULL || strstr(buf, "LeakSanitizer") != NULL
            || strstr(buf, "UndefinedBehaviorSanitizer") != NULL || strstr(buf, "runtime error") != NULL
            || strstr(buf, "SEGV") != NULL || strstr(buf, "segmentation fault") != NULL) {
            fprintf(stderr, "FAIL %s: sanitizer/crash output in stderr: %s\n", g_case_name, buf);
            ok = 0;
        }
    }

    if (ok) {
        printf("PASS %s\n", g_case_name);
        return; /* good path: let exit() complete — rc 1 under ch_die (WILL_FAIL inverts),
                 * or rc 0 for the positive control — and let LSan run on a clean process */
    }
    /* Bad path: exit with a code this test's CTest setting counts as a failure. */
    if (g_expect_rc == 1)
        _exit(0); /* under WILL_FAIL, exit 0 counts as FAILED */
    _exit(1);     /* no WILL_FAIL: exit 1 counts as FAILED */
}

/* ------------------------------------------------------------------ cases
 * Baseline one-resource fork for the rsrc_parse guard cases (stage4b.c :104..:136). */
static const uint8_t body16[16] = {
    0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
    0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f, 0x50
};

static void fill_one(tf_res *one)
{
    memcpy(one[0].type, "TEST", 4);
    one[0].id = 1;
    one[0].payload = body16;
    one[0].plen = sizeof body16;
}

/* Case 1 — header length past the end (:104). dlen huge so doff+dlen > rlen. */
static void case_104_header_past_end(void)
{
    tf_res one[1];
    uint8_t *fork;
    size_t rlen;
    fill_one(one);
    rlen = build_fork(one, 1, 0, &fork);
    put32(fork + 8, 0x7FFFFFF0u); /* dlen */
    ch_stage4b_test_rsrc_parse(fork, rlen);
    g_hook_returned = 1;
    free(fork);
}

/* Case 2 — type list out of range (:111). tlist_off set to mlen so tlist_off+2 > mlen. */
static void case_111_type_list(void)
{
    tf_res one[1];
    uint8_t *fork;
    size_t rlen;
    uint32_t moff, mlen;
    fill_one(one);
    rlen = build_fork(one, 1, 0, &fork);
    moff = get32(fork + 4);
    mlen = get32(fork + 12);
    put16(fork + moff + 24, mlen);
    ch_stage4b_test_rsrc_parse(fork, rlen);
    g_hook_returned = 1;
    free(fork);
}

/* Case 3 — type entry out of range (:117). tlist_off = mlen-4 so to = mlen-2, to+8 > mlen. */
static void case_117_type_entry(void)
{
    tf_res one[1];
    uint8_t *fork;
    size_t rlen;
    uint32_t moff, mlen;
    fill_one(one);
    rlen = build_fork(one, 1, 0, &fork);
    moff = get32(fork + 4);
    mlen = get32(fork + 12);
    put16(fork + moff + 24, (uint32_t)(mlen - 4));
    ch_stage4b_test_rsrc_parse(fork, rlen);
    g_hook_returned = 1;
    free(fork);
}

/* Case 4 — resource entry out of range (:125). Type-entry ref_off pushed to mlen so
 * ro = tlist_off + mlen and ro+12 > mlen. */
static void case_125_resource_entry(void)
{
    tf_res one[1];
    uint8_t *fork;
    size_t rlen;
    uint32_t moff, mlen;
    fill_one(one);
    rlen = build_fork(one, 1, 0, &fork);
    moff = get32(fork + 4);
    mlen = get32(fork + 12);
    put16(fork + moff + 36, mlen);
    ch_stage4b_test_rsrc_parse(fork, rlen);
    g_hook_returned = 1;
    free(fork);
}

/* Case 5 — data length prefix out of range (:136). Resource-entry attr_off low 24 bits set to
 * 0xFFFFFF so rel_off+4 > dlen. */
static void case_136_length_prefix(void)
{
    tf_res one[1];
    uint8_t *fork;
    size_t rlen;
    uint32_t moff;
    fill_one(one);
    rlen = build_fork(one, 1, 0, &fork);
    moff = get32(fork + 4);
    put32(fork + moff + 42, 0x00FFFFFFu);
    ch_stage4b_test_rsrc_parse(fork, rlen);
    g_hook_returned = 1;
    free(fork);
}

/* Case 6 — payload range (:277) via rename. One resource whose data section is too small to
 * hold a 4-byte length prefix plus 4 payload bytes: rsrc_parse passes, rename's pstart+4 > dlen.
 * old/new pstrings are dummies; the guard fires before they are used. */
static void case_277_payload_range(void)
{
    static const uint8_t tiny[2] = { 0x01, 0x02 };
    static const uint8_t old_ps[] = { 0x03, 'a', 'b', 'c' };
    static const uint8_t new_ps[] = { 0x03, 'x', 'y', 'z' };
    tf_res t[1];
    uint8_t *fork;
    size_t rlen;
    memcpy(t[0].type, "TEST", 4);
    t[0].id = 1;
    t[0].payload = tiny;
    t[0].plen = sizeof tiny;
    rlen = build_fork(t, 1, 0, &fork);
    ch_stage4b_test_rename_menu_title(fork, rlen, old_ps, sizeof old_ps, new_ps, sizeof new_ps);
    g_hook_returned = 1;
    free(fork);
}

/* Case 7 + positive control — fmnu 512/518 carrying the title "Outer Banks".
 * Case 7: slack=0 and a longer title, so the rebuilt fork is larger than rlen => :353.
 * Positive: a shorter title, so the rename succeeds => rc 0 (proves the harness can pass). */
static void case_353_output_too_large(void)
{
    uint8_t pay_a[64], pay_b[64], old_ps[16], new_long[40];
    size_t pa = fmnu_title_payload("Outer Banks", pay_a);
    size_t pb = fmnu_title_payload("Outer Banks", pay_b);
    size_t old_len = title_pstring("Outer Banks", old_ps);
    size_t new_long_len = title_pstring("A Much Longer Milestone Codename", new_long);
    tf_res fm[2];
    uint8_t *fork;
    size_t rlen;
    memcpy(fm[0].type, "fmnu", 4);
    fm[0].id = 512;
    fm[0].payload = pay_a;
    fm[0].plen = pa;
    memcpy(fm[1].type, "fmnu", 4);
    fm[1].id = 518;
    fm[1].payload = pay_b;
    fm[1].plen = pb;
    rlen = build_fork(fm, 2, 0, &fork);
    ch_stage4b_test_rename_menu_title(fork, rlen, old_ps, old_len, new_long, new_long_len);
    g_hook_returned = 1;
    free(fork);
}

static void case_positive_rename_ok(void)
{
    uint8_t pay_a[64], pay_b[64], old_ps[16], new_short[16];
    size_t pa = fmnu_title_payload("Outer Banks", pay_a);
    size_t pb = fmnu_title_payload("Outer Banks", pay_b);
    size_t old_len = title_pstring("Outer Banks", old_ps);
    size_t new_short_len = title_pstring("Piedmont", new_short);
    tf_res fm[2];
    uint8_t *fork;
    size_t rlen;
    memcpy(fm[0].type, "fmnu", 4);
    fm[0].id = 512;
    fm[0].payload = pay_a;
    fm[0].plen = pa;
    memcpy(fm[1].type, "fmnu", 4);
    fm[1].id = 518;
    fm[1].payload = pay_b;
    fm[1].plen = pb;
    rlen = build_fork(fm, 2, 40, &fork);
    ch_stage4b_test_rename_menu_title(fork, rlen, old_ps, old_len, new_short, new_short_len);
    g_hook_returned = 1;
    free(fork);
}

/* pad_to_physical (review A1-12, 2026-12-19): content longer than the fork's allocation must die,
 * not wrap the pad length into a huge zero fill. */
static void case_pad_beyond_allocation(void)
{
    (void)ch_stage4b_test_pad_to_physical(600, 512);
    g_hook_returned = 1;
}

static void case_pad_ok(void)
{
    size_t n = ch_stage4b_test_pad_to_physical(100, 512);
    if (n != 512) {
        fprintf(stderr, "pad_ok: padded to %lu bytes, want 512\n", (unsigned long)n);
        return; /* hook_returned stays 0: the verifier fails the positive control */
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ case table */
typedef struct {
    const char *name;
    int expect_rc;          /* 1 = guard must ch_die; 0 = positive control */
    const char *expect_msg; /* NULL for the positive control */
    void (*fn)(void);
} tc_case;

static const tc_case g_cases[] = {
    { "104_header_past_end", 1, "header points outside the fork", case_104_header_past_end },
    { "111_type_list", 1, "type list out of range", case_111_type_list },
    { "117_type_entry", 1, "type entry out of range", case_117_type_entry },
    { "125_resource_entry", 1, "resource entry out of range", case_125_resource_entry },
    { "136_length_prefix", 1, "length prefix out of range", case_136_length_prefix },
    { "277_payload_range", 1, "payload out of range", case_277_payload_range },
    { "353_output_too_large", 1, "more bytes than the existing logical length",
      case_353_output_too_large },
    { "positive_rename_ok", 0, NULL, case_positive_rename_ok },
    { "pad_beyond_allocation", 1, "exceed the fork's 512-byte allocation", case_pad_beyond_allocation },
    { "pad_ok", 0, NULL, case_pad_ok },
};

#define N_CASES (sizeof g_cases / sizeof g_cases[0])

int main(int argc, char **argv)
{
    size_t i;

    if (argc == 3 && strcmp(argv[1], "--child") == 0) {
        for (i = 0; i < N_CASES; i++) {
            if (strcmp(argv[2], g_cases[i].name) != 0)
                continue;
            g_case_name = g_cases[i].name;
            g_expect_rc = g_cases[i].expect_rc;
            g_expect_msg = g_cases[i].expect_msg;
            capture_stderr_start();
            atexit(verdict_atexit);
            g_cases[i].fn();
            return 0; /* reached only when the guarded call returned and nothing ch_die'd */
        }
        fprintf(stderr, "unknown case '%s'\n", argv[2]);
        return 2;
    }

    fprintf(stderr, "usage: %s --child <case>\ncases:", argv[0]);
    for (i = 0; i < N_CASES; i++)
        fprintf(stderr, " %s", g_cases[i].name);
    fprintf(stderr, "\n");
    return 2;
}
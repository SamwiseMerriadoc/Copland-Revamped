/*
 * test_goldenpatch_rsrc_guard.c — malformed-fork CTest for goldenpatch's resource-fork parsers.
 *
 * Claude ruling 2026-12-14 15:35: the direct test of the guards added after the 2026-12-14 10:09
 * crash. Each case hand-builds a classic resource fork that trips exactly ONE bounds guard in
 * rsrc_parse / rename_menu_title, runs it in a forked child (the guards ch_die, i.e. exit(1)), and
 * asserts:
 *   - the child exited normally with rc == 1,
 *   - stderr carries the frozen "out of range" message,
 *   - no ASan / LSan / SEGV output (i.e. it did not crash).
 * Plus one positive rename control (well-formed fork, rename succeeds, rc == 0) so the harness is
 * shown to distinguish success from the guard trips.
 *
 * The forks are built by a C port of build_fork() from tests/unit/test_finder_menu_title.py (the
 * frozen Python reference), so the well-formed baseline is the one that test already uses.
 * rsrc_parse / rename_menu_title stay static; the test reaches them through the GOLDENPATCH_RSRC_TEST
 * hooks declared in stage4b_test.h — the production functions are not copied here.
 *
 * Why a child per case: ch_die calls exit(1), which would end the whole test process. Forking lets
 * each case be observed independently (exit status + captured stderr). LeakSanitizer does not
 * interfere: the guards ch_die while the rsrc_fork locals are still on the stack, so the only
 * unfreed blocks are reachable and LSan stays silent (verified by probe at -O0 and -O2); the exit
 * code is preserved.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

#include "../../tools/host/goldenpatch/stage4b_test.h"

static int failures = 0;
static int cases = 0;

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
 * Run one case in a forked child, capture its stderr, and check the exit status, the expected
 * message, and the absence of any sanitizer/crash output. expect_rc == 0 is the positive control. */
static void run_case(const char *name, const uint8_t *rsrc, size_t rlen, int use_rename,
                     const uint8_t *old_ps, size_t old_len, const uint8_t *new_ps, size_t new_len,
                     int expect_rc, const char *expect_msg)
{
    int pfd[2];
    int status = 0;
    pid_t pid;
    char buf[8192];
    size_t got = 0;
    ssize_t n;
    int ok = 1;

    cases++;
    if (pipe(pfd) != 0) {
        fprintf(stderr, "FAIL %s: pipe failed\n", name);
        failures++;
        return;
    }
    pid = fork();
    if (pid < 0) {
        fprintf(stderr, "FAIL %s: fork failed\n", name);
        failures++;
        close(pfd[0]);
        close(pfd[1]);
        return;
    }
    if (pid == 0) {
        close(pfd[0]);
        if (dup2(pfd[1], STDERR_FILENO) < 0)
            _exit(2);
        close(pfd[1]);
        if (use_rename)
            ch_stage4b_test_rename_menu_title(rsrc, rlen, old_ps, old_len, new_ps, new_len);
        else
            ch_stage4b_test_rsrc_parse(rsrc, rlen);
        _exit(0); /* reached only when no guard tripped */
    }
    close(pfd[1]);
    while ((n = read(pfd[0], buf + got, sizeof buf - 1 - got)) > 0) {
        got += (size_t)n;
        if (got >= sizeof buf - 1)
            break;
    }
    buf[got] = '\0';
    close(pfd[0]);
    waitpid(pid, &status, 0);

    if (!WIFEXITED(status)) {
        fprintf(stderr, "FAIL %s: child killed by signal %d (crash, not a clean ch_die)\n", name,
                WTERMSIG(status));
        ok = 0;
    } else if (WEXITSTATUS(status) != expect_rc) {
        fprintf(stderr, "FAIL %s: expected exit %d, got %d\n", name, expect_rc, WEXITSTATUS(status));
        ok = 0;
    }
    if (expect_msg != NULL && strstr(buf, expect_msg) == NULL) {
        fprintf(stderr, "FAIL %s: stderr missing '%s'; got: %s\n", name, expect_msg, buf);
        ok = 0;
    }
    if (strstr(buf, "AddressSanitizer") != NULL || strstr(buf, "LeakSanitizer") != NULL
        || strstr(buf, "UndefinedBehaviorSanitizer") != NULL || strstr(buf, "runtime error") != NULL
        || strstr(buf, "SEGV") != NULL || strstr(buf, "segmentation fault") != NULL) {
        fprintf(stderr, "FAIL %s: sanitizer/crash output in stderr: %s\n", name, buf);
        ok = 0;
    }
    if (ok)
        printf("PASS %s\n", name);
    else
        failures++;
}

/* ------------------------------------------------------------------ cases */
int main(void)
{
    /* Keep the parent's stdout unbuffered: ch_die calls exit(), which flushes stdio, and a forked
     * child inherits the parent's stdout buffer — with block buffering each child would re-print
     * the PASS lines buffered so far. Unbuffered stdout means the inherited buffer is always empty. */
    setvbuf(stdout, NULL, _IONBF, 0);

    /* Baseline one-resource fork for the rsrc_parse guard cases (:104..:136). */
    static const uint8_t body16[16] = {
        0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
        0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f, 0x50
    };
    tf_res one[1];
    uint8_t *fork;
    size_t rlen, moff, mlen;

    memcpy(one[0].type, "TEST", 4);
    one[0].id = 1;
    one[0].payload = body16;
    one[0].plen = sizeof body16;

    /* Case 1 — header length past the end (:104). dlen huge so doff+dlen > rlen. */
    rlen = build_fork(one, 1, 0, &fork);
    put32(fork + 8, 0x7FFFFFF0u); /* dlen */
    run_case("guard_104_header_past_end", fork, rlen, 0, NULL, 0, NULL, 0, 1,
             "header points outside the fork");
    free(fork);

    /* Case 2 — type list out of range (:111). tlist_off set to mlen so tlist_off+2 > mlen. */
    rlen = build_fork(one, 1, 0, &fork);
    moff = get32(fork + 4);
    mlen = get32(fork + 12);
    put16(fork + moff + 24, mlen);
    run_case("guard_111_type_list", fork, rlen, 0, NULL, 0, NULL, 0, 1, "type list out of range");
    free(fork);

    /* Case 3 — type entry out of range (:117). tlist_off = mlen-4 so to = mlen-2, to+8 > mlen. */
    rlen = build_fork(one, 1, 0, &fork);
    moff = get32(fork + 4);
    mlen = get32(fork + 12);
    put16(fork + moff + 24, (uint32_t)(mlen - 4));
    run_case("guard_117_type_entry", fork, rlen, 0, NULL, 0, NULL, 0, 1, "type entry out of range");
    free(fork);

    /* Case 4 — resource entry out of range (:125). Type-entry ref_off pushed to mlen so
     * ro = tlist_off + mlen and ro+12 > mlen. */
    rlen = build_fork(one, 1, 0, &fork);
    moff = get32(fork + 4);
    mlen = get32(fork + 12);
    put16(fork + moff + 36, mlen);
    run_case("guard_125_resource_entry", fork, rlen, 0, NULL, 0, NULL, 0, 1,
             "resource entry out of range");
    free(fork);

    /* Case 5 — data length prefix out of range (:136). Resource-entry attr_off low 24 bits set to
     * 0xFFFFFF so rel_off+4 > dlen. */
    rlen = build_fork(one, 1, 0, &fork);
    moff = get32(fork + 4);
    put32(fork + moff + 42, 0x00FFFFFFu);
    run_case("guard_136_length_prefix", fork, rlen, 0, NULL, 0, NULL, 0, 1,
             "length prefix out of range");
    free(fork);

    /* Case 6 — payload range (:277) via rename. One resource whose data section is too small to
     * hold a 4-byte length prefix plus 4 payload bytes: rsrc_parse passes, rename's pstart+4 > dlen.
     * old/new pstrings are dummies; the guard fires before they are used. */
    {
        static const uint8_t tiny[2] = { 0x01, 0x02 };
        static const uint8_t old_ps[] = { 0x03, 'a', 'b', 'c' };
        static const uint8_t new_ps[] = { 0x03, 'x', 'y', 'z' };
        tf_res t[1];
        memcpy(t[0].type, "TEST", 4);
        t[0].id = 1;
        t[0].payload = tiny;
        t[0].plen = sizeof tiny;
        rlen = build_fork(t, 1, 0, &fork);
        run_case("guard_277_payload_range", fork, rlen, 1, old_ps, sizeof old_ps, new_ps,
                 sizeof new_ps, 1, "payload out of range");
        free(fork);
    }

    /* Case 7 + positive control — fmnu 512/518 carrying the title "Outer Banks".
     * Case 7: slack=0 and a longer title, so the rebuilt fork is larger than rlen => :353.
     * Positive: a shorter title, so the rename succeeds => rc 0 (proves the harness can pass). */
    {
        uint8_t pay_a[64], pay_b[64];
        uint8_t old_ps[16], new_long[40], new_short[16];
        size_t pa = fmnu_title_payload("Outer Banks", pay_a);
        size_t pb = fmnu_title_payload("Outer Banks", pay_b);
        size_t old_len = title_pstring("Outer Banks", old_ps);
        size_t new_long_len = title_pstring("A Much Longer Milestone Codename", new_long);
        size_t new_short_len = title_pstring("Piedmont", new_short);
        tf_res fm[2];
        memcpy(fm[0].type, "fmnu", 4);
        fm[0].id = 512;
        fm[0].payload = pay_a;
        fm[0].plen = pa;
        memcpy(fm[1].type, "fmnu", 4);
        fm[1].id = 518;
        fm[1].payload = pay_b;
        fm[1].plen = pb;

        rlen = build_fork(fm, 2, 0, &fork);
        run_case("guard_353_output_too_large", fork, rlen, 1, old_ps, old_len, new_long,
                 new_long_len, 1, "more bytes than the existing logical length");
        free(fork);

        rlen = build_fork(fm, 2, 40, &fork);
        run_case("positive_rename_ok", fork, rlen, 1, old_ps, old_len, new_short, new_short_len, 0,
                 NULL);
        free(fork);
    }

    printf("%s: %d case(s), %d failure(s)\n", failures ? "FAILED" : "PASSED", cases, failures);
    return failures ? 1 : 0;
}
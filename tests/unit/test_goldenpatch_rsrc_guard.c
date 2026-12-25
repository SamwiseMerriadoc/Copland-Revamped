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

#include "coplandhost/hfs_write.h"
#include "coplandhost/rsrc.h"
#include "coplandhost/sha256.h"
#include "../../tools/host/goldenpatch/stage4b_test.h"
#include "../../tools/host/goldenpatch/hfs_hcopy.h"
#include "lo_pef_fixture.h"
#include "resource_decompress_limits_blob.h"
#include "map_body_model.h"
#include "components_moved_model.h"
#include "qt_pef_fixture.h"
#include "coplandhost/hfs_check.h"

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
static int g_skipped;          /* the case's local files are not there: nothing was tested */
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

    if (ok && g_skipped && g_expect_rc == 0) {
        fflush(NULL);
        _exit(77); /* CTest's SKIP_RETURN_CODE: reported as Skipped, not as passed */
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
    size_t new_short_len = title_pstring("Appalachia", new_short);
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

/* F-30 (chooser_no_appletalk): the two-site patch on a synthetic fork, no D11E4 asset. The fork is a
 * zero-filled buffer whose section-0 container offset (header +60) is CH_CODE_OFF, with the Chooser's
 * original bytes planted at code+0xAB90 (P1) and code+0x2E0 (P2). The real Chooser SHA-256 cannot be
 * matched by a synthetic fork, so the success and wrong-site cases substitute the fork's own hash. */
#define CH_CODE_OFF 0x40u
#define CH_P1_SITE 0xAB90u
#define CH_P2_SITE 0x2E0u
#define CH_FORK_LEN (CH_CODE_OFF + CH_P1_SITE + 16u)

static void chooser_fork(ch_buf *b, int corrupt_p2)
{
    static const uint8_t p1_old[4] = { 0x41, 0x82, 0x00, 0x0C };
    static const uint8_t p2_old[4] = { 0x7C, 0x7F, 0x1B, 0x78 };
    ch_buf_init(b);
    ch_buf_zero(b, CH_FORK_LEN);
    put32(b->p + 60, CH_CODE_OFF);
    memcpy(b->p + CH_CODE_OFF + CH_P1_SITE, p1_old, 4);
    memcpy(b->p + CH_CODE_OFF + CH_P2_SITE, p2_old, 4);
    if (corrupt_p2)
        b->p[CH_CODE_OFF + CH_P2_SITE + 3] ^= 0xFF;
}

/* A fork that does not hash to the real Chooser: refused before any byte changes. */
static void case_chooser_wrong_hash(void)
{
    ch_buf b;
    chooser_fork(&b, 0);
    ch_stage4b_test_chooser_patch(&b, NULL);
    g_hook_returned = 1;
}

/* Hash accepted (the fork's own), but P2's bytes differ: refused with the site offset. */
static void case_chooser_wrong_bytes(void)
{
    ch_buf b;
    char sha[65];
    chooser_fork(&b, 1);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_chooser_patch(&b, sha);
    g_hook_returned = 1;
}

/* Success: exactly the two 4-byte sites change, to nop and li r31,0; every other byte is unchanged. */
static void case_chooser_patch_ok(void)
{
    static const uint8_t p1_new[4] = { 0x60, 0x00, 0x00, 0x00 };
    static const uint8_t p2_new[4] = { 0x3B, 0xE0, 0x00, 0x00 };
    ch_buf b, ref;
    char sha[65];
    size_t i;
    chooser_fork(&b, 0);
    chooser_fork(&ref, 0);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_chooser_patch(&b, sha);
    memcpy(ref.p + CH_CODE_OFF + CH_P1_SITE, p1_new, 4);
    memcpy(ref.p + CH_CODE_OFF + CH_P2_SITE, p2_new, 4);
    if (b.len != ref.len)
        return;
    for (i = 0; i < b.len; i++)
        if (b.p[i] != ref.p[i]) {
            fprintf(stderr, "chooser_patch_ok: byte 0x%lx differs\n", (unsigned long)i);
            return;
        }
    g_hook_returned = 1; /* left 0 on any mismatch: the verifier fails the positive control */
}

/* F-32 (aedatamodel_desc_check): the AEDataModel transform on a synthetic PEF, no D11E4 asset. The
 * fork has the real section layout (code 0xF4D8 B, data with a TOC-bearing transition vector,
 * loader last with one relocation block and one export) and the original words around the two
 * guard sites. The real SHA-256 cannot be matched, so the success and wrong-site cases substitute
 * the fork's own hash. */
#define AE_CODE_LEN 0xF4D8u
#define AE_CODE_OFF 0x80u
#define AE_DATA_OFF 0xF560u
#define AE_TOTAL 0x3C38u
#define AE_TOC 0x1E0u
#define AE_LOADER_OFF 0xF570u
#define AE_LOADER_LEN 92u

static const struct { uint32_t off, w; } ae_words[] = {
    { 0xDC6Cu, 0x48001469u }, { 0xDC78u, 0x4182000Cu }, { 0xDC7Cu, 0x3860F935u }, { 0xDC80u, 0x48000054u },
    { 0xDC84u, 0x80810038u }, { 0xDC88u, 0x38A00000u }, { 0xDCD4u, 0x38210040u },
    { 0xDB3Cu, 0x4182000Cu }, { 0xDB40u, 0x3860F958u }, { 0xDB44u, 0x48000070u }, { 0xDB5Cu, 0x4186000Cu },
    { 0xDB60u, 0x3860F959u }, { 0xDB64u, 0x48000050u }, { 0xDB68u, 0x80E10038u }, { 0xDB6Cu, 0x39000000u },
    { 0xDBB4u, 0x38210040u },
    { 0x78B4u, 0x408200A4u }, { 0x78B8u, 0x80610078u }, { 0x78BCu, 0x48000555u }, { 0x79FCu, 0x80C10038u },
    { 0x7780u, 0x408200ACu }, { 0x7784u, 0x80810058u }, { 0x7788u, 0x80A40000u }, { 0x782Cu, 0x80610058u },
    { 0x7830u, 0x48007695u }, { 0x7840u, 0x38210040u },
    { 0x65FCu, 0x4182000Cu }, { 0x6600u, 0x3860F958u }, { 0x6604u, 0x48000098u }, { 0x6608u, 0x80610078u },
    { 0x660Cu, 0x480018A1u },
    { 0x4EB8u, 0x4182000Cu }, { 0x4EBCu, 0x38600000u }, { 0x4EC0u, 0x48000160u }, { 0x4EC4u, 0x80610078u },
    { 0x4EC8u, 0x8081007Cu },
    { 0x5080u, 0x4182000Cu }, { 0x5084u, 0x38600000u }, { 0x5088u, 0x480000D4u }, { 0x508Cu, 0x80610068u },
    { 0x5090u, 0x4800A0EDu },
    { 0xBF98u, 0x9061003Cu }, { 0xBF9Cu, 0x8061006Cu }, { 0xBFA0u, 0x4800320Du }, { 0xC1CCu, 0x38210050u },
    { 0x43ACu, 0x91410094u }, { 0x43B0u, 0x38600000u }, { 0x43B4u, 0x90610038u }, { 0x43B8u, 0x8081008Cu },
    { 0x4764u, 0x38210060u }
};

/* The 120 stub words (A, B, Valid, padding, then C1..C6), hand-assembled for -1704 exits (written
 * independently of stage4b.c; C1..C5 as assembled and disassembled in the F-32 gap analysis). */
static const uint32_t ae_stub[130] = {
    0x80610058u, 0x48000035u, 0x2C030000u, 0x40820024u, 0x80810038u, 0x4BFFE79Cu,
    0x80610058u, 0x4800001Du, 0x2C030000u, 0x4082E644u, 0x80E10038u, 0x4BFFE668u,
    0x3860F958u, 0x4BFFE7C8u, 0x7C0802A6u, 0x90010008u, 0x9421FFC0u, 0x80830004u,
    0x70850003u, 0x40820098u, 0x90810038u, 0x7C832378u, 0x38800018u, 0x38A00001u,
    0x81823A58u, 0x90410014u, 0x800C0000u, 0x804C0004u, 0x7C0903A6u, 0x4E800421u,
    0x80410014u, 0x2C030000u, 0x40820064u, 0x80810038u, 0x80A40000u, 0x3CC06165u,
    0x60C67674u, 0x7C053040u, 0x4082004Cu, 0x80640008u, 0x28030000u, 0x41820038u,
    0x70650003u, 0x40820038u, 0x38800004u, 0x38A00001u, 0x81823A58u, 0x90410014u,
    0x800C0000u, 0x804C0004u, 0x7C0903A6u, 0x4E800421u, 0x80410014u, 0x2C030000u,
    0x4082000Cu, 0x38600000u, 0x48000008u, 0x38600001u, 0x38210040u, 0x80010008u,
    0x7C0803A6u, 0x4E800020u, 0x00000000u, 0x00000000u, 0x80610078u, 0x4BFFFF35u,
    0x2C030000u, 0x4082000Cu, 0x80610078u, 0x4BFF82D0u, 0x3860F958u, 0x90610038u,
    0x4BFF8404u, 0x80610058u, 0x4BFFFF11u, 0x2C030000u, 0x4082000Cu, 0x80810058u,
    0x4BFF8178u, 0x80610058u, 0x4BFFF8ADu, 0x80410014u, 0x3860F958u, 0x4BFF821Cu,
    0x80610078u, 0x4BFFFEE5u, 0x2C030000u, 0x4082000Cu, 0x80610078u, 0x4BFF6FD0u,
    0x4BFF6FC0u, 0x80610078u, 0x4BFFFEC9u, 0x2C030000u, 0x4082000Cu, 0x80610078u,
    0x4BFF5870u, 0x4BFF5860u, 0x80610068u, 0x4BFFFEADu, 0x2C030000u, 0x4082000Cu,
    0x80610068u, 0x4BFF5A1Cu, 0x4BFF5A0Cu, 0x80610068u, 0x80830004u, 0x28040000u,
    0x41820018u, 0x4BFFFE85u, 0x2C030000u, 0x4082000Cu, 0x8061006Cu, 0x4BFFC904u,
    0x80810070u, 0x38A00000u, 0x90A40000u, 0x3860F958u, 0x4BFFCB1Cu, 
    0x80610080u, 0x80830004u, 0x28040000u, 0x41820018u, 0x4BFFFE4Du, 0x2C030000u, 0x4082000Cu, 0x38600000u, 0x4BFF4CE0u, 0x3860F958u, 0x4BFF5088u
};

static void ae_sechdr(uint8_t *h, uint32_t total, uint32_t unpacked, uint32_t packed, uint32_t off,
                      uint8_t kind)
{
    put32(h + 0, 0xFFFFFFFFu);
    put32(h + 8, total);
    put32(h + 12, unpacked);
    put32(h + 16, packed);
    put32(h + 20, off);
    h[24] = kind;
}

static void aedm_fork(ch_buf *b, int corrupt)
{
    uint8_t *p, *ld;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, AE_LOADER_OFF + AE_LOADER_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put32(p + 12, 1);
    put16(p + 32, 3);
    put16(p + 34, 3);
    ae_sechdr(p + 40, AE_CODE_LEN, AE_CODE_LEN, AE_CODE_LEN, AE_CODE_OFF, 0);
    ae_sechdr(p + 68, AE_TOTAL, 16, 16, AE_DATA_OFF, 1);
    ae_sechdr(p + 96, AE_LOADER_LEN, AE_LOADER_LEN, AE_LOADER_LEN, AE_LOADER_OFF, 4);
    for (i = 0; i < sizeof ae_words / sizeof ae_words[0]; i++)
        put32(p + AE_CODE_OFF + ae_words[i].off, ae_words[i].w);
    if (corrupt)
        p[AE_CODE_OFF + 0xDC84u + 3] ^= 0xFF;
    put32(p + AE_DATA_OFF + 4, AE_TOC); /* transition vector: code addr 0, TOC */
    ld = p + AE_LOADER_OFF;
    put32(ld + 0, 0xFFFFFFFFu);
    put32(ld + 8, 0xFFFFFFFFu);
    put32(ld + 16, 0xFFFFFFFFu);
    put32(ld + 32, 1);  /* one relocation header */
    put32(ld + 36, 68); /* relocation opcodes (none) */
    put32(ld + 40, 68); /* string table */
    put32(ld + 44, 72); /* export hash table */
    put32(ld + 52, 1);  /* one export */
    put16(ld + 56, 1);  /* the data section's relocation block: empty */
    memcpy(ld + 68, "tv", 2);
    put32(ld + 72, 0x00040000u);
    put32(ld + 76, 0x00020000u);
    put32(ld + 80, 2u << 24); /* class 2 (transition vector), name offset 0 */
    put16(ld + 88, 1);        /* section 1, value 0 */
}

static void case_aedm_wrong_hash(void)
{
    ch_buf b, out;
    aedm_fork(&b, 0);
    ch_stage4b_test_aedatamodel_patch(&b, NULL, b.len + 4096, &out);
    g_hook_returned = 1;
}

static void case_aedm_wrong_bytes(void)
{
    ch_buf b, out;
    char sha[65];
    aedm_fork(&b, 1);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_aedatamodel_patch(&b, sha, b.len + 4096, &out);
    g_hook_returned = 1;
}

/* Fits no better than the input's own length: the grown fork exceeds the file's physical length. */
static void case_aedm_too_big(void)
{
    ch_buf b, out;
    char sha[65];
    aedm_fork(&b, 0);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_aedatamodel_patch(&b, sha, b.len + 255, &out);
    g_hook_returned = 1;
}

/* Success: the code section grows by 520 B holding the expected stubs, exactly the nine sites change
 * (to branches into the stub), the Kernel:CheckUserAccess import is added and the data section gains
 * the TOC slot; every other code byte is unchanged. */
static void case_aedm_patch_ok(void)
{
    ch_buf b, out;
    char sha[65];
    size_t i, co;
    uint32_t nsec_code;
    aedm_fork(&b, 0);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_aedatamodel_patch(&b, sha, b.len + 4096, &out);
    if (get32(out.p + 40 + 8) != AE_CODE_LEN + 520 || get32(out.p + 40 + 16) != AE_CODE_LEN + 520) {
        fprintf(stderr, "aedm_patch_ok: code section header not grown by 520\n");
        return;
    }
    nsec_code = get32(out.p + 40 + 20);
    co = nsec_code;
    if (get32(out.p + 68 + 8) != AE_TOTAL + 4) {
        fprintf(stderr, "aedm_patch_ok: data section total not grown by the TOC slot\n");
        return;
    }
    for (i = 0; i < AE_CODE_LEN; i += 4) {
        uint32_t want = get32(b.p + AE_CODE_OFF + i);
        if (i == 0xDC84u)
            want = 0x48001854u; /* b S+0 */
        if (i == 0xDB68u)
            want = 0x48001988u; /* b S+0x18 */
        if (i == 0x78B8u)
            want = 0x48007D20u; /* C1 b S+0x100 */
        if (i == 0x7784u)
            want = 0x48007E78u; /* C2 b S+0x124 */
        if (i == 0x6608u)
            want = 0x48009020u; /* C3 b S+0x150 */
        if (i == 0x4EC4u)
            want = 0x4800A780u; /* C4 b S+0x16C */
        if (i == 0x508Cu)
            want = 0x4800A5D4u; /* C5 b S+0x188 */
        if (i == 0xBF9Cu)
            want = 0x480036E0u; /* C6 b S+0x1A4 */
        if (i == 0x43B0u)
            want = 0x4800B304u; /* C7 b S+0x1DC */
        if (get32(out.p + co + i) != want) {
            fprintf(stderr, "aedm_patch_ok: code word 0x%lx differs\n", (unsigned long)i);
            return;
        }
    }
    for (i = 0; i < 130; i++)
        if (get32(out.p + co + AE_CODE_LEN + 4 * i) != ae_stub[i]) {
            fprintf(stderr, "aedm_patch_ok: stub word %lu is %08x, want %08x\n", (unsigned long)i,
                    (unsigned)get32(out.p + co + AE_CODE_LEN + 4 * i), (unsigned)ae_stub[i]);
            return;
        }
    for (i = 248; i < 256; i++) /* the two padding words between Valid and C1 */
        if (out.p[co + AE_CODE_LEN + i] != 0) {
            fprintf(stderr, "aedm_patch_ok: stub padding is not zero\n");
            return;
        }
    {
        size_t k, found_lib = 0, found_sym = 0;
        for (k = 0; k + 16 <= out.len; k++) {
            if (memcmp(out.p + k, "Kernel", 7) == 0)
                found_lib = 1;
            if (memcmp(out.p + k, "CheckUserAccess", 16) == 0)
                found_sym = 1;
        }
        if (!found_lib || !found_sym) {
            fprintf(stderr, "aedm_patch_ok: Kernel:CheckUserAccess import not added\n");
            return;
        }
    }
    g_hook_returned = 1;
}


/* ------------------------------------------------------------------ X1: aedatamodel_list_coercion
 * The F-32 output of AEDataModel is built on the synthetic fork (the F-32 hook on aedm_fork with the unmodified
 * words of the X1 sites added), then the X1 transform runs on it. The 49 appended words are written out here
 * as assembled and read back with a disassembler from the real fork (not taken from stage4b.c). */
static const struct { uint32_t off, w; } aedml_in[] = {
    { 0x180Cu, 0x3D087265u }, { 0x1810u, 0x7F074040u }, { 0x1814u, 0x409A0008u }, { 0x1818u, 0x48000034u },
    { 0x181Cu, 0x8122FFA4u }, { 0x1820u, 0x30A90098u }, { 0x1824u, 0x310900F4u }, { 0x1828u, 0x3860646Du },
    { 0x182Cu, 0x3C636165u },
    { 0x18A8u, 0x4800DC1Du }, { 0x18ACu, 0x80410014u }, { 0x18B0u, 0x38210040u }, { 0x18B4u, 0x80010008u },
    { 0x18B8u, 0x7C0803A6u }, { 0x18BCu, 0x4E800020u },
    { 0x3848u, 0x7C0802A6u }, { 0x3F4Cu, 0x7C0802A6u }, { 0x3F50u, 0x90010008u }, { 0x3F54u, 0x9421FFC0u },
    { 0x7A8u, 0x80410014u }, { 0x7ACu, 0x90610058u }, { 0x7B0u, 0x80810058u }, { 0x7B4u, 0x2C040000u },
    { 0x7B8u, 0x408200C8u }, { 0x7BCu, 0x38610038u },
    { 0x87Cu, 0x90610058u }, { 0x880u, 0x80610058u }, { 0x884u, 0x7C630734u },
    { 0xF3D4u, 0x398201A8u }, { 0xF0A4u, 0x39820178u }, { 0x9D84u, 0x7C0802A6u }, { 0x9D88u, 0x90010008u },
    { 0x9D8Cu, 0x9421FFC0u }
};
static const uint32_t aedml_cave[49] = {
    0x80610064U, 0x3C806C69U, 0x60847374U, 0x7C032040U, 0x40820078U, 0x80610058U, 0x3C806E75U, 0x60846C6CU,
    0x7C032040U, 0x41820054U, 0x38600000U, 0x38800000U, 0x38A00000U, 0x80C1006CU, 0x4BFFFCBDU, 0x80410014U,
    0x2C030000U, 0x40820034U, 0x8061006CU, 0x38800001U, 0x80A10058U, 0x80C1005CU, 0x80E10060U, 0x4BFFA649U,
    0x80410014U, 0x2C030000U, 0x41820018U, 0x8061006CU, 0x4BFFF955U, 0x80410014U, 0x3860F95CU, 0x4BFF2154U,
    0x38600000U, 0x4BFF214CU, 0x8122FFA4U, 0x4BFF20B4U, 0x41820030U, 0x2C04F935U, 0x40820024U, 0x80A10088U,
    0x80A50000U, 0x3CC06E75U, 0x60C66C6CU, 0x7C053040U, 0x4082000CU, 0x3880F95CU, 0x90810058U, 0x4BFF10E4U,
    0x4BFF101CU
};
#define AEDML_CODE 0xF6E0u

/* in: the F-32 output with the X1 words; bad_off != 0 flips one byte of that code word. */
static void aedml_fork(ch_buf *in, uint32_t bad_off, int f32_only)
{
    ch_buf b, f32;
    char sha[65];
    size_t i;

    aedm_fork(&b, 0);
    if (!f32_only)
        for (i = 0; i < sizeof aedml_in / sizeof aedml_in[0]; i++)
            put32(b.p + AE_CODE_OFF + aedml_in[i].off, aedml_in[i].w);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_aedatamodel_patch(&b, sha, b.len + 4096, &f32);
    if (bad_off)
        f32.p[AE_CODE_OFF + bad_off + 3] ^= 0xFF;
    *in = f32;
}

static void case_aedml_wrong_hash(void)
{
    ch_buf in, out;
    aedml_fork(&in, 0, 0);
    ch_stage4b_test_aedatamodel_list_patch(&in, NULL, NULL, in.len + 4096, &out);
    g_hook_returned = 1;
}

static void aedml_refused(uint32_t bad_off, size_t slack, int f32_only)
{
    ch_buf in, out;
    char sha_in[65], sha_out[65];
    aedml_fork(&in, bad_off, f32_only);
    ch_sha256_hex(in.p, in.len, sha_in);
    memset(sha_out, '0', 64);
    sha_out[64] = 0;
    ch_stage4b_test_aedatamodel_list_patch(&in, sha_in, sha_out, in.len + slack, &out);
    g_hook_returned = 1;
}

static void case_aedml_wrong_wrapper(void) { aedml_refused(0x181Cu, 4096, 0); }
static void case_aedml_wrong_null(void) { aedml_refused(0x7B8u, 4096, 0); }
static void case_aedml_wrong_reco(void) { aedml_refused(0x3848u, 4096, 0); }
static void case_aedml_wrong_epilogue(void) { aedml_refused(0x18B0u, 4096, 0); }
static void case_aedml_wrong_stub(void) { aedml_refused(0xF3D4u, 4096, 0); }
/* The fork has no X1 words at all (the plain F-32 output of the zero-filled test fork). */
static void case_aedml_wrong_context(void) { aedml_refused(0, 4096, 1); }
/* 195 B of room for 196 B of code. */
static void case_aedml_too_big(void) { aedml_refused(0, 195, 0); }
/* Everything fits and matches, only the pinned result differs. */
static void case_aedml_wrong_result(void) { aedml_refused(0, 4096, 0); }
/* The F-32 input fork (code section 0xF4D8) is not the F-32 output. */
static void case_aedml_wrong_length(void)
{
    ch_buf b, out;
    char sha[65], sha_out[65];
    aedm_fork(&b, 0);
    ch_sha256_hex(b.p, b.len, sha);
    memset(sha_out, '0', 64);
    sha_out[64] = 0;
    ch_stage4b_test_aedatamodel_list_patch(&b, sha, sha_out, b.len + 4096, &out);
    g_hook_returned = 1;
}

static void case_aedml_patch_ok(void)
{
    ch_buf in, out, again;
    char sha_in[65], sha_out[65];
    size_t i, co;

    aedml_fork(&in, 0, 0);
    ch_sha256_hex(in.p, in.len, sha_in);
    /* the result's own hash is unknown here: the first call must refuse with it, so take the hash from a copy */
    {
        ch_buf mine;
        co = get32(in.p + 40 + 20);
        ch_buf_init(&mine);
        ch_buf_put(&mine, in.p, in.len);
        /* build the expected result by hand: header sizes, the three sites and the 49 words */
        put32(mine.p + 40 + 8, AEDML_CODE + 196);
        put32(mine.p + 40 + 12, AEDML_CODE + 196);
        put32(mine.p + 40 + 16, AEDML_CODE + 196);
        ch_buf_zero(&mine, 196);
        memmove(mine.p + co + AEDML_CODE + 196, mine.p + co + AEDML_CODE, in.len - (co + AEDML_CODE));
        for (i = 0; i < 49; i++)
            put32(mine.p + co + AEDML_CODE + 4 * i, aedml_cave[i]);
        for (i = 1; i < 3; i++) {
            uint32_t o = get32(mine.p + 40 + 28 * i + 20);
            if (o >= co + AEDML_CODE)
                put32(mine.p + 40 + 28 * i + 20, o + 196);
        }
        put32(mine.p + co + 0x181Cu, 0x4800DEC4u); /* b cave 1 */
        put32(mine.p + co + 0x7B8u, 0x4800EFB8u);  /* b cave 2 */
        put32(mine.p + co + 0x3848u, 0x48000704u); /* b AECoerceDescToAEList */
        ch_sha256_hex(mine.p, mine.len, sha_out);
        ch_stage4b_test_aedatamodel_list_patch(&in, sha_in, sha_out, in.len + 196, &out);
        if (out.len != mine.len || memcmp(out.p, mine.p, mine.len) != 0) {
            fprintf(stderr, "aedml_patch_ok: the result is not the hand-built one\n");
            return;
        }
        /* a fork that already is the result is left as it is */
        ch_stage4b_test_aedatamodel_list_patch(&out, sha_in, sha_out, out.len, &again);
        if (again.len != out.len || memcmp(again.p, out.p, out.len) != 0) {
            fprintf(stderr, "aedml_patch_ok: the second run changed the fork\n");
            return;
        }
        if (get32(out.p + 40 + 8) != AEDML_CODE + 196) {
            fprintf(stderr, "aedml_patch_ok: code section not grown by 196\n");
            return;
        }
    }
    g_hook_returned = 1;
}

static int fbb20_read_pair(const char *name, const char *in_rel, const char *ref_rel, ch_buf *b, ch_buf *r);

static void case_aedml_real_ok(void)
{
    ch_buf b, r, out;

    if (!fbb20_read_pair("aedml_real_ok", "/build/x1r/AEDataModel_f32.data", "/build/x1r/AEDataModel_x1.data", &b, &r))
        return;
    ch_stage4b_test_aedatamodel_list_patch(&b, NULL, NULL, 81920, &out);
    if (out.len != r.len || memcmp(out.p, r.p, r.len) != 0) {
        fprintf(stderr, "aedml_real_ok: not the bytes of the reference\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ finder_about_enable
 * The one-byte patch on a synthetic fork, no D11E4 asset. The section-0 container offset (header
 * +60) is FA_CODE_OFF; the guard words and the old `li r5,0` sit at the real code offsets. The real
 * SHA-256 cannot be matched, so the success and wrong-site cases substitute the fork's own hash. */
#define FA_CODE_OFF 0x40u
#define FA_SITE 0x14AB68u
#define FA_FORK_LEN (FA_CODE_OFF + FA_SITE + 16u)
static const uint8_t fa_ctx1[8] = { 0x80, 0x7F, 0x00, 0x0C, 0x7F, 0xA4, 0xEB, 0x78 };
static const uint8_t fa_li[4] = { 0x38, 0xA0, 0x00, 0x00 };
static const uint8_t fa_ctx2[8] = { 0x48, 0x02, 0x95, 0x2D, 0x80, 0x41, 0x00, 0x14 };

static void finder_about_fork(ch_buf *b, int corrupt)
{
    ch_buf_init(b);
    ch_buf_zero(b, FA_FORK_LEN);
    put32(b->p + 60, FA_CODE_OFF);
    memcpy(b->p + FA_CODE_OFF + FA_SITE - 8, fa_ctx1, 8);
    memcpy(b->p + FA_CODE_OFF + FA_SITE, fa_li, 4);
    memcpy(b->p + FA_CODE_OFF + FA_SITE + 4, fa_ctx2, 8);
    if (corrupt == 1)
        b->p[FA_CODE_OFF + FA_SITE + 3] = 0x01; /* the earlier test value, li r5,1 */
    if (corrupt == 2)
        b->p[FA_CODE_OFF + FA_SITE + 4] ^= 0xFF; /* the word after the site */
}

static void case_finder_about_wrong_hash(void)
{
    ch_buf b;
    finder_about_fork(&b, 0);
    ch_stage4b_test_finder_about_patch(&b, NULL);
    g_hook_returned = 1;
}

static void case_finder_about_wrong_bytes(void)
{
    ch_buf b;
    char sha[65];
    finder_about_fork(&b, 1);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_finder_about_patch(&b, sha);
    g_hook_returned = 1;
}

static void case_finder_about_wrong_context(void)
{
    ch_buf b;
    char sha[65];
    finder_about_fork(&b, 2);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_finder_about_patch(&b, sha);
    g_hook_returned = 1;
}

/* Success: exactly one byte changes (0x00 -> 0xFF, the low byte of the li). */
static void case_finder_about_patch_ok(void)
{
    ch_buf b, ref;
    char sha[65];
    size_t i;
    finder_about_fork(&b, 0);
    finder_about_fork(&ref, 0);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_finder_about_patch(&b, sha);
    ref.p[FA_CODE_OFF + FA_SITE + 3] = 0xFF;
    if (b.len != ref.len)
        return;
    for (i = 0; i < b.len; i++)
        if (b.p[i] != ref.p[i]) {
            fprintf(stderr, "finder_about_patch_ok: byte 0x%lx differs\n", (unsigned long)i);
            return;
        }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ coremenu_nilport_wmgr
 * The CoreMenu transform on a synthetic PEF: code 0x7324 B, a data section that holds the init
 * transition vector (word 1 = the TOC), loader last with the init entry, one relocation block and
 * one export. The real SHA-256 cannot be matched, so the success and wrong-site cases substitute
 * the fork's own hash. */
#define CM_CODE_LEN 0x7324u
#define CM_CODE_OFF 0x80u
#define CM_DATA_OFF 0x73B0u
#define CM_DATA_LEN 0x1F0u
#define CM_TOTAL 0x1004u
#define CM_TOC 0x1D8u
#define CM_INIT_TV 0x1E8u
#define CM_LOADER_OFF (CM_DATA_OFF + CM_DATA_LEN)
#define CM_LOADER_LEN 92u

static const struct { uint32_t off, w; } cm_words[] = {
    { 0x458u, 0x7C0802A6u }, { 0x460u, 0x9421FFB0u }, { 0x484u, 0x480066ADu }, { 0x488u, 0x80410014u },
    { 0x490u, 0x38630114u }, { 0x494u, 0x80C1003Cu }, { 0x498u, 0x39000000u }, { 0x4ACu, 0x48006C85u },
    { 0x4B0u, 0x80410014u }
};

/* The 15 stub words, hand-assembled (written independently of stage4b.c). The slot is the old data
 * total size (0x1004), the TOC is 0x1D8: displacement 0xE2C. The branches: +0x8 over the call,
 * back to 0x498 from 0x7330 and from 0x735C. */
static const uint32_t cm_stub[15] = {
    0x80C1003Cu, 0x28060000u, 0x41820008u, 0x4BFF9168u, 0x90610048u, 0x81820E2Cu, 0x90410014u,
    0x800C0000u, 0x804C0004u, 0x7C0903A6u, 0x4E800421u, 0x80410014u, 0x7C661B78u, 0x80610048u,
    0x4BFF913Cu
};

static void cm_fork(ch_buf *b, int corrupt)
{
    uint8_t *p, *ld;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, CM_LOADER_OFF + CM_LOADER_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put32(p + 12, 1);
    put16(p + 32, 3);
    put16(p + 34, 3);
    ae_sechdr(p + 40, CM_CODE_LEN, CM_CODE_LEN, CM_CODE_LEN, CM_CODE_OFF, 0);
    ae_sechdr(p + 68, CM_TOTAL, CM_DATA_LEN, CM_DATA_LEN, CM_DATA_OFF, 1);
    ae_sechdr(p + 96, CM_LOADER_LEN, CM_LOADER_LEN, CM_LOADER_LEN, CM_LOADER_OFF, 4);
    for (i = 0; i < sizeof cm_words / sizeof cm_words[0]; i++)
        put32(p + CM_CODE_OFF + cm_words[i].off, cm_words[i].w);
    if (corrupt)
        p[CM_CODE_OFF + 0x494u + 3] ^= 0xFF;
    put32(p + CM_DATA_OFF + CM_INIT_TV + 4, CM_TOC); /* init transition vector: code addr 0, TOC */
    ld = p + CM_LOADER_OFF;
    put32(ld + 0, 0xFFFFFFFFu);  /* no main */
    put32(ld + 8, 1);            /* init: data section 1 ... */
    put32(ld + 12, CM_INIT_TV);  /* ... offset 0x1E8 */
    put32(ld + 16, 0xFFFFFFFFu);
    put32(ld + 32, 1);
    put32(ld + 36, 68);
    put32(ld + 40, 68);
    put32(ld + 44, 72);
    put32(ld + 52, 1);
    put16(ld + 56, 1);
    memcpy(ld + 68, "tv", 2);
    put32(ld + 72, 0x00040000u);
    put32(ld + 76, 0x00020000u);
    put32(ld + 80, 2u << 24);
    put16(ld + 88, 1);
}

static void case_coremenu_wrong_hash(void)
{
    ch_buf b, out;
    cm_fork(&b, 0);
    ch_stage4b_test_coremenu_patch(&b, NULL, b.len + 4096, &out);
    g_hook_returned = 1;
}

static void case_coremenu_wrong_bytes(void)
{
    ch_buf b, out;
    char sha[65];
    cm_fork(&b, 1);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_coremenu_patch(&b, sha, b.len + 4096, &out);
    g_hook_returned = 1;
}

/* The grown fork exceeds the file's physical length. */
static void case_coremenu_too_big(void)
{
    ch_buf b, out;
    char sha[65];
    cm_fork(&b, 0);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_coremenu_patch(&b, sha, b.len + 63, &out);
    g_hook_returned = 1;
}

/* Success: the code section grows by 64 B holding the stub, exactly the one site changes (to a
 * branch into the stub), LowMem:LMGetWMgrPort is imported and the data section gains the TOC slot. */
static void case_coremenu_patch_ok(void)
{
    ch_buf b, out;
    char sha[65];
    size_t i, co;
    int lib = 0, sym = 0;
    cm_fork(&b, 0);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_coremenu_patch(&b, sha, b.len + 4096, &out);
    if (get32(out.p + 40 + 8) != CM_CODE_LEN + 64 || get32(out.p + 40 + 16) != CM_CODE_LEN + 64) {
        fprintf(stderr, "coremenu_patch_ok: code section header not grown by 64\n");
        return;
    }
    if (get32(out.p + 68 + 8) != CM_TOTAL + 4) {
        fprintf(stderr, "coremenu_patch_ok: data section total not grown by the TOC slot\n");
        return;
    }
    co = get32(out.p + 40 + 20);
    for (i = 0; i < CM_CODE_LEN; i += 4) {
        uint32_t want = get32(b.p + CM_CODE_OFF + i);
        if (i == 0x494u)
            want = 0x48006E90u; /* b 0x7324 */
        if (get32(out.p + co + i) != want) {
            fprintf(stderr, "coremenu_patch_ok: code word 0x%lx differs\n", (unsigned long)i);
            return;
        }
    }
    for (i = 0; i < 15; i++)
        if (get32(out.p + co + CM_CODE_LEN + 4 * i) != cm_stub[i]) {
            fprintf(stderr, "coremenu_patch_ok: stub word %lu is %08x, want %08x\n", (unsigned long)i,
                    (unsigned)get32(out.p + co + CM_CODE_LEN + 4 * i), (unsigned)cm_stub[i]);
            return;
        }
    for (i = 60; i < 64; i++)
        if (out.p[co + CM_CODE_LEN + i] != 0) {
            fprintf(stderr, "coremenu_patch_ok: stub padding is not zero\n");
            return;
        }
    for (i = 0; i + 14 <= out.len; i++) {
        if (memcmp(out.p + i, "LowMem", 7) == 0)
            lib = 1;
        if (memcmp(out.p + i, "LMGetWMgrPort", 14) == 0)
            sym = 1;
    }
    if (!lib || !sym) {
        fprintf(stderr, "coremenu_patch_ok: LowMem:LMGetWMgrPort import not added\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ menus_divider_leading_hyphen
 * (FBB-18). A synthetic MenusBundle data fork: 0x40 bytes in front of the Menus member (as the
 * cfrg member offset), then a PEF header whose section 0 is a 0x6600 B code section at container
 * offset 0x80, filled with a word pattern that differs everywhere, with the four sites holding the
 * D11E4 words. The real SHA-256 cannot be matched, so the success and wrong-site cases substitute
 * the fork's own hash. The expected "after" words are written out here independently of stage4b.c. */
#define MD_M_OFF 0x40u
#define MD_CODE_OFF 0x80u
#define MD_CODE_LEN 0x6600u
#define MD_M_LEN (MD_CODE_OFF + MD_CODE_LEN)

static const struct { uint32_t off, before[2], after[2]; } md_sites[4] = {
    { 0x1AD0u, { 0xA0830000u, 0x2C04012Du }, { 0x88830001u, 0x2C04002Du } },
    { 0x3E9Cu, { 0xA0830000u, 0x2C04012Du }, { 0x88830001u, 0x2C04002Du } },
    { 0x55ECu, { 0xA0A40000u, 0x2C05012Du }, { 0x88A40001u, 0x2C05002Du } },
    { 0x6578u, { 0xA1060014u, 0x2C88012Du }, { 0x89060015u, 0x2C88002Du } },
};

static void md_fork(ch_buf *b, int corrupt_site)
{
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, MD_M_OFF + MD_M_LEN);
    p = b->p + MD_M_OFF;
    memcpy(p, "Joy!peffpwpc", 12);
    put32(p + 12, 1);
    put16(p + 32, 1);
    put16(p + 34, 1);
    ae_sechdr(p + 40, MD_CODE_LEN, MD_CODE_LEN, MD_CODE_LEN, MD_CODE_OFF, 0);
    for (i = 0; i < MD_CODE_LEN; i += 4)
        put32(p + MD_CODE_OFF + i, 0x60000000u + (uint32_t)i);
    for (i = 0; i < 4; i++) {
        put32(p + MD_CODE_OFF + md_sites[i].off, md_sites[i].before[0]);
        put32(p + MD_CODE_OFF + md_sites[i].off + 4, md_sites[i].before[1]);
    }
    if (corrupt_site >= 0)
        p[MD_CODE_OFF + md_sites[corrupt_site].off + 7] ^= 0x01; /* cmpwi immediate 0x12d -> 0x12c */
}

static void case_menusdiv_wrong_hash(void)
{
    ch_buf b, out;
    md_fork(&b, -1);
    ch_stage4b_test_menus_divider_patch(&b, MD_M_OFF, MD_M_LEN, NULL, &out);
    g_hook_returned = 1;
}

/* the last site (+0x6578) holds other bytes: the whole patch is refused, nothing is written */
static void case_menusdiv_wrong_bytes(void)
{
    ch_buf b, out;
    char sha[65];
    md_fork(&b, 3);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_menus_divider_patch(&b, MD_M_OFF, MD_M_LEN, sha, &out);
    g_hook_returned = 1;
}

/* the first site is wrong: also refused (every site is checked before any is written) */
static void case_menusdiv_wrong_first(void)
{
    ch_buf b, out;
    char sha[65];
    md_fork(&b, 0);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_menus_divider_patch(&b, MD_M_OFF, MD_M_LEN, sha, &out);
    g_hook_returned = 1;
}

/* Success: same length, exactly the four 8-byte windows change, to the expected words. */
static void case_menusdiv_patch_ok(void)
{
    ch_buf b, out;
    char sha[65];
    size_t i, k;
    md_fork(&b, -1);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_menus_divider_patch(&b, MD_M_OFF, MD_M_LEN, sha, &out);
    if (out.len != b.len) {
        fprintf(stderr, "menusdiv_patch_ok: length changed\n");
        return;
    }
    for (i = 0; i < b.len; i++) {
        int in_site = 0;
        for (k = 0; k < 4; k++) {
            size_t s = MD_M_OFF + MD_CODE_OFF + md_sites[k].off;
            if (i >= s && i < s + 8)
                in_site = 1;
        }
        if (!in_site && out.p[i] != b.p[i]) {
            fprintf(stderr, "menusdiv_patch_ok: byte 0x%lx outside the four sites changed\n", (unsigned long)i);
            return;
        }
    }
    for (k = 0; k < 4; k++) {
        size_t s = MD_M_OFF + MD_CODE_OFF + md_sites[k].off;
        if (get32(out.p + s) != md_sites[k].after[0] || get32(out.p + s + 4) != md_sites[k].after[1]) {
            fprintf(stderr, "menusdiv_patch_ok: site %lu holds %08x %08x\n", (unsigned long)k,
                    (unsigned)get32(out.p + s), (unsigned)get32(out.p + s + 4));
            return;
        }
        if (get32(b.p + s) != md_sites[k].before[0]) {
            fprintf(stderr, "menusdiv_patch_ok: the input was modified\n");
            return;
        }
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ interfacelib_newgestaltvalue /
 * draglib_tegethiliteregion (B4 batch 3 Part A). Synthetic loader-only forks from lo_pef_fixture.h:
 * InterfaceLib-shaped (several libraries, a Gestalt entry with 4 symbols, 100 exports) and
 * DragLib-shaped (one `Drag` library, 39 imports, 39 exports). The real SHA-256 cannot be matched,
 * so success and layout cases substitute the fork's own hash. */
static const fx_lib il_libs[3] = { { "Alpha", 30, 0, 0 }, { "Gestalt", 4, 0, 0 }, { "Zeta", 20, 0, 0 } };
static const fx_lib dl_libs[1] = { { "Drag", 39, 0, 0 } };

static void il_fork(ch_buf *b, const char *extra)
{
    fx_build(b, il_libs, 3, 100, 4, extra, 0, 0);
    while (b->len % 16)
        ch_buf_u8(b, 0);
}

static void dl_fork(ch_buf *b, const char *extra)
{
    fx_build(b, dl_libs, 1, 39, 2, extra, 0, 0);
    while (b->len % 16)
        ch_buf_u8(b, 0);
}

static void case_interfacelib_wrong_hash(void)
{
    ch_buf b, out;
    il_fork(&b, NULL);
    ch_stage4b_test_interfacelib_patch(&b, NULL, b.len + 4096, &out);
    g_hook_returned = 1;
}

/* the fork already exports NewGestaltValue */
static void case_interfacelib_wrong_bytes(void)
{
    ch_buf b, out;
    char sha[65];
    il_fork(&b, "NewGestaltValue");
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_interfacelib_patch(&b, sha, b.len + 4096, &out);
    g_hook_returned = 1;
}

static void case_interfacelib_too_big(void)
{
    ch_buf b, out;
    char sha[65];
    il_fork(&b, NULL);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_interfacelib_patch(&b, sha, b.len + 15, &out);
    g_hook_returned = 1;
}

static void case_draglib_wrong_hash(void)
{
    ch_buf b, out;
    dl_fork(&b, NULL);
    ch_stage4b_test_draglib_patch(&b, NULL, b.len + 4096, &out);
    g_hook_returned = 1;
}

/* the member already exports TEGetHiliteRgn */
static void case_draglib_wrong_bytes(void)
{
    ch_buf b, out;
    char sha[65];
    dl_fork(&b, "TEGetHiliteRgn");
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_draglib_patch(&b, sha, b.len + 4096, &out);
    g_hook_returned = 1;
}

static void case_draglib_too_big(void)
{
    ch_buf b, out;
    char sha[65];
    dl_fork(&b, NULL);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_draglib_patch(&b, sha, b.len + 15, &out);
    g_hook_returned = 1;
}

/* Linkage of out, read with the library's tolerant reader: +1 library, +1 import, +1 export, the
 * old entries untouched, and the new triple at the end. */
static int reexport_ok(const char *tag, const ch_buf *in, const ch_buf *out, const char *lib,
                       const char *sym)
{
    ch_pef_linkage a, b;
    char err[160];
    uint32_t i;

    if (ch_pef_linkage_read(in->p, in->len, &a, err, sizeof err) != 0 ||
        ch_pef_linkage_read(out->p, out->len, &b, err, sizeof err) != 0) {
        fprintf(stderr, "%s: linkage read failed: %s\n", tag, err);
        return 0;
    }
    if (b.n_libs != a.n_libs + 1 || b.n_imps != a.n_imps + 1 || b.n_exps != a.n_exps + 1) {
        fprintf(stderr, "%s: counts are not +1\n", tag);
        return 0;
    }
    for (i = 0; i < a.n_libs; i++)
        if (strcmp(a.libs[i].name, b.libs[i].name) != 0 || a.libs[i].first != b.libs[i].first ||
            a.libs[i].count != b.libs[i].count) {
            fprintf(stderr, "%s: old library entry %u changed\n", tag, (unsigned)i);
            return 0;
        }
    if (strcmp(b.libs[a.n_libs].name, lib) != 0 || b.libs[a.n_libs].first != a.n_imps ||
        b.libs[a.n_libs].count != 1 || strcmp(b.imps[a.n_imps].name, sym) != 0 ||
        b.imps[a.n_imps].cls != 2) {
        fprintf(stderr, "%s: new library/import wrong\n", tag);
        return 0;
    }
    for (i = 0; i < a.n_imps; i++)
        if (strcmp(a.imps[i].name, b.imps[i].name) != 0 || a.imps[i].cls != b.imps[i].cls) {
            fprintf(stderr, "%s: old import %u changed\n", tag, (unsigned)i);
            return 0;
        }
    for (i = 0; i < a.n_exps; i++) {
        uint32_t j, hit = 0;
        for (j = 0; j < b.n_exps; j++)
            if (strcmp(a.exps[i].name, b.exps[j].name) == 0 && a.exps[i].cls == b.exps[j].cls)
                hit++;
        if (hit != 1) {
            fprintf(stderr, "%s: old export %s changed or lost\n", tag, a.exps[i].name);
            return 0;
        }
    }
    {
        uint32_t j, hit = 0;
        for (j = 0; j < b.n_exps; j++)
            if (strcmp(sym, b.exps[j].name) == 0 && b.exps[j].cls == 2)
                hit++;
        if (hit != 1) {
            fprintf(stderr, "%s: new export missing\n", tag);
            return 0;
        }
    }
    ch_pef_linkage_free(&a);
    ch_pef_linkage_free(&b);
    return 1;
}

static void case_interfacelib_patch_ok(void)
{
    ch_buf b, out;
    char sha[65];
    il_fork(&b, NULL);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_interfacelib_patch(&b, sha, b.len + 4096, &out);
    if (!reexport_ok("interfacelib_patch_ok", &b, &out, "Gestalt", "NewGestaltValue"))
        return;
    g_hook_returned = 1;
}

static void case_draglib_patch_ok(void)
{
    ch_buf b, out;
    char sha[65];
    dl_fork(&b, NULL);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_draglib_patch(&b, sha, b.len + 4096, &out);
    if (!reexport_ok("draglib_patch_ok", &b, &out, "TextEdit", "TEGetHiliteRgn"))
        return;
    if (out.len % 16 != 0) {
        fprintf(stderr, "draglib_patch_ok: member not 16-aligned\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ system_menus_add
 * A synthetic System resource fork (build_fork: three old resources of two types) gets MENU
 * -16473..-16471. The expected records are typed in here from the classic MENU layout. */
static const uint8_t sm_apple[37] = {
    0x40, 0x59, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFB, 0x01, 0x14, 0x09, 'A', 'b', 'o', 'u', 't', ' ',
    '^', '0', 0xC9, 0, 0, 0, 0, 0x01, '-', 0, 0, 0, 0, 0
};
static const uint8_t sm_file[39] = {
    0x40, 0x58, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0x04, 'F', 'i', 'l', 'e', 0x05, 'C', 'l', 'o',
    's', 'e', 0, 'W', 0, 0, 0x04, 'Q', 'u', 'i', 't', 0, 'Q', 0, 0, 0
};
static const uint8_t sm_edit[72] = {
    0x40, 0x57, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x7B, 0x04, 'E', 'd', 'i', 't', 0x04, 'U', 'n', 'd', 'o', 0,
    'Z', 0, 0, 0x01, '-', 0, 0, 0, 0, 0x03, 'C', 'u', 't', 0, 'X', 0, 0, 0x04, 'C', 'o', 'p', 'y', 0, 'C', 0,
    0, 0x05, 'P', 'a', 's', 't', 'e', 0, 'V', 0, 0, 0x05, 'C', 'l', 'e', 'a', 'r', 0, 0, 0, 0, 0
};

static const uint8_t sm_p1[] = { 1, 2, 3, 4, 5 };
static const uint8_t sm_p2[] = { 9, 8, 7 };
static const uint8_t sm_p3[] = { 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x11 };

/* A fork carrying a MENU resource already (refused) or not (accepted). */
static size_t sm_build(uint8_t **buf, size_t slack, int with_menu)
{
    tf_res r[4] = { { { 'S', 'T', 'R', ' ' }, 128, sm_p1, sizeof sm_p1 },
                    { { 'S', 'T', 'R', ' ' }, 129, sm_p2, sizeof sm_p2 },
                    { { 'c', 'u', 'r', 's' }, -4000, sm_p3, sizeof sm_p3 },
                    { { 'M', 'E', 'N', 'U' }, 5, sm_p2, sizeof sm_p2 } };
    return build_fork(r, with_menu ? 4 : 3, slack, buf);
}

/* Find the data of (type, id) through the fork's own map; returns its length or -1. */
static long sm_find(const uint8_t *f, size_t flen, const char *type, int id, const uint8_t **data)
{
    uint32_t doff = get32(f), moff = get32(f + 4), tl = moff + ((uint32_t)f[moff + 24] << 8 | f[moff + 25]);
    uint32_t nt = ((uint32_t)f[tl] << 8 | f[tl + 1]) + 1, i, j;
    for (i = 0; i < nt; i++) {
        const uint8_t *te = f + tl + 2 + 8 * i;
        uint32_t cnt = ((uint32_t)te[4] << 8 | te[5]) + 1, ro = tl + ((uint32_t)te[6] << 8 | te[7]);
        if (memcmp(te, type, 4) != 0)
            continue;
        for (j = 0; j < cnt; j++) {
            const uint8_t *re = f + ro + 12 * j;
            int rid = (int16_t)((uint32_t)re[0] << 8 | re[1]);
            uint32_t off = ((uint32_t)re[5] << 16) | ((uint32_t)re[6] << 8) | re[7];
            if (rid == id && doff + off + 4 <= flen) {
                *data = f + doff + off + 4;
                return (long)get32(f + doff + off);
            }
        }
    }
    return -1;
}

static void case_sysmenu_wrong_hash(void)
{
    uint8_t *f;
    size_t n = sm_build(&f, 300, 0);
    ch_buf out;
    ch_stage4b_test_system_menus(f, n, NULL, &out);
    g_hook_returned = 1;
}

static void case_sysmenu_has_menu(void)
{
    uint8_t *f;
    size_t n = sm_build(&f, 300, 1);
    char sha[65];
    ch_buf out;
    ch_sha256_hex(f, n, sha);
    ch_stage4b_test_system_menus(f, n, sha, &out);
    g_hook_returned = 1;
}

/* 204 B of growth, 100 B of slack: refused, the fork's length is not allowed to change. */
static void case_sysmenu_too_big(void)
{
    uint8_t *f;
    size_t n = sm_build(&f, 100, 0);
    char sha[65];
    ch_buf out;
    ch_sha256_hex(f, n, sha);
    ch_stage4b_test_system_menus(f, n, sha, &out);
    g_hook_returned = 1;
}

static void case_sysmenu_ok(void)
{
    uint8_t *f;
    size_t n = sm_build(&f, 300, 0), i;
    char sha[65];
    ch_buf out;
    const uint8_t *d;
    static const struct { const char *t; int id; const uint8_t *p; size_t n; } old[3] = {
        { "STR ", 128, sm_p1, sizeof sm_p1 }, { "STR ", 129, sm_p2, sizeof sm_p2 },
        { "curs", -4000, sm_p3, sizeof sm_p3 }
    };
    static const struct { int id; const uint8_t *p; size_t n; } mn[3] = {
        { -16473, sm_apple, sizeof sm_apple }, { -16472, sm_file, sizeof sm_file },
        { -16471, sm_edit, sizeof sm_edit }
    };
    ch_sha256_hex(f, n, sha);
    ch_stage4b_test_system_menus(f, n, sha, &out);
    if (out.len != n) {
        fprintf(stderr, "sysmenu_ok: the fork length changed (%lu -> %lu)\n", (unsigned long)n,
                (unsigned long)out.len);
        return;
    }
    for (i = 0; i < 3; i++)
        if (sm_find(out.p, out.len, old[i].t, old[i].id, &d) != (long)old[i].n ||
            memcmp(d, old[i].p, old[i].n) != 0) {
            fprintf(stderr, "sysmenu_ok: old resource %lu changed\n", (unsigned long)i);
            return;
        }
    for (i = 0; i < 3; i++)
        if (sm_find(out.p, out.len, "MENU", mn[i].id, &d) != (long)mn[i].n ||
            memcmp(d, mn[i].p, mn[i].n) != 0) {
            fprintf(stderr, "sysmenu_ok: MENU %d is wrong or missing\n", mn[i].id);
            return;
        }
    /* header: data grew by 160, map by 44; the map's own copy of the header agrees; no MENU 5 */
    if (get32(out.p + 8) != get32(f + 8) + 160 || get32(out.p + 12) != get32(f + 12) + 44 ||
        get32(out.p + 4) != get32(f + 4) + 160 ||
        memcmp(out.p, out.p + get32(out.p + 4), 16) != 0) {
        fprintf(stderr, "sysmenu_ok: fork header or the map's header copy is wrong\n");
        return;
    }
    if (sm_find(out.p, out.len, "MENU", 5, &d) != -1) {
        fprintf(stderr, "sysmenu_ok: unexpected MENU 5\n");
        return;
    }
    for (i = get32(out.p + 4) + get32(out.p + 12); i < out.len; i++)
        if (out.p[i] != 0) {
            fprintf(stderr, "sysmenu_ok: slack after the map is not zero\n");
            return;
        }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ soundbundle_queue_full_interrupts
 * (FBB-16). A synthetic SoundBundle data fork: section 0 (code) at container offset 0x2110 (as in the
 * real file), 0x7400 B long, a word pattern that differs everywhere, with the two 8-byte windows at
 * code+0x72CC (the queue-full path's bl SetStatusRegister; nop) and code+0x7368 (the normal path's bl
 * to the glue and its TOC reload). The real SHA-256 cannot be matched, so the cases substitute the
 * fork's own hash (input) and the hash of an independently built expected fork (output). */
#define SB_CODE_OFF 0x2110u
#define SB_CODE_LEN 0x7400u
#define SB_SITE 0x72CCu
#define SB_REF 0x7368u

static const uint32_t sb_before[2] = { 0x480050DDu, 0x60000000u };
static const uint32_t sb_after[2] = { 0x48015EBDu, 0x80410014u };
static const uint32_t sb_ref[2] = { 0x48015E21u, 0x80410014u };

static void sb_fork(ch_buf *b, int corrupt)
{
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, SB_CODE_OFF + SB_CODE_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 1);
    put16(p + 34, 1);
    ae_sechdr(p + 40, SB_CODE_LEN, SB_CODE_LEN, SB_CODE_LEN, SB_CODE_OFF, 0);
    for (i = 0; i < SB_CODE_LEN; i += 4)
        put32(p + SB_CODE_OFF + i, 0x60000000u + (uint32_t)i);
    put32(p + SB_CODE_OFF + SB_SITE, sb_before[0]);
    put32(p + SB_CODE_OFF + SB_SITE + 4, sb_before[1]);
    put32(p + SB_CODE_OFF + SB_REF, sb_ref[0]);
    put32(p + SB_CODE_OFF + SB_REF + 4, sb_ref[1]);
    if (corrupt == 1)
        p[SB_CODE_OFF + SB_SITE + 7] ^= 0x01; /* the nop word */
    if (corrupt == 2)
        p[SB_CODE_OFF + SB_REF + 3] ^= 0x04; /* the reference bl no longer reaches the same glue */
}

/* hash of the fork as the op must leave it, built independently (copy + the two after words) */
static void sb_expected_sha(const ch_buf *b, char sha[65])
{
    ch_buf e;
    ch_buf_init(&e);
    ch_buf_put(&e, b->p, b->len);
    put32(e.p + SB_CODE_OFF + SB_SITE, sb_after[0]);
    put32(e.p + SB_CODE_OFF + SB_SITE + 4, sb_after[1]);
    ch_sha256_hex(e.p, e.len, sha);
    ch_buf_free(&e);
}

static void case_soundbundle_wrong_hash(void)
{
    ch_buf b;
    sb_fork(&b, 0);
    ch_stage4b_test_soundbundle_queue_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

static void case_soundbundle_wrong_bytes(void)
{
    ch_buf b;
    char sha[65];
    sb_fork(&b, 1);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_soundbundle_queue_patch(&b, sha, sha);
    g_hook_returned = 1;
}

static void case_soundbundle_wrong_ref(void)
{
    ch_buf b;
    char sha[65];
    sb_fork(&b, 2);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_soundbundle_queue_patch(&b, sha, sha);
    g_hook_returned = 1;
}

/* right bytes, but the result is pinned to another hash (the unpatched fork's): refused */
static void case_soundbundle_wrong_result(void)
{
    ch_buf b;
    char sha[65];
    sb_fork(&b, 0);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_soundbundle_queue_patch(&b, sha, sha);
    g_hook_returned = 1;
}

/* Success: in place, exactly the 8 bytes at code+0x72CC change, to the expected words. */
static void case_soundbundle_patch_ok(void)
{
    ch_buf b, orig;
    char sha_in[65], sha_out[65];
    size_t i, s = SB_CODE_OFF + SB_SITE;
    sb_fork(&b, 0);
    ch_buf_init(&orig);
    ch_buf_put(&orig, b.p, b.len);
    ch_sha256_hex(b.p, b.len, sha_in);
    sb_expected_sha(&b, sha_out);
    ch_stage4b_test_soundbundle_queue_patch(&b, sha_in, sha_out);
    if (b.len != orig.len) {
        fprintf(stderr, "soundbundle_patch_ok: length changed\n");
        return;
    }
    for (i = 0; i < b.len; i++)
        if ((i < s || i >= s + 8) && b.p[i] != orig.p[i]) {
            fprintf(stderr, "soundbundle_patch_ok: byte 0x%lx outside the window changed\n", (unsigned long)i);
            return;
        }
    if (get32(b.p + s) != sb_after[0] || get32(b.p + s + 4) != sb_after[1]) {
        fprintf(stderr, "soundbundle_patch_ok: the window holds %08x %08x\n", (unsigned)get32(b.p + s),
                (unsigned)get32(b.p + s + 4));
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ kernelcore_msg_timer_cancel (failure F-71)
 * A synthetic KernelCore data fork: section 0 (code) at container offset 0x80, 0x60000 B long, a word
 * pattern that differs everywhere, with the three sites of the operation (code+0x4A14: 28 zero bytes, and
 * the two `li r3,1; clrlwi r3,r3,24` pairs at code+0x57644 and code+0x572E0). The real SHA-256 cannot be
 * matched, so the cases substitute the fork's own hash (input) and the hash of an independently built
 * expected fork (output). The expected words are written out here independently of stage4b.c: the three
 * branch words come from kt_branch below, not from ch_ppc_branch. No Apple bytes are in this test. */
#define KT_CODE_OFF 0x80u
#define KT_CODE_LEN 0x60000u
#define KT_STUB 0x4A14u
#define KT_RECV 0x57644u
#define KT_SEND 0x572E0u
#define KT_CANCEL 0xE318u /* CancelSyncTimer, code-relative */

/* b / bl: opcode 18, 24-bit word displacement (signed), AA = 0, LK = link; independent of ch_ppc_branch */
static uint32_t kt_branch(uint32_t from, uint32_t to, int link)
{
    int64_t d = (int64_t)to - (int64_t)from;
    if (d % 4 != 0 || d < -(1 << 25) || d >= (1 << 25)) {
        fprintf(stderr, "kt_branch: displacement %lld cannot be encoded\n", (long long)d);
        exit(2);
    }
    return (18u << 26) | ((uint32_t)(d & 0x03FFFFFC)) | (link ? 1u : 0u);
}

static const uint32_t kt_stub_head[6] = { 0x80A10044u, 0x88C5000Cu, 0x2C060000u, 0x4D820020u, 0x80610038u,
                                          0x8881003Cu };

static void kt_fork(ch_buf *b, int corrupt)
{
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, KT_CODE_OFF + KT_CODE_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 1);
    put16(p + 34, 1);
    ae_sechdr(p + 40, KT_CODE_LEN, KT_CODE_LEN, KT_CODE_LEN, KT_CODE_OFF, 0);
    for (i = 0; i < KT_CODE_LEN; i += 4)
        put32(p + KT_CODE_OFF + i, 0x60000000u + (uint32_t)i);
    for (i = 0; i < 32; i += 4) /* the zero run 0x4A14..0x4A33 */
        put32(p + KT_CODE_OFF + KT_STUB + i, 0);
    put32(p + KT_CODE_OFF + KT_RECV, 0x38600001u);
    put32(p + KT_CODE_OFF + KT_RECV + 4, 0x5463063Eu);
    put32(p + KT_CODE_OFF + KT_SEND, 0x38600001u);
    put32(p + KT_CODE_OFF + KT_SEND + 4, 0x5463063Eu);
    if (corrupt == 1)
        p[KT_CODE_OFF + KT_RECV + 7] ^= 0x01; /* the receive handler's clrlwi */
    if (corrupt == 2)
        p[KT_CODE_OFF + KT_SEND + 3] ^= 0x01; /* the send handler's li */
    if (corrupt == 3)
        p[KT_CODE_OFF + KT_STUB + 27] = 0x04; /* the stub run is not all zero (last byte) */
    if (corrupt == 4)
        p[KT_CODE_OFF + KT_STUB] = 0x01; /* the stub run is not all zero (first byte) */
}

/* expected result, built from the independent words */
static void kt_expected(ch_buf *e, const ch_buf *b)
{
    size_t i;
    ch_buf_init(e);
    ch_buf_put(e, b->p, b->len);
    for (i = 0; i < 6; i++)
        put32(e->p + KT_CODE_OFF + KT_STUB + 4 * i, kt_stub_head[i]);
    put32(e->p + KT_CODE_OFF + KT_STUB + 24, kt_branch(KT_STUB + 24, KT_CANCEL, 0));
    put32(e->p + KT_CODE_OFF + KT_RECV, kt_branch(KT_RECV, KT_STUB, 1));
    put32(e->p + KT_CODE_OFF + KT_RECV + 4, 0x38600001u);
    put32(e->p + KT_CODE_OFF + KT_SEND, kt_branch(KT_SEND, KT_STUB, 1));
    put32(e->p + KT_CODE_OFF + KT_SEND + 4, 0x38600001u);
}

/* all-or-nothing: on a refusal (ch_die) the buffer must be exactly as it was handed over; checked at exit */
static ch_buf g_kt_orig;
static ch_buf *g_kt_live;
static void kt_untouched_atexit(void)
{
    if (g_kt_live && (g_kt_live->len != g_kt_orig.len ||
                      memcmp(g_kt_live->p, g_kt_orig.p, g_kt_orig.len) != 0)) {
        fprintf(stderr, "kct: the refused buffer was modified\n");
        g_hook_returned = 1; /* the verdict then reports "guard did not fire" and fails the case */
    }
}

static void kt_refusal(int corrupt, int bad_hash, int bad_result, int twice)
{
    static ch_buf b;
    char sha[65], other[65];
    kt_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    memset(other, '0', 64);
    other[64] = '\0';
    ch_buf_init(&g_kt_orig);
    ch_buf_put(&g_kt_orig, b.p, b.len);
    g_kt_live = bad_result ? NULL : &b;
    atexit(kt_untouched_atexit);
    if (twice) {
        ch_buf e;
        kt_expected(&e, &b);
        ch_sha256_hex(e.p, e.len, other);
        ch_stage4b_test_kcore_timer(&b, sha, other); /* first run succeeds */
        ch_sha256_hex(b.p, b.len, sha);              /* the patched file is the new "input" */
        ch_buf_free(&g_kt_orig);
        ch_buf_init(&g_kt_orig);
        ch_buf_put(&g_kt_orig, b.p, b.len);
        ch_stage4b_test_kcore_timer(&b, sha, other); /* second run must refuse */
    } else {
        ch_stage4b_test_kcore_timer(&b, bad_hash ? NULL : sha, bad_result ? other : NULL);
    }
    g_hook_returned = 1;
}

static void case_kct_wrong_hash(void) { kt_refusal(0, 1, 0, 0); }
static void case_kct_wrong_recv(void) { kt_refusal(1, 0, 0, 0); }
static void case_kct_wrong_send(void) { kt_refusal(2, 0, 0, 0); }
static void case_kct_wrong_stub_last(void) { kt_refusal(3, 0, 0, 0); }
static void case_kct_wrong_stub_first(void) { kt_refusal(4, 0, 0, 0); }
/* right bytes but the result is pinned to another hash: refused. The in-memory buffer is already patched
 * when this check fires; the apply function dies before writing the fork back (the next case is the
 * exit-time check of the buffer for the refusals that fire before any write). */
static void case_kct_twice(void) { kt_refusal(0, 0, 0, 1); }
static void case_kct_wrong_result(void) { kt_refusal(0, 0, 1, 0); }

static void case_kct_patch_ok(void)
{
    ch_buf b, e;
    char sha_in[65], sha_out[65];
    size_t i, diff = 0;
    kt_fork(&b, 0);
    kt_expected(&e, &b);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_kcore_timer(&b, sha_in, sha_out);
    if (b.len != e.len || memcmp(b.p, e.p, e.len) != 0) {
        fprintf(stderr, "kct_patch_ok: the result is not the expected fork\n");
        return;
    }
    {
        ch_buf orig;
        kt_fork(&orig, 0);
        for (i = 0; i < b.len; i++)
            if (b.p[i] != orig.p[i]) {
                size_t c = i - KT_CODE_OFF;
                if (!((c >= KT_STUB && c < KT_STUB + 28) || (c >= KT_RECV && c < KT_RECV + 8) ||
                      (c >= KT_SEND && c < KT_SEND + 8))) {
                    fprintf(stderr, "kct_patch_ok: byte at code+0x%lx outside the sites changed\n",
                            (unsigned long)c);
                    return;
                }
                diff++;
            }
        if (diff == 0 || diff > 44) {
            fprintf(stderr, "kct_patch_ok: %lu bytes differ (expected 1..44)\n", (unsigned long)diff);
            return;
        }
        /* the four bytes after the stub stay zero */
        for (i = 28; i < 32; i++)
            if (b.p[KT_CODE_OFF + KT_STUB + i] != 0) {
                fprintf(stderr, "kct_patch_ok: the padding after the stub changed\n");
                return;
            }
    }
    g_hook_returned = 1;
}

/* independent recomputation of the three branch words, and of what they mean */
static void case_kct_branch_words(void)
{
    ch_buf b, e;
    uint32_t w_stub = kt_branch(KT_STUB + 24, KT_CANCEL, 0);
    uint32_t w_recv = kt_branch(KT_RECV, KT_STUB, 1);
    uint32_t w_send = kt_branch(KT_SEND, KT_STUB, 1);
    int32_t li;

    if (w_stub != 0x480098ECu || w_recv != 0x4BFAD3D1u || w_send != 0x4BFAD735u) {
        fprintf(stderr, "kct_branch_words: %08x %08x %08x\n", (unsigned)w_stub, (unsigned)w_recv,
                (unsigned)w_send);
        return;
    }
    /* decode the patched fork: each branch lands where it must */
    kt_fork(&b, 0);
    kt_expected(&e, &b);
    li = (int32_t)(get32(e.p + KT_CODE_OFF + KT_RECV) & 0x03FFFFFCu);
    if (li & 0x02000000)
        li -= 0x04000000;
    if ((uint32_t)((int32_t)KT_RECV + li) != KT_STUB || (get32(e.p + KT_CODE_OFF + KT_RECV) & 3u) != 1u) {
        fprintf(stderr, "kct_branch_words: receive bl does not reach the stub\n");
        return;
    }
    li = (int32_t)(get32(e.p + KT_CODE_OFF + KT_SEND) & 0x03FFFFFCu);
    if (li & 0x02000000)
        li -= 0x04000000;
    if ((uint32_t)((int32_t)KT_SEND + li) != KT_STUB || (get32(e.p + KT_CODE_OFF + KT_SEND) & 3u) != 1u) {
        fprintf(stderr, "kct_branch_words: send bl does not reach the stub\n");
        return;
    }
    /* the runtime addresses, checked by the compiler (as an "if" this is MSVC's C4127) */
#if KT_CANCEL + 0xC0002000u != 0xC0010318u || KT_RECV + 0xC0002000u != 0xC0059644u || \
    KT_SEND + 0xC0002000u != 0xC00592E0u
#error "kct_branch_words: runtime addresses"
#endif
    g_hook_returned = 1;
}

/* the real file (COPLAND_TEST_KERNELCORE_EVNT: KernelCore as kernelcore_evnt_max leaves it; not in the
 * repository): skipped cleanly when the variable or the file is missing. runs: 1 = patch it and check the
 * exact hash and that only the three sites changed; 2 = patch twice (the second run must refuse). */
static void kt_real(int runs)
{
    const char *path = getenv("COPLAND_TEST_KERNELCORE_EVNT");
    uint8_t tmp[4096];
    ch_buf d, o;
    size_t n, i, diff = 0;
    char sha[65];
    FILE *f;

    f = path ? fopen(path, "rb") : NULL;
    if (!f) {
        printf("SKIP kernelcore timer real: COPLAND_TEST_KERNELCORE_EVNT not set or file missing\n");
        g_skipped = 1;
        g_hook_returned = 1;
        return;
    }
    ch_buf_init(&d);
    while ((n = fread(tmp, 1, sizeof tmp, f)) > 0)
        ch_buf_put(&d, tmp, n);
    fclose(f);
    ch_buf_init(&o);
    ch_buf_put(&o, d.p, d.len);
    ch_stage4b_test_kcore_timer(&d, NULL, NULL);
    if (runs == 2) {
        ch_stage4b_test_kcore_timer(&d, NULL, NULL);
        g_hook_returned = 1;
        return;
    }
    ch_sha256_hex(d.p, d.len, sha);
    if (d.len != o.len || strcmp(sha, "59ceddafb8debdfba34859f94eee524013e1d7be024066ab921667aa9ac29e19") != 0) {
        fprintf(stderr, "kct_real_ok: size or hash of the result is not the expected one (%s)\n", sha);
        return;
    }
    {
        uint32_t co = get32(o.p + 40 + 20);
        for (i = 0; i < d.len; i++)
            if (d.p[i] != o.p[i]) {
                size_t c = i - co;
                if (i < co || !((c >= KT_STUB && c < KT_STUB + 28) || (c >= KT_RECV && c < KT_RECV + 8) ||
                                (c >= KT_SEND && c < KT_SEND + 8))) {
                    fprintf(stderr, "kct_real_ok: byte 0x%lx outside the sites changed\n", (unsigned long)i);
                    return;
                }
                diff++;
            }
    }
    if (diff == 0 || diff > 44) {
        fprintf(stderr, "kct_real_ok: %lu bytes differ\n", (unsigned long)diff);
        return;
    }
    printf("kct_real_ok: %lu bytes differ, sha256 %s\n", (unsigned long)diff, sha);
    ch_buf_free(&d);
    ch_buf_free(&o);
    g_hook_returned = 1;
}
static void case_kct_real_ok(void) { kt_real(1); }
static void case_kct_real_twice(void) { kt_real(2); }

/* ------------------------------------------------------------------ memory_purge_debugger_and_memazerr
 * (FBB-19 fix C + memAZErr). A synthetic Memory data fork: section 0 (code) at container offset 0x80, 0x10000 B
 * long, a word pattern that differs everywhere, with the five anchor words (code+0xFAA8, the first and last
 * word of the SetPtrSize block at +0x29A4/+0x2A0C and of the PtrZone block at +0x2C6C/+0x2CD4). The expected
 * new words are written out here independently of stage4b.c (offsets and values from the owner's fix C). The
 * real SHA-256 cannot be matched, so the cases substitute the fork's own hash (input) and the hash of an
 * independently built expected fork (output). */
#define MP_CODE_OFF 0x80u
#define MP_CODE_LEN 0x10000u
#define MP_PURGE 0xFAA8u
#define MP_SETPTR 0x29A4u
#define MP_PTRZONE 0x2C6Cu

static const uint32_t mp_setptr_head[13] = { 0x80610078u, 0x48003CF5u, 0x2C030000u, 0x40820060u, 0x80610078u,
                                             0x48003E05u, 0x2C030000u, 0x40820050u, 0x48013B0Du, 0x80410014u,
                                             0x3860FF8Fu, 0xB061003Cu, 0x4800021Cu };
static const uint32_t mp_ptrzone_head[15] = { 0x8061006Cu, 0x48003A2Du, 0x2C030000u, 0x40820060u, 0x8061006Cu,
                                              0x48003B3Du, 0x2C030000u, 0x40820050u, 0x48013845u, 0x80410014u,
                                              0x38600000u, 0x90610038u, 0x3860FF8Fu, 0xB0610040u, 0x48000094u };

static void mp_fork(ch_buf *b, int corrupt)
{
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, MP_CODE_OFF + MP_CODE_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 1);
    put16(p + 34, 1);
    ae_sechdr(p + 40, MP_CODE_LEN, MP_CODE_LEN, MP_CODE_LEN, MP_CODE_OFF, 0);
    for (i = 0; i < MP_CODE_LEN; i += 4)
        put32(p + MP_CODE_OFF + i, 0x7C000000u + (uint32_t)i);
    put32(p + MP_CODE_OFF + MP_PURGE, 0x39600004u);
    put32(p + MP_CODE_OFF + MP_SETPTR, 0x4800E275u);
    put32(p + MP_CODE_OFF + MP_SETPTR + 4 * 26, 0x480001E4u);
    put32(p + MP_CODE_OFF + MP_PTRZONE, 0x4800DFADu);
    put32(p + MP_CODE_OFF + MP_PTRZONE + 4 * 26, 0x48000064u);
    if (corrupt == 1)
        p[MP_CODE_OFF + MP_PURGE + 3] ^= 0x01;
    if (corrupt == 2)
        p[MP_CODE_OFF + MP_SETPTR + 4 * 26 + 3] ^= 0x01; /* last word of the SetPtrSize block */
    if (corrupt == 3)
        p[MP_CODE_OFF + MP_PTRZONE + 3] ^= 0x01; /* first word of the PtrZone block */
}

static void mp_expected(ch_buf *e, const ch_buf *b)
{
    size_t i;
    ch_buf_init(e);
    ch_buf_put(e, b->p, b->len);
    put32(e->p + MP_CODE_OFF + MP_PURGE, 0x39600000u);
    for (i = 0; i < 27; i++) {
        put32(e->p + MP_CODE_OFF + MP_SETPTR + 4 * i, i < 13 ? mp_setptr_head[i] : 0x60000000u);
        put32(e->p + MP_CODE_OFF + MP_PTRZONE + 4 * i, i < 15 ? mp_ptrzone_head[i] : 0x60000000u);
    }
}

static void case_mempurge_wrong_hash(void)
{
    ch_buf b;
    mp_fork(&b, 0);
    ch_stage4b_test_memory_purge_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

static void case_mempurge_wrong_bytes(void)
{
    ch_buf b;
    char sha[65];
    mp_fork(&b, 1);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_memory_purge_patch(&b, sha, sha);
    g_hook_returned = 1;
}

static void case_mempurge_wrong_last(void)
{
    ch_buf b;
    char sha[65];
    mp_fork(&b, 2);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_memory_purge_patch(&b, sha, sha);
    g_hook_returned = 1;
}

static void case_mempurge_wrong_first(void)
{
    ch_buf b;
    char sha[65];
    mp_fork(&b, 3);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_memory_purge_patch(&b, sha, sha);
    g_hook_returned = 1;
}

/* right bytes, but the result is pinned to another hash (the unpatched fork's): refused */
static void case_mempurge_wrong_result(void)
{
    ch_buf b;
    char sha[65];
    mp_fork(&b, 0);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_memory_purge_patch(&b, sha, sha);
    g_hook_returned = 1;
}

/* Success: in place, same length, exactly the expected words change. */
static void case_mempurge_patch_ok(void)
{
    ch_buf b, e;
    char sha_in[65], sha_out[65];
    mp_fork(&b, 0);
    mp_expected(&e, &b);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_memory_purge_patch(&b, sha_in, sha_out);
    if (b.len != e.len || memcmp(b.p, e.p, b.len) != 0) {
        fprintf(stderr, "mempurge_patch_ok: the patched fork differs from the expected one\n");
        return;
    }
    g_hook_returned = 1;
}

/* The real files: the Memory data fork extracted from the pm7500 golden (build/fbb19_op/Memory.in.pef) must
 * patch to the owner's build/fbb19/Memory.fixC.pef with the REAL pinned hashes. Skipped cleanly (passes)
 * when either file is missing (they are scratch files, not in the repository; CI and Windows have none). */
static void case_mempurge_real_ok(void)
{
    static const char *const in_rel = "/build/fbb19_op/Memory.in.pef";
    static const char *const ref_rel = "/build/fbb19/Memory.fixC.pef";
    char pin[1024], pref[1024];
    FILE *fi, *fr;
    ch_buf b, r;
    size_t n;
    uint8_t tmp[4096];

    snprintf(pin, sizeof pin, "%s%s", GOLDENPATCH_SOURCE_ROOT, in_rel);
    snprintf(pref, sizeof pref, "%s%s", GOLDENPATCH_SOURCE_ROOT, ref_rel);
    fi = fopen(pin, "rb");
    fr = fopen(pref, "rb");
    if (!fi || !fr) {
        printf("SKIP mempurge_real_ok: %s or %s missing\n", pin, pref);
        g_skipped = 1;
        if (fi)
            fclose(fi);
        if (fr)
            fclose(fr);
        g_hook_returned = 1;
        return;
    }
    ch_buf_init(&b);
    ch_buf_init(&r);
    while ((n = fread(tmp, 1, sizeof tmp, fi)) > 0)
        ch_buf_put(&b, tmp, n);
    while ((n = fread(tmp, 1, sizeof tmp, fr)) > 0)
        ch_buf_put(&r, tmp, n);
    fclose(fi);
    fclose(fr);
    ch_stage4b_test_memory_purge_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "mempurge_real_ok: result differs from Memory.fixC.pef\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ files_getdiraccess_quiet_refusal
 * (F-39). A synthetic Files data fork: section 0 (code) at container offset 0x80, 0x10000 B long, a word
 * pattern that differs everywhere, with the ten words of each "Not implemented" branch from code+0xB604 (sync)
 * and code+0xB704 (async). The expected new words are written out here independently of stage4b.c. The real
 * SHA-256 cannot be matched, so the cases substitute the fork's own hash (input) and the hash of an independently
 * built expected fork (output). */
#define GD_CODE_OFF 0x80u
#define GD_CODE_LEN 0x10000u

/* corrupt: 0 none; 1 the sync patched word; 2 the async patched word; 3 a sync flag word; 4 the last async
 * context word */
static void gd_fork(ch_buf *b, int corrupt)
{
    static const struct {
        uint32_t at, word;
    } words[] = {
        { 0xB604, 0x38800000u }, { 0xB608, 0x2C840000u }, { 0xB60C, 0x4086002Cu }, { 0xB610, 0x8062FDF4u },
        { 0xB614, 0x30634D44u }, { 0xB618, 0x4801A611u }, { 0xB61C, 0x80410014u }, { 0xB620, 0x80610078u },
        { 0xB624, 0x3880FFCEu }, { 0xB628, 0xB0830010u },
        { 0xB704, 0x38800000u }, { 0xB708, 0x2C840000u }, { 0xB70C, 0x4086002Cu }, { 0xB710, 0x8062FDF4u },
        { 0xB714, 0x30634D9Cu }, { 0xB718, 0x4801A511u }, { 0xB71C, 0x80410014u }, { 0xB720, 0x80610058u },
        { 0xB724, 0x3880FFCEu }, { 0xB728, 0xB0830010u }
    };
    static const uint32_t bad[] = { 0, 0xB610, 0xB710, 0xB608, 0xB728 };
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, GD_CODE_OFF + GD_CODE_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 1);
    put16(p + 34, 1);
    ae_sechdr(p + 40, GD_CODE_LEN, GD_CODE_LEN, GD_CODE_LEN, GD_CODE_OFF, 0);
    for (i = 0; i < GD_CODE_LEN; i += 4)
        put32(p + GD_CODE_OFF + i, 0x7C000000u + (uint32_t)i);
    for (i = 0; i < sizeof words / sizeof words[0]; i++)
        put32(p + GD_CODE_OFF + words[i].at, words[i].word);
    if (corrupt)
        p[GD_CODE_OFF + bad[corrupt] + 3] ^= 0x01;
}

static void gd_expected(ch_buf *e, const ch_buf *b)
{
    ch_buf_init(e);
    ch_buf_put(e, b->p, b->len);
    put32(e->p + GD_CODE_OFF + 0xB610u, 0x48000010u);
    put32(e->p + GD_CODE_OFF + 0xB710u, 0x48000010u);
}

static void gd_corrupt_case(int corrupt)
{
    ch_buf b;
    char sha[65];
    gd_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_files_getdiraccess_patch(&b, sha, sha);
    g_hook_returned = 1;
}

static void case_getdiraccess_wrong_hash(void)
{
    ch_buf b;
    gd_fork(&b, 0);
    ch_stage4b_test_files_getdiraccess_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

static void case_getdiraccess_wrong_bytes(void) { gd_corrupt_case(1); }
static void case_getdiraccess_wrong_last(void) { gd_corrupt_case(2); }
static void case_getdiraccess_wrong_flag(void) { gd_corrupt_case(3); }
static void case_getdiraccess_wrong_tail(void) { gd_corrupt_case(4); }

/* right bytes, but the result is pinned to another hash (the unpatched fork's): refused */
static void case_getdiraccess_wrong_result(void)
{
    ch_buf b;
    char sha[65];
    gd_fork(&b, 0);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_files_getdiraccess_patch(&b, sha, sha);
    g_hook_returned = 1;
}

/* Success: in place, same length, exactly the two words change. */
static void case_getdiraccess_patch_ok(void)
{
    ch_buf b, e;
    char sha_in[65], sha_out[65];
    gd_fork(&b, 0);
    gd_expected(&e, &b);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_files_getdiraccess_patch(&b, sha_in, sha_out);
    if (b.len != e.len || memcmp(b.p, e.p, b.len) != 0) {
        fprintf(stderr, "getdiraccess_patch_ok: the patched fork differs from the expected one\n");
        return;
    }
    g_hook_returned = 1;
}

/* The real files: the Files data fork from the pm7500 golden (build/f39/Files.d11e4.pef) must patch to
 * build/f39/Files.quiet.pef with the REAL pinned hashes. Skipped cleanly (passes) when either file is
 * missing (they are scratch files, not in the repository; CI and Windows have none). */
static void case_getdiraccess_real_ok(void)
{
    static const char *const in_rel = "/build/f39/Files.d11e4.pef";
    static const char *const ref_rel = "/build/f39/Files.quiet.pef";
    char pin[1024], pref[1024];
    FILE *fi, *fr;
    ch_buf b, r;
    size_t n;
    uint8_t tmp[4096];

    snprintf(pin, sizeof pin, "%s%s", GOLDENPATCH_SOURCE_ROOT, in_rel);
    snprintf(pref, sizeof pref, "%s%s", GOLDENPATCH_SOURCE_ROOT, ref_rel);
    fi = fopen(pin, "rb");
    fr = fopen(pref, "rb");
    if (!fi || !fr) {
        printf("SKIP getdiraccess_real_ok: %s or %s missing\n", pin, pref);
        g_skipped = 1;
        if (fi)
            fclose(fi);
        if (fr)
            fclose(fr);
        g_hook_returned = 1;
        return;
    }
    ch_buf_init(&b);
    ch_buf_init(&r);
    while ((n = fread(tmp, 1, sizeof tmp, fi)) > 0)
        ch_buf_put(&b, tmp, n);
    while ((n = fread(tmp, 1, sizeof tmp, fr)) > 0)
        ch_buf_put(&r, tmp, n);
    fclose(fi);
    fclose(fr);
    ch_stage4b_test_files_getdiraccess_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "getdiraccess_real_ok: result differs from Files.quiet.pef\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ fscommon_mapped_eof_growth and
 * coreresources_exact_length (FBB-20). Synthetic data forks: a word pattern that differs everywhere with
 * the old words at their sites. All words below are written out independently of stage4b.c. The real
 * SHA-256 cannot be matched, so the cases substitute the fork's own hash (input) and the hash of an
 * independently built expected fork (output). */
#define EG_CODE_OFF 0x80u
#define EG_CODE_LEN 0x10000u
#define EG_SITE 0xA600u

static const uint32_t eg_before[9] = { 0x80A10098u, 0x38A5002Cu, 0x80C5002Cu, 0x38E00800u, 0x60E70400u,
                                       0x7CC63838u, 0x28060000u, 0x41820074u, 0x81010044u };
static const uint32_t eg_after[9] = { 0x81010044u, 0x81280060u, 0x8129002Cu, 0x71290002u, 0x41820080u,
                                      0x80A10098u, 0x80C50058u, 0x70C60C00u, 0x41820070u };

static void eg_fork(ch_buf *b, int corrupt)
{
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, EG_CODE_OFF + EG_CODE_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 1);
    put16(p + 34, 1);
    ae_sechdr(p + 40, EG_CODE_LEN, EG_CODE_LEN, EG_CODE_LEN, EG_CODE_OFF, 0);
    for (i = 0; i < EG_CODE_LEN; i += 4)
        put32(p + EG_CODE_OFF + i, 0x7C000000u + (uint32_t)i);
    for (i = 0; i < 9; i++)
        put32(p + EG_CODE_OFF + EG_SITE + 4 * i, eg_before[i]);
    if (corrupt == 1)
        p[EG_CODE_OFF + EG_SITE + 3] ^= 0x01; /* the first word */
    if (corrupt == 2)
        p[EG_CODE_OFF + EG_SITE + 35] ^= 0x01; /* the last word */
}

static void eg_case(int corrupt, int real_sha_in)
{
    ch_buf b;
    char sha[65];
    eg_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_fscommon_eof_growth_patch(&b, real_sha_in ? NULL : sha, real_sha_in ? NULL : sha);
    g_hook_returned = 1;
}

static void case_eofgrow_wrong_hash(void) { eg_case(0, 1); }
static void case_eofgrow_wrong_bytes(void) { eg_case(1, 0); }
static void case_eofgrow_wrong_last(void) { eg_case(2, 0); }
/* right words, but the result is pinned to the unpatched fork's hash */
static void case_eofgrow_wrong_result(void) { eg_case(0, 0); }

static void case_eofgrow_patch_ok(void)
{
    ch_buf b, e;
    char sha_in[65], sha_out[65];
    size_t i;
    eg_fork(&b, 0);
    ch_buf_init(&e);
    ch_buf_put(&e, b.p, b.len);
    for (i = 0; i < 9; i++)
        put32(e.p + EG_CODE_OFF + EG_SITE + 4 * i, eg_after[i]);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_fscommon_eof_growth_patch(&b, sha_in, sha_out);
    if (b.len != e.len || memcmp(b.p, e.p, b.len) != 0) {
        fprintf(stderr, "eofgrow_patch_ok: the patched fork differs from the expected one\n");
        return;
    }
    g_hook_returned = 1;
}

/* Synthetic CoreResources: code section 0x24F7F long at container offset 0x80, a data section behind it
 * (the cfrg member ends with it) and a 32-byte second member after the first. */
#define CL_CODE_OFF 0x80u
#define CL_CODE_LEN 0x24F7Fu
#define CL_DATA_OFF 0x25000u
#define CL_M_LEN (CL_DATA_OFF + 0x40u)
#define CL_LEN (CL_M_LEN + 0x20u)
#define CL_GROW 144u
#define CL_STUB 0x24F80u

static const uint32_t cl_before[18] = {
    0x38600000u, 0x907D00B8u, 0x807D0118u, 0x80630060u, 0x907D00BCu, 0x807D0118u, 0x80630054u, 0x309D00B8u,
    0x30BD00C0u, 0x4800129Du, 0x80410014u, 0x907D00CCu, 0x807D0118u, 0x88630074u, 0x28830000u, 0x40860014u,
    0x807D0118u, 0x80630054u
};
static const uint32_t cl_window[18] = {
    0x80DD0118u, 0x88060077u, 0x28800000u, 0x41860024u, 0x38000000u, 0x901D00B8u, 0x80060060u, 0x901D00BCu,
    0x80660054u, 0x309D00B8u, 0x30BD00C0u, 0x48001295u, 0x80410014u, 0x80DD0118u, 0x88660074u, 0x28830000u,
    0x40860010u, 0x80660054u
};
static const uint32_t cl_stub[32] = {
    0x83E10068u, 0x881F0077u, 0x28000000u, 0x41820070u, 0x7C7E1B78u, 0x9421FFB0u, 0x807F0028u, 0x28030000u,
    0x41820054u, 0x38800002u, 0x38A10038u, 0x4BFDEF85u, 0x2C030000u, 0x40820040u, 0x80010038u, 0x809F0060u,
    0x7C002040u, 0x40800030u, 0x90810044u, 0x38000000u, 0x90010040u, 0x807F0054u, 0x38810040u, 0x38A10048u,
    0x4BFF5895u, 0x80410014u, 0x2C1E0000u, 0x40820008u, 0x7C7E1B78u, 0x7FC3F378u, 0x38210050u, 0x4BFF2070u
};

static const uint32_t cl_attr_before[14] = {
    0x80610088u, 0x4BFFD291u, 0x80610088u, 0x80830078u, 0x8861008Cu, 0x98640016u, 0x80610088u, 0x38800001u,
    0x4BFFF1CDu, 0x80610088u, 0x4BFFD385u, 0x387D0000u, 0x80810050u, 0x90810058u
};
static const uint32_t cl_attr_after[14] = {
    0x80610088u, 0x4BFFD291u, 0x80610088u, 0x80830078u, 0x88A1008Cu, 0x88040016u, 0x7C002840u, 0x41820010u,
    0x98A40016u, 0x38000001u, 0x98030077u, 0x4BFFD381u, 0x387D0000u, 0x93A10058u
};

/* corrupt: 0 none, 1 first window word, 2 last window word, 3 the +0x17068 word, 4 +0x3F30, 5 +0x1A874,
 * 6 first and 7 last word of the attribute window */
static void cl_fork(ch_buf *b, int corrupt)
{
    static const uint32_t bad_at[8] = { 0, 0x195B4u, 0x195F8u, 0x17068u, 0x3F30u, 0x1A874u, 0x167BCu, 0x167F0u };
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, CL_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, CL_CODE_LEN, CL_CODE_LEN, CL_CODE_LEN, CL_CODE_OFF, 0);
    ae_sechdr(p + 68, 0x40, 0x40, 0x40, CL_DATA_OFF, 1);
    for (i = 0; i + 4 <= CL_CODE_LEN; i += 4)
        put32(p + CL_CODE_OFF + i, 0x7C000000u + (uint32_t)i);
    for (i = CL_DATA_OFF; i < CL_LEN; i++)
        p[i] = (uint8_t)(i * 7u);
    for (i = 0; i < 18; i++)
        put32(p + CL_CODE_OFF + 0x195B4u + 4 * i, cl_before[i]);
    for (i = 0; i < 14; i++)
        put32(p + CL_CODE_OFF + 0x167BCu + 4 * i, cl_attr_before[i]);
    put32(p + CL_CODE_OFF + 0x17068u, 0x48000004u);
    put32(p + CL_CODE_OFF + 0x3F30u, 0x7C0802A6u);
    put32(p + CL_CODE_OFF + 0x1A874u, 0x818201BCu);
    if (corrupt)
        p[CL_CODE_OFF + bad_at[corrupt] + 3] ^= 0x01;
}

/* The expected fork, built by hand: CL_GROW bytes inserted at the end of the code section. */
static void cl_expected(ch_buf *e, const ch_buf *b)
{
    const size_t end = CL_CODE_OFF + CL_CODE_LEN;
    size_t i;
    ch_buf_init(e);
    ch_buf_put(e, b->p, end);
    ch_buf_zero(e, CL_GROW);
    ch_buf_put(e, b->p + end, b->len - end);
    for (i = 8; i <= 16; i += 4)
        put32(e->p + 40 + i, CL_CODE_LEN + CL_GROW);
    put32(e->p + 68 + 20, CL_DATA_OFF + CL_GROW);
    for (i = 0; i < 18; i++)
        put32(e->p + CL_CODE_OFF + 0x195B4u + 4 * i, cl_window[i]);
    for (i = 0; i < 14; i++)
        put32(e->p + CL_CODE_OFF + 0x167BCu + 4 * i, cl_attr_after[i]);
    put32(e->p + CL_CODE_OFF + 0x17068u, 0x4800DF18u);
    for (i = 0; i < 32; i++)
        put32(e->p + CL_CODE_OFF + CL_STUB + 4 * i, cl_stub[i]);
}

static void cl_case(int corrupt, int real_sha_in)
{
    ch_buf b, out;
    char sha[65];
    cl_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_coreres_exact_length_patch(&b, CL_M_LEN, real_sha_in ? NULL : sha,
                                               real_sha_in ? NULL : sha, &out);
    g_hook_returned = 1;
}

static void case_exactlen_wrong_hash(void) { cl_case(0, 1); }
static void case_exactlen_wrong_bytes(void) { cl_case(1, 0); }
static void case_exactlen_wrong_last(void) { cl_case(2, 0); }
static void case_exactlen_wrong_update(void) { cl_case(3, 0); }
static void case_exactlen_wrong_getlen(void) { cl_case(4, 0); }
static void case_exactlen_wrong_glue(void) { cl_case(5, 0); }
static void case_exactlen_wrong_attr_first(void) { cl_case(6, 0); }
static void case_exactlen_wrong_attr_last(void) { cl_case(7, 0); }
static void case_exactlen_wrong_result(void) { cl_case(0, 0); }

static void case_exactlen_patch_ok(void)
{
    ch_buf b, e, out;
    char sha_in[65], sha_out[65];
    cl_fork(&b, 0);
    cl_expected(&e, &b);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_coreres_exact_length_patch(&b, CL_M_LEN, sha_in, sha_out, &out);
    if (out.len != e.len || memcmp(out.p, e.p, out.len) != 0) {
        fprintf(stderr, "exactlen_patch_ok: the patched fork differs from the expected one\n");
        return;
    }
    g_hook_returned = 1;
}

/* Read the two scratch files (not in the repository; CI and Windows have none). Returns 0, and marks the
 * case passed with a SKIP line, when either is missing. */
static int fbb20_read_pair(const char *name, const char *in_rel, const char *ref_rel, ch_buf *b, ch_buf *r)
{
    char pin[1024], pref[1024];
    FILE *fi, *fr;
    size_t n;
    uint8_t tmp[4096];

    snprintf(pin, sizeof pin, "%s%s", GOLDENPATCH_SOURCE_ROOT, in_rel);
    snprintf(pref, sizeof pref, "%s%s", GOLDENPATCH_SOURCE_ROOT, ref_rel);
    fi = fopen(pin, "rb");
    fr = fopen(pref, "rb");
    if (!fi || !fr) {
        printf("SKIP %s: %s or %s missing\n", name, pin, pref);
        g_skipped = 1;
        if (fi)
            fclose(fi);
        if (fr)
            fclose(fr);
        g_hook_returned = 1;
        return 0;
    }
    ch_buf_init(b);
    ch_buf_init(r);
    while ((n = fread(tmp, 1, sizeof tmp, fi)) > 0)
        ch_buf_put(b, tmp, n);
    while ((n = fread(tmp, 1, sizeof tmp, fr)) > 0)
        ch_buf_put(r, tmp, n);
    fclose(fi);
    fclose(fr);
    return 1;
}

static void case_eofgrow_real_ok(void)
{
    ch_buf b, r;
    if (!fbb20_read_pair("eofgrow_real_ok", "/build/fbb20/p1/FSCommon.staged.pef",
                         "/build/fbb20/p1/FSCommon.p1.pef", &b, &r))
        return;
    ch_stage4b_test_fscommon_eof_growth_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "eofgrow_real_ok: result differs from FSCommon.p1.pef\n");
        return;
    }
    g_hook_returned = 1;
}

/* member 0 of the real fork is 0x28280 B (its cfrg entry); member 1 (448 B) follows it */
static void case_exactlen_real_ok(void)
{
    ch_buf b, r, out;
    if (!fbb20_read_pair("exactlen_real_ok", "/build/fbb20/p2/CoreResources.f33.pef",
                         "/build/fbb20/p2/CoreResources.b7c.pef", &b, &r))
        return;
    ch_stage4b_test_coreres_exact_length_patch(&b, 0x28280u, NULL, NULL, &out);
    if (out.len != r.len || memcmp(out.p, r.p, out.len) != 0) {
        fprintf(stderr, "exactlen_real_ok: result differs from CoreResources.b7c.pef\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ appleeventslib_null_target (F-40).
 * A synthetic AppleEventsLib data fork: the code section at container offset 0x80, a word pattern that differs
 * everywhere, and the 32 old words at code+0x4EE8. The words are written out independently of stage4b.c. The
 * real SHA-256 cannot be matched, so the cases substitute the fork's own hash (input) and the hash of an
 * independently built expected fork (output). */
#define AN_CODE_OFF 0x80u
#define AN_CODE_LEN 0x7B3Cu
#define AN_SITE 0x4EE8u

static const uint32_t an_before[32] = {
    0x60000000u, 0x80610070u, 0x38810038u, 0x4BFFCBA9u, 0x60000000u, 0x90610040u, 0x80810040u, 0x2C040000u,
    0x41820010u, 0x80610040u, 0x7C630734u, 0x48000074u, 0x80610068u, 0x8081006Cu, 0x38A10038u, 0xA8C10076u,
    0x80E10078u, 0x39010044u, 0x480023B5u, 0x80410014u, 0x90610040u, 0x80810040u, 0x2C040000u, 0x40820030u,
    0x38610044u, 0x8081007Cu, 0x4BFFDD15u, 0x60000000u, 0x90610040u, 0x80810040u, 0x2C040000u, 0x41820010u
};
static const uint32_t an_after[32] = {
    0x80610070u, 0x38810038u, 0x4BFFCBADu, 0x90610040u, 0x2C030000u, 0x40820084u, 0x8081003Cu, 0x28040000u,
    0x4082001Cu, 0x80610038u, 0x60000000u, 0x38A00000u, 0x38C10038u, 0x48002339u, 0x80410014u, 0x80610068u,
    0x8081006Cu, 0x38A10038u, 0xA8C10076u, 0x80E10078u, 0x39010044u, 0x480023A9u, 0x80410014u, 0x90610040u,
    0x2C030000u, 0x40820028u, 0x38610044u, 0x8081007Cu, 0x4BFFDD0Du, 0x90610040u, 0x2C030000u, 0x41820010u
};

static void an_fork(ch_buf *b, int corrupt)
{
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, AN_CODE_OFF + AN_CODE_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 1);
    put16(p + 34, 1);
    ae_sechdr(p + 40, AN_CODE_LEN, AN_CODE_LEN, AN_CODE_LEN, AN_CODE_OFF, 0);
    for (i = 0; i < AN_CODE_LEN; i += 4)
        put32(p + AN_CODE_OFF + i, 0x7C000000u + (uint32_t)i);
    for (i = 0; i < 32; i++)
        put32(p + AN_CODE_OFF + AN_SITE + 4 * i, an_before[i]);
    if (corrupt == 1)
        p[AN_CODE_OFF + AN_SITE + 3] ^= 0x01; /* the first word */
    if (corrupt == 2)
        p[AN_CODE_OFF + AN_SITE + 127] ^= 0x01; /* the last word */
}

static void an_case(int corrupt, int real_sha_in)
{
    ch_buf b;
    char sha[65];
    an_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_aelib_null_target_patch(&b, real_sha_in ? NULL : sha, real_sha_in ? NULL : sha);
    g_hook_returned = 1;
}

static void case_aenull_wrong_hash(void) { an_case(0, 1); }
static void case_aenull_wrong_first(void) { an_case(1, 0); }
static void case_aenull_wrong_last(void) { an_case(2, 0); }
/* right words, but the result is pinned to the unpatched fork's hash */
static void case_aenull_wrong_result(void) { an_case(0, 0); }

static void case_aenull_patch_ok(void)
{
    ch_buf b, e;
    char sha_in[65], sha_out[65];
    size_t i;
    an_fork(&b, 0);
    ch_buf_init(&e);
    ch_buf_put(&e, b.p, b.len);
    for (i = 0; i < 32; i++)
        put32(e.p + AN_CODE_OFF + AN_SITE + 4 * i, an_after[i]);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_aelib_null_target_patch(&b, sha_in, sha_out);
    if (b.len != e.len || memcmp(b.p, e.p, b.len) != 0) {
        fprintf(stderr, "aenull_patch_ok: the patched fork differs from the expected one\n");
        return;
    }
    g_hook_returned = 1;
}

/* The real fork (a scratch file, not in the repository; CI and Windows have none) with the REAL pinned
 * input and output hashes. Skipped cleanly (passes) when it is missing. */
static void case_aenull_real_ok(void)
{
    static const char *const in_rel = "/build/ghidra/bin/od_AppleEventsLib_53df6ca6.pef";
    char pin[1024];
    FILE *fi;
    ch_buf b;
    size_t n;
    uint8_t tmp[4096];

    snprintf(pin, sizeof pin, "%s%s", GOLDENPATCH_SOURCE_ROOT, in_rel);
    fi = fopen(pin, "rb");
    if (!fi) {
        printf("SKIP aenull_real_ok: %s missing\n", pin);
        g_skipped = 1;
        g_hook_returned = 1;
        return;
    }
    ch_buf_init(&b);
    while ((n = fread(tmp, 1, sizeof tmp, fi)) > 0)
        ch_buf_put(&b, tmp, n);
    fclose(fi);
    ch_stage4b_test_aelib_null_target_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ menus_showmenu_once
 * (FBB-17). A synthetic MenusBundle data fork: 0x40 bytes in front of the Menus member, a PEF header
 * whose section 0 is a 0xE900 B code section at container offset 0x80, a word pattern that differs
 * everywhere, and the 17 "before" words at code+0xE7C0. The expected "after" words are written out
 * here independently of stage4b.c. */
#define MS_M_OFF 0x40u
#define MS_CODE_OFF 0x80u
#define MS_CODE_LEN 0xE900u
#define MS_M_LEN (MS_CODE_OFF + MS_CODE_LEN)
#define MS_SITE 0xE7C0u

static const uint32_t ms_before[17] = {
    0xB0610038u, 0xA0810038u, 0x2C040000u, 0x40810038u, 0x80A2FFFCu, 0x38A50054u, 0xA0C10038u, 0x54C63032u,
    0x7CA53214u, 0x38A5FFC0u, 0x90A1003Cu, 0x80E1003Cu, 0x81070004u, 0x91010040u, 0x80610040u, 0x48009C11u,
    0x80410014u
};
static const uint32_t ms_after[17] = {
    0x5464043Fu, 0x41820040u, 0x38A25354u, 0x80C50020u, 0x80E10068u, 0x7C073040u, 0x40820018u, 0x88C50005u,
    0x2C060000u, 0x40820020u, 0x38C00001u, 0x98C50005u, 0x54863032u, 0x7CC53214u, 0x80660018u, 0x48009C11u,
    0x80410014u
};

static void ms_fork(ch_buf *b, int corrupt_word, uint32_t code_len)
{
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, MS_M_OFF + MS_M_LEN);
    p = b->p + MS_M_OFF;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 1);
    put16(p + 34, 1);
    ae_sechdr(p + 40, code_len, code_len, code_len, MS_CODE_OFF, 0);
    for (i = 0; i < MS_CODE_LEN; i += 4)
        put32(p + MS_CODE_OFF + i, 0x60000000u + (uint32_t)i);
    for (i = 0; i < 17; i++)
        put32(p + MS_CODE_OFF + MS_SITE + 4 * i, ms_before[i]);
    if (corrupt_word >= 0)
        p[MS_CODE_OFF + MS_SITE + 4 * (size_t)corrupt_word + 3] ^= 0x01;
}

static void ms_expected_sha(const ch_buf *b, char sha[65])
{
    ch_buf e;
    size_t i;
    ch_buf_init(&e);
    ch_buf_put(&e, b->p, b->len);
    for (i = 0; i < 17; i++)
        put32(e.p + MS_M_OFF + MS_CODE_OFF + MS_SITE + 4 * i, ms_after[i]);
    ch_sha256_hex(e.p, e.len, sha);
    ch_buf_free(&e);
}

static void case_menusshow_wrong_hash(void)
{
    ch_buf b, out;
    ms_fork(&b, -1, MS_CODE_LEN);
    ch_stage4b_test_menus_showmenu_patch(&b, MS_M_OFF, MS_M_LEN, NULL, NULL, &out);
    g_hook_returned = 1;
}

/* a word in the middle of the window differs: refused, nothing written */
static void case_menusshow_wrong_bytes(void)
{
    ch_buf b, out;
    char sha[65];
    ms_fork(&b, 5, MS_CODE_LEN);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_menus_showmenu_patch(&b, MS_M_OFF, MS_M_LEN, sha, sha, &out);
    g_hook_returned = 1;
}

/* the very last of the 17 words (the TOC reload) differs: also refused */
static void case_menusshow_wrong_last(void)
{
    ch_buf b, out;
    char sha[65];
    ms_fork(&b, 16, MS_CODE_LEN);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_menus_showmenu_patch(&b, MS_M_OFF, MS_M_LEN, sha, sha, &out);
    g_hook_returned = 1;
}

/* the code section ends before the window does */
static void case_menusshow_short_code(void)
{
    ch_buf b, out;
    char sha[65];
    ms_fork(&b, -1, MS_SITE + 8);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_menus_showmenu_patch(&b, MS_M_OFF, MS_M_LEN, sha, sha, &out);
    g_hook_returned = 1;
}

/* right bytes, but the result is pinned to another hash (the unpatched fork's): refused */
static void case_menusshow_wrong_result(void)
{
    ch_buf b, out;
    char sha[65];
    ms_fork(&b, -1, MS_CODE_LEN);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_menus_showmenu_patch(&b, MS_M_OFF, MS_M_LEN, sha, sha, &out);
    g_hook_returned = 1;
}

/* Success: same length, exactly the 17 words change, to the expected words; the input is untouched. */
static void case_menusshow_patch_ok(void)
{
    ch_buf b, out;
    char sha_in[65], sha_out[65];
    size_t i, s = MS_M_OFF + MS_CODE_OFF + MS_SITE;
    ms_fork(&b, -1, MS_CODE_LEN);
    ch_sha256_hex(b.p, b.len, sha_in);
    ms_expected_sha(&b, sha_out);
    ch_stage4b_test_menus_showmenu_patch(&b, MS_M_OFF, MS_M_LEN, sha_in, sha_out, &out);
    if (out.len != b.len) {
        fprintf(stderr, "menusshow_patch_ok: length changed\n");
        return;
    }
    for (i = 0; i < b.len; i++)
        if ((i < s || i >= s + 68) && out.p[i] != b.p[i]) {
            fprintf(stderr, "menusshow_patch_ok: byte 0x%lx outside the window changed\n", (unsigned long)i);
            return;
        }
    for (i = 0; i < 17; i++) {
        if (get32(out.p + s + 4 * i) != ms_after[i]) {
            fprintf(stderr, "menusshow_patch_ok: word %lu holds %08x\n", (unsigned long)i,
                    (unsigned)get32(out.p + s + 4 * i));
            return;
        }
        if (get32(b.p + s + 4 * i) != ms_before[i]) {
            fprintf(stderr, "menusshow_patch_ok: the input was modified\n");
            return;
        }
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ commtoolbox_c_order_glue
 * (FBB-15). The recipe on a synthetic 0x204-byte "old" image (a byte pattern that differs
 * everywhere; the real glue is Apple's and is not in the repository) and, through a synthetic PEF
 * (code, loader and a pattern-initialized data section, the last in the file), the whole PEF path.
 * The expected image is built here independently of stage4b.c: five (new, old, length) segments, the
 * thirteen displacement writes and the 70-byte call section, all typed out below. */
#define CT_IMG_LEN 0x204u
#define CT_NEW_LEN 0x200u

static const struct { uint32_t n, o, len; } ct_seg[5] = {
    { 0x000u, 0x000u, 0x02Cu }, { 0x02Cu, 0x038u, 0x052u }, { 0x07Eu, 0x08Eu, 0x04Cu },
    { 0x0CAu, 0x0DEu, 0x024u }, { 0x134u, 0x134u, 0x0CCu },
};
static const struct { uint32_t at, w, v; } ct_fix[13] = {
    { 0x036u, 2, 0x0110u }, { 0x040u, 2, 0x0148u }, { 0x04Au, 2, 0x011Eu }, { 0x054u, 2, 0x017Cu },
    { 0x05Eu, 2, 0x014Eu }, { 0x080u, 2, 0x00A8u }, { 0x090u, 2, 0x00C2u }, { 0x09Au, 2, 0x00FCu },
    { 0x0A4u, 2, 0x00CEu }, { 0x0AEu, 2, 0x0130u }, { 0x0B8u, 2, 0x0102u }, { 0x0CBu, 1, 0x5Cu },
    { 0x0E7u, 1, 0x40u },
};
static const uint8_t ct_tail[70] = {
    0xD1, 0xD9, 0x26, 0x29, 0x00, 0x0C, 0xEC, 0x8B, 0x74, 0xCC, 0xDE, 0xC2, 0x70, 0x00, 0x30, 0x20, 0x72, 0x03,
    0xC2, 0x83, 0x55, 0x01, 0x67, 0x0C, 0x65, 0x08, 0x48, 0x40, 0x30, 0x20, 0x48, 0x40, 0x60, 0x02, 0xE0, 0x48,
    0x2F, 0x80, 0x20, 0x34, 0x58, 0x42, 0xE4, 0x8B, 0x66, 0xDE, 0x4E, 0x91, 0x4C, 0xEE, 0x00, 0xFC, 0xFD, 0xE8,
    0x4E, 0x5E, 0x4E, 0x75, 0x48, 0x7A, 0x00, 0x0A, 0xAB, 0xFF, 0x60, 0xEE, 0x4E, 0x71, 0x4E, 0x71,
};

static void ct_old(uint8_t *img)
{
    size_t i;
    for (i = 0; i < CT_NEW_LEN; i++)
        img[i] = (uint8_t)(i * 37u + 11u + (i >> 8)); /* never repeats within 0x200 */
    memset(img + CT_NEW_LEN, 0, CT_IMG_LEN - CT_NEW_LEN); /* the zero-filled total-length tail */
}

static void ct_expected(const uint8_t *old, uint8_t *e)
{
    size_t k, w;
    memset(e, 0xEE, CT_NEW_LEN);
    for (k = 0; k < 5; k++)
        memcpy(e + ct_seg[k].n, old + ct_seg[k].o, ct_seg[k].len);
    for (k = 0; k < 13; k++)
        for (w = 0; w < ct_fix[k].w; w++)
            e[ct_fix[k].at + w] = (uint8_t)(ct_fix[k].v >> (8 * (ct_fix[k].w - 1 - w)));
    memcpy(e + 0xEE, ct_tail, 70);
}

static void case_ctb_image_wrong_hash(void)
{
    uint8_t old[CT_IMG_LEN];
    ch_buf out;
    ct_old(old);
    ch_stage4b_test_commtoolbox_image(old, sizeof old, NULL, NULL, &out);
    g_hook_returned = 1;
}

static void case_ctb_image_short(void)
{
    uint8_t old[CT_IMG_LEN];
    ch_buf out;
    char sha[65];
    ct_old(old);
    ch_sha256_hex(old, CT_NEW_LEN - 1, sha);
    ch_stage4b_test_commtoolbox_image(old, CT_NEW_LEN - 1, sha, sha, &out);
    g_hook_returned = 1;
}

/* the input hash matches, the result is pinned to another hash (the old image's): refused */
static void case_ctb_image_wrong_result(void)
{
    uint8_t old[CT_IMG_LEN];
    ch_buf out;
    char sha[65];
    ct_old(old);
    ch_sha256_hex(old, sizeof old, sha);
    ch_stage4b_test_commtoolbox_image(old, sizeof old, sha, sha, &out);
    g_hook_returned = 1;
}

static void case_ctb_image_ok(void)
{
    uint8_t old[CT_IMG_LEN], keep[CT_IMG_LEN], e[CT_NEW_LEN];
    ch_buf out;
    char sha_in[65], sha_out[65];
    size_t i;
    ct_old(old);
    memcpy(keep, old, sizeof old);
    ct_expected(old, e);
    ch_sha256_hex(old, sizeof old, sha_in);
    ch_sha256_hex(e, sizeof e, sha_out);
    ch_stage4b_test_commtoolbox_image(old, sizeof old, sha_in, sha_out, &out);
    if (out.len != CT_NEW_LEN) {
        fprintf(stderr, "ctb_image_ok: the new image is %lu B, not 0x200\n", (unsigned long)out.len);
        return;
    }
    for (i = 0; i < CT_NEW_LEN; i++)
        if (out.p[i] != e[i]) {
            fprintf(stderr, "ctb_image_ok: byte 0x%lx is %02x, expected %02x\n", (unsigned long)i, out.p[i], e[i]);
            return;
        }
    if (memcmp(old, keep, sizeof old) != 0) {
        fprintf(stderr, "ctb_image_ok: the input was modified\n");
        return;
    }
    /* spot checks of the map itself: the three deletions and the moved tail */
    if (out.p[0x2C] != old[0x38] || out.p[0x7E] != old[0x8E] || out.p[0xCA] != old[0xDE] ||
        out.p[0x134] != old[0x134] || out.p[0x1FF] != old[0x1FF]) {
        fprintf(stderr, "ctb_image_ok: the copy map is wrong\n");
        return;
    }
    g_hook_returned = 1;
}

/* A synthetic PEF: 40-byte header, sections code (4 B at 0x80), pidata (the old image, 0x200 B
 * unpacked, 0x204 B total) and loader (0x40 zero bytes at 0x90), the pidata at 0xD0, last. */
#define CT_PEF_DATA_OFF 0xD0u

static void ct_pef(ch_buf *pef, const uint8_t *old, int data_kind)
{
    ch_buf enc;
    uint8_t *p;
    ch_pef_pidata_encode(old, CT_NEW_LEN, &enc);
    ch_buf_init(pef);
    ch_buf_zero(pef, CT_PEF_DATA_OFF);
    ch_buf_put(pef, enc.p, enc.len);
    p = pef->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 3);
    put16(p + 34, 3);
    ae_sechdr(p + 40, 4, 4, 4, 0x80, 0);
    ae_sechdr(p + 68, CT_IMG_LEN, CT_NEW_LEN, (uint32_t)enc.len, CT_PEF_DATA_OFF, (uint8_t)data_kind);
    ae_sechdr(p + 96, 0x40, 0x40, 0x40, 0x90, 4);
    ch_buf_free(&enc);
}

static void case_ctb_pef_wrong_hash(void)
{
    uint8_t old[CT_IMG_LEN];
    ch_buf pef, out;
    ct_old(old);
    ct_pef(&pef, old, 2);
    ch_stage4b_test_commtoolbox_pef(pef.p, pef.len, NULL, NULL, NULL, &out);
    g_hook_returned = 1;
}

/* section 1 is plain data (kind 1), not pattern-initialized */
static void case_ctb_pef_not_pidata(void)
{
    uint8_t old[CT_IMG_LEN];
    ch_buf pef, out;
    char sha[65];
    ct_old(old);
    ct_pef(&pef, old, 1);
    ch_sha256_hex(pef.p, pef.len, sha);
    ch_stage4b_test_commtoolbox_pef(pef.p, pef.len, sha, NULL, NULL, &out);
    g_hook_returned = 1;
}

/* the PEF is right but its unpacked image is not the pinned one */
static void case_ctb_pef_wrong_image(void)
{
    uint8_t old[CT_IMG_LEN];
    ch_buf pef, out;
    char sha[65];
    ct_old(old);
    ct_pef(&pef, old, 2);
    ch_sha256_hex(pef.p, pef.len, sha);
    ch_stage4b_test_commtoolbox_pef(pef.p, pef.len, sha, NULL, NULL, &out);
    g_hook_returned = 1;
}

static void case_ctb_pef_ok(void)
{
    uint8_t old[CT_IMG_LEN], e[CT_NEW_LEN];
    ch_buf pef, out, img;
    ch_pef p;
    char sha_pef[65], sha_in[65], sha_out[65];
    size_t i;
    ct_old(old);
    ct_pef(&pef, old, 2);
    ct_expected(old, e);
    ch_sha256_hex(pef.p, pef.len, sha_pef);
    ch_sha256_hex(old, sizeof old, sha_in);
    ch_sha256_hex(e, sizeof e, sha_out);
    ch_stage4b_test_commtoolbox_pef(pef.p, pef.len, sha_pef, sha_in, sha_out, &out);
    if (out.len < CT_PEF_DATA_OFF || memcmp(out.p, pef.p, 0x54) != 0 ||
        memcmp(out.p + 0x58, pef.p + 0x58, CT_PEF_DATA_OFF - 0x58) != 0) {
        fprintf(stderr, "ctb_pef_ok: the container in front of the data section changed\n");
        return;
    }
    if (get32(out.p + 0x54) != out.len - CT_PEF_DATA_OFF) {
        fprintf(stderr, "ctb_pef_ok: the packed length is not the new section's length\n");
        return;
    }
    ch_pef_open(out.p, out.len, 0, &p);
    ch_pef_section_image(&p, 1, &img);
    ch_pef_close(&p);
    if (img.len != CT_IMG_LEN) {
        fprintf(stderr, "ctb_pef_ok: the unpacked section is %lu B\n", (unsigned long)img.len);
        return;
    }
    for (i = 0; i < CT_NEW_LEN; i++)
        if (img.p[i] != e[i]) {
            fprintf(stderr, "ctb_pef_ok: unpacked byte 0x%lx is wrong\n", (unsigned long)i);
            return;
        }
    for (i = CT_NEW_LEN; i < CT_IMG_LEN; i++)
        if (img.p[i] != 0) {
            fprintf(stderr, "ctb_pef_ok: the zero-filled tail is not zero\n");
            return;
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

/* ------------------------------------------------------------------ coreresources_map_body_check (F-35, F-36).
 * Three layers: (1) the appended routine, as goldenpatch writes it, run by the small interpreter in
 * map_body_model.h against a host C model, on synthetic maps for every accept and refusal rule and on random
 * and mutated maps; (2) the op on a synthetic CoreResources data fork against a hand-built result; (3) the
 * patched hooks run by the interpreter. */
#define MB_D 16u      /* data offset of the synthetic fork */
#define MB_NRES 4u

typedef struct {
    uint32_t m, tl, nl, size; /* map, type list, name list, total length */
    uint32_t type0, ref0;     /* first type entry, first reference */
} mb_map;

/* A good fork: header, 4 resources of 8 bytes, a map with 2 types of 2 references; reference 0 has a name.
 * Returns the fork length (the name list ends exactly there). */
static uint32_t mb_build(uint8_t *f, mb_map *x)
{
    static const uint8_t name[5] = { 4, 'n', 'a', 'm', 'e' };
    uint32_t i, m = MB_D + MB_NRES * 12u, tl = m + 28u, e = tl + 2u, r = e + 2u * 8u;
    uint32_t nl = r + MB_NRES * 12u, size = nl + (uint32_t)sizeof name;

    memset(f, 0, size);
    put32(f, MB_D);
    put32(f + 4, m);
    put32(f + 8, MB_NRES * 12u);
    put32(f + 12, size - m);
    for (i = 0; i < MB_NRES; i++) {
        put32(f + MB_D + 12u * i, 8);
        put16(f + r + 12u * i, 128 + i);
        put16(f + r + 12u * i + 2, i ? 0xFFFFu : 0);
        put32(f + r + 12u * i + 4, (0x20u << 24) | (12u * i));
    }
    put16(f + m + 24, tl - m);
    put16(f + m + 26, nl - m);
    put16(f + tl, 1);
    for (i = 0; i < 2; i++) {
        memcpy(f + e + 8u * i, i ? "TYP2" : "TYP1", 4);
        put16(f + e + 8u * i + 4, 1);
        put16(f + e + 8u * i + 6, r + 24u * i - tl);
    }
    memcpy(f + nl, name, sizeof name);
    if (x) {
        x->m = m;
        x->tl = tl;
        x->nl = nl;
        x->size = size;
        x->type0 = e;
        x->ref0 = r;
    }
    return size;
}

/* The op's routine on an exact-size copy of the buffer: 0 good, 1 refused, -1 fault (a read outside it, an
 * unknown instruction, or a changed register the routine must keep). */
static int mb_interpret(const uint8_t *buf, uint32_t size, int mode)
{
    ppc_cpu c;
    size_t n;
    const uint32_t *words = ch_stage4b_test_map_body_words(&n);
    uint8_t *copy = malloc(size ? size : 1u);
    uint32_t k, out;

    if (!copy)
        exit(2);
    memcpy(copy, buf, size);
    memset(&c, 0, sizeof c);
    for (k = 0; k < 32; k++)
        c.r[k] = 0xDEAD0000u + k;
    c.r[3] = 0x10000000u;
    c.r[4] = size;
    c.r[5] = (uint32_t)mode;
    c.lr = 0x40000000u;
    c.reg[0].base = 0x10000000u;
    c.reg[0].len = size;
    c.reg[0].p = copy;
    c.n_reg = 1;
    c.code = words;
    c.code_at = 0x25010u;
    c.n_code = (uint32_t)n;
    out = ppc_run(&c, c.code_at);
    free(copy);
    if (out != 0x40000000u || c.fault || c.r[3] > 1u || c.r[1] != 0xDEAD0001u || c.r[2] != 0xDEAD0002u)
        return -1;
    for (k = 13; k < 32; k++)
        if (c.r[k] != 0xDEAD0000u + k)
            return -1;
    return (int)c.r[3];
}

static int mb_bad; /* failures of the current case */

static void mb_expect(const char *tag, const uint8_t *f, uint32_t size, int mode, int want)
{
    const int twin = map_body_twin(f, size, mode), ppc = mb_interpret(f, size, mode);
    if (twin != want || ppc != want) {
        fprintf(stderr, "mapbody %s, mode %d: want %d, C model %d, PowerPC %d\n", tag, mode, want, twin, ppc);
        mb_bad++;
    }
}

/* one edit of the good fork: `n` bytes (1, 2 or 4) of value v at offset off, and a new total length */
static void mb_edit(const char *tag, uint32_t off, unsigned n, uint32_t v, int32_t grow, int want0, int want1)
{
    uint8_t f[512] = { 0 };
    uint32_t size = mb_build(f, NULL);
    if (n == 1)
        f[off] = (uint8_t)v;
    else if (n == 2)
        put16(f + off, v);
    else if (n == 4)
        put32(f + off, v);
    size = (uint32_t)((int32_t)size + grow);
    mb_expect(tag, f, size, 0, want0);
    mb_expect(tag, f, size, 1, want1);
}

static void case_mapbody_rules_ok(void)
{
    uint8_t f[512] = { 0 };
    mb_map x;
    const uint32_t size = mb_build(f, &x);
    uint32_t m = x.m, r = x.ref0, e = x.type0;
    uint32_t i;

    mb_bad = 0;
    /* accept rules (length words: in a fork they are not checked, in a 'lang' map they are) */
    mb_edit("good", 0, 0, 0, 0, 0, 0);
    mb_edit("trailing slack", 0, 0, 0, 40, 0, 0);
    mb_edit("name ends at size", x.nl, 1, 4, 0, 0, 0);
    mb_edit("no name", r + 2, 2, 0xFFFFu, -5, 0, 0);
    mb_edit("length word fits exactly", MB_D, 4, size - MB_D - 4, 0, 0, 0);
    mb_edit("length word too large", MB_D, 4, size - MB_D - 3, 0, 0, 1);
    mb_edit("length word huge", MB_D + 12, 4, 0xFFFFFFFFu, 0, 0, 1);
    mb_edit("data offset at size-4", r + 4, 4, size - 4 - MB_D, 0, 0, 1);
    /* mode 1 reads the name offset as unsigned */
    mb_edit("negative name offset inside", r + 2, 2, 0xFFF0u, 0, 0, 1);
    mb_edit("type with no references", e + 4, 2, 0xFFFFu, 0, 0, 1);
    mb_edit("attribute byte is not part of the data offset", r + 4, 1, 0xFF, 0, 0, 0);
    /* refusal rules */
    mb_edit("map offset past end", 4, 4, size + 1, 0, 1, 1);
    mb_edit("map offset huge", 4, 4, 0xFFFFFFF0u, 0, 1, 1);
    mb_edit("map header cut", 4, 4, size - 0x1D, 0, 1, 1);
    /* mode 0 reads the count at map+0x1C whatever the type list offset says, then the list at that offset */
    mb_edit("type list past end", m + 24, 2, 0xFFFFu, 0, 1, 1);
    mb_edit("type count too large", x.tl, 2, 0x7FFF, 0, 1, 1);
    mb_edit("type count one too many", x.tl, 2, 0x20, 0, 1, 1);
    mb_edit("reference count too large", e + 4, 2, 0x7FFE, 0, 1, 1);
    mb_edit("reference list past end", e + 6, 2, 0xFFF0u, 0, 1, 1);
    mb_edit("name offset past end", r + 2, 2, size - x.nl, 0, 1, 1);
    mb_edit("name longer than the fork", x.nl, 1, 5, 0, 1, 1);
    mb_edit("name before the fork", r + 2, 2, 0x8000u, 0, 1, 1);
    mb_edit("data offset past end", 0, 4, size + 1, 0, 1, 1);
    mb_edit("data offset huge", 0, 4, 0xFFFFFFF0u, 0, 1, 1);
    mb_edit("resource past end", r + 4, 4, size - MB_D + 1, 0, 1, 1);
    mb_edit("resource length word cut", r + 4, 4, size - MB_D - 3, 0, 1, 1);
    mb_edit("resource offset 24 bits", r + 4, 4, 0xFFFFFFu, 0, 1, 1);
    mb_edit("fork cut by one byte", 0, 0, 0, -1, 1, 1);
    /* short buffers */
    for (i = 0; i < 16; i++) {
        mb_expect("shorter than a header", f, i, 0, 1);
        mb_expect("shorter than a header", f, i, 1, 1);
    }
    /* type count 0xFFFF: no types in a fork (the type list is not even needed); 65536 types in 'lang' */
    {
        uint8_t g[512] = { 0 };
        mb_map y;
        const uint32_t n = mb_build(g, &y);
        put16(g + y.tl, 0xFFFFu);
        mb_expect("no types", g, n, 0, 0);
        mb_expect("65536 types", g, n, 1, 1);
    }
    if (!mb_bad)
        g_hook_returned = 1;
}

static uint32_t mb_rng_state = 0x9E3779B9u;
static uint32_t mb_rand(uint32_t n)
{
    mb_rng_state ^= mb_rng_state << 13;
    mb_rng_state ^= mb_rng_state >> 17;
    mb_rng_state ^= mb_rng_state << 5;
    return mb_rng_state % n;
}

/* A good fork with random damage, and random bytes with a plausible header. */
static void case_mapbody_equiv_ok(void)
{
    static uint8_t f[4096];
    static const uint32_t values[] = { 0, 1, 2, 3, 4, 8, 0x1C, 0x7FFF, 0x8000, 0xFFF0, 0xFFFE, 0xFFFF,
                                       0x10000, 0xFFFFFF, 0x7FFFFFFF, 0x80000000u, 0xFFFFFFFCu, 0xFFFFFFFFu };
    unsigned long it, refused[2] = { 0, 0 }, accepted[2] = { 0, 0 };

    for (it = 0; it < 60000ul; it++) {
        uint32_t size, k, edits;
        const int mode = (int)((it >> 3) & 1u);
        mb_map x;
        int twin, ppc;

        memset(f, 0, sizeof f);
        if (it % 8u == 7u) {
            size = 16u + mb_rand(400);
            for (k = 0; k < size; k++)
                f[k] = (uint8_t)mb_rand(256);
            put32(f, mb_rand(size));
            put32(f + 4, mb_rand(size));
        } else {
            size = mb_build(f, &x);
            size += mb_rand(4) ? 0 : mb_rand(64);
            edits = mb_rand(5);
            for (k = 0; k < edits; k++) {
                /* damage the header or the map, where the offsets are */
                const uint32_t off = mb_rand(4) ? x.m + mb_rand(x.size - x.m - 4u) : mb_rand(MB_D - 4u);
                const uint32_t v = mb_rand(3) ? values[mb_rand(sizeof values / sizeof values[0])]
                                              : mb_rand(x.size + 8u);
                switch (mb_rand(3)) {
                case 0: f[off] = (uint8_t)v; break;
                case 1: put16(f + off, v); break;
                default: put32(f + off, v); break;
                }
            }
            if (!mb_rand(8))
                size = mb_rand(size + 1u);
        }
        twin = map_body_twin(f, size, mode);
        ppc = mb_interpret(f, size, mode);
        if (twin != ppc) {
            fprintf(stderr, "mapbody_equiv_ok: case %lu mode %d size %u: C model %d, PowerPC %d\n", it, mode,
                    (unsigned)size, twin, ppc);
            return;
        }
        if (twin)
            refused[mode]++;
        else
            accepted[mode]++;
    }
    printf("equivalence map_body_ok: %lu cases agree (mode 0: %lu good, %lu refused; mode 1: %lu good, %lu "
           "refused)\n", it, accepted[0], refused[0], accepted[1], refused[1]);
    if (accepted[0] > 1000 && refused[0] > 1000 && accepted[1] > 1000 && refused[1] > 1000)
        g_hook_returned = 1;
}

/* The synthetic CoreResources data fork for the op: the code section as long as the real one (0x2500F), a
 * word pattern that differs everywhere, the checked old words, a data section and a second member's bytes. */
#define MBF_CODE_OFF 0x80u
#define MBF_CODE_LEN 0x2500Fu
#define MBF_DATA_OFF (MBF_CODE_OFF + 0x25010u)
#define MBF_M_LEN (MBF_DATA_OFF + 0x40u)
#define MBF_LEN (MBF_M_LEN + 0x30u)
#define MBF_GROW 448u
#define MBF_BODY 0x25010u
#define MBF_VSTUB 0x25164u
#define MBF_LSTUB 0x25198u

static const uint32_t mbf_need[9][2] = {
    { 0x16D68u, 0x9421FF70u }, { 0x16D74u, 0x906100A8u }, { 0x16EC0u, 0x80610050u }, { 0x16EC4u, 0x2C830000u },
    { 0x16EC8u, 0x40860028u }, { 0x24F00u, 0x8061013Cu }, { 0x24F04u, 0x80810138u }, { 0x24F58u, 0x4BFE6538u },
    { 0x24F5Cu, 0x4BFDCB69u }
};
static const uint32_t mbf_vstub[13] = {
    0x80610050u, 0x2C830000u, 0x40860028u, 0x80A100A8u, 0x8065005Cu, 0x80850060u, 0x38A00000u, 0x4BFFFE91u,
    0x2C830000u, 0x4186000Cu, 0x386002C3u, 0x90610050u, 0x4BFF1D34u
};
static const uint32_t mbf_lstub[12] = {
    0x80A30028u, 0x2C050000u, 0x41820024u, 0x3863002Cu, 0x3884FFD4u, 0x38A00001u, 0x4BFFFE61u, 0x2C830000u,
    0x8061013Cu, 0x41860008u, 0x4BFFFD9Cu, 0x4BFE62CCu
};

/* corrupt: 0 none, else mbf_need[corrupt - 1] is wrong */
static void mbf_fork(ch_buf *b, int corrupt)
{
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, MBF_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, MBF_CODE_LEN, MBF_CODE_LEN, MBF_CODE_LEN, MBF_CODE_OFF, 0);
    ae_sechdr(p + 68, 0x40, 0x40, 0x40, MBF_DATA_OFF, 1);
    for (i = 0; i + 4 <= MBF_CODE_LEN; i += 4)
        put32(p + MBF_CODE_OFF + i, 0x7C000000u + (uint32_t)i);
    for (i = MBF_DATA_OFF; i < MBF_LEN; i++)
        p[i] = (uint8_t)(i * 7u);
    for (i = 0; i < 9; i++)
        put32(p + MBF_CODE_OFF + mbf_need[i][0], mbf_need[i][1]);
    if (corrupt)
        p[MBF_CODE_OFF + mbf_need[corrupt - 1][0] + 3] ^= 0x01;
}

static void mbf_expected(ch_buf *e, const ch_buf *b)
{
    const size_t end = MBF_CODE_OFF + MBF_CODE_LEN;
    size_t n, i;
    const uint32_t *body = ch_stage4b_test_map_body_words(&n);
    ch_buf_init(e);
    ch_buf_put(e, b->p, end);
    ch_buf_zero(e, MBF_GROW);
    ch_buf_put(e, b->p + end, b->len - end);
    for (i = 8; i <= 16; i += 4)
        put32(e->p + 40 + i, MBF_CODE_LEN + MBF_GROW);
    put32(e->p + 68 + 20, MBF_DATA_OFF + MBF_GROW);
    for (i = 0; i < n; i++)
        put32(e->p + MBF_CODE_OFF + MBF_BODY + 4 * i, body[i]);
    for (i = 0; i < 13; i++)
        put32(e->p + MBF_CODE_OFF + MBF_VSTUB + 4 * i, mbf_vstub[i]);
    for (i = 0; i < 12; i++)
        put32(e->p + MBF_CODE_OFF + MBF_LSTUB + 4 * i, mbf_lstub[i]);
    put32(e->p + MBF_CODE_OFF + 0x16EC0u, 0x4800E2A4u); /* b 0x25164 */
    put32(e->p + MBF_CODE_OFF + 0x24F58u, 0x48000240u); /* b 0x25198 */
}

static void mbf_case(int corrupt, int real_sha_in)
{
    ch_buf b, out;
    char sha[65];
    mbf_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_coreres_map_body_patch(&b, MBF_M_LEN, real_sha_in ? NULL : sha, real_sha_in ? NULL : sha,
                                           &out);
    g_hook_returned = 1;
}

static void case_mapbody_wrong_hash(void) { mbf_case(0, 1); }
static void case_mapbody_wrong_stwu(void) { mbf_case(1, 0); }
static void case_mapbody_wrong_this(void) { mbf_case(2, 0); }
static void case_mapbody_wrong_site(void) { mbf_case(3, 0); }
static void case_mapbody_wrong_next(void) { mbf_case(4, 0); }
static void case_mapbody_wrong_resume(void) { mbf_case(5, 0); }
static void case_mapbody_wrong_lang(void) { mbf_case(6, 0); }
static void case_mapbody_wrong_lang2(void) { mbf_case(7, 0); }
static void case_mapbody_wrong_good(void) { mbf_case(8, 0); }
static void case_mapbody_wrong_bad(void) { mbf_case(9, 0); }
static void case_mapbody_wrong_result(void) { mbf_case(0, 0); }

/* The patched hooks, run from the patched fork: Validate's site with an accepted, a refused and an already
 * refused fork, and the F-33 stub's good exit with a good map, a bad map and no map. */
static int mbf_hooks(const ch_buf *out)
{
    static uint32_t code[(MBF_CODE_LEN + MBF_GROW) / 4u];
    uint8_t stack[0x200], obj[0x80], res[0x200];
    ppc_cpu c;
    uint32_t i, k, fork_len;
    int bad = 0;

    for (i = 0; i < (MBF_CODE_LEN + MBF_GROW) / 4u; i++)
        code[i] = get32(out->p + MBF_CODE_OFF + 4u * i);
    for (k = 0; k < 6; k++) {
        /* k: 0 good fork, 1 bad fork, 2 header already refused; 3 good 'lang', 4 bad 'lang', 5 no map */
        uint32_t where, map_at = k < 3 ? 0 : 0x2C;
        memset(stack, 0, sizeof stack);
        memset(obj, 0, sizeof obj);
        memset(res, 0, sizeof res);
        fork_len = mb_build(res + map_at, NULL);
        if (k == 1 || k == 4)
            put32(res + map_at + 4, 0x7FFFFFFFu);
        if (k >= 3)
            put32(res + 0x28, k == 5 ? 0u : 1u);
        put32(obj + 0x5C, 0x30000000u);
        put32(obj + 0x60, fork_len);
        put32(stack + 80, k == 2 ? 707u : 0u);
        put32(stack + 168, 0x20000000u);
        put32(stack + 316, 0x30000000u);
        memset(&c, 0, sizeof c);
        c.r[1] = 0x10000000u;
        c.reg[0].base = 0x10000000u;
        c.reg[0].len = sizeof stack;
        c.reg[0].p = stack;
        c.reg[1].base = 0x20000000u;
        c.reg[1].len = sizeof obj;
        c.reg[1].p = obj;
        c.reg[2].base = 0x30000000u;
        c.reg[2].len = map_at + fork_len;
        c.reg[2].p = res;
        c.n_reg = 3;
        c.code = code;
        c.n_code = (MBF_CODE_LEN + MBF_GROW) / 4u;
        c.local_lo = MBF_BODY;
        c.local_hi = MBF_BODY + 4u;
        if (k < 3) {
            c.stop[0] = 0x16EC8u;
            where = ppc_run(&c, 0x16EC0u);
            if (where != 0x16EC8u || get32(stack + 80) != (k == 0 ? 0u : 707u) ||
                ((c.cr[1] & 2u) != 0) != (k == 0)) {
                fprintf(stderr, "mapbody hooks: Validate case %u left at 0x%x with %u\n", (unsigned)k,
                        (unsigned)where, (unsigned)get32(stack + 80));
                bad++;
            }
        } else {
            c.r[3] = 0x30000000u;
            c.r[4] = map_at + fork_len;
            c.stop[0] = 0xB490u;
            c.stop[1] = 0x24F5Cu;
            where = ppc_run(&c, 0x24F58u);
            if (where != (k == 4 ? 0x24F5Cu : 0xB490u) || c.r[3] != 0x30000000u) {
                fprintf(stderr, "mapbody hooks: 'lang' case %u left at 0x%x, r3 0x%x\n", (unsigned)k,
                        (unsigned)where, (unsigned)c.r[3]);
                bad++;
            }
        }
    }
    return bad;
}

static void case_mapbody_patch_ok(void)
{
    ch_buf b, e, out;
    char sha_in[65], sha_out[65];
    mbf_fork(&b, 0);
    mbf_expected(&e, &b);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_coreres_map_body_patch(&b, MBF_M_LEN, sha_in, sha_out, &out);
    if (out.len != e.len || memcmp(out.p, e.p, out.len) != 0) {
        fprintf(stderr, "mapbody_patch_ok: the patched fork differs from the expected one\n");
        return;
    }
    if (mbf_hooks(&out))
        return;
    g_hook_returned = 1;
}

/* member 0 of the real input fork is 164,624 B (its cfrg entry); member 1 (448 B) follows it */
static void case_mapbody_real_ok(void)
{
    ch_buf b, r, out;
    if (!fbb20_read_pair("mapbody_real_ok", "/build/f35_38/cr.data", "/build/f35_38/CoreResources.b8.pef", &b, &r))
        return;
    ch_stage4b_test_coreres_map_body_patch(&b, 164624u, NULL, NULL, &out);
    if (out.len != r.len || memcmp(out.p, r.p, out.len) != 0) {
        fprintf(stderr, "mapbody_real_ok: result differs from CoreResources.b8.pef\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ fontobjects_directory_check (F-37).
 * A synthetic FontObjectsBundle data fork with the 72 old words and the checked anchors; the patched window is
 * run by the interpreter with stand-ins for the Resource Manager and table cache calls. */
#define FD_CODE_OFF 0x80u
#define FD_CODE_LEN 0xE82Cu
#define FD_LEN (FD_CODE_OFF + FD_CODE_LEN + 0x40u)
#define FD_SITE 0x75ACu

static const uint32_t fd_before[72] = {
    0x38A1003Cu, 0x90A1005Cu, 0x38C1005Cu, 0x38E00001u, 0x90E60008u, 0x3900001Cu, 0x91060004u, 0x81210098u,
    0x80690008u, 0x81410098u, 0x808A000Cu, 0x38A00000u, 0x4800719Du, 0x80410014u, 0x9061006Cu, 0x8081006Cu,
    0x2C040000u, 0x41820014u, 0x80A1006Cu, 0x2C85FDA1u, 0x41860008u, 0x480000CCu, 0x38C1003Cu, 0xA0E60004u,
    0x54E72036u, 0x38E7000Cu, 0x3901005Cu, 0x90E80004u, 0x81210098u, 0x80690000u, 0x80880004u, 0x4BFFCC55u,
    0x60000000u, 0x90610070u, 0x80810070u, 0x28040000u, 0x40820008u, 0x4800008Cu, 0x80610070u, 0x4BFFDE7Du,
    0x60000000u, 0x9061005Cu, 0x80810098u, 0x80640008u, 0x80A10098u, 0x8085000Cu, 0x38C1005Cu, 0x38A00000u,
    0x4800710Du, 0x80410014u, 0x9061006Cu, 0x8081006Cu, 0x2C040000u, 0x41820028u, 0x80A1006Cu, 0x2C85FDA1u,
    0x4186001Cu, 0x80C10098u, 0x80660000u, 0x80810070u, 0x4BFFCD1Du, 0x60000000u, 0x48000028u, 0x3861005Cu,
    0x80A30004u, 0x38A50018u, 0x80810098u, 0x80640000u, 0x80810070u, 0x4BFFCF15u, 0x60000000u, 0x90610038u
};
static const uint32_t fd_after[72] = {
    0x81210098u, 0x80690008u, 0x8089000Cu, 0x38A10068u, 0x48006F95u, 0x80410014u, 0x2C030000u, 0x40820104u,
    0x81010068u, 0x2808000Cu, 0x418000F8u, 0x38A1003Cu, 0x90A1005Cu, 0x38E0001Cu, 0x90E10060u, 0x38E00001u,
    0x90E10064u, 0x81210098u, 0x80690008u, 0x8089000Cu, 0x38A00000u, 0x38C1005Cu, 0x48007175u, 0x80410014u,
    0x2C030000u, 0x4182000Cu, 0x2C03FDA1u, 0x408200B4u, 0x80A1003Cu, 0x2C050000u, 0x418200A8u, 0xA0E10040u,
    0x28071000u, 0x4181009Cu, 0x54E72036u, 0x38E7000Cu, 0x81010068u, 0x7C074040u, 0x41810088u, 0x90E10060u,
    0x81210098u, 0x80690000u, 0x7CE43B78u, 0x4BFFCC25u, 0x90610070u, 0x28030000u, 0x41820068u, 0x4BFFDE5Du,
    0x9061005Cu, 0x81210098u, 0x80690008u, 0x8089000Cu, 0x38A00000u, 0x38C1005Cu, 0x480070F5u, 0x80410014u,
    0x2C030000u, 0x41820020u, 0x2C03FDA1u, 0x41820018u, 0x81210098u, 0x80690000u, 0x80810070u, 0x4BFFCD11u,
    0x48000020u, 0x81210098u, 0x80690000u, 0x80810070u, 0x80A10060u, 0x38A50018u, 0x4BFFCF11u, 0x90610038u
};
static const uint32_t fd_need[10][2] = {
    { 0x7550u, 0x7C0802A6u }, { 0x7558u, 0x9421FF80u }, { 0x755Cu, 0x90610098u }, { 0x76CCu, 0x4BFFCB39u },
    { 0x427Cu, 0x7C0802A6u }, { 0x54C4u, 0x7C0802A6u }, { 0x43B8u, 0x7C0802A6u }, { 0x45D4u, 0x7C0802A6u },
    { 0xE550u, 0x8182FE20u }, { 0xE778u, 0x8182FDF8u }
};

/* corrupt: 0 none, 1 first window word, 2 last window word, 3.. fd_need[corrupt - 3] */
static void fd_fork(ch_buf *b, int corrupt)
{
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, FD_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, FD_CODE_LEN, FD_CODE_LEN, FD_CODE_LEN, FD_CODE_OFF, 0);
    for (i = 0; i + 4 <= FD_CODE_LEN; i += 4)
        put32(p + FD_CODE_OFF + i, 0x7C000000u + (uint32_t)i);
    for (i = 0; i < 72; i++)
        put32(p + FD_CODE_OFF + FD_SITE + 4 * i, fd_before[i]);
    for (i = 0; i < 10; i++)
        put32(p + FD_CODE_OFF + fd_need[i][0], fd_need[i][1]);
    if (corrupt == 1)
        p[FD_CODE_OFF + FD_SITE + 3] ^= 0x01;
    else if (corrupt == 2)
        p[FD_CODE_OFF + FD_SITE + 4 * 71 + 3] ^= 0x01;
    else if (corrupt >= 3)
        p[FD_CODE_OFF + fd_need[corrupt - 3][0] + 3] ^= 0x01;
}

static void fd_case(int corrupt, int real_sha_in)
{
    ch_buf b;
    char sha[65];
    fd_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_fontobjects_directory_patch(&b, real_sha_in ? NULL : sha, real_sha_in ? NULL : sha);
    g_hook_returned = 1;
}

static void case_fontdir_wrong_hash(void) { fd_case(0, 1); }
static void case_fontdir_wrong_first(void) { fd_case(1, 0); }
static void case_fontdir_wrong_last(void) { fd_case(2, 0); }
static void case_fontdir_wrong_leave(void) { fd_case(6, 0); }
static void case_fontdir_wrong_glue(void) { fd_case(11, 0); }
static void case_fontdir_wrong_result(void) { fd_case(0, 0); }

static struct {
    uint32_t size, numtables, version; /* the font resource */
    uint32_t size_err, read_err1, read_err2, no_cache;
    unsigned reads, news, inits, disposes;
    uint32_t new_len, read_len2, init_len;
} fd_mock;

static void fd_call(ppc_cpu *c, uint32_t target)
{
    uint32_t r3 = 0, k;

    switch (target) {
    case 0xE550u: /* RMCGetResourceSize(ref0, ref1, &size) */
        if (c->r[3] != 0x11111111u || c->r[4] != 0x22222222u)
            c->fault = 1;
        ppc_store(c, c->r[5], fd_mock.size);
        r3 = fd_mock.size_err;
        break;
    case 0xE778u: { /* RMCReadResource(ref0, ref1, 0, iov) */
        const uint32_t buf = ppc_load(c, c->r[6], 4), len = ppc_load(c, c->r[6] + 4, 4);
        uint8_t hdr[28] = { 0 };
        fd_mock.reads++;
        if (c->r[3] != 0x11111111u || c->r[4] != 0x22222222u || c->r[5] != 0 || ppc_load(c, c->r[6] + 8, 4) != 1)
            c->fault = 1;
        put32(hdr, fd_mock.version);
        put16(hdr + 4, fd_mock.numtables);
        if (fd_mock.reads == 1) {
            uint8_t *p = ppc_mem(c, buf, 28);
            if (len != 28)
                c->fault = 1;
            if (p)
                memcpy(p, hdr, fd_mock.size < 28 ? fd_mock.size : 28);
            r3 = fd_mock.read_err1 ? fd_mock.read_err1 : fd_mock.size < 28 ? (uint32_t)-607 : 0;
        } else {
            fd_mock.read_len2 = len;
            if (buf != 0x40000000u || len > fd_mock.size)
                c->fault = 1;
            r3 = fd_mock.read_err2;
        }
        break;
    }
    case 0x427Cu: /* TCNewDirectoryCache(font, length) */
        fd_mock.news++;
        fd_mock.new_len = c->r[4];
        r3 = fd_mock.no_cache ? 0 : 0x50000000u;
        if (c->r[3] != 0x33333333u)
            c->fault = 1;
        break;
    case 0x54C4u: /* TCCacheToDirectory(cache) */
        r3 = 0x40000000u;
        if (c->r[3] != 0x50000000u)
            c->fault = 1;
        break;
    case 0x45D4u: /* TCInitDirectoryCache(font, cache, length + 0x18) */
        fd_mock.inits++;
        fd_mock.init_len = c->r[5];
        r3 = 0x60000000u;
        if (c->r[3] != 0x33333333u || c->r[4] != 0x50000000u)
            c->fault = 1;
        break;
    case 0x43B8u: /* TCDisposeDirectoryCache(font, cache) */
        fd_mock.disposes++;
        if (c->r[3] != 0x33333333u || c->r[4] != 0x50000000u)
            c->fault = 1;
        break;
    default: c->fault = 1; break;
    }
    /* a callee may change every volatile register */
    for (k = 4; k <= 12; k++)
        c->r[k] = 0xBAD00000u + k;
    c->r[0] = 0xBAD00000u;
    c->ctr = 0xBADu;
    c->cr[0] = c->cr[1] = 1;
    c->r[3] = r3;
}

/* Run the patched window once; returns 56(r1), the function's result (0 = no directory), or 1 on a fault. */
static uint32_t fd_run(const ch_buf *b)
{
    static uint32_t code[FD_CODE_LEN / 4u];
    static uint8_t stack[0x100], rec[16];
    ppc_cpu c;
    uint32_t i;

    for (i = 0; i < FD_CODE_LEN / 4u; i++)
        code[i] = get32(b->p + FD_CODE_OFF + 4u * i);
    memset(stack, 0xA5, sizeof stack);
    put32(stack + 56, 0);
    put32(stack + 152, 0x20000000u);
    put32(rec, 0x33333333u);
    put32(rec + 8, 0x11111111u);
    put32(rec + 12, 0x22222222u);
    fd_mock.reads = fd_mock.news = fd_mock.inits = fd_mock.disposes = 0;
    memset(&c, 0, sizeof c);
    c.r[1] = 0x10000000u;
    c.reg[0].base = 0x10000000u;
    c.reg[0].len = sizeof stack;
    c.reg[0].p = stack;
    c.reg[1].base = 0x20000000u;
    c.reg[1].len = sizeof rec;
    c.reg[1].p = rec;
    c.n_reg = 2;
    c.code = code;
    c.n_code = FD_CODE_LEN / 4u;
    c.call = fd_call;
    c.stop[0] = 0x76CCu;
    if (ppc_run(&c, FD_SITE) != 0x76CCu || c.fault)
        return 1;
    return get32(stack + 56);
}

/* one font: size, table count, version, then the expected result, cache requests, inits and disposes */
static int fd_font(const ch_buf *b, const char *tag, uint32_t size, uint32_t numtables, uint32_t version,
                   uint32_t result, unsigned news, unsigned inits, unsigned disposes)
{
    uint32_t got;
    fd_mock.size = size;
    fd_mock.numtables = numtables;
    fd_mock.version = version;
    got = fd_run(b);
    if (got != result || fd_mock.news != news || fd_mock.inits != inits || fd_mock.disposes != disposes ||
        (inits && (fd_mock.new_len != 12 + 16 * numtables || fd_mock.read_len2 != fd_mock.new_len ||
                   fd_mock.init_len != fd_mock.new_len + 24))) {
        fprintf(stderr, "fontdir %s: result 0x%x, %u new, %u init, %u dispose\n", tag, (unsigned)got,
                fd_mock.news, fd_mock.inits, fd_mock.disposes);
        return 1;
    }
    return 0;
}

static int fd_behaviour(const ch_buf *b)
{
    const uint32_t ttf = 0x00010000u, ok = 0x60000000u;
    int bad = 0;

    memset(&fd_mock, 0, sizeof fd_mock);
    bad += fd_font(b, "good", 1000, 3, ttf, ok, 1, 1, 0);
    bad += fd_font(b, "exact size", 60, 3, ttf, ok, 1, 1, 0);
    bad += fd_font(b, "no tables, 12 bytes (short header read)", 12, 0, ttf, ok, 1, 1, 0);
    bad += fd_font(b, "0x1000 tables", 12 + 16 * 0x1000, 0x1000, ttf, ok, 1, 1, 0);
    bad += fd_font(b, "one byte short", 59, 3, ttf, 0, 0, 0, 0);
    bad += fd_font(b, "empty", 0, 3, ttf, 0, 0, 0, 0);
    bad += fd_font(b, "11 bytes", 11, 0, ttf, 0, 0, 0, 0);
    bad += fd_font(b, "version 0", 1000, 3, 0, 0, 0, 0, 0);
    bad += fd_font(b, "0x1001 tables", 0x100000u, 0x1001, ttf, 0, 0, 0, 0);
    bad += fd_font(b, "0xFFFF tables", 1000, 0xFFFF, ttf, 0, 0, 0, 0);
    fd_mock.size_err = (uint32_t)-192;
    bad += fd_font(b, "no size", 1000, 3, ttf, 0, 0, 0, 0);
    fd_mock.size_err = 0;
    fd_mock.read_err1 = (uint32_t)-192;
    bad += fd_font(b, "header read fails", 1000, 3, ttf, 0, 0, 0, 0);
    fd_mock.read_err1 = 0;
    fd_mock.no_cache = 1;
    bad += fd_font(b, "no cache block", 1000, 3, ttf, 0, 1, 0, 0);
    fd_mock.no_cache = 0;
    fd_mock.read_err2 = (uint32_t)-192;
    bad += fd_font(b, "directory read fails", 1000, 3, ttf, 0, 1, 0, 1);
    fd_mock.read_err2 = (uint32_t)-607;
    bad += fd_font(b, "directory read short", 1000, 3, ttf, ok, 1, 1, 0);
    fd_mock.read_err2 = 0;
    return bad;
}

static void case_fontdir_patch_ok(void)
{
    ch_buf b, e;
    char sha_in[65], sha_out[65];
    size_t i;
    fd_fork(&b, 0);
    fd_fork(&e, 0);
    for (i = 0; i < 72; i++)
        put32(e.p + FD_CODE_OFF + FD_SITE + 4 * i, fd_after[i]);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_fontobjects_directory_patch(&b, sha_in, sha_out);
    if (b.len != e.len || memcmp(b.p, e.p, b.len) != 0) {
        fprintf(stderr, "fontdir_patch_ok: the patched fork differs from the expected one\n");
        return;
    }
    if (fd_behaviour(&b))
        return;
    g_hook_returned = 1;
}

static void case_fontdir_real_ok(void)
{
    ch_buf b, r;
    if (!fbb20_read_pair("fontdir_real_ok", "/build/f35_38/fo.data", "/build/f35_38/FontObjectsBundle.b8.pef", &b, &r))
        return;
    ch_stage4b_test_fontobjects_directory_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "fontdir_real_ok: result differs from FontObjectsBundle.b8.pef\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ patches_unimplemented_trap_set (FBB-14).
 * A synthetic Patches data fork (the real length and code section place) with the 13 old words; the patched
 * instructions are run by the interpreter. */
#define TS_CODE_OFF 0x7B0u
#define TS_CODE_LEN 0x25E0u
#define TS_LEN 14724u

static const uint32_t ts_at[13] = { 0x1294u, 0x133Cu, 0x1340u, 0x1344u, 0x1348u, 0x1394u, 0x1398u,
                                    0x139Cu, 0x13A0u, 0x13A4u, 0x13A8u, 0x13ACu, 0x13B0u };
static const uint32_t ts_before[13] = { 0x41810100u, 0x38600000u, 0x2C030000u, 0x41820008u, 0x48000090u,
                                        0x38600000u, 0x2C030000u, 0x41820008u, 0x48000038u, 0x388200BCu,
                                        0x30A4089Cu, 0x30E408A4u, 0x310408C0u };
static const uint32_t ts_after[13] = { 0x418100B8u, 0x80610044u, 0x2C030003u, 0x40820008u, 0x4800004Cu,
                                       0x80810040u, 0x38A00000u, 0x90A4000Cu, 0x98A40011u, 0xA0C40012u,
                                       0x70C6FFDFu, 0xB0C40012u, 0x4BFFFF60u };

/* corrupt: 0 none, else word ts_at[corrupt - 1] is wrong */
static void ts_fork(ch_buf *b, int corrupt)
{
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, TS_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, TS_CODE_LEN, TS_CODE_LEN, TS_CODE_LEN, TS_CODE_OFF, 0);
    for (i = 0; i + 4 <= TS_CODE_LEN; i += 4)
        put32(p + TS_CODE_OFF + i, 0x7C000000u + (uint32_t)i);
    for (i = 0; i < 13; i++)
        put32(p + TS_CODE_OFF + ts_at[i], ts_before[i]);
    if (corrupt)
        p[TS_CODE_OFF + ts_at[corrupt - 1] + 3] ^= 0x01;
}

static void ts_case(int corrupt, int real_sha_in)
{
    ch_buf b;
    char sha[65];
    ts_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_patches_trap_set_patch(&b, real_sha_in ? NULL : sha, real_sha_in ? NULL : sha);
    g_hook_returned = 1;
}

static void case_trapset_wrong_hash(void) { ts_case(0, 1); }
static void case_trapset_wrong_bgt(void) { ts_case(1, 0); }
static void case_trapset_wrong_kind(void) { ts_case(2, 0); }
static void case_trapset_wrong_kind_last(void) { ts_case(5, 0); }
static void case_trapset_wrong_block(void) { ts_case(6, 0); }
static void case_trapset_wrong_block_last(void) { ts_case(13, 0); }
static void case_trapset_wrong_result(void) { ts_case(0, 0); }

/* Run the patched code from `from` until one of the two stops; the kind is at 68(r1) and the routine
 * descriptor's address at 64(r1). */
static uint32_t ts_run(const ch_buf *b, uint32_t from, uint32_t stop0, uint32_t stop1, uint32_t kind,
                       uint8_t desc[32])
{
    static uint32_t code[TS_CODE_LEN / 4u];
    uint8_t stack[0x80];
    ppc_cpu c;
    uint32_t i, where;

    for (i = 0; i < TS_CODE_LEN / 4u; i++)
        code[i] = get32(b->p + TS_CODE_OFF + 4u * i);
    memset(stack, 0, sizeof stack);
    put32(stack + 64, 0x20000000u);
    put32(stack + 68, kind);
    memset(&c, 0, sizeof c);
    c.r[1] = 0x10000000u;
    c.reg[0].base = 0x10000000u;
    c.reg[0].len = sizeof stack;
    c.reg[0].p = stack;
    c.reg[1].base = 0x20000000u;
    c.reg[1].len = 32;
    c.reg[1].p = desc;
    c.n_reg = 2;
    c.code = code;
    c.n_code = TS_CODE_LEN / 4u;
    c.stop[0] = stop0;
    c.stop[1] = stop1;
    where = ppc_run(&c, from);
    return c.fault ? 0xFFFFFFFFu : where;
}

static int ts_behaviour(const ch_buf *b)
{
    uint8_t desc[32], want[32];
    unsigned i;
    int bad = 0;

    for (i = 0; i < 32; i++)
        desc[i] = want[i] = 0xFF;
    memset(want + 12, 0, 4); /* procInfo */
    want[17] = 0;            /* ISA */
    want[19] = 0xDF;         /* flags: 0x20 cleared, the others kept */
    if (ts_run(b, 0x1394u, 0x1310u, 0, 3, desc) != 0x1310u || memcmp(desc, want, 32) != 0) {
        fprintf(stderr, "trapset: the reused block does not leave the expected descriptor\n");
        bad++;
    }
    if (ts_run(b, 0x133Cu, 0x1394u, 0x134Cu, 3, desc) != 0x1394u) {
        fprintf(stderr, "trapset: kind 3 does not reach the reused block\n");
        bad++;
    }
    if (ts_run(b, 0x133Cu, 0x1394u, 0x134Cu, 4, desc) != 0x134Cu) {
        fprintf(stderr, "trapset: kind 4 does not reach its assert\n");
        bad++;
    }
    return bad;
}

static void case_trapset_patch_ok(void)
{
    ch_buf b, e;
    char sha_in[65], sha_out[65];
    size_t i;
    ts_fork(&b, 0);
    ts_fork(&e, 0);
    for (i = 0; i < 13; i++)
        put32(e.p + TS_CODE_OFF + ts_at[i], ts_after[i]);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_patches_trap_set_patch(&b, sha_in, sha_out);
    if (b.len != e.len || memcmp(b.p, e.p, b.len) != 0) {
        fprintf(stderr, "trapset_patch_ok: the patched fork differs from the expected one\n");
        return;
    }
    if (ts_behaviour(&b))
        return;
    g_hook_returned = 1;
}

/* the input is the fork on the batch 7 goldens (scratch copy), the reference the finished FBB-14 library */
static void case_trapset_real_ok(void)
{
    ch_buf b, r;
    if (!fbb20_read_pair("trapset_real_ok", "/build/f35_38/pa.data", "/build/fbb14_b4/Patches.fix.pef", &b, &r))
        return;
    ch_stage4b_test_patches_trap_set_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "trapset_real_ok: result differs from Patches.fix.pef\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ patches_shared_record_copy (FBB-22).
 * The synthetic fork has the 11 old words; the patched instructions are run by the interpreter from the step of
 * SetUpTrapAddressPatch's loop (code+0x7B4). The real case also runs Apple's test and copy path. */
static const uint32_t sr_at[11] = { 0x07B4u, 0x07B8u, 0x13B4u, 0x13B8u, 0x13BCu, 0x13C0u, 0x13C4u, 0x13C8u,
                                    0x13CCu, 0x13D0u, 0x13D4u };
static const uint32_t sr_before[11] = { 0x80610060u, 0x48001899u, 0x38603F2Au, 0x3C633F2Au, 0x38802000u,
                                        0x38C00000u, 0x39200346u, 0x7CCA3378u, 0x48000F11u, 0x80410014u,
                                        0x48000004u };
static const uint32_t sr_after[11] = { 0x80A10050u, 0x48000BFDu, 0x80810088u, 0x80840004u, 0x1CA50014u,
                                       0x7CA52214u, 0x88A50010u, 0x2C050000u, 0x41820C84u, 0x38600001u,
                                       0x4E800020u };

/* corrupt: 0 none, else word sr_at[corrupt - 1] is wrong */
static void sr_fork(ch_buf *b, int corrupt)
{
    size_t i;
    ts_fork(b, 0);
    for (i = 0; i < 11; i++)
        put32(b->p + TS_CODE_OFF + sr_at[i], sr_before[i]);
    if (corrupt)
        b->p[TS_CODE_OFF + sr_at[corrupt - 1] + 3] ^= 0x01;
}

static void sr_case(int corrupt, int real_sha_in)
{
    ch_buf b;
    char sha[65];
    sr_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_patches_shared_record_patch(&b, real_sha_in ? NULL : sha, real_sha_in ? NULL : sha);
    g_hook_returned = 1;
}

static void case_sharedrec_wrong_hash(void) { sr_case(0, 1); }
static void case_sharedrec_wrong_reload(void) { sr_case(1, 0); }
static void case_sharedrec_wrong_call(void) { sr_case(2, 0); }
static void case_sharedrec_wrong_block(void) { sr_case(3, 0); }
static void case_sharedrec_wrong_block_last(void) { sr_case(11, 0); }
static void case_sharedrec_wrong_result(void) { sr_case(0, 0); }

/* applying the op to its own result is refused */
static void case_sharedrec_twice(void)
{
    ch_buf b;
    char sha[65], sha_out[65];
    size_t i;
    sr_fork(&b, 0);
    ch_sha256_hex(b.p, b.len, sha);
    for (i = 0; i < 11; i++)
        put32(b.p + TS_CODE_OFF + sr_at[i], sr_after[i]);
    ch_sha256_hex(b.p, b.len, sha_out);
    for (i = 0; i < 11; i++)
        put32(b.p + TS_CODE_OFF + sr_at[i], sr_before[i]);
    ch_stage4b_test_patches_shared_record_patch(&b, sha, sha_out);
    ch_stage4b_test_patches_shared_record_patch(&b, sha, sha_out);
    g_hook_returned = 1;
}

/* guest addresses of the model of SetUpTrapAddressPatch's frame and data */
#define SR_STACK 0x10000000u /* 0x200 B; r1 = SR_STACK + 0x100 */
#define SR_DATA 0x20000000u  /* TrapSpec +0, descriptor +0x40, patch info +0x100, TVects +0x140 */
#define SR_TOC 0x30000000u   /* Apple's test: handler addresses at r2+3156, their count at r2+3172 */
#define SR_TV (SR_DATA + 0x200u)    /* the record's transition vector */
#define SR_COPY (SR_DATA + 0x140u)  /* info->TVects */
#define SR_OTHER 0x0BAD0000u /* an unimplemented handler that is not the record's */

/* One loop step for record `index` whose reserved1 is `mark`; `unimpl` is the one address in Apple's list of
 * unimplemented handlers (SR_TV makes the record's own vector one of them). */
static uint32_t sr_run(const ch_buf *b, ppc_cpu *c, uint8_t data[0x240], uint32_t index, uint8_t mark,
                       uint32_t unimpl, uint32_t stop0, uint32_t stop1)
{
    static uint32_t code[TS_CODE_LEN / 4u];
    static uint8_t stack[0x200], toc[0xD00];
    uint32_t i;

    for (i = 0; i < TS_CODE_LEN / 4u; i++)
        code[i] = get32(b->p + TS_CODE_OFF + 4u * i);
    memset(stack, 0, sizeof stack);
    memset(toc, 0, sizeof toc);
    memset(data, 0, 0x240);
    put32(data + 4, SR_DATA + 0x40u);
    data[0x40 + 16 + 20u * index] = mark;           /* descriptor + 12 + 20*index + 4 */
    put32(data + 0x100 + 8, SR_COPY);
    put32(data + 0x200, 0x1234u);
    put32(data + 0x204, 0x00C0FFEEu);
    put32(toc + 3156, unimpl);
    put32(toc + 3172, 1);
    put32(stack + 0x100 + 76, SR_DATA + 0x100u);
    put32(stack + 0x100 + 80, index);
    put32(stack + 0x100 + 96, SR_TV);
    put32(stack + 0x100 + 136, SR_DATA);
    memset(c, 0, sizeof *c);
    c->r[1] = SR_STACK + 0x100u;
    c->r[2] = SR_TOC;
    c->r[3] = SR_TV;
    c->reg[0].base = SR_STACK;
    c->reg[0].len = sizeof stack;
    c->reg[0].p = stack;
    c->reg[1].base = SR_DATA;
    c->reg[1].len = 0x240;
    c->reg[1].p = data;
    c->reg[2].base = SR_TOC;
    c->reg[2].len = sizeof toc;
    c->reg[2].p = toc;
    c->n_reg = 3;
    c->code = code;
    c->n_code = TS_CODE_LEN / 4u;
    c->local_hi = TS_CODE_LEN;
    c->stop[0] = stop0;
    c->stop[1] = stop1;
    return ppc_run(c, 0x7B4u);
}

/* the patched words only: marked returns to 0x7BC with 1, unmarked reaches Apple's test with r3 and LR intact */
static int sr_behaviour(const ch_buf *b)
{
    static const uint8_t marks[3] = { 1, 0x80, 0 };
    uint8_t data[0x240];
    ppc_cpu c;
    unsigned m, i;
    int bad = 0;

    for (m = 0; m < 3; m++)
        for (i = 0; i < 6; i += 5) {
            const uint32_t where = sr_run(b, &c, data, i, marks[m], SR_OTHER, 0x7BCu, 0x2050u);
            const int ok = marks[m] ? where == 0x7BCu && c.r[3] == 1u
                                    : where == 0x2050u && c.r[3] == SR_TV && c.lr == 0x7BCu;
            if (!ok || c.r[1] != SR_STACK + 0x100u || c.r[2] != SR_TOC) {
                fprintf(stderr, "sharedrec: mark %u record %u: at 0x%x r3=0x%x\n", marks[m], i, (unsigned)where,
                        (unsigned)c.r[3]);
                bad++;
            }
        }
    return bad;
}

static void case_sharedrec_patch_ok(void)
{
    ch_buf b, e;
    char sha_in[65], sha_out[65];
    size_t i;
    sr_fork(&b, 0);
    sr_fork(&e, 0);
    for (i = 0; i < 11; i++)
        put32(e.p + TS_CODE_OFF + sr_at[i], sr_after[i]);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_patches_shared_record_patch(&b, sha_in, sha_out);
    if (b.len != e.len || memcmp(b.p, e.p, b.len) != 0) {
        fprintf(stderr, "sharedrec_patch_ok: the patched fork differs from the expected one\n");
        return;
    }
    if (sr_behaviour(&b))
        return;
    g_hook_returned = 1;
}

/* the finished FBB-14 library (scratch copy): pinned hashes, FBB-14's block still works, and the loop step with
 * Apple's own test and copy path (0x808 = the path that patches the vector, 0x8C8 = copied) */
static void case_sharedrec_real_ok(void)
{
    static const struct { uint8_t mark; uint32_t unimpl, to; } step[3] = {
        { 1, SR_OTHER, 0x8C8u }, { 0, SR_OTHER, 0x808u }, { 0, SR_TV, 0x8C8u }
    };
    ch_buf b, r;
    uint8_t data[0x240];
    ppc_cpu c;
    unsigned s;

    if (!fbb20_read_pair("sharedrec_real_ok", "/build/fbb14_b4/Patches.fix.pef", "/build/fbb14_b4/Patches.fix.pef",
                         &b, &r))
        return;
    ch_stage4b_test_patches_shared_record_patch(&b, NULL, NULL);
    if (sr_behaviour(&b) || ts_behaviour(&b))
        return;
    for (s = 0; s < 3; s++) {
        const uint32_t where = sr_run(&b, &c, data, 3, step[s].mark, step[s].unimpl, 0x808u, 0x8C8u);
        const int copied = step[s].to == 0x8C8u;
        if (where != step[s].to || get32(data + 0x200) != 0x1234u || get32(data + 0x204) != 0x00C0FFEEu ||
            get32(data + 0x140 + 24) != (copied ? 0x1234u : 0u) ||
            get32(data + 0x140 + 28) != (copied ? 0x00C0FFEEu : 0u)) {
            fprintf(stderr, "sharedrec_real_ok: step %u ends at 0x%x\n", s, (unsigned)where);
            return;
        }
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ B4 batch 11: in-place word patches
 * (F-41, F-45, F-42, F-44 step 1). One synthetic data fork builder for the four ops: section 0 is a word
 * pattern with the op's old words at its offsets. The real cases run on scratch copies of the libraries of the
 * batch 10 image (skipped when those are not there); the op's own pinned hashes are the check. */
#define B11_CODE_OFF 0x80u

typedef struct {
    const uint32_t *off, *before, *after;
    size_t n;
    void (*hook)(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
} b11_op;

static const uint32_t ctxtype_at[] = {
    0x00000C58u,
};
static const uint32_t ctxtype_before[] = {
    0x480000A0u,
};
static const uint32_t ctxtype_after[] = {
    0x48000004u,
};
static const b11_op b11_ctxtype = { ctxtype_at, ctxtype_before, ctxtype_after, sizeof ctxtype_at / sizeof ctxtype_at[0],
    ch_stage4b_test_context_layer_type_patch };

static const uint32_t floatcls_at[] = {
    0x0001C008u, 0x0001C00Cu, 0x0001C010u, 0x0001C014u, 0x0001C018u, 0x0001C01Cu,
    0x0001C020u, 0x0001C024u, 0x0001C028u, 0x0001C02Cu, 0x0001C030u, 0x0001C034u,
    0x0001C038u, 0x0001C03Cu, 0x0001C040u, 0x0001C044u, 0x0001C048u, 0x0001C04Cu,
};
static const uint32_t floatcls_before[] = {
    0x54A5073Eu, 0x2C850001u, 0x4086001Cu, 0x80C100ACu, 0x38E0FFFFu, 0x7F063840u,
    0x409A000Cu, 0x39000000u, 0xB1010074u, 0xA92100AAu, 0x5529073Eu, 0x2F890003u,
    0x409E0018u, 0x814100ACu, 0x280A0000u, 0x4082000Cu, 0x39600000u, 0xB1610074u,
};
static const uint32_t floatcls_after[] = {
    0x7CA62670u, 0x2C86007Cu, 0x41860040u, 0x54A5073Eu, 0x80C100ACu, 0x2C850001u,
    0x40860010u, 0x2F06FFFFu, 0x409A0028u, 0x48000014u, 0x2F850003u, 0x409E001Cu,
    0x28060000u, 0x40820014u, 0x39000000u, 0xB1010074u, 0x60000000u, 0x60000000u,
};
static const b11_op b11_floatcls = { floatcls_at, floatcls_before, floatcls_after, sizeof floatcls_at / sizeof floatcls_at[0],
    ch_stage4b_test_float_wdef_class_patch };

static const uint32_t rejoin_at[] = {
    0x0000D900u, 0x0000D904u, 0x0000D908u, 0x0000D90Cu, 0x0000D910u, 0x0000D914u,
    0x0000D918u, 0x0000D91Cu, 0x0000D920u, 0x0000D924u, 0x0000D928u, 0x0000D92Cu,
    0x0000D930u, 0x0000D934u, 0x0000D938u, 0x0000D93Cu, 0x0000D940u, 0x0000D944u,
    0x0000D948u, 0x0000D94Cu,
};
static const uint32_t rejoin_before[] = {
    0x81810044u, 0x91810048u, 0x80610048u, 0x2B830000u, 0x419E0040u, 0x80810048u,
    0x38A00001u, 0x98A40021u, 0x80C10048u, 0x81060010u, 0x80E80000u, 0x80670010u,
    0x38810048u, 0x4BFFC8F1u, 0x60000000u, 0xB061003Cu, 0x80810048u, 0x28040000u,
    0x41820008u, 0x4BFFFFC8u,
};
static const uint32_t rejoin_after[] = {
    0x80810044u, 0x90810048u, 0x28040000u, 0x41820044u, 0x38A00001u, 0x98A40021u,
    0x80040024u, 0x28000006u, 0x4082000Cu, 0x38000000u, 0x90040024u, 0x81040010u,
    0x80E80000u, 0x80670010u, 0x38810048u, 0x4BFFC8E9u, 0x80810048u, 0x28040000u,
    0x4082FFC8u, 0x60000000u,
};
static const b11_op b11_rejoin = { rejoin_at, rejoin_before, rejoin_after, sizeof rejoin_at / sizeof rejoin_at[0],
    ch_stage4b_test_rejoin_chain_priority_patch };

static const uint32_t aeown_at[] = {
    0x00001048u, 0x000010E4u, 0x00001B44u, 0x00001B48u, 0x00001B4Cu, 0x00002E38u,
    0x00002E3Cu, 0x00002E40u, 0x00002E44u, 0x00002E48u, 0x00002E4Cu, 0x00002E50u,
    0x00002E54u, 0x00002E58u, 0x00002E5Cu, 0x00002E60u, 0x00002E64u, 0x00002E68u,
    0x00002F80u, 0x00002F84u, 0x00002F88u, 0x00002F8Cu, 0x00002F90u, 0x00002F94u,
    0x00002F98u, 0x00002FDCu, 0x00002FE0u, 0x00002FE4u, 0x00002FE8u, 0x00002FECu,
    0x00002FF0u, 0x00002FF4u, 0x00002FF8u, 0x00002FFCu, 0x00003000u, 0x00003004u,
    0x00003008u, 0x0000300Cu, 0x00003010u, 0x00003014u, 0x00003018u, 0x0000301Cu,
    0x00003020u, 0x00003024u, 0x00003028u, 0x0000302Cu, 0x00003030u, 0x00003034u,
    0x00003038u, 0x0000303Cu, 0x00003040u, 0x00003044u, 0x00003048u, 0x00003054u,
    0x00003058u, 0x0000305Cu, 0x00003060u,
};
static const uint32_t aeown_before[] = {
    0x40820008u, 0x40820008u, 0x80A2FFC4u, 0x31050010u, 0x38603F2Au, 0x90E10038u,
    0x81010038u, 0x81280000u, 0x39406C69u, 0x3D4A6B65u, 0x7D4A50F8u, 0x7C895040u,
    0x4186000Cu, 0x3860F958u, 0x48000014u, 0x81610038u, 0x8181005Cu, 0x916C0000u,
    0x90610018u, 0x9081001Cu, 0x80610018u, 0x80830004u, 0x80A40000u, 0x80C1001Cu,
    0x90C50004u, 0x80610058u, 0x4BFFFBD5u, 0x60000000u, 0x2C030000u, 0x4082000Cu,
    0x3860F958u, 0x48000074u, 0x80810058u, 0x80A40004u, 0x80C50000u, 0x80E60004u,
    0x90E10038u, 0x81010038u, 0x28880000u, 0x41860050u, 0x81210038u, 0x8149000Cu,
    0x2B0A0000u, 0x419A0014u, 0x81610038u, 0x806B000Cu, 0x4800495Du, 0x80410014u,
    0x80610038u, 0x48004909u, 0x80410014u, 0x7C7F1B78u, 0x7FE3FB78u, 0x60000000u,
    0x80610038u, 0x48004901u, 0x80410014u,
};
static const uint32_t aeown_after[] = {
    0x408201D8u, 0x4082013Cu, 0x806100ACu, 0x48000E5Du, 0x4800042Cu, 0x28070000u,
    0x4182FFE4u, 0x81270000u, 0x3D40949Au, 0x614A9396u, 0x7C095040u, 0x4082FFD0u,
    0x8181005Cu, 0x90EC0000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u,
    0x80A30004u, 0x80C50000u, 0x90860004u, 0x80040004u, 0x28000000u, 0x40820008u,
    0x90A40004u, 0x4BFFFBD9u, 0x2C030000u, 0x41820080u, 0x80810058u, 0x80A40004u,
    0x80C50000u, 0x83E60004u, 0x281F0000u, 0x41820068u, 0x813F0000u, 0x3D40949Au,
    0x614A9396u, 0x7C095040u, 0x40820054u, 0x817F0004u, 0x7C0B2840u, 0x40820048u,
    0x38000000u, 0x901F0000u, 0x901F0004u, 0x807F000Cu, 0x28030000u, 0x4182000Cu,
    0x48004955u, 0x80410014u, 0x7FE3FB78u, 0x48004901u, 0x80410014u, 0x7FE3FB78u,
    0x48004905u, 0x80410014u, 0x60000000u,
};
static const b11_op b11_aeown = { aeown_at, aeown_before, aeown_after, sizeof aeown_at / sizeof aeown_at[0],
    ch_stage4b_test_desc_info_owner_patch };

/* corrupt: 0 none, else old word corrupt - 1 is wrong; after: the fork holds the new words */
static void b11_fork(const b11_op *o, ch_buf *b, int corrupt, int after)
{
    const uint32_t code_len = o->off[o->n - 1] + 0x40u;
    uint8_t *p;
    uint32_t i;
    size_t k;

    ch_buf_init(b);
    ch_buf_zero(b, B11_CODE_OFF + code_len);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, code_len, code_len, code_len, B11_CODE_OFF, 0);
    for (i = 0; i + 4 <= code_len; i += 4)
        put32(p + B11_CODE_OFF + i, 0x7C000000u + i);
    for (k = 0; k < o->n; k++)
        put32(p + B11_CODE_OFF + o->off[k], after ? o->after[k] : o->before[k]);
    if (corrupt)
        p[B11_CODE_OFF + o->off[corrupt - 1] + 3] ^= 0x01;
}

/* a refused input: wrong hash (real pins), one wrong old word, or an unexpected result */
static void b11_case(const b11_op *o, int corrupt, int real_sha_in)
{
    ch_buf b;
    char sha[65];

    b11_fork(o, &b, corrupt, 0);
    ch_sha256_hex(b.p, b.len, sha);
    o->hook(&b, real_sha_in ? NULL : sha, real_sha_in ? NULL : sha);
    g_hook_returned = 1;
}

static void b11_hashes(const b11_op *o, char sha_in[65], char sha_out[65])
{
    ch_buf b, e;

    b11_fork(o, &b, 0, 0);
    b11_fork(o, &e, 0, 1);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_buf_free(&b);
    ch_buf_free(&e);
}

static void b11_patch_ok(const b11_op *o)
{
    ch_buf b, e;
    char sha_in[65], sha_out[65];

    b11_hashes(o, sha_in, sha_out);
    b11_fork(o, &b, 0, 0);
    b11_fork(o, &e, 0, 1);
    o->hook(&b, sha_in, sha_out);
    if (b.len != e.len || memcmp(b.p, e.p, b.len) != 0) {
        fprintf(stderr, "batch 11: the patched fork differs from the expected one\n");
        return;
    }
    g_hook_returned = 1;
}

/* applying an op to its own result is refused */
static void b11_twice(const b11_op *o)
{
    ch_buf b;
    char sha_in[65], sha_out[65];

    b11_hashes(o, sha_in, sha_out);
    b11_fork(o, &b, 0, 0);
    o->hook(&b, sha_in, sha_out);
    o->hook(&b, sha_in, sha_out);
    g_hook_returned = 1;
}

static void case_ctxtype_wrong_hash(void) { b11_case(&b11_ctxtype, 0, 1); }
static void case_ctxtype_wrong_first(void) { b11_case(&b11_ctxtype, 1, 0); }
static void case_ctxtype_wrong_result(void) { b11_case(&b11_ctxtype, 0, 0); }
static void case_ctxtype_twice(void) { b11_twice(&b11_ctxtype); }
static void case_ctxtype_patch_ok(void) { b11_patch_ok(&b11_ctxtype); }

static void case_floatcls_wrong_hash(void) { b11_case(&b11_floatcls, 0, 1); }
static void case_floatcls_wrong_first(void) { b11_case(&b11_floatcls, 1, 0); }
static void case_floatcls_wrong_last(void) { b11_case(&b11_floatcls, 18, 0); }
static void case_floatcls_wrong_result(void) { b11_case(&b11_floatcls, 0, 0); }
static void case_floatcls_twice(void) { b11_twice(&b11_floatcls); }
static void case_floatcls_patch_ok(void) { b11_patch_ok(&b11_floatcls); }

static void case_rejoin_wrong_hash(void) { b11_case(&b11_rejoin, 0, 1); }
static void case_rejoin_wrong_first(void) { b11_case(&b11_rejoin, 1, 0); }
static void case_rejoin_wrong_last(void) { b11_case(&b11_rejoin, 20, 0); }
static void case_rejoin_wrong_result(void) { b11_case(&b11_rejoin, 0, 0); }
static void case_rejoin_twice(void) { b11_twice(&b11_rejoin); }
static void case_rejoin_patch_ok(void) { b11_patch_ok(&b11_rejoin); }

static void case_aeown_wrong_hash(void) { b11_case(&b11_aeown, 0, 1); }
static void case_aeown_wrong_first(void) { b11_case(&b11_aeown, 1, 0); }
static void case_aeown_wrong_last(void) { b11_case(&b11_aeown, 57, 0); }
static void case_aeown_wrong_result(void) { b11_case(&b11_aeown, 0, 0); }
static void case_aeown_twice(void) { b11_twice(&b11_aeown); }
static void case_aeown_patch_ok(void) { b11_patch_ok(&b11_aeown); }

static void case_ctxtype_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("ctxtype_real_ok", "/build/b4b11/Windows.data", "/build/b4b11/Windows.data", &b, &r))
        return;
    ch_stage4b_test_context_layer_type_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

static void case_floatcls_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("floatcls_real_ok", "/build/b4b11/Windows.data", "/build/b4b11/Windows.data", &b, &r))
        return;
    ch_stage4b_test_context_layer_type_patch(&b, NULL, NULL);
    ch_stage4b_test_float_wdef_class_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

static void case_rejoin_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("rejoin_real_ok", "/build/b4b11/Resources.data", "/build/b4b11/Resources.data", &b, &r))
        return;
    ch_stage4b_test_rejoin_chain_priority_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

static void case_aeown_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("aeown_real_ok", "/build/b4b11/AEL.data", "/build/b4b11/AEL.data", &b, &r))
        return;
    ch_stage4b_test_desc_info_owner_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ privateinterfacelib_fragregisterfilelibs (F-43).
 * The synthetic input is a loader-only fragment with D11E4's two import libraries (lo_pef_fixture.h); the
 * output is read back with the linkage reader. */
static void pi_fork(ch_buf *b)
{
    static const fx_lib libs[2] = { { "LowMem", 1, 0, 0 }, { "TextUtils", 1, 0, 0 } };

    fx_build(b, libs, 2, 2, 1, NULL, 0, 0);
}

/* 1 if the fragment has the added re-export, from its own import library, beside the two old ones */
static int pi_linkage_ok(const ch_buf *b)
{
    static const char *const libs[3] = { "LowMem", "TextUtils", "CodeFragments" };
    ch_pef_linkage l;
    char err[160];
    unsigned i, found = 0;
    int ok;

    if (ch_pef_linkage_read(b->p, b->len, &l, err, sizeof err) != 0) {
        fprintf(stderr, "privateif: %s\n", err);
        return 0;
    }
    ok = l.n_libs == 3 && l.n_imps == 3 && l.n_exps == 3;
    for (i = 0; ok && i < 3; i++) {
        ok = strcmp(l.libs[i].name, libs[i]) == 0 && l.libs[i].count == 1 && l.libs[i].first == i && !l.libs[i].weak;
        found += strcmp(l.exps[i].name, "FragRegisterFileLibs") == 0;
    }
    ok = ok && strcmp(l.imps[2].name, "FragRegisterFileLibs") == 0 && !l.imps[2].weak;
    ch_pef_linkage_free(&l);
    return ok && found == 1;
}

/* real_in: check against the real input hash; bad_out: expect another result */
static void pi_case(int real_in, int bad_out, size_t max_len)
{
    ch_buf b;
    char sha[65];

    pi_fork(&b);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_privateif_patch(&b, real_in ? NULL : sha, bad_out ? sha : NULL, max_len);
    g_hook_returned = 1;
}

/* the real output pin does not fit the synthetic fragment, so the good cases pin the helper's own result */
static void pi_good_hashes(char sha_in[65], char sha_out[65])
{
    ch_buf b, e;

    pi_fork(&b);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_pef_add_reexport(b.p, b.len, "CodeFragments", "FragRegisterFileLibs", CH_PEF_TVECT_SYMBOL, &e);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_buf_free(&b);
    ch_buf_free(&e);
}

static void case_privateif_wrong_hash(void) { pi_case(1, 0, 4096); }
static void case_privateif_wrong_result(void) { pi_case(0, 1, 4096); }

static void case_privateif_too_big(void)
{
    ch_buf b;
    char sha_in[65], sha_out[65];

    pi_good_hashes(sha_in, sha_out);
    pi_fork(&b);
    ch_stage4b_test_privateif_patch(&b, sha_in, sha_out, b.len);
    g_hook_returned = 1;
}

static void case_privateif_twice(void)
{
    ch_buf b;
    char sha_in[65], sha_out[65];

    pi_good_hashes(sha_in, sha_out);
    pi_fork(&b);
    ch_stage4b_test_privateif_patch(&b, sha_in, sha_out, 4096);
    ch_stage4b_test_privateif_patch(&b, sha_in, sha_out, 4096);
    g_hook_returned = 1;
}

static void case_privateif_patch_ok(void)
{
    ch_buf b;
    char sha_in[65], sha_out[65];

    pi_good_hashes(sha_in, sha_out);
    pi_fork(&b);
    ch_stage4b_test_privateif_patch(&b, sha_in, sha_out, 4096);
    if (!pi_linkage_ok(&b)) {
        fprintf(stderr, "privateif_patch_ok: unexpected fragment\n");
        return;
    }
    g_hook_returned = 1;
}

static void case_privateif_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("privateif_real_ok", "/build/b4b11/PIL.data", "/build/b4b11/PIL.data", &b, &r))
        return;
    ch_stage4b_test_privateif_patch(&b, NULL, NULL, 4096);
    if (b.len != 352 || !pi_linkage_ok(&b)) {
        fprintf(stderr, "privateif_real_ok: unexpected fragment\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ resources_decompress_limits (F-38).
 * The op writes four words and two code areas. Synthetic fork: section 0 long enough for the second area,
 * with the four old words. The decoders themselves are tested in test_resource_decompress_limits.c. */
#define RDL_T_LEN 0x11100u

static const uint32_t rdl_at[4] = { 0x61A4u, 0x65F4u, 0xFD08u, 0x10BB8u };
static const uint32_t rdl_before[4] = { 0x4800B0ADu, 0x4800AC5Du, 0x7C0802A6u, 0x7C0802A6u };
static const uint32_t rdl_after[4] = { 0x4800AE65u, 0x4800A9E1u, 0x80E10000u, 0x80E10000u };

/* corrupt: 0 none, else old word corrupt - 1 is wrong */
static void rdl_t_fork(ch_buf *b, int corrupt)
{
    uint8_t *p;
    int k;

    ch_buf_init(b);
    ch_buf_zero(b, B11_CODE_OFF + RDL_T_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, RDL_T_LEN, RDL_T_LEN, RDL_T_LEN, B11_CODE_OFF, 0);
    for (k = 0; k < 4; k++)
        put32(p + B11_CODE_OFF + rdl_at[k], rdl_before[k] ^ (uint32_t)(corrupt == k + 1));
}

static void rdl_t_case(int corrupt, int real_sha_in)
{
    ch_buf b;
    char sha[65];

    rdl_t_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_decompress_limits_patch(&b, real_sha_in ? NULL : sha, sha);
    g_hook_returned = 1;
}

static void case_rdl_wrong_hash(void) { rdl_t_case(0, 1); }
static void case_rdl_wrong_first(void) { rdl_t_case(1, 0); }
static void case_rdl_wrong_last(void) { rdl_t_case(4, 0); }
static void case_rdl_wrong_result(void) { rdl_t_case(0, 0); }

static void case_rdl_patch_ok(void)
{
    ch_buf b, e;
    char sha[65], out[65];
    int k;

    rdl_t_fork(&b, 0);
    rdl_t_fork(&e, 0);
    for (k = 0; k < 4; k++)
        put32(e.p + B11_CODE_OFF + rdl_at[k], rdl_after[k]);
    /* the two areas are the tracked blob's, which begins at the first area and spans both */
    memcpy(e.p + B11_CODE_OFF + 0xFD08u, ch_rdl_blob, 0xC44u);
    memcpy(e.p + B11_CODE_OFF + 0x10BB8u, ch_rdl_blob + (0x10BB8u - 0xFD08u), 0x494u);
    ch_sha256_hex(b.p, b.len, sha);
    ch_sha256_hex(e.p, e.len, out);
    ch_stage4b_test_decompress_limits_patch(&b, sha, out);
    g_hook_returned = 1;
}

static void case_rdl_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("rdl_real_ok", "/build/b4b11/Resources.data", "/build/b4b11/Resources.data", &b, &r))
        return;
    ch_stage4b_test_rejoin_chain_priority_patch(&b, NULL, NULL);
    ch_stage4b_test_decompress_limits_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ finder_keep_start_folder (F-46): the batch 11 word
 * patch cases on its 25 words. */
static const uint32_t start_at[] = {
    0x000498B8u, 0x000498BCu, 0x000498C0u, 0x000498C4u, 0x000498C8u, 0x000498CCu,
    0x000498D0u, 0x000498D4u, 0x000498D8u, 0x000498DCu, 0x000498E0u, 0x000498E4u,
    0x000498E8u, 0x000498ECu, 0x000498F0u, 0x000498F4u, 0x000498F8u, 0x000498FCu,
    0x00049900u, 0x00049904u, 0x00049908u, 0x0004990Cu, 0x00049910u, 0x00049914u,
    0x00049918u,
};
static const uint32_t start_before[] = {
    0x7F83E378u, 0x7FA4EB78u, 0x480021CDu, 0x60000000u, 0x7C7E1B78u, 0x2C1E0000u,
    0x41820108u, 0x3BE00000u, 0x7FA3EB78u, 0xA89C0088u, 0x7FC5F378u, 0x4BFCA8D1u,
    0x60000000u, 0x5460063Eu, 0x28000000u, 0x41820028u, 0x7FA3EB78u, 0xA89C0088u,
    0x7FC5F378u, 0x4BFCA71Du, 0x60000000u, 0x5460063Eu, 0x28000000u, 0x41820008u,
    0x3BE00001u,
};
static const uint32_t start_after[] = {
    0x480021D5u, 0x7C7E1B79u, 0x41820118u, 0x2C1D0000u, 0x40820018u, 0x7F83E378u,
    0x38800001u, 0x480021B9u, 0x7C03F000u, 0x418200FCu, 0x3BE00000u, 0x7FA3EB78u,
    0xA89C0088u, 0x7FC5F378u, 0x4BFCA8C5u, 0x5460063Fu, 0x41820024u, 0x7FA3EB78u,
    0xA89C0088u, 0x7FC5F378u, 0x4BFCA719u, 0x5460063Fu, 0x4182000Cu, 0x3BE00001u,
    0x60000000u,
};
static const b11_op b11_start = { start_at, start_before, start_after, sizeof start_at / sizeof start_at[0],
    ch_stage4b_test_start_folder_patch };

static void case_f46_start_wrong_hash(void) { b11_case(&b11_start, 0, 1); }
static void case_f46_start_wrong_first(void) { b11_case(&b11_start, 1, 0); }
static void case_f46_start_wrong_last(void) { b11_case(&b11_start, 25, 0); }
static void case_f46_start_wrong_result(void) { b11_case(&b11_start, 0, 0); }
static void case_f46_start_twice(void) { b11_twice(&b11_start); }
static void case_f46_start_patch_ok(void) { b11_patch_ok(&b11_start); }

static void case_f46_start_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("f46_start_real_ok", "/build/b4b11/Finder.data", "/build/b4b11/Finder.data", &b, &r))
        return;
    ch_stage4b_test_start_folder_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ fbufati_setsyncs_crtc and menus_item_title_release:
 * the old and new words written out independently of stage4b.c. The real cases run on scratch copies of the two
 * data forks (skipped when those are not there). */
static const uint32_t sync_at[] = {
    0x00003308u, 0x0000330Cu, 0x00003310u, 0x00003314u, 0x00003318u, 0x0000331Cu,
    0x00003320u, 0x00003324u, 0x00003328u, 0x0000332Cu, 0x00003330u, 0x00003334u,
    0x00003338u, 0x0000333Cu, 0x00003340u,
};
static const uint32_t sync_before[] = {
    0x7C0802A6u, 0x90010008u, 0x9421FFC0u, 0x90610058u, 0x9081005Cu, 0x80610058u,
    0x3880FFFFu, 0x80C1005Cu, 0x54C507BEu, 0x48000169u, 0x60000000u, 0x80010048u,
    0x38210040u, 0x7C0803A6u, 0x4E800020u,
};
static const uint32_t sync_after[] = {
    0x80E300F4u, 0x548507BEu, 0x88C7001Cu, 0x70C600B3u, 0x50A6173Au, 0x2C050000u,
    0x41820008u, 0x60C60040u, 0x98C7001Cu, 0x7C0006ACu, 0x3880FFFFu, 0x48000160u,
    0x60000000u, 0x60000000u, 0x60000000u,
};
static const b11_op b11_sync = { sync_at, sync_before, sync_after, sizeof sync_at / sizeof sync_at[0],
    ch_stage4b_test_fbufati_setsyncs_patch };

static void case_setsyncs_wrong_hash(void) { b11_case(&b11_sync, 0, 1); }
static void case_setsyncs_wrong_first(void) { b11_case(&b11_sync, 1, 0); }
static void case_setsyncs_wrong_last(void) { b11_case(&b11_sync, 15, 0); }
static void case_setsyncs_wrong_result(void) { b11_case(&b11_sync, 0, 0); }
static void case_setsyncs_twice(void) { b11_twice(&b11_sync); }
static void case_setsyncs_patch_ok(void) { b11_patch_ok(&b11_sync); }

static void case_setsyncs_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("setsyncs_real_ok", "/build/b12ops/FBufATIPlugin.data", "/build/b12ops/FBufATIPlugin.data",
                         &b, &r))
        return;
    ch_stage4b_test_fbufati_setsyncs_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

static const uint32_t it_at[] = {
    0x00007E8Cu, 0x00007EF4u, 0x00007EF8u, 0x00007EFCu, 0x00007F00u, 0x00007F04u,
    0x00007F08u, 0x00007F0Cu, 0x00007F10u, 0x00007F14u, 0x00007F18u, 0x00007F1Cu,
    0x00007F20u, 0x00007F24u, 0x00007F28u, 0x00007F2Cu, 0x00007F30u, 0x00007F34u,
    0x00007F38u, 0x00007984u, 0x00007AFCu, 0x00007B00u, 0x00007B04u, 0x00007B08u,
    0x00007B0Cu, 0x00007B10u, 0x00007B14u, 0x00007B18u, 0x00007B1Cu, 0x00007B20u,
    0x00007B24u, 0x00007B28u, 0x00007B2Cu, 0x00007B30u, 0x00007B34u, 0x00007B38u,
    0x00007B3Cu, 0x00013520u, 0x00013524u, 0x00013528u, 0x0001352Cu, 0x00013530u,
    0x00013534u, 0x00013538u, 0x0001353Cu, 0x00013540u, 0x00013544u, 0x00013548u,
    0x0001354Cu, 0x00013550u, 0x00013554u, 0x00013558u, 0x0001355Cu, 0x00013560u,
    0x00013564u, 0x00013568u, 0x0001356Cu, 0x00013570u, 0x00013574u, 0x00013578u,
    0x0001357Cu, 0x00013580u, 0x00013584u, 0x00013588u, 0x0001358Cu, 0x00013590u,
    0x00013594u, 0x00013598u, 0x0001359Cu, 0x000135A0u, 0x000135A4u, 0x000135A8u,
};
static const uint32_t it_before[] = {
    0x418200B0u, 0x80810040u, 0x2C040000u, 0x40820008u, 0x4800003Cu, 0x38C2056Cu,
    0x30A62600u, 0x80E2FF7Cu, 0x30C72610u, 0x31072644u, 0x38603F2Au, 0x3C633F2Au,
    0x38802000u, 0x38E00000u, 0x39200E38u, 0x7CEA3B78u, 0x4800FA8Du, 0x80410014u,
    0x480000E8u, 0x7C052000u, 0x9061006Cu, 0x8081006Cu, 0x2C040000u, 0x40820008u,
    0x48000034u, 0x38C2056Cu, 0x30A62538u, 0x31062548u, 0x38603F2Au, 0x3C633F2Au,
    0x38802000u, 0x38C00000u, 0x7CC73378u, 0x39200DD9u, 0x7CCA3378u, 0x4800FE85u,
    0x80410014u, 0x41820008u, 0x48000034u, 0x38C24344u, 0x30A60290u, 0x310602ACu,
    0x38603F2Au, 0x3C633F2Au, 0x38802000u, 0x38C00000u, 0x7CC73378u, 0x39200275u,
    0x7CCA3378u, 0x4800446Du, 0x80410014u, 0x80610038u, 0x80830010u, 0x28040000u,
    0x41820008u, 0x48000034u, 0x38C24344u, 0x30A602B8u, 0x310602D8u, 0x38603F2Au,
    0x3C633F2Au, 0x38802000u, 0x38C00000u, 0x7CC73378u, 0x39200276u, 0x7CCA3378u,
    0x48004429u, 0x80410014u, 0x80810038u, 0x80640010u, 0x48003CF9u, 0x80410014u,
};
static const uint32_t it_after[] = {
    0x4182007Cu, 0x2C030000u, 0x40820128u, 0x80A1006Cu, 0x38000000u, 0x90050000u,
    0x80010070u, 0x2C000000u, 0x4082002Cu, 0x38600000u, 0x4800010Cu, 0x60000000u,
    0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u,
    0x60000000u, 0x7C052040u, 0x38800000u, 0x90810050u, 0x90810054u, 0x90810058u,
    0x9081005Cu, 0xA8A100AEu, 0x1CA50028u, 0x80C10038u, 0x80860014u, 0x7C842A14u,
    0x38610050u, 0x38A00000u, 0x48000339u, 0x38610050u, 0x4800F691u, 0x80410014u,
    0x60000000u, 0x41820048u, 0xA0A30028u, 0x90A10058u, 0x80A10038u, 0x80850014u,
    0x80A10058u, 0x1CA50028u, 0x7C842A14u, 0x3861003Cu, 0x38A00000u, 0x4BFF491Du,
    0x80610058u, 0x3463FFFFu, 0x90610058u, 0x4080FFD4u, 0x3861003Cu, 0x48003C65u,
    0x80410014u, 0x80610038u, 0x80630010u, 0x48003D2Du, 0x80410014u, 0x60000000u,
    0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u,
    0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u,
};
#define IT_WORDS (sizeof it_at / sizeof it_at[0])
#define IT_M_OFF 0x40u
#define IT_CODE_OFF 0x80u
#define IT_CODE_LEN 0x13700u
#define IT_M_LEN (IT_CODE_OFF + IT_CODE_LEN)

/* A data fork with a Menus-like member at IT_M_OFF. corrupt: 0 none, else old word corrupt - 1 is wrong. */
static void it_fork(ch_buf *b, int corrupt, uint32_t code_len, int after)
{
    uint8_t *m;
    uint32_t i;
    size_t k;

    ch_buf_init(b);
    ch_buf_zero(b, IT_M_OFF + IT_M_LEN + 0x40u);
    m = b->p + IT_M_OFF;
    memcpy(m, "Joy!peffpwpc", 12);
    put16(m + 32, 2);
    put16(m + 34, 2);
    ae_sechdr(m + 40, code_len, code_len, code_len, IT_CODE_OFF, 0);
    for (i = 0; i + 4 <= IT_CODE_LEN; i += 4)
        put32(m + IT_CODE_OFF + i, 0x7C000000u + i);
    for (k = 0; k < IT_WORDS; k++)
        put32(m + IT_CODE_OFF + it_at[k], after ? it_after[k] : it_before[k]);
    if (corrupt)
        m[IT_CODE_OFF + it_at[corrupt - 1] + 3] ^= 0x01;
}

static void it_run(int corrupt, uint32_t code_len, int real_sha)
{
    ch_buf b, out;
    char sha[65];

    it_fork(&b, corrupt, code_len, 0);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_menus_item_title_patch(&b, IT_M_OFF, IT_M_LEN, real_sha ? NULL : sha, real_sha ? NULL : sha, &out);
    g_hook_returned = 1;
}

static void case_itemtitle_wrong_hash(void) { it_run(0, IT_CODE_LEN, 1); }
static void case_itemtitle_wrong_first(void) { it_run(1, IT_CODE_LEN, 0); }
static void case_itemtitle_wrong_last(void) { it_run((int)IT_WORDS, IT_CODE_LEN, 0); }
static void case_itemtitle_short_code(void) { it_run(0, 0x7000u, 0); }
static void case_itemtitle_wrong_result(void) { it_run(0, IT_CODE_LEN, 0); }

/* success: the output equals the fork built with the new words, and the input is untouched */
static void case_itemtitle_patch_ok(void)
{
    ch_buf b, e, b0, out;
    char sha_in[65], sha_out[65];

    it_fork(&b, 0, IT_CODE_LEN, 0);
    it_fork(&b0, 0, IT_CODE_LEN, 0);
    it_fork(&e, 0, IT_CODE_LEN, 1);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_menus_item_title_patch(&b, IT_M_OFF, IT_M_LEN, sha_in, sha_out, &out);
    if (out.len != e.len || memcmp(out.p, e.p, e.len) != 0 || memcmp(b.p, b0.p, b.len) != 0) {
        fprintf(stderr, "itemtitle_patch_ok: the patched fork or the input differs\n");
        return;
    }
    g_hook_returned = 1;
}

/* the real Menus member of the batch 11 MenusBundle (offset 0x1F0, length 0x1FFF0) */
static void case_itemtitle_real_ok(void)
{
    ch_buf b, r, out;

    if (!fbb20_read_pair("itemtitle_real_ok", "/build/b12ops/MenusBundle.data", "/build/b12ops/MenusBundle.data",
                         &b, &r))
        return;
    ch_stage4b_test_menus_item_title_patch(&b, 0x1F0u, 0x1FFF0u, NULL, NULL, &out);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ gx_reset_public_entry_depth */
static const uint32_t gxd_at[] = {
    0x0003F6D8u, 0x0003F6DCu, 0x0003F6E0u, 0x0003F6E4u, 0x0003F6E8u, 0x0003F6ECu,
    0x0003F6F0u, 0x0003F6F4u, 0x0003F6F8u, 0x0003F6FCu,
};
static const uint32_t gxd_before[] = {
    0x80A10018u, 0x2C850001u, 0x40860020u, 0x80E2FFECu, 0x81070000u, 0x81480010u,
    0x39600001u, 0x916A0030u, 0x5563063Eu, 0x4E800020u,
};
static const uint32_t gxd_after[] = {
    0x80A10018u, 0x80E2FFECu, 0x81070000u, 0x81480010u, 0x68A30001u, 0x7C630034u,
    0x5463D97Eu, 0x686B0001u, 0x916A0030u, 0x4E800020u,
};
static const b11_op b11_gxd = { gxd_at, gxd_before, gxd_after, sizeof gxd_at / sizeof gxd_at[0],
    ch_stage4b_test_gx_reset_entry_patch };

static void case_gxdepth_wrong_hash(void) { b11_case(&b11_gxd, 0, 1); }
static void case_gxdepth_wrong_first(void) { b11_case(&b11_gxd, 1, 0); }
static void case_gxdepth_wrong_last(void) { b11_case(&b11_gxd, 10, 0); }
static void case_gxdepth_wrong_result(void) { b11_case(&b11_gxd, 0, 0); }
static void case_gxdepth_twice(void) { b11_twice(&b11_gxd); }
static void case_gxdepth_patch_ok(void) { b11_patch_ok(&b11_gxd); }

static void case_gxdepth_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("gxdepth_real_ok", "/build/b12ops/GXCoreGraphics.data", "/build/b12ops/GXCoreGraphics.data",
                         &b, &r))
        return;
    ch_stage4b_test_gx_reset_entry_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ nvram_heathrow_direct */
static const uint32_t nvd_at[] = {
    0x0000005Cu, 0x000000A0u, 0x000000A4u, 0x000000A8u, 0x000000ACu, 0x000000B0u,
    0x000000B4u, 0x000000B8u, 0x000000BCu, 0x000000C0u, 0x000000C4u, 0x000000C8u,
    0x000000CCu, 0x000000D0u, 0x000000D4u,
};
static const uint32_t nvd_before[] = {
    0x38800014u, 0x388200B8u, 0x30840020u, 0x38610050u, 0x48000979u, 0x80410014u,
    0x2C030000u, 0x40820014u, 0x38820190u, 0x38A00001u, 0x90A40004u, 0x48000010u,
    0x38C20190u, 0x38E00000u, 0x90E60004u,
};
static const uint32_t nvd_after[] = {
    0x38800018u, 0x88610055u, 0x38C20190u, 0x38E00001u, 0x2C030065u, 0x41820010u,
    0x2C030047u, 0x41820008u, 0x38E00000u, 0x90E60004u, 0x60000000u, 0x60000000u,
    0x60000000u, 0x60000000u, 0x60000000u,
};
static const b11_op b11_nvd = { nvd_at, nvd_before, nvd_after, sizeof nvd_at / sizeof nvd_at[0],
    ch_stage4b_test_nvram_heathrow_patch };

static void case_nvdirect_wrong_hash(void) { b11_case(&b11_nvd, 0, 1); }
static void case_nvdirect_wrong_first(void) { b11_case(&b11_nvd, 1, 0); }
static void case_nvdirect_wrong_last(void) { b11_case(&b11_nvd, 15, 0); }
static void case_nvdirect_wrong_result(void) { b11_case(&b11_nvd, 0, 0); }
static void case_nvdirect_twice(void) { b11_twice(&b11_nvd); }
static void case_nvdirect_patch_ok(void) { b11_patch_ok(&b11_nvd); }

static void case_nvdirect_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("nvdirect_real_ok", "/build/b12ops/NVRAMCudaPluginGrC.data",
                         "/build/b12ops/NVRAMCudaPluginGrC.data", &b, &r))
        return;
    ch_stage4b_test_nvram_heathrow_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ quickdraw_clip_row_end (F-59) */
static const uint32_t clip_at[] = {
    0x00054D40u, 0x000552BCu, 0x0005583Cu, 0x00055DB8u, 0x00056208u, 0x000566C0u,
    0x00056B9Cu, 0x000573C8u, 0x00057530u, 0x00057534u, 0x00057538u, 0x0005753Cu,
    0x00057540u, 0x00057544u, 0x00057548u, 0x0005754Cu, 0x00057550u, 0x00057554u,
    0x00057558u, 0x00057AD0u, 0x00057EB0u, 0x0005808Cu, 0x00058090u, 0x00058094u,
    0x00058098u, 0x0005809Cu, 0x000580A0u, 0x000580A4u, 0x000580A8u, 0x000580ACu,
    0x000580B0u, 0x000580B4u, 0x00058AF4u, 0x00059570u, 0x0005990Cu, 0x00059B4Cu,
    0x00059B50u, 0x0005A758u, 0x0005AA68u, 0x0005AC0Cu, 0x0005AC10u, 0x0005B424u,
    0x0005B720u, 0x0005B944u, 0x0005B948u, 0x0005D774u, 0x0005D8E8u, 0x0005D8ECu,
    0x0005D8F0u, 0x0005D8F4u, 0x0005D8F8u, 0x0005D8FCu, 0x0005D900u, 0x0005D908u,
    0x0005D920u,
};
static const uint32_t clip_before[] = {
    0x41820010u, 0x41820010u, 0x41820010u, 0x41820010u, 0x41820010u, 0x41820010u,
    0x419E0010u, 0x41800188u, 0x39800001u, 0x7D8C0734u, 0x7C6C1810u, 0xB06100D0u,
    0xA94100D0u, 0x2F0A0000u, 0x41980008u, 0x4BFFFE80u, 0x808100C0u, 0x2F840000u,
    0x409D0080u, 0x419E0010u, 0x418001FCu, 0x39800001u, 0x7D8C0734u, 0x7C6C1810u,
    0xB06100E0u, 0xA94100E0u, 0x2F0A0000u, 0x41980008u, 0x4BFFFE0Cu, 0x808100D0u,
    0x2F840000u, 0x409D0080u, 0x419E0010u, 0x419E0010u, 0x4180023Cu, 0x2F840000u,
    0x409D0080u, 0x419E0010u, 0x418001A0u, 0x2F840000u, 0x409D0080u, 0x419E0010u,
    0x41800220u, 0x2F840000u, 0x409D007Cu, 0x40810184u, 0x81210080u, 0x2F090000u,
    0x40990008u, 0x4BFFFE84u, 0x81410078u, 0x2F8A0000u, 0x409D0044u, 0x81670000u,
    0x80660000u,
};
static const uint32_t clip_after[] = {
    0x41820090u, 0x41820090u, 0x41820090u, 0x41820090u, 0x41820090u, 0x4182008Cu,
    0x419E0090u, 0x41800210u, 0x3863FFFFu, 0xB06100D0u, 0x2F030000u, 0x4098FE90u,
    0x60000000u, 0x60000000u, 0x60000000u, 0x808100C0u, 0x81810074u, 0x7F846000u,
    0x409C0080u, 0x419E0090u, 0x41800284u, 0x3863FFFFu, 0xB06100E0u, 0x2F030000u,
    0x4098FE1Cu, 0x60000000u, 0x60000000u, 0x60000000u, 0x808100D0u, 0x81810070u,
    0x7F846000u, 0x409C0080u, 0x419E0090u, 0x419E0090u, 0x418002C4u, 0x2F840020u,
    0x409C0080u, 0x419E0090u, 0x41800228u, 0x2F840002u, 0x409C0080u, 0x419E0090u,
    0x418002A4u, 0x2F840001u, 0x409C007Cu, 0x408101D0u, 0x2F080000u, 0x4199FE8Cu,
    0x81410078u, 0x81610044u, 0x7F8A5800u, 0x419E0048u, 0x60000000u, 0x8167FFFCu,
    0x8066FFFCu,
};
static const b11_op b11_clip = { clip_at, clip_before, clip_after, sizeof clip_at / sizeof clip_at[0],
    ch_stage4b_test_clip_row_patch };

static void case_cliprow_wrong_hash(void) { b11_case(&b11_clip, 0, 1); }
static void case_cliprow_wrong_first(void) { b11_case(&b11_clip, 1, 0); }
static void case_cliprow_wrong_last(void) { b11_case(&b11_clip, (int)(sizeof clip_at / sizeof clip_at[0]), 0); }
static void case_cliprow_wrong_result(void) { b11_case(&b11_clip, 0, 0); }
static void case_cliprow_twice(void) { b11_twice(&b11_clip); }
static void case_cliprow_patch_ok(void) { b11_patch_ok(&b11_clip); }

static void case_cliprow_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("cliprow_real_ok", "/build/b12ops/Quickdraw_f59_in.data",
                         "/build/b12ops/Quickdraw_f59_out.data", &b, &r))
        return;
    ch_stage4b_test_clip_row_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "cliprow_real_ok: not the bytes of the reference\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ quickdraw_16to32_left_out_dots (F-61) */
static const uint32_t qd1632_at[] = { 0x00056630u };
static const uint32_t qd1632_before[] = { 0x7C632378u };
static const uint32_t qd1632_after[] = { 0x7C832378u };
static const b11_op b11_qd1632 = { qd1632_at, qd1632_before, qd1632_after, 1, ch_stage4b_test_qd1632_patch };

static void case_qd1632_wrong_hash(void) { b11_case(&b11_qd1632, 0, 1); }
static void case_qd1632_wrong_word(void) { b11_case(&b11_qd1632, 1, 0); }
static void case_qd1632_wrong_result(void) { b11_case(&b11_qd1632, 0, 0); }
static void case_qd1632_twice(void) { b11_twice(&b11_qd1632); }
static void case_qd1632_patch_ok(void) { b11_patch_ok(&b11_qd1632); }

static void case_qd1632_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("qd1632_real_ok", "/build/b12ops/Quickdraw_16to32_in.data",
                         "/build/b12ops/Quickdraw_16to32_out.data", &b, &r))
        return;
    ch_stage4b_test_qd1632_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "qd1632_real_ok: not the bytes of the reference\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ files_async_record_release */
static const uint32_t far_at[] = {
    0x00019B48u, 0x00019B4Cu, 0x00019B50u, 0x00019B54u, 0x00019B58u, 0x00019B5Cu,
    0x00019B80u, 0x00019B84u, 0x00019B88u, 0x00019B8Cu, 0x00019B90u, 0x00019B94u,
    0x00019B98u, 0x00019B9Cu, 0x00019BA0u, 0x00019BA4u, 0x00019C98u, 0x00019C9Cu,
    0x00019CA0u, 0x00019CA4u, 0x00019CA8u, 0x00019CACu, 0x00019CB0u, 0x00019CB4u,
    0x00019CB8u, 0x00019CBCu, 0x00019CC0u, 0x00019CC4u, 0x00019CC8u, 0x00019CCCu,
    0x00019CD0u, 0x00019CD4u, 0x00019CD8u, 0x00019CDCu, 0x00019CE0u, 0x00019CE4u,
    0x00019CE8u, 0x00019CECu, 0x00019CF0u, 0x00019CF4u, 0x00019CF8u, 0x00019CFCu,
    0x00019D00u, 0x00019D04u, 0x00019D08u, 0x00019D0Cu, 0x00019D10u, 0x00019D18u,
    0x00019D1Cu, 0x00019D20u, 0x00019D24u, 0x00019D28u, 0x00019D30u, 0x00019D34u,
    0x00019D38u, 0x00019D3Cu, 0x00019D40u, 0x00019D44u, 0x00019D48u, 0x00019D4Cu,
    0x00019D50u, 0x00019D54u, 0x00019D58u, 0x00019D5Cu, 0x00019D60u, 0x00019D64u,
    0x00019D68u, 0x00019D6Cu, 0x00019D74u, 0x00019D78u, 0x00019D7Cu, 0x00019D80u,
    0x00019D84u, 0x00019D88u, 0x00019D8Cu, 0x00019D90u, 0x00019D94u, 0x00019D98u,
    0x00019D9Cu, 0x00019DA0u, 0x00019DA4u, 0x00019DA8u, 0x00019DACu, 0x00019DB0u,
    0x00019DB4u, 0x00019DB8u, 0x00019DBCu, 0x00019DC0u, 0x00019DC4u, 0x00019DC8u,
    0x00019DCCu, 0x00019DD0u, 0x00019DD4u, 0x00019DD8u, 0x00019DDCu, 0x00019DE0u,
    0x00019DE4u, 0x00019DE8u, 0x00019DECu, 0x00019DF0u, 0x00019DF4u, 0x00019DF8u,
    0x00019DFCu, 0x00019E00u, 0x00019E04u, 0x00019E08u, 0x00019E0Cu, 0x00019E10u,
    0x00019E14u, 0x00019E18u, 0x00019ED8u, 0x00019EDCu, 0x00019EE0u, 0x00019EE4u,
    0x00019EE8u, 0x00019EECu, 0x00019EF0u, 0x00019EF4u, 0x00019EF8u, 0x00019EFCu,
    0x00019F00u, 0x00019F04u, 0x00019F08u, 0x00019F0Cu, 0x00019F10u, 0x00019F14u,
    0x00019F18u, 0x00019F1Cu, 0x00019F20u, 0x00019F24u, 0x00019F28u, 0x00019F2Cu,
    0x00019F30u, 0x00019F34u, 0x00019F38u, 0x00019F3Cu, 0x00019F40u, 0x00019F44u,
    0x00019F48u, 0x00019F4Cu, 0x00019F50u, 0x00019F54u, 0x00019F58u, 0x00019F5Cu,
    0x0001A06Cu, 0x0001A070u, 0x0001A074u, 0x0001A078u, 0x0001A07Cu, 0x0001A080u,
    0x0001A084u, 0x0001A088u, 0x0001A08Cu, 0x0001A090u, 0x0001A094u, 0x0001A098u,
    0x0001A09Cu, 0x0001A0A0u, 0x0001A0A4u, 0x0001A0A8u, 0x0001A0ACu, 0x0001A0B0u,
    0x0001A0B8u, 0x0001A0BCu, 0x0001A0C0u, 0x0001A0C4u, 0x0001A0C8u, 0x0001A0CCu,
    0x0001A0D0u, 0x0001A0D4u, 0x0001A0D8u,
};
static const uint32_t far_before[] = {
    0x8082FFD4u, 0x4800C275u, 0x80410014u, 0x90610038u, 0x80810038u, 0x2C040000u,
    0x90610038u, 0x80810038u, 0x2C040000u, 0x41820014u, 0x8062FF70u, 0x306300E8u,
    0x4800C091u, 0x80410014u, 0x80610058u, 0xA0830016u, 0x9061003Cu, 0x8081003Cu,
    0x2C040000u, 0x41820014u, 0x8062FF70u, 0x30630188u, 0x4800BF79u, 0x80410014u,
    0x8082FFD8u, 0x80640000u, 0x38800002u, 0x4800B91Du, 0x80410014u, 0x9061003Cu,
    0x8081003Cu, 0x2C040000u, 0x41820014u, 0x8062FF70u, 0x306301C4u, 0x4800BF45u,
    0x80410014u, 0x8062FFD0u, 0x4800B909u, 0x80410014u, 0x9061003Cu, 0x8081003Cu,
    0x2C040000u, 0x41820014u, 0x8062FF70u, 0x30630200u, 0x4800BF19u, 0x8062FFD4u,
    0x80830002u, 0x90810040u, 0x8062FFD0u, 0x4800BB41u, 0x9061003Cu, 0x8081003Cu,
    0x2C040000u, 0x41820014u, 0x8062FF70u, 0x30630224u, 0x4800BEE1u, 0x80410014u,
    0x80610040u, 0x2C030000u, 0x4182FF1Cu, 0x80610040u, 0x480000F9u, 0x60000000u,
    0x8062FFD0u, 0x4800B88Du, 0x9061003Cu, 0x8081003Cu, 0x2C040000u, 0x41820014u,
    0x8062FF70u, 0x3063024Cu, 0x4800BE9Du, 0x80410014u, 0x80610040u, 0x8082FFD4u,
    0x4800BB45u, 0x80410014u, 0x9061003Cu, 0x8081003Cu, 0x2C040000u, 0x41820014u,
    0x8062FF70u, 0x30630270u, 0x4800BE6Du, 0x80410014u, 0x80610040u, 0xA0830016u,
    0x548407FFu, 0x4182FF48u, 0x80A2FFD8u, 0x80650000u, 0x38800001u, 0x4800B879u,
    0x80410014u, 0x9061003Cu, 0x8081003Cu, 0x2C040000u, 0x4182FF24u, 0x8062FF70u,
    0x30630298u, 0x4800BE29u, 0x80410014u, 0x4BFFFF10u, 0x4BFFFF0Cu, 0x4BFFFE64u,
    0x4BFFFF04u, 0x4BFFFE5Cu, 0x548407BDu, 0x41820070u, 0x80A10058u, 0x80C5000Cu,
    0x80E6000Cu, 0x2C870000u, 0x4186005Cu, 0x3902029Cu, 0x81210058u, 0x91090010u,
    0x81410058u, 0x39600005u, 0xB16A0004u, 0x4800BA4Du, 0x80410014u, 0x80810058u,
    0x38A00000u, 0x7CA62B78u, 0x4800B901u, 0x80410014u, 0x90610038u, 0x80810038u,
    0x2C040000u, 0x4182002Cu, 0x8062FF70u, 0x30630368u, 0x4800BCE9u, 0x80410014u,
    0x48000018u, 0x80610058u, 0xA8830014u, 0x80A10058u, 0x80C5000Cu, 0xB0860010u,
    0x806100A8u, 0xA8830014u, 0x80A100A8u, 0x80C5000Cu, 0xB0860010u, 0x38810038u,
    0x38604F0Fu, 0x7C9F2378u, 0x4800C07Du, 0x80410014u, 0x808100A8u, 0x80A4000Cu,
    0x8065000Cu, 0x80C100A8u, 0x80A6000Cu, 0x38809802u, 0x3C840001u, 0x4800C071u,
    0x7FE4FB78u, 0x38604F0Fu, 0x4800C079u, 0x80410014u, 0x38210090u, 0x80010008u,
    0x7C0803A6u, 0x83E1FFFCu, 0x4E800020u,
};
static const uint32_t far_after[] = {
    0xA0830016u, 0xB081003Eu, 0x8082FFD4u, 0x4800C26Du, 0x80410014u, 0x2C030000u,
    0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u,
    0x60000000u, 0x60000000u, 0xA081003Eu, 0x60000000u, 0x2C030000u, 0x41820014u,
    0x8062FF70u, 0x30630188u, 0x4800BF81u, 0x80410014u, 0x8082FFD8u, 0x80640000u,
    0x38800002u, 0x4800B925u, 0x80410014u, 0x2C030000u, 0x41820014u, 0x8062FF70u,
    0x306301C4u, 0x4800BF55u, 0x80410014u, 0x8062FFD0u, 0x4800B919u, 0x80410014u,
    0x2C030000u, 0x41820014u, 0x8062FF70u, 0x30630200u, 0x4800BF31u, 0x80410014u,
    0x8062FFD4u, 0x80830002u, 0x90810040u, 0x8062FFD0u, 0x4800BB59u, 0x2C030000u,
    0x41820014u, 0x8062FF70u, 0x30630224u, 0x4800BF01u, 0x80610040u, 0x2C030000u,
    0x4182FF3Cu, 0x4800011Du, 0x8062FFD0u, 0x4800B8B5u, 0x80410014u, 0x2C030000u,
    0x41820014u, 0x8062FF70u, 0x3063024Cu, 0x4800BECDu, 0x80410014u, 0x80610040u,
    0x8082FFD4u, 0x4800BB75u, 0x80610040u, 0xA0830016u, 0x548507FFu, 0x41820034u,
    0x80A2FFD8u, 0x80650000u, 0x38800001u, 0x4800B8C9u, 0x80410014u, 0x2C030000u,
    0x41820014u, 0x8062FF70u, 0x30630298u, 0x4800BE81u, 0x80410014u, 0x4BFFFF50u,
    0x8062FFD0u, 0x4800BAB1u, 0x80410014u, 0x80610040u, 0xA0830016u, 0x548407BDu,
    0x4182FF10u, 0x80A30010u, 0x2C050000u, 0x4182003Cu, 0x4800BB7Du, 0x80410014u,
    0x80810040u, 0x38A00000u, 0x38C00000u, 0x4800BA31u, 0x80410014u, 0x2C030000u,
    0x41820014u, 0x8062FF70u, 0x30630368u, 0x4800BE21u, 0x80410014u, 0x4BFFFECCu,
    0x48000ED9u, 0x4BFFFEC4u, 0x80C3000Cu, 0x548407BDu, 0x41820024u, 0x80E6000Cu,
    0x2C070000u, 0x41820018u, 0x3902029Cu, 0x91030010u, 0x39600005u, 0xB1630004u,
    0x48000060u, 0x38000000u, 0x90030010u, 0xA8830014u, 0xB0860010u, 0x4800004Cu,
    0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u,
    0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u,
    0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u,
    0xA8830014u, 0x80C3000Cu, 0xB0860010u, 0x3BE10038u, 0x7FE4FB78u, 0x38604F0Fu,
    0x4800C085u, 0x80410014u, 0x80A100A8u, 0x80A5000Cu, 0x8065000Cu, 0x38809802u,
    0x3C840001u, 0x4800C081u, 0x80410014u, 0x7FE4FB78u, 0x38604F0Fu, 0x4800C089u,
    0x806100A8u, 0x48000C31u, 0x38210090u, 0x80010008u, 0x7C0803A6u, 0x83E1FFFCu,
    0x4E800020u, 0x60000000u, 0x60000000u,
};
static const b11_op b11_far = { far_at, far_before, far_after, sizeof far_at / sizeof far_at[0],
    ch_stage4b_test_files_async_record_patch };

static void case_asyncrec_wrong_hash(void) { b11_case(&b11_far, 0, 1); }
static void case_asyncrec_wrong_first(void) { b11_case(&b11_far, 1, 0); }
static void case_asyncrec_wrong_last(void) { b11_case(&b11_far, (int)(sizeof far_at / sizeof far_at[0]), 0); }
static void case_asyncrec_wrong_result(void) { b11_case(&b11_far, 0, 0); }
static void case_asyncrec_twice(void) { b11_twice(&b11_far); }
static void case_asyncrec_patch_ok(void) { b11_patch_ok(&b11_far); }

static void case_asyncrec_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("asyncrec_real_ok", "/build/b12ops/Files.data", "/build/b12ops/Files.data", &b, &r))
        return;
    ch_stage4b_test_files_async_record_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ files_allocate_count (F-64, Allocate slack count) */
static const uint32_t alcnt_at[] = {
    0x000140F0u, 0x000140F4u, 0x000140FCu, 0x00014104u, 0x00014108u, 0x00014168u, 0x0001416Cu,
};
static const uint32_t alcnt_before[] = {
    0x2C040000u, 0x41820008u, 0x80A1003Cu, 0x80E1003Cu, 0x81070008u, 0x39010088u, 0x80E80004u,
};
static const uint32_t alcnt_after[] = {
    0x2C040000u, 0x41820008u, 0x80A1003Cu, 0x9081008Cu, 0x81050008u, 0x39010088u, 0x80E80004u,
};
static const b11_op b11_alcnt = { alcnt_at, alcnt_before, alcnt_after, sizeof alcnt_at / sizeof alcnt_at[0],
    ch_stage4b_test_files_allocate_count_patch };

/* For an op that takes its own result: a refused input is a wrong hash (real pins), one wrong old word, or an
 * unexpected result. Not b11_case, which pins the same hash for input and result. */
#define NO_SHA "0000000000000000000000000000000000000000000000000000000000000000"

static void once_refused(const b11_op *o, int corrupt, int real_sha_in)
{
    ch_buf b;
    char sha[65];

    b11_fork(o, &b, corrupt, 0);
    ch_sha256_hex(b.p, b.len, sha);
    o->hook(&b, real_sha_in ? NULL : sha, real_sha_in ? NULL : NO_SHA);
    g_hook_returned = 1;
}

/* a second run leaves the patched fork byte for byte */
static void once_twice(const b11_op *o)
{
    ch_buf b, want;
    char sha_in[65], sha_out[65];

    b11_hashes(o, sha_in, sha_out);
    b11_fork(o, &b, 0, 0);
    b11_fork(o, &want, 0, 1);
    o->hook(&b, sha_in, sha_out);
    o->hook(&b, sha_in, sha_out);
    if (b.len != want.len || memcmp(b.p, want.p, b.len) != 0) {
        fprintf(stderr, "batch 14: the second run changed the library\n");
        exit(2);
    }
    g_hook_returned = 1;
}

static void case_alcnt_wrong_hash(void) { once_refused(&b11_alcnt, 0, 1); }
static void case_alcnt_wrong_context(void) { once_refused(&b11_alcnt, 1, 0); }
static void case_alcnt_wrong_first(void) { once_refused(&b11_alcnt, 4, 0); }
static void case_alcnt_wrong_last(void) { once_refused(&b11_alcnt, (int)(sizeof alcnt_at / sizeof alcnt_at[0]), 0); }
static void case_alcnt_wrong_result(void) { once_refused(&b11_alcnt, 0, 0); }
static void case_alcnt_twice(void) { once_twice(&b11_alcnt); }
static void case_alcnt_patch_ok(void) { b11_patch_ok(&b11_alcnt); }

static void case_alcnt_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("alcnt_real_ok", "/build/b12ops/Files_alloc_in.data", "/build/b12ops/Files_alloc_out.data", &b, &r))
        return;
    ch_stage4b_test_files_allocate_count_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "alcnt_real_ok: not the bytes of the reference\n");
        exit(2);
    }
    ch_stage4b_test_files_allocate_count_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "alcnt_real_ok: the second run changed the library\n");
        exit(2);
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ lists_missing_cell_length (F-67) */
static const uint32_t celllen_at[] = { 0x000022F4u, 0x00002360u, 0x00002364u, 0x00002368u, 0x0000236Cu };
static const uint32_t celllen_before[] = { 0x4800006Cu, 0x8061006Cu, 0x38800000u, 0xB0830000u, 0x38210050u };
static const uint32_t celllen_after[] = { 0x4800006Cu, 0x8061006Cu, 0x38800000u, 0x60000000u, 0x38210050u };
static const b11_op b11_celllen = { celllen_at, celllen_before, celllen_after,
    sizeof celllen_at / sizeof celllen_at[0], ch_stage4b_test_lists_cell_length_patch };

static void case_celllen_wrong_hash(void) { once_refused(&b11_celllen, 0, 1); }
static void case_celllen_wrong_context(void) { once_refused(&b11_celllen, 1, 0); }
static void case_celllen_wrong_store(void) { once_refused(&b11_celllen, 4, 0); }
static void case_celllen_wrong_result(void) { once_refused(&b11_celllen, 0, 0); }
static void case_celllen_twice(void) { once_twice(&b11_celllen); }
static void case_celllen_patch_ok(void) { b11_patch_ok(&b11_celllen); }

static void case_celllen_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("celllen_real_ok", "/build/b12ops/ListsF67_in.data", "/build/b12ops/ListsF67_out.data", &b, &r))
        return;
    ch_stage4b_test_lists_cell_length_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "celllen_real_ok: not the bytes of the reference\n");
        exit(2);
    }
    ch_stage4b_test_lists_cell_length_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "celllen_real_ok: the second run changed the library\n");
        exit(2);
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ psmotherboard_gc_bat_supervisor (Beige G3) */
static const uint32_t gcbat_at[] = { 0x000060ECu, 0x000060F0u, 0x000060F4u };
static const uint32_t gcbat_before[] = { 0x80630008u, 0x60630007u, 0x7C7E83A6u };
static const uint32_t gcbat_after[] = { 0x80630008u, 0x60630006u, 0x7C7E83A6u };
static const b11_op b11_gcbat = { gcbat_at, gcbat_before, gcbat_after, sizeof gcbat_at / sizeof gcbat_at[0],
    ch_stage4b_test_gc_bat_patch };

static void case_gcbat_wrong_hash(void) { once_refused(&b11_gcbat, 0, 1); }
static void case_gcbat_wrong_context(void) { once_refused(&b11_gcbat, 1, 0); }
static void case_gcbat_wrong_word(void) { once_refused(&b11_gcbat, 2, 0); }
static void case_gcbat_wrong_result(void) { once_refused(&b11_gcbat, 0, 0); }
static void case_gcbat_patch_ok(void) { b11_patch_ok(&b11_gcbat); }

/* the patched file is not an input again */
static void case_gcbat_second_run(void)
{
    ch_buf b;
    char sha_in[65], sha_out[65];

    b11_hashes(&b11_gcbat, sha_in, sha_out);
    b11_fork(&b11_gcbat, &b, 0, 0);
    ch_stage4b_test_gc_bat_patch(&b, sha_in, sha_out);
    ch_stage4b_test_gc_bat_patch(&b, sha_in, sha_out);
    g_hook_returned = 1;
}

/* the real file with the real pins (a scratch copy, not in the repository) */
static void case_gcbat_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("gcbat_real_ok", "/build/g3bat/PSMotherboard_in.pef", "/build/g3bat/PSMotherboard_out.pef",
                         &b, &r))
        return;
    ch_stage4b_test_gc_bat_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "gcbat_real_ok: not the bytes of the reference\n");
        exit(2);
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ FBB-24, 68K calls with structure results:
 * lists_last_click_glue and intermediatelibs_struct_results */
static const uint32_t lastclick_at[] = { 0x00007B4Cu, 0x00007B68u, 0x00007B6Cu, 0x00007B70u };
static const uint32_t lastclick_before[] = { 0x90810040u, 0x90C10048u, 0x80610048u, 0x38210050u };
static const uint32_t lastclick_after[] = { 0x90810040u, 0x90C10048u, 0x80610040u, 0x38210050u };
static const b11_op b11_lastclick = { lastclick_at, lastclick_before, lastclick_after,
    sizeof lastclick_at / sizeof lastclick_at[0], ch_stage4b_test_lists_last_click_patch };

static void case_lastclick_wrong_hash(void) { once_refused(&b11_lastclick, 0, 1); }
static void case_lastclick_wrong_context(void) { once_refused(&b11_lastclick, 1, 0); }
static void case_lastclick_wrong_word(void) { once_refused(&b11_lastclick, 3, 0); }
static void case_lastclick_wrong_result(void) { once_refused(&b11_lastclick, 0, 0); }
static void case_lastclick_twice(void) { once_twice(&b11_lastclick); }
static void case_lastclick_patch_ok(void) { b11_patch_ok(&b11_lastclick); }

static void case_lastclick_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("lastclick_real_ok", "/build/b12ops/ListsLastClick_in.data",
                         "/build/b12ops/ListsLastClick_out.data", &b, &r))
        return;
    ch_stage4b_test_lists_last_click_patch(&b, NULL, NULL);
    ch_stage4b_test_lists_last_click_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "lastclick_real_ok: not the bytes of the reference\n");
        exit(2);
    }
    g_hook_returned = 1;
}

/* LLastClick_TrapTableGlue (Lists code 0x7B28..0x7B7C), run word by word; the call to the native routine
 * stores the Cell at the address in r3. */
#define SRES_STACK 0x20000000u
#define SRES_STACK_LEN 0x400u
#define SRES_CELL 0x00050003u /* v = 5, h = 3 */

static void sres_fail(const char *what)
{
    fprintf(stderr, "structure results: %s\n", what);
    exit(2);
}

static void sres_lastclick_call(ppc_cpu *c, uint32_t target)
{
    (void)target;
    if (c->r[4] != 0x1234u)
        sres_fail("the ListHandle did not reach the native routine");
    ppc_store(c, c->r[3], SRES_CELL);
}

static uint32_t sres_run_lastclick(uint32_t load_word)
{
    uint32_t code[21] = {
        0x7C0802A6u, 0x90010008u, 0x9421FFB0u, 0x90610068u, 0x38610038u, 0x80810068u, 0x48002E2Du, 0x80410014u,
        0x80810038u, 0x90810040u, 0x38A10040u, 0xA8C50002u, 0x54C6801Eu, 0xA8E10040u, 0x60E7FFFFu, 0x7CE63378u,
        0x90C10048u, 0x80610048u, 0x38210050u, 0x80010008u, 0x7C0803A6u
    };
    uint32_t words[22];
    uint8_t stack[SRES_STACK_LEN];
    ppc_cpu c;

    memcpy(words, code, sizeof code);
    words[17] = load_word;
    words[21] = 0x4E800020u;
    memset(&c, 0, sizeof c);
    memset(stack, 0, sizeof stack);
    c.r[1] = SRES_STACK + 0x200u;
    c.r[3] = 0x1234u;
    c.lr = 0x40000000u;
    c.reg[0].base = SRES_STACK;
    c.reg[0].len = sizeof stack;
    c.reg[0].p = stack;
    c.n_reg = 1;
    c.code = words;
    c.code_at = 0x7B28u;
    c.n_code = 22;
    c.local_lo = 0x7B28u;
    c.local_hi = 0x7B80u;
    c.call = sres_lastclick_call;
    if (ppc_run(&c, c.code_at) != 0x40000000u || c.fault || c.r[1] != SRES_STACK + 0x200u)
        sres_fail("the LLastClick glue did not return to its caller");
    return c.r[3];
}

static void case_lastclick_glue(void)
{
    if (sres_run_lastclick(0x80610048u) == SRES_CELL)
        sres_fail("the D11E4 glue unexpectedly returns the Cell");
    if (sres_run_lastclick(lastclick_after[2]) != SRES_CELL)
        sres_fail("the patched glue does not return the Cell");
    g_hook_returned = 1;
}

/* A two-section DIL as in IntermediateLibsBundle: zero data (packed), then the loader section with one import
 * library, one relocation per slot and the exported ProcPtrData. slot_sym[i] is the import that slot i takes. */
static void sres_dil(ch_buf *out, const char *lib, const char *const *syms, uint32_t n, const uint8_t *slot_sym)
{
    const uint32_t data_len = 4u * n, hdr = 40u + 2u * 28u, pidata_off = hdr;
    uint8_t pidata[3];
    ch_buf ld, str;
    uint32_t i, packed, relo, strs, hash, at;
    size_t start = out->len;

    ch_buf_init(&ld);
    ch_buf_init(&str);
    ch_buf_put(&str, lib, strlen(lib) + 1u);
    relo = 56u + 24u + 4u * n + 12u;
    strs = relo + 2u * (n + 1u);
    ch_buf_u32(&ld, 0xFFFFFFFFu);
    ch_buf_u32(&ld, 0);
    ch_buf_u32(&ld, 0xFFFFFFFFu);
    ch_buf_u32(&ld, 0);
    ch_buf_u32(&ld, 0xFFFFFFFFu);
    ch_buf_u32(&ld, 0);
    ch_buf_u32(&ld, 1);
    ch_buf_u32(&ld, n);
    ch_buf_u32(&ld, 1);
    ch_buf_u32(&ld, relo);
    ch_buf_u32(&ld, strs);
    ch_buf_u32(&ld, 0); /* hash offset, set below */
    ch_buf_u32(&ld, 0);
    ch_buf_u32(&ld, 1);
    ch_buf_u32(&ld, 0); /* library: name, versions, count, first */
    ch_buf_u32(&ld, 0);
    ch_buf_u32(&ld, 0);
    ch_buf_u32(&ld, n);
    ch_buf_u32(&ld, 0);
    ch_buf_u32(&ld, 0);
    for (i = 0; i < n; i++) {
        ch_buf_u32(&ld, 0x02000000u | (uint32_t)str.len);
        ch_buf_put(&str, syms[i], strlen(syms[i]) + 1u);
    }
    ch_buf_u16(&ld, 0);
    ch_buf_u16(&ld, 0);
    ch_buf_u32(&ld, n + 1u);
    ch_buf_u32(&ld, 0);
    ch_buf_u16(&ld, 0x6400u);
    for (i = 0; i < n; i++)
        ch_buf_u16(&ld, (uint16_t)(0x6000u + slot_sym[i]));
    at = (uint32_t)str.len;
    ch_buf_put(&str, "ProcPtrData", 12);
    ch_buf_put(&ld, str.p, str.len);
    ch_buf_align(&ld, 4);
    hash = (uint32_t)ld.len;
    ch_wr32(ld.p + 44, hash);
    ch_buf_u32(&ld, 0x00040000u);             /* hash slot: one export from index 0 */
    ch_buf_u32(&ld, 0x000BE40Cu);             /* key: length 11 and hash */
    ch_buf_u32(&ld, 0x01000000u | at);        /* class data, name */
    ch_buf_u32(&ld, 0);                       /* value */
    ch_buf_u16(&ld, 0);                       /* section 0 */

    packed = 0;
    pidata[packed++] = 0x00; /* opcode "zero", count in the following bytes */
    if (data_len >= 128u)
        pidata[packed++] = (uint8_t)(0x80u | (data_len >> 7));
    pidata[packed++] = (uint8_t)(data_len & 0x7Fu);
    ch_buf_put(out, "Joy!peffpwpc", 12);
    ch_buf_u32(out, 1);
    ch_buf_zero(out, 16);
    ch_buf_u16(out, 2);
    ch_buf_u16(out, 1);
    ch_buf_u32(out, 0);
    ch_buf_u32(out, 0xFFFFFFFFu);
    ch_buf_u32(out, 0);
    ch_buf_u32(out, data_len);
    ch_buf_u32(out, data_len);
    ch_buf_u32(out, packed);
    ch_buf_u32(out, pidata_off);
    ch_buf_u32(out, 0x02010300u);
    ch_buf_u32(out, 0xFFFFFFFFu);
    ch_buf_u32(out, 0);
    ch_buf_u32(out, 0);
    ch_buf_u32(out, 0);
    ch_buf_u32(out, (uint32_t)ld.len);
    ch_buf_u32(out, 0x80u);
    ch_buf_u32(out, 0x04010000u);
    ch_buf_put(out, pidata, packed);
    ch_buf_zero(out, 0x80u - (out->len - start));
    ch_buf_put(out, ld.p, ld.len);
    ch_buf_free(&ld);
    ch_buf_free(&str);
}

#define SRES_DILS 4u
static const char *const sres_members[SRES_DILS] = { "KeepDIL", "ListsDIL", "TextEditDIL", "TextUtilsDIL" };
static const char *const sres_libs[SRES_DILS] = { "Keep", "Lists", "TextEdit", "TextUtils" };
#define SRES_UTIL_SYMS 40u

typedef struct {
    ch_buf data, rsrc;
    uint32_t off[SRES_DILS], len[SRES_DILS], member[SRES_DILS]; /* member: offset in the resource fork */
} sres_bundle;

/* fault: 1 ListsDIL does not import LLastClick, 2 slot 3 of TextUtilsDIL takes another import */
static void sres_build(sres_bundle *b, int fault)
{
    static const char *const keep[2] = { "A", "B" };
    static const char *const lists[3] = { "LUpdate", "LLastClick", "LNew" };
    static const char *const other[3] = { "LUpdate", "LRect", "LNew" };
    static const char *const edit[3] = { "TEGetPoint", "TENew", "TECut" };
    static char util_names[SRES_UTIL_SYMS][8];
    const char *util[SRES_UTIL_SYMS];
    static const uint8_t identity[SRES_UTIL_SYMS] = { 0, 1, 2 };
    uint8_t slots[SRES_UTIL_SYMS];
    uint32_t i, at;
    uint8_t *r;

    for (i = 0; i < SRES_UTIL_SYMS; i++) {
        snprintf(util_names[i], sizeof util_names[i], "S%u", (unsigned)i);
        util[i] = util_names[i];
        slots[i] = (uint8_t)i;
    }
    util[24] = "FindScriptRun";
    slots[3] = 24;
    slots[24] = 3;
    if (fault == 2) {
        slots[3] = 3;
        slots[24] = 24;
    }
    ch_buf_init(&b->data);
    for (i = 0; i < SRES_DILS; i++) {
        ch_buf_align(&b->data, 16);
        b->off[i] = (uint32_t)b->data.len;
        if (i == 0)
            sres_dil(&b->data, sres_libs[i], keep, 2, identity);
        else if (i == 1)
            sres_dil(&b->data, sres_libs[i], fault == 1 ? other : lists, 3, identity);
        else if (i == 2)
            sres_dil(&b->data, sres_libs[i], edit, 3, identity);
        else
            sres_dil(&b->data, sres_libs[i], util, SRES_UTIL_SYMS, slots);
        b->len[i] = (uint32_t)b->data.len - b->off[i];
    }

    /* resource fork: data at 0x100 (the cfrg), then a map with that one type */
    ch_buf_init(&b->rsrc);
    ch_buf_zero(&b->rsrc, 0x400);
    r = b->rsrc.p;
    put32(r, 0x100);
    put32(r + 4, 0x300);
    at = 0x104;
    put32(r + at + 28, SRES_DILS);
    at += 32;
    for (i = 0; i < SRES_DILS; i++) {
        const uint32_t n = (uint32_t)strlen(sres_members[i]), size = (43u + n + 3u) & ~3u;
        b->member[i] = at;
        memcpy(r + at, "pwpc", 4);
        put32(r + at + 24, b->off[i]);
        put32(r + at + 28, b->len[i]);
        put16(r + at + 40, size);
        r[at + 42] = (uint8_t)n;
        memcpy(r + at + 43, sres_members[i], n);
        at += size;
    }
    put32(r + 0x100, at - 0x104);
    put16(r + 0x300 + 24, 28);                /* type list */
    put16(r + 0x300 + 28, 0);                 /* one type */
    memcpy(r + 0x300 + 30, "cfrg", 4);
    put16(r + 0x300 + 34, 0);                 /* one resource */
    put16(r + 0x300 + 36, 10);                /* its reference list, from the type list */
    put32(r + 0x300 + 38 + 4, 0);             /* attributes and data offset */
}

static void sres_hashes(const sres_bundle *b, char d[65], char r[65])
{
    ch_sha256_hex(b->data.p, b->data.len, d);
    ch_sha256_hex(b->rsrc.p, b->rsrc.len, r);
}

/* bad: -1 none, 0 data input, 1 data result, 2 resource input, 3 resource result pinned to a hash nothing has */
static void sres_run(int fault, int bad)
{
    sres_bundle b;
    char in[65], rin[65];

    sres_build(&b, fault);
    sres_hashes(&b, in, rin);
    ch_stage4b_test_struct_results_patch(&b.data, &b.rsrc, bad == 0 ? NO_SHA : in, bad == 1 ? NO_SHA : "",
                                         bad == 2 ? NO_SHA : rin, bad == 3 ? NO_SHA : "");
    g_hook_returned = 1;
}

static void case_structres_wrong_hash(void) { sres_run(0, 0); }
static void case_structres_wrong_rsrc_hash(void) { sres_run(0, 2); }
static void case_structres_wrong_result(void) { sres_run(0, 1); }
static void case_structres_wrong_import(void) { sres_run(1, -1); }
static void case_structres_wrong_reloc(void) { sres_run(2, -1); }

/* one fork patched and the other not is refused */
static void case_structres_half(void)
{
    sres_bundle b, o;
    char in[65], rin[65], out[65], rout[65];

    sres_build(&o, 0);
    sres_build(&b, 0);
    sres_hashes(&o, in, rin);
    ch_stage4b_test_struct_results_patch(&b.data, &b.rsrc, in, "", rin, "");
    sres_hashes(&b, out, rout);
    ch_stage4b_test_struct_results_patch(&b.data, &o.rsrc, in, out, rin, rout);
    g_hook_returned = 1;
}

typedef struct {
    uint32_t sec_off[3], sec_len[3], n_sec;
    const uint8_t *ld;
    uint32_t nsym, str, relo, nrel, hash;
} sres_pef;

static void sres_open(const uint8_t *c, size_t len, sres_pef *p)
{
    uint32_t i;

    memset(p, 0, sizeof *p);
    p->n_sec = ch_rd16(c + 32);
    if (memcmp(c, "Joy!peffpwpc", 12) != 0 || p->n_sec < 2 || p->n_sec > 3)
        sres_fail("not a container");
    for (i = 0; i < p->n_sec; i++) {
        p->sec_len[i] = get32(c + 40 + 28 * i + 16);
        p->sec_off[i] = get32(c + 40 + 28 * i + 20);
        if ((size_t)p->sec_off[i] + p->sec_len[i] > len)
            sres_fail("a section runs past the container");
    }
    p->ld = c + p->sec_off[p->n_sec - 1];
    p->nsym = get32(p->ld + 28);
    p->relo = get32(p->ld + 36);
    p->str = get32(p->ld + 40);
    p->hash = get32(p->ld + 44);
    p->nrel = get32(p->ld + 56 + 24 + 4 * p->nsym + 4);
}

static const char *sres_symbol(const sres_pef *p, uint32_t i)
{
    return (const char *)p->ld + p->str + (get32(p->ld + 80 + 4 * i) & 0x00FFFFFFu);
}

/* a container renamed: the sections before the loader, every import but one, the relocations and the export
 * are as before */
static void sres_check_renamed(const uint8_t *old, size_t old_len, const uint8_t *now, size_t now_len,
                             const char *name, const char *new_name)
{
    sres_pef a, b;
    uint32_t i, hits = 0;

    sres_open(old, old_len, &a);
    sres_open(now, now_len, &b);
    if (b.n_sec != 2 || a.sec_off[1] != b.sec_off[1] || b.sec_off[1] + b.sec_len[1] != now_len ||
        memcmp(old, now, 40 + 28 + 16) != 0 || memcmp(old + 40 + 28 + 20, now + 40 + 28 + 20, a.sec_off[1] - 88) != 0)
        sres_fail("renamed container: header or data changed");
    for (i = 0; i < a.nsym; i++) {
        if (strcmp(sres_symbol(&a, i), name) == 0) {
            if (strcmp(sres_symbol(&b, i), new_name) != 0 || b.ld[80 + 4 * i] != a.ld[80 + 4 * i])
                sres_fail("renamed container: the new name is missing");
            hits++;
        } else if (strcmp(sres_symbol(&a, i), sres_symbol(&b, i)) != 0) {
            sres_fail("renamed container: another import changed");
        }
    }
    if (hits != 1 || a.relo != b.relo || a.nrel != b.nrel || memcmp(a.ld + a.relo, b.ld + b.relo, 2 * a.nrel) != 0)
        sres_fail("renamed container: relocations changed");
    if (a.sec_len[1] - a.hash != b.sec_len[1] - b.hash || memcmp(a.ld + a.hash, b.ld + b.hash, a.sec_len[1] - a.hash) != 0)
        sres_fail("renamed container: the export tables changed");
}

/* the glue's call of FindScriptRun: the result address first, the three arguments after it */
static void sres_script_call(ppc_cpu *c, uint32_t target)
{
    if (target != 0x60000000u || c->r[2] != 0x61000000u || c->r[4] != 0x1111u || c->r[5] != 0x2222u ||
        c->r[6] != 0x3333u)
        sres_fail("FindScriptRun was not called as it expects");
    ppc_store_n(c, c->r[3], 0x0701u, 2); /* script 7, variant 1 */
    c->r[3] = 0xDEADBEEFu;
}

#define SRES_CODE 0x10000000u
#define SRES_DATA 0x30000000u
#define SRES_TVECT 0x50000000u

/* TextUtilsDIL: relocate it as CFM would, then call slot 3's transition vector as Mixed Mode would */
static void sres_check_glue(const uint8_t *now, size_t now_len)
{
    sres_pef p;
    uint8_t data[4 * SRES_UTIL_SYMS + 12], stack[SRES_STACK_LEN], tvect[8];
    uint32_t words[32], sect_c = 0, sect_d = 0, pos = 0, i, k, base[2], n_words, code_at, toc;
    ppc_cpu c;

    sres_open(now, now_len, &p);
    base[0] = SRES_CODE;
    base[1] = SRES_DATA;
    if (p.n_sec != 3 || ch_rd16(now + 34) != 2 || now[40 + 24] != 0 || now[40 + 28 + 24] != 1 ||
        now[40 + 56 + 24] != 4 || p.sec_len[1] != sizeof data || p.sec_len[0] > sizeof words ||
        p.sec_off[0] % 16 != 0 || p.sec_off[1] % 8 != 0 || p.sec_off[2] + p.sec_len[2] != now_len)
        sres_fail("TextUtilsDIL: unexpected sections");
    memcpy(data, now + p.sec_off[1], sizeof data);
    if (ch_rd16(p.ld + 56 + 24 + 4 * p.nsym) != 1)
        sres_fail("TextUtilsDIL: the relocations are not for the data section");
    sect_c = base[0];
    sect_d = base[1];
    for (i = 0; i < p.nrel; i++) {
        const uint32_t op = ch_rd16(p.ld + p.relo + 2 * i);
        if ((op & 0xFE00u) == 0x6400u) { /* SmSetSectD */
            sect_d = base[op & 0x1FFu];
        } else if ((op & 0xFE00u) == 0x6000u) { /* SmByImport: the slot holds "import n" */
            put32(data + pos, 0x70000000u + (op & 0x1FFu));
            pos += 4;
        } else if (op == 0x4200u) { /* BySectD, one word */
            put32(data + pos, get32(data + pos) + sect_d);
            pos += 4;
        } else if (op == 0x4600u) { /* TVector8, one vector */
            put32(data + pos, get32(data + pos) + sect_c);
            put32(data + pos + 4, get32(data + pos + 4) + sect_d);
            pos += 8;
        } else {
            sres_fail("TextUtilsDIL: an unexpected relocation");
        }
    }
    if (pos != sizeof data)
        sres_fail("TextUtilsDIL: the relocations do not cover the data");
    for (k = 0; k < SRES_UTIL_SYMS; k++) {
        const uint32_t want = k == 3 ? SRES_DATA + 4 * SRES_UTIL_SYMS + 4 : 0;
        if (k == 3 ? get32(data + 4 * k) != want : get32(data + 4 * k) < 0x70000000u)
            sres_fail("TextUtilsDIL: a slot is wrong");
    }
    if (strcmp(sres_symbol(&p, get32(data + 4 * SRES_UTIL_SYMS) - 0x70000000u), "FindScriptRun") != 0)
        sres_fail("TextUtilsDIL: word 40 is not FindScriptRun");
    code_at = get32(data + 4 * SRES_UTIL_SYMS + 4);
    toc = get32(data + 4 * SRES_UTIL_SYMS + 8);
    if (code_at != SRES_CODE || toc != SRES_DATA)
        sres_fail("TextUtilsDIL: bad transition vector");

    /* the imported vector: code and TOC of TextUtils */
    put32(data + 4 * SRES_UTIL_SYMS, SRES_TVECT);
    put32(tvect, 0x60000000u);
    put32(tvect + 4, 0x61000000u);
    n_words = p.sec_len[0] / 4;
    for (k = 0; k < n_words; k++)
        words[k] = get32(now + p.sec_off[0] + 4 * k);
    memset(&c, 0, sizeof c);
    memset(stack, 0, sizeof stack);
    c.r[1] = SRES_STACK + 0x200u;
    c.r[2] = toc;
    c.r[3] = 0x1111u;
    c.r[4] = 0x2222u;
    c.r[5] = 0x3333u;
    c.lr = 0x40000000u;
    c.reg[0].base = SRES_STACK;
    c.reg[0].len = sizeof stack;
    c.reg[0].p = stack;
    c.reg[1].base = SRES_DATA;
    c.reg[1].len = sizeof data;
    c.reg[1].p = data;
    c.reg[2].base = SRES_TVECT;
    c.reg[2].len = sizeof tvect;
    c.reg[2].p = tvect;
    c.n_reg = 3;
    c.code = words;
    c.code_at = SRES_CODE;
    c.n_code = n_words;
    c.local_lo = SRES_CODE;
    c.local_hi = SRES_CODE + 4 * n_words;
    c.call = sres_script_call;
    if (ppc_run(&c, SRES_CODE) != 0x40000000u || c.fault || c.r[1] != SRES_STACK + 0x200u || c.r[2] != toc)
        sres_fail("the FindScriptRun glue did not return to its caller");
    if (c.r[3] != 0x0701u)
        sres_fail("the FindScriptRun glue does not return script and variant in the low half of r3");
}

static void case_structres_patch_ok(void)
{
    sres_bundle o, b;
    char in[65], rin[65], out[65], rout[65];
    ch_buf d, r;
    uint32_t i, off[SRES_DILS], len[SRES_DILS];

    sres_build(&o, 0);
    sres_build(&b, 0);
    sres_hashes(&o, in, rin);
    ch_stage4b_test_struct_results_patch(&b.data, &b.rsrc, in, "", rin, "");
    if (b.data.len <= o.data.len || memcmp(b.data.p, o.data.p, o.data.len) != 0)
        sres_fail("the old containers moved or changed");
    for (i = 0; i < SRES_DILS; i++) {
        off[i] = get32(b.rsrc.p + b.member[i] + 24);
        len[i] = get32(b.rsrc.p + b.member[i] + 28);
        if (i == 0 ? off[i] != o.off[i] || len[i] != o.len[i]
                   : off[i] < o.data.len || off[i] % 16 != 0 || (size_t)off[i] + len[i] > b.data.len)
            sres_fail("a cfrg member is wrong");
        /* apart from offset and length the resource fork is as before */
        memcpy(b.rsrc.p + b.member[i] + 24, o.rsrc.p + o.member[i] + 24, 8);
    }
    if (b.rsrc.len != o.rsrc.len || memcmp(b.rsrc.p, o.rsrc.p, b.rsrc.len) != 0)
        sres_fail("the resource fork changed beyond the two fields");
    sres_check_renamed(o.data.p + o.off[1], o.len[1], b.data.p + off[1], len[1], "LLastClick",
                     "LLastClick_TrapTableGlue");
    sres_check_renamed(o.data.p + o.off[2], o.len[2], b.data.p + off[2], len[2], "TEGetPoint",
                     "TEGetPoint_TrapTableGlue");
    sres_check_glue(b.data.p + off[3], len[3]);

    /* a second run leaves both forks as they are */
    sres_build(&b, 0);
    ch_stage4b_test_struct_results_patch(&b.data, &b.rsrc, in, "", rin, "");
    sres_hashes(&b, out, rout);
    ch_buf_init(&d);
    ch_buf_init(&r);
    ch_buf_put(&d, b.data.p, b.data.len);
    ch_buf_put(&r, b.rsrc.p, b.rsrc.len);
    ch_stage4b_test_struct_results_patch(&b.data, &b.rsrc, in, out, rin, rout);
    if (b.data.len != d.len || memcmp(b.data.p, d.p, d.len) != 0 || memcmp(b.rsrc.p, r.p, r.len) != 0)
        sres_fail("the second run changed the forks");
    g_hook_returned = 1;
}

static void case_structres_real_ok(void)
{
    ch_buf d, dref, r, rref;

    if (!fbb20_read_pair("structres_real_ok", "/build/b12ops/StructLibs_in.data",
                         "/build/b12ops/StructLibs_out.data", &d, &dref) ||
        !fbb20_read_pair("structres_real_ok", "/build/b12ops/StructLibs_in.rsrc",
                         "/build/b12ops/StructLibs_out.rsrc", &r, &rref))
        return;
    ch_stage4b_test_struct_results_patch(&d, &r, NULL, NULL, NULL, NULL);
    ch_stage4b_test_struct_results_patch(&d, &r, NULL, NULL, NULL, NULL);
    if (d.len != dref.len || memcmp(d.p, dref.p, d.len) != 0 || r.len != rref.len || memcmp(r.p, rref.p, r.len) != 0)
        sres_fail("not the bytes of the reference");
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ components_connection_list (F-63) */
static const uint32_t complist_at[] = {
    0x0000232Cu, 0x00002330u, 0x00002334u, 0x00002338u, 0x0000233Cu, 0x00002340u,
    0x00002344u, 0x00002348u, 0x0000234Cu, 0x00002350u, 0x00002354u, 0x00002358u,
};
static const uint32_t complist_before[] = {
    0x81410068u, 0x816A0050u, 0x2C8B0000u, 0x41860014u, 0x80610040u, 0x80810038u,
    0x90640010u, 0x48000010u, 0x80A10040u, 0x81810068u, 0x90AC0050u, 0x80610040u,
};
static const uint32_t complist_after[] = {
    0x81410068u, 0x816A0050u, 0x2C8B0000u, 0x80610040u, 0x41860014u, 0x80810038u,
    0x90640010u, 0x90830014u, 0x4800000Cu, 0x906A0050u, 0x60000000u, 0x80610040u,
};
static const b11_op b11_complist = { complist_at, complist_before, complist_after,
    sizeof complist_at / sizeof complist_at[0], ch_stage4b_test_component_list_patch };

static void case_complist_wrong_hash(void) { once_refused(&b11_complist, 0, 1); }
static void case_complist_wrong_context(void) { once_refused(&b11_complist, 1, 0); }
static void case_complist_wrong_first(void) { once_refused(&b11_complist, 4, 0); }
static void case_complist_wrong_last(void) { once_refused(&b11_complist, 12, 0); }
static void case_complist_wrong_result(void) { once_refused(&b11_complist, 0, 0); }
static void case_complist_twice(void) { once_twice(&b11_complist); }
static void case_complist_patch_ok(void) { b11_patch_ok(&b11_complist); }

static void case_complist_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("complist_real_ok", "/build/b12ops/Components_in.data", "/build/b12ops/Components_out.data",
                         &b, &r))
        return;
    ch_stage4b_test_component_list_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "complist_real_ok: not the bytes of the reference\n");
        exit(2);
    }
    ch_stage4b_test_component_list_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "complist_real_ok: the second run changed the library\n");
        exit(2);
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ components_moved_table and
 * components_moved_instances (F-75). The table op grows the code section, so its patch-level cases use a
 * synthetic library of the real code length with the thirteen call words; the instances op changes words only. */
static const uint32_t cmt_at[] = {
    0x1CB8u, 0x1CF0u, 0x1DF4u, 0x1E2Cu, 0x4524u, 0x57DCu, 0x5978u, 0x59C4u, 0x5BB8u, 0x5E64u, 0x5E94u,
    0x5EB0u, 0x5FD8u,
};
static const uint32_t cmt_before[] = {
    0x48006481u, 0x48006461u, 0x48006345u, 0x48006325u, 0x48003705u, 0x4BFFFDD5u, 0x4BFFFBC9u, 0x4BFFFB7Du,
    0x48001D71u, 0x4BFFFDB1u, 0x4BFFFD81u, 0x48002139u, 0x48002011u,
};
#define CMT_N (sizeof cmt_at / sizeof cmt_at[0])
#define CMT_CODE_LEN 0x8258u

static void cmt_synth(ch_buf *b, int corrupt)
{
    uint8_t *p;
    uint32_t i;

    ch_buf_init(b);
    ch_buf_zero(b, B11_CODE_OFF + CMT_CODE_LEN + 64u);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, CMT_CODE_LEN, CMT_CODE_LEN, CMT_CODE_LEN, B11_CODE_OFF, 0);
    ae_sechdr(p + 68, 64, 64, 64, B11_CODE_OFF + CMT_CODE_LEN, 1);
    for (i = 0; i < CMT_CODE_LEN + 64u; i += 4)
        put32(p + B11_CODE_OFF + i, 0x7C000000u + i);
    for (i = 0; i < CMT_N; i++)
        put32(p + B11_CODE_OFF + cmt_at[i], cmt_before[i]);
    if (corrupt)
        p[B11_CODE_OFF + cmt_at[corrupt - 1] + 3] ^= 0x04;
}

static void cmt_refused(int corrupt, int real_sha_in)
{
    ch_buf b;
    char sha[65];

    cmt_synth(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    /* a result pin no fork has: the input pin must not pass for an already patched library */
    ch_stage4b_test_components_moved_table_patch(
        &b, real_sha_in ? NULL : sha,
        real_sha_in ? NULL : "0000000000000000000000000000000000000000000000000000000000000000");
    g_hook_returned = 1;
}
static void case_compmoved_wrong_hash(void) { cmt_refused(0, 1); }
static void case_compmoved_wrong_first(void) { cmt_refused(1, 0); }
static void case_compmoved_wrong_last(void) { cmt_refused((int)CMT_N, 0); }
static void case_compmoved_wrong_result(void) { cmt_refused(0, 0); }

static void case_compmoved_patch_ok(void)
{
    ch_buf b, o, again;
    char sha_in[65], sha_out[65];
    uint32_t grown, i, k;

    cmt_synth(&o, 0);
    cmt_synth(&b, 0);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_stage4b_test_components_moved_table_patch(&b, sha_in, "");
    ch_sha256_hex(b.p, b.len, sha_out);
    grown = (uint32_t)(b.len - o.len);
    if (b.len <= o.len || grown % 16u || mbm32(b.p + 40 + 16) != CMT_CODE_LEN + grown ||
        mbm32(b.p + 68 + 20) != B11_CODE_OFF + CMT_CODE_LEN + grown ||
        memcmp(b.p + B11_CODE_OFF + CMT_CODE_LEN + grown, o.p + B11_CODE_OFF + CMT_CODE_LEN, 64) != 0) {
        fprintf(stderr, "compmoved_patch_ok: the grown library has the wrong layout\n");
        return;
    }
    for (i = 0, k = 0; i < CMT_CODE_LEN; i += 4) {
        const uint32_t w = mbm32(b.p + B11_CODE_OFF + i);
        if (k < CMT_N && i == cmt_at[k]) {
            const uint32_t to = i + (w & 0x03FFFFFCu);
            k++;
            if ((w >> 26) != 18u || (w & 3u) != 1u || to < CMT_CODE_LEN || to >= CMT_CODE_LEN + grown ||
                mbm32(b.p + B11_CODE_OFF + to) != 0x7C0802A6u) {
                fprintf(stderr, "compmoved_patch_ok: site 0x%x does not call a stub\n", (unsigned)i);
                return;
            }
        } else if (w != mbm32(o.p + B11_CODE_OFF + i)) {
            fprintf(stderr, "compmoved_patch_ok: word 0x%x changed\n", (unsigned)i);
            return;
        }
    }
    ch_buf_init(&again);
    ch_buf_put(&again, b.p, b.len);
    ch_stage4b_test_components_moved_table_patch(&again, sha_in, sha_out);
    if (again.len != b.len || memcmp(again.p, b.p, b.len) != 0) {
        fprintf(stderr, "compmoved_patch_ok: the second run changed the library\n");
        return;
    }
    g_hook_returned = 1;
}

static const uint32_t cmi_at[] = {
    0x00ECu, 0x00F0u, 0x0144u, 0x0148u, 0x0298u, 0x029Cu, 0x02F0u, 0x02F4u,
    0x7028u, 0x702Cu, 0x7030u, 0x7034u, 0x7038u, 0x703Cu, 0x7040u, 0x7044u, 0x7048u, 0x704Cu, 0x7050u, 0x7054u,
    0x7058u, 0x705Cu, 0x7060u, 0x7064u, 0x7068u, 0x706Cu, 0x7070u, 0x7074u, 0x7078u, 0x707Cu, 0x7080u, 0x7084u,
    0x7088u, 0x708Cu, 0x7090u, 0x7094u, 0x7098u, 0x709Cu,
};
static const uint32_t cmi_before[] = {
    0x81010048u, 0x8128000Cu, 0x80810048u, 0x80A4000Cu, 0x81010044u, 0x8128000Cu, 0x80810044u, 0x80A4000Cu,
    0x80810038u, 0x80A40000u, 0x90A10044u, 0x80C0028Au, 0xA8E6000Cu, 0x38E7FFFFu, 0xB0E6000Cu, 0x81010038u,
    0x39200000u, 0x91280000u, 0x81410038u, 0x896A0005u, 0x396B0001u, 0x996A0005u, 0x81810038u, 0x886C0005u,
    0x5463067Eu, 0x986C0005u, 0x398C0005u, 0x888C0000u, 0x2C040000u, 0x40820014u, 0x80A10038u, 0x88E50005u,
    0x38E70001u, 0x98E50005u, 0x80C10038u, 0x89260005u, 0x61290080u, 0x99260005u,
};
static const uint32_t cmi_after[] = {
    0x8126000Cu, 0x9121005Cu, 0x80A1005Cu, 0x60000000u, 0x8126000Cu, 0x91210040u, 0x80A10040u, 0x60000000u,
    0x80610068u, 0x4BFFD079u, 0x2C030000u, 0x4182006Cu, 0x80C0028Au, 0xA8E6000Cu, 0x38E7FFFFu, 0xB0E6000Cu,
    0x39200000u, 0x91230000u, 0x88830005u, 0x38840001u, 0x5484067Fu, 0x40820008u, 0x38800001u, 0x60840080u,
    0x98830005u, 0x48000034u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u,
    0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u,
};
static const b11_op b11_compinst = { cmi_at, cmi_before, cmi_after, sizeof cmi_at / sizeof cmi_at[0],
    ch_stage4b_test_components_moved_instances_patch };

static void case_compinst_wrong_hash(void) { once_refused(&b11_compinst, 0, 1); }
static void case_compinst_wrong_first(void) { once_refused(&b11_compinst, 1, 0); }
static void case_compinst_wrong_last(void) { once_refused(&b11_compinst, 38, 0); }
static void case_compinst_wrong_result(void) { once_refused(&b11_compinst, 0, 0); }
static void case_compinst_twice(void) { once_twice(&b11_compinst); }
static void case_compinst_patch_ok(void) { b11_patch_ok(&b11_compinst); }

/* The real library (local, never in the repository): the pins, the second run, and the behavior matrix. */
static void case_compmoved_real_ok(void)
{
    static uint32_t words[3][0x9000 / 4];
    const uint32_t *code[3] = { words[0], words[1], words[2] };
    uint32_t n_code[3];
    ch_buf b, r, again;
    unsigned v;

    if (!fbb20_read_pair("compmoved_real_ok", "/build/f75/Components_in.data", "/build/f75/Components_in.data",
                         &b, &r))
        return;
    for (v = 0; v < 3; v++) {
        uint32_t off, len, i;

        if (v == 1)
            ch_stage4b_test_components_moved_table_patch(&b, NULL, NULL);
        if (v == 2)
            ch_stage4b_test_components_moved_instances_patch(&b, NULL, NULL);
        if (v) {
            ch_buf_init(&again);
            ch_buf_put(&again, b.p, b.len);
            if (v == 1)
                ch_stage4b_test_components_moved_table_patch(&again, NULL, NULL);
            else
                ch_stage4b_test_components_moved_instances_patch(&again, NULL, NULL);
            if (again.len != b.len || memcmp(again.p, b.p, b.len) != 0) {
                fprintf(stderr, "compmoved_real_ok: the second run changed the library\n");
                exit(2);
            }
        }
        off = mbm32(b.p + 40 + 20);
        len = mbm32(b.p + 40 + 16);
        if (len > sizeof words[v] || (size_t)off + len > b.len) {
            fprintf(stderr, "compmoved_real_ok: unexpected layout\n");
            exit(2);
        }
        for (i = 0; i < len / 4u; i++)
            words[v][i] = mbm32(b.p + off + 4u * i);
        n_code[v] = len / 4u;
        /* F-63's words stay as they were */
        if (memcmp(b.p + off + 0x232C, r.p + off + 0x232C, 0x2C + 4) != 0) {
            fprintf(stderr, "compmoved_real_ok: F-63's words changed\n");
            exit(2);
        }
    }
    if (cmv_behavior(code, n_code) != 0) {
        fprintf(stderr, "compmoved_real_ok: the behavior matrix failed\n");
        exit(2);
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ sound_shared_output (F-62)
 * A synthetic SoundBundle: a PEF of code, data and loader section (one export, SndAppDead) and a resource fork
 * with one 'nift' -16561. */
#define SSH_CODE_OFF 0x80u
#define SSH_CODE_LEN 0xF300u
#define SSH_DATA_LEN 0x900u
#define SSH_DATA_OFF (SSH_CODE_OFF + SSH_CODE_LEN)
#define SSH_LDR_OFF (SSH_DATA_OFF + SSH_DATA_LEN)
#define SSH_LDR_LEN (56u + 12u + 4u + 4u + 10u)
#define SSH_MIXER_LEN 28912u
#define SSH_RDATA_OFF 16u
#define SSH_MAP_OFF (SSH_RDATA_OFF + 4u + SSH_MIXER_LEN)
#define SSH_MAP_LEN (28u + 2u + 8u + 12u)

static const uint32_t ssh_code[][3] = { /* offset, old, new */
    { 0x05ECCu, 0x48016EE5u, 0x60000000u }, { 0x05ED0u, 0x80410014u, 0x60000000u },
    { 0x06304u, 0x4801665Du, 0x60000000u }, { 0x06308u, 0x80410014u, 0x60000000u },
    { 0x0634Cu, 0x48016615u, 0x60000000u }, { 0x06350u, 0x80410014u, 0x60000000u },
    { 0x0C180u, 0x7C0802A6u, 0x38600000u }, { 0x0C184u, 0x90010008u, 0x4E800020u },
    { 0x0C188u, 0x9421FFB0u, 0x7C0802A6u }, { 0x0C18Cu, 0xB061006Au, 0x90010008u },
    { 0x0C190u, 0x38600000u, 0x9421FFA0u }, { 0x0C194u, 0x90610038u, 0x38000000u },
    { 0x0C198u, 0x9861003Cu, 0x9001003Cu }, { 0x0C19Cu, 0x38810040u, 0x90010040u },
    { 0x0C1A0u, 0x38606D76u, 0x90010044u }, { 0x0C1A4u, 0x3C63726Fu, 0x90010048u },
    { 0x0C1A8u, 0x48011179u, 0x3C607369u }, { 0x0C1ACu, 0x80410014u, 0x60636674u },
    { 0x0C1B0u, 0xB0610044u, 0x90610038u }, { 0x0C1B4u, 0xA8810044u, 0x38600000u },
    { 0x0C1B8u, 0x2C040000u, 0x9061004Cu }, { 0x0C1BCu, 0x41820018u, 0x8061004Cu },
    { 0x0C1C0u, 0x8062FF10u, 0x38810038u }, { 0x0C1C4u, 0x306326F8u, 0x480106C5u },
    { 0x0C1C8u, 0x48010F79u, 0x80410014u }, { 0x0C1CCu, 0x80410014u, 0x9061004Cu },
    { 0x0C1D0u, 0x48000064u, 0x2C030000u }, { 0x0C1D4u, 0x80610040u, 0x41820010u },
    { 0x0C1D8u, 0x2C030075u, 0x48010FE1u }, { 0x0C1DCu, 0x41820014u, 0x80410014u },
    { 0x0C1E0u, 0x80810040u, 0x4BFFFFDCu }, { 0x0C1E4u, 0x2C840276u, 0x80610038u },
    { 0x0C1E8u, 0x41860018u, 0x3C807364u }, { 0x0C1ECu, 0x48000024u, 0x60846563u },
    { 0x0C1F0u, 0x38A011DCu, 0x90810038u }, { 0x0C1F4u, 0x3CA50040u, 0x7C032000u },
    { 0x0C1F8u, 0x90A10038u, 0x4082FFBCu }, { 0x0C1FCu, 0x48000014u, 0x38000000u },
    { 0x0C200u, 0x38C029B4u, 0x90010050u }, { 0x0C204u, 0x3CC60040u, 0x38610050u },
    { 0x0C208u, 0x90C10038u, 0x38800005u }, { 0x0C20Cu, 0x48000004u, 0x38A00000u },
    { 0x0C210u, 0x80E10038u, 0x38C00000u }, { 0x0C214u, 0x2B070000u, 0x4BFF7A99u },
    { 0x0C218u, 0x419A001Cu, 0x60000000u }, { 0x0C21Cu, 0xA861006Au, 0x38210060u },
    { 0x0C220u, 0x81810038u, 0x80010008u }, { 0x0C224u, 0x4801118Du, 0x7C0803A6u },
    { 0x0C228u, 0x80410014u, 0x4E800020u }, { 0x0F0A0u, 0x40820100u, 0x408201C0u },
    { 0x0F0A4u, 0x38810050u, 0x38810050u }, { 0x0F220u, 0x7D050734u, 0x38A00001u },
    { 0x0F258u, 0x4BFF9665u, 0x4BFF9665u }, { 0x0F25Cu, 0x60000000u, 0x4BFFCF2Du },
    { 0x0F260u, 0x38600000u, 0x38600000u },
    /* part 5: the seven calls, then the routine in place of SetStatusRegister */
    { 0x0365Cu, 0x48018FEDu, 0x48008D4Du }, { 0x07CC0u, 0x48014989u, 0x480046E9u },
    { 0x0B4B0u, 0x48011199u, 0x48000EF9u }, { 0x0B684u, 0x48010FC5u, 0x48000D25u },
    { 0x0B6B0u, 0x48010F99u, 0x48000CF9u }, { 0x0B7A8u, 0x48010EA1u, 0x48000C01u },
    { 0x0B7D4u, 0x48010E75u, 0x48000BD5u }, { 0x0C3A8u, 0x7C0802A6u, 0x7C0802A6u },
    { 0x0C3ACu, 0x90010008u, 0x90010008u }, { 0x0C3B0u, 0x9421FFC0u, 0x90410014u },
    { 0x0C3B4u, 0xB061005Au, 0x9421FF70u }, { 0x0C3B8u, 0x8062FF48u, 0x90610038u },
    { 0x0C3BCu, 0x38810038u, 0x9081003Cu }, { 0x0C3C0u, 0x80A30000u, 0x90A10040u },
    { 0x0C3C4u, 0x90A40000u, 0x90C10044u }, { 0x0C3C8u, 0xA0A30004u, 0x3860FFFFu },
    { 0x0C3CCu, 0xB0A40004u, 0x38810048u }, { 0x0C3D0u, 0x7C832378u, 0x48010F99u },
    { 0x0C3D4u, 0xA8A1005Au, 0x80410014u }, { 0x0C3D8u, 0x38801002u, 0x80610038u },
    { 0x0C3DCu, 0x4801026Du, 0x8081003Cu }, { 0x0C3E0u, 0x80410014u, 0x80A10040u },
    { 0x0C3E4u, 0x38210040u, 0x80C10044u }, { 0x0C3E8u, 0x80010008u, 0x48010261u },
    { 0x0C3ECu, 0x7C0803A6u, 0x80410014u }, { 0x0C3F0u, 0x4E800020u, 0x9061008Cu },
    { 0x0C3F4u, 0x00000000u, 0x3860FFFFu }, { 0x0C3F8u, 0x00002041u, 0x38810048u },
    { 0x0C3FCu, 0x80000001u, 0x48010F3Du }, { 0x0C400u, 0x0000004Cu, 0x80410014u },
    { 0x0C404u, 0x00115365u, 0x8061008Cu }, { 0x0C408u, 0x74537461u, 0x38210090u },
    { 0x0C40Cu, 0x74757352u, 0x80010008u }, { 0x0C410u, 0x65676973u, 0x7C0803A6u },
    { 0x0C414u, 0x74657200u, 0x4E800020u },
};
static const uint32_t ssh_mixer[][3] = {
    { 0x2314u, 0x80830670u, 0x80830694u }, { 0x2320u, 0x48003309u, 0x38600000u },
    { 0x2324u, 0x80410014u, 0x48000204u }, { 0x237Cu, 0xA8680676u, 0x38600013u },
    { 0x2460u, 0xA9070676u, 0x39000013u },
};

enum { SSH_GOOD, SSH_CODE_WORD, SSH_MIXER_WORD, SSH_EXPORT_MOVED, SSH_HAS_TERM, SSH_SITE_FIRST, SSH_SITE_LAST,
       SSH_ROOM_LAST };

static void ssh_forks(ch_buf *d, ch_buf *r, int fault, int after)
{
    uint8_t *p, *l, *m;
    size_t k;

    ch_buf_init(d);
    ch_buf_zero(d, SSH_LDR_OFF + SSH_LDR_LEN);
    p = d->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 3);
    put16(p + 34, 2);
    ae_sechdr(p + 40, SSH_CODE_LEN, SSH_CODE_LEN, SSH_CODE_LEN, SSH_CODE_OFF, 0);
    ae_sechdr(p + 68, SSH_DATA_LEN, SSH_DATA_LEN, SSH_DATA_LEN, SSH_DATA_OFF, 1);
    ae_sechdr(p + 96, 0, 0, SSH_LDR_LEN, SSH_LDR_OFF, 4);
    for (k = 0; k < sizeof ssh_code / sizeof ssh_code[0]; k++)
        put32(p + SSH_CODE_OFF + ssh_code[k][0], ssh_code[k][after ? 2 : 1]);
    put32(p + SSH_DATA_OFF + 0x8D0u, 0x4C30u);
    l = p + SSH_LDR_OFF;
    put32(l + 0, 0xFFFFFFFFu);
    put32(l + 8, 0xFFFFFFFFu);
    put32(l + 16, after || fault == SSH_HAS_TERM ? 1u : 0xFFFFFFFFu);
    put32(l + 20, after ? 0x8D0u : 0u);
    put32(l + 40, 56);  /* string table */
    put32(l + 44, 68);  /* export hash table */
    put32(l + 48, 0);
    put32(l + 52, 1);
    memcpy(l + 56, "SndAppDead", 10);
    put32(l + 72, 10u << 16);       /* key: the name length */
    put32(l + 76, 2u << 24);        /* class TVector, name at 0 */
    put32(l + 80, fault == SSH_EXPORT_MOVED ? 0x8D8u : 0x8D0u);
    put16(l + 84, 1);
    if (fault == SSH_CODE_WORD)
        p[SSH_CODE_OFF + 0x0C214u + 3] ^= 0x01;
    if (fault == SSH_SITE_FIRST)
        p[SSH_CODE_OFF + 0x0365Cu + 3] ^= 0x01;
    if (fault == SSH_SITE_LAST)
        p[SSH_CODE_OFF + 0x0B7D4u + 3] ^= 0x01;
    if (fault == SSH_ROOM_LAST)
        p[SSH_CODE_OFF + 0x0C414u + 3] ^= 0x01;

    ch_buf_init(r);
    ch_buf_zero(r, SSH_MAP_OFF + SSH_MAP_LEN);
    p = r->p;
    put32(p + 0, SSH_RDATA_OFF);
    put32(p + 4, SSH_MAP_OFF);
    put32(p + 8, 4u + SSH_MIXER_LEN);
    put32(p + 12, SSH_MAP_LEN);
    put32(p + SSH_RDATA_OFF, SSH_MIXER_LEN);
    for (k = 0; k < sizeof ssh_mixer / sizeof ssh_mixer[0]; k++)
        put32(p + SSH_RDATA_OFF + 4 + ssh_mixer[k][0], ssh_mixer[k][after ? 2 : 1]);
    if (fault == SSH_MIXER_WORD)
        p[SSH_RDATA_OFF + 4 + 0x2460u + 3] ^= 0x01;
    m = p + SSH_MAP_OFF;
    put16(m + 24, 28);              /* type list */
    put16(m + 28, 0);               /* one type */
    memcpy(m + 30, "nift", 4);
    put16(m + 34, 0);               /* one resource */
    put16(m + 36, 10);              /* its reference list, from the type list */
    put16(m + 38, 0xBF4Fu);          /* -16561 */
}

/* bad_hash: 0 data input, 1 data result, 2 resource input, 3 resource result pinned to a hash nothing has */
static void ssh_run(int fault, int bad_hash, int runs)
{
    ch_buf d, r, wd, wr;
    char in[65], out[65], rin[65], rout[65];
    int i;

    ssh_forks(&wd, &wr, SSH_GOOD, 1);
    ssh_forks(&d, &r, fault, 0);
    ch_sha256_hex(d.p, d.len, in);
    ch_sha256_hex(r.p, r.len, rin);
    ch_sha256_hex(wd.p, wd.len, out);
    ch_sha256_hex(wr.p, wr.len, rout);
    for (i = 0; i < runs; i++)
        ch_stage4b_test_sound_shared_patch(&d, &r, bad_hash == 0 ? NO_SHA : in, bad_hash == 1 ? NO_SHA : out,
                                           bad_hash == 2 ? NO_SHA : rin, bad_hash == 3 ? NO_SHA : rout);
    if (d.len != wd.len || memcmp(d.p, wd.p, d.len) != 0 || r.len != wr.len || memcmp(r.p, wr.p, r.len) != 0) {
        fprintf(stderr, "sound shared output: not the expected forks\n");
        exit(2);
    }
    g_hook_returned = 1;
}

static void case_sndshared_patch_ok(void) { ssh_run(SSH_GOOD, -1, 1); }
static void case_sndshared_twice(void) { ssh_run(SSH_GOOD, -1, 2); }
static void case_sndshared_wrong_hash(void) { ssh_run(SSH_GOOD, 0, 1); }
static void case_sndshared_wrong_rsrc_hash(void) { ssh_run(SSH_GOOD, 2, 1); }
static void case_sndshared_wrong_result(void) { ssh_run(SSH_GOOD, 1, 1); }
static void case_sndshared_wrong_rsrc_result(void) { ssh_run(SSH_GOOD, 3, 1); }
static void case_sndshared_wrong_word(void) { ssh_run(SSH_CODE_WORD, -1, 1); }
static void case_sndshared_wrong_mixer(void) { ssh_run(SSH_MIXER_WORD, -1, 1); }
static void case_sndshared_export_moved(void) { ssh_run(SSH_EXPORT_MOVED, -1, 1); }
static void case_sndshared_has_term(void) { ssh_run(SSH_HAS_TERM, -1, 1); }
static void case_sndshared_wrong_first_site(void) { ssh_run(SSH_SITE_FIRST, -1, 1); }
static void case_sndshared_wrong_last_site(void) { ssh_run(SSH_SITE_LAST, -1, 1); }
static void case_sndshared_wrong_room(void) { ssh_run(SSH_ROOM_LAST, -1, 1); }

/* one fork patched and the other not is refused */
static void case_sndshared_half(void)
{
    ch_buf d, r, od, orr;
    char in[65], out[65], rin[65], rout[65];

    ssh_forks(&od, &orr, SSH_GOOD, 0);
    ssh_forks(&d, &r, SSH_GOOD, 1);
    ch_sha256_hex(od.p, od.len, in);
    ch_sha256_hex(orr.p, orr.len, rin);
    ch_sha256_hex(d.p, d.len, out);
    ch_sha256_hex(r.p, r.len, rout);
    ch_stage4b_test_sound_shared_patch(&d, &orr, in, out, rin, rout);
    g_hook_returned = 1;
}

/* The routines at 0xC180 and 0xC188, run word by word from the patched code with stubs for the three calls. Only
 * the instructions they use are known here; any other word fails the case. */
#define SSH_R_FIND 0x1C888u /* FindNextComponent(last, &description) */
#define SSH_R_OPEN 0x1D1B8u /* OpenComponent(component) */
#define SSH_R_CHAN 0x3CACu  /* SndNewChannel(&chan, synth, init, userRoutine) */
#define SSH_R_EXIT 0xFFFFFFF0u
#define SSH_R_SP 0x300u
#define SSH_R_GET 0x1D368u   /* GetEmulatorRegisterMultiple(mask, buffer) */
#define SSH_R_SET 0x1D338u   /* SetEmulatorRegisterMultiple(mask, buffer) */
#define SSH_R_CUP 0x1C648u   /* CallUniversalProc(procedure, procInfo, ...) */
#define SSH_R_SAVE 0xC3A8u   /* the routine a program's callbacks are called through */
#define SSH_R_TOC 0x70C00000u
#define SSH_R_SIFT 0x73696674u
#define SSH_R_SDEC 0x73646563u

typedef struct {
    unsigned n_sift, n_sdec, fail_open; /* what there is; the component whose OpenComponent answers 0 */
    unsigned n_opened, n_chan;
    uint32_t opened[16];
    uint32_t reg68k[17];                /* D0-D7, A0-A7, CCR: the context of the calling instance */
    uint32_t args[4];                   /* what CallUniversalProc must be given */
    unsigned n_get, n_cup, n_set;
    uint32_t end_toc, caller_slot, end_sp_frame; /* r2 on return and the caller's 20(r1) */
} ssh_world;

static void ssh_fail(const char *what, uint32_t at)
{
    fprintf(stderr, "sound shared routine: %s at 0x%x\n", what, (unsigned)at);
    exit(2);
}

static uint32_t ssh_word(uint32_t at)
{
    size_t k;

    for (k = 0;; k++) {
        if (k == sizeof ssh_code / sizeof ssh_code[0])
            ssh_fail("ran out of the routine", at);
        if (ssh_code[k][0] == at)
            return ssh_code[k][2];
    }
}

static uint32_t ssh_load(const uint8_t *mem, uint32_t at)
{
    if (at > 0x3FCu || (at & 3u) != 0)
        ssh_fail("bad stack access", at);
    return ch_rd32(mem + at);
}

static void ssh_store(uint8_t *mem, uint32_t at, uint32_t v)
{
    if (at > 0x3FCu || (at & 3u) != 0)
        ssh_fail("bad stack access", at);
    ch_wr32(mem + at, v);
}

static void ssh_call(ssh_world *w, uint32_t target, uint32_t *r, uint8_t *mem)
{
    uint32_t a3 = r[3], a4 = r[4], a5 = r[5], a6 = r[6], res = 0;
    unsigned k;

    if (target == SSH_R_FIND) {
        uint32_t type = ssh_load(mem, a4), base = type == SSH_R_SIFT ? 0x100u : 0x200u;
        unsigned have = type == SSH_R_SIFT ? w->n_sift : w->n_sdec;
        if ((type != SSH_R_SIFT && type != SSH_R_SDEC) || ssh_load(mem, a4 + 4) != 0 || ssh_load(mem, a4 + 8) != 0
            || ssh_load(mem, a4 + 12) != 0 || ssh_load(mem, a4 + 16) != 0)
            ssh_fail("unexpected component description", target);
        if (a3 == 0)
            res = have ? base + 1 : 0;
        else if (a3 > base && a3 < base + have)
            res = a3 + 1;
        else if (a3 != base + have)
            ssh_fail("unexpected last component", target);
    } else if (target == SSH_R_OPEN) {
        if (w->n_opened >= 16)
            ssh_fail("too many components opened", target);
        w->opened[w->n_opened++] = a3;
        res = a3 == w->fail_open ? 0 : 0x5000u + a3;
    } else if (target == SSH_R_GET || target == SSH_R_SET) {
        /* all 17 words, into a buffer inside the routine's own frame, above the parameter area */
        if (a3 != 0xFFFFFFFFu || a4 < r[1] + 56u || a4 + 68u > r[1] + 144u)
            ssh_fail("unexpected register mask or buffer", target);
        for (k = 0; k < 17; k++) {
            if (target == SSH_R_GET)
                ssh_store(mem, a4 + 4u * k, w->reg68k[k]);
            else
                w->reg68k[k] = ssh_load(mem, a4 + 4u * k);
        }
        if (target == SSH_R_GET)
            w->n_get++;
        else
            w->n_set++;
    } else if (target == SSH_R_CUP) {
        if (w->n_get != 1 || w->n_set != 0 || a3 != w->args[0] || a4 != w->args[1] || a5 != w->args[2]
            || a6 != w->args[3])
            ssh_fail("unexpected CallUniversalProc", target);
        for (k = 0; k < 17; k++) /* the program's 68K code runs on the same context */
            w->reg68k[k] = 0x0BAD0000u + k;
        for (k = 0; k < 8; k++) /* a variadic callee may write its arguments into the caller's parameter area */
            ssh_store(mem, r[1] + 24u + 4u * k, 0xDEADBEEFu);
        w->n_cup++;
        res = 0x52455355u;
    } else if (target == SSH_R_CHAN) {
        if (ssh_load(mem, a3) != 0 || a4 != 5 || a5 != 0 || a6 != 0)
            ssh_fail("unexpected SndNewChannel arguments", target);
        w->n_chan++;
    } else {
        ssh_fail("unknown call", target);
    }
    if (target == SSH_R_GET || target == SSH_R_SET || target == SSH_R_CUP) {
        ssh_store(mem, r[1] + 20u, r[2]); /* the import glue */
        r[2] = 0x0BAD0002u;
    }
    /* what a call may change */
    for (k = 3; k <= 12; k++)
        r[k] = 0xDEAD0000u + k;
    r[0] = 0xDEAD0000u;
    r[3] = res;
}

static uint32_t ssh_exec(ssh_world *w, uint32_t pc)
{
    uint8_t mem[0x400];
    uint32_t r[32], lr = SSH_R_EXIT;
    unsigned steps, k;
    int eq = 0;

    memset(mem, 0xA5, sizeof mem);
    for (k = 0; k < 32; k++)
        r[k] = 0xBEEF0000u + k;
    r[1] = SSH_R_SP;
    r[2] = SSH_R_TOC;
    if (pc == SSH_R_SAVE)
        for (k = 0; k < 4; k++)
            r[3 + k] = w->args[k];
    for (steps = 0; steps < 2000 && pc != SSH_R_EXIT; steps++) {
        uint32_t i = ssh_word(pc), op = i >> 26, rd = (i >> 21) & 31u, ra = (i >> 16) & 31u;
        uint32_t simm = (i & 0x8000u) ? (i | 0xFFFF0000u) : (i & 0xFFFFu), next = pc + 4;

        if (i == 0x7C0802A6u) {
            r[0] = lr;
        } else if (i == 0x7C0803A6u) {
            lr = r[0];
        } else if (i == 0x4E800020u) {
            next = lr;
        } else if (op == 14) {
            r[rd] = (ra ? r[ra] : 0) + simm;
        } else if (op == 15) {
            r[rd] = (ra ? r[ra] : 0) + (i << 16);
        } else if (op == 24) {
            r[ra] = r[rd] | (i & 0xFFFFu);
        } else if (op == 32) {
            r[rd] = ssh_load(mem, r[ra] + simm);
        } else if (op == 36) {
            ssh_store(mem, r[ra] + simm, r[rd]);
        } else if (op == 37) {
            ssh_store(mem, r[ra] + simm, r[rd]);
            r[ra] += simm;
        } else if (op == 11 && rd == 0) {
            eq = r[ra] == simm;
        } else if (op == 31 && rd == 0 && ((i >> 1) & 0x3FFu) == 0) {
            eq = r[ra] == r[(i >> 11) & 31u];
        } else if (op == 16 && (i >> 16) == 0x4182u) {
            if (eq)
                next = pc + simm;
        } else if (op == 16 && (i >> 16) == 0x4082u) {
            if (!eq)
                next = pc + simm;
        } else if (op == 18) {
            uint32_t d = i & 0x03FFFFFCu;
            uint32_t to = pc + ((d & 0x02000000u) ? (d | 0xFC000000u) : d);
            if (i & 1u)
                ssh_call(w, to, r, mem);
            else
                next = to;
        } else {
            ssh_fail("unknown instruction", pc);
        }
        pc = next;
    }
    if (pc != SSH_R_EXIT || r[1] != SSH_R_SP)
        ssh_fail("did not return with its stack", pc);
    for (k = 13; k < 32; k++)
        if (r[k] != 0xBEEF0000u + k)
            ssh_fail("changed a nonvolatile register", SSH_R_EXIT);
    w->end_toc = r[2];
    w->caller_slot = ssh_load(mem, SSH_R_SP + 20u);
    return r[3];
}

static void ssh_preload(unsigned n_sift, unsigned n_sdec, unsigned fail_open)
{
    ssh_world w;
    unsigned k;

    memset(&w, 0, sizeof w);
    w.n_sift = n_sift;
    w.n_sdec = n_sdec;
    w.fail_open = fail_open;
    ssh_exec(&w, 0xC188u);
    if (w.n_opened != n_sift + n_sdec || w.n_chan != 1)
        ssh_fail("wrong number of opens or channels", 0xC188u);
    for (k = 0; k < w.n_opened; k++)
        if (w.opened[k] != (k < n_sift ? 0x101u + k : 0x201u + k - n_sift))
            ssh_fail("wrong component opened", 0xC188u);
}

/* A program's callback through the routine: the fake one changes every 68K register, and they all come back; the
 * arguments and the result pass; the caller's r2 is where its "lwz r2,20(r1)" looks. */
static void case_sndshared_callback(void)
{
    static const uint32_t sites[7] = { 0x365Cu, 0x7CC0u, 0xB4B0u, 0xB684u, 0xB6B0u, 0xB7A8u, 0xB7D4u };
    ssh_world w;
    unsigned k;

    for (k = 0; k < 7; k++) { /* each call now goes to the routine, with link */
        uint32_t i = ssh_word(sites[k]);
        if ((i >> 26) != 18 || (i & 3u) != 1u || sites[k] + (i & 0x01FFFFFCu) - (i & 0x02000000u) != SSH_R_SAVE)
            ssh_fail("the site does not call the routine", sites[k]);
    }
    memset(&w, 0, sizeof w);
    for (k = 0; k < 17; k++)
        w.reg68k[k] = 0x68000000u + 0x01010101u * k;
    for (k = 0; k < 4; k++)
        w.args[k] = 0xA5000000u + k;
    if (ssh_exec(&w, SSH_R_SAVE) != 0x52455355u || w.n_get != 1 || w.n_cup != 1 || w.n_set != 1)
        ssh_fail("wrong result or calls", SSH_R_SAVE);
    for (k = 0; k < 17; k++)
        if (w.reg68k[k] != 0x68000000u + 0x01010101u * k)
            ssh_fail("a 68K register did not come back", SSH_R_SAVE);
    if (w.caller_slot != SSH_R_TOC || w.end_toc != SSH_R_TOC)
        ssh_fail("r2 is not kept", SSH_R_SAVE);
    g_hook_returned = 1;
}

static void case_sndshared_routine(void)
{
    ssh_world w;

    memset(&w, 0, sizeof w);
    if (ssh_exec(&w, 0xC180u) != 0 || w.n_opened != 0 || w.n_chan != 0)
        ssh_fail("TryRomBeep must return 0 and do nothing", 0xC180u);
    ssh_preload(3, 2, 0);
    ssh_preload(0, 0, 0);
    ssh_preload(3, 2, 0x102u);
    ssh_preload(3, 2, 0x201u);
    g_hook_returned = 1;
}

static void case_sndshared_real_ok(void)
{
    ch_buf d, r, wd, wr;

    if (!fbb20_read_pair("sndshared_real_ok", "/build/b12ops/SoundShared_in.data",
                         "/build/b12ops/SoundShared_out.data", &d, &wd)
        || !fbb20_read_pair("sndshared_real_ok", "/build/b12ops/SoundShared_in.rsrc",
                            "/build/b12ops/SoundShared_out.rsrc", &r, &wr))
        return;
    ch_stage4b_test_sound_shared_patch(&d, &r, NULL, NULL, NULL, NULL);
    ch_stage4b_test_sound_shared_patch(&d, &r, NULL, NULL, NULL, NULL);
    if (d.len != wd.len || memcmp(d.p, wd.p, d.len) != 0 || r.len != wr.len || memcmp(r.p, wr.p, r.len) != 0) {
        fprintf(stderr, "sndshared_real_ok: not the bytes of the reference\n");
        exit(2);
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ sound_output_rate
 * A synthetic SoundBundle: "Sound" (a PEF whose code section ends it) with "SoundLib" behind, and the two cfrg
 * records that name the boundary. */
#define SRT_CODE_OFF 0x80u
#define SRT_CODE_LEN 0x1D470u
#define SRT_OLD_LEN (SRT_CODE_OFF + SRT_CODE_LEN)
#define SRT_NEW_LEN ((SRT_OLD_LEN + 33u * 4u + 15u) & ~15u)
#define SRT_LIB_LEN 0x930u

static const uint32_t srt_added[33] = {
    0x3C606372u, 0x60636174u, 0x80810074u, 0x4BFFFFD9u, 0x80410014u, 0x2C030000u,
    0x4082002Cu, 0x80810074u, 0x81810068u, 0x908C003Cu, 0x908C0020u, 0x806C000Cu,
    0x2C030000u, 0x41820008u, 0x4BFF12ACu, 0x90610038u, 0x4BFF12C4u, 0x80810074u,
    0x3CA0AC44u, 0x7C042800u, 0x4182000Cu, 0x81610074u, 0x4BFF10F4u, 0x3860FF1Fu,
    0x90610038u, 0x4BFF12BCu,
    /* the guard at 0x1D4D8: source 0 gets -205 at 0xE76C, any other goes on at 0xE754 */
    0x8061006Cu, 0x2C030000u, 0x4182000Cu, 0x81810068u, 0x4BFF126Cu, 0x3860FF33u,
    0x4BFF127Cu,
};

/* OpenOutputDevice from 0x8C14 as D11E4 has it (from the listing): the search (30 words), the look-up (15). */
static const uint32_t srt_open[45] = {
    0x38800000u, 0x90810040u, 0x80A10038u, 0x80C50000u, 0x90C10044u, 0x80E10044u,
    0x2C070000u, 0x41820050u, 0x81010044u, 0x81280004u, 0x91210048u, 0x81410048u,
    0x816A0004u, 0x81810068u, 0x7C8B6040u, 0x40860014u, 0x80610048u, 0x80830000u,
    0x90810040u, 0x48000020u, 0x80A10044u, 0x80C50000u, 0x90C10044u, 0x80E10044u,
    0x2F070000u, 0x419A0008u, 0x4BFFFFB8u, 0x81010040u, 0x2B880000u, 0x409E011Cu,
    0x81210068u, 0x28090000u, 0x40820034u, 0x38610068u, 0x48013A3Du, 0x80410014u,
    0xB061004Cu, 0xA881004Cu, 0x2C040000u, 0x41820018u, 0x8062FF10u, 0x30630778u,
    0x48014485u, 0x80410014u, 0x48000150u,
};

/* Every branch of the patched routine that leaves its block, and where it must land. */
static const uint32_t srt_targets[6][2] = {
    { 0x8C1Cu, 0x8C50u }, /* a device was named: search */
    { 0x8C24u, 0x1C6D8u }, /* bl: the default look-up */
    { 0x8C38u, 0x8C50u }, /* looked up: search */
    { 0x8C44u, 0x1D140u }, /* bl: DebugStr */
    { 0x8C4Cu, 0x8E14u }, /* look-up failed: leave */
    { 0x8CC4u, 0x8DA4u }, /* found in the list: use it */
};

/* The patched words, derived from D11E4's: the blocks change places and the branches above are aimed again. */
static uint32_t srt_open_after(uint32_t k)
{
    uint32_t w = k < 15u ? srt_open[30u + k] : srt_open[k - 15u], at = 0x8C14u + 4u * k, j;

    for (j = 0; j < 6u; j++)
        if (srt_targets[j][0] == at)
            w = (w >> 26) == 16u ? ((w & 0xFFFF0003u) | ((srt_targets[j][1] - at) & 0xFFFCu))
                                 : ((w & 0xFC000003u) | ((srt_targets[j][1] - at) & 0x03FFFFFCu));
    return w;
}

enum { SRT_GOOD, SRT_SITE, SRT_GLUE, SRT_CFRG, SRT_OPEN, SRT_UNKNOWN };

static void srt_forks(ch_buf *d, ch_buf *r, int fault, int after)
{
    uint32_t len = after ? SRT_NEW_LEN : SRT_OLD_LEN, code_len = SRT_CODE_LEN + (after ? 33u * 4u : 0u), k;
    uint8_t *p;

    ch_buf_init(d);
    ch_buf_zero(d, len + SRT_LIB_LEN);
    p = d->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 1);
    put16(p + 34, 1);
    ae_sechdr(p + 40, code_len, code_len, code_len, SRT_CODE_OFF, 0);
    put32(p + SRT_CODE_OFF + 0xE5B8u, after ? 0x4800EEB8u : 0x81610074u);
    put32(p + SRT_CODE_OFF + 0x1D454u, fault == SRT_GLUE ? 0x3D820002u : 0x3D820001u);
    if (fault == SRT_SITE)
        p[SRT_CODE_OFF + 0xE5B8u + 3] ^= 0x01;
    put32(p + SRT_CODE_OFF + 0xE750u, after ? 0x4800ED88u : 0x81810068u);
    if (fault == SRT_UNKNOWN)
        p[SRT_CODE_OFF + 0xE750u + 3] ^= 0x01;
    for (k = 0; k < 45u; k++)
        put32(p + SRT_CODE_OFF + 0x8C14u + 4u * k, after ? srt_open_after(k) : srt_open[k]);
    if (fault == SRT_OPEN)
        p[SRT_CODE_OFF + 0x8CC4u + 3] ^= 0x01; /* the last of the 45 */
    for (k = 0; after && k < 33u; k++)
        put32(p + SRT_OLD_LEN + 4u * k, srt_added[k]);
    memset(p + len, 0x5A, SRT_LIB_LEN);

    ch_buf_init(r);
    ch_buf_zero(r, 64);
    put32(r->p + 8, 0);
    put32(r->p + 12, len);
    put32(r->p + 36, 0xFFFFFFFFu); /* so that (0, length) stands only at 8 */
    put32(r->p + 40, len);
    put32(r->p + 44, fault == SRT_CFRG ? SRT_LIB_LEN + 1u : SRT_LIB_LEN);
}

/* bad_hash: 0 data input, 1 data result, 2 resource input, 3 resource result pinned to a hash nothing has */
static void srt_run(int fault, int bad_hash, int runs)
{
    ch_buf d, r, wd, wr;
    char in[65], out[65], rin[65], rout[65];
    int i;

    srt_forks(&wd, &wr, SRT_GOOD, 1);
    srt_forks(&d, &r, fault, 0);
    ch_sha256_hex(d.p, d.len, in);
    ch_sha256_hex(r.p, r.len, rin);
    ch_sha256_hex(wd.p, wd.len, out);
    ch_sha256_hex(wr.p, wr.len, rout);
    for (i = 0; i < runs; i++)
        ch_stage4b_test_sound_rate_patch(&d, &r, bad_hash == 0 ? NO_SHA : in, bad_hash == 1 ? NO_SHA : out,
                                         bad_hash == 2 ? NO_SHA : rin, bad_hash == 3 ? NO_SHA : rout);
    if (d.len != wd.len || memcmp(d.p, wd.p, d.len) != 0 || r.len != wr.len || memcmp(r.p, wr.p, r.len) != 0) {
        fprintf(stderr, "sound output rate: not the expected forks\n");
        exit(2);
    }
    g_hook_returned = 1;
}

static void case_sndrate_patch_ok(void) { srt_run(SRT_GOOD, -1, 1); }
static void case_sndrate_twice(void) { srt_run(SRT_GOOD, -1, 2); }
static void case_sndrate_wrong_hash(void) { srt_run(SRT_GOOD, 0, 1); }
static void case_sndrate_wrong_rsrc_hash(void) { srt_run(SRT_GOOD, 2, 1); }
static void case_sndrate_wrong_result(void) { srt_run(SRT_GOOD, 1, 1); }
static void case_sndrate_wrong_rsrc_result(void) { srt_run(SRT_GOOD, 3, 1); }
static void case_sndrate_wrong_site(void) { srt_run(SRT_SITE, -1, 1); }
static void case_sndrate_wrong_glue(void) { srt_run(SRT_GLUE, -1, 1); }
static void case_sndrate_wrong_cfrg(void) { srt_run(SRT_CFRG, -1, 1); }

static void case_sndrate_wrong_open(void) { srt_run(SRT_OPEN, -1, 1); }
static void case_sndrate_wrong_default(void) { srt_run(SRT_UNKNOWN, -1, 1); }

/* The patched OpenOutputDevice from 0x8C14, run word by word until it opens a new instance (0x8CC8), takes one of
 * the list (0x8DA4) or gives up (0x8E14). Stubs: the default look-up and DebugStr. */
typedef struct {
    uint32_t named, deflt; /* the device asked for (0 = the default); what the look-up answers (0 = it fails) */
    uint32_t noted[2];     /* the components of the open outputs, 0 = no more */
    int after;
} srt_world;

static uint32_t srt_route(const srt_world *w, uint32_t *instance)
{
    /* memory: 0x100.. the stack frame, 0x200 ExpandMem's list head, two records of 16 words: link, note; a note:
     * instance, component */
    uint32_t mem[0x200] = { 0 }, r[32] = { 0 }, pc = 0x8C14u, steps, k, lt = 0, eq = 0;
    uint32_t cr_eq[8] = { 0 };

    r[1] = 0x400u;
    r[2] = 0x700u;
    mem[(0x400u + 56u) / 4] = 0x200u;
    mem[(0x400u + 104u) / 4] = w->named;
    for (k = 0; k < 2u && w->noted[k] != 0; k++) {
        uint32_t rec = 0x240u + 0x40u * k, note = 0x2C0u + 0x10u * k;
        mem[(k == 0 ? 0x200u : 0x240u) / 4] = rec;
        mem[(rec + 4) / 4] = note;
        mem[note / 4] = 0x9000u + k;
        mem[(note + 4) / 4] = w->noted[k];
    }
    for (steps = 0; steps < 400u; steps++) {
        uint32_t i, op, rd, ra, simm, next, at;
        if (pc == 0x8CC8u || pc == 0x8DA4u || pc == 0x8E14u) {
            *instance = mem[(0x400u + 64u) / 4];
            return pc;
        }
        if (pc < 0x8C14u || pc >= 0x8CC8u)
            break;
        k = (pc - 0x8C14u) / 4u;
        i = w->after ? srt_open_after(k) : srt_open[k];
        op = i >> 26;
        rd = (i >> 21) & 31u;
        ra = (i >> 16) & 31u;
        simm = (i & 0x8000u) ? (i | 0xFFFF0000u) : (i & 0xFFFFu);
        next = pc + 4u;
        at = ((ra ? r[ra] : 0) + simm) & 0x7FFu;
        if (op == 14 || op == 12) {
            r[rd] = (ra || op == 12 ? r[ra] : 0) + simm;
        } else if (op == 32) {
            r[rd] = mem[at / 4];
        } else if (op == 36) {
            mem[at / 4] = r[rd];
        } else if (op == 44) {
            mem[at / 4] = r[rd] << 16;
        } else if (op == 42) {
            r[rd] = (uint32_t)(int32_t)(int16_t)(mem[at / 4] >> 16);
        } else if ((op == 11 || op == 10) && (rd & 3u) == 0) {
            cr_eq[rd >> 2] = r[ra] == (op == 10 ? (i & 0xFFFFu) : simm);
        } else if (op == 31 && ((i >> 1) & 0x3FFu) == 32 && (rd & 3u) == 0) {
            cr_eq[rd >> 2] = r[ra] == r[(i >> 11) & 31u];
        } else if (op == 16 && (rd == 12u || rd == 4u) && (ra & 3u) == 2u) { /* beq, bne */
            eq = cr_eq[ra >> 2];
            lt = rd == 12u ? eq : (uint32_t)!eq;
            if (lt)
                next = pc + (simm & ~3u);
        } else if (op == 18) {
            uint32_t d = i & 0x03FFFFFCu, to = pc + ((d & 0x02000000u) ? (d | 0xFC000000u) : d);
            if ((i & 1u) == 0) {
                next = to;
            } else {
                if (to == 0x1C6D8u) {
                    if (mem[(0x400u + 104u) / 4] != 0 || r[3] != 0x400u + 104u)
                        break;
                    mem[(0x400u + 104u) / 4] = w->deflt;
                    r[3] = w->deflt ? 0 : 0xFFFFF82Cu;
                } else if (to != 0x1D140u) {
                    break;
                }
                for (k = 4; k <= 12u; k++)
                    r[k] = 0xDEAD0000u + k;
                if (to == 0x1D140u)
                    r[3] = 0xDEAD0003u;
            }
        } else {
            break;
        }
        pc = next;
    }
    fprintf(stderr, "sound output route: lost at 0x%x\n", (unsigned)pc);
    exit(2);
}

static void srt_expect(int after, uint32_t named, uint32_t deflt, uint32_t first, uint32_t second, uint32_t end,
                       uint32_t instance)
{
    srt_world w;
    uint32_t got = 0xFFFFFFFFu, pc;

    w.after = after;
    w.named = named;
    w.deflt = deflt;
    w.noted[0] = first;
    w.noted[1] = second;
    pc = srt_route(&w, &got);
    if (pc != end || (end == 0x8DA4u && got != instance)) {
        fprintf(stderr, "sound output route: ended at 0x%x with 0x%x\n", (unsigned)pc, (unsigned)got);
        exit(2);
    }
}

static void case_sndrate_route(void)
{
    srt_expect(1, 0x22u, 0, 0x11u, 0x22u, 0x8DA4u, 0x9001u); /* named, open */
    srt_expect(1, 0x33u, 0, 0x11u, 0x22u, 0x8CC8u, 0);       /* named, not open */
    srt_expect(1, 0, 0x22u, 0x11u, 0x22u, 0x8DA4u, 0x9001u); /* default, open: the shared one */
    srt_expect(1, 0, 0x11u, 0x11u, 0, 0x8DA4u, 0x9000u);
    srt_expect(1, 0, 0x33u, 0x11u, 0x22u, 0x8CC8u, 0);       /* default, not open */
    srt_expect(1, 0, 0x33u, 0, 0, 0x8CC8u, 0);               /* nothing open */
    srt_expect(1, 0, 0, 0x11u, 0, 0x8E14u, 0);               /* the look-up fails */
    srt_expect(0, 0x22u, 0, 0x11u, 0x22u, 0x8DA4u, 0x9001u); /* D11E4: the same when named */
    srt_expect(0, 0, 0x22u, 0x11u, 0x22u, 0x8CC8u, 0);       /* D11E4: "default" never finds the open one */
    g_hook_returned = 1;
}

static void case_sndrate_real_ok(void)
{
    ch_buf d, r, wd, wr;

    if (!fbb20_read_pair("sndrate_real_ok", "/build/b12ops/SoundRate_in.data", "/build/b12ops/SoundRate_out.data",
                         &d, &wd)
        || !fbb20_read_pair("sndrate_real_ok", "/build/b12ops/SoundRate_in.rsrc",
                            "/build/b12ops/SoundRate_out.rsrc", &r, &wr))
        return;
    ch_stage4b_test_sound_rate_patch(&d, &r, NULL, NULL, NULL, NULL);
    ch_stage4b_test_sound_rate_patch(&d, &r, NULL, NULL, NULL, NULL);
    if (d.len != wd.len || memcmp(d.p, wd.p, d.len) != 0 || r.len != wr.len || memcmp(r.p, wr.p, r.len) != 0) {
        fprintf(stderr, "sndrate_real_ok: not the bytes of the reference\n");
        exit(2);
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ resources_map_changed (F-66)
 * A synthetic Resources: the ten words the operation replaces. The code the operation appends is then run word
 * by word against a small file record and resource directory, with stubs for the calls it makes. */
#define RM_CODE_OFF 0x80u
#define RM_CODE_LEN 0x11BC4u
#define RM_DATA_OFF (RM_CODE_OFF + RM_CODE_LEN + 12u)
#define RM_NSITES 10u
#define RM_SP 0x2000u
#define RM_REC 0x3000u
#define RM_DIR 0x3100u
#define RM_TYPE1 0x3200u
#define RM_TYPE2 0x3240u
#define RM_ENT(k) (0x3300u + 0x40u * (k))
#define RM_R2 0x22220000u
#define RM_LR 0x5A5A5A5Cu
/* the patched synthetic fork; its hash is that of the bytes the behaviour cases below run */
#define RM_SYN_OUT_SHA256 "2e8f93c6fd38759f75ac2f3a8319e83391bd02e7815c540b84c2c9c6a2fa3c88"

static const uint32_t rm_at[RM_NSITES] = { 0x1E30u, 0x1490u, 0x1F08u, 0x1D64u, 0x1FF0u,
                                          0xA410u, 0xA434u, 0xA78Cu, 0x292Cu, 0x99B8u };
static const uint32_t rm_old[RM_NSITES] = { 0x80610040u, 0x80610038u, 0xB0610040u, 0x80610068u, 0x90610038u,
                                           0x48007069u, 0xB0610038u, 0x80610058u, 0x4800EB35u, 0x480009DDu };
enum { RM_CHANGED, RM_ATTRS, RM_INFO, RM_ADD, RM_REMOVE, RM_SETATTR, RM_UPDATED, RM_NEWFILE, RM_CLOSE, RM_TERM };

static void rm_fork(ch_buf *f, int bad_site)
{
    unsigned k;
    uint8_t *p;

    ch_buf_init(f);
    ch_buf_zero(f, RM_DATA_OFF + 0x40u);
    p = f->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, RM_CODE_LEN, RM_CODE_LEN, RM_CODE_LEN, RM_CODE_OFF, 0);
    ae_sechdr(p + 68, 0x40u, 0x40u, 0x40u, RM_DATA_OFF, 1);
    for (k = 0; k < RM_NSITES; k++)
        put32(p + RM_CODE_OFF + rm_at[k], rm_old[k] ^ (bad_site == (int)k ? 4u : 0u));
}

static void rm_patch(ch_buf *f, int bad_site, int bad_hash, int runs)
{
    char in[65];
    int i;

    rm_fork(f, bad_site);
    ch_sha256_hex(f->p, f->len, in);
    for (i = 0; i < runs; i++)
        ch_stage4b_test_map_changed(f, bad_hash == 0 ? NO_SHA : in, bad_hash == 1 ? NO_SHA : RM_SYN_OUT_SHA256);
    g_hook_returned = 1;
}

static void rm_run_patch(int bad_site, int bad_hash, int runs)
{
    ch_buf f;

    rm_patch(&f, bad_site, bad_hash, runs);
}

static void rm_fail(const char *what, uint32_t at)
{
    fprintf(stderr, "map changed: %s at 0x%x\n", what, (unsigned)at);
    exit(2);
}

/* where the branch at a site leads */
static uint32_t rm_stub(const ch_buf *f, unsigned site)
{
    uint32_t i = ch_rd32(f->p + RM_CODE_OFF + rm_at[site]), d = i & 0x03FFFFFCu;

    if ((i >> 26) != 18u || (i & 3u) != 1u)
        rm_fail("the site is not a bl", rm_at[site]);
    return rm_at[site] + ((d & 0x02000000u) ? (d | 0xFC000000u) : d);
}

static void case_rsrcmap_patch_ok(void)
{
    ch_buf f;
    unsigned k;

    rm_patch(&f, -1, -1, 1);
    if (ch_rd32(f.p + 40 + 16) != RM_CODE_LEN + 480u || rm_stub(&f, RM_CHANGED) != RM_CODE_LEN)
        rm_fail("unexpected code section", ch_rd32(f.p + 40 + 16));
    for (k = 1; k < RM_NSITES; k++)
        if (rm_stub(&f, k) <= rm_stub(&f, k - 1u) || rm_stub(&f, k) >= RM_CODE_LEN + 480u)
            rm_fail("a stub out of place", rm_at[k]);
}
static void case_rsrcmap_twice(void) { rm_run_patch(-1, -1, 2); }
static void case_rsrcmap_wrong_hash(void) { rm_run_patch(-1, 0, 1); }
static void case_rsrcmap_wrong_result(void) { rm_run_patch(-1, 1, 1); }
static void case_rsrcmap_wrong_changed(void) { rm_run_patch(RM_CHANGED, -1, 1); }
static void case_rsrcmap_wrong_attrs(void) { rm_run_patch(RM_ATTRS, -1, 1); }
static void case_rsrcmap_wrong_info(void) { rm_run_patch(RM_INFO, -1, 1); }
static void case_rsrcmap_wrong_add(void) { rm_run_patch(RM_ADD, -1, 1); }
static void case_rsrcmap_wrong_remove(void) { rm_run_patch(RM_REMOVE, -1, 1); }
static void case_rsrcmap_wrong_setattr(void) { rm_run_patch(RM_SETATTR, -1, 1); }
static void case_rsrcmap_wrong_updated(void) { rm_run_patch(RM_UPDATED, -1, 1); }
static void case_rsrcmap_wrong_newfile(void) { rm_run_patch(RM_NEWFILE, -1, 1); }
static void case_rsrcmap_wrong_close(void) { rm_run_patch(RM_CLOSE, -1, 1); }
static void case_rsrcmap_wrong_term(void) { rm_run_patch(RM_TERM, -1, 1); }

typedef struct {
    uint8_t mem[0x4000];
    uint32_t r[32], lr;
    uint32_t written[8]; /* entries given to WriteResourceToContain, in order */
    unsigned n_written, n_update;
    struct { uint32_t type; uint16_t id; uint8_t indexed; uint8_t tag; } rec[16]; /* the container's records (F-68) */
    unsigned n_rec, n_setinfo, fail_setinfo; /* fail_setinfo: which SetResourceInfo call fails */
} rm_world;

/* the container's index: one record per (type, ID), as CoreResources' binary tree keeps it */
static int rm_record(const rm_world *w, uint32_t type, uint16_t id)
{
    unsigned k;

    for (k = 0; k < w->n_rec; k++)
        if (w->rec[k].indexed && w->rec[k].type == type && w->rec[k].id == id)
            return (int)k;
    return -1;
}

static uint32_t rm_get(const rm_world *w, uint32_t at, unsigned n)
{
    uint32_t v = 0;
    unsigned k;

    if (at > sizeof w->mem - 4u)
        rm_fail("bad load", at);
    for (k = 0; k < n; k++)
        v = (v << 8) | w->mem[at + k];
    return v;
}

static void rm_set(rm_world *w, uint32_t at, uint32_t v, unsigned n)
{
    unsigned k;

    if (at > sizeof w->mem - 4u)
        rm_fail("bad store", at);
    for (k = 0; k < n; k++)
        w->mem[at + k] = (uint8_t)(v >> (8u * (n - 1u - k)));
}

/* Run from `pc` until the code returns (RM_LR) or leaves for another function of the library; answers that
 * address. */
static uint32_t rm_exec(rm_world *w, const ch_buf *f, uint32_t pc)
{
    uint32_t *r = w->r;
    int eq = 0, lt = 0, gt = 0;
    unsigned steps, k;

    for (steps = 0;; steps++) {
        uint32_t i, op, rd, ra, rb, simm, uimm, xo, next = pc + 4u;

        if (steps == 100000u)
            rm_fail("no end", pc);

        if (pc == RM_LR || pc == 0x11460u || pc == 0x11478u || pc == 0xA394u || pc == 0x8DA0u || pc == 0x4D04u)
            return pc;
        if (pc < RM_CODE_LEN || RM_CODE_OFF + pc + 4u > f->len)
            rm_fail("left the appended code", pc);
        i = ch_rd32(f->p + RM_CODE_OFF + pc);
        op = i >> 26;
        rd = (i >> 21) & 31u;
        ra = (i >> 16) & 31u;
        rb = (i >> 11) & 31u;
        xo = (i >> 1) & 0x3FFu;
        uimm = i & 0xFFFFu;
        simm = (i & 0x8000u) ? (i | 0xFFFF0000u) : uimm;
        if (i == 0x7C0802A6u) {
            r[0] = w->lr;
        } else if (i == 0x7C0803A6u) {
            w->lr = r[0];
        } else if (i == 0x4E800020u) {
            next = w->lr;
        } else if (i == 0x4C820020u) {
            if (!eq)
                next = w->lr;
        } else if (i == 0x4D820020u) {
            if (eq)
                next = w->lr;
        } else if (op == 14) {
            r[rd] = (ra ? r[ra] : 0) + simm;
        } else if (op == 24) {
            r[ra] = r[rd] | uimm;
        } else if (op == 28) {
            r[ra] = r[rd] & uimm;
            eq = r[ra] == 0;
        } else if (op == 32) {
            r[rd] = rm_get(w, r[ra] + simm, 4);
        } else if (op == 34) {
            r[rd] = rm_get(w, r[ra] + simm, 1);
        } else if (op == 36) {
            rm_set(w, r[ra] + simm, r[rd], 4);
        } else if (op == 37) {
            rm_set(w, r[ra] + simm, r[rd], 4);
            r[ra] += simm;
        } else if (op == 38) {
            rm_set(w, r[ra] + simm, r[rd], 1);
        } else if (op == 42) {
            uint32_t v = rm_get(w, r[ra] + simm, 2);
            r[rd] = (v & 0x8000u) ? (v | 0xFFFF0000u) : v;
        } else if (op == 44) {
            rm_set(w, r[ra] + simm, r[rd], 2);
        } else if (op == 20 || op == 21) { /* rlwimi, rlwinm */
            uint32_t sh = rb, mb = (i >> 6) & 31u, me = (i >> 1) & 31u;
            uint32_t rot = sh ? (r[rd] << sh) | (r[rd] >> (32u - sh)) : r[rd];
            uint32_t from = 0xFFFFFFFFu >> mb, to = 0xFFFFFFFFu << (31u - me);
            uint32_t m = mb <= me ? (from & to) : (from | to);
            r[ra] = (rot & m) | (op == 20 ? (r[ra] & ~m) : 0u);
        } else if (op == 31 && xo == 444) {
            r[ra] = r[rd] | r[rb];
        } else if (op == 31 && xo == 922) {
            r[ra] = (r[rd] & 0x8000u) ? (r[rd] | 0xFFFF0000u) : (r[rd] & 0xFFFFu);
            if (i & 1u)
                eq = r[ra] == 0;
        } else if (op == 31 && rd == 0 && (xo == 0 || xo == 32)) { /* cmpw, cmplw */
            uint32_t flip = xo == 0 ? 0x80000000u : 0u;

            eq = r[ra] == r[rb];
            lt = (r[ra] ^ flip) < (r[rb] ^ flip);
            gt = (r[ra] ^ flip) > (r[rb] ^ flip);
        } else if ((op == 10 || op == 11) && rd == 0) { /* cmplwi, cmpwi */
            uint32_t flip = op == 11 ? 0x80000000u : 0u, v = op == 11 ? simm : uimm;

            eq = r[ra] == v;
            lt = (r[ra] ^ flip) < (v ^ flip);
            gt = (r[ra] ^ flip) > (v ^ flip);
        } else if (op == 16 && (i >> 16) == 0x4180u) {
            if (lt)
                next = pc + simm;
        } else if (op == 16 && (i >> 16) == 0x4181u) {
            if (gt)
                next = pc + simm;
        } else if (op == 16 && (i >> 16) == 0x4182u) {
            if (eq)
                next = pc + simm;
        } else if (op == 16 && (i >> 16) == 0x4082u) {
            if (!eq)
                next = pc + simm;
        } else if (op == 18) {
            uint32_t d = i & 0x03FFFFFCu, to = pc + ((d & 0x02000000u) ? (d | 0xFC000000u) : d), res = 0;

            if ((i & 1u) == 0) {
                next = to;
            } else if (to >= RM_CODE_LEN) { /* a routine of the appended code */
                w->lr = pc + 4u;
                next = to;
            } else {
                if (to == 0xA610u) { /* RsrcFile_IsReadOnly */
                    if (r[3] != RM_REC)
                        rm_fail("unexpected record", pc);
                    res = (rm_get(w, r[3] + 24u, 1) & 0x80u) != 0 || rm_get(w, r[3], 4) == 100u;
                } else if (to == 0x8834u) { /* WriteResourceToContain: takes the committed data */
                    if (r[3] != RM_DIR || w->n_written >= 8u || (rm_get(w, r[4] + 6u, 2) & 2u) != 0
                        || rm_get(w, r[4] + 20u, 4) == 0)
                        rm_fail("unexpected WriteResourceToContain arguments", pc);
                    w->written[w->n_written++] = r[4];
                    rm_set(w, r[4] + 20u, 0, 4);
                } else if (to == 0x11310u) { /* RMCUpdateResFile glue: the caller's r2 to 20(r1) */
                    if (r[3] != 0xC0DEu)
                        rm_fail("unexpected RMCUpdateResFile argument", pc);
                    rm_set(w, r[1] + 20u, r[2], 4);
                    r[2] = 0xDEAD0002u;
                    w->n_update++;
                } else if (to == 0x112E0u) { /* RMCFindResourceByID glue */
                    int n = rm_record(w, r[4], (uint16_t)r[5]);

                    if (r[3] != 0xC0DEu)
                        rm_fail("unexpected RMCFindResourceByID container", pc);
                    if (n >= 0)
                        rm_set(w, r[6], 0x1000u + (uint32_t)n, 4);
                    res = n >= 0 ? 0u : 0x0000FF40u; /* -192, as the low half */
                    rm_set(w, r[1] + 20u, r[2], 4);
                    r[2] = 0xDEAD0002u;
                } else if (to == 0x11748u) { /* RMCSetResourceInfo glue: a second record of a key is dropped */
                    unsigned n = r[4] - 0x1000u;

                    if (r[3] != 0xC0DEu || n >= w->n_rec || r[6] != 0)
                        rm_fail("unexpected RMCSetResourceInfo arguments", pc);
                    if (++w->n_setinfo == w->fail_setinfo) {
                        res = 0xFFFFFF3Au;
                    } else if (w->rec[n].id != (uint16_t)r[5]) {
                        w->rec[n].indexed = rm_record(w, w->rec[n].type, (uint16_t)r[5]) < 0;
                        w->rec[n].id = (uint16_t)r[5];
                    }
                    rm_set(w, r[1] + 20u, r[2], 4);
                    r[2] = 0xDEAD0002u;
                } else {
                    rm_fail("unknown call", pc);
                }
                w->lr = pc + 4u;
                rm_set(w, r[1] + 8u, 0xDEAD0008u, 4); /* a callee's frame may write here */
                for (k = 4; k <= 12u; k++)
                    r[k] = 0xDEAD0000u + k;
                r[0] = 0xDEAD0000u;
                r[3] = res;
            }
        } else {
            rm_fail("unknown instruction", pc);
        }
        pc = next;
    }
}

static void rm_reset(rm_world *w, uint8_t attrs)
{
    unsigned k;

    memset(w, 0, sizeof *w);
    for (k = 0; k < 32u; k++)
        w->r[k] = 0xBAD00000u + k;
    w->r[1] = RM_SP;
    w->r[2] = RM_R2;
    w->lr = RM_LR;
    rm_set(w, RM_REC, 3, 4);
    rm_set(w, RM_REC + 4u, 0xC0DEu, 4);
    rm_set(w, RM_REC + 20u, RM_DIR, 4);
    rm_set(w, RM_REC + 24u, attrs, 1);
}

static uint8_t rm_attrs(const rm_world *w) { return w->mem[RM_REC + 24u]; }

/* one marking stub: where the record and the result are, and the bits it sets */
static void rm_mark(const ch_buf *f, unsigned site, uint32_t rec_at, uint32_t err_at, uint8_t bits)
{
    static rm_world w;
    uint32_t err;

    for (err = 0; err < 2u; err++) {
        uint32_t code = err ? 0xFFFFFF3Au : 0u; /* -198 */

        rm_reset(&w, 0x80u);
        rm_set(&w, RM_SP + rec_at, RM_REC, 4);
        if (site == RM_INFO || site == RM_REMOVE)
            w.r[3] = code;
        else if (site != RM_ADD)
            rm_set(&w, RM_SP + err_at, code, 4);
        else
            rm_set(&w, RM_SP + 104u, 0x4321u, 4);
        if (rm_exec(&w, f, rm_stub(f, site)) != RM_LR || w.r[1] != RM_SP || w.r[2] != RM_R2)
            rm_fail("a marking stub must return", rm_at[site]);
        if (rm_attrs(&w) != ((err && site != RM_ADD) ? 0x80u : (0x80u | bits)))
            rm_fail("the wrong attributes", rm_at[site]);
        if (site == RM_ADD ? w.r[3] != 0x4321u : (site != RM_INFO && w.r[3] != code))
            rm_fail("r3 must be as the replaced instruction leaves it", rm_at[site]);
        if (site == RM_INFO && rm_get(&w, RM_SP + 64u, 2) != (code & 0xFFFFu))
            rm_fail("the result must be stored", rm_at[site]);
        if (site == RM_REMOVE && rm_get(&w, RM_SP + 56u, 4) != code)
            rm_fail("the result must be stored", rm_at[site]);
    }
}

static void rm_entry(rm_world *w, unsigned k, unsigned next, uint16_t attrs, uint32_t committed, int removed,
                     int added)
{
    uint32_t e = RM_ENT(k);

    rm_set(w, e + 6u, attrs, 2);
    rm_set(w, e + 20u, committed, 4);
    rm_set(w, e + 29u, (uint32_t)removed, 1);
    rm_set(w, e + 30u, (uint32_t)added, 1);
    rm_set(w, e + 32u, next, 4);
}

/* two types: written (clean), changed only, removed, added; then written but changed again */
static void rm_directory(rm_world *w)
{
    rm_set(w, RM_DIR + 4u, RM_TYPE1, 4);
    rm_set(w, RM_TYPE1 + 4u, RM_ENT(0), 4);
    rm_set(w, RM_TYPE1 + 12u, RM_TYPE2, 4);
    rm_set(w, RM_TYPE2 + 4u, RM_ENT(4), 4);
    rm_entry(w, 0, RM_ENT(1), 0x20u, 0xAAAAu, 0, 0);
    rm_entry(w, 1, RM_ENT(2), 0x02u, 0, 0, 0);
    rm_entry(w, 2, RM_ENT(3), 0, 0xAAAAu, 1, 0);
    rm_entry(w, 3, 0, 0, 0xAAAAu, 0, 1);
    rm_entry(w, 4, 0, 0x22u, 0xAAAAu, 0, 0);
}

static void rm_flush_case(const ch_buf *f, unsigned site, uint8_t attrs, uint32_t word0, int empty)
{
    static rm_world w;
    const int ro = (attrs & 0x80u) != 0 || word0 == 100u;
    unsigned k;

    rm_reset(&w, attrs);
    rm_set(&w, RM_REC, word0, 4);
    if (!empty)
        rm_directory(&w);
    if (site == RM_CLOSE)
        rm_set(&w, RM_SP + 56u, RM_REC, 4);
    else
        w.r[3] = RM_REC;
    if (rm_exec(&w, f, rm_stub(f, site)) != RM_LR || w.r[1] != RM_SP || w.r[2] != RM_R2)
        rm_fail("the flush must return with r1 and r2 as before", rm_at[site]);
    for (k = 28; k <= 31u; k++)
        if (w.r[k] != 0xBAD00000u + k)
            rm_fail("a saved register was lost", k);
    if (site == RM_CLOSE && rm_get(&w, RM_SP + 20u, 4) != RM_R2)
        rm_fail("CloseResFile reloads r2 from 20(r1)", rm_at[site]);
    if (rm_attrs(&w) != attrs || w.n_update != (ro ? 0u : 1u) || w.n_written != ((ro || empty) ? 0u : 2u))
        rm_fail("the wrong calls", rm_at[site]);
    if (w.n_written == 2u && (w.written[0] != RM_ENT(0) || w.written[1] != RM_ENT(4)
                              || rm_get(&w, RM_ENT(0) + 6u, 2) != 0x20u || rm_get(&w, RM_ENT(4) + 6u, 2) != 0x22u))
        rm_fail("the wrong entries or entry attributes", rm_at[site]);
}

static void case_rsrcmap_rules(void)
{
    static rm_world w;
    static const unsigned flush_site[2] = { RM_CLOSE, RM_TERM };
    ch_buf f;
    unsigned k;

    rm_patch(&f, -1, -1, 1);
    rm_mark(&f, RM_CHANGED, 56u, 64u, 0x20u);
    rm_mark(&f, RM_ATTRS, 60u, 56u, 0x20u);
    rm_mark(&f, RM_INFO, 56u, 64u, 0x20u);
    rm_mark(&f, RM_ADD, 60u, 56u, 0x60u);
    rm_mark(&f, RM_REMOVE, 60u, 56u, 0x60u);

    rm_reset(&w, 0);
    w.r[4] = 0xE0u;
    if (rm_exec(&w, &f, rm_stub(&f, RM_SETATTR)) != 0x11478u || w.r[4] != 0x80u || w.lr != RM_LR)
        rm_fail("the container must not get 0x60", 0x11478u);
    for (k = 0; k < 2u; k++) {
        rm_reset(&w, 0xE0u);
        rm_set(&w, RM_SP + 88u, RM_REC, 4);
        w.r[3] = k ? 0xFFFFFFC2u : 0u; /* -62 */
        if (rm_exec(&w, &f, rm_stub(&f, RM_UPDATED)) != RM_LR || rm_attrs(&w) != (k ? 0xE0u : 0x80u)
            || rm_get(&w, RM_SP + 56u, 2) != (k ? 0xFFC2u : 0u))
            rm_fail("changed is cleared after a good update only", k);
    }
    rm_reset(&w, 0xE4u);
    rm_set(&w, RM_SP + 56u, RM_REC, 4);
    rm_set(&w, RM_SP + 88u, 0x4321u, 4);
    if (rm_exec(&w, &f, rm_stub(&f, RM_NEWFILE)) != RM_LR || rm_attrs(&w) != 0x84u || w.r[3] != 0x4321u)
        rm_fail("NewFile must mask what it loads", 0);

    /* changed: exactly as before */
    rm_reset(&w, 0x20u);
    rm_set(&w, RM_SP + 56u, RM_REC, 4);
    w.r[3] = 7;
    if (rm_exec(&w, &f, rm_stub(&f, RM_CLOSE)) != 0x11460u || w.r[3] != 7 || w.r[1] != RM_SP || w.lr != RM_LR
        || w.n_update != 0)
        rm_fail("CloseResFile of a changed file must call UpdateResFile", 0x11460u);
    rm_reset(&w, 0xA0u);
    w.r[3] = RM_REC;
    if (rm_exec(&w, &f, rm_stub(&f, RM_TERM)) != 0xA394u || w.r[3] != RM_REC || w.r[1] != RM_SP || w.lr != RM_LR)
        rm_fail("the end of a program must update a changed file", 0xA394u);

    for (k = 0; k < 2u; k++) {
        rm_flush_case(&f, flush_site[k], 0x00u, 3, 0);
        rm_flush_case(&f, flush_site[k], 0x40u, 3, 0);
        rm_flush_case(&f, flush_site[k], 0x00u, 3, 1);
        rm_flush_case(&f, flush_site[k], 0x80u, 3, 0);
        rm_flush_case(&f, flush_site[k], 0x00u, 100, 0);
    }
    g_hook_returned = 1;
}

static void case_rsrcmap_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("rsrcmap_real_ok", "/build/b12ops/MapF66_in.data", "/build/b12ops/MapF66_out.data", &b, &r))
        return;
    ch_stage4b_test_map_changed(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "rsrcmap_real_ok: not the bytes of the reference\n");
        exit(2);
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ resources_renamed_lookup (F-68)
 * The same synthetic library (and interpreter) with the seventeen words this operation replaces (the last lookup is the information pass's new ID). */
#define RN_NSITES 17u
static const uint32_t rn_at[RN_NSITES] = { 0x7858u, 0x7A80u, 0x78DCu, 0x4FBCu, 0x4CE0u, 0xA3FCu,
    0x50ECu, 0x5334u, 0x56C8u, 0x57FCu, 0x5934u, 0x5BD8u, 0x5F14u, 0x886Cu, 0x8CB4u, 0x8FC0u, 0x9020u };
static const uint32_t rn_old[RN_NSITES] = { 0x38C00024u, 0x38C00024u, 0x90CB000Cu, 0xB0A60004u,
    0x480040C1u, 0x60000000u, 0xA8A80004u, 0xA8A70004u, 0xA8A80004u, 0xA8A70004u, 0xA8A80004u, 0xA8A90004u,
    0xA8A60004u, 0xA8A60004u, 0xA8A90004u, 0xA8A60004u,
    0xA8A60004u };
enum { RN_SIZE, RN_DISPOSE, RN_INIT, RN_SETINFO, RN_MOVE, RN_ERR, RN_LOOK };
#define RN_SYN_OUT_SHA256 "b2bc061a5338b45053bf3c93a72696b1c55b0d6ae495507a3d00fabc7740c77d"
#define RN_TYPE_A 0x54455354u
#define RN_TYPE_B 0x54455854u

static void rn_fork(ch_buf *f, int bad_site)
{
    unsigned k;
    uint8_t *p;

    ch_buf_init(f);
    ch_buf_zero(f, RM_DATA_OFF + 0x40u);
    p = f->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, RM_CODE_LEN, RM_CODE_LEN, RM_CODE_LEN, RM_CODE_OFF, 0);
    ae_sechdr(p + 68, 0x40u, 0x40u, 0x40u, RM_DATA_OFF, 1);
    for (k = 0; k < RN_NSITES; k++)
        put32(p + RM_CODE_OFF + rn_at[k], rn_old[k] ^ (bad_site == (int)k ? 4u : 0u));
}

static void rn_patch_syn(ch_buf *f, int bad_site, int bad_hash, int runs)
{
    char in[65];
    int i;

    rn_fork(f, bad_site);
    ch_sha256_hex(f->p, f->len, in);
    for (i = 0; i < runs; i++)
        ch_stage4b_test_renamed_lookup(f, bad_hash == 0 ? NO_SHA : in, bad_hash == 1 ? NO_SHA : RN_SYN_OUT_SHA256);
    g_hook_returned = 1;
}

static void rn_run_patch(int bad_site, int bad_hash, int runs)
{
    ch_buf f;

    rn_patch_syn(&f, bad_site, bad_hash, runs);
}

static uint32_t rn_stub(const ch_buf *f, unsigned site)
{
    uint32_t i = ch_rd32(f->p + RM_CODE_OFF + rn_at[site]), d = i & 0x03FFFFFCu;

    if ((i >> 26) != 18u || (i & 3u) != 1u)
        rm_fail("the site is not a bl", rn_at[site]);
    return rn_at[site] + ((d & 0x02000000u) ? (d | 0xFC000000u) : d);
}

static void case_rsrcren_patch_ok(void)
{
    ch_buf f;
    unsigned k;

    rn_patch_syn(&f, -1, -1, 1);
    if (ch_rd32(f.p + 40 + 16) <= RM_CODE_LEN || ch_rd32(f.p + RM_CODE_OFF + rn_at[RN_SIZE]) != 0x38C0002Cu
        || ch_rd32(f.p + RM_CODE_OFF + rn_at[RN_DISPOSE]) != 0x38C0002Cu)
        rm_fail("the entry must be 44 bytes for both", rn_at[RN_SIZE]);
    for (k = RN_INIT; k < RN_NSITES; k++)
        if (rn_stub(&f, k) < RM_CODE_LEN || rn_stub(&f, k) >= ch_rd32(f.p + 40 + 16))
            rm_fail("a stub out of place", rn_at[k]);
}
static void case_rsrcren_twice(void) { rn_run_patch(-1, -1, 2); }
static void case_rsrcren_wrong_hash(void) { rn_run_patch(-1, 0, 1); }
static void case_rsrcren_wrong_result(void) { rn_run_patch(-1, 1, 1); }
static void case_rsrcren_wrong_size(void) { rn_run_patch(RN_SIZE, -1, 1); }
static void case_rsrcren_wrong_dispose(void) { rn_run_patch(RN_DISPOSE, -1, 1); }
static void case_rsrcren_wrong_init(void) { rn_run_patch(RN_INIT, -1, 1); }
static void case_rsrcren_wrong_setinfo(void) { rn_run_patch(RN_SETINFO, -1, 1); }
static void case_rsrcren_wrong_move(void) { rn_run_patch(RN_MOVE, -1, 1); }
static void case_rsrcren_wrong_err(void) { rn_run_patch(RN_ERR, -1, 1); }
static void case_rsrcren_wrong_first(void) { rn_run_patch(RN_LOOK, -1, 1); }
static void case_rsrcren_wrong_last(void) { rn_run_patch((int)RN_NSITES - 1, -1, 1); }

static void rn_reset(rm_world *w)
{
    rm_reset(w, 0x20u);
    rm_set(w, RM_DIR, 0xC0DEu, 4);
}

/* run a stub that is called and returns, with r1 and r2 as before */
static void rn_call(rm_world *w, const ch_buf *f, unsigned site)
{
    w->lr = RM_LR;
    if (rm_exec(w, f, rn_stub(f, site)) != RM_LR || w->r[1] != RM_SP || w->r[2] != RM_R2)
        rm_fail("a stub must return", rn_at[site]);
}

static void rn_set_info(rm_world *w, const ch_buf *f, uint16_t id)
{
    w->r[6] = RM_ENT(0);
    w->r[5] = (id & 0x8000u) ? (0xFFFF0000u | id) : id;
    rn_call(w, f, RN_SETINFO);
}

static void rn_check_entry(const rm_world *w, unsigned k, uint16_t id, uint16_t cid, uint8_t flag)
{
    uint32_t e = RM_ENT(k);

    if (rm_get(w, e + 4u, 2) != id || rm_get(w, e + 38u, 1) != flag || (flag && rm_get(w, e + 36u, 2) != cid))
        rm_fail("unexpected entry", k);
}

/* a resource of a directory: its type, the ID the program sees, the ID the container has, its flags, and the
 * byte its data is filled with (0 ends a list) */
typedef struct {
    uint8_t type; /* 0 = 'TEST', 1 = 'TEXT' */
    uint16_t id, cid;
    uint8_t renamed, removed, added, tag;
    uint16_t want;    /* the container's ID afterwards; 0 = some free ID from 16384 */
    uint8_t want_flag;
} rn_res;

#define RN_MAXRES 6u
static const uint32_t rn_types[2] = { RN_TYPE_A, RN_TYPE_B };

/* the directory and the container's records of `res`; rec_of[k] = record of resource k, or -1 */
static void rn_build(rm_world *w, const rn_res *res, int rec_of[RN_MAXRES])
{
    uint32_t head[2] = { 0, 0 };
    unsigned k, t;

    rn_reset(w);
    for (k = RN_MAXRES; k-- > 0;) {
        uint32_t e = RM_ENT(k);

        rec_of[k] = -1;
        if (!res[k].tag)
            continue;
        t = res[k].type;
        rm_set(w, e, rn_types[t], 4);
        rm_set(w, e + 4u, res[k].id, 2);
        rm_set(w, e + 29u, res[k].removed, 1);
        rm_set(w, e + 30u, res[k].added, 1);
        rm_set(w, e + 32u, head[t], 4);
        rm_set(w, e + 36u, res[k].cid, 2);
        rm_set(w, e + 38u, res[k].renamed, 1);
        head[t] = e;
    }
    for (k = 0; k < RN_MAXRES; k++)
        if (res[k].tag && !res[k].removed && !res[k].added) {
            rec_of[k] = (int)w->n_rec;
            w->rec[w->n_rec].type = rn_types[res[k].type];
            w->rec[w->n_rec].id = res[k].renamed ? res[k].cid : res[k].id;
            w->rec[w->n_rec].tag = res[k].tag;
            w->rec[w->n_rec].indexed = 1;
            w->n_rec++;
        }
    rm_set(w, RM_DIR + 4u, RM_TYPE1, 4);
    rm_set(w, RM_TYPE1 + 4u, head[0], 4);
    rm_set(w, RM_TYPE1 + 12u, RM_TYPE2, 4);
    rm_set(w, RM_TYPE2 + 4u, head[1], 4);
    w->r[3] = RM_DIR;
}

/* run the move; 0 = it went on to AddMarkedResourcesToContainer, else the error it ended the update with */
static uint32_t rn_move(rm_world *w, const ch_buf *f)
{
    uint32_t end;
    unsigned k;

    w->r[3] = RM_DIR;
    w->lr = RM_LR;
    end = rm_exec(w, f, rn_stub(f, RN_MOVE));
    if (w->r[1] != RM_SP || w->r[2] != RM_R2 || (end != 0x8DA0u && end != 0x4D04u)
        || (end == 0x8DA0u && (w->r[3] != RM_DIR || w->lr != RM_LR)))
        rm_fail("the move's exit", end);
    for (k = 25; k <= 31u; k++)
        if (w->r[k] != 0xBAD00000u + k)
            rm_fail("a saved register was lost", k);
    return end == 0x8DA0u ? 0u : w->r[3];
}

/* the move, then what the update does with its result: added entries get records, and every resource's data
 * must be in the tree under the expected ID, where the lookups find it */
static void rn_check(rm_world *w, const ch_buf *f, const rn_res *res, int rec_of[RN_MAXRES], uint32_t id_at)
{
    unsigned k;

    if (rn_move(w, f) != 0)
        rm_fail("the move failed", id_at);
    for (k = 0; k < RN_MAXRES; k++)
        if (res[k].tag && res[k].added && rec_of[k] < 0) { /* AddMarked: the program's ID */
            uint32_t type = rn_types[res[k].type];

            if (rm_record(w, type, (uint16_t)rm_get(w, RM_ENT(k) + 4u, 2)) >= 0)
                rm_fail("an added resource would be lost", id_at + k);
            rec_of[k] = (int)w->n_rec;
            w->rec[w->n_rec].type = type;
            w->rec[w->n_rec].id = res[k].id;
            w->rec[w->n_rec].tag = res[k].tag;
            w->rec[w->n_rec].indexed = 1;
            w->n_rec++;
        }
    for (k = 0; k < RN_MAXRES; k++) {
        uint32_t e = RM_ENT(k);
        uint16_t cid;
        int n;

        if (!res[k].tag || res[k].removed)
            continue;
        if (rm_get(w, e + 4u, 2) != res[k].id)
            rm_fail("the program's ID must stay", id_at + k);
        if (rm_get(w, e + 38u, 1) != res[k].want_flag)
            rm_fail("the renamed flag", id_at + k);
        w->r[6] = e;
        rn_call(w, f, RN_LOOK + 10u); /* the information pass's ID */
        cid = (uint16_t)w->r[5];
        n = rec_of[k];
        if (res[k].want ? cid != res[k].want : (cid < 0x4000u || cid > 0x7FFEu))
            rm_fail("the container's ID", id_at + k);
        if (!w->rec[n].indexed || w->rec[n].id != cid || w->rec[n].tag != res[k].tag
            || rm_record(w, rn_types[res[k].type], cid) != n)
            rm_fail("the data is not there under that ID", id_at + k);
    }
}

typedef struct { rn_res res[RN_MAXRES]; } rn_scene;

/* id, cid, renamed, removed, added, tag, want, want_flag */
static const rn_scene rn_scenes[] = {
    /* 0: two swap */
    { { { 0, 129, 128, 1, 0, 0, 0x11, 129, 0 }, { 0, 128, 129, 1, 0, 0, 0x22, 128, 0 } } },
    /* 1: onto an ID that stays: refused */
    { { { 0, 129, 128, 1, 0, 0, 0x11, 128, 1 }, { 0, 129, 0, 0, 0, 0, 0x22, 129, 0 } } },
    /* 2: a chain whose end stays: all refused */
    { { { 0, 129, 128, 1, 0, 0, 0x11, 128, 1 }, { 0, 130, 129, 1, 0, 0, 0x22, 129, 1 },
        { 0, 130, 0, 0, 0, 0, 0x33, 130, 0 } } },
    /* 3: a free chain */
    { { { 0, 129, 128, 1, 0, 0, 0x11, 129, 0 }, { 0, 130, 129, 1, 0, 0, 0x22, 130, 0 } } },
    /* 4: two want one ID: the first gets it */
    { { { 0, 200, 128, 1, 0, 0, 0x11, 200, 0 }, { 0, 200, 129, 1, 0, 0, 0x22, 129, 1 } } },
    /* 5: refused, and a new resource has the old ID: it waits at a free one */
    { { { 0, 129, 128, 1, 0, 0, 0x11, 0, 1 }, { 0, 129, 0, 0, 0, 0, 0x22, 129, 0 },
        { 0, 128, 0, 0, 0, 1, 0x33, 128, 0 } } },
    /* 6: a new resource has the new ID: refused */
    { { { 0, 129, 128, 1, 0, 0, 0x11, 128, 1 }, { 0, 129, 0, 0, 0, 1, 0x22, 129, 0 } } },
    /* 7: the old ID goes to a new resource after a rename that is possible */
    { { { 0, 230, 128, 1, 0, 0, 0x11, 230, 0 }, { 0, 128, 0, 0, 0, 1, 0x22, 128, 0 } } },
    /* 8: the target was removed; the same IDs of another type do not count; a removed renamed entry */
    { { { 0, 129, 128, 1, 0, 0, 0x11, 129, 0 }, { 0, 129, 0, 0, 1, 0, 0x22, 0, 0 },
        { 1, 129, 0, 0, 0, 0, 0x33, 129, 0 }, { 1, 300, 200, 1, 1, 0, 0x44, 0, 0 },
        { 1, 601, 500, 1, 0, 0, 0x55, 601, 0 } } },
    /* 9: a swap with a third resource refused onto one of them */
    { { { 0, 129, 128, 1, 0, 0, 0x11, 129, 0 }, { 0, 128, 129, 1, 0, 0, 0x22, 128, 0 },
        { 0, 128, 130, 1, 0, 0, 0x33, 130, 1 } } },
    /* 10: refused onto the old ID of a refused one */
    { { { 0, 129, 130, 1, 0, 0, 0x11, 130, 1 }, { 0, 200, 129, 1, 0, 0, 0x22, 129, 1 },
        { 0, 200, 0, 0, 0, 0, 0x33, 200, 0 } } },
};

static void case_rsrcren_rules(void)
{
    static rm_world w;
    static const uint32_t look_site[4] = { RN_LOOK + 6u, RN_LOOK + 1u, RN_LOOK + 0u, RN_LOOK + 5u };
    int rec_of[RN_MAXRES];
    rn_scene sc;
    ch_buf f;
    unsigned k, n, calls;

    rn_patch_syn(&f, -1, -1, 1);
    if (rn_stub(&f, RN_LOOK + 10u) != rn_stub(&f, RN_LOOK + 6u))
        rm_fail("the information pass's ID comes from the r6 lookup", rn_at[RN_LOOK + 10u]);

    rn_reset(&w); /* a new entry's fields are cleared */
    memset(w.mem + RM_ENT(0), 0xAA, 44);
    w.r[11] = RM_ENT(0);
    w.r[6] = 0;
    rn_call(&w, &f, RN_INIT);
    if (rm_get(&w, RM_ENT(0) + 12u, 4) != 0 || rm_get(&w, RM_ENT(0) + 36u, 4) != 0
        || rm_get(&w, RM_ENT(0) + 40u, 4) != 0)
        rm_fail("the new fields must be zero", 0);

    rn_reset(&w); /* SetInfo: the first ID is kept, and a rename back forgets it */
    rm_set(&w, RM_ENT(0) + 4u, 130, 2);
    rn_set_info(&w, &f, 130);
    rn_check_entry(&w, 0, 130, 0, 0);
    rn_set_info(&w, &f, 230);
    rn_check_entry(&w, 0, 230, 130, 1);
    rn_set_info(&w, &f, 0xFFF0u);
    rn_check_entry(&w, 0, 0xFFF0u, 130, 1);
    rn_set_info(&w, &f, 130);
    rn_check_entry(&w, 0, 130, 130, 0);
    rm_set(&w, RM_ENT(0) + 30u, 1, 1); /* added: the container does not have it */
    rn_set_info(&w, &f, 230);
    rn_check_entry(&w, 0, 230, 0, 0);

    for (k = 0; k < 4u; k++) { /* the lookups, one for each register r6..r9 */
        rn_reset(&w);
        rm_set(&w, RM_ENT(0) + 4u, 0xFF00u, 2);
        rm_set(&w, RM_ENT(0) + 36u, 130, 2);
        w.r[6 + k] = RM_ENT(0);
        rn_call(&w, &f, look_site[k]);
        if (w.r[5] != 0xFFFFFF00u)
            rm_fail("an unrenamed entry is looked up by its ID", k);
        rm_set(&w, RM_ENT(0) + 38u, 1, 1);
        w.r[6 + k] = RM_ENT(0);
        rn_call(&w, &f, look_site[k]);
        if (w.r[5] != 130u)
            rm_fail("a renamed entry is looked up by the container's ID", k);
    }

    for (k = 0; k < 2u; k++) {
        rn_reset(&w);
        w.r[3] = k ? 0xFFFFFF3Au : 0u;
        rn_call(&w, &f, RN_ERR);
        if (rm_get(&w, RM_SP + 56u, 2) != (k ? 0xFF3Au : 0u))
            rm_fail("RsrcFile_Update's result", k);
    }

    for (n = 0; n < sizeof rn_scenes / sizeof rn_scenes[0]; n++) {
        sc = rn_scenes[n];
        rn_build(&w, sc.res, rec_of);
        rn_check(&w, &f, sc.res, rec_of, 0x100u * n);
        /* a second update with nothing new changes nothing */
        rn_check(&w, &f, sc.res, rec_of, 0x100u * n + 0x80u);
    }

    for (n = 1; n <= 5u; n += 4u) { /* the holder goes: the next update saves the refused rename */
        sc = rn_scenes[n];
        rn_build(&w, sc.res, rec_of);
        rn_check(&w, &f, sc.res, rec_of, 0x1000u);
        rm_set(&w, RM_ENT(1) + 29u, 1, 1);
        w.rec[rec_of[1]].indexed = 0; /* RemoveMarked */
        sc.res[1].removed = 1;
        sc.res[0].want = 129;
        sc.res[0].want_flag = 0;
        rn_check(&w, &f, sc.res, rec_of, 0x1100u);
    }

    for (n = 0; n < sizeof rn_scenes / sizeof rn_scenes[0]; n++) { /* each step may fail: nothing moves */
        rn_build(&w, rn_scenes[n].res, rec_of);
        if (rn_move(&w, &f) != 0)
            rm_fail("the move failed", n);
        calls = w.n_setinfo;
        for (k = 1; k <= calls; k++) {
            unsigned m;

            rn_build(&w, rn_scenes[n].res, rec_of);
            w.fail_setinfo = k;
            if (rn_move(&w, &f) != 0xFFFFFF3Au)
                rm_fail("a failed step must end the update with its error", 0x100u * n + k);
            for (m = 0; m < RN_MAXRES; m++) {
                const rn_res *x = &rn_scenes[n].res[m];
                int rec = rec_of[m];

                if (rec < 0)
                    continue;
                if (!w.rec[rec].indexed || w.rec[rec].id != (x->renamed ? x->cid : x->id)
                    || w.rec[rec].tag != x->tag || rm_get(&w, RM_ENT(m) + 4u, 2) != x->id
                    || rm_get(&w, RM_ENT(m) + 38u, 1) != x->renamed
                    || (x->renamed && rm_get(&w, RM_ENT(m) + 36u, 2) != x->cid))
                    rm_fail("a failed update must leave every ID where it was", 0x100u * n + k);
            }
        }
    }
    g_hook_returned = 1;
}

static void case_rsrcren_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("rsrcren_real_ok", "/build/b12ops/RenameF68_in.data", "/build/b12ops/RenameF68_out.data",
                         &b, &r))
        return;
    ch_stage4b_test_renamed_lookup(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "rsrcren_real_ok: not the bytes of the reference\n");
        exit(2);
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ coreresources_tree_links (F-68)
 * The patch on a synthetic fork; the real TBinaryTree code, from the reference copy of D11E4's CoreResources
 * (never tracked), run by a small interpreter before and after it. */
#define TL_CODE_OFF 0x80u
#define TL_CODE_LEN 0x13600u
#define TL_NSITES 5u
#define TL_SYN_OUT_SHA256 "e4bab94d3409e9b73e78a3ae473256582bfa78fb7cf854af0c06d81bd32e8e86"
static const uint32_t tl_at[TL_NSITES] = { 0x12AA4u, 0x12B84u, 0x12C88u, 0x12C8Cu, 0x12C90u };
static const uint32_t tl_old[TL_NSITES] = { 0x480001E8u, 0x48000108u, 0x90610048u, 0x80610048u, 0x48000004u };

static void tl_patch_syn(int bad_site, int bad_hash, int runs)
{
    ch_buf f;
    char in[65];
    unsigned k;
    int i;

    ch_buf_init(&f);
    ch_buf_zero(&f, TL_CODE_OFF + TL_CODE_LEN);
    memcpy(f.p, "Joy!peffpwpc", 12);
    put16(f.p + 32, 1);
    put16(f.p + 34, 1);
    ae_sechdr(f.p + 40, TL_CODE_LEN, TL_CODE_LEN, TL_CODE_LEN, TL_CODE_OFF, 0);
    for (k = 0; k < TL_NSITES; k++)
        put32(f.p + TL_CODE_OFF + tl_at[k], tl_old[k] ^ (bad_site == (int)k ? 4u : 0u));
    ch_sha256_hex(f.p, f.len, in);
    for (i = 0; i < runs; i++)
        ch_stage4b_test_tree_links(&f, bad_hash == 0 ? NO_SHA : in, bad_hash == 1 ? NO_SHA : TL_SYN_OUT_SHA256);
    g_hook_returned = 1;
}
static void case_treelinks_patch_ok(void) { tl_patch_syn(-1, -1, 1); }
static void case_treelinks_twice(void) { tl_patch_syn(-1, -1, 2); }
static void case_treelinks_wrong_hash(void) { tl_patch_syn(-1, 0, 1); }
static void case_treelinks_wrong_result(void) { tl_patch_syn(-1, 1, 1); }
static void case_treelinks_wrong_first(void) { tl_patch_syn(0, -1, 1); }
static void case_treelinks_wrong_last(void) { tl_patch_syn(4, -1, 1); }

#define TL_TREE 0x100u
#define TL_NODE(k) (0x1000u + 0x20u * (k))
#define TL_VT_TREE 0x200u
#define TL_VT_NODE 0x300u
#define TL_LR 0x5A5A5A5Cu
#define TL_EQ 0xE0000001u   /* the virtual calls, answered here */
#define TL_LT 0xE0000002u
#define TL_FIND 0xE0000003u
enum { TL_DELETE = 0x129B0, TL_INSERT = 0x12CE8, TL_FINDFN = 0x12894, TL_GETFIRST = 0x12818,
       TL_GETNEXT = 0x126D4 };

typedef struct {
    const ch_buf *f;
    uint8_t mem[0x8000];
    uint32_t r[32];
    int stuck; /* the code ran past its step limit: a loop in the tree */
} tl_world;

static uint32_t tl_get(const tl_world *w, uint32_t at)
{
    if (at > sizeof w->mem - 4u) {
        fprintf(stderr, "tree links: bad load at 0x%x\n", (unsigned)at);
        exit(2);
    }
    return ch_rd32(w->mem + at);
}

static void tl_put(tl_world *w, uint32_t at, uint32_t v)
{
    if (at > sizeof w->mem - 4u) {
        fprintf(stderr, "tree links: bad store at 0x%x\n", (unsigned)at);
        exit(2);
    }
    ch_wr32(w->mem + at, v);
}

/* call the function at code+pc with two arguments; its r3 */
static uint32_t tl_call(tl_world *w, uint32_t pc, uint32_t a3, uint32_t a4)
{
    uint32_t *r = w->r, lr = TL_LR, code = ch_rd32(w->f->p + 40 + 20);
    uint8_t cr[8] = { 0 }; /* 8 = less, 4 = greater, 2 = equal */
    unsigned steps, k;

    r[1] = 0x7F00u;
    r[2] = 0x400u;
    r[3] = a3;
    r[4] = a4;
    for (steps = 0; steps < 20000u; steps++) {
        uint32_t i, op, d, a, b, xo, simm, next = pc + 4u;

        if (pc == TL_LR)
            return r[3];
        if (pc >= TL_CODE_LEN)
            break;
        i = ch_rd32(w->f->p + code + pc);
        op = i >> 26;
        d = (i >> 21) & 31u;
        a = (i >> 16) & 31u;
        b = (i >> 11) & 31u;
        xo = (i >> 1) & 0x3FFu;
        simm = (i & 0x8000u) ? (i | 0xFFFF0000u) : (i & 0xFFFFu);
        if (i == 0x7C0802A6u) {
            r[0] = lr;
        } else if (i == 0x7C0803A6u) {
            lr = r[0];
        } else if (i == 0x4E800020u) {
            next = lr;
        } else if (op == 14 || op == 12) { /* addi, addic */
            r[d] = ((a || op == 12) ? r[a] : 0u) + simm;
        } else if (op == 31 && xo == 10) { /* addc */
            r[d] = r[a] + r[b];
        } else if (op == 32) {
            r[d] = tl_get(w, r[a] + simm);
        } else if (op == 36) {
            tl_put(w, r[a] + simm, r[d]);
        } else if (op == 37) {
            tl_put(w, r[a] + simm, r[d]);
            r[a] += simm;
        } else if (op == 46 || op == 47) { /* lmw, stmw */
            for (k = d; k < 32u; k++) {
                uint32_t at = r[a] + simm + 4u * (k - d);

                if (op == 46)
                    r[k] = tl_get(w, at);
                else
                    tl_put(w, at, r[k]);
            }
        } else if (op == 10 || op == 11 || (op == 31 && (xo == 0 || xo == 32))) { /* the compares */
            uint32_t flip = (op == 11 || (op == 31 && xo == 0)) ? 0x80000000u : 0u;
            uint32_t x = r[a], y = op == 31 ? r[b] : (op == 11 ? simm : (i & 0xFFFFu));

            cr[d >> 2] = (uint8_t)(x == y ? 2u : ((x ^ flip) < (y ^ flip) ? 8u : 4u));
        } else if (op == 16 && (d & 0x14u) == 4u) { /* bc on a condition bit */
            int set = (cr[a >> 2] & (8u >> (a & 3u))) != 0;

            if (set == ((d & 8u) != 0))
                next = pc + (simm & ~3u);
        } else if (op == 18) {
            uint32_t disp = i & 0x03FFFFFCu, to = pc + ((disp & 0x02000000u) ? (disp | 0xFC000000u) : disp);

            if (!(i & 1u)) {
                next = to;
            } else if (to == 0x1E3Cu) { /* cross-fragment glue: r11 names the method */
                if (r[11] == TL_FIND) {
                    lr = pc + 4u;
                    next = TL_FINDFN;
                } else {
                    uint32_t x = tl_get(w, r[3] + 16u), y = tl_get(w, r[4] + 16u);

                    r[3] = r[11] == TL_EQ ? x == y : x < y;
                }
            } else {
                lr = pc + 4u;
                next = to;
            }
        } else {
            fprintf(stderr, "tree links: instruction 0x%08x at code+0x%x\n", (unsigned)i, (unsigned)pc);
            exit(2);
        }
        pc = next;
    }
    w->stuck = 1;
    return 0;
}

static void tl_reset(tl_world *w, const ch_buf *f)
{
    memset(w, 0, sizeof *w);
    w->f = f;
    tl_put(w, TL_TREE, TL_VT_TREE);
    tl_put(w, TL_VT_TREE + 32u, TL_FIND);
    tl_put(w, TL_VT_NODE + 8u, TL_EQ);
    tl_put(w, TL_VT_NODE + 16u, TL_LT);
}

static void tl_add(tl_world *w, unsigned n, int id)
{
    tl_put(w, TL_NODE(n), TL_VT_NODE);
    tl_put(w, TL_NODE(n) + 16u, (uint32_t)(id + 32768));
    tl_call(w, TL_INSERT, TL_TREE, TL_NODE(n));
}

static void tl_remove(tl_world *w, unsigned n)
{
    tl_call(w, TL_DELETE, TL_TREE, TL_NODE(n));
}

/* 1 if a walk gives exactly the `count` IDs of `want`, in order, and ends */
static int tl_walk(tl_world *w, const int *want, unsigned count)
{
    uint32_t node = tl_call(w, TL_GETFIRST, TL_TREE, 0);
    unsigned k;

    for (k = 0; k < count; k++) {
        if (w->stuck || node == 0 || tl_get(w, node + 16u) != (uint32_t)(want[k] + 32768))
            return 0;
        node = tl_call(w, TL_GETNEXT, TL_TREE, node);
    }
    return !w->stuck && node == 0;
}

/* a tree of `n` IDs, then ID `from` moved to `to` as SetResourceInfo does it; 1 = the walk is right */
static int tl_move(tl_world *w, const ch_buf *f, const int *ids, unsigned n, int from, int to)
{
    int want[16];
    unsigned k, m, at = 0;

    tl_reset(w, f);
    for (k = 0; k < n; k++) {
        tl_add(w, k, ids[k]);
        if (ids[k] == from)
            at = k;
    }
    for (k = 0; k < n; k++) { /* sorted insertion */
        int v = k == at ? to : ids[k];

        for (m = k; m > 0 && want[m - 1u] > v; m--)
            want[m] = want[m - 1u];
        want[m] = v;
    }
    tl_remove(w, at);
    tl_put(w, TL_NODE(at) + 16u, (uint32_t)(to + 32768));
    tl_call(w, TL_INSERT, TL_TREE, TL_NODE(at));
    return tl_walk(w, want, n);
}

/* the probe's steps: 128..132, add 200, remove 129, 130 to a free ID and then to 230 */
static int tl_probe(tl_world *w, const ch_buf *f)
{
    static const int want[5] = { 128, 131, 132, 200, 230 };
    unsigned k;

    tl_reset(w, f);
    for (k = 0; k < 5u; k++)
        tl_add(w, k, 128 + (int)k);
    tl_add(w, 5, 200);
    tl_remove(w, 1);
    for (k = 0; k < 2u; k++) {
        tl_remove(w, 2);
        tl_put(w, TL_NODE(2) + 16u, (uint32_t)((k ? 230 : 16384) + 32768));
        tl_call(w, TL_INSERT, TL_TREE, TL_NODE(2));
    }
    return tl_walk(w, want, 5);
}

static void case_treelinks_tree(void)
{
    /* the three shapes Delete knows: no right child; a right child without a left one; a successor deeper */
    static const int noright[5] = { 50, 30, 70, 20, 80 };
    static const int nearright[5] = { 50, 30, 70, 20, 80 };
    static const int deep[6] = { 50, 30, 70, 60, 80, 65 };
    static tl_world w;
    ch_buf in, ref;
    unsigned k, round;
    uint32_t seed = 1;

    if (!fbb20_read_pair("treelinks_tree", "/build/b12ops/TreeLinks_in.data", "/build/b12ops/TreeLinks_out.data",
                         &in, &ref))
        return;
    if (tl_probe(&w, &in)) {
        fprintf(stderr, "tree links: D11E4's own code must fail on the probe's steps\n");
        exit(2);
    }
    ch_stage4b_test_tree_links(&in, NULL, NULL);
    if (in.len != ref.len || memcmp(in.p, ref.p, in.len) != 0 || !tl_probe(&w, &in)
        || !tl_move(&w, &in, noright, 5, 30, 90) || !tl_move(&w, &in, nearright, 5, 50, 10)
        || !tl_move(&w, &in, deep, 6, 50, 90) || !tl_move(&w, &in, deep, 6, 50, 55)) {
        fprintf(stderr, "tree links: a walk is wrong after the patch\n");
        exit(2);
    }
    for (round = 0; round < 400u; round++) { /* random trees, random moves */
        int ids[12];
        unsigned n, m;

        seed = seed * 1103515245u + 12345u;
        n = 2u + (seed >> 16) % 11u;
        for (k = 0; k < n; k++) {
            int again = 1;

            while (again) {
                seed = seed * 1103515245u + 12345u;
                ids[k] = (int)((seed >> 16) % 1000u);
                for (again = 0, m = 0; m < k; m++)
                    again |= ids[m] == ids[k];
            }
        }
        seed = seed * 1103515245u + 12345u;
        if (!tl_move(&w, &in, ids, n, ids[(seed >> 16) % n], 2000 - (int)(round % 3u) * 1500)) {
            fprintf(stderr, "tree links: random tree %u is wrong\n", round);
            exit(2);
        }
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ enlarging a data fork (with F-66)
 * A synthetic volume: 64 allocation blocks of 512 bytes, bitmap in sector 3, one catalog record. The file has
 * blocks 10..11. */
typedef struct {
    ch_buf work, ct;
    ch_hfs v;
    ch_hfs_file ent;
} gd_world;

static void gd_reset(gd_world *w, uint16_t freebks)
{
    memset(w, 0, sizeof *w);
    ch_buf_init(&w->work);
    ch_buf_zero(&w->work, 4096);
    ch_buf_init(&w->ct);
    ch_buf_zero(&w->ct, 512);
    w->v.dr_vbm_st = 3;
    w->v.dr_nm_al_blks = 64;
    w->v.dr_al_blk_siz = 512;
    put16(w->work.p + 1024 + 16, 40); /* drAllocPtr */
    put16(w->work.p + 1024 + 34, freebks);
    w->work.p[1536 + 1] = 0x30u; /* blocks 10 and 11 */
    w->ent.data_off = 100;
    w->ent.d_py_len = 1024;
    w->ent.d_exts[0] = 10;
    w->ent.d_exts[1] = 2;
}

static int gd_bit(const gd_world *w, unsigned b) { return (w->work.p[1536 + b / 8] >> (7 - b % 8)) & 1; }

static void case_growfork_ok(void)
{
    gd_world w;

    gd_reset(&w, 50);
    ch_stage4b_test_grow_data_fork(&w.work, &w.v, &w.ent, 1024, &w.ct); /* fits */
    if (w.ent.d_py_len != 1024 || ch_rd16(w.work.p + 1024 + 34) != 50 || ch_rd32(w.ct.p + 130) != 0)
        rm_fail("a fork that fits must be left alone", 0);
    ch_stage4b_test_grow_data_fork(&w.work, &w.v, &w.ent, 1025, &w.ct); /* in place */
    if (w.ent.d_py_len != 1536 || w.ent.d_exts[1] != 3 || w.ent.d_exts[3] != 0 || !gd_bit(&w, 12) || gd_bit(&w, 13)
        || ch_rd16(w.work.p + 1024 + 34) != 49 || ch_rd32(w.ct.p + 130) != 1536 || ch_rd16(w.ct.p + 174) != 10
        || ch_rd16(w.ct.p + 176) != 3)
        rm_fail("the last extent must be extended", 1);
    w.work.p[1536 + 1] |= 0x04u; /* block 13 taken: a further extent */
    ch_stage4b_test_grow_data_fork(&w.work, &w.v, &w.ent, 2048, &w.ct);
    if (w.ent.d_py_len != 2048 || w.ent.d_exts[1] != 3 || w.ent.d_exts[2] != 40 || w.ent.d_exts[3] != 1
        || !gd_bit(&w, 40) || gd_bit(&w, 41) || ch_rd16(w.work.p + 1024 + 34) != 48 || ch_rd16(w.ct.p + 178) != 40
        || ch_rd16(w.ct.p + 180) != 1)
        rm_fail("a further extent must start at the allocation pointer", 2);
    g_hook_returned = 1;
}

static void case_growfork_no_room(void)
{
    gd_world w;

    gd_reset(&w, 1);
    ch_stage4b_test_grow_data_fork(&w.work, &w.v, &w.ent, 2048, &w.ct);
    g_hook_returned = 1;
}

static void case_growfork_no_extent(void)
{
    gd_world w;

    gd_reset(&w, 40);
    w.ent.d_exts[1] = 1;
    w.ent.d_exts[2] = 20;
    w.ent.d_exts[3] = 1;
    w.ent.d_exts[4] = 30;
    w.ent.d_exts[5] = 1;
    w.ent.d_py_len = 1536;
    w.work.p[1536 + 3] = 0x01u; /* block 31 taken */
    ch_stage4b_test_grow_data_fork(&w.work, &w.v, &w.ent, 2048, &w.ct);
    g_hook_returned = 1;
}

static void case_growfork_bad_layout(void)
{
    gd_world w;

    gd_reset(&w, 40);
    w.ent.d_py_len = 2048; /* the extents say two blocks */
    ch_stage4b_test_grow_data_fork(&w.work, &w.v, &w.ent, 4096, &w.ct);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ hfsfs_busy_unmount_mark (F-54)
 * A synthetic HFSFileSystem: the three words the operation replaces, and data words for its table. The code the
 * operation appends is then run word by word against a small volume, with stubs for the five calls. */
#define UM_CODE_OFF 0x80u
#define UM_CODE_LEN 0x2248Cu
#define UM_DATA_OFF (UM_CODE_OFF + UM_CODE_LEN + 4u)
#define UM_DATA_LEN 0x40u
#define UM_R2 0x100u
#define UM_SLOTS (UM_R2 + 0x3948u - 0x270u)
#define UM_SP 0x2000u
#define UM_VOL 0x2800u
#define UM_VCB 0x2900u
#define UM_LR 0x5A5A5A5Cu
#define UM_CONN 0x77u

enum { UM_GOOD, UM_BUSY, UM_PROC, UM_ASYNC };

static void um_fork(ch_buf *f, int fault)
{
    static const uint32_t at[3] = { 0xDAB8u, 0x1C48Cu, 0x1C5A0u };
    static const uint32_t word[3] = { 0x48000218u, 0x7C0802A6u, 0x7C0802A6u };
    unsigned k;
    uint8_t *p;

    ch_buf_init(f);
    ch_buf_zero(f, UM_DATA_OFF + UM_DATA_LEN);
    p = f->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, UM_CODE_LEN, UM_CODE_LEN, UM_CODE_LEN, UM_CODE_OFF, 0);
    ae_sechdr(p + 68, 0x3948u, UM_DATA_LEN, UM_DATA_LEN, UM_DATA_OFF, 1);
    for (k = 0; k < 3u; k++) {
        put32(p + UM_CODE_OFF + at[k], word[k]);
        if (fault == (int)k + 1)
            p[UM_CODE_OFF + at[k] + 3] ^= 0x04;
    }
}

/* the patched synthetic fork; its hash is that of the bytes the behaviour cases below run */
#define UM_SYN_OUT_SHA256 "4ddf57b0d54b6b7d134b6d71486d7d65e09295afee4855d2d841bc23724e3cf7"

static void um_patch(ch_buf *f, int fault, int bad_hash, int runs)
{
    char in[65];
    int i;

    um_fork(f, fault);
    ch_sha256_hex(f->p, f->len, in);
    for (i = 0; i < runs; i++)
        ch_stage4b_test_hfs_unmount_mark(f, bad_hash == 0 ? NO_SHA : in, bad_hash == 1 ? NO_SHA : UM_SYN_OUT_SHA256);
    g_hook_returned = 1;
}

static void um_run_patch(int fault, int bad_hash, int runs)
{
    ch_buf f;

    um_patch(&f, fault, bad_hash, runs);
}

static void case_hfsum_patch_ok(void) { um_run_patch(UM_GOOD, -1, 1); }
static void case_hfsum_twice(void) { um_run_patch(UM_GOOD, -1, 2); }
static void case_hfsum_wrong_hash(void) { um_run_patch(UM_GOOD, 0, 1); }
static void case_hfsum_wrong_result(void) { um_run_patch(UM_GOOD, 1, 1); }
static void case_hfsum_wrong_busy(void) { um_run_patch(UM_BUSY, -1, 1); }
static void case_hfsum_wrong_proc(void) { um_run_patch(UM_PROC, -1, 1); }
static void case_hfsum_wrong_async(void) { um_run_patch(UM_ASYNC, -1, 1); }

typedef struct {
    uint8_t mem[0x4000], disk[512];
    int err_cb, err_flush_cache, err_read, err_write, err_conn_flush; /* what the stubs answer */
    unsigned n_cb, n_flush_cache, n_read, n_write, n_conn_flush;
} um_world;

static void um_fail(const char *what, uint32_t at)
{
    fprintf(stderr, "unmount mark: %s at 0x%x\n", what, (unsigned)at);
    exit(2);
}

static uint32_t um_get(const um_world *w, uint32_t at)
{
    if (at > sizeof w->mem - 4u)
        um_fail("bad load", at);
    return ch_rd32(w->mem + at);
}

static void um_set(um_world *w, uint32_t at, uint32_t v)
{
    if (at > sizeof w->mem - 4u)
        um_fail("bad store", at);
    ch_wr32(w->mem + at, v);
}

/* Run from `pc` until the code leaves for one of D11E4's addresses; r[] as that code would find it. */
static uint32_t um_exec(um_world *w, const ch_buf *f, uint32_t pc, uint32_t *r, uint32_t *lr_io)
{
    uint32_t lr = *lr_io, ctr = 0;
    int eq = 0;
    unsigned steps, k;

    for (steps = 0;; steps++) {
        uint32_t i, op, rd, ra, rb, simm, uimm, next = pc + 4u;

        if (steps == 4000u)
            um_fail("no end", pc);

        if (pc == 0xDCD0u || pc == 0x1C490u || pc == 0x1C5A4u) {
            *lr_io = lr;
            return pc;
        }
        if (pc < UM_CODE_LEN || UM_CODE_OFF + pc + 4u > f->len) {
            /* the three replaced words are the only way in */
            if (pc != 0xDAB8u && pc != 0x1C48Cu && pc != 0x1C5A0u)
                um_fail("left the appended code", pc);
        }
        i = ch_rd32(f->p + UM_CODE_OFF + pc);
        op = i >> 26;
        rd = (i >> 21) & 31u;
        ra = (i >> 16) & 31u;
        rb = (i >> 11) & 31u;
        uimm = i & 0xFFFFu;
        simm = (i & 0x8000u) ? (i | 0xFFFF0000u) : uimm;
        if (i == 0x7C0802A6u) {
            r[0] = lr;
        } else if (i == 0x7C0803A6u) {
            lr = r[0];
        } else if (i == 0x7C0903A6u) {
            ctr = r[0];
        } else if (i == 0x4E800020u) {
            next = lr;
        } else if (op == 14) {
            r[rd] = (ra ? r[ra] : 0) + simm;
        } else if (op == 24) {
            r[ra] = r[rd] | uimm;
        } else if (op == 28) {
            r[ra] = r[rd] & uimm;
            eq = r[ra] == 0;
        } else if (op == 29) {
            r[ra] = r[rd] & (uimm << 16);
            eq = r[ra] == 0;
        } else if (op == 32) {
            r[rd] = um_get(w, r[ra] + simm);
        } else if (op == 36) {
            um_set(w, r[ra] + simm, r[rd]);
        } else if (op == 37) {
            um_set(w, r[ra] + simm, r[rd]);
            r[ra] += simm;
        } else if (op == 40) {
            r[rd] = um_get(w, r[ra] + simm) >> 16;
        } else if (op == 44) {
            uint32_t at = r[ra] + simm;
            um_set(w, at, (um_get(w, at) & 0xFFFFu) | (r[rd] << 16));
        } else if (i == 0x54A5083Cu) {
            r[5] <<= 1;
        } else if (i == 0x5400062Cu) {
            r[0] &= 0xFFFFFEFFu;
        } else if (op == 31 && ((i >> 1) & 0x3FFu) == 444) {
            r[ra] = r[rd] | r[rb];
        } else if (op == 11 && rd == 0) {
            eq = r[ra] == simm;
        } else if (op == 31 && rd == 0 && ((i >> 1) & 0x3FFu) == 32) {
            eq = r[ra] == r[rb];
        } else if (op == 16 && (i >> 16) == 0x4182u) {
            if (eq)
                next = pc + simm;
        } else if (op == 16 && (i >> 16) == 0x4082u) {
            if (!eq)
                next = pc + simm;
        } else if (op == 16 && (i >> 16) == 0x4200u) {
            if (--ctr != 0)
                next = pc + (simm & ~3u);
        } else if (op == 18) {
            uint32_t d = i & 0x03FFFFFCu, to = pc + ((d & 0x02000000u) ? (d | 0xFC000000u) : d), res = 0;

            if ((i & 1u) == 0) {
                next = to;
            } else if (to >= UM_CODE_LEN) {
                lr = pc + 4u;
                next = to;
            } else {
                if (to == 0x1E448u) {
                    w->n_cb++;
                    res = (uint32_t)w->err_cb;
                } else if (to == 0x1E79Cu) {
                    w->n_flush_cache++;
                    res = (uint32_t)w->err_flush_cache;
                } else if (to == 0xD4A4u) {
                    w->n_read++;
                    res = (uint32_t)w->err_read;
                    if (r[3] != UM_VOL || r[4] > sizeof w->mem - 512u)
                        um_fail("unexpected ReadMDBRaw arguments", pc);
                    if (res == 0)
                        memcpy(w->mem + r[4], w->disk, 512);
                } else if (to == 0x21BFCu) {
                    w->n_write++;
                    res = (uint32_t)w->err_write;
                    if (r[3] != UM_CONN || r[4] != 0 || r[5] != 1024u || r[6] != 512u || r[7] > sizeof w->mem - 512u)
                        um_fail("unexpected BSStoreConnWrite arguments", pc);
                    if (res == 0)
                        memcpy(w->disk, w->mem + r[7], 512);
                } else if (to == 0x220ACu) {
                    w->n_conn_flush++;
                    res = (uint32_t)w->err_conn_flush;
                    if (r[3] != UM_CONN)
                        um_fail("unexpected BSStoreConnFlush argument", pc);
                } else {
                    um_fail("unknown call", pc);
                }
                lr = pc + 4u;
                /* what a call may change; glue leaves the caller's r2 at 20(r1) */
                um_set(w, r[1] + 20u, r[2]);
                um_set(w, r[1] + 8u, 0xDEAD0008u);
                for (k = 3; k <= 12u; k++)
                    r[k] = 0xDEAD0000u + k;
                if (to == 0x21BFCu || to == 0x220ACu)
                    r[2] = 0xDEAD0002u;
                r[0] = 0xDEAD0000u;
                r[3] = res;
            }
        } else {
            um_fail("unknown instruction", pc);
        }
        pc = next;
    }
}

static void um_reset(um_world *w)
{
    memset(w, 0, sizeof *w);
    ch_wr32(w->mem + UM_VOL + 40, UM_VCB);
    ch_wr32(w->mem + UM_VOL + 104, 512);
    ch_wr32(w->mem + UM_VOL + 116, UM_CONN);
    put16(w->disk, 0x4244);
    put16(w->disk + 10, 0x0001);
}

static unsigned um_slots_holding(const um_world *w, uint32_t vol)
{
    unsigned k, n = 0;

    for (k = 0; k < 8u; k++)
        n += um_get(w, UM_SLOTS + 4u * k) == vol;
    return n;
}

/* VolumeUnmount's busy exit, with its frame as D11E4 leaves it */
static void um_busy_exit(um_world *w, const ch_buf *f, uint32_t flags, uint16_t atrb, uint32_t vol44)
{
    uint32_t r[32] = { 0 }, lr = UM_LR;

    r[1] = UM_SP;
    r[2] = UM_R2;
    um_set(w, UM_SP + 56, flags);
    um_set(w, UM_SP + 68, UM_VOL);
    um_set(w, UM_SP + 76, UM_VCB);
    um_set(w, UM_SP + 80, 0xF5000903u);
    put16(w->mem + UM_VCB + 142, atrb);
    um_set(w, UM_VOL + 44, vol44);
    if (um_exec(w, f, 0xDAB8u, r, &lr) != 0xDCD0u || r[1] != UM_SP || r[2] != UM_R2
        || um_get(w, UM_SP + 80) != 0xF5000903u || ch_rd16(w->mem + UM_VCB + 142) != atrb)
        um_fail("the busy exit must go on as before, vcb+142 untouched", 0xDAB8u);
}

/* one of the write procs, entered as the cache enters it */
static void um_write_proc(um_world *w, const ch_buf *f, uint32_t proc)
{
    uint32_t r[32] = { 0 }, lr = UM_LR, k;

    r[1] = UM_SP;
    r[2] = UM_R2;
    r[3] = UM_VOL;
    for (k = 4; k <= 6u; k++)
        r[k] = 0x1000u + k;
    if (um_exec(w, f, proc, r, &lr) != proc + 4u || r[0] != UM_LR || lr != UM_LR || r[1] != UM_SP || r[2] != UM_R2
        || r[3] != UM_VOL || r[4] != 0x1004u || r[5] != 0x1005u || r[6] != 0x1006u)
        um_fail("the write proc must go on with its arguments and return address", proc);
}

#define UM_ORDINARY 0x10000000u /* IsMaxwellVolume: no "No Copland Mount" marker */

static void um_no_mark(um_world *w, const ch_buf *f, uint32_t flags, uint16_t atrb, uint32_t vol44, unsigned rule)
{
    um_busy_exit(w, f, flags, atrb, vol44);
    if (ch_rd16(w->disk + 10) != 0x0001 || w->n_write != 0 || um_slots_holding(w, UM_VOL) != 0)
        um_fail("a mark that rule forbids", rule);
}

static void case_hfsum_rules(void)
{
    static um_world w;
    ch_buf f;
    unsigned k;

    um_patch(&f, UM_GOOD, -1, 1);

    /* an ordinary volume: flushed, then marked on the disk, past the cache, and remembered */
    um_reset(&w);
    um_busy_exit(&w, &f, UM_ORDINARY, 0, 0);
    if (ch_rd16(w.disk + 10) != 0x0101 || w.n_cb != 1 || w.n_flush_cache != 1 || w.n_write != 1
        || w.n_conn_flush != 1 || um_slots_holding(&w, UM_VOL) != 1)
        um_fail("an ordinary volume must be marked", 1);
    um_busy_exit(&w, &f, UM_ORDINARY, 0, 0); /* a second attempt takes the same data word */
    if (um_slots_holding(&w, UM_VOL) != 1)
        um_fail("one data word per volume", 2);

    um_reset(&w);
    um_no_mark(&w, &f, 0, 0, 0, 3);                /* "No Copland Mount" marker */
    um_no_mark(&w, &f, UM_ORDINARY, 0x8000, 0, 4); /* locked by software */
    um_no_mark(&w, &f, UM_ORDINARY, 0x0080, 0, 5); /* locked by hardware */
    um_no_mark(&w, &f, UM_ORDINARY, 0, 0x20000000u, 6); /* read-only */
    um_reset(&w);
    w.err_cb = -36;
    um_no_mark(&w, &f, UM_ORDINARY, 0, 0, 7);
    um_reset(&w);
    w.err_flush_cache = -36;
    um_no_mark(&w, &f, UM_ORDINARY, 0, 0, 8);
    um_reset(&w);
    w.err_read = -36;
    um_no_mark(&w, &f, UM_ORDINARY, 0, 0, 9);
    um_reset(&w);
    put16(w.disk, 0x4245);
    um_no_mark(&w, &f, UM_ORDINARY, 0, 0, 10);     /* not an MDB */
    um_reset(&w);
    for (k = 0; k < 8u; k++)
        um_set(&w, UM_SLOTS + 4u * k, 0x3000u + k);
    um_no_mark(&w, &f, UM_ORDINARY, 0, 0, 11);     /* no data word left */
    um_set(&w, UM_SLOTS + 28u, 0);
    um_busy_exit(&w, &f, UM_ORDINARY, 0, 0);       /* the last one is free */
    if (um_get(&w, UM_SLOTS + 28u) != UM_VOL || ch_rd16(w.disk + 10) != 0x0101)
        um_fail("the last data word must be usable", 12);

    for (k = 0; k < 2u; k++) {
        uint32_t proc = k == 0 ? 0x1C48Cu : 0x1C5A0u;

        um_reset(&w);
        um_write_proc(&w, &f, proc);               /* no mark: nothing is read or written */
        if (w.n_read != 0 || w.n_write != 0)
            um_fail("an unmarked volume must pass straight on", proc);
        um_busy_exit(&w, &f, UM_ORDINARY, 0, 0);
        w.err_read = -36;                          /* each failure keeps the volume remembered */
        um_write_proc(&w, &f, proc);
        w.err_read = 0;
        w.err_write = -36;
        um_write_proc(&w, &f, proc);
        if (ch_rd16(w.disk + 10) != 0x0101 || um_slots_holding(&w, UM_VOL) != 1)
            um_fail("a mark that could not be removed must stay remembered", proc);
        w.err_write = 0;
        w.err_conn_flush = -36;
        um_write_proc(&w, &f, proc);
        if (um_slots_holding(&w, UM_VOL) != 1)
            um_fail("not flushed is not removed", proc);
        put16(w.disk + 10, 0x0101);
        w.err_conn_flush = 0;
        um_write_proc(&w, &f, proc);
        if (ch_rd16(w.disk + 10) != 0x0001 || um_slots_holding(&w, UM_VOL) != 0)
            um_fail("the next write must take the mark off", proc);
        um_busy_exit(&w, &f, UM_ORDINARY, 0, 0);
        put16(w.disk + 10, 0x0001);                /* an MDB flush has removed it already */
        w.n_write = 0;
        um_write_proc(&w, &f, proc);
        if (w.n_write != 0 || um_slots_holding(&w, UM_VOL) != 0)
            um_fail("nothing to remove: forget the volume", proc);
    }
    g_hook_returned = 1;
}

static void case_hfsum_real_ok(void)
{
    ch_buf d, wd;

    if (!fbb20_read_pair("hfsum_real_ok", "/build/b12ops/HfsMark_in.data", "/build/b12ops/HfsMark_out.data", &d, &wd))
        return;
    ch_stage4b_test_hfs_unmount_mark(&d, NULL, NULL);
    if (d.len != wd.len || memcmp(d.p, wd.p, d.len) != 0) {
        fprintf(stderr, "hfsum_real_ok: not the bytes of the reference\n");
        exit(2);
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ hfsfs_gone_disk_unmount (B4 2.10)
 * A synthetic HFSFileSystem: the three words the operation replaces, and room for its data words. The code the
 * operation appends is then run word by word. marked = the write routine already begins with a branch (F-54). */
#define HG_CODE_OFF 0x80u
#define HG_CODE_LEN 0x2248Cu
#define HG_DATA_OFF (HG_CODE_OFF + HG_CODE_LEN + 4u)
#define HG_DATA_LEN 0x40u
#define HG_R2 0x100u
#define HG_SLOTS (HG_R2 + 0x3948u - 0x270u)
#define HG_SP 0x2000u
#define HG_LR 0x5A5A5A5Cu
#define HG_CONN 0x77u
#define HG_MARK_TARGET 0x1D48Cu
#define HG_GONE 0x6CF10002u

enum { HG_GOOD, HG_ASK, HG_EXIT, HG_PROC };

static void hg_fork(ch_buf *f, int marked, int fault)
{
    static const uint32_t at[3] = { 0xD920u, 0xDD24u, 0x1C48Cu };
    uint32_t word[3] = { 0x80810044u, 0x38210060u, 0x7C0802A6u };
    unsigned k;
    uint8_t *p;

    if (marked)
        word[2] = 0x48001000u; /* b 0x1D48C */
    ch_buf_init(f);
    ch_buf_zero(f, HG_DATA_OFF + HG_DATA_LEN);
    p = f->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, HG_CODE_LEN, HG_CODE_LEN, HG_CODE_LEN, HG_CODE_OFF, 0);
    ae_sechdr(p + 68, 0x3948u, HG_DATA_LEN, HG_DATA_LEN, HG_DATA_OFF, 1);
    for (k = 0; k < 3u; k++) {
        put32(p + HG_CODE_OFF + at[k], word[k]);
        if (fault == (int)k + 1)
            p[HG_CODE_OFF + at[k]] ^= 0x04;
    }
}

/* the patched synthetic forks; their hashes are those of the bytes the behaviour cases below run */
#define HG_SYN_OUT_SHA256 "891a370780ef217b567c2b5a98b282f20189f2e52d9e7f5c0f4a3261af8942b3"
#define HG_SYN_OUT_MARKED_SHA256 "3d3306907c6d3826ae106d4982191f61d0b3ed23e7377f2a7de43e86cd4b62ad"

static void hg_patch(ch_buf *f, int marked, int fault, int bad_hash, int runs)
{
    char in[65];
    int i;

    hg_fork(f, marked, fault);
    ch_sha256_hex(f->p, f->len, in);
    for (i = 0; i < runs; i++)
        ch_stage4b_test_hfs_gone_disk(f, bad_hash == 0 ? NO_SHA : in,
                                      bad_hash == 1 ? NO_SHA : marked ? HG_SYN_OUT_MARKED_SHA256 : HG_SYN_OUT_SHA256,
                                      marked);
    g_hook_returned = 1;
}

static void hg_run_patch(int marked, int fault, int bad_hash, int runs)
{
    ch_buf f;

    hg_patch(&f, marked, fault, bad_hash, runs);
    ch_buf_free(&f);
}

static void case_hfsgd_patch_ok(void) { hg_run_patch(0, HG_GOOD, -1, 1); }
static void case_hfsgd_marked_ok(void) { hg_run_patch(1, HG_GOOD, -1, 1); }
static void case_hfsgd_twice(void) { hg_run_patch(0, HG_GOOD, -1, 2); }
static void case_hfsgd_wrong_hash(void) { hg_run_patch(0, HG_GOOD, 0, 1); }
static void case_hfsgd_wrong_result(void) { hg_run_patch(0, HG_GOOD, 1, 1); }
static void case_hfsgd_wrong_ask(void) { hg_run_patch(0, HG_ASK, -1, 1); }
static void case_hfsgd_wrong_exit(void) { hg_run_patch(0, HG_EXIT, -1, 1); }
static void case_hfsgd_wrong_proc(void) { hg_run_patch(0, HG_PROC, -1, 1); }

typedef struct {
    uint8_t mem[0x5000];
    uint32_t answer; /* what BSStoreConnGetInfo returns */
    unsigned asked;
} hg_world;

static void hg_fail(const char *what, uint32_t at)
{
    fprintf(stderr, "gone disk: %s at 0x%x\n", what, (unsigned)at);
    exit(2);
}

static uint32_t hg_get(const hg_world *w, uint32_t at)
{
    if (at > sizeof w->mem - 4u)
        hg_fail("bad load", at);
    return ch_rd32(w->mem + at);
}

static void hg_set(hg_world *w, uint32_t at, uint32_t v)
{
    if (at > sizeof w->mem - 4u)
        hg_fail("bad store", at);
    ch_wr32(w->mem + at, v);
}

/* Run from `pc` until the code comes to `stop` or `stop2`; the caller checks which, and the registers. */
static uint32_t hg_exec(hg_world *w, const ch_buf *f, uint32_t pc, uint32_t stop, uint32_t stop2, uint32_t *r,
                        uint32_t *lr)
{
    uint32_t ctr = 0;
    int eq = 0;
    unsigned steps, k;

    for (steps = 0;; steps++) {
        uint32_t i, op, rd, ra, simm, next = pc + 4u;

        if (steps == 200u)
            hg_fail("no end", pc);
        if (pc == stop || pc == stop2)
            return pc;
        if (HG_CODE_OFF + pc + 4u > f->len)
            hg_fail("left the file", pc);
        i = ch_rd32(f->p + HG_CODE_OFF + pc);
        op = i >> 26;
        rd = (i >> 21) & 31u;
        ra = (i >> 16) & 31u;
        simm = (i & 0x8000u) ? (i | 0xFFFF0000u) : (i & 0xFFFFu);
        if (i == 0x7C0802A6u) {
            r[0] = *lr;
        } else if (i == 0x7C0903A6u) {
            ctr = r[0];
        } else if (i == 0x7D8903A6u) {
            ctr = r[12];
        } else if (i == 0x4E800020u) {
            next = *lr;
        } else if (i == 0x60000000u) {
            ;
        } else if (op == 14) {
            r[rd] = (ra ? r[ra] : 0) + simm;
        } else if (op == 15) {
            r[rd] = (ra ? r[ra] : 0) + (i << 16);
        } else if (op == 32) {
            r[rd] = hg_get(w, r[ra] + simm);
        } else if (op == 36) {
            hg_set(w, r[ra] + simm, r[rd]);
        } else if (op == 37) {
            hg_set(w, r[ra] + simm, r[rd]);
            r[ra] += simm;
        } else if (op == 11 && rd == 0) {
            eq = r[ra] == simm;
        } else if (op == 10 && rd == 0) {
            eq = r[ra] == (i & 0xFFFFu);
        } else if (op == 31 && rd == 0 && ((i >> 1) & 0x3FFu) == 32) {
            eq = r[ra] == r[(i >> 11) & 31u];
        } else if (op == 16 && (i >> 16) == 0x4182u) {
            if (eq)
                next = pc + simm;
        } else if (op == 16 && (i >> 16) == 0x4082u) {
            if (!eq)
                next = pc + simm;
        } else if (op == 16 && (i >> 16) == 0x4200u) {
            if (--ctr != 0)
                next = pc + (simm & ~3u);
        } else if (op == 18) {
            uint32_t d = i & 0x03FFFFFCu, to = pc + ((d & 0x02000000u) ? (d | 0xFC000000u) : d);

            if ((i & 1u) == 0) {
                next = to;
            } else {
                if (to != 0x221E4u)
                    hg_fail("unknown call", pc);
                w->asked++;
                if (r[3] != HG_CONN || r[4] < r[1] + 0x40u || r[4] + 0x208u > r[1] + 0x260u)
                    hg_fail("BSStoreConnGetInfo: connection or room for the answer", pc);
                memset(w->mem + r[4], 0xEE, 0x208);
                hg_set(w, r[1] + 20u, r[2]);
                hg_set(w, r[1] + 8u, 0xDEAD0008u);
                *lr = pc + 4u;
                for (k = 0; k <= 12u; k++)
                    if (k != 1u)
                        r[k] = 0xDEAD0000u + k;
                r[3] = w->answer;
            }
        } else {
            hg_fail("unknown instruction", pc);
        }
        pc = next;
    }
}

static unsigned hg_slots_holding(const hg_world *w, uint32_t vol)
{
    unsigned k, n = 0;

    for (k = 0; k < 4u; k++)
        n += hg_get(w, HG_SLOTS + 4u * k) == vol;
    return n;
}

/* VolumeUnmount's start: the volume at 68(r1), its connection at 72(r1) */
static void hg_ask(hg_world *w, const ch_buf *f, uint32_t vol, uint32_t answer)
{
    uint32_t r[32] = { 0 }, lr = HG_LR;
    unsigned asked = w->asked;

    r[1] = HG_SP;
    r[2] = HG_R2;
    hg_set(w, HG_SP + 68, vol);
    hg_set(w, HG_SP + 72, HG_CONN);
    w->answer = answer;
    hg_exec(w, f, 0xD920u, 0xD924u, 0xD924u, r, &lr);
    if (w->asked != asked + 1u || r[1] != HG_SP || r[2] != HG_R2 || r[4] != vol || hg_get(w, HG_SP + 68) != vol
        || hg_get(w, HG_SP + 72) != HG_CONN)
        hg_fail("VolumeUnmount must go on as before", 0xD920u);
}

static void hg_leave(hg_world *w, const ch_buf *f, uint32_t vol, uint32_t result)
{
    uint32_t r[32] = { 0 }, lr = HG_LR;

    r[1] = HG_SP;
    r[2] = HG_R2;
    r[3] = result;
    hg_set(w, HG_SP + 68, vol);
    hg_exec(w, f, 0xDD24u, 0xDD28u, 0xDD28u, r, &lr);
    if (r[1] != HG_SP + 96u || r[2] != HG_R2 || r[3] != result || lr != HG_LR)
        hg_fail("VolumeUnmount must return as before", 0xDD24u);
}

/* the write routine, entered as the cache enters it: 1 = answered 0 itself, 0 = went on */
static int hg_write(hg_world *w, const ch_buf *f, uint32_t vol, int marked)
{
    uint32_t r[32] = { 0 }, lr = HG_LR, k, on = marked ? HG_MARK_TARGET : 0x1C490u, got;

    r[1] = HG_SP;
    r[2] = HG_R2;
    for (k = 3; k <= 9u; k++)
        r[k] = 0x1000u + k;
    r[3] = vol;
    got = hg_exec(w, f, 0x1C48Cu, on, HG_LR, r, &lr);
    for (k = 4; k <= 9u; k++)
        if (r[k] != 0x1000u + k)
            hg_fail("the write routine's arguments must be kept", 0x1C48Cu);
    if (r[1] != HG_SP || r[2] != HG_R2 || lr != HG_LR)
        hg_fail("stack, TOC and return address must be kept", 0x1C48Cu);
    if (got == HG_LR) {
        if (r[3] != 0)
            hg_fail("a write for a gone disk must answer 0", 0x1C48Cu);
        return 1;
    }
    if (r[3] != vol || (!marked && r[0] != HG_LR))
        hg_fail("the write routine must go on as before", 0x1C48Cu);
    return 0;
}

static void hg_rules(int marked)
{
    static hg_world w;
    ch_buf f;
    uint32_t k, a = 0x2800u, b = 0x2900u;

    hg_patch(&f, marked, HG_GOOD, -1, 1);
    memset(&w, 0, sizeof w);

    hg_ask(&w, &f, a, 0);             /* the disk is there */
    hg_ask(&w, &f, a, 0x6CF10003u);   /* other errors are not "gone" */
    hg_ask(&w, &f, a, 0x2CF00001u);
    hg_ask(&w, &f, a, 0xFFFFFFCEu);
    if (hg_slots_holding(&w, 0) != 4u || hg_write(&w, &f, a, marked))
        hg_fail("a disk that is there must be written", 1);
    hg_ask(&w, &f, a, HG_GONE);
    if (hg_slots_holding(&w, a) != 1u || !hg_write(&w, &f, a, marked) || hg_write(&w, &f, b, marked))
        hg_fail("only the gone volume's writes are answered", 2);
    hg_leave(&w, &f, b, 0);           /* another volume's unmount */
    if (!hg_write(&w, &f, a, marked))
        hg_fail("another volume's exit must not forget this one", 3);
    hg_leave(&w, &f, a, 0xF5000903u); /* failed, e.g. busy: nothing stays behind */
    if (hg_slots_holding(&w, 0) != 4u || hg_write(&w, &f, a, marked))
        hg_fail("every exit forgets the volume", 4);
    for (k = 0; k < 200u; k++) {
        hg_ask(&w, &f, a + 4u * (k % 7u), HG_GONE);
        hg_leave(&w, &f, a + 4u * (k % 7u), k & 1u);
    }
    if (hg_slots_holding(&w, 0) != 4u)
        hg_fail("200 rounds must leave no word taken", 5);
    for (k = 0; k < 4u; k++)
        hg_ask(&w, &f, 0x3000u + 4u * k, HG_GONE);
    hg_ask(&w, &f, b, HG_GONE);       /* no word left: the volume stays as D11E4 leaves it */
    if (hg_slots_holding(&w, b) != 0 || hg_write(&w, &f, b, marked) || !hg_write(&w, &f, 0x300Cu, marked))
        hg_fail("four volumes at once", 6);
    ch_buf_free(&f);
    g_hook_returned = 1;
}

static void case_hfsgd_rules(void) { hg_rules(0); }
static void case_hfsgd_marked_rules(void) { hg_rules(1); }

/* the real file, where a copy of HFSFileSystem's data fork has been taken off a golden image; the hashes in the
 * operation check the bytes */
static void case_hfsgd_real_ok(void)
{
    char path[1024];
    uint8_t tmp[4096];
    ch_buf d;
    size_t n;
    FILE *in;

    snprintf(path, sizeof path, "%s/build/b12ops/HfsGone_in.data", GOLDENPATCH_SOURCE_ROOT);
    in = fopen(path, "rb");
    if (!in) {
        printf("SKIP hfsgd_real_ok: %s missing\n", path);
        g_skipped = 1;
        g_hook_returned = 1;
        return;
    }
    ch_buf_init(&d);
    while ((n = fread(tmp, 1, sizeof tmp, in)) > 0)
        ch_buf_put(&d, tmp, n);
    fclose(in);
    ch_stage4b_test_hfs_gone_disk(&d, NULL, NULL, 0);
    ch_buf_free(&d);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ fscommon_failed_read_releases and
 * hfsfs_gone_disk_close (B4 2.10). The appended code is run word by word on copies of D11E4's files (as the
 * operations before them leave them) where those are present; the operations' own hashes check the bytes. The
 * calls it makes are stubbed. */
#define GC_R2 0x100u
#define GC_SP 0x7000u
#define GC_PATH 0x6000u
#define GC_VOL 0x6100u
#define GC_CONN 0x77u
#define GC_GONE 0x6CF10002u
#define GC_IOERR 0xF5000024u

typedef struct {
    uint8_t mem[0x8000];
    uint32_t r[32], lr, ctr;
    int eq;
    const ch_buf *f;
    /* the device and what was done to it */
    uint32_t info_answer, write_error;
    unsigned asked, flushes, written, dropped, released, unlocked;
    int locked;                        /* FSCommon: the buffer's lock is held */
    uint32_t lock_at;
    uint32_t release_args[3];
} gc_world;

static void gc_fail(const char *what, uint32_t at)
{
    fprintf(stderr, "gone close: %s (0x%x)\n", what, (unsigned)at);
    exit(2);
}

static uint32_t gc_get(const gc_world *w, uint32_t at)
{
    if (at > sizeof w->mem - 4u)
        gc_fail("bad load", at);
    return ch_rd32(w->mem + at);
}

static void gc_set(gc_world *w, uint32_t at, uint32_t v)
{
    if (at > sizeof w->mem - 4u)
        gc_fail("bad store", at);
    ch_wr32(w->mem + at, v);
}

static void gc_call(gc_world *w, uint32_t target);

/* the unmount operation's four words, as its own code addresses them */
static uint32_t gc_slots(const gc_world *w)
{
    uint32_t code = ch_rd32(w->f->p + 40 + 20), at = 0xD920u;

    at += ch_rd32(w->f->p + code + at) & 0x03FFFFFCu;
    return GC_R2 + (ch_rd32(w->f->p + code + at + 36u) & 0xFFFFu);
}

/* Run from pc until a return to stop, or the code comes to stop. */
static void gc_run(gc_world *w, uint32_t pc, uint32_t stop)
{
    uint32_t code = ch_rd32(w->f->p + 40 + 20);
    uint32_t *r = w->r;
    unsigned steps;

    for (steps = 0; steps < 500u; steps++) {
        uint32_t i, op, rd, ra, simm, next = pc + 4u;

        if (pc == stop)
            return;
        if ((size_t)code + pc + 4u > w->f->len)
            gc_fail("left the file", pc);
        i = ch_rd32(w->f->p + code + pc);
        op = i >> 26;
        rd = (i >> 21) & 31u;
        ra = (i >> 16) & 31u;
        simm = (i & 0x8000u) ? (i | 0xFFFF0000u) : (i & 0xFFFFu);
        if (i == 0x7C0802A6u) {
            r[0] = w->lr;
        } else if (i == 0x7C0803A6u) {
            w->lr = r[0];
        } else if (i == 0x7C0903A6u) {
            w->ctr = r[0];
        } else if (i == 0x7D8903A6u) {
            w->ctr = r[12];
        } else if (i == 0x4E800020u) {
            next = w->lr;
        } else if (i == 0x60000000u) {
            ;
        } else if (op == 14) {
            r[rd] = (ra ? r[ra] : 0) + simm;
        } else if (op == 15) {
            r[rd] = (ra ? r[ra] : 0) + (i << 16);
        } else if (op == 32) {
            r[rd] = gc_get(w, r[ra] + simm);
        } else if (op == 34) {
            if (r[ra] + simm >= sizeof w->mem)
                gc_fail("bad byte load", pc);
            r[rd] = w->mem[r[ra] + simm];
        } else if (op == 36) {
            gc_set(w, r[ra] + simm, r[rd]);
        } else if (op == 37) {
            gc_set(w, r[ra] + simm, r[rd]);
            r[ra] += simm;
        } else if (op == 38) {
            if (r[ra] + simm >= sizeof w->mem)
                gc_fail("bad byte store", pc);
            w->mem[r[ra] + simm] = (uint8_t)r[rd];
        } else if (op == 11) {
            w->eq = r[ra] == simm;
        } else if (op == 10) {
            w->eq = r[ra] == (i & 0xFFFFu);
        } else if (op == 31 && (((i >> 1) & 0x3FFu) == 0 || ((i >> 1) & 0x3FFu) == 32)) {
            w->eq = r[ra] == r[(i >> 11) & 31u];
        } else if (op == 16) {
            uint32_t bo = rd, to = pc + (((i & 0xFFFCu) ^ 0x8000u) - 0x8000u);

            if (bo == 16u)
                next = --w->ctr != 0 ? to : next;
            else if (bo == 12u)
                next = w->eq ? to : next;
            else if (bo == 4u)
                next = !w->eq ? to : next;
            else
                gc_fail("unknown condition", pc);
        } else if (op == 18) {
            uint32_t to = pc + (((i & 0x03FFFFFCu) ^ 0x02000000u) - 0x02000000u);

            if ((i & 1u) && to < 0x22400u) { /* out of the appended code: D11E4's routines and glue */
                gc_call(w, to);
            } else {
                if (i & 1u)
                    w->lr = pc + 4u;
                next = to;
            }
        } else {
            gc_fail("unknown instruction", pc);
        }
        pc = next;
    }
    gc_fail("runs for ever", pc);
}

static void gc_call(gc_world *w, uint32_t target)
{
    unsigned k;

    if (target == 0x221E4u) {          /* BSStoreConnGetInfo(connection, answer) */
        if (w->r[3] != GC_CONN)
            gc_fail("the store of another volume asked", target);
        w->asked++;
        gc_set(w, w->r[1] + 20u, w->r[2]); /* the glue saves the TOC and leaves the other library's in r2 */
        w->r[2] = 0xDEADu;
        w->r[3] = w->info_answer;
    } else if (target == 0x1D5C8u) {   /* FlushPath(path) */
        uint32_t vol = gc_get(w, w->r[3] + 64u);
        int noted = 0;

        for (k = 0; k < 4u; k++)
            noted |= gc_get(w, gc_slots(w) + 4u * k) == vol;
        w->flushes++;
        if (noted) {
            w->dropped++;
            w->r[3] = 0;
        } else {
            w->written++;
            w->r[3] = w->write_error;
        }
    } else if (target == 0xF27Cu) {    /* DoBlockRelease(cache, buffer, flags) */
        w->released++;
        for (k = 0; k < 3u; k++)
            w->release_args[k] = w->r[3 + k];
        if (!w->locked)
            gc_fail("a block is released only while its lock is held", target);
        w->r[3] = 0;                   /* and, as D11E4's, comes back with the lock still held */
    } else if (target == 0x17944u) {   /* CacheReleaseLockedSection(buffer+100) */
        if (!w->locked || w->r[3] != w->lock_at)
            gc_fail("a lock is given up that is not held", target);
        w->locked = 0;
        w->unlocked++;
        w->r[3] = 0;
    } else {
        gc_fail("unexpected call", target);
    }
    w->r[0] = 0xDEADu;
    for (k = 4; k <= 12u; k++)
        w->r[k] = 0xDEAD0000u + k;
    w->ctr = 0xDEADu;
}

static int gc_load(const char *rel, ch_buf *d)
{
    char path[1024];
    uint8_t tmp[4096];
    size_t n;
    FILE *in;

    snprintf(path, sizeof path, "%s/build/b12ops/%s", GOLDENPATCH_SOURCE_ROOT, rel);
    in = fopen(path, "rb");
    if (!in) {
        printf("SKIP: %s missing\n", path);
        g_skipped = 1;
        g_hook_returned = 1;
        return 0;
    }
    ch_buf_init(d);
    while ((n = fread(tmp, 1, sizeof tmp, in)) > 0)
        ch_buf_put(d, tmp, n);
    fclose(in);
    return 1;
}

static void gc_refusal(int which, int wrong_hash)
{
    ch_buf f;
    char in[65];

    ch_buf_init(&f);
    ch_buf_zero(&f, 0x23000u);
    put32(f.p + 40 + 20, 0x80u);
    ch_sha256_hex(f.p, f.len, in);
    if (which == 0)
        ch_stage4b_test_fs_read_release(&f, wrong_hash ? NO_SHA : in, NO_SHA);
    else
        ch_stage4b_test_hfs_gone_close(&f, wrong_hash ? NO_SHA : in, NO_SHA, 0);
    ch_buf_free(&f);
    g_hook_returned = 1;
}

static void case_fsrr_wrong_hash(void) { gc_refusal(0, 1); }
static void case_fsrr_wrong_bytes(void) { gc_refusal(0, 0); }
static void case_hfsgc_wrong_hash(void) { gc_refusal(1, 1); }
static void case_hfsgc_wrong_bytes(void) { gc_refusal(1, 0); }

static void case_fsrr_real(void)
{
    static const uint32_t errors[4] = { GC_IOERR, 0x6CF10003u, 0xF500FFD8u /* eofErr */, 0xF5000401u };
    static gc_world w;
    ch_buf f;
    unsigned e;

    if (!gc_load("FsReadRel_in.data", &f))
        return;
    ch_stage4b_test_fs_read_release(&f, NULL, NULL);
    {
        /* the file's own convention: DoBlockRelease returns with the lock held, its callers give it up
         * (CacheBlkRelease, code+0xD2D8 then +0xD2FC; SatisfyRead's success path, +0xC990 then +0xC9B4) */
        uint32_t code = ch_rd32(f.p + 40 + 20);
        static const uint32_t pair[2][2] = { { 0xD2D8u, 0xD2FCu }, { 0xC990u, 0xC9B4u } };

        for (e = 0; e < 2u; e++)
            if (ch_rd32(f.p + code + pair[e][0]) != ch_ppc_branch(pair[e][0], 0xF27Cu, 1) ||
                ch_rd32(f.p + code + pair[e][1]) != ch_ppc_branch(pair[e][1], 0x17944u, 1))
                gc_fail("D11E4 no longer releases the lock after DoBlockRelease", pair[e][0]);
    }
    for (e = 0; e < 4u; e++) {
        /* GetBlkAndDoIO's way out after an error, at code+0xCDCC */
        memset(&w, 0, sizeof w);
        w.f = &f;
        w.r[1] = GC_SP;
        w.r[2] = GC_R2;
        gc_set(&w, GC_SP + 104u, errors[e]);
        gc_set(&w, GC_SP + 200u, 0x1111u);
        gc_set(&w, GC_SP + 108u, 0x2222u);
        w.mem[GC_SP + 68u] = 1;
        w.locked = 1;
        w.lock_at = 0x2222u + 100u;
        gc_run(&w, 0xCDCCu, 0xCE38u);  /* through the routine's way out, which gives the lock up */
        if (w.locked || w.unlocked != 1u)
            gc_fail("the buffer's lock must be given up, once", e);
        if (errors[e] == 0xF500FFD8u) {
            if (w.released != 0 || w.mem[GC_SP + 68u] != 1)
                gc_fail("eofErr: D11E4 has released, nothing more", e);
        } else if (w.released != 1 || w.release_args[0] != 0x1111u || w.release_args[1] != 0x2222u ||
                   w.release_args[2] != 4u || w.mem[GC_SP + 68u] != 1) {
            gc_fail("a failed read releases its block, once", e);
        }
        if (gc_get(&w, GC_SP + 104u) != errors[e] || w.r[1] != GC_SP)
            gc_fail("the error must stay", e);
        /* SatisfyRead's, at code+0xC944 (not reached for eofErr) */
        if (errors[e] == 0xF500FFD8u)
            continue;
        memset(&w, 0, sizeof w);
        w.f = &f;
        w.r[1] = GC_SP;
        w.r[2] = GC_R2;
        gc_set(&w, GC_SP + 132u, 0x3333u);
        gc_set(&w, GC_SP + 136u, 0x4444u);
        gc_set(&w, GC_SP + 140u, errors[e]);
        w.mem[GC_SP + 68u] = 1;
        w.locked = 1;
        w.lock_at = 0x4444u + 100u;
        gc_run(&w, 0xC944u, 0xC9FCu);
        if (w.locked || w.unlocked != 1u)
            gc_fail("a mapped read's lock must be given up, once", e);
        if (w.released != 1 || w.release_args[0] != 0x3333u || w.release_args[1] != 0x4444u ||
            w.release_args[2] != 4u || w.mem[GC_SP + 68u] != 1 || gc_get(&w, GC_SP + 140u) != errors[e])
            gc_fail("a failed mapped read releases its block and keeps its error", e);
    }
    ch_buf_free(&f);
    g_hook_returned = 1;
}

/* one close: the flush at its call site, then its way out with `later` as what the close would answer */
static uint32_t gc_close(gc_world *w, int mapped, uint32_t path, uint32_t later, uint32_t *flush_answer)
{
    uint32_t site = mapped ? 0xFA8u : 0x8598u, out = mapped ? 0x1314u : 0x88F8u;
    uint32_t cb_at = mapped ? 104u : 64u, frame = mapped ? 80u : 96u;
    unsigned k;

    for (k = 3; k <= 12u; k++)
        w->r[k] = 0;
    w->r[1] = GC_SP;
    w->r[2] = GC_R2;
    w->r[3] = path;
    w->lr = 0x5A5A5A5Cu;
    gc_set(w, GC_SP + cb_at, path);
    gc_run(w, site, site + 4u);
    if (w->r[1] != GC_SP || w->r[2] != GC_R2)
        gc_fail("stack and TOC must be kept", site);
    *flush_answer = w->r[3];
    if (*flush_answer == 0)
        w->r[3] = later;
    gc_run(w, out, out + 4u);
    if (w->r[1] != GC_SP + frame)
        gc_fail("the way out must pop the frame", out);
    return w->r[3];
}

static uint32_t gc_taken(const gc_world *w)
{
    uint32_t n = 0;
    unsigned k;

    for (k = 0; k < 4u; k++)
        n += gc_get(w, gc_slots(w) + 4u * k) != 0;
    return n;
}

static void gc_rules(int mapped, int marked)
{
    static const uint32_t there[4] = { 0, 0x6CF10003u, 0x2CF00001u, 0xFFFFFFCEu }; /* answers of a disk that is there */
    static gc_world w;
    ch_buf f;
    uint32_t got, flush;
    unsigned k;

    /* marked: with F-54 (hfsfs_busy_unmount_mark) applied first, then the unmount operation here */
    if (!gc_load(marked ? "HfsGoneMarked_in.data" : "HfsClose_in.data", &f))
        return;
    if (marked)
        ch_stage4b_test_hfs_gone_disk(&f, NULL, NULL, 1);
    ch_stage4b_test_hfs_gone_close(&f, NULL, NULL, marked);
    memset(&w, 0, sizeof w);
    w.f = &f;
    gc_set(&w, GC_PATH + 64u, GC_VOL);
    gc_set(&w, GC_VOL + 116u, GC_CONN);

    got = gc_close(&w, mapped, GC_PATH, 0, &flush);
    if (got != 0 || flush != 0 || w.asked != 0 || w.written != 1 || w.flushes != 1)
        gc_fail("a flush that works is all there is", 1);

    w.write_error = GC_IOERR;
    for (k = 0; k < 4u; k++) {
        w.asked = w.written = w.dropped = w.flushes = 0;
        w.info_answer = there[k];
        got = gc_close(&w, mapped, GC_PATH, 0, &flush);
        if (got != GC_IOERR || flush != GC_IOERR || w.flushes != 1 || w.written != 1 || w.dropped != 0 ||
            w.asked != 1 || gc_taken(&w) != 0)
            gc_fail("disk there and a write error: the close fails as before, nothing dropped", k);
    }

    w.info_answer = GC_GONE;
    w.asked = w.written = w.dropped = w.flushes = 0;
    got = gc_close(&w, mapped, GC_PATH, 0, &flush);
    if (flush != 0 || got != GC_IOERR || w.flushes != 2 || w.written != 1 || w.dropped != 1 || gc_taken(&w) != 0)
        gc_fail("gone: the close goes on, answers the error once, keeps no word", 2);
    got = gc_close(&w, mapped, GC_PATH, 0, &flush);
    if (got != GC_IOERR)
        gc_fail("the error again for a new close of a gone disk's changed file", 3);
    w.write_error = 0;
    got = gc_close(&w, mapped, GC_PATH, 0, &flush);
    if (got != 0)
        gc_fail("the first error is answered once only", 4);
    w.write_error = GC_IOERR;
    got = gc_close(&w, mapped, GC_PATH, 0xF5000402u, &flush);
    if (got != GC_IOERR)
        gc_fail("the first error wins over a later one", 5);
    for (k = 0; k < 200u; k++)
        (void)gc_close(&w, mapped, GC_PATH, 0, &flush);
    if (flush != 0 || gc_taken(&w) != 0)
        gc_fail("200 closes leave nothing taken", 6);
    for (k = 0; k < 4u; k++)
        gc_set(&w, gc_slots(&w) + 4u * k, 0x9000u + k);
    w.dropped = 0;
    got = gc_close(&w, mapped, GC_PATH, 0, &flush);
    if (got != GC_IOERR || flush != GC_IOERR || w.dropped != 0)
        gc_fail("no word free: as D11E4", 7);
    for (k = 0; k < 4u; k++)
        if (gc_get(&w, gc_slots(&w) + 4u * k) != 0x9000u + k)
            gc_fail("another volume's word must stay", 8);
    ch_buf_free(&f);
    g_hook_returned = 1;
}

static void case_hfsgc_stream(void) { gc_rules(0, 0); }
static void case_hfsgc_mapped(void) { gc_rules(1, 0); }
static void case_hfsgc_marked(void) { gc_rules(0, 1); }

/* ------------------------------------------------------------------ inputdevices_removed_ends_plugin (B4 2.10)
 * Refusals on made-up input, the real file where a copy is present, and the appended code run word by word with
 * stubs for the calls it makes. */
#define ID_SITES 7u
static const uint32_t id_at[ID_SITES] = { 0x634u, 0x86Cu, 0xFB4u, 0x1250u, 0x129Cu, 0x12ACu, 0xFB8u };
static const uint32_t id_word[ID_SITES] = { 0x38800168u, 0x806100ACu, 0x48001035u, 0x4BFFF7A9u, 0x480000CCu,
                                            0x8082FF80u, 0x80410014u };

/* a buffer with a code offset where the operation reads it and the six words; no PEF beyond that */
static void id_refusal(int wrong_site, int bad_hash)
{
    ch_buf f;
    char in[65];
    unsigned k;

    ch_buf_init(&f);
    ch_buf_zero(&f, 0x2000u);
    put32(f.p + 40 + 20, 0x80u);
    for (k = 0; k < ID_SITES; k++)
        put32(f.p + 0x80u + id_at[k], (int)k == wrong_site ? id_word[k] ^ 4u : id_word[k]);
    ch_sha256_hex(f.p, f.len, in);
    ch_stage4b_test_indev_removed(&f, bad_hash ? NO_SHA : in, NO_SHA);
    g_hook_returned = 1;
}

static void case_indev_wrong_hash(void) { id_refusal(-1, 1); }
static void case_indev_wrong_size(void) { id_refusal(0, 0); }
static void case_indev_wrong_keep(void) { id_refusal(1, 0); }
static void case_indev_wrong_find(void) { id_refusal(3, 0); }
static void case_indev_wrong_none(void) { id_refusal(4, 0); }
static void case_indev_wrong_gone(void) { id_refusal(5, 0); }
static void case_indev_wrong_call(void) { id_refusal(2, 0); }
static void case_indev_wrong_after(void) { id_refusal(6, 0); }

static void id_real(int runs)
{
    char path[1024];
    uint8_t tmp[4096];
    ch_buf d;
    size_t n;
    FILE *f;
    int i;

    snprintf(path, sizeof path, "%s/build/b12ops/InDev_in.data", GOLDENPATCH_SOURCE_ROOT);
    f = fopen(path, "rb");
    if (!f) {
        printf("SKIP indev real: %s missing\n", path);
        g_skipped = 1;
        g_hook_returned = 1;
        return;
    }
    ch_buf_init(&d);
    while ((n = fread(tmp, 1, sizeof tmp, f)) > 0)
        ch_buf_put(&d, tmp, n);
    fclose(f);
    for (i = 0; i < runs; i++)
        ch_stage4b_test_indev_removed(&d, NULL, NULL);
    ch_buf_free(&d);
    g_hook_returned = 1;
}

static void case_indev_real_ok(void) { id_real(1); }

static void case_indev_real_twice(void) { id_real(2); }

#define ID_BASE 0x1FFCu
#define ID_R2 0x3000u
#define ID_SLOT 0x200u /* RegistryEntryDelete's pointer, relative to r2 */
#define ID_SP 0x6000u  /* the frame of DoGetEvents and of the set-up */
#define ID_SP2 0x7000u /* the frame of a removal */
#define ID_SP3 0x5000u /* the frame of a second request */
#define ID_HEAD 0x3100u /* the variable that holds the first record */
#define ID_LR 0x5A5A5A5Cu
#define ID_LOCK 0x10C4u
#define ID_POOL 0x9001u
#define ID_DELETE_TV 0xDE1E7Eu
#define ID_TERM_TV 0x7E2Au
#define ID_GET_TV 0x6E7Eu
#define ID_REMOVED 0x80000000u

enum { ID_WLOCK = 1, ID_WUNLOCK, ID_RLOCK, ID_RUNLOCK, ID_INSERT, ID_TERMINATE, ID_EVENTS, ID_EVENTS_BACK,
       ID_UNLOAD, ID_DELETE, ID_DISPOSE };

typedef struct id_world id_world;
struct id_world {
    uint8_t mem[0x8000];
    int32_t unlock_answer;
    unsigned readers, writer;
    unsigned fail_stwcx;           /* this many stwcx. lose their reservation */
    uint32_t reserved;
    void (*during)(id_world *);    /* what happens while the plug-in waits for an event, once */
    unsigned n;
    struct { int what; uint32_t a, b; } call[64];
    uint32_t w[139], at[139], entry[5];
};

/* the word at a code address of the new routines, or -1 */
static int id_word_at(const id_world *w, uint32_t pc)
{
    int i;

    for (i = 0; i < 139; i++)
        if (w->at[i] == pc)
            return i;
    return -1;
}

static void id_fail(const char *what, uint32_t at)
{
    fprintf(stderr, "input device removal: %s at 0x%x\n", what, (unsigned)at);
    exit(2);
}

static uint32_t id_get(const id_world *w, uint32_t at)
{
    if (at > sizeof w->mem - 4u)
        id_fail("bad load", at);
    return ch_rd32(w->mem + at);
}

static void id_set(id_world *w, uint32_t at, uint32_t v)
{
    if (at > sizeof w->mem - 4u)
        id_fail("bad store", at);
    ch_wr32(w->mem + at, v);
}

static void id_call(id_world *w, int what, uint32_t a, uint32_t b)
{
    if (w->n >= 64u)
        id_fail("too many calls", (uint32_t)what);
    w->call[w->n].what = what;
    w->call[w->n].a = a;
    w->call[w->n].b = b;
    w->n++;
}

/* Run from `pc` until the code comes to `stop`. */
static void id_exec(id_world *w, uint32_t pc, uint32_t stop, uint32_t *r, uint32_t *lr)
{
    int eq = 0;
    unsigned steps, k;

    for (steps = 0; steps < 4000u; steps++) {
        uint32_t i, op, rd, ra, simm, next = pc + 4u;

        if (pc == stop)
            return;
        if (id_word_at(w, pc) < 0)
            id_fail("left the new code", pc);
        i = w->w[id_word_at(w, pc)];
        op = i >> 26;
        rd = (i >> 21) & 31u;
        ra = (i >> 16) & 31u;
        simm = (i & 0x8000u) ? (i | 0xFFFF0000u) : (i & 0xFFFFu);
        if (i == 0x7C0802A6u) {
            r[0] = *lr;
        } else if (i == 0x7C0803A6u) {
            *lr = r[0];
        } else if (i == 0x4E800020u) {
            next = *lr;
        } else if (i == 0x54C6103Au) {
            r[6] <<= 2;
        } else if (i == 0x7CC5302Eu) {
            r[6] = id_get(w, r[5] + r[6]);
        } else if (i == 0x7CAC2B78u) {
            r[12] = r[5];
        } else if (i == 0x7D805828u) {                 /* lwarx r12,0,r11 */
            r[12] = id_get(w, r[11]);
            w->reserved = r[11];
        } else if (i == 0x7C00592Du || i == 0x7D80592Du) { /* stwcx. rd,0,r11 */
            eq = w->reserved == r[11] && w->fail_stwcx == 0;
            if (w->fail_stwcx != 0)
                w->fail_stwcx--;
            if (eq)
                id_set(w, r[11], r[rd]);
            w->reserved = 0;
        } else if (op == 14) {
            r[rd] = (ra ? r[ra] : 0) + simm;
        } else if (op == 15) {
            r[rd] = (ra ? r[ra] : 0) + (simm << 16);
        } else if (op == 25) {
            r[ra] = r[rd] | ((i & 0xFFFFu) << 16);
        } else if (op == 32) {
            r[rd] = id_get(w, (ra ? r[ra] : 0) + simm);
        } else if (op == 36) {
            id_set(w, r[ra] + simm, r[rd]);
        } else if (op == 37) {
            id_set(w, r[ra] + simm, r[rd]);
            r[ra] += simm;
        } else if (op == 11 && rd == 0) {
            eq = r[ra] == simm;
        } else if (op == 16 && (i >> 16) == 0x4182u) {
            if (eq)
                next = pc + simm;
        } else if (op == 16 && ((i >> 16) == 0x4082u || (i >> 16) == 0x40A2u)) {
            if (!eq)
                next = pc + (simm & ~3u);
        } else if (op == 18) {
            uint32_t d = i & 0x03FFFFFCu, to = pc + ((d & 0x02000000u) ? (d | 0xFC000000u) : d), res = 0;

            if ((i & 1u) == 0) {
                next = to;
            } else if (id_word_at(w, to) >= 0) {
                *lr = pc + 4u;
                next = to;
            } else {
                if (to == 0x1F88u) {
                    if (w->writer || w->readers)
                        id_fail("the writer would wait for a request that waits for input", pc);
                    w->writer = 1;
                    id_call(w, ID_WLOCK, r[3], 0);
                } else if (to == 0x1FA0u) {
                    w->writer = 0;
                    id_call(w, ID_WUNLOCK, r[3], 0);
                    res = (uint32_t)w->unlock_answer;
                } else if (to == 0x1DD8u) {
                    if (w->writer)
                        id_fail("a reader while the writer holds the lock", pc);
                    w->readers++;
                    id_call(w, ID_RLOCK, r[3], 0);
                } else if (to == 0x1E50u) {
                    if (w->readers == 0)
                        id_fail("release of a lock that is not held", pc);
                    w->readers--;
                    id_call(w, ID_RUNLOCK, r[3], 0);
                } else if (to == 0x0000u) {            /* AddDeviceToDeviceList */
                    if (!w->writer)
                        id_fail("the record goes on the list without the write lock", pc);
                    id_call(w, ID_INSERT, r[3], id_get(w, r[3] + 360u));
                    id_set(w, r[3], id_get(w, ID_HEAD));
                    id_set(w, ID_HEAD, r[3]);
                } else if (to == 0x1EB0u) {
                    if (r[3] > sizeof w->mem - 16u || r[4] > sizeof w->mem - 16u)
                        id_fail("RegEntryRefIsEqual's arguments", pc);
                    res = memcmp(w->mem + r[3], w->mem + r[4], 16) == 0;
                } else if (to == 0x1FE8u) {
                    if (r[12] == ID_TERM_TV) {
                        id_call(w, ID_TERMINATE, 0, 0);
                    } else if (r[12] == ID_DELETE_TV) {
                        id_call(w, ID_DELETE, r[3], 0);
                    } else if (r[12] == ID_GET_TV) {
                        void (*during)(id_world *) = w->during;

                        if (w->readers || w->writer)
                            id_fail("the plug-in is called with the lock held", pc);
                        for (k = 4u; k < 8u; k++)
                            if (r[k] != 0xA000u + k)
                                id_fail("GetEvents' arguments", k);
                        id_call(w, ID_EVENTS, r[3], 0);
                        res = r[3] + 1u;
                        w->during = NULL;
                        if (during)
                            during(w);
                        id_call(w, ID_EVENTS_BACK, res - 1u, 0);
                    } else {
                        id_fail("call through an unknown pointer", pc);
                    }
                } else if (to == 0x1F58u) {
                    id_call(w, ID_UNLOAD, r[3], id_get(w, r[3]));
                } else if (to == 0x1FB8u) {
                    id_call(w, ID_DISPOSE, id_get(w, r[5]), r[4]);
                    if (r[3] != ID_POOL || r[5] != r[1] + 60u)
                        id_fail("MemDisposeFixed's arguments", pc);
                } else {
                    id_fail("unknown call", pc);
                }
                /* what a call may change; glue leaves the caller's r2 at 20(r1) */
                *lr = pc + 4u;
                id_set(w, r[1] + 20u, r[2]);
                id_set(w, r[1] + 8u, *lr);
                for (k = 24u; k < 56u; k += 4u)
                    id_set(w, r[1] + k, 0xDEAD0000u + k);
                for (k = 0; k <= 12u; k++)
                    if (k != 1u)
                        r[k] = 0xDEAD0000u + k;
                /* every import comes back with another TOC, until the code takes its own from 20(r1) again;
                 * AddDeviceToDeviceList is in the same fragment */
                r[2] = to == 0x0000u ? ID_R2 : 0xDEAD0002u;
                r[3] = res;
                eq = 0;
            }
        } else {
            id_fail("unknown instruction", pc);
        }
        pc = next;
    }
    id_fail("no end", pc);
}

static void id_reset(id_world *w)
{
    memset(w, 0, sizeof *w);
    ch_stage4b_test_indev_code(ID_BASE, ID_SLOT, w->w, w->at, w->entry);
    id_set(w, ID_R2 - 36u, ID_LOCK);
    id_set(w, ID_R2 - 68u, ID_HEAD);
    id_set(w, ID_R2 - 128u, 0x3600u);
    id_set(w, 0x3600u, ID_POOL);
    id_set(w, ID_R2 + ID_SLOT, ID_DELETE_TV);
}

/* a record of 368 bytes: next, the node it was set up for, a Terminate and a connection */
static void id_record(id_world *w, uint32_t rec, uint32_t next, uint32_t node, uint32_t term, uint32_t conn)
{
    unsigned k;

    id_set(w, rec, next);
    for (k = 0; k < 4u; k++)
        id_set(w, rec + 304u + 4u * k, node + k);
    id_set(w, rec + 344u, term);
    id_set(w, rec + 360u, conn);
    id_set(w, rec + 364u, 0);
}

/* the set-up, from where the record is complete until it is on the list */
static void id_add(id_world *w, uint32_t sp, uint32_t rec, uint32_t chosen)
{
    uint32_t r[32] = { 0 }, lr = ID_LR;

    r[1] = sp;
    r[2] = ID_R2;
    id_set(w, sp + 172u, rec);
    id_set(w, sp + 80u, 0x3500u);
    id_set(w, sp + 168u, chosen);
    id_set(w, 0x3500u, 0xC0u);
    id_set(w, 0x3504u, 0xC1u);
    id_set(w, 0x3508u, 0xC2u);
    id_exec(w, w->entry[0], 0x874u, r, &lr);
    if (r[1] != sp || r[2] != ID_R2)
        id_fail("the set-up must keep stack and TOC", rec);
    if (w->writer)
        id_fail("the set-up must release the lock", rec);
}

/* The instruction of DoGetEvents after its call of the plug-in, run on the caller's registers: D11E4's
 * "lwz r2,20(r1)" or a nop. DoGetEvents' own frame holds no TOC there once the call is made from another frame. */
static void id_after_call(const id_world *w, uint32_t word, uint32_t *r)
{
    if (word == 0x80410014u)
        r[2] = id_get(w, r[1] + 20u);
    else if (word != 0x60000000u)
        id_fail("unknown instruction after the call of the plug-in", word);
    if (r[2] != ID_R2)
        id_fail("DoGetEvents goes on without the server's TOC", r[2]);
}

/* DoGetEvents as the accept task runs it: under the read lock, with the record found */
static void id_events(id_world *w, uint32_t sp, uint32_t rec, uint32_t arg)
{
    uint32_t r[32] = { 0 }, lr = ID_LR, k, held = w->readers;

    w->readers++; /* InputDevicesAcceptProc's BeginReadLockedSection */
    r[1] = sp;
    r[2] = ID_R2;
    r[3] = arg;
    for (k = 4u; k < 8u; k++)
        r[k] = 0xA000u + k;
    r[12] = ID_GET_TV;
    id_set(w, sp + 56u, rec);
    id_set(w, sp + 20u, 0); /* what the live fault had there */
    id_exec(w, w->entry[4], ID_LR, r, &lr);
    id_after_call(w, ch_stage4b_test_indev_after_call(), r);
    if (r[1] != sp || r[2] != ID_R2 || lr != ID_LR || r[3] != arg + 1u)
        id_fail("the call must keep stack, TOC and return address and hand the result back", rec);
    if (w->readers != held + 1u)
        id_fail("the call must come back with the read lock", rec);
    w->readers--; /* InputDevicesAcceptProc's EndReadLockedSection */
}

/* the removal's lookup, entered by the bl that stood for FindDeviceByRegEntryRef */
static uint32_t id_find(id_world *w, uint32_t node, uint32_t *out)
{
    uint32_t r[32] = { 0 }, lr = ID_LR, k;

    for (k = 0; k < 4u; k++)
        id_set(w, 0x3300u + 4u * k, node + k);
    id_set(w, 0x3400u, 0x12345678u);
    r[1] = ID_SP2;
    r[2] = ID_R2;
    r[3] = 0x3300u;
    r[4] = 0x3400u;
    id_exec(w, w->entry[1], ID_LR, r, &lr);
    if (r[1] != ID_SP2 || r[2] != ID_R2 || lr != ID_LR)
        id_fail("the lookup must keep stack, TOC and return address", w->entry[1]);
    *out = id_get(w, 0x3400u);
    return r[3];
}

/* one of the two ways out of the removal, up to D11E4's epilogue at +0x1368 (it answers 56(r1)). The write lock is
 * taken and the record unlinked by D11E4's own code before. */
static uint32_t id_way_out(id_world *w, uint32_t entry, uint32_t rec, uint32_t find_answer)
{
    uint32_t r[32] = { 0 }, lr = ID_LR;

    if (w->writer || w->readers)
        id_fail("the removal would wait for a request that waits for input", rec);
    w->writer = 1;
    r[1] = ID_SP2;
    r[2] = ID_R2;
    id_set(w, ID_SP2 + 56u, find_answer);
    id_set(w, ID_SP2 + 60u, rec);
    id_exec(w, entry, 0x1368u, r, &lr);
    if (r[1] != ID_SP2 || r[2] != ID_R2 || w->writer)
        id_fail("the removal must keep stack and TOC and release the lock", entry);
    return id_get(w, ID_SP2 + 56u);
}

/* the calls that matter, in order, without the locks */
static void id_expect(const id_world *w, const int *what, unsigned count, uint32_t rec, const char *name)
{
    unsigned i, k = 0;

    for (i = 0; i < w->n; i++) {
        int c = w->call[i].what;

        if (c == ID_WLOCK || c == ID_WUNLOCK || c == ID_RLOCK || c == ID_RUNLOCK)
            continue;
        if (k >= count || c != what[k])
            id_fail(name, i);
        if ((c == ID_UNLOAD && w->call[i].a != rec + 360u) || (c == ID_DELETE && w->call[i].a != rec + 4u)
            || (c == ID_DISPOSE && (w->call[i].a != rec || w->call[i].b != 368u)))
            id_fail("the way out of the wrong record", rec);
        k++;
    }
    if (k != count)
        id_fail(name, 1000u + k);
}

#define ID_A 0x4000u
#define ID_B 0x4200u
#define ID_C 0x4400u

static void id_during_remove_a(id_world *w)
{
    (void)id_way_out(w, w->entry[3], ID_A, 0);
    if ((id_get(w, ID_A + 364u) & ID_REMOVED) == 0 || id_get(w, ID_A + 364u) == ID_REMOVED)
        id_fail("a call in the plug-in, and removed", id_get(w, ID_A + 364u));
}

static void id_during_second_request(id_world *w)
{
    w->during = id_during_remove_a;
    id_events(w, ID_SP3, ID_A, 0x222u);
    /* the inner call came back first: the outer one is still in the plug-in */
    if (id_get(w, ID_A + 364u) != (ID_REMOVED | 1u))
        id_fail("one of two calls has come back", id_get(w, ID_A + 364u));
}

static void id_during_add(id_world *w) { id_add(w, ID_SP3, ID_C, 2u); }

static void case_indev_code(void)
{
    static id_world w;
    static const int full[4] = { ID_TERMINATE, ID_UNLOAD, ID_DELETE, ID_DISPOSE };
    uint32_t out, k;

    /* set-up: the chosen plug-in's connection is in the record before it goes on the list, under the write lock */
    for (k = 0; k < 3u; k++) {
        id_reset(&w);
        id_add(&w, ID_SP, ID_A, k);
        if (id_get(&w, ID_HEAD) != ID_A || id_get(&w, ID_A + 360u) != 0xC0u + k || w.n != 3
            || w.call[0].what != ID_WLOCK || w.call[0].a != ID_LOCK || w.call[1].what != ID_INSERT
            || w.call[1].b != 0xC0u + k || w.call[2].what != ID_WUNLOCK)
            id_fail("set-up: lock, connection, list, unlock", k);
    }
    /* two devices added at once: each goes on under the lock, both are on the list */
    id_add(&w, ID_SP3, ID_B, 0);
    if (id_get(&w, ID_HEAD) != ID_B || id_get(&w, ID_B) != ID_A)
        id_fail("two devices", 1);
    /* added while a request waits for an event of another device: no wait */
    id_record(&w, ID_A, 0, 0x100u, ID_TERM_TV, 0xC1u);
    id_set(&w, ID_HEAD, ID_A);
    w.n = 0;
    w.during = id_during_add;
    id_events(&w, ID_SP, ID_A, 0x111u);
    if (id_get(&w, ID_HEAD) != ID_C || id_get(&w, ID_C) != ID_A || id_get(&w, ID_A + 364u) != 0)
        id_fail("added without any input", 2);

    /* lookup by the node the record was set up for */
    id_reset(&w);
    if (id_find(&w, 0x100u, &out) != 0xFFFFFFCEu || out != 0x12345678u)
        id_fail("an empty list holds no device", 1);
    id_record(&w, ID_A, ID_B, 0x100u, ID_TERM_TV, 0xC1u);
    id_record(&w, ID_B, ID_C, 0x200u, 0, 0xC2u);
    id_record(&w, ID_C, 0, 0x300u, ID_TERM_TV, 0);
    id_set(&w, ID_HEAD, ID_A);
    if (id_find(&w, 0x100u, &out) != 0 || out != ID_A || id_find(&w, 0x200u, &out) != 0 || out != ID_B
        || id_find(&w, 0x300u, &out) != 0 || out != ID_C)
        id_fail("first, middle and last record must be found", 2);
    if (id_find(&w, 0x400u, &out) != 0xFFFFFFCEu || out != 0x12345678u)
        id_fail("a device that is not in the list", 3);

    /* not in the list: the lock is released, the answer stays -50, nothing else happens */
    w.n = 0;
    if (id_way_out(&w, w.entry[2], ID_A, 0xFFFFFFCEu) != 0xFFFFFFCEu || w.n != 1 || w.call[0].what != ID_WUNLOCK
        || w.call[0].a != ID_LOCK)
        id_fail("not found: release the lock and nothing else", 4);

    /* removed with no call in the plug-in (no input needed): unlock, Terminate, unload, registry entry, memory */
    w.n = 0;
    if (id_way_out(&w, w.entry[3], ID_A, 0) != 0 || w.call[0].what != ID_WUNLOCK)
        id_fail("removed: answer and unlock first", 5);
    id_expect(&w, full, 4, ID_A, "the order of the way out");
    /* no Terminate */
    w.n = 0;
    (void)id_way_out(&w, w.entry[3], ID_B, 0);
    id_expect(&w, full + 1, 3, ID_B, "a plug-in without Terminate");
    /* no connection kept */
    {
        static const int no_unload[3] = { ID_TERMINATE, ID_DELETE, ID_DISPOSE };

        w.n = 0;
        (void)id_way_out(&w, w.entry[3], ID_C, 0);
        id_expect(&w, no_unload, 3, ID_C, "a record without a connection");
    }
    id_record(&w, ID_A, 0, 0x100u, ID_TERM_TV, 0xC1u);
    w.unlock_answer = -36;
    w.n = 0;
    if (id_way_out(&w, w.entry[3], ID_A, 0) != (uint32_t)-36)
        id_fail("the lock's error is answered", 8);
    id_expect(&w, full, 4, ID_A, "the record still goes");

    /* an event delivered with the device staying: counted in and out, nothing else; a lost reservation is retried */
    id_reset(&w);
    id_record(&w, ID_A, 0, 0x100u, ID_TERM_TV, 0xC1u);
    w.fail_stwcx = 1;
    id_events(&w, ID_SP, ID_A, 0x111u);
    {
        static const int plain[2] = { ID_EVENTS, ID_EVENTS_BACK };

        id_expect(&w, plain, 2, ID_A, "a call of a device that stays");
    }
    if (id_get(&w, ID_A + 364u) != 0)
        id_fail("counted out", id_get(&w, ID_A + 364u));

    /* removed while an event is being delivered: Terminate at once, the rest when the call has come back */
    id_reset(&w);
    id_record(&w, ID_A, 0, 0x100u, ID_TERM_TV, 0xC1u);
    id_set(&w, ID_HEAD, ID_A);
    w.during = id_during_remove_a;
    id_events(&w, ID_SP, ID_A, 0x111u);
    {
        static const int during[6] = { ID_EVENTS, ID_TERMINATE, ID_EVENTS_BACK, ID_UNLOAD, ID_DELETE, ID_DISPOSE };

        id_expect(&w, during, 6, ID_A, "removed while an event is being delivered");
    }
    /* two requests in the plug-in: the last one out ends it, once */
    id_reset(&w);
    id_record(&w, ID_A, 0, 0x100u, ID_TERM_TV, 0xC1u);
    w.during = id_during_second_request;
    id_events(&w, ID_SP, ID_A, 0x111u);
    {
        static const int two[8] = { ID_EVENTS, ID_EVENTS, ID_TERMINATE, ID_EVENTS_BACK, ID_EVENTS_BACK,
                                    ID_UNLOAD, ID_DELETE, ID_DISPOSE };

        id_expect(&w, two, 8, ID_A, "two requests");
    }
    /* lost reservations at the removal's mark */
    id_reset(&w);
    id_record(&w, ID_A, 0, 0x100u, ID_TERM_TV, 0xC1u);
    w.fail_stwcx = 3;
    (void)id_way_out(&w, w.entry[3], ID_A, 0);
    id_expect(&w, full, 4, ID_A, "retried mark");

    /* the last device: found, ended, and then the list is empty (D11E4 has unlinked it) */
    id_reset(&w);
    id_record(&w, ID_A, 0, 0x100u, ID_TERM_TV, 0xC1u);
    id_set(&w, ID_HEAD, ID_A);
    if (id_find(&w, 0x100u, &out) != 0 || out != ID_A)
        id_fail("the only record", 1);
    id_set(&w, ID_HEAD, 0);
    w.n = 0;
    (void)id_way_out(&w, w.entry[3], ID_A, 0);
    id_expect(&w, full, 4, ID_A, "the last device");
    if (id_find(&w, 0x100u, &out) != 0xFFFFFFCEu)
        id_fail("the list is empty", 2);
    g_hook_returned = 1;
}

/* The patched file itself: the plug-in's GetEvents is run through the file's own words, from the call at +0xFB4 to
 * the instruction after it. A server without that last word (the second version) stops here. */
static void case_indev_return_real(void)
{
    static id_world w;
    char path[1024];
    uint8_t tmp[4096];
    ch_buf d;
    size_t n;
    FILE *f;
    uint32_t r[32] = { 0 }, lr = ID_LR, k, code, bl, to;

    snprintf(path, sizeof path, "%s/build/b12ops/InDev_in.data", GOLDENPATCH_SOURCE_ROOT);
    f = fopen(path, "rb");
    if (!f) {
        printf("SKIP indev return: %s missing\n", path);
        g_skipped = 1;
        g_hook_returned = 1;
        return;
    }
    ch_buf_init(&d);
    while ((n = fread(tmp, 1, sizeof tmp, f)) > 0)
        ch_buf_put(&d, tmp, n);
    fclose(f);
    ch_stage4b_test_indev_removed(&d, NULL, NULL);
    code = ch_rd32(d.p + 40 + 20);
    bl = ch_rd32(d.p + code + 0xFB4u);
    to = 0xFB4u + (bl & 0x03FFFFFCu);
    if ((bl & 0xFC000003u) != 0x48000001u || to + 4u * 46u > d.len - code)
        id_fail("no call to a new routine", bl);
    id_reset(&w);
    /* the routine out of the file, moved to the place the word-by-word tests run it: its branches are relative to
     * the code, so take the words the tests know and require that the file holds the same ones */
    for (k = 68u; k < 114u; k++) {
        uint32_t in_file = ch_rd32(d.p + code + to + 4u * (k - 68u));

        if ((w.w[k] >> 26) != (in_file >> 26) || ((w.w[k] >> 26) != 18u && w.w[k] != in_file))
            id_fail("the file holds another routine", k);
    }
    id_record(&w, ID_A, 0, 0x100u, ID_TERM_TV, 0xC1u);
    id_set(&w, ID_HEAD, ID_A);
    w.readers = 1;
    r[1] = ID_SP;
    r[2] = ID_R2;
    r[3] = 0x111u;
    for (k = 4u; k < 8u; k++)
        r[k] = 0xA000u + k;
    r[12] = ID_GET_TV;
    id_set(&w, ID_SP + 56u, ID_A);
    id_set(&w, ID_SP + 20u, 0);
    id_exec(&w, w.entry[4], ID_LR, r, &lr);
    id_after_call(&w, ch_rd32(d.p + code + 0xFB8u), r);
    ch_buf_free(&d);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ displays_apply_saved_prefs (F-53) */
static const uint32_t dp_at[] = {
    0x00000CE8u, 0x00000CECu, 0x00000CF0u, 0x00000CF4u, 0x00000CF8u,
};
static const uint32_t dp_before[] = {
    0x80C1004Cu, 0x38E00001u, 0x98E60025u, 0x48000004u, 0x81010048u,
};
static const uint32_t dp_after[] = {
    0x80C1004Cu, 0x38E00000u, 0x98E60025u, 0x48000004u, 0x81010048u,
};
#define DP_M_OFF 0x40u
#define DP_CODE_OFF 0x80u
#define DP_CODE_LEN 0xE00u
#define DP_M_LEN (DP_CODE_OFF + DP_CODE_LEN)

/* A data fork with a DisplayLib-like member at DP_M_OFF. corrupt: 0 none, else old word corrupt - 1 is wrong. */
static void dp_fork(ch_buf *b, int corrupt, uint32_t code_len, int after)
{
    uint8_t *m;
    uint32_t i;
    size_t k;

    ch_buf_init(b);
    ch_buf_zero(b, DP_M_OFF + DP_M_LEN + 0x40u);
    m = b->p + DP_M_OFF;
    memcpy(m, "Joy!peffpwpc", 12);
    put16(m + 32, 2);
    put16(m + 34, 2);
    ae_sechdr(m + 40, code_len, code_len, code_len, DP_CODE_OFF, 0);
    for (i = 0; i + 4 <= DP_CODE_LEN; i += 4)
        put32(m + DP_CODE_OFF + i, 0x7C000000u + i);
    for (k = 0; k < 5; k++)
        put32(m + DP_CODE_OFF + dp_at[k], after ? dp_after[k] : dp_before[k]);
    if (corrupt)
        m[DP_CODE_OFF + dp_at[corrupt - 1] + 3] ^= 0x02;
}

static void dp_run(int corrupt, uint32_t code_len, int real_sha)
{
    ch_buf b, out;
    char sha[65];

    dp_fork(&b, corrupt, code_len, 0);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_displays_prefs_patch(&b, DP_M_OFF, DP_M_LEN, real_sha ? NULL : sha, real_sha ? NULL : sha, &out);
    g_hook_returned = 1;
}

static void case_dispprefs_wrong_hash(void) { dp_run(0, DP_CODE_LEN, 1); }
static void case_dispprefs_wrong_first(void) { dp_run(1, DP_CODE_LEN, 0); }
static void case_dispprefs_wrong_site(void) { dp_run(2, DP_CODE_LEN, 0); }
static void case_dispprefs_wrong_last(void) { dp_run(5, DP_CODE_LEN, 0); }
static void case_dispprefs_short_code(void) { dp_run(0, 0xCF0u, 0); }
static void case_dispprefs_wrong_result(void) { dp_run(0, DP_CODE_LEN, 0); }

/* a second run: the patched fork is refused by its hash */
static void case_dispprefs_twice(void)
{
    ch_buf b, e, out, again;
    char sha_in[65], sha_out[65];

    dp_fork(&b, 0, DP_CODE_LEN, 0);
    dp_fork(&e, 0, DP_CODE_LEN, 1);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_displays_prefs_patch(&b, DP_M_OFF, DP_M_LEN, sha_in, sha_out, &out);
    ch_stage4b_test_displays_prefs_patch(&out, DP_M_OFF, DP_M_LEN, sha_in, sha_out, &again);
    g_hook_returned = 1;
}

/* success: the output equals the fork built with the new words, and the input is untouched */
static void case_dispprefs_patch_ok(void)
{
    ch_buf b, b0, e, out;
    char sha_in[65], sha_out[65];

    dp_fork(&b, 0, DP_CODE_LEN, 0);
    dp_fork(&b0, 0, DP_CODE_LEN, 0);
    dp_fork(&e, 0, DP_CODE_LEN, 1);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_displays_prefs_patch(&b, DP_M_OFF, DP_M_LEN, sha_in, sha_out, &out);
    if (out.len != e.len || memcmp(out.p, e.p, e.len) != 0 || memcmp(b.p, b0.p, b.len) != 0) {
        fprintf(stderr, "dispprefs_patch_ok: the patched fork or the input differs\n");
        return;
    }
    g_hook_returned = 1;
}

/* the real DisplayLib member of D11E4's Displays library (offset 0xEE0) */
static void case_dispprefs_real_ok(void)
{
    ch_buf b, r, out;

    if (!fbb20_read_pair("dispprefs_real_ok", "/build/b12ops/Displays.data", "/build/b12ops/Displays.data", &b, &r))
        return;
    ch_stage4b_test_displays_prefs_patch(&b, 0xEE0u, b.len - 0xEE0u, NULL, NULL, &out);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ drawing below 256 colours (F-56, F-57) */
static const uint32_t qd_at[] = { 0x31F8u, 0x3088u, 0x3B3Cu, 0x39B4u };
static const uint32_t qd_len[] = { 0x0C8u, 0x150u, 0x0DCu, 0x168u };
static const uint32_t qd_first[] = { 0x9421FFC0u, 0x9421FFB0u, 0x9421FFC0u, 0x9421FFC0u };
#define QD_CODE 0xB30u
#define QD_FILE (QD_CODE + 0x3C40u)

/* The four routines at their places: first word, blr as the last one, a zero word behind. corrupt: 0 none,
 * 1 first word, 2 blr, 3 the word behind (of the last routine). */
static void qd_fork(ch_buf *b, int corrupt)
{
    size_t r;

    ch_buf_init(b);
    ch_buf_zero(b, QD_FILE);
    for (r = 0; r < 4; r++) {
        put32(b->p + QD_CODE + qd_at[r], qd_first[r]);
        put32(b->p + QD_CODE + qd_at[r] + qd_len[r] - 4, 0x4E800020u);
    }
    if (corrupt == 1)
        put32(b->p + QD_CODE + qd_at[3], 0x60000000u);
    if (corrupt == 2)
        put32(b->p + QD_CODE + qd_at[3] + qd_len[3] - 4, 0x60000000u);
    if (corrupt == 3)
        put32(b->p + QD_CODE + qd_at[3] + qd_len[3], 1u);
}

static void qd_run(int corrupt)
{
    ch_buf b, out;
    char sha[65];

    qd_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_qdtext_patch(&b, sha, sha, &out);
    g_hook_returned = 1;
}
static void case_qdtext_wrong_first(void) { qd_run(1); }
static void case_qdtext_wrong_end(void) { qd_run(2); }
static void case_qdtext_wrong_after(void) { qd_run(3); }
static void case_qdtext_wrong_result(void) { qd_run(0); }
static void case_qdtext_wrong_hash(void)
{
    ch_buf b, out;

    qd_fork(&b, 0);
    ch_stage4b_test_qdtext_patch(&b, NULL, NULL, &out);
    g_hook_returned = 1;
}

/* the real library: only the four routines change, their tails are nops; a second run is refused */
static void case_qdtext_real_ok(void)
{
    ch_buf b, r, out;
    size_t i, k, outside = 0;

    if (!fbb20_read_pair("qdtext_real_ok", "/build/b12ops/QuickdrawText_pm7500.data",
                         "/build/b12ops/QuickdrawText_pm7500.data", &b, &r))
        return;
    ch_stage4b_test_qdtext_patch(&b, NULL, NULL, &out);
    for (i = 0; i < b.len; i++) {
        for (k = 0; k < 4 && !(i >= QD_CODE + qd_at[k] && i < QD_CODE + qd_at[k] + qd_len[k]); k++)
            ;
        if (k == 4 && out.p[i] != b.p[i])
            outside++;
    }
    if (out.len != b.len || outside != 0 || ch_rd32(out.p + QD_CODE + qd_at[0] + qd_len[0] - 4) != 0x60000000u) {
        fprintf(stderr, "qdtext_real_ok: unexpected output\n");
        return;
    }
    g_hook_returned = 1;
}
static void case_qdtext_twice(void)
{
    ch_buf b, r, out, again;

    if (!fbb20_read_pair("qdtext_twice", "/build/b12ops/QuickdrawText_pm7500.data",
                         "/build/b12ops/QuickdrawText_pm7500.data", &b, &r)) {
        fprintf(stderr, "refusing the narrow glyph patch (skipped)\n");
        exit(1);
    }
    ch_stage4b_test_qdtext_patch(&b, NULL, NULL, &out);
    ch_stage4b_test_qdtext_patch(&out, NULL, NULL, &again);
    g_hook_returned = 1;
}

/* A theme resource fork with two 16 x 2 'pxm#' lists of one picture: the first with a blank bitmap, the
 * second with one dot. */
#define TH_N 36u /* 24 + mask 4 + bitmap 4 + picture 4 */
#define TH_DATA 16u
#define TH_DLEN (2u * (4u + TH_N))
#define TH_MAP (TH_DATA + TH_DLEN)
#define TH_MLEN (28u + 2u + 8u + 2u * 12u)

static void th_fork(ch_buf *b, unsigned first_limit, int compressed, uint32_t res_len)
{
    uint8_t *map;
    unsigned k;

    ch_buf_init(b);
    ch_buf_zero(b, TH_MAP + TH_MLEN);
    put32(b->p, TH_DATA);
    put32(b->p + 4, TH_MAP);
    put32(b->p + 8, TH_DLEN);
    put32(b->p + 12, TH_MLEN);
    map = b->p + TH_MAP;
    put16(map + 24, 28);                    /* type list */
    put16(map + 28, 0);                     /* one type */
    memcpy(map + 30, "pxm#", 4);
    put16(map + 34, 1);                     /* two resources */
    put16(map + 36, 10);                    /* references, from the type list */
    for (k = 0; k < 2; k++) {
        uint8_t *d = b->p + TH_DATA + k * (4u + TH_N);
        uint8_t *re = map + 38 + 12 * k;
        put32(d, k ? TH_N : res_len);
        d += 4;
        put16(d + 8, 2);                    /* rect 0, 0, 2, 16 */
        put16(d + 10, 16);
        put16(d + 12, 4);
        put16(d + 14, k ? 8 : first_limit);
        put16(d + 22, 1);
        d[24] = 0xFF;                       /* mask */
        d[32] = 0x12;                       /* picture */
        if (k)
            d[28] = 0x80;                   /* the bitmap of the second list */
        put16(re, 128 + k);
        put32(re + 4, k * (4u + TH_N));
        if (compressed)
            re[4] = 1;
    }
}

static void th_run(unsigned want, int compressed, uint32_t res_len, int real_sha)
{
    ch_buf b, out;
    char sha[65];

    th_fork(&b, 8, compressed, res_len);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_theme_patch(&b, real_sha ? NULL : sha, sha, want, 0, &out);
    g_hook_returned = 1;
}
static void case_themebw_wrong_hash(void) { th_run(1, 0, TH_N, 1); }
static void case_themebw_wrong_count(void) { th_run(2, 0, TH_N, 0); }
static void case_themebw_compressed(void) { th_run(1, 1, TH_N, 0); }
static void case_themebw_overrun(void) { th_run(1, 0, 0x4000u, 0); }
static void case_themebw_short(void) { th_run(1, 0, 30u, 0); }
static void case_themebw_wrong_result(void) { th_run(1, 0, TH_N, 0); }

/* only the blank list's limit changes; a second run finds nothing to change */
static void case_themebw_patch_ok(void)
{
    ch_buf b, b0, e, out;
    char sha_in[65], sha_out[65];

    th_fork(&b, 8, 0, TH_N);
    th_fork(&b0, 8, 0, TH_N);
    th_fork(&e, 1, 0, TH_N);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_theme_patch(&b, sha_in, sha_out, 1, 0, &out);
    if (out.len != e.len || memcmp(out.p, e.p, e.len) != 0 || memcmp(b.p, b0.p, b.len) != 0) {
        fprintf(stderr, "themebw_patch_ok: the patched fork or the input differs\n");
        return;
    }
    g_hook_returned = 1;
}
static void case_themebw_zero_tail(void)
{
    ch_buf b, e, out;
    char sha_in[65], sha_out[65];

    th_fork(&b, 8, 0, TH_N);
    th_fork(&e, 1, 0, TH_N);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_buf_zero(&b, 33);
    ch_stage4b_test_theme_patch(&b, sha_in, sha_out, 1, 0, &out);
    if (out.len != b.len || memcmp(out.p, e.p, e.len) != 0) {
        fprintf(stderr, "themebw_zero_tail: another result\n");
        return;
    }
    g_hook_returned = 1;
}
static void case_themebw_data_tail(void)
{
    ch_buf b, out;
    char sha[65];

    th_fork(&b, 8, 0, TH_N);
    ch_sha256_hex(b.p, b.len, sha);
    ch_buf_zero(&b, 33);
    b.p[b.len - 1] = 1;
    ch_stage4b_test_theme_patch(&b, sha, sha, 1, 0, &out);
    g_hook_returned = 1;
}
static void case_themebw_twice(void)
{
    ch_buf e, out;
    char sha[65];

    th_fork(&e, 1, 0, TH_N);
    ch_sha256_hex(e.p, e.len, sha);
    ch_stage4b_test_theme_patch(&e, sha, sha, 1, 0, &out); /* 0 lists left, 1 expected */
    g_hook_returned = 1;
}

static void case_themebw_real_ok(void)
{
    static const char *const f[3] = { "/build/b12ops/Default_Theme_pm7500.rsrc",
                                      "/build/b12ops/Default_Theme_pm7100.rsrc",
                                      "/build/b12ops/Z_Theme_pm7500.rsrc" };
    static const unsigned want[3] = { 86, 86, 26 };
    int k;

    for (k = 0; k < 3; k++) {
        ch_buf b, r, out;
        size_t i, changed = 0;
        if (!fbb20_read_pair("themebw_real_ok", f[k], f[k], &b, &r))
            return;
        ch_stage4b_test_theme_patch(&b, NULL, NULL, 0, k == 2, &out);
        for (i = 0; i < b.len; i++)
            changed += b.p[i] != out.p[i];
        if (out.len != b.len || changed != want[k]) {
            fprintf(stderr, "themebw_real_ok: %zu bytes changed\n", changed);
            return;
        }
    }
    g_hook_returned = 1;
}

/* AppearanceBundle: the twelve words at code+0xA554. corrupt: 0 none, else word corrupt - 1 is wrong. */
static const uint32_t fr_before[] = {
    0xA06100FAu, 0x2F830001u, 0x409E0028u, 0x8081005Cu, 0x38840008u, 0x38840000u, 0x80A1005Cu, 0xA1050006u, 0x80C10058u, 0x7D0641D6u, 0x7C844214u, 0x9081005Cu,
};
static const uint32_t fr_after[] = {
    0xA06100FAu, 0x2F830001u, 0x409E0028u, 0xA10C0006u, 0x7D0A41D6u, 0x7C8C4214u, 0xA0A4000Eu, 0x2F850000u, 0x419E0010u, 0x38840008u, 0x9081005Cu, 0x60000000u,
};
#define FR_CODE 0x1950u
#define FR_AT 0xA554u
static void fr_fork(ch_buf *b, const uint32_t *words, int corrupt)
{
    int k;

    ch_buf_init(b);
    ch_buf_zero(b, FR_CODE + FR_AT + 0x40u);
    for (k = 0; k < 12; k++)
        put32(b->p + FR_CODE + FR_AT + 4 * k, words[k]);
    if (corrupt)
        b->p[FR_CODE + FR_AT + 4 * (corrupt - 1) + 3] ^= 0x04;
}
static void fr_run(int corrupt)
{
    ch_buf b, out;
    char sha[65];

    fr_fork(&b, fr_before, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_frame_patch(&b, sha, sha, &out);
    g_hook_returned = 1;
}
static void case_framerings_wrong_first(void) { fr_run(1); }
static void case_framerings_wrong_last(void) { fr_run(12); }
static void case_framerings_wrong_result(void) { fr_run(0); }
static void case_framerings_wrong_hash(void)
{
    ch_buf b, out;

    fr_fork(&b, fr_before, 0);
    ch_stage4b_test_frame_patch(&b, NULL, NULL, &out);
    g_hook_returned = 1;
}
static void case_framerings_patch_ok(void)
{
    ch_buf b, e, out;
    char sha_in[65], sha_out[65];

    fr_fork(&b, fr_before, 0);
    fr_fork(&e, fr_after, 0);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_frame_patch(&b, sha_in, sha_out, &out);
    if (out.len != e.len || memcmp(out.p, e.p, e.len) != 0) {
        fprintf(stderr, "framerings_patch_ok: the patched fork differs\n");
        return;
    }
    g_hook_returned = 1;
}
static void case_framerings_twice(void)
{
    ch_buf e, out;
    char sha[65];

    fr_fork(&e, fr_after, 0);
    ch_sha256_hex(e.p, e.len, sha);
    ch_stage4b_test_frame_patch(&e, sha, sha, &out);
    g_hook_returned = 1;
}
static void case_framerings_real_ok(void)
{
    ch_buf b, r, out;

    if (!fbb20_read_pair("framerings_real_ok", "/build/b12ops/AB_pm7500.data", "/build/b12ops/AB_pm7500.data", &b,
                         &r))
        return;
    ch_stage4b_test_frame_patch(&b, NULL, NULL, &out);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ sound_family_output_info */
static const uint32_t sfoi_at[] = {
    0x00001888u, 0x0000188Cu, 0x00001890u, 0x00001894u, 0x00001898u, 0x0000189Cu, 0x000018A0u, 0x000018A4u,
};
static const uint32_t sfoi_before[] = {
    0x38A0FFCEu, 0x90A1009Cu, 0x8062FFDCu, 0x30630D1Cu, 0x4800026Du, 0x80410014u, 0x48000018u, 0x48000014u,
};
static const uint32_t sfoi_after[] = {
    0x80C1004Cu, 0x80680004u, 0x38880008u, 0x81860018u, 0x480005CDu, 0x80410014u, 0x9061009Cu, 0x48000014u,
};
static const b11_op b11_sfoi = { sfoi_at, sfoi_before, sfoi_after, sizeof sfoi_at / sizeof sfoi_at[0],
    ch_stage4b_test_sound_family_patch };

static void case_sfoutput_wrong_hash(void) { b11_case(&b11_sfoi, 0, 1); }
static void case_sfoutput_wrong_first(void) { b11_case(&b11_sfoi, 1, 0); }
static void case_sfoutput_wrong_last(void) { b11_case(&b11_sfoi, 8, 0); }
static void case_sfoutput_wrong_result(void) { b11_case(&b11_sfoi, 0, 0); }
static void case_sfoutput_twice(void) { b11_twice(&b11_sfoi); }
static void case_sfoutput_patch_ok(void) { b11_patch_ok(&b11_sfoi); }

static void case_sfoutput_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("sfoutput_real_ok", "/build/snd/SoundFamily.data", "/build/snd/SoundFamily.data", &b, &r))
        return;
    ch_stage4b_test_sound_family_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ sound_component_volume.
 * The wrong-hash and wrong-shape cases run on made-up bytes; the others need copies of SoundBundle's two
 * forks under build/snd (not in the repository) and are skipped without them. */
static void sbv_made_up(int override)
{
    ch_buf d, r, out;
    char sha[65];

    ch_buf_init(&d);
    ch_buf_zero(&d, 0x1000);
    ch_buf_init(&r);
    ch_buf_zero(&r, 0x100);
    ch_sha256_hex(d.p, d.len, sha);
    ch_stage4b_test_sound_component_patch(&d, &r, override ? sha : NULL, NULL, &out);
    g_hook_returned = 1;
}

static void case_sbvolume_wrong_hash(void) { sbv_made_up(0); }
static void case_sbvolume_wrong_shape(void) { sbv_made_up(1); }

/* mode 0 the patch itself, 1 a changed word, 2 a changed cfrg number, 3 an unexpected result, 4 twice */
static void sbv_real(const char *name, int mode)
{
    ch_buf d, r, out, again;
    char sha[65];
    size_t i;

    if (!fbb20_read_pair(name, "/build/snd/SoundBundle.data", "/build/snd/SoundBundle.rsrc", &d, &r))
        return;
    if (mode == 1) {
        /* the code section's container offset is in section header 0 */
        d.p[ch_rd32(d.p + 40 + 20) + 0xE73Cu + 3] ^= 0x01;
    }
    if (mode == 2) {
        for (i = 0; i + 4 <= r.len; i += 2)
            if (ch_rd32(r.p + i) == 0x930u)
                r.p[i + 3] ^= 0x01;
    }
    ch_sha256_hex(d.p, d.len, sha);
    ch_stage4b_test_sound_component_patch(&d, &r, mode == 1 ? sha : NULL, mode == 3 ? sha : NULL, &out);
    if (mode == 4)
        ch_stage4b_test_sound_component_patch(&out, &r, NULL, NULL, &again);
    if (out.len < 0x930u || memcmp(out.p + out.len - 0x930u, d.p + d.len - 0x930u, 0x930u) != 0) {
        fprintf(stderr, "sbvolume: the second fragment changed\n");
        return;
    }
    g_hook_returned = 1;
}

static void case_sbvolume_wrong_word(void) { sbv_real("sbvolume_wrong_word", 1); }
static void case_sbvolume_wrong_cfrg(void) { sbv_real("sbvolume_wrong_cfrg", 2); }
static void case_sbvolume_wrong_result(void) { sbv_real("sbvolume_wrong_result", 3); }
static void case_sbvolume_twice(void) { sbv_real("sbvolume_twice", 4); }
static void case_sbvolume_real_ok(void) { sbv_real("sbvolume_real_ok", 0); }

/* ------------------------------------------------------------------ lowmem_hwcfgflags (FBB-14).
 * A synthetic LowMem data fork: the code section at container offset 0x80, a word pattern, and the five old
 * words at code+0xB78, written out independently of stage4b.c. */
#define HW_CODE_OFF 0x80u
#define HW_CODE_LEN 0x1000u
#define HW_LEN 0x1100u

static const uint32_t hw_before[5] = { 0x38600398u, 0x5463043Eu, 0x38800004u, 0x5484043Eu, 0x480132FDu };
static const uint32_t hw_after[5] = { 0x3860EC00u, 0xB0600B22u, 0x60000000u, 0x60000000u, 0x60000000u };

/* corrupt: 0 none, else old word corrupt - 1 is wrong */
static void hw_fork(ch_buf *b, int corrupt)
{
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, HW_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, HW_CODE_LEN, HW_CODE_LEN, HW_CODE_LEN, HW_CODE_OFF, 0);
    for (i = 0; i + 4 <= HW_CODE_LEN; i += 4)
        put32(p + HW_CODE_OFF + i, 0x7C000000u + (uint32_t)i);
    for (i = 0; i < 5; i++)
        put32(p + HW_CODE_OFF + 0xB78u + 4u * i, hw_before[i]);
    if (corrupt)
        p[HW_CODE_OFF + 0xB78u + 4u * (unsigned)(corrupt - 1) + 3] ^= 0x01;
}

static void hw_case(int corrupt, int real_sha_in)
{
    ch_buf b;
    char sha[65];
    hw_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_lowmem_hwcfg_patch(&b, real_sha_in ? NULL : sha, real_sha_in ? NULL : sha);
    g_hook_returned = 1;
}

static void case_hwcfg_wrong_hash(void) { hw_case(0, 1); }
static void case_hwcfg_wrong_word1(void) { hw_case(1, 0); }
static void case_hwcfg_wrong_word2(void) { hw_case(2, 0); }
static void case_hwcfg_wrong_word3(void) { hw_case(3, 0); }
static void case_hwcfg_wrong_word4(void) { hw_case(4, 0); }
static void case_hwcfg_wrong_call(void) { hw_case(5, 0); }
static void case_hwcfg_wrong_result(void) { hw_case(0, 0); }

/* exactly the five words change, the length does not */
static void case_hwcfg_patch_ok(void)
{
    ch_buf b, e;
    char sha_in[65], sha_out[65];
    size_t i;
    hw_fork(&b, 0);
    hw_fork(&e, 0);
    for (i = 0; i < 5; i++)
        put32(e.p + HW_CODE_OFF + 0xB78u + 4u * i, hw_after[i]);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_lowmem_hwcfg_patch(&b, sha_in, sha_out);
    if (b.len != HW_LEN || memcmp(b.p, e.p, b.len) != 0) {
        fprintf(stderr, "hwcfg_patch_ok: the patched fork differs from the expected one\n");
        return;
    }
    g_hook_returned = 1;
}

/* the D11E4 library itself (scratch copy), with the pinned hashes; the reference is the patched library */
static void case_hwcfg_real_ok(void)
{
    ch_buf b, r;
    if (!fbb20_read_pair("hwcfg_real_ok", "/build/f35_38/LowMem.d11e4.pef", "/build/f35_38/LowMem.op65.pef", &b, &r))
        return;
    ch_stage4b_test_lowmem_hwcfg_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "hwcfg_real_ok: result differs from LowMem.op65.pef\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ appleeventslib_handler_result_sign (FBB-21).
 * A synthetic AppleEventsLib data fork: the code section at container offset 0x80, a word pattern, and the two old
 * words at code+0x1538 and code+0x5B18, written out independently of stage4b.c. */
#define AS_CODE_OFF 0x80u
#define AS_CODE_LEN 0x6000u
#define AS_LEN 0x6100u

/* corrupt: 0 none, else old word corrupt - 1 is wrong */
static void as_fork(ch_buf *b, int corrupt)
{
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, AS_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, AS_CODE_LEN, AS_CODE_LEN, AS_CODE_LEN, AS_CODE_OFF, 0);
    for (i = 0; i + 4 <= AS_CODE_LEN; i += 4)
        put32(p + AS_CODE_OFF + i, 0x7C000000u + (uint32_t)i);
    put32(p + AS_CODE_OFF + 0x1538u, 0x8061004Cu);
    put32(p + AS_CODE_OFF + 0x5B18u, 0x80610048u);
    if (corrupt)
        p[AS_CODE_OFF + (corrupt == 1 ? 0x1538u : 0x5B18u) + 3] ^= 0x01;
}

static void as_case(int corrupt, int real_sha_in)
{
    ch_buf b;
    char sha[65];
    as_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_aelib_result_sign_patch(&b, real_sha_in ? NULL : sha, real_sha_in ? NULL : sha);
    g_hook_returned = 1;
}

static void case_aesign_wrong_hash(void) { as_case(0, 1); }
static void case_aesign_wrong_word1(void) { as_case(1, 0); }
static void case_aesign_wrong_word2(void) { as_case(2, 0); }
static void case_aesign_wrong_result(void) { as_case(0, 0); }

/* exactly the two words change, the length does not */
static void case_aesign_patch_ok(void)
{
    ch_buf b, e;
    char sha_in[65], sha_out[65];
    as_fork(&b, 0);
    as_fork(&e, 0);
    put32(e.p + AS_CODE_OFF + 0x1538u, 0xA861004Eu);
    put32(e.p + AS_CODE_OFF + 0x5B18u, 0xA861004Au);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_aelib_result_sign_patch(&b, sha_in, sha_out);
    if (b.len != AS_LEN || memcmp(b.p, e.p, b.len) != 0) {
        fprintf(stderr, "aesign_patch_ok: the patched fork differs from the expected one\n");
        return;
    }
    g_hook_returned = 1;
}

/* the library as appleeventslib_null_target leaves it (scratch copy), with the pinned hashes; the reference is the
 * patched library */
static void case_aesign_real_ok(void)
{
    ch_buf b, r;
    if (!fbb20_read_pair("aesign_real_ok", "/build/fbb21/AppleEventsLib.d7018bb1.pef",
                         "/build/fbb21/AppleEventsLib.op66.pef", &b, &r))
        return;
    ch_stage4b_test_aelib_result_sign_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "aesign_real_ok: result differs from AppleEventsLib.op66.pef\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ emulator_ostrap_spelling_retry.
 * A synthetic Emulator data fork: two section headers, a word pattern, and the context words; the expected result
 * (the appended routine, the branch, the new section lengths, the moved data) is written out independently of
 * stage4b.c. */
#define SP_LEN 5872u
#define SP_CODE_OFF 0x2D0u
#define SP_DATA_OFF 0x16B0u

static const struct {
    uint32_t at, word;
} sp_ctx[] = {
    { 0xE30, 0xA0670008u }, { 0xE34, 0x8887000Fu }, { 0xE40, 0x38A7000Au },
    { 0xE4C, 0x419400A0u }, { 0xE50, 0x409600F8u }, { 0xE70, 0x88870007u },
    { 0xF68, 0x8005000Cu }, { 0xF6C, 0x7CC53378u }, { 0xF70, 0x7C060378u },
    { 0xF74, 0x3887FFFEu }, { 0xF78, 0x3860001Cu }, { 0xF7C, 0x4800044Du },
    { 0x1078, 0xA0670008u }, { 0x107C, 0x38A7001Au }, { 0x10D8, 0x40920070u },
    { 0x10E4, 0x3885FFF0u }, { 0x1148, 0xA0670008u }, { 0x114C, 0x1C630014u },
    { 0x1150, 0x7C671A14u }, { 0x1154, 0xA3630010u }, { 0x1158, 0x38A3000Au },
    { 0x115C, 0x88850005u }, { 0x1160, 0x7F603120u }, { 0x1164, 0x2A840001u },
    { 0x1168, 0x419BFCE4u }, { 0x116C, 0x4BFFFDFCu }
};
#define SP_NCTX (sizeof sp_ctx / sizeof sp_ctx[0])

/* corrupt: 0 none; 1..4 a section header field; 5.. context word corrupt - 5 */
static void sp_fork(ch_buf *b, int corrupt)
{
    uint8_t *p;
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, SP_LEN);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, 0x13E0, 0x13E0, 0x13E0, SP_CODE_OFF, 0);
    ae_sechdr(p + 68, 0x3B, 0x3B, 0x3B, SP_DATA_OFF, 1);
    for (i = SP_CODE_OFF; i + 4 <= SP_LEN; i += 4)
        put32(p + i, 0x7C000000u + (uint32_t)i);
    for (i = 0; i < SP_NCTX; i++)
        put32(p + SP_CODE_OFF + sp_ctx[i].at, sp_ctx[i].word);
    if (corrupt >= 1 && corrupt <= 3)
        p[40 + 8 + 4 * (corrupt - 1) + 3] ^= 0x01;
    else if (corrupt == 4)
        p[68 + 20 + 3] ^= 0x01;
    else if (corrupt >= 5)
        p[SP_CODE_OFF + sp_ctx[corrupt - 5].at + 3] ^= 0x01;
}

static void sp_case(int corrupt, int real_sha_in)
{
    ch_buf b;
    char sha[65];
    sp_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_emulator_spelling_patch(&b, real_sha_in ? NULL : sha, real_sha_in ? NULL : sha);
    g_hook_returned = 1;
}

static void case_spell_wrong_hash(void) { sp_case(0, 1); }
static void case_spell_wrong_header(void) { sp_case(1, 0); }
static void case_spell_wrong_data_off(void) { sp_case(4, 0); }
static void case_spell_wrong_first(void) { sp_case(5, 0); }
static void case_spell_wrong_error_path(void) { sp_case(5 + 6, 0); }
static void case_spell_wrong_site(void) { sp_case(5 + (int)SP_NCTX - 1, 0); }
static void case_spell_wrong_result(void) { sp_case(0, 0); }
static void case_spell_wrong_length(void)
{
    ch_buf b;
    char sha[65];
    sp_fork(&b, 0);
    ch_buf_zero(&b, 1);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_emulator_spelling_patch(&b, sha, sha);
    g_hook_returned = 1;
}

static void case_spell_patch_ok(void)
{
    static const uint32_t routine[26] = {
        0x88870007u, 0x2A04008Bu, 0x4092FB80u, 0x70C4F6FEu, 0x68DB0100u, 0x2A04A446u,
        0x40920020u, 0x70C40001u, 0x3B60A247u, 0x40820014u, 0x3B60A746u, 0x55040529u,
        0x40820008u, 0x3B60A346u, 0xA0670008u, 0x38630001u, 0x7C6903A6u, 0x38A70006u,
        0x84850014u, 0x7E04D800u, 0x4012FFF8u, 0x38A5FFF0u, 0x4092FB30u, 0x88850005u,
        0x2A840001u, 0x4BFFFA08u
    };
    ch_buf b, e;
    char sha_in[65], sha_out[65];
    size_t i;
    sp_fork(&b, 0);
    sp_fork(&e, 0);
    ch_buf_zero(&e, 0x70);
    memmove(e.p + SP_DATA_OFF + 0x70, e.p + SP_DATA_OFF, SP_LEN - SP_DATA_OFF);
    memset(e.p + SP_DATA_OFF, 0, 0x70);
    for (i = 0; i < 26; i++)
        put32(e.p + SP_DATA_OFF + 4 * i, routine[i]);
    put32(e.p + SP_CODE_OFF + 0x116Cu, 0x48000274u);
    for (i = 0; i < 3; i++)
        put32(e.p + 40 + 8 + 4 * i, 0x1450u);
    put32(e.p + 68 + 20, 0x1720u);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_emulator_spelling_patch(&b, sha_in, sha_out);
    if (b.len != SP_LEN + 0x70 || memcmp(b.p, e.p, b.len) != 0) {
        fprintf(stderr, "spell_patch_ok: the patched fork differs from the expected one\n");
        return;
    }
    g_hook_returned = 1;
}

/* the D11E4 library itself (scratch copy), with the pinned hashes; the reference is the scratch result that was
 * run on the emulator */
static void case_spell_real_ok(void)
{
    ch_buf b, r;
    if (!fbb20_read_pair("spell_real_ok", "/build/fbb14_b4/spell/Emulator_6e0541ab.pef",
                         "/build/fbb14_b4/spell/fix/Emulator_spell.pef", &b, &r))
        return;
    ch_stage4b_test_emulator_spelling_patch(&b, NULL, NULL);
    if (b.len != r.len || memcmp(b.p, r.p, b.len) != 0) {
        fprintf(stderr, "spell_real_ok: result differs from Emulator_spell.pef\n");
        return;
    }
    g_hook_returned = 1;
}

/* ------------------------------------------------------------------ the three install operations of B4 batch 12,
 * on a copy in memory of the B2 source disk (the cases are registered only where that asset exists). */
#define INSTALL_ASSET "/assets/disk-images/copland_b2_outer_banks.img"

static void install_run(const char *op, const char *system_dir, int times)
{
    static ch_buf img;
    static ch_hfs v;
    ch_stage4b_inputs in;
    char path[4096];
    int i;

    snprintf(path, sizeof path, "%s%s", GOLDENPATCH_SOURCE_ROOT, INSTALL_ASSET);
    ch_hfs_open(path, &v);
    if (ch_read_file(path, &img) != 0)
        ch_die("cannot read %s", path);
    memset(&in, 0, sizeof in);
    in.system_dir = system_dir;
    for (i = 0; i < times; i++)
        ch_stage4b_test_run_op(op, &img, &v, &in);
    g_hook_returned = 1;
}

#define OWN_DIR GOLDENPATCH_SOURCE_ROOT "/config/pef/canonical"

/* A folder whose file name is not the pinned one. */
static const char *bad_dir(const char *name)
{
    static const char junk[] = "Joy!peffpwpc";
    char path[128];

    if (ch_mkdirs("gp_bad_system_files") != 0)
        ch_die("cannot create the folder of the wrong file");
    snprintf(path, sizeof path, "gp_bad_system_files/%s", name);
    if (ch_write_file(path, (const uint8_t *)junk, sizeof junk) != 0)
        ch_die("cannot write %s", path);
    return "gp_bad_system_files";
}

static void case_powerinst_ok(void) { install_run("power_family_install", OWN_DIR, 1); }
static void case_powerinst_twice(void) { install_run("power_family_install", OWN_DIR, 2); }
static void case_powerinst_no_dir(void) { install_run("power_family_install", NULL, 1); }
static void case_powerinst_wrong_pef(void) { install_run("power_family_install", bad_dir("PowerServer.pef"), 1); }
static void case_panelinst_ok(void) { install_run("sounds_monitors_install", OWN_DIR, 1); }
static void case_panelinst_twice(void) { install_run("sounds_monitors_install", OWN_DIR, 2); }
static void case_panelinst_wrong_pef(void)
{
    install_run("sounds_monitors_install", bad_dir("SoundsMonitors.pef"), 1);
}
static void case_energyinst_ok(void) { install_run("energy_install", OWN_DIR, 1); }
static void case_energyinst_twice(void) { install_run("energy_install", OWN_DIR, 2); }
static void case_energyinst_wrong_pef(void) { install_run("energy_install", bad_dir("Energy.pef"), 1); }
static void case_soundinst_unpatched(void) { install_run("sound_output_install", OWN_DIR, 1); }
static void case_sfoutput_without_soundfpi(void) { install_run("sound_family_output_info", OWN_DIR, 1); }
static void case_sbvolume_without_soundfpi(void) { install_run("sound_component_volume", OWN_DIR, 1); }

/* ------------------------------------------------------------------ placeholder_panels_install, on the B2 source
 * disk: two panels' forks exactly, all 23 present, and a clean disk by hfscheck. */
enum { PL_OK, PL_TWICE, PL_WRONG_PEF, PL_CLASH, PL_NO_ROOM };

#define PL_PANELS "Mac OS Folder:Control Panels:"

/* One installed panel: data fork = the canonical program, resource fork = the pinned bytes, with the cfrg member
 * name, the SIZE values and the description of this creator. */
static int pl_panel_ok(ch_buf *img, ch_hfs *v, const ch_hfs_file *files, size_t n_files, const char *path,
                       const char *creator, const char *member, const char *rsrc_sha, const ch_buf *pef)
{
    static const uint8_t size_want[10] = { 0x58, 0xE0, 0, 6, 0, 0, 0, 6, 0, 0 };
    const ch_hfs_file *f = ch_hfs_find(files, n_files, path);
    const uint8_t *cfrg, *size, *cppd;
    size_t n_cfrg, n_size, n_cppd, n = strlen(member);
    ch_buf data, rsrc;
    char sha[65];

    ch_buf_init(&data);
    ch_buf_init(&rsrc);
    ch_hfs_read_fork_buf(v, img, f->d_exts, f->d_lg_len, &data);
    ch_hfs_read_fork_buf(v, img, f->r_exts, f->r_lg_len, &rsrc);
    ch_sha256_hex(rsrc.p, rsrc.len, sha);
    if (data.len != pef->len || memcmp(data.p, pef->p, pef->len) != 0 || strcmp(sha, rsrc_sha) != 0) {
        fprintf(stderr, "%s: forks differ (resource fork %s)\n", path, sha);
        return 0;
    }
    return ch_rsrc_get(rsrc.p, rsrc.len, "cfrg", 0, &cfrg, &n_cfrg) == 1 && n_cfrg > 75 + n &&
           cfrg[74] == n && memcmp(cfrg + 75, member, n) == 0 &&
           ch_rsrc_get(rsrc.p, rsrc.len, "SIZE", -1, &size, &n_size) == 1 && n_size == 10 &&
           memcmp(size, size_want, 10) == 0 &&
           ch_rsrc_get(rsrc.p, rsrc.len, "CpPD", 128, &cppd, &n_cppd) == 1 && n_cppd > 18 &&
           memcmp(cppd, "CPD1", 4) == 0 && memcmp(cppd + 4, creator, 4) == 0;
}

static void placeholder_run(int mode)
{
    static ch_buf img;
    static ch_hfs v;
    ch_stage4b_inputs in;
    char path[4096];
    ch_buf ct, pef;
    ch_hfs_file *files = NULL;
    size_t n_files, i;
    unsigned found = 0;

    snprintf(path, sizeof path, "%s%s", GOLDENPATCH_SOURCE_ROOT, INSTALL_ASSET);
    ch_hfs_open(path, &v);
    if (ch_read_file(path, &img) != 0)
        ch_die("cannot read %s", path);
    memset(&in, 0, sizeof in);
    in.system_dir = mode == PL_WRONG_PEF ? bad_dir("PlaceholderPanels.pef") : OWN_DIR;
    if (mode == PL_CLASH) { /* a folder "TEXT" where the panel "Text" would go */
        uint32_t system, panels;
        ch_buf_init(&ct);
        ch_hfs_read_fork_buf(&v, &img, v.ct_exts, v.ct_fl_sz, &ct);
        system = ch_hcopy_child_folder(&ct, 2, "Mac OS Folder");
        panels = ch_hcopy_child_folder(&ct, system, "Control Panels");
        ch_buf_free(&ct);
        if (panels == 0)
            panels = ch_hcopy_add_folder(&img, &v, system, "Control Panels", 0, 0);
        ch_hcopy_add_folder(&img, &v, panels, "TEXT", 0, 0);
    }
    if (mode == PL_NO_ROOM)
        ch_wr16(img.p + v.hfs_base + 1024 + 34, 100); /* drFreeBks: less than the 23 files need */
    ch_stage4b_test_run_op("placeholder_panels_install", &img, &v, &in);
    if (mode == PL_TWICE)
        ch_stage4b_test_run_op("placeholder_panels_install", &img, &v, &in);

    ch_buf_init(&ct);
    ch_buf_init(&pef);
    if (ch_read_file(OWN_DIR "/PlaceholderPanels.pef", &pef) != 0)
        ch_die("cannot read the canonical program");
    ch_hfs_read_fork_buf(&v, &img, v.ct_exts, v.ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    for (i = 0; i < n_files; i++)
        if (strstr(files[i].path, PL_PANELS) != NULL && files[i].d_lg_len == pef.len)
            found++;
    if (found != 23) {
        fprintf(stderr, "placeholder panels: %u files, not 23\n", found);
        return;
    }
    if (!pl_panel_ok(&img, &v, files, n_files, ":" PL_PANELS "File Sharing", "CpFS", "File Sharing", "ae57831212acc7d3840eb995682d9946b2ccf46afa2b0bae5ec4b12f83b903a0",
                     &pef) ||
        !pl_panel_ok(&img, &v, files, n_files, ":" PL_PANELS "QuickTime\xE2\x84\xA2 Settings", "CpQT",
                     "QuickTime Settings", "09f3d07a8192b97ea388af14ad5ba4e466c11580899e71841e8d75f636c2ecca", &pef)) {
        fprintf(stderr, "placeholder panels: a panel is not as it should be\n");
        return;
    }
    char disk[64], check[sizeof GOLDENPATCH_TEST_HFSCHECK + 80];
    snprintf(disk, sizeof disk, "gp_placeholder_panels_%d.img", mode); /* one file per case: ctest runs them at the same time */
    snprintf(check, sizeof check, "\"%s\" %s", GOLDENPATCH_TEST_HFSCHECK, disk);
    if (ch_write_file(disk, img.p, img.len) != 0)
        ch_die("cannot write the disk for hfscheck");
    if (system(check) != 0) {
        fprintf(stderr, "placeholder panels: hfscheck does not find the disk clean\n");
        return;
    }
    remove(disk);
    g_hook_returned = 1;
}

static void case_plinst_ok(void) { placeholder_run(PL_OK); }
static void case_plinst_twice(void) { placeholder_run(PL_TWICE); }
static void case_plinst_wrong_pef(void) { placeholder_run(PL_WRONG_PEF); }
static void case_plinst_clash(void) { placeholder_run(PL_CLASH); }
static void case_plinst_no_room(void) { placeholder_run(PL_NO_ROOM); }

/* ------------------------------------------------------------------ small_panels_install, on the B2 source disk
 * after the 23 placeholders: all eleven there with their programs, the placeholders untouched, clean by hfscheck. */
static void small_panels_run(int mode)
{
    static const char *const panels[11][2] = {
        { "Extensions Manager", "ExtensionsManager.pef" }, { "Mouse", "MousePanel.pef" },
        { "General Controls", "GeneralControls.pef" }, { "Launcher", "LauncherPanel.pef" },
        { "ColorSync", "ColorSyncPanel.pef" }, { "Date & Time", "DateTimePanel.pef" },
        { "Keyboard", "KeyboardPanel.pef" }, { "Memory", "MemoryPanel.pef" },
        { "File Synchronization", "FileSyncPanel.pef" }, { "Appearance", "AppearancePanel.pef" },
        { "Map", "MapPanel.pef" },
    };
    static ch_buf img;
    static ch_hfs v;
    ch_stage4b_inputs in;
    char path[4096], name[4096];
    ch_buf ct, pef, data;
    ch_hfs_file *files = NULL;
    size_t n_files, i;

    snprintf(path, sizeof path, "%s%s", GOLDENPATCH_SOURCE_ROOT, INSTALL_ASSET);
    ch_hfs_open(path, &v);
    if (ch_read_file(path, &img) != 0)
        ch_die("cannot read %s", path);
    memset(&in, 0, sizeof in);
    in.system_dir = OWN_DIR;
    ch_stage4b_test_run_op("placeholder_panels_install", &img, &v, &in);
    if (mode == PL_WRONG_PEF)
        in.system_dir = bad_dir("ExtensionsManager.pef");
    if (mode == PL_NO_ROOM)
        ch_wr16(img.p + v.hfs_base + 1024 + 34, 17); /* drFreeBks: less than the eleven files with two forks */
    ch_stage4b_test_run_op("small_panels_install", &img, &v, &in);
    if (mode == PL_TWICE)
        ch_stage4b_test_run_op("small_panels_install", &img, &v, &in);

    ch_buf_init(&ct);
    ch_hfs_read_fork_buf(&v, &img, v.ct_exts, v.ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    for (i = 0; i < 11; i++) {
        const ch_hfs_file *f;

        snprintf(name, sizeof name, ":" PL_PANELS "%s", panels[i][0]);
        f = ch_hfs_find(files, n_files, name);
        snprintf(name, sizeof name, OWN_DIR "/%s", panels[i][1]);
        ch_buf_init(&pef);
        ch_buf_init(&data);
        if (ch_read_file(name, &pef) != 0)
            ch_die("cannot read %s", name);
        ch_hfs_read_fork_buf(&v, &img, f->d_exts, f->d_lg_len, &data);
        if (data.len != pef.len || memcmp(data.p, pef.p, pef.len) != 0 || f->r_lg_len == 0) {
            fprintf(stderr, "small panels: %s is not as it should be\n", panels[i][0]);
            return;
        }
    }
    if (ch_hfs_find(files, n_files, ":" PL_PANELS "File Sharing") == NULL) {
        fprintf(stderr, "small panels: a placeholder is gone\n");
        return;
    }
    char disk[64], check[sizeof GOLDENPATCH_TEST_HFSCHECK + 80];
    snprintf(disk, sizeof disk, "gp_small_panels_%d.img", mode); /* one file per case: ctest runs them at the same time */
    snprintf(check, sizeof check, "\"%s\" %s", GOLDENPATCH_TEST_HFSCHECK, disk);
    if (ch_write_file(disk, img.p, img.len) != 0)
        ch_die("cannot write the disk for hfscheck");
    if (system(check) != 0) {
        fprintf(stderr, "small panels: hfscheck does not find the disk clean\n");
        return;
    }
    remove(disk);
    g_hook_returned = 1;
}

static void case_smallinst_ok(void) { small_panels_run(PL_OK); }
static void case_smallinst_twice(void) { small_panels_run(PL_TWICE); }
static void case_smallinst_wrong_pef(void) { small_panels_run(PL_WRONG_PEF); }
static void case_smallinst_no_room(void) { small_panels_run(PL_NO_ROOM); }

/* ------------------------------------------------------------------ apple_menu_control_panels_alias, on the B2
 * source disk after the placeholder panels made its "Control Panels" folder. */
enum { AM_OK, AM_AGAIN, AM_USER_FOLDER, AM_NO_ROOM, AM_NO_PANELS };

/* The alias file and its record, read field by field, against what the image itself says. */
static int am_alias_ok(const ch_buf *img, const ch_hfs *v, const char *volume)
{
    ch_buf ct, rsrc;
    ch_hfs_file *files = NULL;
    const ch_hfs_file *f;
    const uint8_t *d, *r = NULL;
    size_t n_files, len = 0, vlen = strlen(volume);
    uint32_t system, panels;
    char path[96];

    ch_buf_init(&ct);
    ch_buf_init(&rsrc);
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    f = ch_hfs_find(files, n_files, ":Mac OS Folder:Apple Menu Items:Control Panels");
    system = ch_hcopy_child_folder(&ct, 2, "Mac OS Folder");
    panels = ch_hcopy_child_folder(&ct, system, "Control Panels");
    d = ct.p + (size_t)f->leaf_node * 512 + f->data_off;
    if (f->d_lg_len != 0 || memcmp(d + 4, "dropMACS", 8) != 0 || ch_rd16(d + 12) != 0x8100)
        return 0;
    ch_hfs_read_fork_buf(v, img, f->r_exts, f->r_lg_len, &rsrc);
    if (ch_rsrc_get(rsrc.p, rsrc.len, "alis", 0, &r, &len) != 1 || len < 150 || ch_rd16(r + 4) != len)
        return 0;
    snprintf(path, sizeof path, "%s:Mac OS Folder:Control Panels", volume);
    return ch_rd16(r + 6) == 2 && ch_rd16(r + 8) == 1 && r[10] == vlen && memcmp(r + 11, volume, vlen) == 0 &&
           memcmp(r + 38, img->p + v->hfs_base + 1024 + 2, 4) == 0 && ch_rd16(r + 42) == 0x4244 &&
           ch_rd32(r + 46) == system && r[50] == 14 && memcmp(r + 51, "Control Panels", 14) == 0 &&
           ch_rd32(r + 114) == panels &&
           ch_rd32(r + 118) == ch_rd32(ct.p + ch_hcopy_folder_record(&ct, panels) + 10) &&
           ch_rd16(r + len - 4) == 0xFFFF && ch_rd16(r + len - 2) == 0 &&
           /* the full path, tag 2, ends the record before the terminator (padded to even) */
           memcmp(r + len - 4 - (strlen(path) + (strlen(path) & 1)), path, strlen(path)) == 0;
}

/* "Control Panels" in Mac OS Folder gets another last letter in its leaf record. */
static void am_rename_panels(ch_buf *img, ch_hfs *v)
{
    ch_buf ct;
    uint8_t key[19];
    size_t i;
    unsigned done = 0;

    ch_buf_init(&ct);
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, &ct);
    ch_wr32(key, ch_hcopy_child_folder(&ct, 2, "Mac OS Folder"));
    memcpy(key + 4, "\x0e" "Control Panels", 15);
    for (i = 0; i + sizeof key <= ct.len; i++)
        if (memcmp(ct.p + i, key, sizeof key) == 0) {
            ct.p[i + sizeof key - 1] = 'z';
            done++;
        }
    if (done == 0)
        ch_die("no \"Control Panels\" record to rename");
    ch_hfs_write_fork(v, img, v->ct_exts, ct.p, ct.len);
    ch_buf_free(&ct);
}

static void apple_alias_run(int mode)
{
    static const char renamed[] = "A disk named by its owner"; /* any volume name */
    static ch_buf img;
    static ch_hfs v;
    ch_stage4b_inputs in;
    char path[4096];
    ch_buf ct, before;
    uint8_t name[28];
    uint8_t *m;

    snprintf(path, sizeof path, "%s%s", GOLDENPATCH_SOURCE_ROOT, INSTALL_ASSET);
    ch_hfs_open(path, &v);
    if (ch_read_file(path, &img) != 0)
        ch_die("cannot read %s", path);
    memset(&in, 0, sizeof in);
    in.system_dir = OWN_DIR;
    ch_stage4b_test_run_op("placeholder_panels_install", &img, &v, &in);
    if (mode == AM_NO_PANELS)
        am_rename_panels(&img, &v); /* as a user who renamed the folder would leave it */
    m = img.p + v.hfs_base + 1024;
    if (mode == AM_NO_ROOM)
        ch_wr16(m + 34, 0); /* drFreeBks */
    if (mode == AM_USER_FOLDER) {
        uint32_t system, menu;

        ch_buf_init(&ct);
        ch_hfs_read_fork_buf(&v, &img, v.ct_exts, v.ct_fl_sz, &ct);
        system = ch_hcopy_child_folder(&ct, 2, "Mac OS Folder");
        menu = ch_hcopy_child_folder(&ct, system, "Apple Menu Items");
        ch_buf_free(&ct);
        (void)ch_hcopy_add_folder(&img, &v, menu, "control panels", 1, 1); /* HFS takes it for the same name */
    }
    memcpy(name, m + 36, sizeof name);
    if (mode == AM_OK) {
        m[36] = (uint8_t)(sizeof renamed - 1);
        memcpy(m + 37, renamed, sizeof renamed - 1);
    }
    ch_buf_init(&before);
    if (mode == AM_USER_FOLDER)
        ch_buf_put(&before, img.p, img.len);
    ch_stage4b_test_run_op("apple_menu_control_panels_alias", &img, &v, &in);
    if (mode == AM_AGAIN) {
        ch_buf_put(&before, img.p, img.len);
        ch_stage4b_test_run_op("apple_menu_control_panels_alias", &img, &v, &in);
    }
    if (mode == AM_USER_FOLDER || mode == AM_AGAIN) {
        if (before.len != img.len || memcmp(before.p, img.p, img.len) != 0) {
            fprintf(stderr, "apple menu alias: an item of that name was not left alone\n");
            return;
        }
    }
    if (mode == AM_OK) {
        if (!am_alias_ok(&img, &v, renamed)) {
            fprintf(stderr, "apple menu alias: the alias is not as it should be\n");
            return;
        }
        memcpy(m + 36, name, sizeof name);
    }
    char disk[64], check[sizeof GOLDENPATCH_TEST_HFSCHECK + 80];
    snprintf(disk, sizeof disk, "gp_apple_alias_%d.img", mode); /* one file per case: ctest runs them at the same time */
    snprintf(check, sizeof check, "\"%s\" %s", GOLDENPATCH_TEST_HFSCHECK, disk);
    if (ch_write_file(disk, img.p, img.len) != 0)
        ch_die("cannot write the disk for hfscheck");
    if (system(check) != 0) {
        fprintf(stderr, "apple menu alias: hfscheck does not find the disk clean\n");
        return;
    }
    remove(disk);
    g_hook_returned = 1;
}

static void case_amalias_ok(void) { apple_alias_run(AM_OK); }
static void case_amalias_again(void) { apple_alias_run(AM_AGAIN); }
static void case_amalias_user_folder(void) { apple_alias_run(AM_USER_FOLDER); }
static void case_amalias_no_room(void) { apple_alias_run(AM_NO_ROOM); }
static void case_amalias_no_panels(void) { apple_alias_run(AM_NO_PANELS); }

/* ------------------------------------------------------------------ old_monitors_panel_remove, on the B2 source
 * disk after sounds_monitors_install: Apple's panel gone and clean by hfscheck (mode 0), a second run changes
 * nothing (1), a panel that is not D11E4's stays (2); without ours it refuses (3). */
static void old_panel_run(int mode)
{
    static ch_buf img;
    static ch_hfs v;
    ch_stage4b_inputs in;
    char path[4096];
    ch_buf ct, before;
    ch_hfs_file *files = NULL;
    size_t n_files, i, n_before;
    int old = 0, ours = 0;

    snprintf(path, sizeof path, "%s%s", GOLDENPATCH_SOURCE_ROOT, INSTALL_ASSET);
    ch_hfs_open(path, &v);
    if (ch_read_file(path, &img) != 0)
        ch_die("cannot read %s", path);
    memset(&in, 0, sizeof in);
    in.system_dir = OWN_DIR;
    if (mode != 3)
        ch_stage4b_test_run_op("sounds_monitors_install", &img, &v, &in);

    ch_buf_init(&ct);
    ch_hfs_read_fork_buf(&v, &img, v.ct_exts, v.ct_fl_sz, &ct);
    n_before = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    if (mode == 2) {
        const ch_hfs_file *f = ch_hfs_find(files, n_before, ":Mac OS 8 Applications:MonitorsCP.ppc");
        img.p[v.ab_base + (size_t)f->d_exts[0] * v.dr_al_blk_siz] ^= 1u;
    }
    ch_hfs_free_catalog(files, n_before);
    ch_stage4b_test_run_op("old_monitors_panel_remove", &img, &v, &in);
    ch_buf_init(&before);
    ch_buf_put(&before, img.p, img.len);
    if (mode == 1) {
        ch_stage4b_test_run_op("old_monitors_panel_remove", &img, &v, &in);
        if (memcmp(before.p, img.p, img.len) != 0) {
            fprintf(stderr, "old panel: the second run changed the disk\n");
            return;
        }
    }

    ch_buf_free(&ct);
    ch_buf_init(&ct);
    ch_hfs_read_fork_buf(&v, &img, v.ct_exts, v.ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    for (i = 0; i < n_files; i++) {
        old += strcmp(files[i].name, "MonitorsCP.ppc") == 0;
        ours += strcmp(files[i].name, "Sounds & Monitors") == 0;
    }
    if (old != (mode == 2) || ours != 1 || n_files != n_before - (mode != 2)) {
        fprintf(stderr, "old panel: the files are not as they should be\n");
        return;
    }
    char disk[64], check[sizeof GOLDENPATCH_TEST_HFSCHECK + 80];
    snprintf(disk, sizeof disk, "gp_old_panel_%d.img", mode); /* one file per case: ctest runs them at the same time */
    snprintf(check, sizeof check, "\"%s\" %s", GOLDENPATCH_TEST_HFSCHECK, disk);
    if (ch_write_file(disk, img.p, img.len) != 0)
        ch_die("cannot write the disk for hfscheck");
    if (system(check) != 0) {
        fprintf(stderr, "old panel: hfscheck does not find the disk clean\n");
        return;
    }
    remove(disk);
    g_hook_returned = 1;
}

static void case_oldpanel_ok(void) { old_panel_run(0); }
static void case_oldpanel_twice(void) { old_panel_run(1); }
static void case_oldpanel_changed(void) { old_panel_run(2); }
static void case_oldpanel_no_ours(void) { old_panel_run(3); }

/* ------------------------------------------------------------------ palettes_unlock_ctable (F-74)
 * A synthetic Palettes data fork: section 0 (code) at container offset 0x80, 0x5000 B, a word pattern that
 * differs everywhere, with `b +0x1E4` at code+0x47C4. The real SHA-256 cannot be matched, so the cases give the
 * fork's own hash (input) and the hash of the expected fork (output). No Apple bytes are in this test. */
#define PU_CODE_OFF 0x80u
#define PU_CODE_LEN 0x5000u
#define PU_SITE 0x47C4u

static void pu_fork(ch_buf *b, uint32_t word)
{
    size_t i;
    ch_buf_init(b);
    ch_buf_zero(b, PU_CODE_OFF + PU_CODE_LEN);
    memcpy(b->p, "Joy!peffpwpc", 12);
    put16(b->p + 32, 1);
    put16(b->p + 34, 1);
    ae_sechdr(b->p + 40, PU_CODE_LEN, PU_CODE_LEN, PU_CODE_LEN, PU_CODE_OFF, 0);
    for (i = 0; i < PU_CODE_LEN; i += 4)
        put32(b->p + PU_CODE_OFF + i, 0x60000000u + (uint32_t)i);
    put32(b->p + PU_CODE_OFF + PU_SITE, word);
}

/* bad: 1 = wrong input hash, 2 = other word at the site, 3 = result pinned to another hash, 4 = patch twice */
static void pu_run(int bad)
{
    ch_buf b, e;
    char sha_in[65], sha_out[65];

    pu_fork(&b, bad == 2 ? 0x480001E0u : 0x480001E4u);
    pu_fork(&e, 0x480001D8u);
    ch_sha256_hex(b.p, b.len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    if (bad == 3)
        memset(sha_out, '0', 64);
    ch_stage4b_test_palettes_unlock(&b, bad == 1 ? NULL : sha_in, sha_out);
    if (bad == 4) {
        ch_sha256_hex(b.p, b.len, sha_in); /* the patched file is the new "input" */
        ch_stage4b_test_palettes_unlock(&b, sha_in, sha_out);
    }
    if (b.len != e.len || memcmp(b.p, e.p, e.len) != 0) {
        fprintf(stderr, "palunlock: the result is not the expected fork\n");
        return;
    }
    g_hook_returned = 1;
}

static void case_palunlock_patch_ok(void) { pu_run(0); }
static void case_palunlock_wrong_hash(void) { pu_run(1); }
static void case_palunlock_wrong_word(void) { pu_run(2); }
static void case_palunlock_wrong_result(void) { pu_run(3); }
static void case_palunlock_twice(void) { pu_run(4); }

/* the two branch words mean what the operation says: old to code+0x49A8, new to code+0x499C */
static void case_palunlock_branch_words(void)
{
    if (kt_branch(PU_SITE, 0x49A8u, 0) != 0x480001E4u || kt_branch(PU_SITE, 0x499Cu, 0) != 0x480001D8u) {
        fprintf(stderr, "palunlock: branch words\n");
        return;
    }
    g_hook_returned = 1;
}

/* The operation on the B2 source disk: only Palettes changes, by one byte, and the disk is clean by hfscheck.
 * runs = 2: the second run must refuse. */
static void pu_real(int runs)
{
    static ch_buf img, orig;
    static ch_hfs v;
    ch_stage4b_inputs in;
    char path[4096];
    char disk[64], check[sizeof GOLDENPATCH_TEST_HFSCHECK + 80];
    size_t i, diff = 0;

    snprintf(path, sizeof path, "%s%s", GOLDENPATCH_SOURCE_ROOT, INSTALL_ASSET);
    ch_hfs_open(path, &v);
    if (ch_read_file(path, &img) != 0)
        ch_die("cannot read %s", path);
    ch_buf_init(&orig);
    ch_buf_put(&orig, img.p, img.len);
    memset(&in, 0, sizeof in);
    ch_stage4b_test_run_op("palettes_unlock_ctable", &img, &v, &in);
    if (runs == 2)
        ch_stage4b_test_run_op("palettes_unlock_ctable", &img, &v, &in);
    for (i = 0; i < img.len && i < orig.len; i++)
        diff += img.p[i] != orig.p[i];
    if (img.len != orig.len || diff != 1) {
        fprintf(stderr, "palunlock: %lu bytes of the disk changed (expected 1)\n", (unsigned long)diff);
        return;
    }
    snprintf(disk, sizeof disk, "gp_palunlock_%d.img", runs);
    snprintf(check, sizeof check, "\"%s\" %s", GOLDENPATCH_TEST_HFSCHECK, disk);
    if (ch_write_file(disk, img.p, img.len) != 0)
        ch_die("cannot write the disk for hfscheck");
    if (system(check) != 0) {
        fprintf(stderr, "palunlock: hfscheck does not find the disk clean\n");
        return;
    }
    remove(disk);
    g_hook_returned = 1;
}

static void case_palunlock_real_ok(void) { pu_real(1); }
static void case_palunlock_real_twice(void) { pu_real(2); }

/* ------------------------------------------------------------------ disk_rest (B4 batch 14). On the B2 source disk
 * (PowerServer is D11E4's there, so power_family_install runs first) and on the pm7500 golden. */
#define GOLDEN_ASSET "/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img"

/* The file record at the end of suffix, with the catalog it was read from. */
static ch_hfs_file dr_file(const ch_buf *img, const ch_hfs *v, const char *suffix, ch_buf *ct)
{
    ch_hfs_file *files = NULL, found;
    size_t i, n, sl = strlen(suffix), hits = 0;

    memset(&found, 0, sizeof found);
    ch_buf_init(ct);
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, ct);
    n = ch_hfs_parse_catalog(ct->p, ct->len, &files);
    for (i = 0; i < n; i++) {
        size_t pl = strlen(files[i].path);
        if (pl >= sl && strcmp(files[i].path + pl - sl, suffix) == 0) {
            found = files[i];
            found.path = found.name = NULL;
            hits++;
        }
    }
    ch_hfs_free_catalog(files, n);
    if (hits != 1)
        ch_die("test: %lu files end in %s", (unsigned long)hits, suffix);
    return found;
}

/* ------------------------------------------------------------------ sound_input_install.
 * The wrong-hash case runs on made-up bytes. The others start from copies of SoundBundle's two forks under
 * build/snd (not in the repository), taken through the three patches before this one, and are skipped without
 * them. The operation on a whole disk is run by the full-build tests (test_goldenpatch_moved_file.c,
 * test_goldenpatch_partial_cleanup.c). */
static void case_sbinput_wrong_hash(void)
{
    ch_buf d, r;

    ch_buf_init(&d);
    ch_buf_zero(&d, 0x1000);
    ch_buf_init(&r);
    ch_buf_zero(&r, 0x100);
    ch_stage4b_test_sound_input_patch(&d, &r, NULL, NULL, NULL, NULL);
    g_hook_returned = 1;
}

/* One shell of the patched code run with the table slot holding 0 (no library): the words it may use. Returns 0
 * when it reaches blr; *r3 is the result, *stored what was written through r3. */
static int sbi_run(const uint8_t *code, size_t len, uint32_t at, uint32_t *r3, uint32_t *stored)
{
    uint32_t r0 = 0, r11 = 0, r12 = 0, pointer = *r3;
    int steps, eq = 0;

    for (steps = 0; steps < 64 && (size_t)at + 4 <= len; steps++, at += 4) {
        uint32_t w = ch_rd32(code + at), imm = w & 0xFFFFu;

        if (w == 0x4E800020u)
            return 0;
        if ((w >> 16) == 0x3960u)
            r11 = imm; /* li r11 */
        else if ((w >> 16) == 0x3800u)
            r0 = (uint32_t)(int32_t)(int16_t)imm; /* li r0 */
        else if ((w >> 26) == 18u)
            at += ((w & 0x03FFFFFCu) | ((w & 0x02000000u) ? 0xFC000000u : 0u)) - 4u; /* b */
        else if ((w >> 16) == 0x3D82u || (w >> 16) == 0x818Cu)
            r12 = 0; /* addis r12,r2 / lwz r12,n(r12): the slot */
        else if (w == 0x2C0C0000u)
            eq = r12 == 0;
        else if ((w >> 16) == 0x2C0Bu)
            eq = r11 == imm;
        else if ((w >> 16) == 0x4182u)
            at += eq ? (imm & 0xFFFCu) - 4u : 0u; /* beq */
        else if (w == 0x7C030378u)
            *r3 = r0;
        else if ((w >> 16) == 0x3D80u)
            r12 = imm << 16;
        else if ((w >> 16) == 0x618Cu)
            r12 |= imm;
        else if (w == 0x91830000u && *r3 == pointer)
            *stored = r12;
        else if ((w >> 16) == 0x3C60u)
            *r3 = imm << 16;
        else if ((w >> 16) == 0x6063u)
            *r3 |= imm;
        else
            return 1;
    }
    return 1;
}

/* mode 0 the patch and what every shell answers without the library, 1 a changed shell, 2 twice */
static void sbi_real(const char *name, int mode)
{
    static const uint32_t at[22] = { 0xFA74u, 0xFAD4u, 0xFB30u, 0xFB98u, 0xFBFCu, 0xFC58u, 0xFCB4u, 0xFD18u,
                                     0xFD78u, 0xFDD8u, 0xFE34u, 0xFEB0u, 0xFF14u, 0xFF78u, 0xFFE0u, 0xF5C8u,
                                     0xF628u, 0xF938u, 0xF8E4u, 0xF9A8u, 0xFA0Cu, 0x107D4u };
    ch_buf d, r, out;
    char sha[65];
    uint32_t code_off, i;

    if (!fbb20_read_pair(name, "/build/snd/SoundBundle.data", "/build/snd/SoundBundle.rsrc", &d, &r))
        return;
    ch_stage4b_test_sound_component_patch(&d, &r, NULL, NULL, &out);
    ch_stage4b_test_sound_shared_patch(&out, &r, NULL, NULL, NULL, NULL);
    ch_stage4b_test_sound_rate_patch(&out, &r, NULL, NULL, NULL, NULL);
    code_off = ch_rd32(out.p + 40 + 20);
    if (mode == 1) {
        out.p[code_off + 0x107D4u + 3] ^= 0x01;
        ch_sha256_hex(out.p, out.len, sha);
    }
    ch_stage4b_test_sound_input_patch(&out, &r, mode == 1 ? sha : NULL, NULL, NULL, NULL);
    if (mode == 2)
        ch_stage4b_test_sound_input_patch(&out, &r, NULL, NULL, NULL, NULL);
    code_off = ch_rd32(out.p + 40 + 20);
    for (i = 0; i < 22u; i++) {
        uint32_t r3 = 0x1000u, stored = 0;
        uint32_t want = i == 2u ? 0xFFFFFF23u /* -221 */ : i == 17u ? 0x1000u : i == 18u ? 0x01048000u
                                                                                    : 0xFFFF8000u;
        if (sbi_run(out.p + code_off, out.len - code_off, at[i], &r3, &stored) || r3 != want ||
            stored != (i == 17u ? 0x01048000u : 0u)) {
            fprintf(stderr, "sound input: shell %u answers 0x%x (0x%x)\n", (unsigned)i, (unsigned)r3,
                    (unsigned)stored);
            return;
        }
    }
    g_hook_returned = 1;
}

static void case_sbinput_real_ok(void) { sbi_real("sbinput_real_ok", 0); }
static void case_sbinput_wrong_shell(void) { sbi_real("sbinput_wrong_shell", 1); }
static void case_sbinput_twice(void) { sbi_real("sbinput_twice", 2); }

static void dr_fork(const ch_buf *img, const ch_hfs *v, const char *suffix, int resource, ch_buf *out)
{
    ch_buf ct;
    ch_hfs_file f = dr_file(img, v, suffix, &ct);

    ch_hfs_read_fork_buf(v, img, resource ? f.r_exts : f.d_exts, resource ? f.r_lg_len : f.d_lg_len, out);
    ch_buf_free(&ct);
}

/* Change the first byte of a file's data fork in the image. */
static void dr_spoil(ch_buf *img, const ch_hfs *v, const char *suffix)
{
    ch_buf ct;
    ch_hfs_file f = dr_file(img, v, suffix, &ct);

    img->p[v->hfs_base + (size_t)v->dr_al_bl_st * 512 + (size_t)f.d_exts[0] * v->dr_al_blk_siz] ^= 1;
    ch_buf_free(&ct);
}

static int dr_same(const ch_buf *a, const ch_buf *b)
{
    return a->len == b->len && memcmp(a->p, b->p, a->len) == 0;
}

/* 1 if the disk is as disk_rest leaves it. */
static int dr_installed(const ch_buf *img, const ch_hfs *v)
{
    ch_buf plugin, ours, server, own_server, apple, apple_rsrc, rsrc, ct;
    const uint8_t *a = NULL, *b = NULL;
    size_t an = 0, bn = 0;
    ch_hfs_file f;
    int16_t id;
    char sha[65];

    dr_fork(img, v, ":Hardware Support:BSSCSIDisk", 0, &plugin);
    dr_fork(img, v, ":Hardware Support:BSSCSIDisk", 1, &rsrc);
    dr_fork(img, v, ":Hardware Support:PowerServer", 0, &server);
    dr_fork(img, v, ":System Libraries:BSSCSIDiskApple", 0, &apple);
    dr_fork(img, v, ":System Libraries:BSSCSIDiskApple", 1, &apple_rsrc);
    if (ch_read_file(OWN_DIR "/BSDiskRest.pef", &ours) != 0 ||
        ch_read_file(OWN_DIR "/PowerServer.pef", &own_server) != 0)
        ch_die("test: cannot read the canonical files");
    if (!dr_same(&plugin, &ours) || !dr_same(&server, &own_server))
        return 0;
    ch_sha256_hex(apple.p, apple.len, sha);
    if (apple.len != 17648 || strncmp(sha, "677f9c3a79d70b84", 16) != 0)
        return 0;
    for (id = 1; id <= 2; id++) /* 'vers' kept */
        if (ch_rsrc_get(rsrc.p, rsrc.len, "vers", id, &a, &an) != 1 ||
            ch_rsrc_get(apple_rsrc.p, apple_rsrc.len, "vers", id, &b, &bn) != 1 || an != bn || memcmp(a, b, an) != 0)
            return 0;
    if (ch_rsrc_get(rsrc.p, rsrc.len, "cfrg", 0, &a, &an) != 1 ||
        ch_rsrc_get(apple_rsrc.p, apple_rsrc.len, "cfrg", 0, &b, &bn) != 1)
        return 0;
    /* the original's list, the member 4 bytes longer (length at 72, name at 74) */
    if (an != 88 || bn != 92 || memcmp(a, b, 73) != 0 || b[73] != 60 || b[74] != 15 ||
        memcmp(b + 75, "BSSCSIDiskApple\0\0", 17) != 0)
        return 0;
    f = dr_file(img, v, ":System Libraries:BSSCSIDiskApple", &ct);
    return memcmp(ct.p + (size_t)f.leaf_node * 512 + f.data_off + 4, "maxbmaxx", 8) == 0;
}

enum { DR_OK, DR_TWICE, DR_NO_POWER, DR_UNKNOWN, DR_WRONG_PEF, DR_NO_DIR, DR_PART, DR_NO_ROOM, DR_GOLDEN };

static void disk_rest_run(int mode)
{
    static ch_buf img, before;
    static ch_hfs v;
    ch_stage4b_inputs in;
    char path[4096];

    snprintf(path, sizeof path, "%s%s", GOLDENPATCH_SOURCE_ROOT, mode == DR_GOLDEN ? GOLDEN_ASSET : INSTALL_ASSET);
    ch_hfs_open(path, &v);
    if (ch_read_file(path, &img) != 0)
        ch_die("cannot read %s", path);
    memset(&in, 0, sizeof in);
    in.system_dir = OWN_DIR;
    if (mode != DR_NO_POWER && mode != DR_GOLDEN)
        ch_stage4b_test_run_op("power_family_install", &img, &v, &in);
    if (mode == DR_UNKNOWN)
        dr_spoil(&img, &v, ":Hardware Support:BSSCSIDisk");
    if (mode == DR_WRONG_PEF)
        in.system_dir = bad_dir("BSDiskRest.pef");
    if (mode == DR_NO_DIR)
        in.system_dir = NULL;
    if (mode == DR_NO_ROOM)
        ch_wr16(img.p + v.hfs_base + 1024 + 34, 0); /* drFreeBks */
    ch_stage4b_test_run_op("disk_rest", &img, &v, &in);
    if (mode == DR_PART)
        dr_spoil(&img, &v, ":System Libraries:BSSCSIDiskApple");
    ch_buf_init(&before);
    ch_buf_put(&before, img.p, img.len);
    if (mode == DR_TWICE || mode == DR_PART)
        ch_stage4b_test_run_op("disk_rest", &img, &v, &in);
    if (!dr_same(&before, &img) || !dr_installed(&img, &v)) {
        fprintf(stderr, "disk_rest: the disk is not as it should be\n");
        return;
    }
    g_hook_returned = 1;
}

static void case_diskrest_ok(void) { disk_rest_run(DR_OK); }
static void case_diskrest_twice(void) { disk_rest_run(DR_TWICE); }
static void case_diskrest_no_power(void) { disk_rest_run(DR_NO_POWER); }
static void case_diskrest_unknown(void) { disk_rest_run(DR_UNKNOWN); }
static void case_diskrest_wrong_pef(void) { disk_rest_run(DR_WRONG_PEF); }
static void case_diskrest_no_dir(void) { disk_rest_run(DR_NO_DIR); }
static void case_diskrest_part(void) { disk_rest_run(DR_PART); }
static void case_diskrest_no_room(void) { disk_rest_run(DR_NO_ROOM); }
static void case_diskrest_golden_ok(void) { disk_rest_run(DR_GOLDEN); }

/* ------------------------------------------------------------------ shutdown_helper_install and
 * finder_shutdown_asks (F-58). The real Finder data fork is a scratch copy that is not in the repository: those
 * cases pass with a SKIP line where it is absent. mode 0: the reference; 1: wrong input; 2: one changed word the
 * patch checks, hash taken as given; 3: wrong result hash; 4: patched twice. */
static void finder_shutdown_run(const char *name, int mode)
{
    ch_buf d, r, out, again;
    char sha[65];
    uint32_t code;

    if (!fbb20_read_pair(name, "/build/b12ops/Finder_f58_in.data", "/build/b12ops/Finder_f58_out.data", &d, &r))
        return;
    if (mode == 1)
        d.p[d.len - 1] ^= 1;
    if (mode == 2) {
        code = ch_rd32(d.p + 40 + 20);
        ch_wr32(d.p + code + 0x32680u, 0x60000000u);
    }
    ch_sha256_hex(d.p, d.len, sha);
    ch_stage4b_test_finder_shutdown(&d, mode == 2 ? sha : NULL,
                                    mode == 3 ? "0000000000000000000000000000000000000000000000000000000000000000" : NULL,
                                    &out);
    if (mode == 4)
        ch_stage4b_test_finder_shutdown(&out, NULL, NULL, &again);
    if (out.len != r.len || memcmp(out.p, r.p, out.len) != 0) {
        fprintf(stderr, "%s: not the bytes of the reference\n", name);
        return;
    }
    g_hook_returned = 1;
}
static void case_shutfnd_real_ok(void) { finder_shutdown_run("shutfnd_real_ok", 0); }
static void case_shutfnd_wrong_hash(void) { finder_shutdown_run("shutfnd_wrong_hash", 1); }
static void case_shutfnd_wrong_call(void) { finder_shutdown_run("shutfnd_wrong_call", 2); }
static void case_shutfnd_wrong_result(void) { finder_shutdown_run("shutfnd_wrong_result", 3); }
static void case_shutfnd_twice(void) { finder_shutdown_run("shutfnd_twice", 4); }
static void case_shutinst_ok(void) { install_run("shutdown_helper_install", OWN_DIR, 1); }
static void case_shutinst_twice(void) { install_run("shutdown_helper_install", OWN_DIR, 2); }
static void case_shutinst_wrong_pef(void)
{
    install_run("shutdown_helper_install", bad_dir("ShutdownHelper.pef"), 1);
}
static void case_shutfnd_no_helper(void) { install_run("finder_shutdown_asks", OWN_DIR, 1); }

/* ------------------------------------------------------------------ usb_family_install. After one run each of the
 * six files is in its folder with the canonical file's bytes as data fork and a resource fork; a second run and a
 * wrong last file are refused. */
static void case_usbinst_ok(void)
{
    static const char *const want[6][2] = {
        { ":Mac OS Folder:Hardware Support:USBOHCIPlugIn", "USBOHCIPlugIn.pef" },
        { ":Mac OS Folder:Hardware Support:USBServer", "USBServer.pef" },
        { ":Mac OS Folder:Hardware Support:USBStorage", "USBStorage.pef" },
        { ":Mac OS Folder:Hardware Support:USBKeyboard", "USBKeyboard.pef" },
        { ":Mac OS Folder:Hardware Support:USBMouse", "USBMouse.pef" },
        { ":Mac OS Folder:System Libraries:USBLib", "USBLib.pef" },
    };
    static ch_buf img;
    static ch_hfs v;
    ch_stage4b_inputs in;
    ch_hfs_file *files = NULL;
    ch_buf ct, data, pef;
    char path[4096];
    size_t n, i;

    snprintf(path, sizeof path, "%s%s", GOLDENPATCH_SOURCE_ROOT, INSTALL_ASSET);
    ch_hfs_open(path, &v);
    if (ch_read_file(path, &img) != 0)
        ch_die("cannot read %s", path);
    memset(&in, 0, sizeof in);
    in.system_dir = OWN_DIR;
    ch_stage4b_test_run_op("usb_family_install", &img, &v, &in);
    ch_buf_init(&ct);
    ch_hfs_read_fork_buf(&v, &img, v.ct_exts, v.ct_fl_sz, &ct);
    n = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    for (i = 0; i < 6; i++) {
        const ch_hfs_file *f = ch_hfs_find(files, n, want[i][0]);

        snprintf(path, sizeof path, "%s/%s", OWN_DIR, want[i][1]);
        if (ch_read_file(path, &pef) != 0)
            ch_die("cannot read %s", path);
        ch_hfs_read_fork_buf(&v, &img, f->d_exts, f->d_lg_len, &data);
        if (data.len != pef.len || memcmp(data.p, pef.p, pef.len) != 0 || f->r_lg_len == 0) {
            fprintf(stderr, "usbinst_ok: %s is not the canonical file\n", want[i][0]);
            return;
        }
        ch_buf_free(&data);
        ch_buf_free(&pef);
    }
    ch_hfs_free_catalog(files, n);
    ch_buf_free(&ct);
    g_hook_returned = 1;
}
static void case_usbinst_twice(void) { install_run("usb_family_install", OWN_DIR, 2); }
static void case_usbinst_wrong_pef(void) { install_run("usb_family_install", bad_dir("USBOHCIPlugIn.pef"), 1); }
static void case_usbinst_no_dir(void) { install_run("usb_family_install", NULL, 1); }

/* ------------------------------------------------------------------ B4 batch 19 settings: start_library_install,
 * shutdown_warning_install and navigation_documents_folder. */
enum { SL_OK, SL_TWICE, SL_WRONG_PEF };

/* Our Start library in D11E4's place, the resource fork as it was. */
static void start_install_run(int mode)
{
    static ch_buf img;
    static ch_hfs v;
    ch_stage4b_inputs in;
    char path[4096];
    ch_buf ct, data, before, after, pef;
    ch_hfs_file *files = NULL;
    const ch_hfs_file *f;
    size_t n_files;

    snprintf(path, sizeof path, "%s%s", GOLDENPATCH_SOURCE_ROOT, INSTALL_ASSET);
    ch_hfs_open(path, &v);
    if (ch_read_file(path, &img) != 0)
        ch_die("cannot read %s", path);
    memset(&in, 0, sizeof in);
    in.system_dir = mode == SL_WRONG_PEF ? bad_dir("Start.pef") : OWN_DIR;
    ch_buf_init(&ct);
    ch_buf_init(&before);
    ch_hfs_read_fork_buf(&v, &img, v.ct_exts, v.ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    f = ch_hfs_find(files, n_files, ":System Libraries:Start");
    ch_hfs_read_fork_buf(&v, &img, f->r_exts, f->r_lg_len, &before);
    ch_hfs_free_catalog(files, n_files);
    ch_buf_free(&ct);

    ch_stage4b_test_run_op("start_library_install", &img, &v, &in);
    if (mode == SL_TWICE)
        ch_stage4b_test_run_op("start_library_install", &img, &v, &in);

    ch_buf_init(&ct);
    ch_buf_init(&data);
    ch_buf_init(&after);
    ch_buf_init(&pef);
    ch_hfs_read_fork_buf(&v, &img, v.ct_exts, v.ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    f = ch_hfs_find(files, n_files, ":System Libraries:Start");
    ch_hfs_read_fork_buf(&v, &img, f->d_exts, f->d_lg_len, &data);
    ch_hfs_read_fork_buf(&v, &img, f->r_exts, f->r_lg_len, &after);
    if (ch_read_file(OWN_DIR "/Start.pef", &pef) != 0 || data.len != pef.len ||
        memcmp(data.p, pef.p, pef.len) != 0 || after.len != before.len ||
        memcmp(after.p, before.p, before.len) != 0) {
        fprintf(stderr, "start_library_install: the forks are not as they should be\n");
        return;
    }
    g_hook_returned = 1;
}
static void case_startinst_ok(void) { start_install_run(SL_OK); }
static void case_startinst_twice(void) { start_install_run(SL_TWICE); }
static void case_startinst_wrong_pef(void) { start_install_run(SL_WRONG_PEF); }

/* nvram_server_read_reply on the B2 source disk; twice: the fork is no longer D11E4's. */
static void nvreply_run(int times)
{
    static ch_buf img;
    static ch_hfs v;
    ch_stage4b_inputs in;
    char path[4096];

    snprintf(path, sizeof path, "%s%s", GOLDENPATCH_SOURCE_ROOT, INSTALL_ASSET);
    ch_hfs_open(path, &v);
    if (ch_read_file(path, &img) != 0)
        ch_die("cannot read %s", path);
    memset(&in, 0, sizeof in);
    while (times--)
        ch_stage4b_test_run_op("nvram_server_read_reply", &img, &v, &in);
    g_hook_returned = 1;
}
static void case_nvreply_real_ok(void) { nvreply_run(1); }
static void case_nvreply_twice(void) { nvreply_run(2); }

static void case_warninst_ok(void) { install_run("shutdown_warning_install", OWN_DIR, 1); }
static void case_warninst_twice(void) { install_run("shutdown_warning_install", OWN_DIR, 2); }
static void case_warninst_wrong_pef(void)
{
    install_run("shutdown_warning_install", bad_dir("ShutdownWarning.pef"), 1);
}

/* The F-05 site of Navigation (stage 4a, golden_b2s.c), which the B2 source disk does not have yet. */
static void navdocs_f05(ch_buf *img, ch_hfs *v)
{
    static const uint8_t before[12] = { 0x88, 0xc5, 0x00, 0x1f, 0x2f, 0x86, 0x00, 0x00, 0x40, 0x9e, 0x00, 0x3c };
    ch_buf ct, data;
    ch_hfs_file *files = NULL;
    const ch_hfs_file *f;
    size_t n_files, i, found = 0;

    ch_buf_init(&ct);
    ch_buf_init(&data);
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    f = ch_hfs_find(files, n_files, ":System Libraries:Navigation");
    ch_hfs_read_fork_buf(v, img, f->d_exts, f->d_lg_len, &data);
    for (i = 0; i + sizeof before <= data.len; i += 4)
        if (memcmp(data.p + i, before, sizeof before) == 0) {
            data.p[i + 8] = 0x48; /* b +0x3c */
            data.p[i + 9] = 0x00;
            found++;
        }
    if (found != 1)
        ch_die("navdocs: the F-05 site was found %u times", (unsigned)found);
    ch_hfs_write_fork(v, img, f->d_exts, data.p, data.len);
    ch_hfs_free_catalog(files, n_files);
    ch_buf_free(&data);
    ch_buf_free(&ct);
}

/* On the B2 source disk, after the Navigation patches it stands on; 1: without them; 2: twice. */
static void navdocs_run(int mode)
{
    static ch_buf img;
    static ch_hfs v;
    ch_stage4b_inputs in;
    char path[4096];

    snprintf(path, sizeof path, "%s%s", GOLDENPATCH_SOURCE_ROOT, INSTALL_ASSET);
    ch_hfs_open(path, &v);
    if (ch_read_file(path, &img) != 0)
        ch_die("cannot read %s", path);
    memset(&in, 0, sizeof in);
    if (mode != 1) {
        navdocs_f05(&img, &v);
        ch_stage4b_test_run_op("navigation_default_location", &img, &v, &in);
        ch_stage4b_test_run_op("navigation_putname_select", &img, &v, &in);
    }
    ch_stage4b_test_run_op("navigation_documents_folder", &img, &v, &in);
    if (mode == 2)
        ch_stage4b_test_run_op("navigation_documents_folder", &img, &v, &in);
    g_hook_returned = 1;
}
static void case_navdocs_real_ok(void) { navdocs_run(0); }
static void case_navdocs_unpatched(void) { navdocs_run(1); }
static void case_navdocs_twice(void) { navdocs_run(2); }

/* The wrapper run by the interpreter, with stand-ins for the five system calls. */
enum { ND_BASE = 0x60000, ND_D8 = 0x41000, ND_STACK = 0x20000, ND_RETURN = 0x123400, ND_RESULT_AT = 0x30000 };

typedef struct {
    int marker;           /* "Documents Folder On" is there */
    int docs;             /* 0: nothing called "Documents"; 1: a folder; 2: a file */
    int fail;             /* 1 FindFolder, 2 FSpDirCreate, 3 AECreateDesc */
    int made, described;
    int bad;              /* a call with wrong arguments */
} nd_world;

static nd_world g_nd;
static uint8_t g_nd_stack[0x1000], g_nd_result[16];

static int nd_name_is(ppc_cpu *c, uint32_t at, const char *want)
{
    const uint8_t *p = ppc_mem(c, at, (uint32_t)strlen(want) + 1u);
    return p && p[0] == strlen(want) && memcmp(p + 1, want, strlen(want)) == 0;
}

static void nd_call(ppc_cpu *c, uint32_t target)
{
    uint32_t a[5], result = 0, k;

    for (k = 0; k < 5; k++)
        a[k] = c->r[3 + k];
    ppc_store(c, c->r[1] + 20u, c->r[2]); /* the glue keeps r2 here */
    if (target == 0x5F034u) {             /* FindFolder(kOnSystemDisk, 'pref', false, &vref, &dir) */
        if (a[0] != 0xFFFF8000u || a[1] != 0x70726566u || a[2] != 0)
            g_nd.bad = 1;
        ppc_store_n(c, a[3], 0xFFFFu, 2);
        ppc_store(c, a[4], 42);
        result = g_nd.fail == 1 ? 0xFFFFFFD5u : 0;
    } else if (target == 0x60954u) {      /* FSMakeFSSpec(vref, dir, name, spec) */
        if (a[0] != 0xFFFFFFFFu)
            g_nd.bad = 1;
        ppc_store(c, a[3] + 2u, a[1]);
        if (a[1] == 42u && nd_name_is(c, a[2], "Documents Folder On"))
            result = g_nd.marker ? 0 : 0xFFFFFFD5u;
        else if (a[1] == 2u && nd_name_is(c, a[2], "Documents"))
            result = g_nd.docs ? 0 : 0xFFFFFFD5u;
        else
            g_nd.bad = 1;
    } else if (target == 0x5FC4Cu) {      /* FSpGetFInfo: noErr for a file only */
        result = g_nd.docs == 2 ? 0 : 0xFFFFFFD5u;
    } else if (target == 0x5F13Cu) {      /* FSpDirCreate(spec, script, &id) */
        g_nd.made++;
        ppc_store(c, a[2], 77);
        result = g_nd.fail == 2 ? 0xFFFFFFDEu : 0;
    } else if (target == 0x5F484u) {      /* AECreateDesc('fss ', spec, 70, result) */
        if (a[0] != 0x66737320u || a[2] != 70u || a[3] != ND_RESULT_AT || ppc_load(c, a[1] + 2u, 4) != 2u)
            g_nd.bad = 1;
        g_nd.described++;
        result = g_nd.fail == 3 ? 0xFFFFFF94u : 0;
    } else {
        g_nd.bad = 1;
    }
    for (k = 3; k < 13; k++) /* volatile registers are lost in a call */
        c->r[k] = 0xBAD00000u + k;
    c->r[0] = 0xBAD00000u;
    c->r[2] = 0xBAD00002u;
    c->r[3] = result;
}

/* 1: returned with the result made from "Documents"; 0: went on to the D8 body as it was entered; -1: wrong. */
static int nd_go(const uint32_t *words, uint32_t n)
{
    ppc_cpu c;
    uint32_t k, out;

    memset(&c, 0, sizeof c);
    memset(g_nd_stack, 0x5A, sizeof g_nd_stack);
    for (k = 0; k < 32; k++)
        c.r[k] = 0xDEAD0000u + k;
    c.r[1] = ND_STACK + 0x800u;
    c.r[5] = ND_RESULT_AT;
    c.lr = ND_RETURN;
    c.reg[0].base = ND_STACK;
    c.reg[0].len = (uint32_t)sizeof g_nd_stack;
    c.reg[0].p = g_nd_stack;
    c.reg[1].base = ND_RESULT_AT;
    c.reg[1].len = (uint32_t)sizeof g_nd_result;
    c.reg[1].p = g_nd_result;
    c.n_reg = 2;
    c.code = words;
    c.code_at = ND_BASE;
    c.n_code = n;
    c.local_lo = ND_BASE;
    c.local_hi = ND_BASE + 4u * n;
    c.call = nd_call;
    g_nd.made = g_nd.described = g_nd.bad = 0;
    out = ppc_run(&c, ND_BASE);
    if (c.fault || g_nd.bad || c.r[1] != ND_STACK + 0x800u || c.lr != ND_RETURN)
        return -1;
    if (out == ND_RETURN) /* r2 is restored after each call */
        return c.r[2] == 0xDEAD0002u ? 1 : -1;
    if (out == ND_D8 && c.r[3] == 0xDEAD0003u && c.r[4] == 0xDEAD0004u && c.r[5] == ND_RESULT_AT &&
        c.r[2] == 0xDEAD0002u)
        return 0;
    return -1;
}

static void case_navdocs_paths(void)
{
    /* marker, docs, failing call -> where it ends, folders made, descriptors asked */
    static const struct {
        int marker, docs, fail, want, made, described;
    } t[] = {
        { 0, 1, 0, 0, 0, 0 }, { 0, 0, 0, 0, 0, 0 }, { 1, 1, 0, 1, 0, 1 }, { 1, 0, 0, 1, 1, 1 },
        { 1, 2, 0, 0, 0, 0 }, { 1, 1, 1, 0, 0, 0 }, { 1, 0, 2, 0, 1, 0 }, { 1, 1, 3, 0, 0, 1 },
        { 1, 0, 3, 0, 1, 1 },
    };
    static uint32_t words[256];
    ch_buf body;
    uint32_t n, k;
    size_t i;

    ch_buf_init(&body);
    ch_stage4b_test_navigation_documents(ND_BASE, ND_D8, &body);
    n = (uint32_t)(body.len / 4);
    if (n > 256u)
        ch_die("the wrapper is longer than the test expects");
    for (k = 0; k < n; k++)
        words[k] = ch_rd32(body.p + 4u * k);
    ch_buf_free(&body);
    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        int got;
        memset(&g_nd, 0, sizeof g_nd);
        g_nd.marker = t[i].marker;
        g_nd.docs = t[i].docs;
        g_nd.fail = t[i].fail;
        got = nd_go(words, n);
        if (got != t[i].want || g_nd.made != t[i].made || g_nd.described != t[i].described) {
            fprintf(stderr, "navdocs_paths %u: end %d made %d described %d\n", (unsigned)i, got, g_nd.made,
                    g_nd.described);
            return;
        }
    }
    g_hook_returned = 1;
}


/* ------------------------------------------------------------------ sleep_helper_install and finder_sleep_item. The
 * scratch copies are the Finder's data fork before and after. mode as above; 2 changes a word of the F-58 code. */
static void finder_sleep_run(const char *name, int mode)
{
    ch_buf d, r, out, again;
    char sha[65];

    if (!fbb20_read_pair(name, "/build/b12ops/Finder_f58_out.data", "/build/b12ops/Finder_sleep_out.data", &d, &r))
        return;
    if (mode == 1)
        d.p[d.len - 1] ^= 1;
    if (mode == 2) {
        ch_wr32(d.p + ch_rd32(d.p + 40 + 20) + 0x184638u, 0x60000000u);
        ch_sha256_hex(d.p, d.len, sha);
    }
    ch_stage4b_test_finder_sleep(&d, mode == 2 ? sha : NULL,
                                 mode == 3 ? "0000000000000000000000000000000000000000000000000000000000000000" : NULL,
                                 &out);
    if (mode == 4)
        ch_stage4b_test_finder_sleep(&out, NULL, NULL, &again);
    if (out.len != r.len || memcmp(out.p, r.p, out.len) != 0) {
        fprintf(stderr, "%s: not the bytes of the reference\n", name);
        return;
    }
    g_hook_returned = 1;
}
static void case_sleepfnd_real_ok(void) { finder_sleep_run("sleepfnd_real_ok", 0); }
static void case_sleepfnd_wrong_hash(void) { finder_sleep_run("sleepfnd_wrong_hash", 1); }
static void case_sleepfnd_wrong_word(void) { finder_sleep_run("sleepfnd_wrong_word", 2); }
static void case_sleepfnd_wrong_result(void) { finder_sleep_run("sleepfnd_wrong_result", 3); }
static void case_sleepfnd_twice(void) { finder_sleep_run("sleepfnd_twice", 4); }
static void case_sleepinst_ok(void) { install_run("sleep_helper_install", OWN_DIR, 1); }
static void case_sleepinst_twice(void) { install_run("sleep_helper_install", OWN_DIR, 2); }
static void case_sleepinst_wrong_pef(void) { install_run("sleep_helper_install", bad_dir("SleepHelper.pef"), 1); }
static void case_sleepfnd_no_helper(void) { install_run("finder_sleep_item", OWN_DIR, 1); }

/* ------------------------------------------------------------------ finder_resolve_alias_tokens (F-70). The scratch copies
 * are the Finder's data fork before (as finder_sleep_item leaves it) and after. The appended words are written
 * out here as assembled and read back with a disassembler (not taken from stage4b.c). */
static const uint32_t fres_cave[88] = {
    0x7C0802A6U, 0x90010008U, 0xBF61FFECU, 0x9421FDE0U, 0x7C7F1B78U, 0x7C9E2378U,
    0x3C606E75U, 0x38636C6CU, 0x907F0000U, 0x38000000U, 0x901F0004U, 0x7FC3F378U,
    0x4BE8AEE9U, 0x7C7D1B78U, 0x3B800001U, 0x2C1D0000U, 0x418200E0U, 0x38610050U,
    0x7FC4F378U, 0x7F85E378U, 0x3CC02A2AU, 0x60C62A2AU, 0x38E00000U, 0x4BE8AF91U,
    0x80010050U, 0x3C60616CU, 0x60636973U, 0x7C001840U, 0x41820040U, 0x3C806F62U,
    0x60846A20U, 0x7C002040U, 0x4182008CU, 0x38610058U, 0x38810050U, 0x3CA0616CU,
    0x60A56973U, 0x4BE8A451U, 0x38610050U, 0x4BE89779U, 0x80610058U, 0x8001005CU,
    0x90610050U, 0x90010054U, 0x38600000U, 0x80810054U, 0x38A00000U, 0x38C10060U,
    0x38E100B0U, 0x4BFF1E19U, 0x80410014U, 0x7C630735U, 0x40820064U, 0x38610110U,
    0x38810066U, 0x4BE9A585U, 0x81228DACU, 0x80690000U, 0xA8810060U, 0x38A10110U,
    0x80C10062U, 0x4BEBB555U, 0x2C030000U, 0x41820044U, 0x7C641B78U, 0x7FE3FB78U,
    0x4BE8DD6DU, 0x38610050U, 0x4BE89705U, 0x3B9C0001U, 0x3BBDFFFFU, 0x4BFFFF20U,
    0x80010228U, 0x38210220U, 0x7C0803A6U, 0xBB61FFECU, 0x4E800020U, 0x38800000U,
    0x4BE7D971U, 0x60000000U, 0x3C6001F4U, 0x6063001DU, 0x38800000U, 0x4BE7D95DU,
    0x60000000U, 0x60000000U, 0x60000000U, 0x60000000U
};

static void finder_resolve_run(const char *name, int mode)
{
    ch_buf d, r, out, again;
    char sha[65];
    size_t i, co;

    if (!fbb20_read_pair(name, "/build/x1r/Finder_sleep_out.data", "/build/x1r/Finder_resolve.data", &d, &r))
        return;
    if (mode == 1)
        d.p[d.len - 1] ^= 1;
    if (mode == 2 || mode == 5) {
        ch_wr32(d.p + ch_rd32(d.p + 40 + 20) + (mode == 2 ? 0x10E38u : 0x3FDCCu), 0x60000000u);
        ch_sha256_hex(d.p, d.len, sha);
    }
    ch_stage4b_test_finder_resolve(&d, (mode == 2 || mode == 5) ? sha : NULL,
                                   mode == 3 ? "0000000000000000000000000000000000000000000000000000000000000000" : NULL,
                                   &out);
    if (mode == 4)
        ch_stage4b_test_finder_resolve(&out, NULL, NULL, &again);
    if (out.len != r.len || memcmp(out.p, r.p, out.len) != 0) {
        fprintf(stderr, "%s: not the bytes of the reference\n", name);
        return;
    }
    /* the appended words, the entry branch, and nothing else of the code changed */
    co = get32(out.p + 40 + 20);
    for (i = 0; i < 88; i++)
        if (get32(out.p + co + 0x184784u + 4 * i) != fres_cave[i]) {
            fprintf(stderr, "%s: appended word %u differs\n", name, (unsigned)i);
            return;
        }
    if (get32(out.p + co + 0x10E38u) != 0x4817394CU) { /* b code+0x184784 */
        fprintf(stderr, "%s: the entry word is not the branch\n", name);
        return;
    }
    for (i = 0; i < 0x184784u; i += 4)
        if (i != 0x10E38u && get32(out.p + co + i) != get32(d.p + co + i)) {
            fprintf(stderr, "%s: code+0x%x changed\n", name, (unsigned)i);
            return;
        }
    g_hook_returned = 1;
}
static void case_fres_real_ok(void) { finder_resolve_run("fres_real_ok", 0); }
static void case_fres_wrong_hash(void) { finder_resolve_run("fres_wrong_hash", 1); }
static void case_fres_wrong_word(void) { finder_resolve_run("fres_wrong_word", 2); }
static void case_fres_wrong_callee(void) { finder_resolve_run("fres_wrong_callee", 5); }
static void case_fres_wrong_result(void) { finder_resolve_run("fres_wrong_result", 3); }
static void case_fres_twice(void) { finder_resolve_run("fres_twice", 4); }

/* ------------------------------------------------------------------ finder_apple_menu_doc_to_finder (F-70). The scratch
 * copy is the Finder's data fork as finder_resolve_alias_tokens leaves it. mode 1: wrong hash; 2: a context word
 * changed (hash taken from the changed fork); 3: the patched word changed. */
static void finder_apmenu_run(const char *name, int mode)
{
    ch_buf d, r;
    char sha[65];
    size_t co, i;
    ch_buf before;

    if (!fbb20_read_pair(name, "/build/x1r/Finder_resolve.data", "/build/x1r/Finder_resolve.data", &d, &r))
        return;
    ch_buf_init(&before);
    ch_buf_put(&before, d.p, d.len);
    co = get32(d.p + 40 + 20);
    if (mode == 1)
        d.p[d.len - 1] ^= 1;
    if (mode == 2 || mode == 3) {
        put32(d.p + co + (mode == 2 ? 0x14C4E4u : 0x14C4C0u), 0x60000000u);
        ch_sha256_hex(d.p, d.len, sha);
    }
    ch_stage4b_test_finder_apmenu_patch(&d, mode >= 2 ? sha : NULL);
    if (get32(d.p + co + 0x14C4C0u) != 0x41820024u) {
        fprintf(stderr, "%s: the branch is not changed\n", name);
        return;
    }
    for (i = 0; i < d.len; i += 4)
        if (i != co + 0x14C4C0u && get32(d.p + i) != get32(before.p + i)) {
            fprintf(stderr, "%s: another word changed at 0x%x\n", name, (unsigned)i);
            return;
        }
    g_hook_returned = 1;
}
static void case_apmenu_ok(void) { finder_apmenu_run("apmenu_ok", 0); }
static void case_apmenu_wrong_hash(void) { finder_apmenu_run("apmenu_wrong_hash", 1); }
static void case_apmenu_wrong_context(void) { finder_apmenu_run("apmenu_wrong_context", 2); }
static void case_apmenu_wrong_site(void) { finder_apmenu_run("apmenu_wrong_site", 3); }

/* ------------------------------------------------------------------ finder_apple_menu_folder_alias_submenu. The scratch copies are
 * the Finder's data fork before (as finder_apple_menu_doc_to_finder leaves it) and after. The appended words are
 * written out here as assembled and read back with a disassembler (not taken from stage4b.c). */
/* A cave that a hook branches to runs in the middle of the hooked function. The words stored through r1 must stay out of
 * that function's frame: its saved registers (stmw ...,-8(r1), then the frame is pushed) and its parameter area sit
 * right above the new stack pointer. Decodes every word of a cave: until the cave has pushed a frame of its own
 * (stwu r1,-N(r1)) it may store through r1 only to the places named in `allow` (and never into [save_lo, save_hi));
 * after the push it may store only between 0x38 (behind the linkage and parameter area) and N; the frame must be popped
 * (addi r1,r1,N) before the end. Stores through r1 that cannot be decoded (indexed forms, update forms) are refused.
 * Returns 1 if the cave is fine, 0 (with a message) if not. */
#define CAVE_N(a) (sizeof(a) / sizeof((a)[0]))
struct cave_allow {
    unsigned off, size;
};
static int cave_store_check(const char *name, const uint32_t *w, size_t n, const struct cave_allow *allow,
                            size_t n_allow, unsigned save_lo, unsigned save_hi)
{
    unsigned depth = 0;
    size_t i, k;

    for (i = 0; i < n; i++) {
        uint32_t x = w[i], op = x >> 26, rs = (x >> 21) & 31u, ra = (x >> 16) & 31u, xo = (x >> 1) & 1023u;
        int d = (int16_t)(x & 0xFFFFu);
        unsigned size = 0;

        if (op == 37u && ra == 1u && rs == 1u) { /* stwu r1,-N(r1) */
            if (d >= 0 || depth != 0 || (unsigned)(-d) < 0x40u || ((unsigned)(-d) & 7u) != 0) {
                fprintf(stderr, "%s: word %u: a frame push that is not stwu r1,-N(r1) with N >= 0x40\n", name, (unsigned)i);
                return 0;
            }
            depth = (unsigned)(-d);
            continue;
        }
        if (op == 14u && ra == 1u && rs == 1u) { /* addi r1,r1,N */
            if (depth == 0 || d != (int)depth) {
                fprintf(stderr, "%s: word %u: a frame pop that does not undo the push\n", name, (unsigned)i);
                return 0;
            }
            depth = 0;
            continue;
        }
        if (op == 31u && ra == 1u &&
            (xo == 150u || xo == 151u || xo == 183u || xo == 215u || xo == 247u || xo == 407u || xo == 439u ||
             xo == 661u || xo == 662u || xo == 663u || xo == 695u || xo == 725u || xo == 727u || xo == 759u ||
             xo == 918u || xo == 983u)) {
            fprintf(stderr, "%s: word %u: an indexed store through r1\n", name, (unsigned)i);
            return 0;
        }
        if (ra != 1u)
            continue;
        switch (op) {
        case 36u: case 52u: size = 4; break; /* stw, stfs */
        case 38u: size = 1; break;           /* stb */
        case 44u: size = 2; break;           /* sth */
        case 54u: size = 8; break;           /* stfd */
        case 47u: size = 4u * (32u - rs); break; /* stmw */
        case 37u: case 39u: case 45u: case 53u: case 55u:
            fprintf(stderr, "%s: word %u: an update-form store through r1\n", name, (unsigned)i);
            return 0;
        default: continue;
        }
        if (depth == 0) {
            int found = 0;

            for (k = 0; k < n_allow; k++)
                if ((unsigned)d == allow[k].off && size == allow[k].size)
                    found = 1;
            if (!found || ((unsigned)d < save_hi && (unsigned)d + size > save_lo)) {
                fprintf(stderr, "%s: word %u: a store at %d(r1) into the hooked function's frame (its saved registers "
                        "are at %u..%u)\n", name, (unsigned)i, d, save_lo, save_hi);
                return 0;
            }
        } else if (d < 0x38 || (unsigned)d + size > depth) {
            fprintf(stderr, "%s: word %u: a store at %d(r1) outside the cave's own locals (0x38..0x%x)\n", name,
                    (unsigned)i, d, depth);
            return 0;
        }
    }
    if (depth != 0) {
        fprintf(stderr, "%s: the cave ends with its frame still pushed\n", name);
        return 0;
    }
    return 1;
}

static const uint32_t fsub_cave[82] = {
    0x38000000U, 0x901F0158U, 0x881E001EU, 0x70000010U, 0x40820134U, 0xA01E0028U,
    0x70008000U, 0x41820128U, 0x9421FF50U, 0x3800FFFFU, 0x9001008CU, 0x4BFEF7DDU,
    0x80410014U, 0xB0610038U, 0x7FE3FB78U, 0x38800001U, 0x4BFF22B9U, 0x80410014U,
    0xB061003AU, 0x7C600735U, 0x41820080U, 0x2C00FFFFU, 0x41820078U, 0x4BFEF7ADU,
    0x80410014U, 0x7C630734U, 0xA801003AU, 0x7C030000U, 0x40820060U, 0xA8610038U,
    0x7C030000U, 0x41820054U, 0x3C60616CU, 0x60636973U, 0x38800000U, 0x4BFF091DU,
    0x80410014U, 0x9061003CU, 0x2C030000U, 0x41820028U, 0x7FE3FB78U, 0x8081003CU,
    0x38A00000U, 0x38C10044U, 0x38E10040U, 0x4BFF1CA5U, 0x80410014U, 0x7C630734U,
    0x9061008CU, 0xA861003AU, 0x4BFF1979U, 0x80410014U, 0xA8610038U, 0x4BFEF855U,
    0x80410014U, 0x8001008CU, 0x2C000000U, 0x4082005CU, 0xA8010044U, 0xB01E0016U,
    0x80010046U, 0x901E0030U, 0x3801004AU, 0x901E0012U, 0x38000000U, 0xB01E001CU,
    0x7FC3F378U, 0x4BFF17E5U, 0x80410014U, 0x7C600735U, 0x40820028U, 0x881E001EU,
    0x70000010U, 0x4182001CU, 0x801E0030U, 0x901F0160U, 0xA8010044U, 0xB01F0050U,
    0x38000001U, 0x981F015CU, 0x382100B0U, 0x4BFC7898U
};

/* Runs the appended words from the start for an alias file and reports what they do with the resource file:
 * `current` is the current resource file before, `opened` the number FSpOpenResFile returns. A file that was not
 * open before becomes the current one; one that was already open keeps the current file as it is (ResourcesLib).
 * Returns bit 0: 'alis' was asked for, bit 1: the file was closed. Only the instructions the cave uses up to
 * UseResFile are known; anything else is refused. */
static int fsub_resource_flow(const uint32_t *w, size_t n, int current, int opened, int already_open)
{
    uint32_t reg[32] = { 0 }, frame[64] = { 0 }; /* halfword slots of the cave's frame */
    int cur = current, done = 0, eq = 0;
    size_t i = 0, steps;

    for (steps = 0; steps < 200 && i < n; steps++) {
        uint32_t x = w[i], op = x >> 26, rt = (x >> 21) & 31u, ra = (x >> 16) & 31u;
        int32_t d = (int16_t)(x & 0xFFFFu);

        if (x == 0x7C600735U || x == 0x7C630734U) { /* extsh. r0,r3 and extsh r3,r3 */
            reg[ra] = (uint32_t)(int32_t)(int16_t)reg[rt];
            if (x & 1u)
                eq = reg[ra] == 0;
        } else if (x == 0x7C030000U) { /* cmpw r3,r0 */
            eq = reg[3] == reg[0];
        } else if (x == 0x7FE3FB78U) { /* mr r3,r31 */
            reg[3] = reg[31];
        } else if (op == 14u) { /* li, addi */
            reg[rt] = (ra ? reg[ra] : 0u) + (uint32_t)d;
        } else if (op == 11u) { /* cmpwi */
            eq = (int32_t)reg[ra] == d;
        } else if (op == 28u) { /* andi. */
            reg[ra] = reg[rt] & (x & 0xFFFFu);
            eq = reg[ra] == 0;
        } else if (x == 0x881E001EU) { /* lbz r0,30(r30): a file */
            reg[0] = 0;
        } else if (x == 0xA01E0028U) { /* lhz r0,40(r30): an alias */
            reg[0] = 0x8000u;
        } else if (op == 44u && ra == 1u) { /* sth */
            frame[d / 2] = reg[rt] & 0xFFFFu;
        } else if (op == 42u && ra == 1u) { /* lha */
            reg[rt] = (uint32_t)(int32_t)(int16_t)frame[d / 2];
        } else if (x == 0x80410014U || op == 36u || op == 37u || op == 15u || op == 24u) {
            /* TOC reload, stw, stwu, lis, ori: nothing the flow depends on */
        } else if (op == 16u) { /* beq, bne */
            if (((x >> 21) & 31u) == 12u ? eq : !eq) {
                i = (size_t)((int32_t)i + (int16_t)(x & 0xFFFCu) / 4);
                continue;
            }
        } else if (op == 18u && (x & 1u)) { /* bl: by the callee */
            int32_t off = (int32_t)((x & 0x03FFFFFCu) << 6) >> 6;
            uint32_t to = 0x184908u + 4u * (uint32_t)i + (uint32_t)off;

            if (to == 0x174110u) { /* CurResFile */
                reg[3] = (uint32_t)cur;
            } else if (to == 0x176C00u) { /* FSpOpenResFile */
                reg[3] = (uint32_t)opened;
                if (!already_open)
                    cur = opened;
            } else if (to == 0x1752B0u) { /* Get1Resource: no 'alis' */
                done |= 1;
                reg[3] = 0;
            } else if (to == 0x176348u) { /* CloseResFile */
                done |= 2;
            } else if (to == 0x174230u) { /* UseResFile: the end of the flow looked at */
                return (int)reg[3] == current ? done : -1;
            } else {
                return -1;
            }
        } else {
            fprintf(stderr, "fsub_resource_flow: unknown word %08x at %u\n", (unsigned)x, (unsigned)i);
            return -1;
        }
        i++;
    }
    return -1;
}

static void case_fsub_open_flow(void)
{
    /* a fresh open: read and closed; already open: left alone, whether or not it was the current file */
    if (fsub_resource_flow(fsub_cave, CAVE_N(fsub_cave), 2, 5, 0) != 3 ||
        fsub_resource_flow(fsub_cave, CAVE_N(fsub_cave), 2, 5, 1) != 0 ||
        fsub_resource_flow(fsub_cave, CAVE_N(fsub_cave), 5, 5, 1) != 0)
        return;
    g_hook_returned = 1;
}

static void finder_fsub_run(const char *name, int mode)
{
    ch_buf d, r, out, again;
    char sha[65];
    size_t i, co;

    if (!fbb20_read_pair(name, "/build/x1r/Finder_fsub_in.data", "/build/x1r/Finder_fsub_out.data", &d, &r))
        return;
    if (mode == 1)
        d.p[d.len - 1] ^= 1;
    if (mode == 2 || mode == 5) {
        ch_wr32(d.p + ch_rd32(d.p + 40 + 20) + (mode == 2 ? 0x14C2DCu : 0x176660u), 0x60000000u);
        ch_sha256_hex(d.p, d.len, sha);
    }
    ch_stage4b_test_finder_fsub(&d, (mode == 2 || mode == 5) ? sha : NULL,
                                mode == 3 ? "0000000000000000000000000000000000000000000000000000000000000000" : NULL,
                                &out);
    if (mode == 4)
        ch_stage4b_test_finder_fsub(&out, NULL, NULL, &again);
    if (out.len != r.len || memcmp(out.p, r.p, out.len) != 0) {
        fprintf(stderr, "%s: not the bytes of the reference\n", name);
        return;
    }
    co = get32(out.p + 40 + 20);
    for (i = 0; i < CAVE_N(fsub_cave); i++)
        if (get32(out.p + co + 0x184908u + 4 * i) != fsub_cave[i]) {
            fprintf(stderr, "%s: appended word %u differs\n", name, (unsigned)i);
            return;
        }
    if (get32(out.p + co + 0x14C2DCu) != 0x4803862CU) { /* b code+0x184908 */
        fprintf(stderr, "%s: the hook word is not the branch\n", name);
        return;
    }
    for (i = 0; i < 0x184908u; i += 4)
        if (i != 0x14C2DCu && get32(out.p + co + i) != get32(d.p + co + i)) {
            fprintf(stderr, "%s: code+0x%x changed\n", name, (unsigned)i);
            return;
        }
    if (!cave_store_check(name, fsub_cave, CAVE_N(fsub_cave), NULL, 0, 0, 0))
        return;
    g_hook_returned = 1;
}
static void case_fsub_real_ok(void) { finder_fsub_run("fsub_real_ok", 0); }
static void case_fsub_wrong_hash(void) { finder_fsub_run("fsub_wrong_hash", 1); }
static void case_fsub_wrong_word(void) { finder_fsub_run("fsub_wrong_word", 2); }
static void case_fsub_wrong_callee(void) { finder_fsub_run("fsub_wrong_callee", 5); }
static void case_fsub_wrong_result(void) { finder_fsub_run("fsub_wrong_result", 3); }
static void case_fsub_twice(void) { finder_fsub_run("fsub_twice", 4); }

/* ------------------------------------------------------------------ themes_default_menu_scroll_arrows. A synthetic fork
 * (clut 7105, 'layo' 0x100 and 0x101, 'pxm#' 100, in a data order that differs from the map order, a name list, zero slack
 * behind the map) and the real "Default Theme" fork (a scratch copy, as the theme picture list op leaves it). The
 * checks decode the result with a parser of their own and re-implement DrawLayout's element test (AppearanceUtil Draw:
 * (1 << table[part]) & mask, required inside flags, excluded outside), table = 0,1,2,3,4,6,7,5 for parts < 8. */
typedef struct {
    uint32_t type;
    int id;
    uint8_t attr;
    const uint8_t *p;
    uint32_t len;
} ta_item;

static int ta_parse(const uint8_t *f, size_t flen, ta_item *it, int max)
{
    uint32_t dof = get32(f), mof = get32(f + 4), tl, nt, t, k, n = 0;
    const uint8_t *m;

    if (mof >= flen)
        return -1;
    m = f + mof;
    tl = ((uint32_t)m[24] << 8) | m[25];
    nt = (((uint32_t)m[tl] << 8) | m[tl + 1]) + 1u;
    for (t = 0; t < nt; t++) {
        const uint8_t *te = m + tl + 2 + 8 * t;
        uint32_t cnt = (((uint32_t)te[4] << 8) | te[5]) + 1u, refs = tl + (((uint32_t)te[6] << 8) | te[7]);
        for (k = 0; k < cnt; k++) {
            const uint8_t *re = m + refs + 12 * k;
            uint32_t off = get32(re + 4) & 0xFFFFFFu;
            if ((int)n >= max)
                return -1;
            it[n].type = get32(te);
            it[n].id = (int16_t)(((unsigned)re[0] << 8) | re[1]);
            it[n].attr = re[4];
            it[n].len = get32(f + dof + off);
            it[n].p = f + dof + off + 4;
            n++;
        }
    }
    return (int)n;
}
static const ta_item *ta_find(const ta_item *it, int n, uint32_t type, int id)
{
    int i;
    for (i = 0; i < n; i++)
        if (it[i].type == type && it[i].id == id)
            return &it[i];
    return NULL;
}
/* the elements of a 'layo' that a request for (part, flags) draws: bit i = element i (at most 64 elements) */
static uint64_t ta_match(const uint8_t *lay, unsigned part, uint32_t flags)
{
    static const unsigned tab[8] = { 0, 1, 2, 3, 4, 6, 7, 5 };
    uint32_t n = ((uint32_t)lay[6] << 8) | lay[7], count, i;
    const uint8_t *el;
    uint64_t r = 0;
    unsigned bit = part < 8 ? tab[part] : part;

    el = lay + 8 + 16 * n;
    count = ((uint32_t)el[0] << 8) | el[1];
    el += 2;
    for (i = 0; i < count && i < 64; i++, el += 40) {
        uint32_t req = get32(el), exc = get32(el + 4), mask = get32(el + 8);
        if (((1u << bit) & mask) != 0 && (~flags & req) == 0 && (flags & exc) == 0)
            r |= (uint64_t)1 << i;
    }
    return r;
}
/* Compares one layout before and after; 1 if everything the proof needs holds. */
static int ta_layo_proof(const char *name, const uint8_t *o, uint32_t olen, const uint8_t *nw, uint32_t nlen)
{
    uint32_t n = ((uint32_t)o[6] << 8) | o[7], nn = ((uint32_t)nw[6] << 8) | nw[7], count, ncount, i;
    const uint8_t *oe, *ne;
    unsigned part;
    uint32_t flags;

    if (nn != n + 7u || memcmp(o, nw, 6) != 0 || memcmp(o + 8, nw + 8, 16u * n) != 0) {
        fprintf(stderr, "%s: the header entries 1..%u changed or the count is not n + 7\n", name, n);
        return 0;
    }
    oe = o + 8 + 16 * n;
    ne = nw + 8 + 16 * nn;
    count = ((uint32_t)oe[0] << 8) | oe[1];
    ncount = ((uint32_t)ne[0] << 8) | ne[1];
    if (olen != 8u + 16u * n + 2u + 40u * count || nlen != 8u + 16u * nn + 2u + 40u * ncount || ncount != count + 2u ||
        memcmp(oe + 2, ne + 2, 40u * count) != 0) {
        fprintf(stderr, "%s: the old elements are not the first %u of the new ones, byte for byte\n", name, count);
        return 0;
    }
    for (i = 0; i < count; i++)
        if ((get32(oe + 2 + 40 * i + 8) & ~0x300u) != 0) {
            fprintf(stderr, "%s: an old element has a mask outside 0x100/0x300\n", name);
            return 0;
        }
    for (i = 0; i < 2; i++) {
        const uint8_t *e = ne + 2 + 40 * (count + i);
        if (get32(e) != 0 || get32(e + 4) != 0 || get32(e + 8) != (i ? 4u : 2u) || get32(e + 24) != 0x70786D23u) {
            fprintf(stderr, "%s: new element %u is not mask %u, no flags, 'pxm#'\n", name, i, i ? 4u : 2u);
            return 0;
        }
    }
    /* every new boundary refers only to earlier entries (a later one would be read before it is resolved) */
    for (i = 0; i < 7; i++) {
        const uint8_t *e = nw + 8 + 16 * (n + i);
        int a = (int16_t)(((unsigned)e[4] << 8) | e[5]), b = (int16_t)(((unsigned)e[10] << 8) | e[11]);
        unsigned kind = ((unsigned)e[0] << 8) | e[1];
        if (a > (int)(n + i) || (kind == 2 && b > (int)(n + i)) || a < -4 || b < -4 || (kind != 0 && kind != 2)) {
            fprintf(stderr, "%s: new header entry %u refers forward or to a wrong boundary\n", name, i);
            return 0;
        }
    }
    for (part = 0; part < 12; part++)
        for (flags = 0; flags < 64; flags++) {
            uint64_t before = ta_match(o, part, flags), after = ta_match(nw, part, flags);
            uint64_t old_mask = count >= 64 ? ~(uint64_t)0 : (((uint64_t)1 << count) - 1u);
            if ((after & old_mask) != before) {
                fprintf(stderr, "%s: part %u flags %u selects other old elements\n", name, part, (unsigned)flags);
                return 0;
            }
            if ((after & ~old_mask) != (part == 1 ? ((uint64_t)1 << count) : part == 2 ? ((uint64_t)1 << (count + 1)) : 0)) {
                fprintf(stderr, "%s: part %u flags %u selects a new element it should not (or none)\n", name, part,
                        (unsigned)flags);
                return 0;
            }
        }
    return 1;
}

#define TA_SLACK 1200u
static void ta_layo(ch_buf *b, unsigned n, const uint32_t *masks, unsigned count)
{
    unsigned i;
    ch_buf_zero(b, 6);
    ch_buf_u16(b, (uint16_t)n);
    for (i = 0; i < n * 16u; i++)
        ch_buf_u8(b, (uint8_t)(i * 7u + n));
    ch_buf_u16(b, (uint16_t)count);
    for (i = 0; i < count; i++) {
        unsigned k;
        ch_buf_u32(b, 0);
        ch_buf_u32(b, 0);
        ch_buf_u32(b, masks[i]);
        for (k = 0; k < 7; k++)
            ch_buf_u32(b, 0x01020304u * (i + 1u) + k);
    }
}
/* variant: 1 compressed 'pxm#', 2 id 7234 already there, 3 byte behind the map, 4 an arrow element already there,
 * 5 slack of 10 bytes only, 6 'tdat' 1 has no entry for the colour table, 7 'tdat' 1 already has an entry for 7234,
 * 8 no 'tdat' 1 at all */
static void ta_fork(ch_buf *f, unsigned variant)
{
    static const uint32_t m0[1] = { 0x300 }, m1[2] = { 0x300, 0x100 }, m1x[3] = { 0x300, 0x100, 0x4 };
    ch_buf d, lay0, lay1, map;
    uint32_t off[6] = { 0 };
    uint8_t pxm[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, clut[4] = { 9, 9, 9, 9 };
    unsigned k;
    uint32_t refs[4] = { 0 };
    ch_buf tdat;
    unsigned nt = variant == 8 ? 3u : 4u;

    ch_buf_init(&d);
    ch_buf_init(&lay0);
    ch_buf_init(&lay1);
    ch_buf_init(&map);
    ta_layo(&lay0, 1, m0, 1);
    if (variant == 4)
        ta_layo(&lay1, 2, m1x, 3);
    else
        ta_layo(&lay1, 2, m1, 2);
    /* data order: clut, layo 0x100, pxm# 100 (+ 7234), layo 0x101 */
    off[0] = (uint32_t)d.len; ch_buf_u32(&d, 4); ch_buf_put(&d, clut, 4);
    off[1] = (uint32_t)d.len; ch_buf_u32(&d, (uint32_t)lay0.len); ch_buf_put(&d, lay0.p, lay0.len);
    off[2] = (uint32_t)d.len; ch_buf_u32(&d, 8); ch_buf_put(&d, pxm, 8);
    off[4] = (uint32_t)d.len;
    if (variant == 2) { ch_buf_u32(&d, 8); ch_buf_put(&d, pxm, 8); }
    off[3] = (uint32_t)d.len; ch_buf_u32(&d, (uint32_t)lay1.len); ch_buf_put(&d, lay1.p, lay1.len);
    /* 'tdat' 1: entries of 16 bytes: type, id, physical id, 8 bytes of 0 */
    ch_buf_init(&tdat);
    if (variant != 6) { ch_buf_put(&tdat, "clut", 4); ch_buf_u16(&tdat, 7105); ch_buf_u16(&tdat, 7105); ch_buf_zero(&tdat, 8); }
    ch_buf_put(&tdat, "pxm#", 4); ch_buf_u16(&tdat, 100); ch_buf_u16(&tdat, 100); ch_buf_zero(&tdat, 8);
    if (variant == 7) { ch_buf_put(&tdat, "pxm#", 4); ch_buf_u16(&tdat, 7234); ch_buf_u16(&tdat, 7234); ch_buf_zero(&tdat, 8); }
    off[5] = (uint32_t)d.len; ch_buf_u32(&d, (uint32_t)tdat.len); ch_buf_put(&d, tdat.p, tdat.len);
    /* map: 28 header, type list at 28: 3 types, then reference lists, then names */
    ch_buf_zero(&map, 28);
    ch_buf_u16(&map, (uint16_t)(nt - 1u));
    refs[0] = 2u + 8u * nt;
    refs[1] = refs[0] + 12u;
    refs[2] = refs[1] + 24u;
    refs[3] = refs[2] + (variant == 2 ? 24u : 12u);
    ch_buf_put(&map, "clut", 4); ch_buf_u16(&map, 0); ch_buf_u16(&map, (uint16_t)refs[0]);
    ch_buf_put(&map, "layo", 4); ch_buf_u16(&map, 1); ch_buf_u16(&map, (uint16_t)refs[1]);
    ch_buf_put(&map, "pxm#", 4); ch_buf_u16(&map, variant == 2 ? 1 : 0); ch_buf_u16(&map, (uint16_t)refs[2]);
    if (variant != 8) { ch_buf_put(&map, "tdat", 4); ch_buf_u16(&map, 0); ch_buf_u16(&map, (uint16_t)refs[3]); }
    ch_buf_u16(&map, 7105); ch_buf_u16(&map, 0xFFFF); ch_buf_u32(&map, off[0]); ch_buf_u32(&map, 0);
    ch_buf_u16(&map, 0x100); ch_buf_u16(&map, 0); ch_buf_u32(&map, off[1]); ch_buf_u32(&map, 0);
    ch_buf_u16(&map, 0x101); ch_buf_u16(&map, 0xFFFF); ch_buf_u32(&map, off[3]); ch_buf_u32(&map, 0);
    ch_buf_u16(&map, 100); ch_buf_u16(&map, 0xFFFF); ch_buf_u32(&map, ((variant == 1 ? 1u : 0u) << 24) | off[2]); ch_buf_u32(&map, 0);
    if (variant == 2) { ch_buf_u16(&map, 7234); ch_buf_u16(&map, 0xFFFF); ch_buf_u32(&map, off[4]); ch_buf_u32(&map, 0); }
    if (variant != 8) { ch_buf_u16(&map, 1); ch_buf_u16(&map, 0xFFFF); ch_buf_u32(&map, off[5]); ch_buf_u32(&map, 0); }
    put16(map.p + 24, 28);
    put16(map.p + 26, (uint16_t)map.len);
    ch_buf_u8(&map, 4); ch_buf_put(&map, "Menu", 4); ch_buf_u8(&map, 0);
    ch_buf_init(f);
    ch_buf_zero(f, 256);
    ch_buf_put(f, d.p, d.len);
    ch_buf_put(f, map.p, map.len);
    put32(f->p, 256);
    put32(f->p + 4, 256 + (uint32_t)d.len);
    put32(f->p + 8, (uint32_t)d.len);
    put32(f->p + 12, (uint32_t)map.len);
    put32(f->p + 256 + d.len, 256);
    put32(f->p + 256 + d.len + 4, 256 + (uint32_t)d.len);
    put32(f->p + 256 + d.len + 8, (uint32_t)d.len);
    put32(f->p + 256 + d.len + 12, (uint32_t)map.len);
    ch_buf_zero(f, variant == 5 ? 10u : TA_SLACK);
    if (variant == 3)
        f->p[f->len - 1] = 1;
    (void)k;
    ch_buf_free(&d); ch_buf_free(&lay0); ch_buf_free(&lay1); ch_buf_free(&map); ch_buf_free(&tdat);
}
/* GetThemeData finds a picture only through a 16 byte entry of 'tdat' 0 (AppearanceBundle) or 'tdat' 1 (the theme).
 * Returns 1 when every picture (pxm#, ppat, clut) that the elements first..last of the 'layo' name in the layouts
 * of `fork` refer to is in tdat1 (of the fork) or in tdat0 (may be NULL); prints the first one that is not. */
static int ta_tab_has(const uint8_t *t, uint32_t len, uint32_t type, int id)
{
    uint32_t i;

    for (i = 0; t && i + 16u <= len; i += 16u)
        if (get32(t + i) == type && (int16_t)(((unsigned)t[i + 4] << 8) | t[i + 5]) == id)
            return 1;
    return 0;
}
static int ta_pictures_registered(const char *name, const uint8_t *fork, size_t flen, const uint8_t *t0, uint32_t l0,
                                  unsigned from_last)
{
    static ta_item it[400];
    int n = ta_parse(fork, flen, it, 400), id;
    const ta_item *t1 = ta_find(it, n, 0x74646174u, 1);

    if (n < 0 || !t1) {
        fprintf(stderr, "%s: no 'tdat' 1\n", name);
        return 0;
    }
    for (id = 0x100; id <= 0x101; id++) {
        const ta_item *l = ta_find(it, n, 0x6C61796Fu, id);
        uint32_t nn, count, i, first;
        const uint8_t *e;

        if (!l) {
            fprintf(stderr, "%s: no 'layo' %d\n", name, id);
            return 0;
        }
        nn = ((uint32_t)l->p[6] << 8) | l->p[7];
        e = l->p + 8 + 16 * nn;
        count = ((uint32_t)e[0] << 8) | e[1];
        first = from_last && count >= from_last ? count - from_last : 0;
        for (i = first; i < count; i++) {
            const uint8_t *el = e + 2 + 40 * i;
            uint32_t type = get32(el + 24);
            int pid = (int16_t)(((unsigned)el[28] << 8) | el[29]);

            if (type != 0x70786D23u && type != 0x70706174u && type != 0x636C7574u)
                continue; /* 'NULL' */
            if (!ta_tab_has(t1->p, t1->len, type, pid) && !ta_tab_has(t0, l0, type, pid)) {
                fprintf(stderr, "%s: 'layo' 0x%x element %u wants %.4s %d, which no 'tdat' lists\n", name, id, i,
                        (const char *)(el + 24), pid);
                return 0;
            }
        }
    }
    return 1;
}
/* the theme pins cover the used part of the fork: up to the end of its resource map */
static void ta_sha(const ch_buf *b, char *sha) { ch_sha256_hex(b->p, get32(b->p + 4) + get32(b->p + 12), sha); }
static int ta_run(unsigned variant, int wrong_in, int wrong_layo, int wrong_out, ch_buf *f, ch_buf *out)
{
    char sin[65], sl0[65], sl1[65];
    const char *lay[2];
    ta_item it[16];
    int n;
    const ta_item *l0, *l1;

    ta_fork(f, variant);
    ta_sha(f, sin);
    if (wrong_in)
        sin[0] = sin[0] == '0' ? '1' : '0';
    n = ta_parse(f->p, f->len, it, 16);
    l0 = ta_find(it, n, 0x6C61796Fu, 0x100);
    l1 = ta_find(it, n, 0x6C61796Fu, 0x101);
    if (!l0 || !l1) {
        fprintf(stderr, "ta_run: the synthetic fork has no layouts\n");
        return 0;
    }
    ch_sha256_hex(l0->p, l0->len, sl0);
    ch_sha256_hex(l1->p, l1->len, sl1);
    if (wrong_layo)
        sl1[0] = sl1[0] == '0' ? '1' : '0';
    lay[0] = sl0;
    lay[1] = sl1;
    ch_stage4b_test_theme_arrows(f, sin, wrong_out ? "0000000000000000000000000000000000000000000000000000000000000000" : NULL,
                                 lay, 0, out);
    return 1;
}
static void case_tharrow_wrong_hash(void) { ch_buf f, o; if (ta_run(0, 1, 0, 0, &f, &o)) g_hook_returned = 1; }
static void case_tharrow_wrong_layo(void) { ch_buf f, o; if (ta_run(0, 0, 1, 0, &f, &o)) g_hook_returned = 1; }
static void case_tharrow_wrong_result(void) { ch_buf f, o; if (ta_run(0, 0, 0, 1, &f, &o)) g_hook_returned = 1; }
static void case_tharrow_compressed(void) { ch_buf f, o; if (ta_run(1, 0, 0, 0, &f, &o)) g_hook_returned = 1; }
static void case_tharrow_id_clash(void) { ch_buf f, o; if (ta_run(2, 0, 0, 0, &f, &o)) g_hook_returned = 1; }
static void case_tharrow_tail_data(void) { ch_buf f, o; if (ta_run(3, 0, 0, 0, &f, &o)) g_hook_returned = 1; }
static void case_tharrow_has_arrow(void) { ch_buf f, o; if (ta_run(4, 0, 0, 0, &f, &o)) g_hook_returned = 1; }
static void case_tharrow_no_clut(void) { ch_buf f, o; if (ta_run(6, 0, 0, 0, &f, &o)) g_hook_returned = 1; }
static void case_tharrow_tdat_clash(void) { ch_buf f, o; if (ta_run(7, 0, 0, 0, &f, &o)) g_hook_returned = 1; }
static void case_tharrow_no_tdat(void) { ch_buf f, o; if (ta_run(8, 0, 0, 0, &f, &o)) g_hook_returned = 1; }
static void case_tharrow_no_room(void) { ch_buf f, o; if (ta_run(5, 0, 0, 0, &f, &o)) g_hook_returned = 1; }
/* A fork without the spare bytes (the Power Patcher copies the theme like that) has the same used part, is patched
 * and grows to the room of its allocation: the result is the one of the fork with the spare bytes. */
static int ta_exact(ch_buf *f, size_t room, ch_buf *out)
{
    char sin[65], sl0[65], sl1[65];
    const char *lay[2];
    ta_item it[16];
    int n;
    const ta_item *l0, *l1;

    ta_fork(f, 0);
    f->len = get32(f->p + 4) + get32(f->p + 12);
    ta_sha(f, sin);
    n = ta_parse(f->p, f->len, it, 16);
    l0 = ta_find(it, n, 0x6C61796Fu, 0x100);
    l1 = ta_find(it, n, 0x6C61796Fu, 0x101);
    if (!l0 || !l1)
        return 0;
    ch_sha256_hex(l0->p, l0->len, sl0);
    ch_sha256_hex(l1->p, l1->len, sl1);
    lay[0] = sl0;
    lay[1] = sl1;
    ch_stage4b_test_theme_arrows(f, sin, NULL, lay, room, out);
    return 1;
}
static void case_tharrow_exact_length(void)
{
    ch_buf f, o, f2, o2;
    size_t room;

    if (!ta_run(0, 0, 0, 0, &f2, &o2))
        return;
    room = f2.len;
    if (!ta_exact(&f, room, &o))
        return;
    if (f.len >= room || o.len != room || memcmp(o.p, o2.p, room) != 0) {
        fprintf(stderr, "tharrow_exact_length: %zu bytes of %zu, or other content\n", o.len, room);
        return;
    }
    g_hook_returned = 1;
}
static void case_tharrow_exact_no_room(void)
{
    ch_buf f, o;

    if (ta_exact(&f, 0, &o))
        g_hook_returned = 1;
}
static void case_tharrow_twice(void)
{
    ch_buf f, o, o2;
    char sha[65];

    if (!ta_run(0, 0, 0, 0, &f, &o))
        return;
    ta_sha(&o, sha);
    ch_stage4b_test_theme_arrows(&o, sha, NULL, NULL, 0, &o2); /* the pictures (and the layouts) are there now */
    g_hook_returned = 1;
}
static void case_tharrow_patch_ok(void)
{
    ch_buf f, o, f2;
    ta_item a[16], b[16];
    int na, nb, i;
    const ta_item *l, *p;
    uint32_t t;

    if (!ta_run(0, 0, 0, 0, &f, &o))
        return;
    ta_fork(&f2, 0);
    if (memcmp(f.p, f2.p, f.len) != 0) {
        fprintf(stderr, "tharrow_patch_ok: the input was changed\n");
        return;
    }
    if (o.len != f.len) {
        fprintf(stderr, "tharrow_patch_ok: the fork length changed\n");
        return;
    }
    na = ta_parse(f.p, f.len, a, 16);
    nb = ta_parse(o.p, o.len, b, 16);
    if (na != 5 || nb != 7) {
        fprintf(stderr, "tharrow_patch_ok: %d resources before, %d after\n", na, nb);
        return;
    }
    for (i = 0; i < na; i++) {
        const ta_item *x = ta_find(b, nb, a[i].type, a[i].id);
        if (!x || x->attr != a[i].attr)
            ch_die("a resource is gone or changed its attributes");
        if (a[i].type == 0x74646174u) {
            if (x->len != a[i].len + 32u || memcmp(x->p, a[i].p, a[i].len) != 0 ||
                !ta_tab_has(x->p, x->len, 0x70786D23u, 7234) || !ta_tab_has(x->p, x->len, 0x70786D23u, 7235)) {
                fprintf(stderr, "tharrow_patch_ok: 'tdat' 1 is not the old table plus two entries\n");
                return;
            }
        } else if (!(a[i].type == 0x6C61796Fu) && (x->len != a[i].len || memcmp(x->p, a[i].p, a[i].len) != 0)) {
            fprintf(stderr, "tharrow_patch_ok: a resource other than a layout changed\n");
            return;
        }
    }
    for (t = 0x100; t <= 0x101; t++) {
        const ta_item *x = ta_find(a, na, 0x6C61796Fu, (int)t), *y = ta_find(b, nb, 0x6C61796Fu, (int)t);
        if (!ta_layo_proof(t == 0x100 ? "layo 0x100" : "layo 0x101", x->p, x->len, y->p, y->len))
            return;
    }
    for (i = 7234; i <= 7235; i++) {
        p = ta_find(b, nb, 0x70786D23u, i);
        if (!p || p->len != 72 || p->attr != a[3].attr) {
            fprintf(stderr, "tharrow_patch_ok: 'pxm#' %d missing or not 72 bytes\n", i);
            return;
        }
    }
    l = ta_find(b, nb, 0x6C61796Fu, 0x100);
    (void)l;
    if (!ta_pictures_registered("tharrow_patch_ok", o.p, o.len, NULL, 0, 2))
        return;
    /* the name list and the unused tail */
    if (memcmp(o.p + get32(o.p + 4) + get32(o.p + 12) - 6, "\4Menu\0", 6) != 0) {
        fprintf(stderr, "tharrow_patch_ok: the name list moved wrongly\n");
        return;
    }
    for (t = get32(o.p + 4) + get32(o.p + 12); t < o.len; t++)
        if (o.p[t] != 0)
            ch_die("the tail is not zero");
    g_hook_returned = 1;
}
/* the real fork: the 1,125 spare bytes take 592 more; everything but the two layouts and the two additions is byte-equal */
static void case_tharrow_real_ok(void)
{
    ch_buf b, r, out, ab, r2;
    static ta_item a[400], c[400];
    int na, nc, i;
    uint32_t t;

    if (!fbb20_read_pair("tharrow_real_ok", "/build/x1r/Default_Theme_in.data", "/build/x1r/Default_Theme_in.data", &b, &r))
        return;
    ch_stage4b_test_theme_arrows(&b, NULL, NULL, NULL, 0, &out);
    if (out.len != b.len) {
        fprintf(stderr, "tharrow_real_ok: the length changed\n");
        return;
    }
    if (get32(out.p + 4) + get32(out.p + 12) != get32(b.p + 4) + get32(b.p + 12) + 592u) {
        fprintf(stderr, "tharrow_real_ok: the fork did not grow by 592 bytes\n");
        return;
    }
    na = ta_parse(b.p, b.len, a, 400);
    nc = ta_parse(out.p, out.len, c, 400);
    if (na != 368 || nc != 370) {
        fprintf(stderr, "tharrow_real_ok: %d and %d resources\n", na, nc);
        return;
    }
    for (i = 0; i < na; i++) {
        const ta_item *x = ta_find(c, nc, a[i].type, a[i].id);
        if (!x || x->attr != a[i].attr) {
            fprintf(stderr, "tharrow_real_ok: a resource is gone or changed its attributes\n");
            return;
        }
        if (a[i].type == 0x74646174u && a[i].id == 1) {
            if (x->len != a[i].len + 32u || memcmp(x->p, a[i].p, a[i].len) != 0) {
                fprintf(stderr, "tharrow_real_ok: 'tdat' 1 is not the old table plus 32 bytes\n");
                return;
            }
            continue;
        }
        if (!(a[i].type == 0x6C61796Fu && (a[i].id == 0x100 || a[i].id == 0x101)) &&
            (x->len != a[i].len || memcmp(x->p, a[i].p, a[i].len) != 0)) {
            fprintf(stderr, "tharrow_real_ok: resource %.4s %d changed\n", (const char *)&a[i].type, a[i].id);
            return;
        }
    }
    for (t = 0x100; t <= 0x101; t++) {
        const ta_item *x = ta_find(a, na, 0x6C61796Fu, (int)t), *y = ta_find(c, nc, 0x6C61796Fu, (int)t);
        if (!ta_layo_proof(t == 0x100 ? "real layo 0x100" : "real layo 0x101", x->p, x->len, y->p, y->len))
            return;
    }
    /* EVERY picture the two layouts refer to (old and new elements) must be listed by 'tdat' 0 or 'tdat' 1 */
    if (!fbb20_read_pair("tharrow_real_ok", "/build/x1r/AppearanceBundle_rsrc.data", "/build/x1r/AppearanceBundle_rsrc.data",
                         &ab, &r2))
        return;
    {
        static ta_item abi[200];
        int nab = ta_parse(ab.p, ab.len, abi, 200);
        const ta_item *t0 = ta_find(abi, nab, 0x74646174u, 0);

        if (!t0 || !ta_pictures_registered("tharrow_real_ok", out.p, out.len, t0->p, t0->len, 0))
            return;
    }
    g_hook_returned = 1;
}
/* the same check on the first version of the op (no 'tdat' entries) must fail: this is the check that would have caught it */
static void case_tharrow_v1_unregistered(void)
{
    ch_buf v1, r, ab, r2;
    static ta_item abi[200];
    int nab;
    const ta_item *t0;

    if (!fbb20_read_pair("tharrow_v1_unregistered", "/build/x1r/Default_Theme_arrows_v1.data",
                         "/build/x1r/Default_Theme_arrows_v1.data", &v1, &r))
        return;
    if (!fbb20_read_pair("tharrow_v1_unregistered", "/build/x1r/AppearanceBundle_rsrc.data",
                         "/build/x1r/AppearanceBundle_rsrc.data", &ab, &r2))
        return;
    nab = ta_parse(ab.p, ab.len, abi, 200);
    t0 = ta_find(abi, nab, 0x74646174u, 0);
    if (t0 && !ta_pictures_registered("tharrow_v1_unregistered (expected to fail)", v1.p, v1.len, t0->p, t0->len, 0))
        g_hook_returned = 1; /* it found the unregistered pictures */
}

/* ------------------------------------------------------------------ systemprocess_one_finder (F-55). The real
 * fragment is a scratch copy that is not in the repository: those cases are registered only where it exists. */
#define SP_DATA "/build/b12ops/SystemProcess.data"

static void onefinder_run(const char *name, int mode)
{
    ch_buf d, r, out, again;
    char sha[65];

    if (!fbb20_read_pair(name, SP_DATA, SP_DATA, &d, &r))
        return;
    if (mode == 1) {
        d.p[ch_rd32(d.p + 40 + 20) + 0x29Cu + 3] ^= 0x01; /* the second branch site */
        ch_sha256_hex(d.p, d.len, sha);
    }
    ch_stage4b_test_one_finder_patch(&d, mode == 1 ? sha : NULL, NULL, &out);
    if (mode == 2)
        ch_stage4b_test_one_finder_patch(&out, NULL, NULL, &again);
    g_hook_returned = 1;
}

static void case_onefinder_wrong_hash(void)
{
    ch_buf d, out;

    ch_buf_init(&d);
    ch_buf_zero(&d, 64);
    ch_stage4b_test_one_finder_patch(&d, NULL, NULL, &out);
}
static void case_onefinder_wrong_word(void) { onefinder_run("onefinder_wrong_word", 1); }
static void case_onefinder_twice(void) { onefinder_run("onefinder_twice", 2); }
static void case_onefinder_real_ok(void) { onefinder_run("onefinder_real_ok", 0); }

/* ------------------------------------------------------------------ quicktime_library_install (item L14). The
 * synthetic library: cfrg 0 naming three tiny fragments in a data fork; the front one is qt_pef_fixture.h's. */
static const char *const qt_frag_names[3] = { "QuickTimeLib", "QuickTimeComponentsLib", "QuickTimeInternalLib" };

static void qt_fail(const char *what)
{
    fprintf(stderr, "quicktime: %s\n", what);
    exit(2);
}

static void qt_cfrg(const uint32_t off[3], const uint32_t len[3], ch_buf *rsrc)
{
    ch_buf c;
    tf_res res;
    uint8_t *fork;
    size_t n;
    unsigned k;

    ch_buf_init(&c);
    ch_buf_zero(&c, 8);
    ch_buf_u32(&c, 1); /* version */
    ch_buf_zero(&c, 16);
    ch_buf_u32(&c, 3);
    for (k = 0; k < 3; k++) {
        size_t start = c.len, nl = strlen(qt_frag_names[k]), size = (43u + nl + 3u) & ~(size_t)3u;
        ch_buf_put(&c, "pwpc", 4);
        ch_buf_zero(&c, 18);
        ch_buf_u8(&c, 0); /* usage: import library */
        ch_buf_u8(&c, 1); /* where: data fork */
        ch_buf_u32(&c, off[k]);
        ch_buf_u32(&c, len[k]);
        ch_buf_zero(&c, 8);
        ch_buf_u16(&c, (uint16_t)size);
        ch_buf_u8(&c, (uint8_t)nl);
        ch_buf_put(&c, qt_frag_names[k], nl);
        ch_buf_zero(&c, size - (c.len - start));
    }
    memcpy(res.type, "cfrg", 4);
    res.id = 0;
    res.payload = c.p;
    res.plen = c.len;
    n = build_fork(&res, 1, 0, &fork);
    ch_buf_init(rsrc);
    ch_buf_put(rsrc, fork, n);
    free(fork);
    ch_buf_free(&c);
}

static const fx_lib qt_other_libs[1] = { { "Zeta", 2, 0, 0 } };

/* data: the three fragments at 16-byte offsets; rsrc: their cfrg. */
static void qt_library(ch_buf *data, ch_buf *rsrc, uint32_t off[3], uint32_t len[3])
{
    ch_buf front, other;
    unsigned k;

    qf_build(&front);
    ch_buf_init(data);
    for (k = 0; k < 3; k++) {
        ch_buf_align(data, 16);
        off[k] = (uint32_t)data->len;
        if (k == 0) {
            ch_buf_put(data, front.p, front.len);
        } else {
            fx_build(&other, qt_other_libs, 1, k, 2, NULL, 0, 0);
            ch_buf_put(data, other.p, other.len);
            ch_buf_free(&other);
        }
        len[k] = (uint32_t)data->len - off[k];
    }
    qt_cfrg(off, len, rsrc);
    ch_buf_free(&front);
}

static void case_qtl_build_ok(void)
{
    static const char *const renamed[4][2] = {
        { "GetVideoMediaGraphicsMode", "VideoMediaGetGraphicsMode" },
        { "SetVideoMediaGraphicsMode", "VideoMediaSetGraphicsMode" },
        { "GetVideoMediaStatistics", "VideoMediaGetStatistics" },
        { "ResetVideoMediaStatistics", "VideoMediaResetStatistics" },
    };
    static const char *const obsolete[7] = {
        "MusicGetController", "MusicGetInstrument", "MusicGetInstrumentNumber", "MusicSetFlatInstrument",
        "MusicSetInstrument", "MusicStoreInstrument", "NASetFlatInstrument",
    };
    static const uint8_t bad_selector[12] = { 0x3C, 0x60, 0x80, 0x01, 0x38, 0x63, 0x80, 0x02,
                                              0x4E, 0x80, 0x00, 0x20 };
    ch_buf data, rsrc, old_data, old_rsrc, image, check;
    uint32_t off[3], len[3], noff[3], nlen[3], tv = 0, w, i;
    const uint8_t *pef, *code;
    ch_cfrg_member *m = NULL;
    size_t n = 0, ndiff = 0, k;
    qf_export e, orig;

    qt_library(&data, &rsrc, off, len);
    ch_buf_init(&old_data);
    ch_buf_put(&old_data, data.p, data.len);
    ch_buf_init(&old_rsrc);
    ch_buf_put(&old_rsrc, rsrc.p, rsrc.len);
    ch_stage4b_test_qt_build(&data, &rsrc);

    if (ch_cfrg_read(rsrc.p, rsrc.len, &m, &n) != 1 || n != 3)
        qt_fail("cfrg no longer reads");
    for (k = 0; k < 3; k++) {
        noff[k] = m[k].offset;
        nlen[k] = m[k].length;
        if (noff[k] % 16 != 0 || noff[k] + nlen[k] > data.len)
            qt_fail("fragment not 16-byte aligned or outside the fork");
        if (k && (nlen[k] != len[k] || memcmp(data.p + noff[k], old_data.p + off[k], len[k]) != 0))
            qt_fail("a fragment behind the front one changed");
    }
    if (noff[0] != 0 || nlen[0] <= len[0] || noff[2] + nlen[2] != data.len || rsrc.len != old_rsrc.len)
        qt_fail("fork sizes");
    for (i = 0; i < rsrc.len; i++)
        ndiff += rsrc.p[i] != old_rsrc.p[i];
    if (ndiff == 0 || ndiff > 3u * 8u)
        qt_fail("resource fork: only the cfrg numbers may change");

    pef = data.p;
    for (i = 0; i < 4; i++) {
        e = qf_find(pef, renamed[i][0]);
        orig = qf_find(pef, renamed[i][1]);
        if (!e.found || e.cls != 2 || e.section != -3 || !orig.found || e.value != orig.value)
            qt_fail("a renamed call is not the re-export of its import");
    }
    for (i = 0; i < QF_IMPORTS; i++) {
        e = qf_find(pef, qf_imports[i]);
        if (!e.found || e.section != -3 || e.value != i)
            qt_fail("an old export was lost");
    }
    e = qf_find(pef, "LocalThing");
    if (!e.found || e.section != 1 || e.value != 0)
        qt_fail("the old local export was lost");
    for (i = 0; i < 7; i++) {
        e = qf_find(pef, obsolete[i]);
        if (!e.found || e.cls != 2 || e.section != 1 || (i && e.value != tv))
            qt_fail("an obsolete call is not the one new transition vector");
        tv = e.value;
    }
    if (ch_rd32(qf_loader(pef) + 52) != QF_IMPORTS + 1 + 11 || ch_rd32(qf_loader(pef) + 28) != QF_IMPORTS)
        qt_fail("export or import count");

    ch_buf_init(&image);
    ch_pef_unpack_pidata(pef + ch_rd32(pef + 68 + 20), ch_rd32(pef + 68 + 16), ch_rd32(pef + 68 + 12), &image);
    if (tv != 16 || image.len != 24 || ch_rd32(pef + 68 + 8) != 24 || image.p[8] != 0xAB)
        qt_fail("data section");
    if (!qf_relocate(pef, image.p, image.len, 0x10000u, 0x20000u))
        qt_fail("unknown relocation");
    w = ch_rd32(image.p + tv) - 0x10000u;
    if (ch_rd32(image.p + tv + 4) != 0x20000u || ch_rd32(image.p) != 0x10000u || ch_rd32(image.p + 4) != 0x20000u)
        qt_fail("transition vector relocation");
    code = pef + ch_rd32(pef + 40 + 20);
    if (w != 16 || ch_rd32(pef + 40 + 16) != 28 || ch_rd32(pef + 40 + 8) != 28 || memcmp(code + w, bad_selector, 12) != 0)
        qt_fail("the new code");
    /* what that code returns: lis r3,0x8001 ; addi r3,r3,-32766 */
    if (((ch_rd32(code + w) & 0xFFFFu) << 16) + (uint32_t)(int32_t)(int16_t)ch_rd16(code + w + 6) != 0x80008002u)
        qt_fail("return value");

    /* same input, same output */
    ch_buf_init(&check);
    ch_buf_put(&check, data.p, data.len);
    ch_buf_free(&data);
    ch_buf_free(&rsrc);
    qt_library(&data, &rsrc, off, len);
    ch_stage4b_test_qt_build(&data, &rsrc);
    if (data.len != check.len || memcmp(data.p, check.p, data.len) != 0)
        qt_fail("not deterministic");
    g_hook_returned = 1;
}

static void case_qtl_built_twice(void)
{
    ch_buf data, rsrc;
    uint32_t off[3], len[3];

    qt_library(&data, &rsrc, off, len);
    ch_stage4b_test_qt_build(&data, &rsrc);
    ch_stage4b_test_qt_build(&data, &rsrc);
    g_hook_returned = 1;
}

static void case_qtl_wrong_layout(void)
{
    ch_buf data, rsrc;
    uint32_t off[3], len[3];

    qt_library(&data, &rsrc, off, len);
    ch_buf_u8(&data, 0); /* the last fragment no longer ends the fork */
    ch_stage4b_test_qt_build(&data, &rsrc);
    g_hook_returned = 1;
}

static void case_qtl_no_import(void)
{
    ch_buf front, out;
    static const ch_pef_alias alias[1] = { { "NewName", "NotImported" } };

    qf_build(&front);
    ch_pef_add_export_aliases(front.p, front.len, "QuickTimeComponentsLib", alias, 1, &out);
    g_hook_returned = 1;
}

/* A container whose sections are not where the helpers would put them again. */
static void case_qtl_not_relayable(void)
{
    static const uint8_t code[4] = { 0x4E, 0x80, 0x00, 0x20 };
    static const char *const names[1] = { "NewName" };
    ch_buf front, out;

    qf_build(&front);
    ch_buf_u32(&front, 0); /* bytes behind the last section */
    ch_pef_add_local_function(front.p, front.len, code, sizeof code, names, 1, &out);
    g_hook_returned = 1;
}

/* The two source files: what = 0 raw, 1 AppleDouble, 2 no .rsrc file, 3 AppleDouble without entry 2, 4 data
 * hash wrong, 5 resource hash wrong, 6 no data file, 7 no option. */
static void qt_read_run(int what, const char *stem)
{
    ch_buf data, rsrc, file, d, r;
    uint32_t off[3], len[3];
    char dsha[65], rsha[65], path[64], rpath[80];

    qt_library(&data, &rsrc, off, len);
    ch_sha256_hex(data.p, data.len, dsha);
    ch_sha256_hex(rsrc.p, rsrc.len, rsha);
    snprintf(path, sizeof path, "gp_qtl_%s", stem);
    snprintf(rpath, sizeof rpath, "%s.rsrc", path);
    ch_buf_init(&file);
    if (what == 1 || what == 3) {
        ch_buf_u32(&file, 0x00051607u);
        ch_buf_u32(&file, 0x00020000u);
        ch_buf_zero(&file, 16);
        ch_buf_u16(&file, 2);
        ch_buf_u32(&file, 9); ch_buf_u32(&file, 50); ch_buf_u32(&file, 32);
        ch_buf_u32(&file, what == 3 ? 3u : 2u); ch_buf_u32(&file, 82); ch_buf_u32(&file, (uint32_t)rsrc.len);
        ch_buf_zero(&file, 32);
    }
    ch_buf_put(&file, rsrc.p, rsrc.len);
    remove(path);
    remove(rpath);
    if (what != 6 && ch_write_file(path, data.p, data.len) != 0)
        qt_fail("cannot write the data file");
    if (what != 2 && ch_write_file(rpath, file.p, file.len) != 0)
        qt_fail("cannot write the resource file");
    if (what == 4)
        dsha[0] = dsha[0] == '0' ? '1' : '0';
    if (what == 5)
        rsha[0] = rsha[0] == '0' ? '1' : '0';
    ch_stage4b_test_qt_read(what == 7 ? NULL : path, dsha, rsha, &d, &r);
    if (d.len != data.len || memcmp(d.p, data.p, d.len) != 0 || r.len != rsrc.len || memcmp(r.p, rsrc.p, r.len) != 0)
        qt_fail("not the bytes of the two forks");
    g_hook_returned = 1;
}
static void case_qtl_read_raw_ok(void) { qt_read_run(0, "raw"); }
static void case_qtl_read_appledouble_ok(void) { qt_read_run(1, "ad"); }
static void case_qtl_no_rsrc(void) { qt_read_run(2, "norsrc"); }
static void case_qtl_bad_appledouble(void) { qt_read_run(3, "badad"); }
static void case_qtl_wrong_data(void) { qt_read_run(4, "wrongd"); }
static void case_qtl_wrong_rsrc(void) { qt_read_run(5, "wrongr"); }
static void case_qtl_no_file(void) { qt_read_run(6, "nofile"); }
static void case_qtl_no_option(void) { qt_read_run(7, "noopt"); }

/* A synthetic volume: 64 allocation blocks of 512 bytes behind a 4,096-byte head, bitmap in sector 3. The file
 * has one block for its data fork (10) and one for its resource fork (20); the catalog fork is block 50. */
enum {
    QI_OK,         /* both forks extended where they are */
    QI_WRONG_DATA, /* the disk's data or resource fork is not the placeholder */
    QI_WRONG_RSRC,
    QI_NEIGHBOUR,  /* the blocks behind both forks are taken: a second extent each */
    QI_NO_EXTENT,  /* the data fork has three extents and the block behind the last is taken */
    QI_NO_ROOM     /* free blocks for the data fork, then too few for the resource fork */
};
static void qt_install_run(int what)
{
    static const uint8_t old_data[100] = { 1, 2, 3 }, old_rsrc[60] = { 4, 5, 6 };
    ch_buf work, ct, data, rsrc, back;
    ch_hfs v;
    ch_hfs_file ent;
    char dsha[65], rsha[65];
    size_t i;

    ch_buf_init(&work);
    ch_buf_zero(&work, 4096 + 64 * 512);
    ch_buf_init(&ct);
    ch_buf_zero(&ct, 512);
    memset(&v, 0, sizeof v);
    v.ab_base = 4096;
    v.dr_vbm_st = 3;
    v.dr_nm_al_blks = 64;
    v.dr_al_blk_siz = 512;
    v.ct_exts[0] = 50;
    v.ct_exts[1] = 1;
    v.ct_fl_sz = 512;
    put16(work.p + 1024 + 16, 30); /* drAllocPtr */
    put16(work.p + 1024 + 34, what == QI_NO_ROOM ? 4 : 61);
    work.p[1536 + 1] = 0x20u; /* block 10 */
    work.p[1536 + 2] = 0x08u; /* block 20 */
    if (what == QI_NEIGHBOUR) {
        work.p[1536 + 1] |= 0x10u; /* block 11 */
        work.p[1536 + 2] |= 0x04u; /* block 21 */
    }
    work.p[1536 + 6] = 0x20u; /* block 50 */
    memcpy(work.p + 4096 + 10 * 512, old_data, sizeof old_data);
    memcpy(work.p + 4096 + 20 * 512, old_rsrc, sizeof old_rsrc);
    memset(&ent, 0, sizeof ent);
    ent.data_off = 100;
    ent.d_lg_len = sizeof old_data;
    ent.d_py_len = ent.r_py_len = 512;
    ent.r_lg_len = sizeof old_rsrc;
    ent.d_exts[0] = 10; ent.d_exts[1] = 1;
    ent.r_exts[0] = 20; ent.r_exts[1] = 1;
    if (what == QI_NO_EXTENT) {
        ent.d_exts[2] = 12; ent.d_exts[3] = 1;
        ent.d_exts[4] = 14; ent.d_exts[5] = 1;
        ent.d_py_len = 1536;
        work.p[1536 + 1] |= 0x0Bu; /* blocks 12, 14 and 15 */
    }
    ch_buf_init(&data);
    for (i = 0; i < 2000; i++)
        ch_buf_u8(&data, (uint8_t)(i * 7 + 1));
    ch_buf_init(&rsrc);
    for (i = 0; i < 1500; i++)
        ch_buf_u8(&rsrc, (uint8_t)(i * 5 + 3));
    ch_sha256_hex(old_data, sizeof old_data, dsha);
    ch_sha256_hex(old_rsrc, sizeof old_rsrc, rsha);
    if (what == QI_WRONG_DATA)
        work.p[4096 + 10 * 512] ^= 1;
    if (what == QI_WRONG_RSRC)
        work.p[4096 + 20 * 512] ^= 1;
    ch_stage4b_test_qt_install(&work, &v, &ent, dsha, rsha, &data, &rsrc, &ct);

    /* the catalog record: lengths at +26/+30 (data) and +36/+40 (resources), extents at +74 and +86 */
    {
        /* the data and resource extents afterwards, in place or with a second extent each */
        uint16_t d[6] = { 10, 4, 0, 0, 0, 0 }, r[6] = { 20, 3, 0, 0, 0, 0 };

        if (what == QI_NEIGHBOUR) {
            d[1] = 1; d[2] = 30; d[3] = 3; /* from the allocation pointer */
            r[1] = 1; r[2] = 33; r[3] = 2;
        }
        if (ch_rd32(ct.p + 126) != 2000 || ch_rd32(ct.p + 130) != 2048 || ch_rd32(ct.p + 136) != 1500 ||
            ch_rd32(ct.p + 140) != 1536 || ch_rd16(work.p + 1024 + 34) != 56)
            qt_fail("catalog record or free count");
        for (i = 0; i < 6; i++)
            if (ch_rd16(ct.p + 174 + 2 * i) != d[i] || ch_rd16(ct.p + 186 + 2 * i) != r[i])
                qt_fail("extents");
        if (memcmp(work.p + 4096 + 50 * 512, ct.p, 512) != 0)
            qt_fail("catalog fork not written");
        ch_hfs_read_fork_buf(&v, &work, d, 2000, &back);
        if (memcmp(back.p, data.p, 2000) != 0)
            qt_fail("data fork");
        ch_buf_free(&back);
        ch_hfs_read_fork_buf(&v, &work, r, 1500, &back);
        if (memcmp(back.p, rsrc.p, 1500) != 0)
            qt_fail("resource fork");
    }
    g_hook_returned = 1;
}
static void case_qtl_install_ok(void) { qt_install_run(QI_OK); }
static void case_qtl_wrong_placeholder(void) { qt_install_run(QI_WRONG_DATA); }
static void case_qtl_wrong_placeholder_rsrc(void) { qt_install_run(QI_WRONG_RSRC); }
static void case_qtl_install_neighbour_ok(void) { qt_install_run(QI_NEIGHBOUR); }
static void case_qtl_install_no_extent(void) { qt_install_run(QI_NO_EXTENT); }
static void case_qtl_install_no_room(void) { qt_install_run(QI_NO_ROOM); }

#ifdef GOLDENPATCH_TEST_QUICKTIME_LIB
/* The real library on the B2 source disk (neither is in the repository: registered only where both exist).
 * times 2: the file is no longer the placeholder. */
static void qt_real_run(int times)
{
    static ch_buf img;
    static ch_hfs v;
    ch_stage4b_inputs in;
    ch_hfs_check r;
    char path[4096];
    int i;

    snprintf(path, sizeof path, "%s%s", GOLDENPATCH_SOURCE_ROOT, INSTALL_ASSET);
    ch_hfs_open(path, &v);
    if (ch_read_file(path, &img) != 0)
        ch_die("cannot read %s", path);
    memset(&in, 0, sizeof in);
    in.quicktime_library = GOLDENPATCH_TEST_QUICKTIME_LIB;
    for (i = 0; i < times; i++)
        ch_stage4b_test_run_op("quicktime_library_install", &img, &v, &in);
    if (ch_hfs_check_mem(img.p, img.len, &r) != 0 || ch_hfs_check_total(&r) != 0)
        qt_fail("hfscheck reports problems");
    ch_hfs_check_free(&r);
    g_hook_returned = 1;
}
static void case_qtl_real_ok(void) { qt_real_run(1); }
static void case_qtl_real_twice(void) { qt_real_run(2); }
#endif

/* ------------------------------------------------------------------ gx_window_clip_follows_visrgn (F-72)
 * Synthetic library: a code section of the real length holding only the words the op checks. Then the appended words
 * run in the interpreter over made-up QuickDraw GX and window records, with stand-ins for the two calls. */
#define GXC_CODE_OFF 0x80u
#define GXC_CODE_LEN 0xFA348u
#define GXC_SITE 0xBC460u
#define GXC_INVAL 0x939DCu
#define GXC_UNSCRAMBLE 0xF40F4u
#define GXC_WORDS 124u
#define GXC_TAIL 8u /* a data section behind the code: it has to move */

static void gxc_fork(ch_buf *b, int corrupt)
{
    uint8_t *p, *code;

    ch_buf_init(b);
    ch_buf_zero(b, GXC_CODE_OFF + GXC_CODE_LEN + GXC_TAIL);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ae_sechdr(p + 40, GXC_CODE_LEN, GXC_CODE_LEN, GXC_CODE_LEN, GXC_CODE_OFF, 0);
    ae_sechdr(p + 68, GXC_TAIL, GXC_TAIL, GXC_TAIL, GXC_CODE_OFF + GXC_CODE_LEN, 1);
    memset(p + GXC_CODE_OFF + GXC_CODE_LEN, 0x5A, GXC_TAIL);
    code = p + GXC_CODE_OFF;
    put32(code + GXC_SITE, 0x8062DBD4u ^ (corrupt ? 1u : 0u));
    put32(code + GXC_INVAL, 0x7C0802A6u);
    put32(code + GXC_INVAL + 4u, 0x90010008u);
    put32(code + GXC_UNSCRAMBLE, 0x8182DDF8u);
    put32(code + GXC_UNSCRAMBLE + 4u, 0x90410014u);
}

/* what the op has to make of gxc_fork(0): built here, not by the op */
static void gxc_expected(ch_buf *e)
{
    uint32_t w[GXC_WORDS], i;
    ch_buf f;

    gxc_fork(&f, 0);
    ch_stage4b_test_gx_window_clip_code(w);
    w[75] = kt_branch(GXC_CODE_LEN + 4u * 75u, GXC_INVAL, 1);
    w[82] = kt_branch(GXC_CODE_LEN + 4u * 82u, GXC_UNSCRAMBLE, 1);
    ch_buf_init(e);
    ch_buf_put(e, f.p, GXC_CODE_OFF + GXC_CODE_LEN);
    for (i = 0; i < GXC_WORDS; i++)
        ch_buf_u32(e, w[i]);
    ch_buf_put(e, f.p + GXC_CODE_OFF + GXC_CODE_LEN, GXC_TAIL);
    put32(e->p + 48, GXC_CODE_LEN + 4u * GXC_WORDS);
    put32(e->p + 52, GXC_CODE_LEN + 4u * GXC_WORDS);
    put32(e->p + 56, GXC_CODE_LEN + 4u * GXC_WORDS);
    put32(e->p + 88, GXC_CODE_OFF + GXC_CODE_LEN + 4u * GXC_WORDS);
    put32(e->p + GXC_CODE_OFF + GXC_SITE, kt_branch(GXC_SITE, GXC_CODE_LEN, 1));
    ch_buf_free(&f);
}

static void gxc_refused(int corrupt, int wrong_in, int wrong_out)
{
    ch_buf b;
    char sha[65];

    gxc_fork(&b, corrupt);
    ch_sha256_hex(b.p, b.len, sha);
    ch_stage4b_test_gx_window_clip_patch(&b, wrong_in ? NULL : sha, wrong_out ? NULL : sha);
    g_hook_returned = 1;
}

static void case_gxclip_wrong_hash(void) { gxc_refused(0, 1, 1); }
static void case_gxclip_wrong_word(void) { gxc_refused(1, 0, 1); }
static void case_gxclip_wrong_result(void) { gxc_refused(0, 0, 1); }

/* the patched synthetic library, through the op; a second run leaves it */
static int gxc_patched(ch_buf *b)
{
    ch_buf e, before;
    char sha_in[65], sha_out[65];

    gxc_fork(b, 0);
    gxc_expected(&e);
    ch_sha256_hex(b->p, b->len, sha_in);
    ch_sha256_hex(e.p, e.len, sha_out);
    ch_stage4b_test_gx_window_clip_patch(b, sha_in, sha_out);
    if (b->len != e.len || memcmp(b->p, e.p, e.len) != 0)
        return 0;
    ch_buf_init(&before);
    ch_buf_put(&before, b->p, b->len);
    ch_stage4b_test_gx_window_clip_patch(b, sha_in, sha_out);
    return b->len == before.len && memcmp(b->p, before.p, before.len) == 0;
}

static void case_gxclip_patch_ok(void)
{
    ch_buf b;

    if (!gxc_patched(&b)) {
        fprintf(stderr, "gxclip: not the expected bytes, or the second run changed them\n");
        return;
    }
    g_hook_returned = 1;
}

static void case_gxclip_real_ok(void)
{
    ch_buf b, r;

    if (!fbb20_read_pair("gxclip_real_ok", "/build/b12ops/GXCoreGraphics.data", "/build/b12ops/GXCoreGraphics.data",
                         &b, &r))
        return;
    ch_stage4b_test_gx_reset_entry_patch(&b, NULL, NULL);
    ch_stage4b_test_gx_window_clip_patch(&b, NULL, NULL);
    g_hook_returned = 1;
}

/* guest addresses; everything is in one region, so any other address is a fault */
#define GXC_MEM 0x10000000u
#define GXC_MEM_LEN 0x6000u
#define GXC_R2 (GXC_MEM + 0x4000u)
#define GXC_CLIENT (GXC_MEM + 0x200u)
#define GXC_TRANSFORM (GXC_MEM + 0x400u)
#define GXC_RECORD (GXC_MEM + 0x600u)
#define GXC_STALE (GXC_MEM + 0x640u)
#define GXC_PORT (GXC_MEM + 0x1000u)  /* the window's view port, reference 7 */
#define GXC_CHILD (GXC_MEM + 0x1100u) /* its child, reference 9: the one the transform names */
#define GXC_WINDOW (GXC_MEM + 0x2000u)
#define GXC_HANDLES (GXC_MEM + 0x2800u) /* +0 pixmap, +4 visRgn, +8 contRgn */
#define GXC_PIXMAP (GXC_MEM + 0x2900u)
#define GXC_VIS (GXC_MEM + 0x2A00u)
#define GXC_CONT (GXC_MEM + 0x2B00u)
#define GXC_FRAME (GXC_MEM + 0x3800u) /* GXDrawShape's frame */

static uint8_t gxc_mem[GXC_MEM_LEN];
static uint32_t gxc_code[GXC_WORDS];
static unsigned gxc_invalidated;
static uint32_t gxc_invalidated_port;

static void gxc_w32(uint32_t at, uint32_t v) { put32(gxc_mem + (at - GXC_MEM), v); }
static uint32_t gxc_r32(uint32_t at) { return get32(gxc_mem + (at - GXC_MEM)); }
static void gxc_w16(uint32_t at, uint32_t v) { put16(gxc_mem + (at - GXC_MEM), v); }

static void gxc_call(ppc_cpu *c, uint32_t target)
{
    const uint32_t port = c->r[3];
    unsigned k;

    for (k = 0; k < 13u; k++) /* the volatile registers are lost in a call */
        if (k != 1 && k != 2)
            c->r[k] = 0xBAD00000u + k;
    c->ctr = 0xBAD00000u;
    c->lr = 0xBAD00000u;
    if (target == GXC_INVAL) { /* same fragment: r2 stays, nothing is stored in the caller's frame */
        gxc_invalidated++;
        gxc_invalidated_port = port;
        c->r[3] = 0xBAD00003u;
    } else if (target == GXC_UNSCRAMBLE) { /* import glue: r2 saved at 20(r1) and replaced */
        ppc_store(c, c->r[1] + 20u, c->r[2]);
        c->r[2] = 0xBAD00002u;
        c->r[3] = port;
    } else {
        c->fault = 1;
    }
}

static void gxc_world(void)
{
    static const uint16_t vis[] = { 28, 0, 0, 100, 200, 0, 0, 200, 0x7FFF, 100, 0, 200, 0x7FFF, 0x7FFF };
    static const uint16_t cont[] = { 10, 40, 30, 140, 230 };
    unsigned k;

    memset(gxc_mem, 0, sizeof gxc_mem);
    gxc_w32(GXC_R2 - 3692u, GXC_MEM + 0x100u);
    gxc_w32(GXC_MEM + 0x100u, GXC_CLIENT);
    gxc_w32(GXC_R2 - 9260u, 0x5EED0000u);
    gxc_w32(GXC_CLIENT + 8u, GXC_PORT);
    gxc_w32(GXC_CLIENT + 28u, GXC_STALE);
    gxc_w32(GXC_TRANSFORM + 76u, 1u); /* +78: one view port */
    gxc_w32(GXC_TRANSFORM + 80u, 9u);
    gxc_w32(GXC_PORT + 20u, 7u);
    gxc_w32(GXC_PORT + 32u, GXC_CHILD);
    gxc_w32(GXC_PORT + 168u, GXC_WINDOW);
    gxc_w32(GXC_CHILD - 4u, GXC_PORT);
    gxc_w32(GXC_CHILD + 20u, 9u);
    /* first a record of another window that is gone: its window address is outside the memory */
    gxc_w32(GXC_STALE, GXC_RECORD);
    gxc_w32(GXC_STALE + 4u, 3u);
    gxc_w32(GXC_STALE + 8u, 0x70000000u);
    gxc_w32(GXC_RECORD + 4u, 7u);
    gxc_w32(GXC_RECORD + 8u, GXC_WINDOW);
    gxc_w32(GXC_RECORD + 16u, 0xDEADBEEFu); /* never set by the library */
    gxc_w32(GXC_WINDOW + 2u, GXC_HANDLES);
    gxc_w16(GXC_WINDOW + 6u, 0xC000u); /* a colour port */
    gxc_w32(GXC_WINDOW + 16u, 0x00000000u);
    gxc_w32(GXC_WINDOW + 20u, 0x006400C8u);
    gxc_w32(GXC_WINDOW + 24u, GXC_HANDLES + 4u);
    gxc_w32(GXC_WINDOW + 118u, GXC_HANDLES + 8u);
    gxc_w32(GXC_HANDLES, GXC_PIXMAP);
    gxc_w32(GXC_HANDLES + 4u, GXC_VIS);
    gxc_w32(GXC_HANDLES + 8u, GXC_CONT);
    gxc_w32(GXC_PIXMAP + 6u, 0xFFD8FFE2u);
    for (k = 0; k < sizeof vis / sizeof vis[0]; k++)
        gxc_w16(GXC_VIS + 2u * k, vis[k]);
    for (k = 0; k < sizeof cont / sizeof cont[0]; k++)
        gxc_w16(GXC_CONT + 2u * k, cont[k]);
}

/* one draw: 1 = the cave returned to the draw call as it must and called InvalidatePort `want` times on the
 * window's view port */
static int gxc_draw(const char *what, unsigned want)
{
    ppc_cpu c;
    uint8_t before[0x1000]; /* ends below the draw call's stack */
    unsigned k;
    uint32_t back;

    memset(&c, 0, sizeof c);
    c.reg[0].base = GXC_MEM;
    c.reg[0].len = GXC_MEM_LEN;
    c.reg[0].p = gxc_mem;
    c.n_reg = 1;
    c.code = gxc_code;
    c.code_at = c.local_lo = GXC_CODE_LEN;
    c.n_code = GXC_WORDS;
    c.local_hi = GXC_CODE_LEN + 4u * GXC_WORDS;
    c.call = gxc_call;
    for (k = 0; k < 32u; k++)
        c.r[k] = 0x11110000u + k;
    c.r[1] = GXC_FRAME;
    c.r[2] = GXC_R2;
    c.lr = GXC_SITE + 4u;
    gxc_w32(GXC_FRAME + 68u, gxc_r32(GXC_MEM + 0x30u) ? 0 : GXC_TRANSFORM);
    memcpy(before, gxc_mem + (GXC_WINDOW - GXC_MEM), sizeof before); /* window, handles, regions */
    gxc_invalidated = 0;
    back = ppc_run(&c, GXC_CODE_LEN);
    for (k = 26; k < 32u; k++)
        if (c.r[k] != 0x11110000u + k)
            back = 0;
    if (back != GXC_SITE + 4u || c.fault || c.r[1] != GXC_FRAME || c.r[2] != GXC_R2 || c.r[3] != 0x5EED0000u ||
        gxc_invalidated != want || (want && gxc_invalidated_port != GXC_PORT) ||
        memcmp(before, gxc_mem + (GXC_WINDOW - GXC_MEM), sizeof before) != 0) {
        fprintf(stderr, "gxclip cave, %s: back %lX, fault %d, calls %u\n", what, (unsigned long)back, c.fault,
                gxc_invalidated);
        return 0;
    }
    return 1;
}

static void case_gxclip_cave(void)
{
    ch_buf b;
    unsigned k;

    if (!gxc_patched(&b))
        return;
    for (k = 0; k < GXC_WORDS; k++)
        gxc_code[k] = get32(b.p + GXC_CODE_OFF + GXC_CODE_LEN + 4u * k);

    gxc_world();
    if (!gxc_draw("first draw", 1) || !(gxc_mem[GXC_PORT - GXC_MEM + 4u] & 1u) || !gxc_draw("nothing changed", 0))
        return;
    gxc_w16(GXC_VIS + 16u, 0x0032u); /* a point inside the region: same size and box */
    if (!gxc_draw("region data", 1) || !gxc_draw("then quiet", 0))
        return;
    gxc_w16(GXC_VIS + 8u, 150u);
    if (!gxc_draw("region box", 1))
        return;
    gxc_w16(GXC_CONT + 4u, 31u);
    if (!gxc_draw("content region", 1))
        return;
    gxc_w32(GXC_WINDOW + 20u, 0x006400C9u);
    if (!gxc_draw("port rectangle", 1))
        return;
    gxc_w32(GXC_PIXMAP + 6u, 0xFFD8FFE3u);
    if (!gxc_draw("port origin", 1) || !gxc_draw("then quiet", 0))
        return;
    gxc_w32(GXC_HANDLES + 4u, 0); /* purged */
    if (!gxc_draw("visRgn purged", 1) || !gxc_draw("then quiet", 0))
        return;
    gxc_w32(GXC_WINDOW + 24u, 0); /* nil handle */
    gxc_w32(GXC_WINDOW + 118u, 0);
    if (!gxc_draw("nil region handles", 1) || !gxc_draw("then quiet", 0))
        return;
    gxc_w32(GXC_HANDLES, 0); /* no pixmap */
    if (!gxc_draw("nil pixmap", 1))
        return;
    gxc_w32(GXC_WINDOW + 2u, 0);
    if (!gxc_draw("nil pixmap handle", 0)) /* no pixmap either way: not read */
        return;

    gxc_world();
    gxc_w16(GXC_WINDOW + 6u, 0x0050u); /* a black and white port: bounds in the window record */
    gxc_w32(GXC_WINDOW + 8u, 0x00000000u);
    if (!gxc_draw("old port, first", 1) || !gxc_draw("old port, quiet", 0))
        return;
    gxc_w32(GXC_WINDOW + 8u, 0x00010000u);
    if (!gxc_draw("old port, moved", 1))
        return;

    gxc_world();
    gxc_w32(GXC_TRANSFORM + 80u, 7u); /* the window's view port itself */
    if (!gxc_draw("window port drawn", 1))
        return;

    /* nothing to look at: no call, and nothing outside the memory is read */
    gxc_world();
    gxc_w32(GXC_TRANSFORM + 80u, 5u);
    if (!gxc_draw("unknown port reference", 0))
        return;
    gxc_world();
    gxc_w32(GXC_TRANSFORM + 76u, 0);
    if (!gxc_draw("no view port", 0))
        return;
    gxc_world();
    gxc_w32(GXC_CHILD - 4u, 0); /* no parent: the child belongs to no window */
    if (!gxc_draw("offscreen port", 0))
        return;
    gxc_world();
    gxc_w32(GXC_STALE, 0); /* the window's record is gone */
    if (!gxc_draw("disposed window", 0))
        return;
    gxc_world();
    gxc_w32(GXC_PORT + 168u, GXC_WINDOW + 1u);
    gxc_w32(GXC_RECORD + 8u, GXC_WINDOW + 1u);
    if (!gxc_draw("odd window pointer", 0))
        return;
    gxc_world();
    gxc_w32(GXC_CLIENT + 28u, 0);
    if (!gxc_draw("empty window list", 0))
        return;
    gxc_world();
    gxc_w32(GXC_PORT - 4u, GXC_CHILD); /* a loop of parents ends */
    gxc_w32(GXC_PORT + 168u, 0);
    if (!gxc_draw("parent loop", 0))
        return;
    gxc_world();
    gxc_w32(GXC_MEM + 0x100u, 0);
    if (!gxc_draw("no client", 0))
        return;
    gxc_world();
    gxc_w32(GXC_MEM + 0x30u, 1u);
    if (!gxc_draw("no transform", 0))
        return;
    g_hook_returned = 1;
}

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
    { "chooser_wrong_hash", 1, "Chooser is not the known D11E4 original", case_chooser_wrong_hash },
    { "chooser_wrong_bytes", 1, "unexpected Chooser bytes at code+0x2e0", case_chooser_wrong_bytes },
    { "chooser_patch_ok", 0, NULL, case_chooser_patch_ok },
    { "aedm_wrong_hash", 1, "AEDataModel is not the known D11E4 original", case_aedm_wrong_hash },
    { "aedm_wrong_bytes", 1, "unexpected AEDataModel bytes at code+0xdc84", case_aedm_wrong_bytes },
    { "aedm_too_big", 1, "AEDataModel grows to", case_aedm_too_big },
    { "aedm_patch_ok", 0, NULL, case_aedm_patch_ok },
    { "aedml_wrong_hash", 1, "AEDataModel is not the F-32 output", case_aedml_wrong_hash },
    { "aedml_wrong_wrapper", 1, "unexpected AEDataModel bytes at code+0x181c", case_aedml_wrong_wrapper },
    { "aedml_wrong_null", 1, "unexpected AEDataModel bytes at code+0x7b8", case_aedml_wrong_null },
    { "aedml_wrong_reco", 1, "unexpected AEDataModel bytes at code+0x3848", case_aedml_wrong_reco },
    { "aedml_wrong_epilogue", 1, "unexpected AEDataModel bytes at code+0x18b0", case_aedml_wrong_epilogue },
    { "aedml_wrong_stub", 1, "unexpected AEDataModel bytes at code+0xf3d4", case_aedml_wrong_stub },
    { "aedml_wrong_context", 1, "unexpected AEDataModel bytes at code+0x180c", case_aedml_wrong_context },
    { "aedml_wrong_length", 1, "unexpected AEDataModel code section length", case_aedml_wrong_length },
    { "aedml_too_big", 1, "AEDataModel grows to", case_aedml_too_big },
    { "aedml_wrong_result", 1, "list-coercion result is not the known one", case_aedml_wrong_result },
    { "aedml_patch_ok", 0, NULL, case_aedml_patch_ok },
    { "aedml_real_ok", 0, NULL, case_aedml_real_ok },
    { "finder_about_wrong_hash", 1, "Finder is not the known golden-path Finder", case_finder_about_wrong_hash },
    { "finder_about_wrong_bytes", 1, "unexpected Finder bytes at code+0x14ab68", case_finder_about_wrong_bytes },
    { "finder_about_wrong_context", 1, "unexpected Finder bytes at code+0x14ab6c", case_finder_about_wrong_context },
    { "finder_about_patch_ok", 0, NULL, case_finder_about_patch_ok },
    { "coremenu_wrong_hash", 1, "CoreMenu is not the known D11E4 original", case_coremenu_wrong_hash },
    { "coremenu_wrong_bytes", 1, "unexpected CoreMenu bytes at code+0x494", case_coremenu_wrong_bytes },
    { "coremenu_too_big", 1, "CoreMenu grows to", case_coremenu_too_big },
    { "coremenu_patch_ok", 0, NULL, case_coremenu_patch_ok },
    { "menusdiv_wrong_hash", 1, "refusing the FBB-18 divider patch", case_menusdiv_wrong_hash },
    { "menusdiv_wrong_bytes", 1, "unexpected Menus bytes at code+0x6578", case_menusdiv_wrong_bytes },
    { "menusdiv_wrong_first", 1, "unexpected Menus bytes at code+0x1ad0", case_menusdiv_wrong_first },
    { "menusdiv_patch_ok", 0, NULL, case_menusdiv_patch_ok },
    { "soundbundle_wrong_hash", 1, "refusing the FBB-16 patch", case_soundbundle_wrong_hash },
    { "soundbundle_wrong_bytes", 1, "unexpected SoundBundle bytes at code+0x72cc", case_soundbundle_wrong_bytes },
    { "soundbundle_wrong_ref", 1, "unexpected SoundBundle bytes at code+0x7368", case_soundbundle_wrong_ref },
    { "soundbundle_wrong_result", 1, "FBB-16 SoundBundle result is not the expected bytes", case_soundbundle_wrong_result },
    { "soundbundle_patch_ok", 0, NULL, case_soundbundle_patch_ok },
    { "palunlock_wrong_hash", 1, "Palettes is not the known", case_palunlock_wrong_hash },
    { "palunlock_wrong_word", 1, "unexpected Palettes bytes at code+0x47c4", case_palunlock_wrong_word },
    { "palunlock_wrong_result", 1, "result is not the expected bytes", case_palunlock_wrong_result },
    { "palunlock_twice", 1, "unexpected Palettes bytes at code+0x47c4", case_palunlock_twice },
    { "palunlock_patch_ok", 0, NULL, case_palunlock_patch_ok },
    { "palunlock_branch_words", 0, NULL, case_palunlock_branch_words },
    { "palunlock_real_ok", 0, NULL, case_palunlock_real_ok },
    { "palunlock_real_twice", 1, "Palettes is not the known", case_palunlock_real_twice },
    { "kct_wrong_hash", 1, "refusing the message timer patch", case_kct_wrong_hash },
    { "kct_wrong_recv", 1, "unexpected KernelCore bytes at code+0x57644", case_kct_wrong_recv },
    { "kct_wrong_send", 1, "unexpected KernelCore bytes at code+0x572e0", case_kct_wrong_send },
    { "kct_wrong_stub_last", 1, "unexpected KernelCore bytes at code+0x4a14", case_kct_wrong_stub_last },
    { "kct_wrong_stub_first", 1, "unexpected KernelCore bytes at code+0x4a14", case_kct_wrong_stub_first },
    { "kct_wrong_result", 1, "result is not the expected bytes", case_kct_wrong_result },
    { "kct_twice", 1, "unexpected KernelCore bytes at code+0x4a14", case_kct_twice },
    { "kct_patch_ok", 0, NULL, case_kct_patch_ok },
    { "kct_branch_words", 0, NULL, case_kct_branch_words },
    { "kct_real_ok", 0, NULL, case_kct_real_ok },
    { "kct_real_twice", 1, "refusing the message timer patch", case_kct_real_twice },
    { "menusshow_wrong_hash", 1, "refusing the FBB-17 ShowMenu patch", case_menusshow_wrong_hash },
    { "menusshow_wrong_bytes", 1, "unexpected Menus bytes at code+0xe7d4", case_menusshow_wrong_bytes },
    { "menusshow_wrong_last", 1, "unexpected Menus bytes at code+0xe800", case_menusshow_wrong_last },
    { "menusshow_short_code", 1, "unexpected Menus bytes at code+0xe7c0 (past the code section)", case_menusshow_short_code },
    { "menusshow_wrong_result", 1, "FBB-17 MenusBundle result is not the expected bytes", case_menusshow_wrong_result },
    { "menusshow_patch_ok", 0, NULL, case_menusshow_patch_ok },
    { "mempurge_wrong_hash", 1, "refusing the FBB-19 patch", case_mempurge_wrong_hash },
    { "mempurge_wrong_bytes", 1, "unexpected Memory bytes at code+0xfaa8", case_mempurge_wrong_bytes },
    { "mempurge_wrong_last", 1, "unexpected Memory bytes at code+0x2a0c", case_mempurge_wrong_last },
    { "mempurge_wrong_first", 1, "unexpected Memory bytes at code+0x2c6c", case_mempurge_wrong_first },
    { "mempurge_wrong_result", 1, "FBB-19 Memory result is not the expected bytes", case_mempurge_wrong_result },
    { "mempurge_patch_ok", 0, NULL, case_mempurge_patch_ok },
    { "mempurge_real_ok", 0, NULL, case_mempurge_real_ok },
    { "getdiraccess_wrong_hash", 1, "refusing the F-39 patch", case_getdiraccess_wrong_hash },
    { "getdiraccess_wrong_bytes", 1, "unexpected Files bytes at code+0xb610", case_getdiraccess_wrong_bytes },
    { "getdiraccess_wrong_last", 1, "unexpected Files bytes at code+0xb710", case_getdiraccess_wrong_last },
    { "getdiraccess_wrong_flag", 1, "unexpected Files bytes at code+0xb608", case_getdiraccess_wrong_flag },
    { "getdiraccess_wrong_tail", 1, "unexpected Files bytes at code+0xb728", case_getdiraccess_wrong_tail },
    { "getdiraccess_wrong_result", 1, "F-39 Files result is not the expected bytes", case_getdiraccess_wrong_result },
    { "getdiraccess_patch_ok", 0, NULL, case_getdiraccess_patch_ok },
    { "getdiraccess_real_ok", 0, NULL, case_getdiraccess_real_ok },
    { "eofgrow_wrong_hash", 1, "refusing the FBB-20 patch", case_eofgrow_wrong_hash },
    { "eofgrow_wrong_bytes", 1, "unexpected FSCommon bytes at code+0xa600", case_eofgrow_wrong_bytes },
    { "eofgrow_wrong_last", 1, "unexpected FSCommon bytes at code+0xa600", case_eofgrow_wrong_last },
    { "eofgrow_wrong_result", 1, "FBB-20 FSCommon result is not the expected bytes", case_eofgrow_wrong_result },
    { "eofgrow_patch_ok", 0, NULL, case_eofgrow_patch_ok },
    { "eofgrow_real_ok", 0, NULL, case_eofgrow_real_ok },
    { "exactlen_wrong_hash", 1, "refusing the FBB-20 patch", case_exactlen_wrong_hash },
    { "exactlen_wrong_bytes", 1, "unexpected CoreResources bytes at code+0x195b4", case_exactlen_wrong_bytes },
    { "exactlen_wrong_last", 1, "unexpected CoreResources bytes at code+0x195f8", case_exactlen_wrong_last },
    { "exactlen_wrong_update", 1, "unexpected CoreResources bytes at code+0x17068", case_exactlen_wrong_update },
    { "exactlen_wrong_getlen", 1, "unexpected CoreResources bytes at code+0x3f30", case_exactlen_wrong_getlen },
    { "exactlen_wrong_glue", 1, "unexpected CoreResources bytes at code+0x1a874", case_exactlen_wrong_glue },
    { "exactlen_wrong_attr_first", 1, "unexpected CoreResources bytes at code+0x167bc", case_exactlen_wrong_attr_first },
    { "exactlen_wrong_attr_last", 1, "unexpected CoreResources bytes at code+0x167f0", case_exactlen_wrong_attr_last },
    { "exactlen_wrong_result", 1, "FBB-20 CoreResources result is not the expected bytes", case_exactlen_wrong_result },
    { "exactlen_patch_ok", 0, NULL, case_exactlen_patch_ok },
    { "exactlen_real_ok", 0, NULL, case_exactlen_real_ok },
    { "mapbody_wrong_hash", 1, "refusing the F-36 patch", case_mapbody_wrong_hash },
    { "mapbody_wrong_stwu", 1, "unexpected CoreResources bytes at code+0x16d68", case_mapbody_wrong_stwu },
    { "mapbody_wrong_this", 1, "unexpected CoreResources bytes at code+0x16d74", case_mapbody_wrong_this },
    { "mapbody_wrong_site", 1, "unexpected CoreResources bytes at code+0x16ec0", case_mapbody_wrong_site },
    { "mapbody_wrong_next", 1, "unexpected CoreResources bytes at code+0x16ec4", case_mapbody_wrong_next },
    { "mapbody_wrong_resume", 1, "unexpected CoreResources bytes at code+0x16ec8", case_mapbody_wrong_resume },
    { "mapbody_wrong_lang", 1, "unexpected CoreResources bytes at code+0x24f00", case_mapbody_wrong_lang },
    { "mapbody_wrong_lang2", 1, "unexpected CoreResources bytes at code+0x24f04", case_mapbody_wrong_lang2 },
    { "mapbody_wrong_good", 1, "unexpected CoreResources bytes at code+0x24f58", case_mapbody_wrong_good },
    { "mapbody_wrong_bad", 1, "unexpected CoreResources bytes at code+0x24f5c", case_mapbody_wrong_bad },
    { "mapbody_wrong_result", 1, "F-36 CoreResources result is not the expected bytes", case_mapbody_wrong_result },
    { "fontdir_wrong_hash", 1, "refusing the F-37 patch", case_fontdir_wrong_hash },
    { "fontdir_wrong_first", 1, "unexpected FontObjectsBundle bytes at code+0x75ac", case_fontdir_wrong_first },
    { "fontdir_wrong_last", 1, "unexpected FontObjectsBundle bytes at code+0x76c8", case_fontdir_wrong_last },
    { "fontdir_wrong_leave", 1, "unexpected FontObjectsBundle bytes at code+0x76cc", case_fontdir_wrong_leave },
    { "fontdir_wrong_glue", 1, "unexpected FontObjectsBundle bytes at code+0xe550", case_fontdir_wrong_glue },
    { "fontdir_wrong_result", 1, "F-37 FontObjectsBundle result is not the expected bytes", case_fontdir_wrong_result },
    { "mapbody_rules_ok", 0, NULL, case_mapbody_rules_ok },
    { "mapbody_equiv_ok", 0, NULL, case_mapbody_equiv_ok },
    { "mapbody_patch_ok", 0, NULL, case_mapbody_patch_ok },
    { "mapbody_real_ok", 0, NULL, case_mapbody_real_ok },
    { "fontdir_patch_ok", 0, NULL, case_fontdir_patch_ok },
    { "fontdir_real_ok", 0, NULL, case_fontdir_real_ok },
    { "ctxtype_wrong_hash", 1, "refusing the F-41 patch", case_ctxtype_wrong_hash },
    { "ctxtype_wrong_first", 1, "unexpected Windows bytes at code+0xc58", case_ctxtype_wrong_first },
    { "ctxtype_wrong_result", 1, "not the expected bytes", case_ctxtype_wrong_result },
    { "ctxtype_twice", 1, "refusing the F-41 patch", case_ctxtype_twice },
    { "ctxtype_patch_ok", 0, NULL, case_ctxtype_patch_ok },
    { "floatcls_wrong_hash", 1, "refusing the F-45 patch", case_floatcls_wrong_hash },
    { "floatcls_wrong_first", 1, "unexpected Windows bytes at code+0x1c008", case_floatcls_wrong_first },
    { "floatcls_wrong_last", 1, "unexpected Windows bytes at code+0x1c04c", case_floatcls_wrong_last },
    { "floatcls_wrong_result", 1, "not the expected bytes", case_floatcls_wrong_result },
    { "floatcls_twice", 1, "refusing the F-45 patch", case_floatcls_twice },
    { "floatcls_patch_ok", 0, NULL, case_floatcls_patch_ok },
    { "rejoin_wrong_hash", 1, "refusing the F-42 patch", case_rejoin_wrong_hash },
    { "rejoin_wrong_first", 1, "unexpected Resources bytes at code+0xd900", case_rejoin_wrong_first },
    { "rejoin_wrong_last", 1, "unexpected Resources bytes at code+0xd94c", case_rejoin_wrong_last },
    { "rejoin_wrong_result", 1, "not the expected bytes", case_rejoin_wrong_result },
    { "rejoin_twice", 1, "refusing the F-42 patch", case_rejoin_twice },
    { "rejoin_patch_ok", 0, NULL, case_rejoin_patch_ok },
    { "aeown_wrong_hash", 1, "refusing the F-44 patch", case_aeown_wrong_hash },
    { "aeown_wrong_first", 1, "unexpected AppleEventsLib bytes at code+0x1048", case_aeown_wrong_first },
    { "aeown_wrong_last", 1, "unexpected AppleEventsLib bytes at code+0x3060", case_aeown_wrong_last },
    { "aeown_wrong_result", 1, "not the expected bytes", case_aeown_wrong_result },
    { "aeown_twice", 1, "refusing the F-44 patch", case_aeown_twice },
    { "aeown_patch_ok", 0, NULL, case_aeown_patch_ok },
    { "ctxtype_real_ok", 0, NULL, case_ctxtype_real_ok },
    { "floatcls_real_ok", 0, NULL, case_floatcls_real_ok },
    { "rejoin_real_ok", 0, NULL, case_rejoin_real_ok },
    { "aeown_real_ok", 0, NULL, case_aeown_real_ok },
    { "privateif_wrong_hash", 1, "not the known input", case_privateif_wrong_hash },
    { "privateif_wrong_result", 1, "not the expected bytes", case_privateif_wrong_result },
    { "privateif_too_big", 1, "PrivateInterfaceLib grows to", case_privateif_too_big },
    { "privateif_twice", 1, "not the known input", case_privateif_twice },
    { "privateif_patch_ok", 0, NULL, case_privateif_patch_ok },
    { "privateif_real_ok", 0, NULL, case_privateif_real_ok },
    { "rdl_wrong_hash", 1, "refusing the F-38 patch", case_rdl_wrong_hash },
    { "rdl_wrong_first", 1, "unexpected Resources bytes at code+0x61a4", case_rdl_wrong_first },
    { "rdl_wrong_last", 1, "unexpected Resources bytes at code+0x10bb8", case_rdl_wrong_last },
    { "rdl_wrong_result", 1, "not the expected bytes", case_rdl_wrong_result },
    { "rdl_patch_ok", 0, NULL, case_rdl_patch_ok },
    { "rdl_real_ok", 0, NULL, case_rdl_real_ok },
    { "f46_start_wrong_hash", 1, "refusing the F-46 patch", case_f46_start_wrong_hash },
    { "f46_start_wrong_first", 1, "unexpected Finder bytes at code+0x498b8", case_f46_start_wrong_first },
    { "f46_start_wrong_last", 1, "unexpected Finder bytes at code+0x49918", case_f46_start_wrong_last },
    { "f46_start_wrong_result", 1, "not the expected bytes", case_f46_start_wrong_result },
    { "f46_start_twice", 1, "refusing the F-46 patch", case_f46_start_twice },
    { "f46_start_patch_ok", 0, NULL, case_f46_start_patch_ok },
    { "f46_start_real_ok", 0, NULL, case_f46_start_real_ok },
    { "qdtext_wrong_hash", 1, "refusing the narrow glyph patch", case_qdtext_wrong_hash },
    { "qdtext_wrong_first", 1, "unexpected QuickdrawText bytes at code+0x39b4", case_qdtext_wrong_first },
    { "qdtext_wrong_end", 1, "unexpected QuickdrawText bytes at code+0x39b4", case_qdtext_wrong_end },
    { "qdtext_wrong_after", 1, "unexpected QuickdrawText bytes at code+0x39b4", case_qdtext_wrong_after },
    { "qdtext_wrong_result", 1, "narrow glyph result is not the expected bytes", case_qdtext_wrong_result },
    { "qdtext_twice", 1, "refusing the narrow glyph patch", case_qdtext_twice },
    { "qdtext_real_ok", 0, NULL, case_qdtext_real_ok },
    { "themebw_wrong_hash", 1, "refusing the theme picture list patch", case_themebw_wrong_hash },
    { "themebw_wrong_count", 1, "1 picture lists with blank bitmaps, expected 2", case_themebw_wrong_count },
    { "themebw_compressed", 1, "compressed or out of range", case_themebw_compressed },
    { "themebw_overrun", 1, "runs past the fork", case_themebw_overrun },
    { "themebw_short", 1, "shorter than its bitmaps", case_themebw_short },
    { "themebw_wrong_result", 1, "theme picture list result is not the expected bytes", case_themebw_wrong_result },
    { "themebw_twice", 1, "0 picture lists with blank bitmaps, expected 1", case_themebw_twice },
    { "themebw_zero_tail", 0, NULL, case_themebw_zero_tail },
    { "themebw_data_tail", 1, "has data after its resource map", case_themebw_data_tail },
    { "themebw_patch_ok", 0, NULL, case_themebw_patch_ok },
    { "themebw_real_ok", 0, NULL, case_themebw_real_ok },
    { "framerings_wrong_hash", 1, "refusing the frame ring patch", case_framerings_wrong_hash },
    { "framerings_wrong_first", 1, "unexpected AppearanceBundle bytes at code+0xa554", case_framerings_wrong_first },
    { "framerings_wrong_last", 1, "unexpected AppearanceBundle bytes at code+0xa580", case_framerings_wrong_last },
    { "framerings_wrong_result", 1, "frame ring result is not the expected bytes", case_framerings_wrong_result },
    { "framerings_twice", 1, "unexpected AppearanceBundle bytes at code+0xa560", case_framerings_twice },
    { "framerings_patch_ok", 0, NULL, case_framerings_patch_ok },
    { "framerings_real_ok", 0, NULL, case_framerings_real_ok },
    { "dispprefs_wrong_hash", 1, "refusing the saved display settings patch", case_dispprefs_wrong_hash },
    { "dispprefs_wrong_first", 1, "unexpected DisplayLib bytes at code+0xce8", case_dispprefs_wrong_first },
    { "dispprefs_wrong_site", 1, "unexpected DisplayLib bytes at code+0xcec", case_dispprefs_wrong_site },
    { "dispprefs_wrong_last", 1, "unexpected DisplayLib bytes at code+0xcf8", case_dispprefs_wrong_last },
    { "dispprefs_short_code", 1, "(past the code section)", case_dispprefs_short_code },
    { "dispprefs_wrong_result", 1, "saved display settings result is not the expected bytes", case_dispprefs_wrong_result },
    { "dispprefs_twice", 1, "refusing the saved display settings patch", case_dispprefs_twice },
    { "dispprefs_patch_ok", 0, NULL, case_dispprefs_patch_ok },
    { "dispprefs_real_ok", 0, NULL, case_dispprefs_real_ok },
    { "asyncrec_wrong_hash", 1, "refusing the async record patch", case_asyncrec_wrong_hash },
    { "asyncrec_wrong_first", 1, "unexpected Files bytes at code+0x19b48", case_asyncrec_wrong_first },
    { "asyncrec_wrong_last", 1, "unexpected Files bytes at code+0x1a0d8", case_asyncrec_wrong_last },
    { "asyncrec_wrong_result", 1, "not the expected bytes", case_asyncrec_wrong_result },
    { "asyncrec_twice", 1, "refusing the async record patch", case_asyncrec_twice },
    { "asyncrec_patch_ok", 0, NULL, case_asyncrec_patch_ok },
    { "asyncrec_real_ok", 0, NULL, case_asyncrec_real_ok },
    { "nvdirect_wrong_hash", 1, "refusing the NVRAM addressing patch", case_nvdirect_wrong_hash },
    { "nvdirect_wrong_first", 1, "unexpected NVRAMCudaPluginGrC bytes at code+0x5c", case_nvdirect_wrong_first },
    { "nvdirect_wrong_last", 1, "unexpected NVRAMCudaPluginGrC bytes at code+0xd4", case_nvdirect_wrong_last },
    { "nvdirect_wrong_result", 1, "not the expected bytes", case_nvdirect_wrong_result },
    { "nvdirect_twice", 1, "refusing the NVRAM addressing patch", case_nvdirect_twice },
    { "nvdirect_patch_ok", 0, NULL, case_nvdirect_patch_ok },
    { "nvdirect_real_ok", 0, NULL, case_nvdirect_real_ok },
    { "cliprow_wrong_hash", 1, "refusing the clip row end patch", case_cliprow_wrong_hash },
    { "cliprow_wrong_first", 1, "unexpected Quickdraw bytes at code+0x54d40", case_cliprow_wrong_first },
    { "cliprow_wrong_last", 1, "unexpected Quickdraw bytes at code+0x5d920", case_cliprow_wrong_last },
    { "cliprow_wrong_result", 1, "not the expected bytes", case_cliprow_wrong_result },
    { "cliprow_twice", 1, "refusing the clip row end patch", case_cliprow_twice },
    { "cliprow_patch_ok", 0, NULL, case_cliprow_patch_ok },
    { "cliprow_real_ok", 0, NULL, case_cliprow_real_ok },
    { "celllen_wrong_hash", 1, "refusing the missing cell length patch", case_celllen_wrong_hash },
    { "celllen_wrong_context", 1, "unexpected Lists bytes at code+0x22f4", case_celllen_wrong_context },
    { "celllen_wrong_store", 1, "unexpected Lists bytes at code+0x2368", case_celllen_wrong_store },
    { "celllen_wrong_result", 1, "not the expected bytes", case_celllen_wrong_result },
    { "celllen_twice", 0, NULL, case_celllen_twice },
    { "celllen_patch_ok", 0, NULL, case_celllen_patch_ok },
    { "celllen_real_ok", 0, NULL, case_celllen_real_ok },
    { "lastclick_wrong_hash", 1, "refusing the LLastClick glue patch", case_lastclick_wrong_hash },
    { "lastclick_wrong_context", 1, "unexpected Lists bytes at code+0x7b4c", case_lastclick_wrong_context },
    { "lastclick_wrong_word", 1, "unexpected Lists bytes at code+0x7b6c", case_lastclick_wrong_word },
    { "lastclick_wrong_result", 1, "not the expected bytes", case_lastclick_wrong_result },
    { "structres_wrong_hash", 1, "refusing the structure result patch", case_structres_wrong_hash },
    { "structres_wrong_rsrc_hash", 1, "refusing the structure result patch", case_structres_wrong_rsrc_hash },
    { "structres_wrong_result", 1, "the structure result patch result is not the expected bytes", case_structres_wrong_result },
    { "structres_half", 1, "refusing the structure result patch", case_structres_half },
    { "structres_wrong_import", 1, "ListsDIL does not import LLastClick", case_structres_wrong_import },
    { "structres_wrong_reloc", 1, "TextUtilsDIL: unexpected relocations", case_structres_wrong_reloc },
    { "lastclick_twice", 0, NULL, case_lastclick_twice },
    { "lastclick_patch_ok", 0, NULL, case_lastclick_patch_ok },
    { "lastclick_glue", 0, NULL, case_lastclick_glue },
    { "lastclick_real_ok", 0, NULL, case_lastclick_real_ok },
    { "structres_patch_ok", 0, NULL, case_structres_patch_ok },
    { "structres_real_ok", 0, NULL, case_structres_real_ok },
    { "gcbat_wrong_hash", 1, "refusing the Grand Central BAT patch", case_gcbat_wrong_hash },
    { "gcbat_wrong_context", 1, "unexpected PSMotherboard bytes at code+0x60ec", case_gcbat_wrong_context },
    { "gcbat_wrong_word", 1, "unexpected PSMotherboard bytes at code+0x60f0", case_gcbat_wrong_word },
    { "gcbat_wrong_result", 1, "not the expected bytes", case_gcbat_wrong_result },
    { "gcbat_second_run", 1, "refusing the Grand Central BAT patch", case_gcbat_second_run },
    { "gcbat_patch_ok", 0, NULL, case_gcbat_patch_ok },
    { "gcbat_real_ok", 0, NULL, case_gcbat_real_ok },
    { "alcnt_wrong_hash", 1, "refusing the Allocate slack count patch", case_alcnt_wrong_hash },
    { "alcnt_wrong_context", 1, "unexpected Files bytes at code+0x140f0", case_alcnt_wrong_context },
    { "alcnt_wrong_first", 1, "unexpected Files bytes at code+0x14104", case_alcnt_wrong_first },
    { "alcnt_wrong_last", 1, "unexpected Files bytes at code+0x1416c", case_alcnt_wrong_last },
    { "alcnt_wrong_result", 1, "not the expected bytes", case_alcnt_wrong_result },
    { "alcnt_twice", 0, NULL, case_alcnt_twice },
    { "alcnt_patch_ok", 0, NULL, case_alcnt_patch_ok },
    { "alcnt_real_ok", 0, NULL, case_alcnt_real_ok },
    { "compmoved_wrong_hash", 1, "refusing the moved-table patch", case_compmoved_wrong_hash },
    { "compmoved_wrong_first", 1, "unexpected Components bytes at code+0x1cb8", case_compmoved_wrong_first },
    { "compmoved_wrong_last", 1, "unexpected Components bytes at code+0x5fd8", case_compmoved_wrong_last },
    { "compmoved_wrong_result", 1, "result is not the expected bytes", case_compmoved_wrong_result },
    { "compinst_wrong_hash", 1, "refusing the moved-instances patch", case_compinst_wrong_hash },
    { "compinst_wrong_first", 1, "unexpected Components bytes at code+0xec", case_compinst_wrong_first },
    { "compinst_wrong_last", 1, "unexpected Components bytes at code+0x709c", case_compinst_wrong_last },
    { "compinst_wrong_result", 1, "result is not the expected bytes", case_compinst_wrong_result },
    { "compmoved_patch_ok", 0, NULL, case_compmoved_patch_ok },
    { "compmoved_real_ok", 0, NULL, case_compmoved_real_ok },
    { "compinst_twice", 0, NULL, case_compinst_twice },
    { "compinst_patch_ok", 0, NULL, case_compinst_patch_ok },
    { "complist_wrong_hash", 1, "refusing the component connection list patch", case_complist_wrong_hash },
    { "complist_wrong_context", 1, "unexpected Components bytes at code+0x232c", case_complist_wrong_context },
    { "complist_wrong_first", 1, "unexpected Components bytes at code+0x2338", case_complist_wrong_first },
    { "complist_wrong_last", 1, "unexpected Components bytes at code+0x2358", case_complist_wrong_last },
    { "complist_wrong_result", 1, "not the expected bytes", case_complist_wrong_result },
    { "complist_twice", 0, NULL, case_complist_twice },
    { "complist_patch_ok", 0, NULL, case_complist_patch_ok },
    { "complist_real_ok", 0, NULL, case_complist_real_ok },
    { "sndshared_wrong_hash", 1, "refusing the shared sound output patch", case_sndshared_wrong_hash },
    { "sndshared_wrong_rsrc_hash", 1, "resource fork is not the known input", case_sndshared_wrong_rsrc_hash },
    { "sndshared_wrong_result", 1, "not the expected bytes", case_sndshared_wrong_result },
    { "sndshared_wrong_rsrc_result", 1, "not the expected bytes", case_sndshared_wrong_rsrc_result },
    { "sndshared_wrong_word", 1, "unexpected SoundBundle bytes at code+0xc214", case_sndshared_wrong_word },
    { "sndshared_wrong_mixer", 1, "unexpected SoundBundle mixer bytes at 0x2460", case_sndshared_wrong_mixer },
    { "sndshared_export_moved", 1, "is not the known routine", case_sndshared_export_moved },
    { "sndshared_has_term", 1, "already has a termination routine", case_sndshared_has_term },
    { "sndshared_wrong_first_site", 1, "unexpected SoundBundle bytes at code+0x365c", case_sndshared_wrong_first_site },
    { "sndshared_wrong_last_site", 1, "unexpected SoundBundle bytes at code+0xb7d4", case_sndshared_wrong_last_site },
    { "sndshared_wrong_room", 1, "unexpected SoundBundle bytes at code+0xc414", case_sndshared_wrong_room },
    { "sndshared_half", 1, "SoundBundle is not the known input", case_sndshared_half },
    { "sndshared_twice", 0, NULL, case_sndshared_twice },
    { "sndshared_patch_ok", 0, NULL, case_sndshared_patch_ok },
    { "sndshared_routine", 0, NULL, case_sndshared_routine },
    { "sndshared_callback", 0, NULL, case_sndshared_callback },
    { "sndshared_real_ok", 0, NULL, case_sndshared_real_ok },
    { "rsrcmap_patch_ok", 0, NULL, case_rsrcmap_patch_ok },
    { "rsrcmap_twice", 1, "not the known input", case_rsrcmap_twice },
    { "rsrcmap_wrong_hash", 1, "not the known input", case_rsrcmap_wrong_hash },
    { "rsrcmap_wrong_result", 1, "not the expected bytes", case_rsrcmap_wrong_result },
    { "rsrcmap_wrong_changed", 1, "unexpected Resources bytes", case_rsrcmap_wrong_changed },
    { "rsrcmap_wrong_attrs", 1, "unexpected Resources bytes", case_rsrcmap_wrong_attrs },
    { "rsrcmap_wrong_info", 1, "unexpected Resources bytes", case_rsrcmap_wrong_info },
    { "rsrcmap_wrong_add", 1, "unexpected Resources bytes", case_rsrcmap_wrong_add },
    { "rsrcmap_wrong_remove", 1, "unexpected Resources bytes", case_rsrcmap_wrong_remove },
    { "rsrcmap_wrong_setattr", 1, "unexpected Resources bytes", case_rsrcmap_wrong_setattr },
    { "rsrcmap_wrong_updated", 1, "unexpected Resources bytes", case_rsrcmap_wrong_updated },
    { "rsrcmap_wrong_newfile", 1, "unexpected Resources bytes", case_rsrcmap_wrong_newfile },
    { "rsrcmap_wrong_close", 1, "unexpected Resources bytes", case_rsrcmap_wrong_close },
    { "rsrcmap_wrong_term", 1, "unexpected Resources bytes", case_rsrcmap_wrong_term },
    { "rsrcmap_rules", 0, NULL, case_rsrcmap_rules },
    { "rsrcmap_real_ok", 0, NULL, case_rsrcmap_real_ok },
    { "growfork_ok", 0, NULL, case_growfork_ok },
    { "growfork_no_room", 1, "no room on the disk", case_growfork_no_room },
    { "growfork_no_extent", 1, "no free extent", case_growfork_no_extent },
    { "growfork_bad_layout", 1, "unexpected file layout", case_growfork_bad_layout },
    { "rsrcren_patch_ok", 0, NULL, case_rsrcren_patch_ok },
    { "rsrcren_twice", 1, "not the known input", case_rsrcren_twice },
    { "rsrcren_wrong_hash", 1, "not the known input", case_rsrcren_wrong_hash },
    { "rsrcren_wrong_result", 1, "not the expected bytes", case_rsrcren_wrong_result },
    { "rsrcren_wrong_size", 1, "unexpected Resources bytes", case_rsrcren_wrong_size },
    { "rsrcren_wrong_dispose", 1, "unexpected Resources bytes", case_rsrcren_wrong_dispose },
    { "rsrcren_wrong_init", 1, "unexpected Resources bytes", case_rsrcren_wrong_init },
    { "rsrcren_wrong_setinfo", 1, "unexpected Resources bytes", case_rsrcren_wrong_setinfo },
    { "rsrcren_wrong_move", 1, "unexpected Resources bytes", case_rsrcren_wrong_move },
    { "rsrcren_wrong_err", 1, "unexpected Resources bytes", case_rsrcren_wrong_err },
    { "rsrcren_wrong_first", 1, "unexpected Resources bytes", case_rsrcren_wrong_first },
    { "rsrcren_wrong_last", 1, "unexpected Resources bytes", case_rsrcren_wrong_last },
    { "rsrcren_rules", 0, NULL, case_rsrcren_rules },
    { "rsrcren_real_ok", 0, NULL, case_rsrcren_real_ok },
    { "treelinks_patch_ok", 0, NULL, case_treelinks_patch_ok },
    { "treelinks_tree", 0, NULL, case_treelinks_tree },
    { "treelinks_twice", 1, "not the known input", case_treelinks_twice },
    { "treelinks_wrong_hash", 1, "not the known input", case_treelinks_wrong_hash },
    { "treelinks_wrong_result", 1, "not the expected bytes", case_treelinks_wrong_result },
    { "treelinks_wrong_first", 1, "unexpected CoreResources bytes", case_treelinks_wrong_first },
    { "treelinks_wrong_last", 1, "unexpected CoreResources bytes", case_treelinks_wrong_last },
    { "hfsum_patch_ok", 0, NULL, case_hfsum_patch_ok },
    { "hfsum_twice", 1, "not the known input", case_hfsum_twice },
    { "hfsum_wrong_hash", 1, "not the known input", case_hfsum_wrong_hash },
    { "hfsum_wrong_result", 1, "not the expected bytes", case_hfsum_wrong_result },
    { "hfsum_wrong_busy", 1, "unexpected HFSFileSystem bytes", case_hfsum_wrong_busy },
    { "hfsum_wrong_proc", 1, "unexpected HFSFileSystem bytes", case_hfsum_wrong_proc },
    { "hfsum_wrong_async", 1, "unexpected HFSFileSystem bytes", case_hfsum_wrong_async },
    { "hfsum_rules", 0, NULL, case_hfsum_rules },
    { "hfsum_real_ok", 0, NULL, case_hfsum_real_ok },
    { "hfsgd_patch_ok", 0, NULL, case_hfsgd_patch_ok },
    { "hfsgd_marked_ok", 0, NULL, case_hfsgd_marked_ok },
    { "hfsgd_twice", 1, "not the known input", case_hfsgd_twice },
    { "hfsgd_wrong_hash", 1, "not the known input", case_hfsgd_wrong_hash },
    { "hfsgd_wrong_result", 1, "not the expected bytes", case_hfsgd_wrong_result },
    { "hfsgd_wrong_ask", 1, "unexpected HFSFileSystem bytes", case_hfsgd_wrong_ask },
    { "hfsgd_wrong_exit", 1, "unexpected HFSFileSystem bytes", case_hfsgd_wrong_exit },
    { "hfsgd_wrong_proc", 1, "unexpected HFSFileSystem bytes", case_hfsgd_wrong_proc },
    { "hfsgd_rules", 0, NULL, case_hfsgd_rules },
    { "hfsgd_marked_rules", 0, NULL, case_hfsgd_marked_rules },
    { "hfsgd_real_ok", 0, NULL, case_hfsgd_real_ok },
    { "fsrr_wrong_hash", 0, NULL, case_fsrr_wrong_hash },
    { "fsrr_wrong_bytes", 0, NULL, case_fsrr_wrong_bytes },
    { "fsrr_real_ok", 0, NULL, case_fsrr_real },
    { "hfsgc_wrong_hash", 0, NULL, case_hfsgc_wrong_hash },
    { "hfsgc_wrong_bytes", 0, NULL, case_hfsgc_wrong_bytes },
    { "hfsgc_stream", 0, NULL, case_hfsgc_stream },
    { "hfsgc_mapped", 0, NULL, case_hfsgc_mapped },
    { "hfsgc_marked", 0, NULL, case_hfsgc_marked },
    { "indev_wrong_hash", 1, "not the known input", case_indev_wrong_hash },
    { "indev_wrong_size", 1, "unexpected InputDevicesServer bytes", case_indev_wrong_size },
    { "indev_wrong_keep", 1, "unexpected InputDevicesServer bytes", case_indev_wrong_keep },
    { "indev_wrong_find", 1, "unexpected InputDevicesServer bytes", case_indev_wrong_find },
    { "indev_wrong_none", 1, "unexpected InputDevicesServer bytes", case_indev_wrong_none },
    { "indev_wrong_gone", 1, "unexpected InputDevicesServer bytes", case_indev_wrong_gone },
    { "indev_wrong_call", 1, "unexpected InputDevicesServer bytes", case_indev_wrong_call },
    { "indev_code", 0, NULL, case_indev_code },
    { "indev_real_ok", 0, NULL, case_indev_real_ok },
    { "indev_wrong_after", 1, "unexpected InputDevicesServer bytes", case_indev_wrong_after },
    { "indev_return_real", 0, NULL, case_indev_return_real },
    { "indev_real_twice", 1, "not the known input", case_indev_real_twice },
    { "sndrate_wrong_hash", 1, "SoundBundle is not the known input", case_sndrate_wrong_hash },
    { "sndrate_wrong_rsrc_hash", 1, "SoundBundle is not the known input", case_sndrate_wrong_rsrc_hash },
    { "sndrate_wrong_result", 1, "not the expected bytes", case_sndrate_wrong_result },
    { "sndrate_wrong_rsrc_result", 1, "not the expected bytes", case_sndrate_wrong_rsrc_result },
    { "sndrate_wrong_site", 1, "unexpected SoundBundle layout", case_sndrate_wrong_site },
    { "sndrate_wrong_glue", 1, "unexpected SoundBundle layout", case_sndrate_wrong_glue },
    { "sndrate_wrong_open", 1, "unexpected SoundBundle OpenOutputDevice", case_sndrate_wrong_open },
    { "sndrate_route", 0, NULL, case_sndrate_route },
    { "sndrate_wrong_default", 1, "unexpected SoundBundle layout", case_sndrate_wrong_default },
    { "sndrate_wrong_cfrg", 1, "cfrg resource is not the known one", case_sndrate_wrong_cfrg },
    { "sndrate_twice", 0, NULL, case_sndrate_twice },
    { "sndrate_patch_ok", 0, NULL, case_sndrate_patch_ok },
    { "sndrate_real_ok", 0, NULL, case_sndrate_real_ok },
    { "qd1632_wrong_hash", 1, "refusing the 16 to 32 left-out dots patch", case_qd1632_wrong_hash },
    { "qd1632_wrong_word", 1, "unexpected Quickdraw bytes at code+0x56630", case_qd1632_wrong_word },
    { "qd1632_wrong_result", 1, "not the expected bytes", case_qd1632_wrong_result },
    { "qd1632_twice", 1, "refusing the 16 to 32 left-out dots patch", case_qd1632_twice },
    { "qd1632_patch_ok", 0, NULL, case_qd1632_patch_ok },
    { "qd1632_real_ok", 0, NULL, case_qd1632_real_ok },
    { "gxclip_wrong_hash", 1, "refusing the window clip patch", case_gxclip_wrong_hash },
    { "gxclip_wrong_word", 1, "unexpected GXCoreGraphics bytes at code+0xbc460", case_gxclip_wrong_word },
    { "gxclip_wrong_result", 1, "not the expected bytes", case_gxclip_wrong_result },
    { "gxclip_patch_ok", 0, NULL, case_gxclip_patch_ok },
    { "gxclip_cave", 0, NULL, case_gxclip_cave },
    { "gxclip_real_ok", 0, NULL, case_gxclip_real_ok },
    { "gxdepth_wrong_hash", 1, "refusing the GX entry depth patch", case_gxdepth_wrong_hash },
    { "gxdepth_wrong_first", 1, "unexpected GXCoreGraphics bytes at code+0x3f6d8", case_gxdepth_wrong_first },
    { "gxdepth_wrong_last", 1, "unexpected GXCoreGraphics bytes at code+0x3f6fc", case_gxdepth_wrong_last },
    { "gxdepth_wrong_result", 1, "not the expected bytes", case_gxdepth_wrong_result },
    { "gxdepth_twice", 1, "refusing the GX entry depth patch", case_gxdepth_twice },
    { "gxdepth_patch_ok", 0, NULL, case_gxdepth_patch_ok },
    { "gxdepth_real_ok", 0, NULL, case_gxdepth_real_ok },
    { "setsyncs_wrong_hash", 1, "refusing the set-sync patch", case_setsyncs_wrong_hash },
    { "setsyncs_wrong_first", 1, "unexpected FBufATIPlugin bytes at code+0x3308", case_setsyncs_wrong_first },
    { "setsyncs_wrong_last", 1, "unexpected FBufATIPlugin bytes at code+0x3340", case_setsyncs_wrong_last },
    { "setsyncs_wrong_result", 1, "not the expected bytes", case_setsyncs_wrong_result },
    { "setsyncs_twice", 1, "refusing the set-sync patch", case_setsyncs_twice },
    { "setsyncs_patch_ok", 0, NULL, case_setsyncs_patch_ok },
    { "setsyncs_real_ok", 0, NULL, case_setsyncs_real_ok },
    { "itemtitle_wrong_hash", 1, "refusing the item title patch", case_itemtitle_wrong_hash },
    { "itemtitle_wrong_first", 1, "unexpected Menus bytes at code+0x7e8c", case_itemtitle_wrong_first },
    { "itemtitle_wrong_last", 1, "unexpected Menus bytes at code+0x135a8", case_itemtitle_wrong_last },
    { "itemtitle_short_code", 1, "(past the code section)", case_itemtitle_short_code },
    { "itemtitle_wrong_result", 1, "item title MenusBundle result is not the expected bytes", case_itemtitle_wrong_result },
    { "itemtitle_patch_ok", 0, NULL, case_itemtitle_patch_ok },
    { "itemtitle_real_ok", 0, NULL, case_itemtitle_real_ok },
    { "sharedrec_wrong_hash", 1, "refusing the FBB-22 patch", case_sharedrec_wrong_hash },
    { "sharedrec_wrong_reload", 1, "unexpected Patches bytes at code+0x7b4", case_sharedrec_wrong_reload },
    { "sharedrec_wrong_call", 1, "unexpected Patches bytes at code+0x7b8", case_sharedrec_wrong_call },
    { "sharedrec_wrong_block", 1, "unexpected Patches bytes at code+0x13b4", case_sharedrec_wrong_block },
    { "sharedrec_wrong_block_last", 1, "unexpected Patches bytes at code+0x13d4", case_sharedrec_wrong_block_last },
    { "sharedrec_wrong_result", 1, "not the expected bytes", case_sharedrec_wrong_result },
    { "sharedrec_twice", 1, "refusing the FBB-22 patch", case_sharedrec_twice },
    { "trapset_wrong_hash", 1, "refusing the FBB-14 patch", case_trapset_wrong_hash },
    { "trapset_wrong_bgt", 1, "unexpected Patches bytes at code+0x1294", case_trapset_wrong_bgt },
    { "trapset_wrong_kind", 1, "unexpected Patches bytes at code+0x133c", case_trapset_wrong_kind },
    { "trapset_wrong_kind_last", 1, "unexpected Patches bytes at code+0x1348", case_trapset_wrong_kind_last },
    { "trapset_wrong_block", 1, "unexpected Patches bytes at code+0x1394", case_trapset_wrong_block },
    { "trapset_wrong_block_last", 1, "unexpected Patches bytes at code+0x13b0", case_trapset_wrong_block_last },
    { "trapset_wrong_result", 1, "FBB-14 Patches result is not the expected bytes", case_trapset_wrong_result },
    { "trapset_patch_ok", 0, NULL, case_trapset_patch_ok },
    { "trapset_real_ok", 0, NULL, case_trapset_real_ok },
    { "sharedrec_patch_ok", 0, NULL, case_sharedrec_patch_ok },
    { "sharedrec_real_ok", 0, NULL, case_sharedrec_real_ok },
    { "hwcfg_wrong_hash", 1, "refusing the HWCfgFlags patch", case_hwcfg_wrong_hash },
    { "hwcfg_wrong_word1", 1, "unexpected LowMem bytes at code+0xb78", case_hwcfg_wrong_word1 },
    { "hwcfg_wrong_word2", 1, "unexpected LowMem bytes at code+0xb7c", case_hwcfg_wrong_word2 },
    { "hwcfg_wrong_word3", 1, "unexpected LowMem bytes at code+0xb80", case_hwcfg_wrong_word3 },
    { "hwcfg_wrong_word4", 1, "unexpected LowMem bytes at code+0xb84", case_hwcfg_wrong_word4 },
    { "hwcfg_wrong_call", 1, "unexpected LowMem bytes at code+0xb88", case_hwcfg_wrong_call },
    { "hwcfg_wrong_result", 1, "HWCfgFlags LowMem result is not the expected bytes", case_hwcfg_wrong_result },
    { "hwcfg_patch_ok", 0, NULL, case_hwcfg_patch_ok },
    { "hwcfg_real_ok", 0, NULL, case_hwcfg_real_ok },
    { "aesign_wrong_hash", 1, "refusing the FBB-21 patch", case_aesign_wrong_hash },
    { "aesign_wrong_word1", 1, "unexpected AppleEventsLib bytes at code+0x1538", case_aesign_wrong_word1 },
    { "aesign_wrong_word2", 1, "unexpected AppleEventsLib bytes at code+0x5b18", case_aesign_wrong_word2 },
    { "aesign_wrong_result", 1, "FBB-21 AppleEventsLib result is not the expected bytes", case_aesign_wrong_result },
    { "aesign_patch_ok", 0, NULL, case_aesign_patch_ok },
    { "aesign_real_ok", 0, NULL, case_aesign_real_ok },
    { "spell_wrong_length", 1, "Emulator is not the expected fork", case_spell_wrong_length },
    { "spell_wrong_hash", 1, "Emulator is not the known input", case_spell_wrong_hash },
    { "spell_wrong_header", 1, "unexpected Emulator layout", case_spell_wrong_header },
    { "spell_wrong_data_off", 1, "unexpected Emulator layout", case_spell_wrong_data_off },
    { "spell_wrong_first", 1, "unexpected Emulator bytes at code+0xe30", case_spell_wrong_first },
    { "spell_wrong_error_path", 1, "unexpected Emulator bytes at code+0xf68", case_spell_wrong_error_path },
    { "spell_wrong_site", 1, "unexpected Emulator bytes at code+0x116c", case_spell_wrong_site },
    { "spell_wrong_result", 1, "trap-spelling Emulator result is not the expected bytes", case_spell_wrong_result },
    { "spell_patch_ok", 0, NULL, case_spell_patch_ok },
    { "spell_real_ok", 0, NULL, case_spell_real_ok },
    { "aenull_wrong_hash", 1, "refusing the F-40 patch", case_aenull_wrong_hash },
    { "aenull_wrong_first", 1, "unexpected AppleEventsLib bytes at code+0x4ee8", case_aenull_wrong_first },
    { "aenull_wrong_last", 1, "unexpected AppleEventsLib bytes at code+0x4f64", case_aenull_wrong_last },
    { "aenull_wrong_result", 1, "F-40 AppleEventsLib result is not the expected bytes", case_aenull_wrong_result },
    { "aenull_patch_ok", 0, NULL, case_aenull_patch_ok },
    { "aenull_real_ok", 0, NULL, case_aenull_real_ok },
    { "ctb_image_wrong_hash", 1, "not the known D11E4 original; refusing the FBB-15 patch", case_ctb_image_wrong_hash },
    { "ctb_image_short", 1, "glue image is shorter than 512 B", case_ctb_image_short },
    { "ctb_image_wrong_result", 1, "FBB-15 CommToolbox glue image is not the expected bytes", case_ctb_image_wrong_result },
    { "ctb_image_ok", 0, NULL, case_ctb_image_ok },
    { "ctb_pef_wrong_hash", 1, "CommToolbox is not the known D11E4 original; refusing the FBB-15 patch", case_ctb_pef_wrong_hash },
    { "ctb_pef_not_pidata", 1, "section 1 is not a 0x200 B pattern-initialized data section", case_ctb_pef_not_pidata },
    { "ctb_pef_wrong_image", 1, "glue image is not the known D11E4 original", case_ctb_pef_wrong_image },
    { "ctb_pef_ok", 0, NULL, case_ctb_pef_ok },
    { "interfacelib_wrong_hash", 1, "InterfaceLib is not the known D11E4 original", case_interfacelib_wrong_hash },
    { "interfacelib_wrong_bytes", 1, "unexpected InterfaceLib imports/exports", case_interfacelib_wrong_bytes },
    { "interfacelib_too_big", 1, "InterfaceLib grows to", case_interfacelib_too_big },
    { "interfacelib_patch_ok", 0, NULL, case_interfacelib_patch_ok },
    { "draglib_wrong_hash", 1, "DragLib is not the known D11E4 original", case_draglib_wrong_hash },
    { "draglib_wrong_bytes", 1, "unexpected DragLib imports/exports", case_draglib_wrong_bytes },
    { "draglib_too_big", 1, "DragLib grows to", case_draglib_too_big },
    { "draglib_patch_ok", 0, NULL, case_draglib_patch_ok },
    { "sysmenu_wrong_hash", 1, "System is not the known D11E4 original", case_sysmenu_wrong_hash },
    { "sysmenu_has_menu", 1, "System already has MENU resources", case_sysmenu_has_menu },
    { "sysmenu_too_big", 1, "more bytes than the System fork's logical length", case_sysmenu_too_big },
    { "sysmenu_ok", 0, NULL, case_sysmenu_ok },
    { "sfoutput_wrong_hash", 1, "refusing the sound output setting patch", case_sfoutput_wrong_hash },
    { "sfoutput_wrong_first", 1, "unexpected SoundFamily bytes at code+0x1888", case_sfoutput_wrong_first },
    { "sfoutput_wrong_last", 1, "unexpected SoundFamily bytes at code+0x18a4", case_sfoutput_wrong_last },
    { "sfoutput_wrong_result", 1, "not the expected bytes", case_sfoutput_wrong_result },
    { "sfoutput_twice", 1, "refusing the sound output setting patch", case_sfoutput_twice },
    { "sfoutput_patch_ok", 0, NULL, case_sfoutput_patch_ok },
    { "sfoutput_real_ok", 0, NULL, case_sfoutput_real_ok },
    { "sbvolume_wrong_hash", 1, "refusing the sound volume patch", case_sbvolume_wrong_hash },
    { "sbvolume_wrong_shape", 1, "not two known fragments", case_sbvolume_wrong_shape },
    { "sbvolume_real_ok", 0, NULL, case_sbvolume_real_ok },
    { "sbvolume_wrong_word", 1, "unexpected SoundBundle bytes at code+0xe73c", case_sbvolume_wrong_word },
    { "sbvolume_wrong_cfrg", 1, "cfrg resource is not the known one", case_sbvolume_wrong_cfrg },
    { "sbvolume_wrong_result", 1, "not the expected bytes", case_sbvolume_wrong_result },
    { "sbvolume_twice", 1, "refusing the sound volume patch", case_sbvolume_twice },
    { "powerinst_ok", 0, NULL, case_powerinst_ok },
    { "powerinst_twice", 1, "PowerServer is not the D11E4 original", case_powerinst_twice },
    { "powerinst_no_dir", 1, "--system-files DIR is required", case_powerinst_no_dir },
    { "powerinst_wrong_pef", 1, "does not match its pinned hash", case_powerinst_wrong_pef },
    { "panelinst_ok", 0, NULL, case_panelinst_ok },
    { "panelinst_twice", 1, "is already on the disk", case_panelinst_twice },
    { "panelinst_wrong_pef", 1, "does not match its pinned hash", case_panelinst_wrong_pef },
    { "energyinst_ok", 0, NULL, case_energyinst_ok },
    { "energyinst_twice", 1, "is already on the disk", case_energyinst_twice },
    { "energyinst_wrong_pef", 1, "does not match its pinned hash", case_energyinst_wrong_pef },
    { "plinst_ok", 0, NULL, case_plinst_ok },
    { "plinst_twice", 1, "\"File Sharing\" is already on the disk", case_plinst_twice },
    { "plinst_wrong_pef", 1, "does not match its pinned hash", case_plinst_wrong_pef },
    { "plinst_clash", 1, "\"Text\" is already on the disk", case_plinst_clash },
    { "plinst_no_room", 1, "no room for the placeholder panels", case_plinst_no_room },
    { "smallinst_ok", 0, NULL, case_smallinst_ok },
    { "oldpanel_ok", 0, NULL, case_oldpanel_ok },
    { "oldpanel_twice", 0, NULL, case_oldpanel_twice },
    { "oldpanel_changed", 0, NULL, case_oldpanel_changed },
    { "oldpanel_no_ours", 1, "refusing to remove Apple's Monitors panel", case_oldpanel_no_ours },
    { "smallinst_twice", 1, "\"Extensions Manager\" is already on the disk", case_smallinst_twice },
    { "smallinst_wrong_pef", 1, "does not match its pinned hash", case_smallinst_wrong_pef },
    { "smallinst_no_room", 1, "no room for the control panels", case_smallinst_no_room },
    { "amalias_ok", 0, NULL, case_amalias_ok },
    { "amalias_again", 0, NULL, case_amalias_again },
    { "amalias_user_folder", 0, NULL, case_amalias_user_folder },
    { "amalias_no_room", 1, "no room for the \"Control Panels\" alias", case_amalias_no_room },
    { "amalias_no_panels", 1, "no \"Control Panels\" folder", case_amalias_no_panels },
    { "shutinst_ok", 0, NULL, case_shutinst_ok },
    { "usbinst_ok", 0, NULL, case_usbinst_ok },
    { "usbinst_twice", 1, "refusing to install the USB family again", case_usbinst_twice },
    { "usbinst_wrong_pef", 1, "does not match its pinned hash", case_usbinst_wrong_pef },
    { "usbinst_no_dir", 1, "--system-files DIR is required", case_usbinst_no_dir },
    { "startinst_ok", 0, NULL, case_startinst_ok },
    { "startinst_twice", 1, "is not the D11E4 original", case_startinst_twice },
    { "startinst_wrong_pef", 1, "does not match its pinned hash", case_startinst_wrong_pef },
    { "warninst_ok", 0, NULL, case_warninst_ok },
    { "warninst_twice", 1, "is already on the disk", case_warninst_twice },
    { "warninst_wrong_pef", 1, "does not match its pinned hash", case_warninst_wrong_pef },
    { "navdocs_real_ok", 0, NULL, case_navdocs_real_ok },
    { "navdocs_unpatched", 1, "is not the build with", case_navdocs_unpatched },
    { "navdocs_twice", 1, "is not the build with", case_navdocs_twice },
    { "navdocs_paths", 0, NULL, case_navdocs_paths },
    { "nvreply_real_ok", 0, NULL, case_nvreply_real_ok },
    { "nvreply_twice", 1, "is not the known D11E4 original", case_nvreply_twice },
    { "sleepinst_ok", 0, NULL, case_sleepinst_ok },
    { "sleepinst_twice", 1, "the sleep helper is already on the disk", case_sleepinst_twice },
    { "sleepinst_wrong_pef", 1, "does not match its pinned hash", case_sleepinst_wrong_pef },
    { "sleepfnd_no_helper", 1, "the sleep helper is not on the disk", case_sleepfnd_no_helper },
    { "sleepfnd_real_ok", 0, NULL, case_sleepfnd_real_ok },
    { "sleepfnd_wrong_hash", 1, "refusing the sleep patch", case_sleepfnd_wrong_hash },
    { "sleepfnd_wrong_word", 1, "unexpected Finder bytes at code+0x184638", case_sleepfnd_wrong_word },
    { "sleepfnd_wrong_result", 1, "not the expected bytes", case_sleepfnd_wrong_result },
    { "sleepfnd_twice", 1, "refusing the sleep patch", case_sleepfnd_twice },
    { "fres_real_ok", 0, NULL, case_fres_real_ok },
    { "fres_wrong_hash", 1, "refusing the Resolve patch", case_fres_wrong_hash },
    { "fres_wrong_word", 1, "unexpected Finder bytes at code+0x10e38", case_fres_wrong_word },
    { "fres_wrong_callee", 1, "unexpected Finder bytes at code+0x3fdcc", case_fres_wrong_callee },
    { "fres_wrong_result", 1, "not the expected bytes", case_fres_wrong_result },
    { "fres_twice", 1, "refusing the Resolve patch", case_fres_twice },
    { "fsub_real_ok", 0, NULL, case_fsub_real_ok },
    { "fsub_open_flow", 0, NULL, case_fsub_open_flow },
    { "fsub_wrong_hash", 1, "refusing the folder alias submenu patch", case_fsub_wrong_hash },
    { "fsub_wrong_word", 1, "unexpected Finder bytes at code+0x14c2dc", case_fsub_wrong_word },
    { "fsub_wrong_callee", 1, "unexpected Finder bytes at code+0x176660", case_fsub_wrong_callee },
    { "fsub_wrong_result", 1, "not the expected bytes", case_fsub_wrong_result },
    { "fsub_twice", 1, "refusing the folder alias submenu patch", case_fsub_twice },
    { "tharrow_wrong_hash", 1, "is not the known input; refusing the scroll arrow patch", case_tharrow_wrong_hash },
    { "tharrow_wrong_layo", 1, "layo 0x101 is not the expected bytes", case_tharrow_wrong_layo },
    { "tharrow_wrong_result", 1, "scroll arrow result is not the expected bytes", case_tharrow_wrong_result },
    { "tharrow_compressed", 1, "theme resource is compressed", case_tharrow_compressed },
    { "tharrow_id_clash", 1, "already has a 'pxm#' with the id of a scroll arrow", case_tharrow_id_clash },
    { "tharrow_tail_data", 1, "has data after its resource map", case_tharrow_tail_data },
    { "tharrow_has_arrow", 1, "already has an element for the scroll arrows", case_tharrow_has_arrow },
    { "tharrow_no_clut", 1, "no entry for the colour table of the scroll arrows", case_tharrow_no_clut },
    { "tharrow_tdat_clash", 1, "already has an entry for a scroll arrow picture", case_tharrow_tdat_clash },
    { "tharrow_no_tdat", 1, "theme has no 'tdat' 1", case_tharrow_no_tdat },
    { "tharrow_no_room", 1, "bytes more than the fork has room for", case_tharrow_no_room },
    { "tharrow_twice", 1, "already has a 'pxm#' with the id of a scroll arrow", case_tharrow_twice },
    { "tharrow_patch_ok", 0, NULL, case_tharrow_patch_ok },
    { "tharrow_exact_length", 0, NULL, case_tharrow_exact_length },
    { "tharrow_exact_no_room", 1, "bytes more than the fork has room for", case_tharrow_exact_no_room },
    { "tharrow_real_ok", 0, NULL, case_tharrow_real_ok },
    { "tharrow_v1_unregistered", 0, NULL, case_tharrow_v1_unregistered },
    { "apmenu_ok", 0, NULL, case_apmenu_ok },
    { "apmenu_wrong_hash", 1, "refusing the Apple menu document patch", case_apmenu_wrong_hash },
    { "apmenu_wrong_context", 1, "unexpected Finder bytes at code+0x14c4e4", case_apmenu_wrong_context },
    { "apmenu_wrong_site", 1, "unexpected Finder bytes at code+0x14c4c0", case_apmenu_wrong_site },
    { "diskrest_ok", 0, NULL, case_diskrest_ok },
    { "diskrest_twice", 0, NULL, case_diskrest_twice },
    { "diskrest_golden_ok", 0, NULL, case_diskrest_golden_ok },
    { "diskrest_no_power", 1, "power_family_install goes first", case_diskrest_no_power },
    { "diskrest_unknown", 1, "BSSCSIDisk is not the D11E4 plug-in", case_diskrest_unknown },
    { "diskrest_wrong_pef", 1, "does not match its pinned hash", case_diskrest_wrong_pef },
    { "diskrest_no_dir", 1, "--system-files DIR is required", case_diskrest_no_dir },
    { "diskrest_part", 1, "only part of the disk rest plug-in", case_diskrest_part },
    { "diskrest_no_room", 1, "no room on the disk", case_diskrest_no_room },
    { "shutinst_twice", 1, "is already on the disk", case_shutinst_twice },
    { "shutinst_wrong_pef", 1, "does not match its pinned hash", case_shutinst_wrong_pef },
    { "shutfnd_no_helper", 1, "the shut down helper is not on the disk", case_shutfnd_no_helper },
    { "shutfnd_real_ok", 0, NULL, case_shutfnd_real_ok },
    { "shutfnd_wrong_hash", 1, "refusing the shut down patch", case_shutfnd_wrong_hash },
    { "shutfnd_wrong_call", 1, "unexpected Finder bytes at code+0x32680", case_shutfnd_wrong_call },
    { "shutfnd_wrong_result", 1, "not the expected bytes", case_shutfnd_wrong_result },
    { "shutfnd_twice", 1, "refusing the shut down patch", case_shutfnd_twice },
    { "soundinst_unpatched", 1, "cannot take the sound volume patch", case_soundinst_unpatched },
    { "sbinput_wrong_hash", 1, "SoundBundle is not the known input", case_sbinput_wrong_hash },
    { "sbinput_wrong_shell", 1, "unexpected SoundBundle bytes", case_sbinput_wrong_shell },
    { "sbinput_twice", 1, "SoundBundle is not the known input", case_sbinput_twice },
    { "sbinput_real_ok", 0, NULL, case_sbinput_real_ok },
    { "sfoutput_without_soundfpi", 1, "the three sound operations go together", case_sfoutput_without_soundfpi },
    { "sbvolume_without_soundfpi", 1, "the three sound operations go together", case_sbvolume_without_soundfpi },
    { "onefinder_wrong_hash", 1, "refusing the one-Finder patch", case_onefinder_wrong_hash },
    { "onefinder_wrong_word", 1, "unexpected SystemProcess layout", case_onefinder_wrong_word },
    { "onefinder_twice", 1, "refusing the one-Finder patch", case_onefinder_twice },
    { "onefinder_real_ok", 0, NULL, case_onefinder_real_ok },
    { "qtl_build_ok", 0, NULL, case_qtl_build_ok },
    { "qtl_built_twice", 1, "is already exported", case_qtl_built_twice },
    { "qtl_wrong_layout", 1, "unexpected layout of the fragments", case_qtl_wrong_layout },
    { "qtl_no_import", 1, "NotImported is not imported exactly once", case_qtl_no_import },
    { "qtl_not_relayable", 1, "re-laying the container unchanged does not reproduce it", case_qtl_not_relayable },
    { "qtl_read_raw_ok", 0, NULL, case_qtl_read_raw_ok },
    { "qtl_read_appledouble_ok", 0, NULL, case_qtl_read_appledouble_ok },
    { "qtl_no_rsrc", 1, "cannot read the QuickTime library's resource fork", case_qtl_no_rsrc },
    { "qtl_bad_appledouble", 1, "not an AppleDouble file with a resource fork", case_qtl_bad_appledouble },
    { "qtl_wrong_data", 1, "is not D11E4's QuickTimeLib data fork", case_qtl_wrong_data },
    { "qtl_wrong_rsrc", 1, "does not hold D11E4's QuickTimeLib resource fork", case_qtl_wrong_rsrc },
    { "qtl_no_file", 1, "cannot read the QuickTime library:", case_qtl_no_file },
    { "qtl_no_option", 1, "the QuickTime library is needed: --quicktime-library", case_qtl_no_option },
    { "qtl_install_ok", 0, NULL, case_qtl_install_ok },
    { "qtl_install_neighbour_ok", 0, NULL, case_qtl_install_neighbour_ok },
    { "qtl_install_no_extent", 1, "no free extent to enlarge the fork", case_qtl_install_no_extent },
    { "qtl_install_no_room", 1, "no room on the disk to enlarge the fork", case_qtl_install_no_room },
    { "qtl_wrong_placeholder", 1, "is not D11E4's placeholder", case_qtl_wrong_placeholder },
    { "qtl_wrong_placeholder_rsrc", 1, "is not D11E4's placeholder", case_qtl_wrong_placeholder_rsrc },
#ifdef GOLDENPATCH_TEST_QUICKTIME_LIB
    { "qtl_real_ok", 0, NULL, case_qtl_real_ok },
    { "qtl_real_twice", 1, "is not D11E4's placeholder", case_qtl_real_twice },
#endif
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
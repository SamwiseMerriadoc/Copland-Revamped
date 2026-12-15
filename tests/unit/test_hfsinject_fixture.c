/*
 * test_hfsinject_fixture.c — CTest port of the hfs_inject_pef.py half of
 * tests/unit/test_binary_tools_fixture.py (ADR-0009 Phase 3, Claude ruling Q3 2026-12-13:
 * "Port the injector after the patcher gate passes" — the goldenpatch SHA-256 gate passed
 * 2026-12-14, build/logs/goldenpatch_gate_20261214.log).
 *
 * Builds the same synthetic 64 KiB classic-HFS APM image as the Python fixture
 * (build_synthetic_hfs_image: one catalog file "PageAllocator", data fork in allocation
 * blocks 2..3 (4096 B capacity), resource fork in block 4, drCTFlSize left 0, single leaf
 * record, no folder records) and runs the C99 hfsinject against it:
 *   A. Rule 15: refuses --out == src without --in-place          (Python fixture case 1)
 *   B. refuses in-place write with neither --out nor --in-place  (extra)
 *   C. refuses a non-PEF replacement (missing Joy!peff magic)    (extra)
 *   D. refuses a PEF larger than the allocated data-fork capacity (extra)
 *   E. non-destructive injection: dlen 112 -> 256, src untouched, injected bytes land in
 *      the data fork zero-padded to capacity, cfrg resource fork byte-identical, catalog
 *      dlen field updated                                          (Python fixture case 2)
 *   F. --in-place write replaces the fork in the source file      (extra)
 *   G. unknown target name dies "not found in HFS catalog"        (extra)
 * The elf2pef half of the Python fixture (CFM export-hash word, B2S_Drivers.pef container)
 * stays with the Python test until that file is retired; test_elf2pef_synthetic covers the
 * elf2pef tool itself (11 cases from test_elf2pef_cfm_abi.py).
 *
 * usage: test_hfsinject_fixture <path to hfsinject> <scratch directory>
 */
#include "coplandhost/buf.h"
#include "coplandhost/sha256.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *g_tool, *g_dir;
static int failures;
static const char *g_case = "";

#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d (%s): %s\n", __FILE__, __LINE__, g_case, #cond);             \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)

enum { AL_BLK = 2048, HFS_LBA = 4, AL_BL_ST = 4, IMG = 65536 };
enum { AB_BASE = HFS_LBA * 512 + AL_BL_ST * 512 }; /* 4096 */
enum { DATA_OFF = AB_BASE + 2 * AL_BLK };          /* 8192: data fork start */
enum { RSRC_OFF = AB_BASE + 4 * AL_BLK };          /* 12288: resource fork start */
enum { DLEN_FIELD = AB_BASE + 512 + 14 + 20 + 26 }; /* 4668: catalog dlen of the record */

static char *path(const char *name)
{
    return ch_path_join(g_dir, name);
}

/* Build the Python fixture's synthetic image exactly (test_binary_tools_fixture.py
 * build_synthetic_hfs_image, lines 24-82). */
static void build_image(uint8_t *img, const uint8_t *pef, size_t pef_len, const uint8_t *rsrc, size_t rsrc_len)
{
    memset(img, 0, IMG);
    ch_wr16(img, 0x4552); /* "ER" */
    ch_wr16(img + 2, 512);
    ch_wr32(img + 4, IMG / 512);
    ch_wr16(img + 512, 0x504D); /* "PM" */
    ch_wr32(img + 512 + 4, 1);
    ch_wr32(img + 512 + 8, HFS_LBA);
    ch_wr32(img + 512 + 12, IMG / 512 - HFS_LBA);
    memcpy(img + 512 + 48, "Apple_HFS", 9);
    size_t hfs_base = HFS_LBA * 512, mdb = hfs_base + 1024;
    img[mdb] = 'B';
    img[mdb + 1] = 'D';
    ch_wr32(img + mdb + 20, AL_BLK); /* drAlBlkSiz */
    ch_wr16(img + mdb + 28, AL_BL_ST); /* drAlBlSt */
    ch_wr16(img + mdb + 150, 0); /* drCTExtRec[0] = (start 0, count 1) */
    ch_wr16(img + mdb + 152, 1);
    uint8_t *n0 = img + hfs_base + AL_BL_ST * 512, *n1 = n0 + 512;
    n0[8] = 0x01; /* header node */
    ch_wr16(n0 + 10, 3);
    ch_wr32(n0 + 24, 1); /* bthFNode = node 1 */
    ch_wr16(n0 + 32, 512);
    n1[8] = 0xFF; /* leaf node */
    ch_wr16(n1 + 10, 1);
    ch_wr16(n1 + 512 - 2, 14); /* record 0 at offset 14 */
    /* key: parent CNID 29, name "PageAllocator" (13 bytes, klen = 6 + 13 = 19) */
    uint8_t *rec = n1 + 14;
    rec[0] = 19;
    ch_wr32(rec + 2, 29);
    rec[6] = 13;
    memcpy(rec + 7, "PageAllocator", 13);
    uint8_t *dr = rec + 20; /* data record: doff = 1 + 19 rounded up to even = 20 */
    dr[0] = 2;              /* file record */
    ch_wr32(dr + 26, (uint32_t)pef_len); /* dLgCatDataLgLen */
    ch_wr32(dr + 30, AL_BLK);            /* dPy */
    ch_wr32(dr + 36, (uint32_t)rsrc_len); /* rLgCatDataLgLen */
    ch_wr16(dr + 74, 2);                 /* data fork: start block 2 */
    ch_wr16(dr + 76, 2);                 /* count 2 (4096 B capacity) */
    ch_wr16(dr + 86, 4);                 /* rsrc fork: start block 4 */
    ch_wr16(dr + 88, 1);                 /* count 1 */
    memcpy(img + DATA_OFF, pef, pef_len);
    memcpy(img + RSRC_OFF, rsrc, rsrc_len);
}

/* Run the tool with stdout/stderr redirected to files; returns the system() status and
 * fills out/err (truncated). Same pattern as test_elf2pef_synthetic.c. */
static int run_tool(const char *args, char *out, size_t out_sz, char *err, size_t err_sz)
{
    char *so = path("run.out"), *se = path("run.err");
    char cmd[4096];
#ifdef _WIN32
    snprintf(cmd, sizeof cmd, "\"\"%s\" %s > \"%s\" 2> \"%s\"\"", g_tool, args, so, se);
#else
    snprintf(cmd, sizeof cmd, "\"%s\" %s > \"%s\" 2> \"%s\"", g_tool, args, so, se);
#endif
    int rc = system(cmd);
    FILE *f = fopen(so, "rb");
    size_t n = f ? fread(out, 1, out_sz - 1, f) : 0;
    out[n] = '\0';
    if (f)
        fclose(f);
    f = fopen(se, "rb");
    n = f ? fread(err, 1, err_sz - 1, f) : 0;
    err[n] = '\0';
    if (f)
        fclose(f);
    free(so), free(se);
    return rc;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_hfsinject_fixture <path to hfsinject> <scratch directory>\n");
        return 2;
    }
    ch_set_progname("test_hfsinject_fixture");
    g_tool = argv[1];
    g_dir = argv[2];
    if (ch_mkdirs(g_dir) != 0)
        ch_die("cannot create %s", g_dir);

    /* Python fixture payloads: orig 112 B, replacement 256 B, cfrg marker 140 B. */
    uint8_t orig_pef[112], repl_pef[256], rsrc[140];
    memcpy(orig_pef, "Joy!peffpwpc", 12);
    memset(orig_pef + 12, 0x11, 100);
    memcpy(repl_pef, "Joy!peffpwpc", 12);
    memset(repl_pef + 12, 0x22, 244);
    for (int i = 0; i < 4; i++)
        memcpy(rsrc + 35 * i, "CFRG-RESOURCE-FORK-UNTOUCHED-MARKER", 35);

    char expected_rsrc_sha[65], expected_pef_sha[65];
    ch_sha256_hex(rsrc, sizeof rsrc, expected_rsrc_sha);
    ch_sha256_hex(repl_pef, sizeof repl_pef, expected_pef_sha);

    char *src_p = path("synthetic_hfs_src.img"), *dst_p = path("synthetic_hfs_dst.img");
    char *pef_p = path("replacement.pef"), *notpef_p = path("notpef.bin");
    char *big_p = path("big.pef"), *inplace_p = path("inplace.img");

    static uint8_t img[IMG];
    build_image(img, orig_pef, sizeof orig_pef, rsrc, sizeof rsrc);
    if (ch_write_file(src_p, img, sizeof img) != 0)
        ch_die("cannot write %s", src_p);
    if (ch_write_file(pef_p, repl_pef, sizeof repl_pef) != 0)
        ch_die("cannot write %s", pef_p);
    if (ch_write_file(dst_p, img, sizeof img) != 0) /* start dst as a copy (Rule 15 target) */
        ch_die("cannot write %s", dst_p);

    char out[2048], err[2048];
    char args[1024];

    /* A. Rule 15: --out == src without --in-place is refused (Python fixture case 1). */
    g_case = "A_src_eq_dst_refused";
    snprintf(args, sizeof args, "\"%s\" PageAllocator \"%s\" --out \"%s\"", src_p, pef_p, src_p);
    CHECK(run_tool(args, out, sizeof out, err, sizeof err) != 0);
    CHECK(strstr(err, "Rule 15") != NULL);

    /* B. Neither --out nor --in-place is refused. */
    g_case = "B_no_out_no_inplace_refused";
    snprintf(args, sizeof args, "\"%s\" PageAllocator \"%s\"", src_p, pef_p);
    CHECK(run_tool(args, out, sizeof out, err, sizeof err) != 0);
    CHECK(strstr(err, "Rule 15") != NULL);

    /* C. Non-PEF replacement is refused. */
    g_case = "C_non_pef_refused";
    {
        uint8_t junk[16];
        memcpy(junk, "NOTAPEF00000000", 16);
        if (ch_write_file(notpef_p, junk, sizeof junk) != 0)
            ch_die("cannot write %s", notpef_p);
        snprintf(args, sizeof args, "\"%s\" PageAllocator \"%s\" --out \"%s\"", src_p, notpef_p, dst_p);
        CHECK(run_tool(args, out, sizeof out, err, sizeof err) != 0);
        CHECK(strstr(err, "Joy!peff") != NULL);
    }

    /* D. PEF larger than the 4096 B data-fork capacity is refused. */
    g_case = "D_oversize_pef_refused";
    {
        static uint8_t big[5000];
        memcpy(big, "Joy!peffpwpc", 12);
        memset(big + 12, 0x33, sizeof big - 12);
        if (ch_write_file(big_p, big, sizeof big) != 0)
            ch_die("cannot write %s", big_p);
        snprintf(args, sizeof args, "\"%s\" PageAllocator \"%s\" --out \"%s\"", src_p, big_p, dst_p);
        CHECK(run_tool(args, out, sizeof out, err, sizeof err) != 0);
        CHECK(strstr(err, "exceeds allocated HFS capacity") != NULL);
    }

    /* E. The Python fixture's main case: non-destructive injection src -> dst. */
    g_case = "E_non_destructive_injection";
    snprintf(args, sizeof args, "\"%s\" PageAllocator \"%s\" --out \"%s\"", src_p, pef_p, dst_p);
    CHECK(run_tool(args, out, sizeof out, err, sizeof err) == 0);
    if (strstr(out, "[INJECT OK]") == NULL) {
        fprintf(stderr, "FAIL (%s): no [INJECT OK] in output: %s", g_case, out);
        failures++;
    }
    CHECK(strstr(out, "dlen 112 -> 256") != NULL);
    { /* the [INJECT OK] line carries the 12-hex prefixes (Python's [:12] slices) */
        char rsrc12[13], pef12[13];
        memcpy(rsrc12, expected_rsrc_sha, 12);
        rsrc12[12] = '\0';
        memcpy(pef12, expected_pef_sha, 12);
        pef12[12] = '\0';
        CHECK(strstr(out, rsrc12) != NULL);
        CHECK(strstr(out, pef12) != NULL);
    }
    {
        ch_buf after;
        CHECK(ch_read_file(src_p, &after) == 0 && after.len == sizeof img && memcmp(after.p, img, sizeof img) == 0);
        ch_buf_free(&after); /* source untouched (Python fixture assertion) */
        CHECK(ch_read_file(dst_p, &after) == 0 && after.len == sizeof img);
        if (after.len == sizeof img) {
            CHECK(memcmp(after.p + DATA_OFF, repl_pef, sizeof repl_pef) == 0); /* injected bytes landed */
            int padded_zero = 1;
            for (size_t i = DATA_OFF + sizeof repl_pef; i < DATA_OFF + 2 * AL_BLK; i++)
                padded_zero &= after.p[i] == 0x00;
            CHECK(padded_zero); /* zero-padded to allocated capacity */
            CHECK(memcmp(after.p + RSRC_OFF, rsrc, sizeof rsrc) == 0); /* cfrg untouched */
            CHECK(ch_rd32(after.p + DLEN_FIELD) == 256); /* catalog dlen updated */
        }
        ch_buf_free(&after);
    }

    /* F. --in-place write (no --out) replaces the fork in the source file itself. */
    g_case = "F_in_place";
    {
        static uint8_t copy[IMG];
        memcpy(copy, img, sizeof copy);
        if (ch_write_file(inplace_p, copy, sizeof copy) != 0)
            ch_die("cannot write %s", inplace_p);
        snprintf(args, sizeof args, "\"%s\" PageAllocator \"%s\" --in-place", inplace_p, pef_p);
        CHECK(run_tool(args, out, sizeof out, err, sizeof err) == 0);
        CHECK(strstr(out, "dlen 112 -> 256") != NULL);
        ch_buf after;
        CHECK(ch_read_file(inplace_p, &after) == 0 && after.len == sizeof img);
        if (after.len == sizeof img) {
            CHECK(memcmp(after.p + DATA_OFF, repl_pef, sizeof repl_pef) == 0);
            CHECK(memcmp(after.p + RSRC_OFF, rsrc, sizeof rsrc) == 0);
            CHECK(ch_rd32(after.p + DLEN_FIELD) == 256);
        }
        ch_buf_free(&after);
    }

    /* G. Unknown target dies "not found in HFS catalog". */
    g_case = "G_missing_target";
    snprintf(args, sizeof args, "\"%s\" NoSuchFile \"%s\" --out \"%s\"", src_p, pef_p, dst_p);
    CHECK(run_tool(args, out, sizeof out, err, sizeof err) != 0);
    CHECK(strstr(err, "not found in HFS catalog") != NULL);

    free(src_p), free(dst_p), free(pef_p), free(notpef_p), free(big_p), free(inplace_p);
    if (failures) {
        fprintf(stderr, "test_hfsinject_fixture: %d failure(s)\n", failures);
        return 1;
    }
    puts("test_hfsinject_fixture: synthetic HFS injection verified (Rule 15 guards, dlen 112->256, cfrg untouched)");
    return 0;
}
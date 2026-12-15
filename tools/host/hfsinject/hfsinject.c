/*
 * hfsinject.c — C99 port of tools/image-analysis/hfs_inject_pef.py (ADR-0009 Phase 3,
 * Claude ruling Q3 2026-12-13: "Port the injector after the patcher gate passes"; the
 * goldenpatch SHA-256 gate passed 2026-12-14, see build/logs/goldenpatch_gate_20261214.log).
 *
 * Replaces the data fork of a target file inside an APM/classic-HFS disk image while
 * strictly preserving the Macintosh cfrg resource fork (SHA-256 verified before and after),
 * the HFS CNID / type-creator / allocated extents, and updating the catalog B-tree logical
 * data-fork length (dlen) cleanly. Non-destructive src != dst by default; --in-place must be
 * explicit (Rule 15).
 *
 * usage: hfsinject <src_img> <target_name> <new_pef> [--out <dst_img>] [--in-place]
 *
 * Layering: geometry/APM/MDB validation comes from libcoplandhost's ch_hfs_open(), fork reads
 * from ch_hfs_read_fork_buf() over the in-memory image, hashing from ch_sha256_hex(). The
 * catalog record walk below is a faithful port of the Python injector's own flink-chain walk
 * (hfs_inject_pef.py lines 98-174), not ch_hfs_catalog(), because the injector must find the
 * record by exact name, patch its dlen field in place, and work on the Python fixture's
 * deliberately minimal synthetic image (single leaf record, no folder records, drCTFlSize 0).
 *
 * Documented divergences from the Python original:
 *  - Error messages follow the Python wording where the shared layer allows; ch_hfs_open()'s
 *    MDB/APM messages differ slightly ("HFS MDB out of image bounds" vs "HFS Master Directory
 *    Block out of image bounds", etc.). ch_hfs_open() lacks the Python 1 MiB drAlBlkSiz upper
 *    bound, so that one check is re-done here after the open. The APM scan covers partitions
 *    1..63 in ch_hfs_open() vs 1..31 in Python (harmless superset; the first Apple_HFS wins
 *    either way).
 *  - Target-name comparison is by raw MacRoman bytes, not mac_roman-decoded UTF-8 (the decoder
 *    is internal to hfs.c). Equivalent for the ASCII names this project injects.
 *  - src/dst identity is compared as given strings; Python compares Path.resolve()d paths
 *    (so "img" vs "./img" are the same file there, distinct here). The guard is best-effort.
 *  - Python mkdir()s the --out parent and copyfile()s src first; C requires the parent to
 *    exist and writes the modified buffer once (same net effect).
 *  - The data-fork write is bounds-checked (Python's bytearray slice assignment would silently
 *    resize the image on a malformed extent); a malformed catalog record (data record or key
 *    past the node end) is skipped instead of reading adjacent node bytes.
 *  - All errors exit 1 via ch_die() ("hfsinject: <message>"); argparse's exit-2 usage errors
 *    are not reproduced. The [INJECT OK] report line matches the Python one except it has no
 *    thousands separators.
 */
#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/sha256.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ct_phys(): logical catalog-file offset -> physical image offset, over the MDB catalog
 * extents (hfs_inject_pef.py ct_phys, lines 90-96). */
static uint64_t ct_phys(const ch_hfs *v, uint64_t log_off)
{
    uint64_t rem = log_off;
    for (int i = 0; i < 6; i += 2) {
        uint16_t st = v->ct_exts[i], cnt = v->ct_exts[i + 1];
        if (cnt == 0)
            continue;
        uint64_t plen = (uint64_t)cnt * v->dr_al_blk_siz;
        if (rem < plen)
            return v->ab_base + (uint64_t)st * v->dr_al_blk_siz + rem;
        rem -= plen;
    }
    ch_die("Catalog offset out of bounds"); /* noreturn: no return statement needed */
}

int main(int argc, char **argv)
{
    ch_set_progname("hfsinject");
    const char *src = NULL, *target = NULL, *pef_path = NULL, *out = NULL;
    int in_place = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--out") == 0) {
            if (i + 1 >= argc)
                ch_die("--out requires a value");
            out = argv[++i];
        } else if (strcmp(a, "--in-place") == 0) {
            in_place = 1;
        } else if (a[0] == '-' && a[1] != '\0') {
            ch_die("unknown option %s", a);
        } else if (!src) {
            src = a;
        } else if (!target) {
            target = a;
        } else if (!pef_path) {
            pef_path = a;
        } else {
            ch_die("unexpected argument %s", a);
        }
    }
    if (!src || !target || !pef_path) {
        fputs("usage: hfsinject <src_img> <target_name> <new_pef> [--out <dst_img>] [--in-place]\n", stderr);
        return 2;
    }

    /* Rule 15: non-destructive by default (Python lines 42-50). */
    const char *dst = out ? out : src;
    if (!out && !in_place)
        ch_die("Refusing in-place write without --in-place or distinct --out path (Rule 15)");
    if (out && strcmp(out, src) == 0 && !in_place)
        ch_die("Refusing src == dst write without explicit --in-place (Rule 15)");

    /* The replacement PEF is read and magic-checked before the image is touched (Python 52-54). */
    ch_buf pe;
    if (ch_read_file(pef_path, &pe) != 0)
        ch_die("cannot read %s", pef_path);
    if (pe.len < 8 || memcmp(pe.p, "Joy!peff", 8) != 0)
        ch_die("Refusing to inject non-PEF binary (missing Joy!peff magic)");

    ch_hfs v;
    ch_hfs_open(src, &v); /* APM scan + MDB signature/geometry; dies on error */
    if (v.dr_al_blk_siz > 1048576)
        ch_die("Invalid HFS drAlBlkSiz=%u", (unsigned)v.dr_al_blk_siz); /* Python upper bound */

    ch_buf img;
    if (ch_read_file(src, &img) != 0)
        ch_die("cannot read %s", src);

    /* Catalog file length from the MDB extents (Python ct_extents, lines 86-88). */
    uint64_t ct_len = 0;
    for (int i = 0; i < 6; i += 2)
        if (v.ct_exts[i + 1] > 0)
            ct_len += (uint64_t)v.ct_exts[i + 1] * v.dr_al_blk_siz;
    if (ct_len == 0)
        ch_die("Empty HFS Catalog extent record");

    ch_buf ct;
    ch_hfs_read_fork_buf(&v, &img, v.ct_exts, (uint32_t)ct_len, &ct);

    /* B-tree header node (Python 98-104): ndType 0x01, node size exactly 512, first leaf. */
    if (ct.len < 512 || ct.p[8] != 0x01)
        ch_die("Catalog node 0 is not a B-tree header node (ndType=0x%02x)", ct.len < 512 ? 0 : ct.p[8]);
    uint32_t node_sz = ch_rd16(ct.p + 32);
    if (node_sz != 512)
        ch_die("Unexpected classic HFS B-tree node size: %u", node_sz);
    uint32_t node = ch_rd32(ct.p + 24); /* bthFNode */

    /* flink-chain leaf walk (Python 106-173). The ct buffer holds the catalog file in logical
     * order, so node N lives at ct.p + N*512 (node_sz == 512 enforced above). */
    size_t n_nodes = ct.len / 512;
    unsigned char *seen = (unsigned char *)calloc(n_nodes ? n_nodes : 1, 1);
    if (!seen)
        ch_die("out of memory");
    int found = 0;
    while (node != 0 && !found) {
        if ((uint64_t)node >= n_nodes)
            ch_die("Catalog offset out of bounds");
        if (seen[node])
            break; /* cycle guard (Python's seen set) */
        seen[node] = 1;
        const uint8_t *no = ct.p + (uint64_t)node * 512;
        uint32_t flink = ch_rd32(no);
        uint8_t kind = no[8];
        unsigned nrecs = ch_rd16(no + 10);
        if (kind == 0xFF) {
            for (unsigned r = 0; r < nrecs; r++) {
                if (512 < 2 * (r + 1))
                    break;
                uint32_t roff = ch_rd16(no + 512 - 2 * (r + 1));
                if (roff >= 512)
                    ch_die("catalog node %u record %u offset %u out of range", node, r, roff);
                const uint8_t *rec = no + roff;
                unsigned klen = rec[0];
                if (klen == 0)
                    continue;
                unsigned nlen = rec[6];
                if ((size_t)roff + 7 + nlen > 512)
                    continue; /* malformed key: skip (hardening) */
                unsigned doff = 1 + klen;
                if (doff & 1)
                    doff++;
                if (roff + doff >= 512)
                    continue;
                uint8_t rtype = rec[doff];
                size_t tlen = strlen(target);
                if (rtype != 2 || nlen != tlen || memcmp(rec + 7, target, tlen) != 0)
                    continue;
                if ((size_t)roff + doff + 98 > 512)
                    ch_die("Catalog offset out of bounds"); /* file record truncated (hardening) */
                const uint8_t *dr = rec + doff;
                uint32_t old_dlen = ch_rd32(dr + 26);
                uint32_t old_dpy = ch_rd32(dr + 30);
                uint32_t old_rlen = ch_rd32(dr + 36);
                uint16_t dext[6], rext[6];
                for (int k = 0; k < 6; k++) {
                    dext[k] = ch_rd16(dr + 74 + 2 * k);
                    rext[k] = ch_rd16(dr + 86 + 2 * k);
                }
                uint64_t cap = 0;
                for (int k = 0; k < 6; k += 2)
                    cap += (uint64_t)dext[k + 1] * v.dr_al_blk_siz;
                if (pe.len > cap)
                    ch_die("New PEF (%llu B) exceeds allocated HFS capacity (%llu B)", (unsigned long long)pe.len,
                           (unsigned long long)cap);
                if (old_rlen == 0)
                    ch_die("Target '%s' has empty resource fork (missing cfrg)", target);

                /* cfrg SHA-256 before the write (Python 139). */
                ch_buf rsrc;
                ch_hfs_read_fork_buf(&v, &img, rext, old_rlen, &rsrc);
                char sha_before[65];
                ch_sha256_hex(rsrc.p, rsrc.len, sha_before);
                ch_buf_free(&rsrc);

                /* Write the new PEF zero-padded to full allocated capacity across the data
                 * extents (Python 141-149), bounds-checked (hardening). */
                size_t pos = 0;
                for (int k = 0; k < 6; k += 2) {
                    uint16_t st = dext[k], cnt = dext[k + 1];
                    if (cnt == 0)
                        continue;
                    uint64_t p_off = v.ab_base + (uint64_t)st * v.dr_al_blk_siz;
                    uint64_t blen = (uint64_t)cnt * v.dr_al_blk_siz;
                    if (p_off + blen > img.len)
                        ch_die("Data-fork extent (%u, %u) exceeds image bounds (%llu B)", (unsigned)st, (unsigned)cnt,
                               (unsigned long long)img.len);
                    for (uint64_t b = 0; b < blen; b++)
                        img.p[p_off + b] = (uint64_t)pos + b < pe.len ? pe.p[pos + b] : 0x00;
                    pos += (size_t)blen;
                }

                /* dlen update in the catalog record (Python 151): only dLgCatDataLgLen. */
                uint64_t rec_phys = ct_phys(&v, (uint64_t)node * 512 + roff);
                ch_wr32(img.p + rec_phys + doff + 26, (uint32_t)pe.len);

                /* cfrg SHA-256 after the write; must be unchanged (Python 152-154). */
                ch_buf rsrc2;
                ch_hfs_read_fork_buf(&v, &img, rext, old_rlen, &rsrc2);
                char sha_after[65];
                ch_sha256_hex(rsrc2.p, rsrc2.len, sha_after);
                ch_buf_free(&rsrc2);
                if (strcmp(sha_before, sha_after) != 0)
                    ch_die("FATAL: Resource fork modified during data-fork injection!");

                if (ch_write_file(dst, img.p, img.len) != 0)
                    ch_die("cannot write output image: %s", dst);
                char pef_sha[65];
                ch_sha256_hex(pe.p, pe.len, pef_sha);
                printf("[INJECT OK] %s: dlen %llu -> %llu B (dpy=%llu B, cap=%llu B, rsrc=%llu B sha=%.12s "
                       "UNTOUCHED) | new pef sha=%.12s\n",
                       target, (unsigned long long)old_dlen, (unsigned long long)pe.len,
                       (unsigned long long)old_dpy, (unsigned long long)cap, (unsigned long long)old_rlen,
                       sha_after, pef_sha);
                found = 1;
                break;
            }
        }
        node = flink;
    }
    free(seen);
    ch_buf_free(&ct);
    ch_buf_free(&pe);
    ch_hfs_close(&v);
    if (!found)
        ch_die("Target file '%s' not found in HFS catalog!", target);
    ch_buf_free(&img);
    return 0;
}
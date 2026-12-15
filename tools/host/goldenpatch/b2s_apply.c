/*
 * b2s_apply.c — goldenpatch: apply the generated B2-S baseline patch tables (ADR-0009 Phase 3).
 *
 * Byte-for-byte port of b2s_golden_patcher.py apply_b2s_patches() (frozen @ 6899163, lines
 * 496-708) driven by the generated batch table golden_b2s.{h,c}: batch order, gating, file
 * suffixes, patch specs and the two structural ports (_patch_mem_allocator_globals lines
 * 433-476, _patch_mem_allocators lines 479-493) all mirror the frozen control flow. Unique-byte
 * search/replace uses Python bytes.count()/bytes.index() semantics (non-overlapping,
 * left-to-right, exactly one occurrence required).
 *
 * Divergences (none reachable from the golden path):
 *  - The Python side parses the volume once and keeps `files` for all batches; here the caller
 *    supplies a catalog parsed from the current (post-expansion) image bytes. Same records.
 *  - Python slice truncation at fork end (e.g. buf[a:b] past the end) surfaces as struct.error
 *    or a short name; the structural ports bounds-check explicitly and die with a message that
 *    names the Python failure mode. Real forks are large enough; never hit on golden inputs.
 *  - Error messages carry the frozen ValueError text; ch_die prefixes "goldenpatch: " and
 *    Python's f-string repr quoting (name!r) degrades to plain quoting. Fatal paths only.
 *  - The Python `applied` diagnostics (fork_off/sizes/hit lists) are not reproduced; the
 *    per-op checkpoint line replaces them (--json-report stays refused until stage 4+ lands).
 */
#include "b2s_apply.h"
#include "golden_b2s.h"

#include <stdio.h>
#include <string.h>

#include "coplandhost/hfs_write.h"
#include "coplandhost/sha256.h"

static void hex_encode(const uint8_t *p, size_t n, char *out)
{
    static const char hx[] = "0123456789abcdef";
    size_t i;
    for (i = 0; i < n; i++) {
        out[2 * i] = hx[p[i] >> 4];
        out[2 * i + 1] = hx[p[i] & 15u];
    }
    out[2 * n] = '\0';
}

/* Python buf.count(pat): non-overlapping matches scanned left-to-right; *first_off receives
 * the first match offset (buf.index() semantics) or (size_t)-1 when there is none. */
static size_t count_unique(const ch_buf *fb, const uint8_t *pat, uint32_t plen, size_t *first_off)
{
    size_t cnt = 0;
    size_t i = 0;
    *first_off = (size_t)-1;
    while (i + plen <= fb->len) {
        if (memcmp(fb->p + i, pat, plen) == 0) {
            if (cnt == 0)
                *first_off = i;
            cnt++;
            i += plen;
        } else {
            i++;
        }
    }
    return cnt;
}

/* patch_file() equivalent: read the fork, apply the unique-byte specs in order, write once.
 * The table's single len field is len(before) == len(after) by construction (extractor), so
 * the frozen replacement-length-mismatch check cannot fire. */
static void apply_unique_op(ch_buf *work, ch_hfs *v2, const ch_hfs_file *entry,
                            const ch_golden_b2s_op *b)
{
    ch_buf fb;
    unsigned i;
    ch_hfs_read_fork_buf(v2, work, entry->d_exts, entry->d_lg_len, &fb);
    for (i = 0; i < b->n_patches; i++) {
        const ch_golden_b2s_patch *p = &b->patches[i];
        size_t cnt, off;
        char hex[2 * CH_GOLDEN_B2S_MAX_PATCH + 1];
        cnt = count_unique(&fb, p->before, p->len, &off);
        if (cnt != 1) {
            hex_encode(p->before, p->len, hex);
            ch_die("%s (%s): expected 1 occurrence of %s, found %lu", p->id, entry->path, hex,
                   (unsigned long)cnt);
        }
        memcpy(fb.p + off, p->after, p->len);
    }
    ch_hfs_write_fork(v2, work, entry->d_exts, fb.p, fb.len);
    ch_buf_free(&fb);
}

/* _patch_mem_allocator_globals() (frozen lines 433-476): expand sec[0] totalSize from
 * 4x256 KB to 4x1 MB and rewrite the exported resident-space symbols. */
static void apply_mem_allocator_globals(ch_buf *fb)
{
    static const struct {
        const char *key;
        uint32_t old_v, new_v;
    } remaps[] = {
        /* Insertion order matters: first startswith match wins, as in the frozen dict. */
        { "ggDefaultGlobalSysAllocator", 0x00000000u, 0x00000000u },
        { "ggKernelResidentBigBlockSpace", 0x00000008u, 0x00000008u },
        { "ggKernelResidentPageSpace", 0x00040008u, 0x00100008u },
        { "ggResidentBigBlockSpace", 0x00080008u, 0x00200008u },
        { "ggResidentPageSpace", 0x000C0008u, 0x00300008u },
    };
    uint32_t sec_cnt, sec0_total, loader_off, str_off, eh_off, eh_p, exp_c, i;
    uint64_t str_base, exp_sym_base, eo, sstart;
    size_t k;

    if (fb->len < 92 || memcmp(fb->p, "Joy!peffpwpc", 12) != 0)
        ch_die("MemAllocatorGlobals missing Joy!peffpwpc magic");
    sec_cnt = ch_rd16(fb->p + 32);
    if (sec_cnt < 2)
        ch_die("MemAllocatorGlobals expected >=2 PEF sections, got %u", (unsigned)sec_cnt);
    sec0_total = ch_rd32(fb->p + 48);
    if (sec0_total != 0x00100008u)
        ch_die("MemAllocatorGlobals sec[0].totalSize=0x%x, expected 0x100008", (unsigned)sec0_total);
    ch_wr32(fb->p + 48, 0x00400008u);
    loader_off = ch_rd32(fb->p + 88);
    if ((uint64_t)loader_off + 56 > fb->len)
        ch_die("MemAllocatorGlobals loader header beyond fork end (Python: struct.error)");
    str_off = ch_rd32(fb->p + loader_off + 40);
    eh_off = ch_rd32(fb->p + loader_off + 44);
    eh_p = ch_rd32(fb->p + loader_off + 48);
    exp_c = ch_rd32(fb->p + loader_off + 52);
    if (eh_p > 31)
        ch_die("MemAllocatorGlobals export header power 2^%u out of port range (Python: bignum)",
               (unsigned)eh_p);
    str_base = (uint64_t)loader_off + str_off;
    exp_sym_base = (uint64_t)loader_off + eh_off + ((uint64_t)1 << eh_p) * 4 + (uint64_t)exp_c * 4;

    for (i = 0; i < exp_c; i++) {
        uint32_t cls_name, sym_val, noff;
        size_t avail, nlen = 0;
        const char *matched = NULL;
        uint32_t exp_old = 0, exp_new = 0;
        eo = exp_sym_base + (uint64_t)i * 10;
        if (eo + 8 > fb->len)
            ch_die("MemAllocatorGlobals export %u beyond fork end (Python: struct.error)",
                   (unsigned)i);
        cls_name = ch_rd32(fb->p + eo);
        sym_val = ch_rd32(fb->p + eo + 4);
        noff = cls_name & 0xFFFFFFu;
        /* Python slices up to 64 bytes and truncates at the buffer end; take bytes up to the
         * first NUL within that window (decode errors="replace" is a no-op for the ASCII keys). */
        sstart = str_base + noff;
        if (sstart < fb->len) {
            avail = fb->len - (size_t)sstart;
            if (avail > 64)
                avail = 64;
            while (nlen < avail && fb->p[(size_t)sstart + nlen] != 0)
                nlen++;
        }
        for (k = 0; k < sizeof remaps / sizeof remaps[0]; k++) {
            size_t klen = strlen(remaps[k].key);
            if (nlen >= klen && memcmp(fb->p + sstart, remaps[k].key, klen) == 0) {
                matched = remaps[k].key;
                exp_old = remaps[k].old_v;
                exp_new = remaps[k].new_v;
                break;
            }
        }
        if (!matched) {
            char namebuf[65];
            memcpy(namebuf, fb->p + sstart, nlen);
            namebuf[nlen] = '\0';
            ch_die("Unexpected export symbol prefix in MemAllocatorGlobals: '%s'", namebuf);
        }
        if (sym_val != exp_old)
            ch_die("MemAllocatorGlobals %s: got 0x%x, expected 0x%x", matched, (unsigned)sym_val,
                   (unsigned)exp_old);
        ch_wr32(fb->p + eo + 4, exp_new);
    }
}

/* _patch_mem_allocators() (frozen lines 479-493): rewrite the five `lis rX, 4` (256 KB)
 * immediate chunk bounds in the MemAllocators code section to 1 MB. */
static void apply_mem_allocators(ch_buf *fb)
{
    uint32_t sec0_unpacked, sec0_off;
    uint64_t off, end;
    size_t hits = 0;

    if (fb->len < 64 || memcmp(fb->p, "Joy!peffpwpc", 12) != 0)
        ch_die("MemAllocators missing Joy!peffpwpc magic");
    sec0_unpacked = ch_rd32(fb->p + 52);
    sec0_off = ch_rd32(fb->p + 60);
    end = (uint64_t)sec0_off + sec0_unpacked;
    for (off = sec0_off; off < end; off += 4) {
        uint32_t word, new_word;
        if (off + 4 > fb->len)
            ch_die("MemAllocators sec[0] word beyond fork end (Python: struct.error)");
        word = ch_rd32(fb->p + (size_t)off);
        if ((word & 0xFC1FFFFFu) == 0x3C000004u) {
            new_word = (word & 0xFFFF0000u) | 0x0010u;
            ch_wr32(fb->p + (size_t)off, new_word);
            hits++;
        }
    }
    if (hits != 5)
        ch_die("Expected 5 `lis rX, 4` instructions in MemAllocators sec[0], found %lu",
               (unsigned long)hits);
}

void ch_b2s_apply(ch_buf *work, ch_hfs *v2, const ch_hfs_file *files, size_t n_files,
                  int perm_pool_2mb, int *op)
{
    size_t oi;
    for (oi = 0; oi < ch_golden_b2s_ops_n; oi++) {
        const ch_golden_b2s_op *b = &ch_golden_b2s_ops[oi];
        const ch_hfs_file *entry;
        char sha[65];
        if (b->gated_perm_pool && !perm_pool_2mb)
            continue; /* golden path: the BASE-PermPool-* batch stays off */
        entry = ch_hfs_find(files, n_files, b->file_suffix);
        if (b->kind == CH_B2S_UNIQUE) {
            apply_unique_op(work, v2, entry, b);
        } else {
            ch_buf fb;
            ch_hfs_read_fork_buf(v2, work, entry->d_exts, entry->d_lg_len, &fb);
            if (b->kind == CH_B2S_MEM_ALLOC_GLOBALS)
                apply_mem_allocator_globals(&fb);
            else
                apply_mem_allocators(&fb);
            ch_hfs_write_fork(v2, work, entry->d_exts, fb.p, fb.len);
            ch_buf_free(&fb);
        }
        ch_sha256_hex(work->p, work->len, sha);
        printf("OP %02d %s %s\n", ++(*op), b->op_name, sha);
    }
}
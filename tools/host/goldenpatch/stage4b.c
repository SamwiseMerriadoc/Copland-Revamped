/*
 * stage4b.c — goldenpatch: the stage-4b+ golden-path installs (ADR-0009 Phase 3).
 *
 * Install-by-install port of the remaining build_golden_image() installs in
 * tools/image-analysis/b2s_golden_patcher.py (frozen @ 6899163), in the reference order of
 * build/goldenpatch_src/golden_ops_ref_{pm7500,gossamer}.txt. Ops are gated line-for-line
 * against the reference OP list; an op that is not yet ported stops the tool with the frozen
 * fail-loud message before any output is written.
 *
 * Divergences from the frozen Python (all documented):
 *  - finder_menu_title: the frozen tool round-trips the title through Python's mac_roman
 *    codec (decode the on-disk title, re-encode both titles). mac_roman is a bijection over
 *    all 256 byte values, so the round-trip is the identity on the on-disk bytes; the C port
 *    uses the raw Pascal-string bytes directly and encodes the option title as UTF-8-decoded
 *    code points in 0x00..0x7F (the golden path's title is ASCII; goldenpatch.c enforces it
 *    before any work runs). A non-ASCII --finder-menu-title dies here instead of encoding.
 *  - Error messages carry the frozen ValueError text where it is plain text; Python repr
 *    formatting (dict lists) degrades to a plain count. Fatal paths only.
 *  - Python's silent short-slice behaviour on malformed forks surfaces as a ch_die naming the
 *    frozen failure mode; real golden-path forks are well formed and never hit it.
 */
#include "stage4b.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "coplandhost/sha256.h"
#include "coplandhost/hfs.h"
#include "coplandhost/hfs_write.h"
#include "coplandhost/pef.h"

/* ------------------------------------------------------------------ shared helpers */

/* Python bytes.count(pat): non-overlapping matches scanned left-to-right. */
static size_t count_occ(const uint8_t *hay, size_t hlen, const uint8_t *pat, size_t plen)
{
    size_t cnt = 0, i = 0;
    if (plen == 0)
        return 0;
    while (i + plen <= hlen) {
        if (memcmp(hay + i, pat, plen) == 0) {
            cnt++;
            i += plen;
        } else {
            i++;
        }
    }
    return cnt;
}

static size_t find_first(const uint8_t *hay, size_t hlen, const uint8_t *pat, size_t plen)
{
    size_t i;
    if (plen == 0 || plen > hlen)
        return (size_t)-1;
    for (i = 0; i + plen <= hlen; i++) {
        if (memcmp(hay + i, pat, plen) == 0)
            return i;
    }
    return (size_t)-1;
}

/* ------------------------------------------------------------------ finder_menu_title
 * Port of tools/reverse-engineering/patch_finder_menu_title.py @ fcb12b68 (rename_in_image,
 * rename_menu_title, read_finder_title, title_pstring, _parse_resource_fork) driven from the
 * frozen orchestration at b2s_golden_patcher.py lines 3472-3478 (+ _current_finder_menu_title,
 * lines 736-743). */

#define FINDER_PATH_SUFFIX ":Mac OS Folder:Finder"
#define FMNU_ID_A 512
#define FMNU_ID_B 518

typedef struct {
    uint32_t ro; /* offset of the resource list entry inside map_sec */
    uint8_t type[4];
    int32_t id;  /* signed 16-bit */
    uint32_t attr; /* top byte of the attribute word */
    uint32_t off;  /* resource data offset relative to the data section */
    uint32_t size; /* payload size (without the 4-byte length prefix) */
    uint32_t order; /* original parse order (stable-sort tie-break) */
} rsrc_ref;

typedef struct {
    uint32_t doff, moff, dlen, mlen;
    const uint8_t *data_sec; /* into the source fork */
    uint8_t *map_sec;        /* copy, mutated by the rebuild */
    rsrc_ref *refs;
    size_t n_refs;
} rsrc_fork;

/* _parse_resource_fork(): parse the fork header, data section and resource map. */
static void rsrc_parse(const uint8_t *rsrc, size_t rlen, rsrc_fork *f)
{
    uint32_t tlist_off, ntypes, i;
    memset(f, 0, sizeof *f);
    if (rlen < 16)
        ch_die("Resource fork header points outside the fork");
    f->doff = ch_rd32(rsrc + 0);
    f->moff = ch_rd32(rsrc + 4);
    f->dlen = ch_rd32(rsrc + 8);
    f->mlen = ch_rd32(rsrc + 12);
    if ((uint64_t)f->doff + f->dlen > rlen || (uint64_t)f->moff + f->mlen > rlen)
        ch_die("Resource fork header points outside the fork");
    f->data_sec = rsrc + f->doff;
    f->map_sec = ch_xmalloc(f->mlen ? f->mlen : 1);
    memcpy(f->map_sec, rsrc + f->moff, f->mlen);

    tlist_off = ch_rd16(f->map_sec + 24);
    if ((uint64_t)tlist_off + 2 > f->mlen)
        ch_die("Resource fork map: type list out of range");
    ntypes = (uint32_t)ch_rd16(f->map_sec + tlist_off) + 1;
    for (i = 0; i < ntypes; i++) {
        uint32_t to = tlist_off + 2 + i * 8;
        uint32_t cnt, ref_off, j;
        if ((uint64_t)to + 8 > f->mlen)
            ch_die("Resource fork map: type entry out of range");
        cnt = (uint32_t)ch_rd16(f->map_sec + to + 4) + 1;
        ref_off = ch_rd16(f->map_sec + to + 6);
        for (j = 0; j < cnt; j++) {
            uint32_t ro = tlist_off + ref_off + j * 12;
            uint32_t attr_off, rel_off;
            rsrc_ref *r;
            if ((uint64_t)ro + 12 > f->mlen)
                ch_die("Resource fork map: resource entry out of range");
            f->refs = ch_xrealloc(f->refs, (f->n_refs + 1) * sizeof(rsrc_ref));
            r = &f->refs[f->n_refs++];
            memset(r, 0, sizeof *r);
            r->ro = ro;
            memcpy(r->type, f->map_sec + to, 4); /* raw 4-byte type code, no byte swap */
            r->id = (int16_t)ch_rd16(f->map_sec + ro);
            attr_off = ch_rd32(f->map_sec + ro + 4);
            r->attr = attr_off >> 24;
            rel_off = attr_off & 0x00FFFFFFu;
            if ((uint64_t)rel_off + 4 > f->dlen)
                ch_die("Resource fork data section: length prefix out of range");
            r->off = rel_off;
            r->size = ch_rd32(f->data_sec + rel_off);
            r->order = (uint32_t)f->n_refs;
        }
    }
}

static void rsrc_free(rsrc_fork *f)
{
    free(f->map_sec);
    free(f->refs);
    memset(f, 0, sizeof *f);
}

/* Sort by data offset, stable on parse order (Python sorted(refs, key=off)). */
static int ref_cmp(const void *a, const void *b)
{
    const rsrc_ref *ra = a, *rb = b;
    if (ra->off != rb->off)
        return ra->off < rb->off ? -1 : 1;
    if (ra->order != rb->order)
        return ra->order < rb->order ? -1 : 1;
    return 0;
}

/* read_finder_title(): the current title from fmnu 512 (first Pascal string at payload
 * offset 12). *n receives the title length; the return points into the fork. */
static const uint8_t *rsrc_find_title(const rsrc_fork *f, unsigned *n)
{
    size_t i;
    for (i = 0; i < f->n_refs; i++) {
        const rsrc_ref *r = &f->refs[i];
        uint32_t pstart, payload_len;
        if (memcmp(r->type, "fmnu", 4) != 0 || r->id != FMNU_ID_A)
            continue;
        pstart = r->off + 4;
        if ((uint64_t)pstart + 4 > f->dlen)
            ch_die("fmnu 512: payload out of range");
        payload_len = f->dlen - pstart;
        if (r->size < payload_len)
            payload_len = r->size; /* Python slice clamp at the data-section end */
        if (payload_len < 13)
            ch_die("fmnu 512: payload shorter than the title header");
        *n = f->data_sec[pstart + 12];
        if (*n > payload_len - 13)
            *n = payload_len - 13; /* Python slice clamp */
        return f->data_sec + pstart + 13;
    }
    ch_die("fmnu 512: no resource carries the title"); /* noreturn: no return statement needed (MSVC C4702) */
}

/* title_pstring(): even-length (zero-padded) Pascal string; the C port encodes UTF-8-decoded
 * code points 0x00..0x7F (see header divergences). */
static void title_pstring(const char *title, ch_buf *out)
{
    const uint8_t *s = (const uint8_t *)title;
    size_t raw_len = 0;
    ch_buf_init(out);
    while (*s) {
        uint32_t cp;
        if (*s < 0x80) {
            cp = *s;
            s += 1;
        } else if ((*s & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
            cp = (uint32_t)(*s & 0x1Fu) * 64u + (uint32_t)(s[1] & 0x3Fu);
            s += 2;
        } else if ((*s & 0xF0) == 0xE0u && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
            cp = (uint32_t)(*s & 0x0Fu) * 4096u + (uint32_t)(s[1] & 0x3Fu) * 64u +
                 (uint32_t)(s[2] & 0x3Fu);
            s += 3;
        } else if ((*s & 0xF8) == 0xF0u && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 &&
                   (s[3] & 0xC0) == 0x80) {
            cp = (uint32_t)(*s & 0x07u) * 262144u + (uint32_t)(s[1] & 0x3Fu) * 4096u +
                 (uint32_t)(s[2] & 0x3Fu) * 64u + (uint32_t)(s[3] & 0x3Fu);
            s += 4;
        } else {
            ch_buf_free(out);
            ch_die("Menu title %s: invalid UTF-8", title);
            return;
        }
        if (cp > 0x7Fu) {
            ch_buf_free(out);
            ch_die("Menu title %s: non-ASCII characters are not encodable (the golden-path "
                   "title is ASCII; the frozen mac_roman codec is not ported)",
                   title);
            return;
        }
        raw_len++;
    }
    if (raw_len < 1 || raw_len > 255) {
        ch_buf_free(out);
        ch_die("Menu title must be 1..255 bytes in Mac Roman, got %lu", (unsigned long)raw_len);
        return;
    }
    ch_buf_u8(out, (uint8_t)raw_len);
    s = (const uint8_t *)title;
    while (*s) {
        ch_buf_u8(out, (uint8_t)*s); /* ASCII-only by construction above */
        s++;
    }
    if (out->len % 2)
        ch_buf_u8(out, 0);
}

/* rename_menu_title(): rebuild the fork with the renamed title (same logical length; the
 * trailing slack absorbs the size difference). Returns the rebuilt fork in *out. */
static void rename_menu_title(const uint8_t *rsrc, size_t rlen, const uint8_t *old_ps,
                              size_t old_ps_len, const uint8_t *new_ps, size_t new_ps_len,
                              ch_buf *out)
{
    rsrc_fork f;
    ch_buf new_data;
    uint32_t *uniq_off = NULL, *uniq_new = NULL;
    size_t n_uniq = 0, i, k;
    int id_a_patched = 0, id_b_patched = 0;
    size_t n_patched = 0, out_len, slack;

    rsrc_parse(rsrc, rlen, &f);
    qsort(f.refs, f.n_refs, sizeof(rsrc_ref), ref_cmp);
    ch_buf_init(&new_data);
    uniq_off = ch_xmalloc_array(f.n_refs ? f.n_refs : 1, sizeof *uniq_off);
    uniq_new = ch_xmalloc_array(f.n_refs ? f.n_refs : 1, sizeof *uniq_new);

    for (i = 0; i < f.n_refs; i++) {
        rsrc_ref *r = &f.refs[i];
        uint32_t pstart, payload_len;
        const uint8_t *payload;
        ch_buf patched;
        int is_shared = 0;
        for (k = 0; k < n_uniq; k++) {
            if (uniq_off[k] == r->off) {
                is_shared = 1;
                break;
            }
        }
        if (is_shared)
            continue; /* shared data (multiple refs to one payload) */
        pstart = r->off + 4;
        if ((uint64_t)pstart + 4 > f.dlen)
            ch_die("Resource fork data section: payload out of range");
        payload_len = f.dlen - pstart;
        if (r->size < payload_len)
            payload_len = r->size; /* Python slice clamp at the data-section end */
        payload = rsrc + f.doff + pstart; /* r->off is relative to the data section */

        ch_buf_init(&patched);
        if (memcmp(r->type, "fmnu", 4) == 0 && (r->id == FMNU_ID_A || r->id == FMNU_ID_B)) {
            size_t cnt = count_occ(payload, payload_len, old_ps, old_ps_len);
            if (cnt != 1)
                ch_die("fmnu %d: expected the title exactly once, found %lu", (int)r->id,
                       (unsigned long)cnt);
            {
                size_t at = find_first(payload, payload_len, old_ps, old_ps_len);
                ch_buf_put(&patched, payload, at);
                ch_buf_put(&patched, new_ps, new_ps_len);
                ch_buf_put(&patched, payload + at + old_ps_len, payload_len - at - old_ps_len);
            }
            if (r->id == FMNU_ID_A)
                id_a_patched = 1;
            else
                id_b_patched = 1;
            n_patched++;
        } else {
            ch_buf_put(&patched, payload, payload_len);
        }

        uniq_off[n_uniq] = r->off;
        uniq_new[n_uniq] = (uint32_t)new_data.len;
        n_uniq++;
        ch_buf_u32(&new_data, (uint32_t)patched.len);
        ch_buf_put(&new_data, patched.p, patched.len);
        ch_buf_free(&patched);
    }

    if (!id_a_patched || !id_b_patched)
        ch_die("Expected fmnu (%d, %d) to carry the title, patched %lu", FMNU_ID_A, FMNU_ID_B,
               (unsigned long)n_patched);

    /* map refs: attribute byte + new data offset */
    for (i = 0; i < f.n_refs; i++) {
        rsrc_ref *r = &f.refs[i];
        uint32_t new_off = 0;
        int found = 0;
        for (k = 0; k < n_uniq; k++) {
            if (uniq_off[k] == r->off) {
                new_off = uniq_new[k];
                found = 1;
                break;
            }
        }
        if (!found)
            ch_die("Resource fork map: dangling data offset");
        ch_wr32(f.map_sec + r->ro + 4, (r->attr << 24) | new_off);
    }

    /* new fork header; the map starts with a copy of it */
    {
        uint8_t header[16];
        ch_wr32(header + 0, f.doff);
        ch_wr32(header + 4, f.doff + (uint32_t)new_data.len);
        ch_wr32(header + 8, (uint32_t)new_data.len);
        ch_wr32(header + 12, f.mlen);
        memcpy(f.map_sec, header, 16);

        ch_buf_init(out);
        /* out = header + rsrc[16:doff] + new_data + map_sec (Python slice clamps doff < 16) */
        ch_buf_put(out, header, 16);
        if (f.doff > 16)
            ch_buf_put(out, rsrc + 16, f.doff - 16);
        ch_buf_put(out, new_data.p, new_data.len);
        ch_buf_put(out, f.map_sec, f.mlen);
    }

    out_len = out->len;
    if (out_len > rlen)
        ch_die("Renamed fork needs %lu more bytes than the existing logical length",
               (unsigned long)(out_len - rlen));
    slack = rlen - out_len;
    if (slack)
        ch_buf_zero(out, slack);

    ch_buf_free(&new_data);
    free(uniq_off);
    free(uniq_new);
    rsrc_free(&f);
}

#ifdef GOLDENPATCH_RSRC_TEST
/* Test hook (Claude ruling 2026-12-14 15:35, malformed-fork CTest): forward hand-built forks to
 * the real rsrc_parse / rename_menu_title so tests/unit/test_goldenpatch_rsrc_guard.c exercises
 * the production bounds guards instead of a copy. The guards ch_die (exit 1); the test runs one
 * case per child process. Compiled only into the test target (-DGOLDENPATCH_RSRC_TEST). */
#include "stage4b_test.h"

void ch_stage4b_test_rsrc_parse(const uint8_t *rsrc, size_t rlen)
{
    rsrc_fork f;
    rsrc_parse(rsrc, rlen, &f);
    rsrc_free(&f);
}

void ch_stage4b_test_rename_menu_title(const uint8_t *rsrc, size_t rlen, const uint8_t *old_ps,
                                       size_t old_ps_len, const uint8_t *new_ps, size_t new_ps_len)
{
    ch_buf out;
    memset(&out, 0, sizeof out);
    rename_menu_title(rsrc, rlen, old_ps, old_ps_len, new_ps, new_ps_len, &out);
    ch_buf_free(&out);
}
#endif /* GOLDENPATCH_RSRC_TEST */

static void apply_finder_menu_title(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                    const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *finder = ch_hfs_find(files, n_files, FINDER_PATH_SUFFIX);
    ch_buf rsrc, old_ps, new_ps, out;
    const uint8_t *title_bytes;
    unsigned title_n;
    rsrc_fork f;

    (void)ct; /* the frozen rename_in_image does not touch the catalog */

    ch_hfs_read_fork_buf(v, work, finder->r_exts, finder->r_lg_len, &rsrc);

    /* old title: raw Pascal-string bytes from fmnu 512 (the frozen decode/encode round-trip
     * is the identity on mac_roman, see header divergences) */
    rsrc_parse(rsrc.p, rsrc.len, &f);
    title_bytes = rsrc_find_title(&f, &title_n);
    ch_buf_init(&old_ps);
    ch_buf_u8(&old_ps, (uint8_t)title_n);
    ch_buf_put(&old_ps, title_bytes, title_n);
    rsrc_free(&f);

    title_pstring(in->finder_title, &new_ps);

    rename_menu_title(rsrc.p, rsrc.len, old_ps.p, old_ps.len, new_ps.p, new_ps.len, &out);
    ch_hfs_write_fork(v, work, finder->r_exts, out.p, out.len);

    /* readback: the title from the rebuilt fork must equal the new title */
    rsrc_parse(out.p, out.len, &f);
    title_bytes = rsrc_find_title(&f, &title_n);
    {
        /* the title is the new Pascal string minus its length byte and zero padding:
         * new_ps[0] is the raw title length */
        unsigned expect_len = new_ps.p[0];
        if (title_n != expect_len || memcmp(title_bytes, new_ps.p + 1, expect_len) != 0)
            ch_die("Post-patch title readback does not match the new title");
    }
    rsrc_free(&f);
    ch_buf_free(&old_ps);
    ch_buf_free(&new_ps);
    ch_buf_free(&out);
    ch_buf_free(&rsrc);
}

/* ------------------------------------------------------------------ gossamer_identity
 * (Beige G3 identity, option B, owner 2026-12-08; frozen install_psmotherboard_gossamer_compatible) */

#define PSMOTHERBOARD_PATH ":Hardware Support:PSMotherboard"
#define PSMOTHERBOARD_BOX0_STORE 0x6CECu  /* notificationHandler: no root "compatible" match -> box = 0 */
#define PSMOTHERBOARD_RESUME 0x6CF8u      /* correctDeviceTree(root) follows the box store */
#define PSMOTHERBOARD_FAMILY_7300 0x6B0u  /* data-section offset of the AAPL,7300 Str31 entry */
static const char PSMOTHERBOARD_GOSSAMER_SHA[65] =
    "e803f28586e3ab5d0af2c5dc317109825411755a3f344612df07af00f973e9aa"; /* after F-15A/F-21/F-22 */
static const uint8_t PSMOTHERBOARD_BOX0_OLD[12] = {
    0x38, 0xC2, 0x0A, 0x38, 0x38, 0xE0, 0x00, 0x00, 0x90, 0xE6, 0x00, 0x00
};
static const char PSMOTHERBOARD_FAMILY_7300_OLD[32] = "\x09" "AAPL,7300"; /* ljust(32, NUL) */

/* The Gossamer-identity stub: compare the root "compatible" buffer (first string, at 0x40(r1))
 * with "AAPL,Gossamer"; box 4 on a match, else box 0 as before; then resume at correctDeviceTree.
 * The name is stored inline after a bl (frozen _psmotherboard_gossamer_stub). */
static void psmotherboard_stub(ch_buf *out, uint32_t stub)
{
    static const char name[] = "AAPL,Gossamer\0"; /* 14 bytes, padded to 16 below the code */
    const uint32_t after = 8 + 16;                /* code offset (from stub) of mflr r4 */
    const uint32_t loop = after + 8;              /* the lbz pair */
    uint32_t body[14];
    unsigned k;
    ch_buf head;
    ch_buf_init(out);
    ch_buf_init(&head);
    ch_buf_u32(&head, ch_ppc_addi(3, 1, 0x40));
    ch_buf_u32(&head, ch_ppc_branch(stub + 4, stub + after, 1));
    ch_buf_put(&head, name, sizeof name - 1); /* the NUL is part of the name */
    ch_buf_zero(&head, 2);
    ch_buf_put(out, head.p, head.len);
    ch_buf_free(&head);

    body[0] = 0x7C8802A6u;                                   /* mflr r4 -> name */
    body[1] = ch_ppc_li(7, 0);                               /* li r7,0: box 0 unless matched */
    body[2] = 0x88A30000u; body[3] = 0x88C40000u;            /* loop: lbz r5,0(r3); lbz r6,0(r4) */
    body[4] = 0x7C053000u;                                   /* cmpw r5,r6 */
    body[5] = 0x40820000u | 0x18u;                           /* bne done (+0x18: the box store) */
    body[6] = ch_ppc_cmpwi(6, 0);                            /* end of name? */
    body[7] = ch_ppc_addi(3, 3, 1);
    body[8] = ch_ppc_addi(4, 4, 1);
    body[9] = 0x40820000u | ((loop - (after + 0x24)) & 0xFFFCu); /* bne loop */
    body[10] = ch_ppc_li(7, 4);                              /* match: box 4 */
    body[11] = ch_ppc_addi(6, 2, 0xA38);
    body[12] = ch_ppc_stw(7, 0, 6);                          /* done: box = r7 */
    body[13] = ch_ppc_branch(stub + after + 4 * 13, PSMOTHERBOARD_RESUME, 0);
    for (k = 0; k < 14; k++)
        ch_buf_u32(out, body[k]);
}

/* G3 identity (option B) transform on the Gossamer-patched PSMotherboard (frozen
 * psmotherboard_gossamer_pef). out receives the new container; the stub offset stays internal
 * (the frozen note dict records it, the image does not depend on it). */
static void psmotherboard_gossamer_pef(const uint8_t *old, size_t old_len, ch_buf *out)
{
    char sha[65];
    uint32_t code_off, at, unpacked, stub;
    unsigned nsec, di = 0;
    int found = 0, i;
    ch_pef p, p2;
    ch_buf data, probe, zeros, grown, tmp, verify;

    ch_sha256_hex(old, old_len, sha);
    if (strcmp(sha, PSMOTHERBOARD_GOSSAMER_SHA) != 0)
        ch_die("PSMotherboard is not the known Gossamer-patched form; refusing the G3 identity patch");
    code_off = ch_rd32(old + 40 + 20); /* section-0 container offset == code_off (frozen read) */
    at = code_off + PSMOTHERBOARD_BOX0_STORE;
    if ((size_t)at + 12 > old_len || memcmp(old + at, PSMOTHERBOARD_BOX0_OLD, sizeof PSMOTHERBOARD_BOX0_OLD) != 0)
        ch_die("unexpected notificationHandler bytes at the box-0 store");
    nsec = ch_rd16(old + 32);
    for (i = 0; i < (int)nsec; i++)
        if (old[40 + 28 * (size_t)i + 24] == 2) { di = (unsigned)i; found = 1; break; }
    if (!found)
        ch_die("PSMotherboard has no pattern-initialized data section");
    unpacked = ch_rd32(old + 40 + 28 * (size_t)di + 12);

    ch_pef_open(old, old_len, 0, &p);
    ch_pef_section_image(&p, di, &data);
    ch_pef_close(&p);
    if (data.len < unpacked)
        ch_die("PSMotherboard data section is shorter than its initialized size");
    data.len = unpacked; /* frozen [:unpacked] */

    /* TheFamilyDescription: the AAPL,7300 entry becomes AAPL,Gossamer */
    if ((size_t)PSMOTHERBOARD_FAMILY_7300 + 32 > data.len ||
        memcmp(data.p + PSMOTHERBOARD_FAMILY_7300, PSMOTHERBOARD_FAMILY_7300_OLD, 32) != 0)
        ch_die("unexpected TheFamilyDescription entry for AAPL,7300");
    {
        static const char gname[] = "\x0D" "AAPL,Gossamer"; /* Str31: length 13 + name */
        memset(data.p + PSMOTHERBOARD_FAMILY_7300, 0, 32);
        memcpy(data.p + PSMOTHERBOARD_FAMILY_7300, gname, sizeof gname - 1);
    }

    /* grow the code section by the stub length, then place the stub and redirect the box-0 store */
    psmotherboard_stub(&probe, 0); /* length only; the offset is filled in below */
    ch_buf_init(&zeros);
    ch_buf_zero(&zeros, probe.len);
    ch_pef_grow_code_section(old, old_len, zeros.p, zeros.len, &grown, &stub);
    ch_buf_free(&zeros);
    ch_buf_free(&probe);
    psmotherboard_stub(&tmp, stub);
    if ((size_t)code_off + stub + tmp.len > grown.len)
        ch_die("stub runs past the end of the grown PEF");
    memcpy(grown.p + code_off + stub, tmp.p, tmp.len);
    ch_buf_free(&tmp);
    ch_wr32(grown.p + at, ch_ppc_branch(PSMOTHERBOARD_BOX0_STORE, stub, 0));

    /* re-encode the patched data section (last section stored) */
    ch_pef_replace_last_pidata(grown.p, grown.len, data.p, data.len, &tmp);
    ch_buf_free(&grown);
    ch_buf_free(out);
    *out = tmp; /* tmp now owned by *out */

    ch_pef_open(out->p, out->len, 0, &p2);
    ch_pef_section_image(&p2, di, &verify);
    ch_pef_close(&p2);
    if (verify.len < data.len || memcmp(verify.p, data.p, data.len) != 0)
        ch_die("re-encoded PSMotherboard data does not unpack to the patched image");
    ch_buf_free(&verify);
    ch_buf_free(&data);
}

static void apply_gossamer_identity(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                    const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, PSMOTHERBOARD_PATH);
    ch_buf old, new_pef, padded;
    size_t dlen_off;
    uint32_t new_len;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_buf_init(&new_pef);
    psmotherboard_gossamer_pef(old.p, old.len, &new_pef);
    ch_buf_free(&old);
    new_len = (uint32_t)new_pef.len;
    if (new_pef.len > ent->d_py_len)
        ch_die("PSMotherboard grows to %lu B, beyond its %u B allocation",
               (unsigned long)new_pef.len, ent->d_py_len);
    ch_buf_init(&padded);
    ch_buf_put(&padded, new_pef.p, new_pef.len);
    ch_buf_zero(&padded, ent->d_py_len - new_pef.len);
    ch_hfs_write_fork(v, work, ent->d_exts, padded.p, padded.len);
    ch_buf_free(&padded);
    ch_buf_free(&new_pef);

    /* catalog: new logical length at the file record, then the catalog fork back */
    dlen_off = (size_t)ent->leaf_node * 512 + ent->data_off + 26;
    if (dlen_off + 4 > ct->len)
        ch_die("catalog record runs past the end of the catalog fork");
    ch_wr32(ct->p + dlen_off, new_len);
    ch_hfs_write_fork(v, work, v->ct_exts, ct->p, ct->len);
}

/* Common tail for the data-fork installs: size guard against the allocation, zero-pad to the
 * allocation size and write the fork back, then update the catalog filLgLen and write the catalog
 * fork (frozen write_fork + struct.pack_into(">I", ct, leaf*512 + data_off + 26, len) + catalog
 * write-back). */
static void install_d_fork(ch_buf *work, ch_hfs *v, const ch_hfs_file *ent, const char *name,
                           const ch_buf *new_pef, ch_buf *ct)
{
    ch_buf padded;
    size_t dlen_off;
    if (new_pef->len > ent->d_py_len)
        ch_die("%s grows to %lu B, beyond its %u B allocation", name,
               (unsigned long)new_pef->len, ent->d_py_len);
    ch_buf_init(&padded);
    ch_buf_put(&padded, new_pef->p, new_pef->len);
    ch_buf_zero(&padded, ent->d_py_len - new_pef->len);
    ch_hfs_write_fork(v, work, ent->d_exts, padded.p, padded.len);
    ch_buf_free(&padded);
    dlen_off = (size_t)ent->leaf_node * 512 + ent->data_off + 26;
    if (dlen_off + 4 > ct->len)
        ch_die("catalog record runs past the end of the catalog fork");
    ch_wr32(ct->p + dlen_off, (uint32_t)new_pef->len);
    ch_hfs_write_fork(v, work, v->ct_exts, ct->p, ct->len);
}

/* ------------------------------------------------------------------ blue_box_vectors
 * (F-24 R1, owner-approved 2026-12-01; frozen install_blue_box_68k_vectors). 68kEnvironment gains
 * one weak import-library entry with no imported symbols, so CFM prepares (and initializes) the
 * 68kExceptionVectors library before 68kEnvironment's own init. The library file itself is added
 * later, on the written output image (add_vectors_file). */

#define SIXTYEIGHTK_ENV_PATH ":System Libraries:68kEnvironment:68kEnvironment"
#define BLUE_BOX_VECTORS_LIB "68kExceptionVectors"

static void apply_blue_box_vectors(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                   const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, SIXTYEIGHTK_ENV_PATH);
    ch_buf old, new_pef;

    (void)in; /* the frozen Part 1 takes vectors_pef but never reads it */
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_pef_add_weak_import_library(old.p, old.len, BLUE_BOX_VECTORS_LIB, &new_pef);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "68kEnvironment", &new_pef, ct);
    ch_buf_free(&new_pef);
}

/* ------------------------------------------------------------------ obit_interaction
 * (F-24f, frozen install_obit_interaction). ProcessServer's sendAppDiedMessage ('obit') is
 * rewritten so the event carries interaction level 'alwi' via AEPutAttributePtr through a new TOC
 * slot; the Finder's PresentAlert (gated by TAEvent::CanInteractWithUser on keyInteractLevelAttr)
 * then shows the native "...has unexpectedly quit" alert. The new import is appended to the data
 * section (ch_pef_append_import); the code region at code+0x631C (63 instructions) is replaced in
 * place. The TOC base is read from the ORIGINAL container's main entry point, mirroring the frozen
 * parse_pef(old); the region rewrite writes big-endian words over the copied code bytes. */

#define PROCESS_SERVER_PATH ":Server Libraries:ProcessServer"
#define PROCESS_SERVER_SHA256 "66e3175dbd5dc39aff399430f2b342a79d7dcc80fdaa8fea3ab1c1dd133dcda1"

/* frozen _obit_region_code(start, toc_disp): emits exactly 63 words (62 real + 1 nop pad). */
static size_t obit_region_code(uint32_t start, uint32_t toc_disp, uint32_t *out)
{
    const uint32_t l_ret = start + 0x134u, l_check = start + 0xFCu;
    const uint32_t create_ae = start + 0x1148u, put_param = start + 0x1160u, send_ev = start + 0x1178u;
    size_t n = 0;
#define OBIT_BL(t)  do { uint32_t _pc = (uint32_t)(start + 4u * n); \
                         out[n++] = 0x48000001u | (((t) - _pc) & 0x03FFFFFCu); } while (0)
#define OBIT_BNE(t) do { uint32_t _pc = (uint32_t)(start + 4u * n); \
                         out[n++] = 0x40820000u | (((t) - _pc) & 0xFFFCu); } while (0)
#define OBIT_EMIT(w) do { out[n++] = (w); } while (0)

    OBIT_EMIT(0x90610040u); OBIT_EMIT(0x2C030000u); OBIT_BNE(l_ret);              /* AECreateDesc status */
    OBIT_EMIT(0x38A10038u); OBIT_EMIT(0x38C0FFFFu); OBIT_EMIT(0x39010044u); OBIT_EMIT(0x38607674u);
    OBIT_EMIT(0x3C636165u); OBIT_EMIT(0x38806974u); OBIT_EMIT(0x3C846F62u); OBIT_EMIT(0x38E00000u);
    OBIT_BL(create_ae); OBIT_EMIT(0x80410014u); OBIT_EMIT(0x90610040u); OBIT_EMIT(0x2C030000u); OBIT_BNE(l_check);
    OBIT_EMIT(0x38610044u); OBIT_EMIT(0x38C10070u); OBIT_EMIT(0x3880726Eu); OBIT_EMIT(0x3C846572u);
    OBIT_EMIT(0x38A06E67u); OBIT_EMIT(0x3CA56C6Fu); OBIT_EMIT(0x38E00004u);
    OBIT_BL(put_param); OBIT_EMIT(0x80410014u);                                   /* 'errn' 'long' */
    OBIT_EMIT(0x38610044u); OBIT_EMIT(0x38C10068u); OBIT_EMIT(0x38806E20u); OBIT_EMIT(0x3C847073u);
    OBIT_EMIT(0x38A06E20u); OBIT_EMIT(0x3CA57073u); OBIT_EMIT(0x38E00008u);
    OBIT_BL(put_param); OBIT_EMIT(0x80410014u);                                   /* 'psn ' 'psn ' */
    OBIT_EMIT(0x3C00616Cu); OBIT_EMIT(0x60007769u); OBIT_EMIT(0x9001004Cu);      /* 'alwi' -> 0x4c(r1) */
    OBIT_EMIT(0x38610044u); OBIT_EMIT(0x38807465u); OBIT_EMIT(0x3C84696Eu); OBIT_EMIT(0x38A0756Du);
    OBIT_EMIT(0x3CA5656Eu); OBIT_EMIT(0x38C1004Cu); OBIT_EMIT(0x38E00004u);
    OBIT_EMIT(0x81820000u | (toc_disp & 0xFFFFu)); OBIT_EMIT(0x800C0000u); OBIT_EMIT(0x90410014u);
    OBIT_EMIT(0x7C0903A6u); OBIT_EMIT(0x804C0004u); OBIT_EMIT(0x4E800421u); OBIT_EMIT(0x80410014u);
    OBIT_EMIT(0x90610040u); OBIT_EMIT(0x2C030000u); OBIT_BNE(l_check);
    OBIT_EMIT(0x38610044u); OBIT_EMIT(0x38800000u); OBIT_EMIT(0x38C00000u); OBIT_EMIT(0x38A01000u);
    OBIT_EMIT(0x38E0003Cu);
    OBIT_BL(send_ev); OBIT_EMIT(0x80410014u); OBIT_EMIT(0x90610040u);             /* AESendEvent */
#undef OBIT_BL
#undef OBIT_BNE
#undef OBIT_EMIT
    if (n > 63u)
        ch_die("obit rewrite does not fit");
    while (n < 63u)
        out[n++] = 0x60000000u;
    return n;
}

static void apply_obit_interaction(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                   const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, PROCESS_SERVER_PATH);
    ch_buf old, new_pef, img;
    char sha[65];
    ch_pef p;
    uint32_t slot = 0, toc, code_off, main_off;
    int32_t main_sec;
    size_t seg_at, i;
    uint32_t region[64];
    static const uint8_t obit_old_prefix[8] = { 0x90, 0x61, 0x00, 0x40, 0x80, 0x81, 0x00, 0x40 };

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, PROCESS_SERVER_SHA256) != 0)
        ch_die("ProcessServer is not the known D11E4 original; refusing F-24f");
    /* sym_class 2 (tvect) and weak = 0 are the frozen pef_append_import defaults. */
    ch_pef_append_import(old.p, old.len, "AppleEventsPreemptive", "AEPutAttributePtr",
                         CH_PEF_TVECT_SYMBOL, 0, &new_pef, &slot, NULL);
    /* TOC base from the original container's main entry point (frozen reads it from `old`). */
    ch_pef_open(old.p, old.len, 0, &p);
    main_sec = p.entry_sec[0];
    main_off = p.entry_off[0];
    if (main_sec < 0 || (size_t)main_sec >= p.nsec)
        ch_die("ProcessServer has no main entry point");
    ch_pef_section_image(&p, (unsigned)main_sec, &img);
    ch_pef_close(&p);
    if ((size_t)main_off + 8 > img.len)
        ch_die("ProcessServer main entry point runs past the end of its section");
    toc = ch_rd32(img.p + main_off + 4);
    ch_buf_free(&img);
    code_off = ch_rd32(old.p + 40 + 20); /* section-0 container offset (frozen read) */
    seg_at = (size_t)code_off + 0x631C;
    if (seg_at + 252 > new_pef.len)
        ch_die("sendAppDiedMessage region runs past the end of ProcessServer");
    if (memcmp(new_pef.p + seg_at, obit_old_prefix, sizeof obit_old_prefix) != 0)
        ch_die("unexpected sendAppDiedMessage bytes");
    obit_region_code(0x631C, slot - toc, region);
    for (i = 0; i < 63; i++)
        ch_wr32(new_pef.p + seg_at + 4 * i, region[i]);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "ProcessServer", &new_pef, ct);
    ch_buf_free(&new_pef);
}

/* ------------------------------------------------------------------ hilists_menuproc_guard
 * (D6, frozen install_hilists_menuproc_guard). HILists HashMenuShadow calls
 * GetResInfo((**menu).menuProc, nil, &type, nil) only to learn whether menuProc is an 'MDEF'
 * resource; on Copland menuProc is nil, GetResInfo fails and leaves ResErr = resNotFound behind
 * the application's GetMenu. The fix appends a 16-byte stub to the code section
 * (stw r2,0x14(r1); cmpwi r3,0; beqlr; b <GetResInfo glue>) and redirects HashMenuShadow's
 * bl GetResInfo to it: a nil handle skips GetResInfo, a real handle takes the unchanged path. */

#define HILISTS_PATH ":System Libraries:HIPanelsBundle:HILists"
#define HILISTS_SHA256 "7bf3dea33c4c70a191b80b4f20197fee78b7f1b6f4528a2cc141dfbb1bff3e2f"
#define HILISTS_GETRESINFO_CALL 0xB300u  /* HashMenuShadow: bl GetResInfo (code-section offset) */
#define HILISTS_GETRESINFO_GLUE 0xBDC0u  /* cross-fragment glue for Resources:GetResInfo */

static void apply_hilists_menuproc_guard(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                         const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, HILISTS_PATH);
    ch_buf old, grown, zeros;
    char sha[65];
    uint32_t code_off, call, stub, at;
    /* frozen prefix: 16 bytes before the bl plus the bl word itself (20 bytes) */
    static const uint8_t hilists_old_prefix[20] = {
        0x80, 0x66, 0x00, 0x06, 0x38, 0xA1, 0x00, 0x40, 0x38, 0x80,
        0x00, 0x00, 0x7C, 0x86, 0x23, 0x78, 0x48, 0x00, 0x0A, 0xC1
    };

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, HILISTS_SHA256) != 0)
        ch_die("HILists is not the known D11E4 original; refusing the D6 menuProc guard");
    code_off = ch_rd32(old.p + 40 + 20); /* section-0 container offset (frozen read) */
    call = code_off + HILISTS_GETRESINFO_CALL;
    if (call < 0x10 || call + 4 > old.len ||
        memcmp(old.p + call - 0x10, hilists_old_prefix, sizeof hilists_old_prefix) != 0)
        ch_die("unexpected HashMenuShadow bytes at the GetResInfo call");
    /* grow the code section by the 16-byte stub; stub = offset of extra within the code section */
    ch_buf_init(&zeros);
    ch_buf_zero(&zeros, 16);
    ch_pef_grow_code_section(old.p, old.len, zeros.p, zeros.len, &grown, &stub);
    ch_buf_free(&zeros);
    at = code_off + stub;
    if (at + 16 > grown.len)
        ch_die("stub runs past the end of the grown PEF");
    ch_wr32(grown.p + at + 0, 0x90410014u); /* stw r2, 0x14(r1) */
    ch_wr32(grown.p + at + 4, 0x2C030000u); /* cmpwi r3, 0 */
    ch_wr32(grown.p + at + 8, 0x4D820020u); /* beqlr: nil menuProc -> return (frozen word) */
    ch_wr32(grown.p + at + 12, ch_ppc_branch(stub + 12, HILISTS_GETRESINFO_GLUE, 0));
    /* redirect HashMenuShadow's bl GetResInfo to the stub (code-section-relative bl) */
    ch_wr32(grown.p + call, ch_ppc_branch(HILISTS_GETRESINFO_CALL, stub, 1));
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "HILists", &grown, ct);
    ch_buf_free(&grown);
}

/* ------------------------------------------------------------------ files_zero_write
 * (D3, frozen install_files_zero_write). Copland's file cache rejects a 0-byte write with paramErr,
 * so Clipboard:UnloadScrap's FSWrite of an empty scrap fails and HyperCard crashes. System 7.5.5
 * returns noErr for a 0-byte write. A 26-word stub is appended to the Files code section and
 * Files:WriteComn's bl FSStreamWrite is redirected to it: a 0-byte write is answered in-stub (the
 * position System 7.5.5 leaves per the fsOrigin mode), any other write falls through unchanged. */

#define FILES_PATH ":System Libraries:Files"
#define FILES_SHA256 "bc05eb4bb854863126a89fc151dc1541f664d9af8cbfd17a2bb0b874c9b099b6"
#define FILES_STREAMWRITE_CALL 0x13420u  /* WriteComn: bl FSStreamWrite (code-section offset) */
#define FILES_STREAMWRITE_GLUE 0x260F0u  /* cross-fragment glue for FileManager:FSStreamWrite */
#define FILES_STUB_WORDS 26u

/* frozen _files_zero_write_stub: 26 words; conditional branches use the 16-bit disp form
 * (cond<<16 | (target-pc)&0xFFFC), unconditional branches use _ppc_branch (ch_ppc_branch). */
static void files_zero_write_stub(uint32_t stub, uint32_t *out)
{
    uint32_t l1 = stub + 64u, l2 = stub + 72u, lst = stub + 80u, lglue = stub + 100u;
    out[0]  = ch_ppc_stw(2, 0x14, 1);                    /* stw r2, 0x14(r1) */
    out[1]  = ch_ppc_lwz(0, 4, 6);                       /* lwz r0, 4(r6)   (count hi) */
    out[2]  = ch_ppc_cmpwi(0, 0);                        /* cmpwi r0, 0 */
    out[3]  = (0x4082u << 16) | ((lglue - (stub + 12u)) & 0xFFFCu); /* bne -> glue */
    out[4]  = ch_ppc_lwz(9, 0x40, 1);                    /* lwz r9, 0x40(r1)  (FCB) */
    out[5]  = ch_ppc_lwz(10, 0x10, 9);                   /* lwz r10, 0x10(r9) (mark) */
    out[6]  = ch_ppc_lwz(11, 8, 4);                      /* lwz r11, 8(r4)   (mode) */
    out[7]  = ch_ppc_lwz(12, 4, 4);                      /* lwz r12, 4(r4)   (offset lo) */
    out[8]  = ch_ppc_cmpwi(11, 1);                       /* cmpwi r11, 1 */
    out[9]  = (0x4182u << 16) | ((l1 - (stub + 36u)) & 0xFFFCu);   /* beq -> l1 */
    out[10] = ch_ppc_cmpwi(11, 2);                       /* cmpwi r11, 2 */
    out[11] = (0x4182u << 16) | ((l2 - (stub + 44u)) & 0xFFFCu);   /* beq -> l2 */
    out[12] = ch_ppc_cmpwi(11, 3);                       /* cmpwi r11, 3 */
    out[13] = (0x4082u << 16) | ((lst - (stub + 52u)) & 0xFFFCu);  /* bne -> lst (fsAtMark) */
    out[14] = ch_ppc_add(10, 10, 12);                    /* fsFromMark: mark + offset */
    out[15] = ch_ppc_branch(stub + 60u, lst, 0);
    out[16] = ch_ppc_mr(10, 12);                         /* fsFromStart: offset [l1] */
    out[17] = ch_ppc_branch(stub + 68u, lst, 0);
    out[18] = ch_ppc_lwz(10, 8, 9);                      /* fsFromLEOF: EOF + offset [l2] */
    out[19] = ch_ppc_add(10, 10, 12);
    out[20] = ch_ppc_li(0, 0);                           /* [lst] noErr */
    out[21] = ch_ppc_stw(0, 0, 8);
    out[22] = ch_ppc_stw(10, 4, 8);
    out[23] = ch_ppc_li(3, 0);
    out[24] = CH_PPC_BLRR;
    out[25] = ch_ppc_branch(stub + 100u, FILES_STREAMWRITE_GLUE, 0); /* [lglue] */
}

static void apply_files_zero_write(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                   const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, FILES_PATH);
    ch_buf old, grown, zeros;
    char sha[65];
    uint32_t code_off, call, stub, at, words[FILES_STUB_WORDS];
    size_t i;
    /* frozen prefix: 8 bytes before the bl plus the bl word itself (12 bytes) */
    static const uint8_t files_old_prefix[12] = {
        0x38, 0xE1, 0x00, 0x80, 0x39, 0x01, 0x00, 0x84, 0x48, 0x01, 0x2C, 0xD1
    };

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, FILES_SHA256) != 0)
        ch_die("Files is not the known D11E4 original; refusing the D3 zero-length write fix");
    code_off = ch_rd32(old.p + 40 + 20); /* section-0 container offset (frozen read) */
    call = code_off + FILES_STREAMWRITE_CALL;
    if (call < 8 || call + 4 > old.len ||
        memcmp(old.p + call - 8, files_old_prefix, sizeof files_old_prefix) != 0)
        ch_die("unexpected WriteComn bytes at the FSStreamWrite call");
    /* grow the code section by the stub length; stub = offset of extra within the code section */
    ch_buf_init(&zeros);
    ch_buf_zero(&zeros, FILES_STUB_WORDS * 4u);
    ch_pef_grow_code_section(old.p, old.len, zeros.p, zeros.len, &grown, &stub);
    ch_buf_free(&zeros);
    files_zero_write_stub(stub, words);
    at = code_off + stub;
    if (at + FILES_STUB_WORDS * 4u > grown.len)
        ch_die("stub runs past the end of the grown PEF");
    for (i = 0; i < FILES_STUB_WORDS; i++)
        ch_wr32(grown.p + at + 4u * i, words[i]);
    /* redirect WriteComn's bl FSStreamWrite to the stub (code-section-relative bl) */
    ch_wr32(grown.p + call, ch_ppc_branch(FILES_STREAMWRITE_CALL, stub, 1));
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "Files", &grown, ct);
    ch_buf_free(&grown);
}

/* ------------------------------------------------------------------ hfsfs_mapped_append
 * (D2 owner-option A, frozen install_hfsfs_mapped_append). CFM maps a running application's data
 * fork read-only (CodeFragmentServer:CFMMapFork), so a classic program cannot append to its own file
 * (ClarisWorks personalization). With this patch a non-mapped open may coexist with a mapped-file
 * path, while every write and EOF change touching the mapped range [0, EOF-at-mapping) by any other
 * path is refused (a mapping never restricts its own path, e.g. a Resource Manager container that
 * compacts its file). Four stubs (P1..P4) are appended to the HFSFileSystem code section and four
 * patch sites are redirected to them. The stubs are emitted by a tiny labelled assembler ported from
 * the frozen _Asm. */

#define HFSFS_PATH ":System Libraries:HFSFileSystem"
#define HFSFS_SHA256 "dae63d58c1e0ad8e8ca7031cd9e0adc68309df30d8f1530026a51bbd54616a07"
#define HFSFS_CONVERT_TO_ABSOLUTE 0x1DEF0u /* _ConvertToAbsolute (code-section offset) */
#define HFSFS_CHECKPRIV_CONTINUE  0xB2D8u  /* CheckPrivileges: continue-without-conflict path */
#define HFSFS_CHECKPRIV_NEXT      0xB3CCu  /* CheckPrivileges: advance-to-next-path path */

/* frozen HFSFS_SITES: patch-site code offsets and the instruction word each must currently hold. */
#define HFSFS_NSITES 4u
static const uint32_t hfsfs_site_off[HFSFS_NSITES]  = { 0x0E10u, 0xB2D4u, 0x91D4u, 0xC0E4u };
static const uint32_t hfsfs_site_word[HFSFS_NSITES] = { 0x90C5002Cu, 0x81010054u, 0x48014D1Du, 0x28850000u };

/* frozen _Asm: tiny PowerPC assembler with labels (32-bit, big-endian). */
#define HFSFS_ASM_MAXW 96u
#define HFSFS_ASM_MAXFIX 24u
enum { L_P2_BACK, L_P3_LOOP, L_P3_NEXT, L_P3_OUT, L_P4_LOOP, L_P4_NEXT };
typedef struct {
    size_t   idx;     /* word index the fixup patches */
    int      is_bc;   /* 1 = conditional (16-bit disp), 0 = unconditional (26-bit disp) */
    int      is_lab;  /* 1 = label target, 0 = absolute code-section offset */
    int      lab;     /* label id when is_lab */
    uint32_t abs;     /* absolute target when !is_lab */
} ch_hfsfs_fix;
typedef struct {
    uint32_t    base;
    uint32_t    w[HFSFS_ASM_MAXW];
    size_t      nw;
    ch_hfsfs_fix fix[HFSFS_ASM_MAXFIX];
    size_t      nfix;
    uint32_t    lab[6];
} ch_hfsfs_asm;

static uint32_t a_pc(const ch_hfsfs_asm *a) { return a->base + 4u * (uint32_t)a->nw; }
static void a_i(ch_hfsfs_asm *a, uint32_t word)
{
    if (a->nw >= HFSFS_ASM_MAXW) ch_die("HFSFileSystem stub overflows the assembler");
    a->w[a->nw++] = word;
}
static void a_label(ch_hfsfs_asm *a, int id) { a->lab[id] = a_pc(a); }
static void a_lwz(ch_hfsfs_asm *a, unsigned d, unsigned disp, unsigned r)
{ a_i(a, 0x80000000u | (d << 21) | (r << 16) | (disp & 0xFFFFu)); }
static void a_stw(ch_hfsfs_asm *a, unsigned s, unsigned disp, unsigned r)
{ a_i(a, 0x90000000u | (s << 21) | (r << 16) | (disp & 0xFFFFu)); }
static void a_addi(ch_hfsfs_asm *a, unsigned d, unsigned r, unsigned imm)
{ a_i(a, 0x38000000u | (d << 21) | (r << 16) | (imm & 0xFFFFu)); }
static void a_addis(ch_hfsfs_asm *a, unsigned d, unsigned r, unsigned imm)
{ a_i(a, 0x3C000000u | (d << 21) | (r << 16) | (imm & 0xFFFFu)); }
static void a_andis_(ch_hfsfs_asm *a, unsigned d, unsigned s, unsigned imm)
{ a_i(a, 0x74000000u | (s << 21) | (d << 16) | (imm & 0xFFFFu)); }
static void a_cmpwi(ch_hfsfs_asm *a, unsigned r, unsigned imm)
{ a_i(a, 0x2C000000u | (r << 16) | (imm & 0xFFFFu)); }
static void a_cmplwi(ch_hfsfs_asm *a, unsigned cr, unsigned r, unsigned imm)
{ a_i(a, 0x28000000u | (cr << 23) | (r << 16) | (imm & 0xFFFFu)); }
static void a_cmplw(ch_hfsfs_asm *a, unsigned cr, unsigned r, unsigned s)
{ a_i(a, 0x7C000040u | (cr << 23) | (r << 16) | (s << 11)); }
static void a_fix(ch_hfsfs_asm *a, int is_bc, int is_lab, int lab, uint32_t abs)
{
    if (a->nfix >= HFSFS_ASM_MAXFIX) ch_die("HFSFileSystem stub overflows the fixup table");
    a->fix[a->nfix].idx = a->nw; a->fix[a->nfix].is_bc = is_bc;
    a->fix[a->nfix].is_lab = is_lab; a->fix[a->nfix].lab = lab; a->fix[a->nfix].abs = abs;
    a->nfix++;
}
static void a_bc(ch_hfsfs_asm *a, unsigned bo, unsigned bi, int is_lab, int lab, uint32_t abs)
{
    a_fix(a, 1, is_lab, lab, abs);
    a_i(a, 0x40000000u | (bo << 21) | (bi << 16));
}
static void a_b(ch_hfsfs_asm *a, int is_lab, int lab, uint32_t abs, int link)
{
    a_fix(a, 0, is_lab, lab, abs);
    a_i(a, 0x48000000u | (link ? 1u : 0u));
}
static void a_beq(ch_hfsfs_asm *a, int is_lab, int lab, uint32_t abs, unsigned cr)
{ a_bc(a, 12u, 4u * cr + 2u, is_lab, lab, abs); }
static void a_bne(ch_hfsfs_asm *a, int is_lab, int lab, uint32_t abs, unsigned cr)
{ a_bc(a, 4u, 4u * cr + 2u, is_lab, lab, abs); }
static void a_bge(ch_hfsfs_asm *a, int is_lab, int lab, uint32_t abs, unsigned cr)
{ a_bc(a, 4u, 4u * cr + 0u, is_lab, lab, abs); }
static void a_beqlr(ch_hfsfs_asm *a, unsigned cr)
{ a_i(a, 0x4C000020u | (12u << 21) | ((4u * cr + 2u) << 16)); }

/* frozen _Asm.bytes(): resolve branch fixups; the word count is the stub length. Label targets and
 * absolute targets are both code-section offsets, so the displacement is dest - (base + 4*idx). */
static size_t a_bytes(ch_hfsfs_asm *a)
{
    size_t k;
    for (k = 0; k < a->nfix; k++) {
        uint32_t dest = a->fix[k].is_lab ? a->lab[a->fix[k].lab] : a->fix[k].abs;
        int32_t  disp = (int32_t)(dest - (a->base + 4u * (uint32_t)a->fix[k].idx));
        if (a->fix[k].is_bc) {
            if (disp < -0x8000 || disp >= 0x8000)
                ch_die("conditional branch out of range");
            a->w[a->fix[k].idx] |= (uint32_t)disp & 0xFFFCu;
        } else {
            a->w[a->fix[k].idx] |= (uint32_t)disp & 0x03FFFFFCu;
        }
    }
    return a->nw;
}

/* frozen _hfsfs_mapped_append_stubs: emit the four D2 stubs; entry[] receives P1..P4 code-section
 * offsets. Returns the stub word count. */
static size_t hfsfs_mapped_append_stubs(ch_hfsfs_asm *a, uint32_t entry[4])
{
    /* P1 (bl): keep the flag store, then remember the fork's logical EOF in the mapped path's mark. */
    entry[0] = a_pc(a);
    a_stw(a, 6, 0x2C, 5); a_lwz(a, 7, 0x38, 5); a_lwz(a, 0, 0x4C, 7);
    a_stw(a, 0, 0x64, 5); a_lwz(a, 0, 0x50, 7); a_stw(a, 0, 0x68, 5);
    a_i(a, 0x4E800020u); /* blr */
    /* P2 (b): an existing mapped path does not conflict with a new non-mapped path. */
    entry[1] = a_pc(a);
    a_lwz(a, 8, 0x54, 1); a_lwz(a, 0, 0x2C, 8); a_andis_(a, 0, 0, 0x2000);
    a_beq(a, 1, L_P2_BACK, 0, 0);
    a_lwz(a, 11, 0x88, 1); a_lwz(a, 11, 0x2C, 11); a_andis_(a, 11, 11, 0x2000);
    a_bne(a, 1, L_P2_BACK, 0, 0);
    a_b(a, 0, 0, HFSFS_CHECKPRIV_NEXT, 0);
    a_label(a, L_P2_BACK);
    a_b(a, 0, 0, HFSFS_CHECKPRIV_CONTINUE, 0);
    /* P3 (bl, own frame): ConvertToAbsolute, then refuse a write starting inside a mapped range. */
    entry[2] = a_pc(a);
    a_i(a, 0x7C0802A6u); /* mflr r0 */
    a_stw(a, 0, 8, 1);   /* stw r0, 8(r1) */
    a_i(a, 0x9421FFC0u); /* stwu r1, -0x40(r1) */
    a_b(a, 0, 0, HFSFS_CONVERT_TO_ABSOLUTE, 1); /* bl ConvertToAbsolute */
    a_cmpwi(a, 3, 0);
    a_bne(a, 1, L_P3_OUT, 0, 0);
    /* StreamWrite frame: 0x44(r1)=path, 0x48(r1)=fork CB, 0x58(r1)=absolute start (our frame +0x40) */
    a_lwz(a, 11, 0x88, 1); a_lwz(a, 10, 0x98, 1); a_addi(a, 12, 11, 0x34); a_lwz(a, 9, 0, 12);
    a_lwz(a, 8, 0x84, 1); /* writing path (0x44 in StreamWrite) */
    a_label(a, L_P3_LOOP);
    a_cmplw(a, 0, 9, 12); a_beq(a, 1, L_P3_OUT, 0, 0);
    a_cmplw(a, 0, 9, 8);  a_beq(a, 1, L_P3_NEXT, 0, 0); /* a mapping never restricts its owner */
    a_lwz(a, 0, 0x2C, 9); a_andis_(a, 0, 0, 0x2000); a_beq(a, 1, L_P3_NEXT, 0, 0);
    a_lwz(a, 0, 0x68, 9); a_cmplw(a, 0, 10, 0); a_bge(a, 1, L_P3_NEXT, 0, 0);
    a_addi(a, 3, 0, 0xFFCAu); a_addis(a, 3, 3, 0xF501); a_b(a, 1, L_P3_OUT, 0, 0); /* 0xF500FFCA */
    a_label(a, L_P3_NEXT);
    a_lwz(a, 9, 0, 9); a_b(a, 1, L_P3_LOOP, 0, 0);
    a_label(a, L_P3_OUT);
    a_addi(a, 1, 1, 0x40); a_lwz(a, 0, 8, 1); a_i(a, 0x7C0803A6u); a_i(a, 0x4E800020u);
    /* P4 (bl): keep the truncate-access compare; if allowed, refuse an EOF below a mapped range. */
    entry[3] = a_pc(a);
    a_cmplwi(a, 1, 5, 0);
    a_beqlr(a, 1);
    a_lwz(a, 6, 0x70, 1); a_lwz(a, 7, 0x3C, 1); a_lwz(a, 8, 0x38, 7);
    a_addi(a, 9, 8, 0x34); a_lwz(a, 10, 0, 9);
    a_label(a, L_P4_LOOP);
    a_cmplw(a, 0, 10, 9); a_beqlr(a, 0);
    a_cmplw(a, 0, 10, 7); a_beq(a, 1, L_P4_NEXT, 0, 0); /* own path (e.g. a Resource Manager */
    a_lwz(a, 0, 0x2C, 10); a_andis_(a, 0, 0, 0x2000); a_beq(a, 1, L_P4_NEXT, 0, 0); /* container compacting its own file) */
    a_lwz(a, 0, 0x68, 10); a_cmplw(a, 0, 6, 0); a_bge(a, 1, L_P4_NEXT, 0, 0);
    a_cmplw(a, 1, 0, 0);
    a_i(a, 0x4E800020u);
    a_label(a, L_P4_NEXT);
    a_lwz(a, 10, 0, 10); a_b(a, 1, L_P4_LOOP, 0, 0);
    return a_bytes(a);
}

static void apply_hfsfs_mapped_append(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                      const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, HFSFS_PATH);
    ch_buf old, grown, zeros;
    ch_hfsfs_asm a;
    char sha[65];
    uint32_t code_off, stub, at, entry[4];
    size_t nw, k;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, HFSFS_SHA256) != 0)
        ch_die("HFSFileSystem is not the known D11E4 original; refusing the D2 mapped-append fix");
    code_off = ch_rd32(old.p + 40 + 20); /* section-0 container offset (frozen read) */
    for (k = 0; k < HFSFS_NSITES; k++) {
        uint32_t site = code_off + hfsfs_site_off[k];
        if (site + 4 > old.len || ch_rd32(old.p + site) != hfsfs_site_word[k])
            ch_die("unexpected HFSFileSystem bytes at a D2 patch site");
    }
    /* frozen assembles with base 0 to learn the stub length, grows, then assembles for real */
    memset(&a, 0, sizeof a);
    a.base = 0;
    nw = hfsfs_mapped_append_stubs(&a, entry); /* entry from this pass is discarded */
    ch_buf_init(&zeros);
    ch_buf_zero(&zeros, 4u * (uint32_t)nw);
    ch_pef_grow_code_section(old.p, old.len, zeros.p, zeros.len, &grown, &stub);
    ch_buf_free(&zeros);
    memset(&a, 0, sizeof a);
    a.base = stub;
    nw = hfsfs_mapped_append_stubs(&a, entry);
    at = code_off + stub;
    if (at + 4u * (uint32_t)nw > grown.len)
        ch_die("stub runs past the end of the grown PEF");
    for (k = 0; k < nw; k++)
        ch_wr32(grown.p + at + 4u * (uint32_t)k, a.w[k]);
    /* redirect the four patch sites to the stubs (code-section-relative branches) */
    ch_wr32(grown.p + code_off + hfsfs_site_off[0], ch_ppc_branch(hfsfs_site_off[0], entry[0], 1));
    ch_wr32(grown.p + code_off + hfsfs_site_off[1], ch_ppc_branch(hfsfs_site_off[1], entry[1], 0));
    ch_wr32(grown.p + code_off + hfsfs_site_off[2], ch_ppc_branch(hfsfs_site_off[2], entry[2], 1));
    ch_wr32(grown.p + code_off + hfsfs_site_off[3], ch_ppc_branch(hfsfs_site_off[3], entry[3], 1));
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "HFSFileSystem", &grown, ct);
    ch_buf_free(&grown);
}

/* ------------------------------------------------------------------ processes_exit_hook
 * (D13, frozen install_processes_exit_hook / processes_exit_hook_pef). D11E4 never disposes a
 * quitting classic application's QuickDraw GX graphics clients; all classic applications share the
 * Blue Box process's GX instance, so the client and its heap stay on GX's global lists after the
 * application's memory is released and the next GXMemory:NewHeap walks into them. _eExitToShell runs
 * in the quitting application's context, so a hook word in Processes' data section lets
 * 68kExceptionVectors (Blue Box only) dispose that application's clients there. The install grows the
 * data section by one zero word (the hook slot, reached as r2+kExitHookTocDisp), appends a prologue
 * stub to the code section that calls through the hook word when non-zero, and redirects
 * _eExitToShell to it. */

#define PROCESSES_PATH ":System Libraries:Processes"
#define PROCESSES_SHA256 "30f464ce77c5592392794009a03c62797cdc77bf2fd7d330b45333e6ef5cdf07"
#define PROCESSES_EXIT_TO_SHELL 0x12A4u  /* _eExitToShell: mflr r0; stw r0,8(r1); stwu r1,-80(r1) */
#define PROCESSES_TOC 0x168u             /* data-section offset of the TOC */
#define PROCESSES_EXIT_HOOK_DISP 0x24C4u /* kExitHookTocDisp in blue_box_68k_exception_vectors.c */

/* frozen pef_grow_data_zero_fill: raise the data section's totalSize by `extra` (a multiple of 4);
 * nothing moves and the new bytes are the (zero) bytes already sitting at the end of the data
 * section. *out receives the new PEF; *slot is the data-section offset of the new bytes. */
static void pef_grow_data_zero_fill(const uint8_t *pef, size_t len, uint32_t extra,
                                    ch_buf *out, uint32_t *slot)
{
    unsigned i, nsec = ch_rd16(pef + 32);
    int di = -1;
    uint32_t total;
    if (extra % 4)
        ch_die("extra must be a multiple of 4");
    for (i = 0; i < nsec; i++) {
        uint8_t t = pef[40 + 28 * (size_t)i + 24];
        if (t == 1 || t == 2) { di = (int)i; break; }
    }
    if (di < 0)
        ch_die("PEF has no data section");
    total = ch_rd32(pef + 40 + 28 * (size_t)di + 8);
    *slot = (total + 3) & ~3u;
    ch_buf_init(out);
    ch_buf_reserve(out, len);
    ch_buf_put(out, pef, len);
    ch_wr32(out->p + 40 + 28 * (size_t)di + 8, *slot + extra);
}

static void apply_processes_exit_hook(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                      const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, PROCESSES_PATH);
    ch_pef p;
    ch_buf old, code, data_grown, grown, stubbuf;
    char sha[65];
    uint32_t stub, slot, grow_len, code_off;
    /* frozen prologue check: code[0x12A4:0x12B0] == 7c0802a6 90010008 9421ffb0 */
    static const uint8_t exit_prologue[12] = {
        0x7C, 0x08, 0x02, 0xA6, 0x90, 0x01, 0x00, 0x08, 0x94, 0x21, 0xFF, 0xB0
    };

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, PROCESSES_SHA256) != 0)
        ch_die("Processes is not the known D11E4 original; refusing D13");
    ch_pef_open(old.p, old.len, 0, &p);
    ch_pef_section_image(&p, 0, &code); /* frozen code = pef_dump.section_image(old, 0) */
    ch_pef_close(&p);
    if ((size_t)PROCESSES_EXIT_TO_SHELL + sizeof exit_prologue > code.len)
        ch_die("_eExitToShell runs past the end of the code section");
    if (memcmp(code.p + PROCESSES_EXIT_TO_SHELL, exit_prologue, sizeof exit_prologue) != 0)
        ch_die("unexpected _eExitToShell prologue");
    stub = (uint32_t)code.len; /* the stub is appended at the end of the code section */
    ch_buf_free(&code);
    pef_grow_data_zero_fill(old.p, old.len, 4u, &data_grown, &slot);
    if (slot - PROCESSES_TOC != PROCESSES_EXIT_HOOK_DISP)
        ch_die("hook slot data+0x%x is not TOC+0x%x", slot, PROCESSES_EXIT_HOOK_DISP);
    /* frozen _processes_exit_hook_stub: 16 fixed words + the computed tail branch */
    ch_buf_init(&stubbuf);
    ch_buf_u32(&stubbuf, 0x7C0802A6u);                          /* mflr r0 */
    ch_buf_u32(&stubbuf, 0x90010008u);                          /* stw r0,8(r1) */
    ch_buf_u32(&stubbuf, 0x9421FFC0u);                          /* stwu r1,-64(r1) */
    ch_buf_u32(&stubbuf, 0x81820000u | PROCESSES_EXIT_HOOK_DISP); /* lwz r12,disp(r2) */
    ch_buf_u32(&stubbuf, 0x2C0C0000u);                          /* cmpwi r12,0 */
    ch_buf_u32(&stubbuf, 0x4182001Cu);                          /* beq skip */
    ch_buf_u32(&stubbuf, 0x90410014u);                          /* stw r2,20(r1) */
    ch_buf_u32(&stubbuf, 0x800C0000u);                          /* lwz r0,0(r12) */
    ch_buf_u32(&stubbuf, 0x804C0004u);                          /* lwz r2,4(r12) */
    ch_buf_u32(&stubbuf, 0x7C0903A6u);                          /* mtctr r0 */
    ch_buf_u32(&stubbuf, 0x4E800421u);                          /* bctrl */
    ch_buf_u32(&stubbuf, 0x80410014u);                          /* lwz r2,20(r1) */
    ch_buf_u32(&stubbuf, 0x38210040u);                          /* skip: addi r1,r1,64 */
    ch_buf_u32(&stubbuf, 0x80010008u);                          /* lwz r0,8(r1) */
    ch_buf_u32(&stubbuf, 0x7C0803A6u);                          /* mtlr r0 */
    ch_buf_u32(&stubbuf, 0x7C0802A6u);                          /* mflr r0 (replaced instruction) */
    ch_buf_u32(&stubbuf, ch_ppc_branch(stub + 64u, PROCESSES_EXIT_TO_SHELL + 4u, 0));
    ch_pef_grow_code_section(data_grown.p, data_grown.len, stubbuf.p, stubbuf.len, &grown, &grow_len);
    ch_buf_free(&stubbuf);
    if (grow_len != stub)
        ch_die("code growth offset mismatch");
    code_off = ch_rd32(grown.p + 40 + 20); /* section-0 container offset (frozen reads from new) */
    ch_wr32(grown.p + code_off + PROCESSES_EXIT_TO_SHELL,
            ch_ppc_branch(PROCESSES_EXIT_TO_SHELL, stub, 0));
    ch_buf_free(&old);
    ch_buf_free(&data_grown);
    install_d_fork(work, v, ent, "Processes", &grown, ct);
    ch_buf_free(&grown);
}

/* ------------------------------------------------------------------ resources_term_close
 * (D5, frozen install_resources_term_close / resources_term_close_pef). ResEdit/Lemmings' second
 * launch fails with SysError 15: Resources' CFM termination routine (TERM_Resources ->
 * RsrcFile_TermAdnormal) frees each of the process's file records with DisposeFile but never closes
 * their forks, leaving that to process teardown. A classic application's forks belong to the
 * long-lived Blue Box process, so its application file stays open read/write after it quits; the next
 * launch's OpenApplicationResourceFork gets opWrErr (-49), no application file is set, and _LoadSeg's
 * GetResource('CODE') fails. The fix turns the loop's bl DisposeFile into bl RsrcFile_Close (which
 * ends in RemoveFile -> DisposeFile; the loop has already saved the next pointer), closing each
 * still-open fork before the record is freed. One branch, no growth. */

#define RESOURCES_PATH ":System Libraries:Resources"
#define RESOURCES_SHA256 "de4ebde40db00fe3c8516a20fd74a01e6e8b6ac1fbce49dc7676d018f9c842a3"
#define RESOURCES_TERM_DISPOSE_CALL 0x9B5Cu /* RsrcFile_TermAdnormal loop: bl DisposeFile(file) */
#define RESOURCES_RSRCFILE_CLOSE 0xA470u    /* RsrcFile_Close: unlink, close fork, RemoveFile */

static void apply_resources_term_close(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                       const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, RESOURCES_PATH);
    ch_buf old, new_pef;
    char sha[65];
    size_t call;
    /* frozen context check: old[call-4:call+8] == 8061003c 480012b1 60000000 */
    static const uint8_t term_adnormal[12] = {
        0x80, 0x61, 0x00, 0x3C, 0x48, 0x00, 0x12, 0xB1, 0x60, 0x00, 0x00, 0x00
    };

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, RESOURCES_SHA256) != 0)
        ch_die("Resources is not the known D11E4 original; refusing the D5 close-at-termination fix");
    call = (size_t)ch_rd32(old.p + 40 + 20) + RESOURCES_TERM_DISPOSE_CALL; /* section-0 container offset */
    if (call + 8 > old.len ||
        memcmp(old.p + call - 4, term_adnormal, sizeof term_adnormal) != 0)
        ch_die("unexpected RsrcFile_TermAdnormal bytes at the DisposeFile call");
    ch_buf_init(&new_pef);
    ch_buf_reserve(&new_pef, old.len);
    ch_buf_put(&new_pef, old.p, old.len);
    ch_wr32(new_pef.p + call, ch_ppc_branch(RESOURCES_TERM_DISPOSE_CALL, RESOURCES_RSRCFILE_CLOSE, 1));
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "Resources", &new_pef, ct);
    ch_buf_free(&new_pef);
}

/* ------------------------------------------------------------------ resources_shadow_map
 * (Disinfectant A-09, frozen install_resources_shadow_map / resources_shadow_map_pef). Resources'
 * NewFile builds every open file's classic in-memory ("shadow") resource map with typeListOffset = 0,
 * nameListOffset = 0 and 0xFFFF (an empty type list's count - 1) at +28, and leaves the 16-byte
 * header copy uninitialised. Programs that walk the map themselves from TopMapHndl (Disinfectant)
 * take the uninitialised header as the type count and scan heap memory; whether they fault depends on
 * heap layout. The fix stores typeListOffset 28 and nameListOffset 30 and zeroes the header copy, so
 * every shadow map is a valid empty map. 14 words in, 14 words out, no growth; runs on the original
 * or the D5 form. */

#define RESOURCES_D5_SHA256 "565643b3192e430a1634bf917fe63f4aa9e512f3e6ddd3f0d260da5c975c76eb"
#define RESOURCES_SHADOW_STORES 0xA9C0u /* NewFile: the shadow map's attribute/offset/type-count stores */

/* frozen RESOURCES_SHADOW_OLD: the 14 words that must be present at the stores (big-endian) */
static const uint8_t resources_shadow_old[56] = {
    0x81, 0x01, 0x00, 0x38, 0x81, 0x28, 0x00, 0x10, 0x81, 0x49, 0x00, 0x00, 0xb1, 0x6a, 0x00, 0x18,
    0x81, 0x81, 0x00, 0x38, 0x80, 0x6c, 0x00, 0x10, 0x80, 0xa3, 0x00, 0x00, 0xb1, 0x65, 0x00, 0x1a,
    0x80, 0xc1, 0x00, 0x38, 0x80, 0x86, 0x00, 0x10, 0x80, 0xe4, 0x00, 0x00,
    0x39, 0x00, 0xff, 0xff, 0x3d, 0x08, 0x00, 0x01, 0xb1, 0x07, 0x00, 0x1c
};
/* frozen RESOURCES_SHADOW_NEW: the 14 words that replace them */
static const uint32_t resources_shadow_new[14] = {
    0x81010038u, 0x81280010u, 0x81490000u,                /* lwz r8..r10 (map) */
    0x3980001Cu, 0xB18A0018u,                             /* li r12,28; sth r12,0x18(r10)  typeListOffset = 28 */
    0x3980001Eu, 0xB18A001Au,                             /* li r12,30; sth r12,0x1A(r10)  nameListOffset = 30 */
    0x3980FFFFu, 0xB18A001Cu,                             /* li r12,-1; sth r12,0x1C(r10)  type count - 1 = -1 */
    0x916A0000u, 0x916A0004u, 0x916A0008u, 0x916A000Cu,  /* stw r11(=0),0..12(r10)  header copy = 0 */
    0x60000000u                                           /* nop */
};

static void apply_resources_shadow_map(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                       const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, RESOURCES_PATH);
    ch_buf old, new_pef;
    char sha[65];
    size_t at;
    unsigned k;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, RESOURCES_SHA256) != 0 && strcmp(sha, RESOURCES_D5_SHA256) != 0)
        ch_die("Resources is not the known D11E4 original or its D5 form; refusing the shadow-map fix");
    at = (size_t)ch_rd32(old.p + 40 + 20) + RESOURCES_SHADOW_STORES; /* section-0 container offset */
    if (at + sizeof resources_shadow_old > old.len ||
        memcmp(old.p + at, resources_shadow_old, sizeof resources_shadow_old) != 0)
        ch_die("unexpected NewFile bytes at the shadow-map stores");
    ch_buf_init(&new_pef);
    ch_buf_reserve(&new_pef, old.len);
    ch_buf_put(&new_pef, old.p, old.len);
    for (k = 0; k < 14; k++)
        ch_wr32(new_pef.p + at + 4u * k, resources_shadow_new[k]);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "Resources", &new_pef, ct);
    ch_buf_free(&new_pef);
}

/* ------------------------------------------------------------------ windows_dead_stack_windows
 * (FBB-11 option B, owner 2026-12-08, frozen install_windows_dead_stack_windows / windows_dead_stack_pef).
 * MacDraw Pro keeps a DialogRecord in a 68K stack frame and quits with it linked; the native ExitToShell
 * path reuses that stack before any Window Manager cleanup, so ShowHideLayer, CalculateLayerAggregate,
 * TerminateAction and SET/GET_NextWindowData read (and SET_NextWindowData writes) native frames. Windows
 * gets a zero-filled [low, high) range in its data and skips every window whose port lies in it at those
 * six places; 68kExceptionVectors sets the range to the quitting application's task stack at ExitToShell
 * and at the 68K exception exit. While the range is zero (every application that has not started to
 * quit), Windows behaves as before. Six sites each branch to a 12-word stub that repeats the replaced
 * words, loads the window's port from its WindowData and skips the window if the port is in [low, high). */

#define WINDOWS_PATH ":System Libraries:Windows:Windows"
#define WINDOWS_B2S_SHA256 "8770c5ad17df46b658e3b63e76d985e6daff582a390400cf8c8c903952f92241" /* after F-23 */
#define WINDOWS_TOC 0x644u            /* data-section offset of the TOC (HideLayer transition vector word 1) */
#define WINDOWS_DEAD_RANGE_DISP 0x8E90u /* the two new data words (low, high) at TOC + this */

/* frozen WINDOWS_DEAD_SITES: (site, replaced 8 bytes, dead target, live target, port load (preg, wreg), scratch) */
typedef struct {
    const char *name;
    uint32_t site;
    uint8_t words[8];
    uint32_t dead;
    uint32_t live;
    uint32_t preg;
    uint32_t wreg;
    uint32_t tmp;
} ch_windows_site;

static const ch_windows_site windows_dead_sites[6] = {
    { "TerminateAction",          0x09F8u, { 0x81, 0x21, 0x00, 0x38, 0x81, 0x49, 0x00, 0x08 }, 0x0A44u, 0x09FCu, 10u,  9u,  11u },
    { "ShowHideLayer-hide-loop",  0x36ACu, { 0x80, 0x61, 0x00, 0x3C, 0x48, 0x00, 0xFB, 0x81 }, 0x36FCu, 0x36B0u, 12u,  3u,  11u },
    { "CalculateLayerAggregate",  0x31B4u, { 0x80, 0xC1, 0x00, 0x3C, 0x80, 0xE6, 0x00, 0x08 }, 0x31E4u, 0x31BCu,  7u,  6u,  11u },
    { "SET_NextWindowData-next",  0x59E0u, { 0x81, 0x41, 0x00, 0x58, 0x81, 0x6A, 0x00, 0x08 }, 0x5A04u, 0x59E8u, 11u, 10u,   9u },
    { "SET_NextWindowData-nil",   0x59F4u, { 0x80, 0x61, 0x00, 0x58, 0x80, 0x83, 0x00, 0x08 }, 0x5A04u, 0x59FCu,  4u,  3u,   5u },
    { "GET_NextWindowData-valid", 0x5958u, { 0x80, 0x61, 0x00, 0x58, 0x48, 0x00, 0x00, 0xD5 }, 0x594Cu, 0x595Cu, 12u,  3u,  11u }
};

/* frozen _windows_dead_stub: the replaced first word, then port = WindowData+8; if low <= port < high
 * goto dead else goto live. low/high are at r2 + disp (+4), beyond a 16-bit displacement, so each is
 * addis + lwz. Appends 12 words (48 B) to *out. */
static void windows_dead_stub_append(ch_buf *out, uint32_t stub, uint32_t first_word, uint32_t preg,
                                     uint32_t wreg, uint32_t tmp, uint32_t dead, uint32_t live,
                                     uint32_t disp)
{
    static const uint32_t kk[2] = { 0u, 4u };
    static const uint32_t cond[2] = { 0x41800000u, 0x40800000u }; /* blt live (low); bge live (high) */
    uint32_t w[12], live_at;
    int idx;

    w[0] = first_word;
    w[1] = 0x80000000u | (preg << 21) | (wreg << 16) | 8u;           /* lwz preg, 8(wreg) */
    for (idx = 0; idx < 2; idx++) {
        uint32_t d = disp + kk[idx];
        uint32_t ha = ((d + 0x8000u) >> 16) & 0xFFFFu;               /* high 16 of d, rounded */
        w[2 + idx * 4 + 0] = 0x3C000000u | (tmp << 21) | (2u << 16) | ha;          /* addis tmp,r2,ha */
        w[2 + idx * 4 + 1] = 0x80000000u | (tmp << 21) | (tmp << 16) | (d & 0xFFFFu); /* lwz tmp,lo(tmp) */
        w[2 + idx * 4 + 2] = 0x7C000040u | (preg << 16) | (tmp << 11);             /* cmplw preg,tmp */
        w[2 + idx * 4 + 3] = cond[idx];                                        /* target filled below */
    }
    w[10] = ch_ppc_branch(stub + 40u, dead, 0);
    live_at = stub + 44u;
    w[11] = ch_ppc_branch(live_at, live, 0);
    w[5] |= (live_at - (stub + 20u)) & 0xFFFCu;
    w[9] |= (live_at - (stub + 36u)) & 0xFFFCu;
    for (idx = 0; idx < 12; idx++)
        ch_buf_u32(out, w[idx]);
}

static void apply_windows_dead_stack_windows(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                             const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, WINDOWS_PATH);
    ch_buf old, data_grown, blobs, grown;
    char sha[65];
    uint32_t code_off, code_len, slot, start, at;
    int s;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, WINDOWS_B2S_SHA256) != 0)
        ch_die("Windows is not the known F-23-patched D11E4 form; refusing the FBB-11 patch");
    code_off = ch_rd32(old.p + 40 + 20); /* section-0 container offset */
    for (s = 0; s < 6; s++) {
        const ch_windows_site *st = &windows_dead_sites[s];
        if ((size_t)code_off + st->site + 8 > old.len ||
            memcmp(old.p + code_off + st->site, st->words, sizeof st->words) != 0)
            ch_die("unexpected Windows bytes at %s (code+0x%x)", st->name, st->site);
    }
    pef_grow_data_zero_fill(old.p, old.len, 8u, &data_grown, &slot);
    if (slot - WINDOWS_TOC != WINDOWS_DEAD_RANGE_DISP)
        ch_die("dead-range slot data+0x%x is not TOC+0x%x", slot, WINDOWS_DEAD_RANGE_DISP);
    code_len = ch_rd32(data_grown.p + 40 + 8); /* section-0 totalSize; stubs append after it */
    ch_buf_init(&blobs);
    at = code_len;
    for (s = 0; s < 6; s++) {
        const ch_windows_site *st = &windows_dead_sites[s];
        uint32_t first = ((uint32_t)st->words[0] << 24) | ((uint32_t)st->words[1] << 16) |
                         ((uint32_t)st->words[2] << 8) | (uint32_t)st->words[3];
        windows_dead_stub_append(&blobs, at, first, st->preg, st->wreg, st->tmp, st->dead, st->live,
                                 WINDOWS_DEAD_RANGE_DISP);
        at += 48u; /* 12 words per stub */
    }
    ch_pef_grow_code_section(data_grown.p, data_grown.len, blobs.p, blobs.len, &grown, &start);
    ch_buf_free(&blobs);
    if (start != code_len)
        ch_die("code growth offset mismatch");
    code_off = ch_rd32(grown.p + 40 + 20); /* section-0 container offset (frozen reads from new) */
    at = start;
    for (s = 0; s < 6; s++) {
        const ch_windows_site *st = &windows_dead_sites[s];
        ch_wr32(grown.p + code_off + st->site, ch_ppc_branch(st->site, at, 0));
        at += 48u;
    }
    ch_buf_free(&old);
    ch_buf_free(&data_grown);
    install_d_fork(work, v, ent, "Windows", &grown, ct);
    ch_buf_free(&grown);
}

/* ------------------------------------------------------------------ op dispatch */

typedef void (*ch_stage4b_fn)(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                              const ch_hfs_file *files, size_t n_files, ch_buf *ct);

typedef struct {
    const char *name; /* the reference op name, verbatim */
    unsigned gossamer_only;
    ch_stage4b_fn fn; /* NULL = not yet ported */
} ch_stage4b_op;

/* Reference order: golden_ops_ref_pm7500.txt ops 16-50; the gossamer list is the same with
 * gossamer_identity inserted after the b2s ops (golden_ops_ref_gossamer.txt ops 28-63). */
static const ch_stage4b_op ch_stage4b_ops[] = {
    { "gossamer_identity", 1, apply_gossamer_identity },
    { "finder_menu_title", 0, apply_finder_menu_title },
    { "blue_box_vectors", 0, apply_blue_box_vectors },
    { "obit_interaction", 0, apply_obit_interaction },
    { "hilists_menuproc_guard", 0, apply_hilists_menuproc_guard },
    { "files_zero_write", 0, apply_files_zero_write },
    { "hfsfs_mapped_append", 0, apply_hfsfs_mapped_append },
    { "processes_exit_hook", 0, apply_processes_exit_hook },
    { "resources_term_close", 0, apply_resources_term_close },
    { "resources_shadow_map", 0, apply_resources_shadow_map },
    { "windows_dead_stack_windows", 0, apply_windows_dead_stack_windows },
    { "aelib_coercion_fix", 0, NULL },
    { "mixedmode_zero_fill", 0, NULL },
    { "textcommon_nil_out_guard", 0, NULL },
    { "menus_nil_out_guard", 0, NULL },
    { "menus_mdef0_menuproc", 0, NULL },
    { "memory_handle_check", 0, NULL },
    { "patchesserver_nil_guard", 0, NULL },
    { "patches_trap_hook", 0, NULL },
    { "qtdil_weak_import", 0, NULL },
    { "dialogs_classic_focus", 0, NULL },
    { "quickdraw_gqg_guard", 0, NULL },
    { "navigation_default_location", 0, NULL },
    { "navigation_putname_select", 0, NULL },
    { "fscommon_trash_closed_buffers", 0, NULL },
    { "fontobjects_keep_family_set", 0, NULL },
    { "interrupt_wrappers_full_context", 0, NULL },
    { "inputdevices_name_from_record", 0, NULL },
    { "devices_refnum0_badunit", 0, NULL },
    { "kernelcore_evnt_max", 0, NULL },
    { "early_pool_for_ceiling", 0, NULL },
    { "gestalt_hardware_hook", 0, NULL },
    { "block_storage_server", 0, NULL },
    { "add_vectors_file", 0, NULL },
    { "add_gestalt_library", 0, NULL },
    { "add_keepsake", 0, NULL },
};
static const size_t ch_stage4b_ops_n = sizeof ch_stage4b_ops / sizeof ch_stage4b_ops[0];

/* Single dispatch loop shared by the production path (ch_stage4b_apply) and the moved-file test
 * hook, so the test exercises the real op dispatch instead of a copy (Claude ruling 2026-12-14
 * 19:05). Runs the ported stage-4b+ ops in reference order. Returns 1 if it stopped early at a
 * not-yet-ported op (that op is NOT run), 0 if every applicable op ran. *op advances by one per op
 * actually run. print_sha: 1 emits the per-op "OP nn name sha256" checkpoint line (production);
 * 0 produces no output (test hook). */
static int stage4b_run(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in, int *op, int print_sha)
{
    size_t i;
    char sha[65];
    for (i = 0; i < ch_stage4b_ops_n; i++) {
        const ch_stage4b_op *o = &ch_stage4b_ops[i];
        ch_buf ct;
        ch_hfs_file *files = NULL;
        size_t n_files;
        if (o->gossamer_only && !in->gossamer)
            continue; /* gated op: no checkpoint line when it does not apply */
        if (!o->fn)
            return 1; /* not yet ported: stop here; the caller decides whether to die */
        /* Fresh catalog parse from the current image bytes, mirroring the frozen per-install
         * parse_hfs_volume() + _parse_catalog_raw() (earlier ops may have rewritten the
         * catalog fork). */
        ch_buf_init(&ct);
        ch_hfs_read_fork_buf(v, work, v->ct_exts, v->ct_fl_sz, &ct);
        n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
        o->fn(work, v, in, files, n_files, &ct);
        ch_hfs_free_catalog(files, n_files);
        ch_buf_free(&ct);
        if (print_sha) {
            ch_sha256_hex(work->p, work->len, sha);
            printf("OP %02d %s %s\n", ++(*op), o->name, sha);
        } else {
            (*op)++;
        }
    }
    return 0;
}

void ch_stage4b_apply(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in, int *op)
{
    if (stage4b_run(work, v, in, op, 1))
        ch_die("stage 4b+ installs not yet ported (stopping after op %d)", *op);
}

#ifdef GOLDENPATCH_MOVED_TEST
/* Test hook (Claude ruling 2026-12-14 17:05, moved-file CTest): drive the full ported stage-4b+ op
 * chain on an image whose target files have been relocated (allocation layout differs; targets are
 * resolved by catalog, not offset). It calls the SAME stage4b_run() dispatch loop as
 * ch_stage4b_apply (Claude ruling 2026-12-14 19:05) with print_sha=0, so the test exercises the
 * production dispatch rather than a copy; the first not-yet-ported op simply ends the run (no
 * ch_die). *op is the running op counter seeded by the caller with the reference number reached
 * before stage 4b; it advances by one per op actually run and the final value is returned, so the
 * test asserts the whole ported prefix ran instead of passing on a silent zero-op no-op (Claude
 * ruling 2026-12-14 21:05). Compiled only into the moved-file test target
 * (-DGOLDENPATCH_MOVED_TEST); never part of goldenpatch. */
#include "stage4b_test.h"

int ch_stage4b_test_apply_ported(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in, int *op)
{
    (void)stage4b_run(work, v, in, op, 0);
    return *op;
}
#endif /* GOLDENPATCH_MOVED_TEST */
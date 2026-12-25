/*
 * stage4b.c — goldenpatch: the stage-4b+ golden-path installs (ADR-0009 Phase 3).
 *
 * Install-by-install port of the remaining build_golden_image() installs in
 * tools/image-analysis/b2s_golden_patcher.py (frozen @ 6899163), in the reference order of
 * build/goldenpatch_src/golden_ops_ref_{pm7500,gossamer}.txt. Ops are gated line-for-line
 * against the reference OP list; every op is ported (2026-12-15). A NULL entry in the op table
 * would stop the tool with the fail-loud message before any output is written.
 *
 * After the port (2026-12-19, B4 batch 1): two library fixes the frozen Python never had,
 * devices_dctl_range (F-31) and coreresources_lang_check (F-33), run after
 * devices_refnum0_badunit; then fontobjects_fond_style_check (F-34, batch 2a, the same evening);
 * then chooser_no_appletalk (F-30, 2026-12-20); then aedatamodel_desc_check (F-32, 2026-12-20);
 * then finder_about_enable (About item) and coremenu_nilport_wmgr (HyperCard nil port), both
 * 2026-12-20; then interfacelib_newgestaltvalue and draglib_tegethiliteregion (B4 batch 3 Part A,
 * 2026-12-20/21); menus_divider_leading_hyphen (FBB-18) is in the middle of the table; then
 * soundbundle_queue_full_interrupts (FBB-16), menus_showmenu_once (FBB-17), commtoolbox_c_order_glue
 * (FBB-15), memory_purge_debugger_and_memazerr (FBB-19) and files_getdiraccess_quiet_refusal (F-39), 2026-12-21; then fscommon_mapped_eof_growth and
 * coreresources_exact_length (FBB-20), 2026-12-21; then appleeventslib_null_target (F-40),
 * 2026-12-21; then coreresources_map_body_check (F-35, F-36) and fontobjects_directory_check (F-37),
 * 2026-12-22; then patches_unimplemented_trap_set (FBB-14) and lowmem_hwcfgflags (FBB-14), 2026-12-22; then appleeventslib_handler_result_sign
 * (FBB-21), 2026-12-22; then emulator_ostrap_spelling_retry (FBB-23) and patches_shared_record_copy (FBB-22), 2026-12-22; then windows_context_layer_type (F-41),
 * windows_float_wdef_class (F-45), resources_rejoin_chain_priority (F-42),
 * privateinterfacelib_fragregisterfilelibs (F-43) and appleeventslib_desc_info_owner (F-44 step 1), 2026-12-22; then resources_decompress_limits (F-38)
 * and finder_keep_start_folder (F-46), 2026-12-22; then fbufati_setsyncs_crtc (F-50), menus_item_title_release
 * (F-49), gx_reset_public_entry_depth (F-48) and nvram_heathrow_direct (F-51), 2026-12-22; then
 * files_async_record_release (F-52), 2026-12-22; then displays_apply_saved_prefs (F-53: saved display settings
 * are applied at start), 2026-12-22; then quickdrawtext_narrow_glyphs (F-56), theme_bw_picture_lists and
 * appearancebundle_frame_rings (F-57), drawing below 256 colours, 2026-12-22; then quickdraw_clip_row_end (F-59: a
 * clipped picture no longer changes the words right of it), 2026-12-22; then quickdraw_16to32_left_out_dots
 * (F-61: a 16-bit picture drawn into 32 bits through a mask no longer changes the dots left out), 2026-12-23.
 * Then shutdown_helper_install and finder_shutdown_asks (F-58), promoted 2026-12-23 (B4 batch 13).
 * Then disk_rest (B4 batch 14), 2026-12-23: the plug-in that lets a fixed SCSI disk rest.
 * Then files_allocate_count (F-64, Allocate slack count, B4 batch 14), 2026-12-23: two words in Files.
 * Then components_connection_list (F-63, component connection list) and sound_shared_output (F-62, shared sound output),
 * B4 batch 14, 2026-12-23: a program that quits no longer takes the sound of the others with it. sound_shared_output
 * also makes a program's sound callbacks save that program's own 68K registers (part 5).
 * components_moved_table and components_moved_instances (F-75, gray screen at the start) run directly after
 * components_connection_list, 2026-12-24.
 * Then sleep_helper_install and finder_sleep_item (the Finder's "Sleep"), B4 batch 14, 2026-12-23.
 * Then energy_install (B4 batch 14), 2026-12-23: the "Energy" control panel.
 * Then hfsfs_busy_unmount_mark (F-54, B4 batch 15), 2026-12-23: the start-up disk is marked as cleanly closed at
 * Shut Down and Restart.
 * Then lists_missing_cell_length (F-67, B4 batch 15), 2026-12-23: one word in Lists.
 * Then resources_map_changed (F-66, B4 batch 15), 2026-12-23: ten branches and appended code in Resources,
 * whose data fork gets further allocation blocks.
 * Then coreresources_tree_links and resources_renamed_lookup (F-68, B4 batch 15), 2026-12-23: a new ID given with SetResInfo is saved.
 * Then lists_last_click_glue and intermediatelibs_struct_results (FBB-24, 68K calls with structure
 * results), 2026-12-23: one word in Lists and three DILs of IntermediateLibsBundle.
 * Then psmotherboard_gc_bat_supervisor (Beige G3 only), 2026-12-23: F-22's DBAT3 over Grand Central is no longer
 * readable or writable in user mode.
 * Then placeholder_panels_install, 2026-12-23, after batches 14 and 15: the 23 placeholder control panels.
 * Then small_panels_install, 2026-12-24: the nine working and partly working control panels.
 * Then hfsfs_gone_disk_unmount (plug and play, B4 2.10), 2026-12-23: a volume whose disk is gone can be put away.
 * Then inputdevices_removed_ends_plugin (B4 2.10), 2026-12-23: a removed input device's plug-in is ended and unloaded.
 * Then old_monitors_panel_remove, 2026-12-24: Apple's retired Monitors panel leaves the disk.
 * Then usb_family_install, 2026-12-24: the project's USB family, six new files.
 * Then palettes_unlock_ctable (F-74), 2026-12-24: one branch word in Palettes.
 * Then start_library_install, shutdown_warning_install and navigation_documents_folder (B4 batch 19 settings).
 * Then gx_window_clip_follows_visrgn (F-72), 2026-12-24: QuickDraw GX notices a changed window region when
 * it draws; appended code in GXCoreGraphics.
 * system_menus_add (HyperCard System menus) is built but deferred: not in the table.
 * Every op before them keeps the reference checkpoints; the frozen Python is no longer the whole
 * golden's reference.
 *
 * Divergences from the frozen Python (all documented):
 *  - ops 51-53 (add_vectors_file, add_gestalt_library, add_keepsake; 50-52 after batch 1,
 *    48-50 before it): the frozen tool writes the
 *    image to disk and runs hfsutils (hmount / hcopy -m / humount) on it; here hfs_hcopy.c
 *    reproduces the bytes that leaves, in memory. Paths the golden build never takes (a dirty or
 *    locked volume, B*-tree growth, extents-overflow records, an existing file of the same name,
 *    which hcopy would replace) die instead of being emulated. Malformed sibling resource forks
 *    die with a bounds message where the frozen slicing would truncate silently.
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

#include "coplandhost/cfmapp.h"
#include "coplandhost/buf.h"
#include "coplandhost/sha256.h"
#include "coplandhost/hfs.h"
#include "coplandhost/hfs_write.h"
#include "coplandhost/pef.h"
#include "coplandhost/rsrc.h"

#include "hfs_hcopy.h"
#include "resource_decompress_limits_blob.h" /* made by CMake from config/pef/canonical */
/* the placeholder control panels' descriptions, made here from the project's own table */
#include "../../../source/copland/system/placeholder_panels_table.h"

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

/* Zero-pads a rewritten fork up to its physical (allocated) length. Content longer than the
 * allocation can only come from a malformed catalog; refuse it instead of letting the pad length
 * wrap into a huge zero fill (code review A1-12, 2026-12-15; Claude, 2026-12-19). */
static void pad_to_physical(ch_buf *b, size_t physical, const char *what)
{
    if (b->len > physical)
        ch_die("%s: %lu bytes of content exceed the fork's %lu-byte allocation (malformed catalog?)", what,
               (unsigned long)b->len, (unsigned long)physical);
    ch_buf_zero(b, physical - b->len);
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

size_t ch_stage4b_test_pad_to_physical(size_t content_len, size_t physical)
{
    ch_buf b;
    size_t n;
    ch_buf_init(&b);
    ch_buf_zero(&b, content_len);
    pad_to_physical(&b, physical, "test fork");
    n = b.len;
    ch_buf_free(&b);
    return n;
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

/* Make room for a data fork of len bytes where its allocation blocks are too few: the last extent is
 * extended in place, or a further extent takes a run from the volume's allocation pointer (drAllocPtr) on,
 * as the File Manager allocates. Marks the blocks
 * in the volume bitmap, lowers drFreeBks, updates *ent and the catalog record in ct (written back by
 * install_d_fork). */
static int block_free(const ch_hfs *v, const uint8_t *vbm, uint32_t b)
{
    return b < v->dr_nm_al_blks && (vbm[b >> 3] & (0x80u >> (b & 7u))) == 0;
}

/* The same for either fork: rsrc picks the resource fork's lengths and extents. */
static void grow_fork(ch_buf *work, const ch_hfs *v, ch_hfs_file *ent, size_t len, ch_buf *ct, int rsrc)
{
    uint16_t *exts = rsrc ? ent->r_exts : ent->d_exts;
    uint32_t *py_len = rsrc ? &ent->r_py_len : &ent->d_py_len;
    const uint32_t block = v->dr_al_blk_siz;
    const size_t bm = (size_t)v->hfs_base + (size_t)v->dr_vbm_st * 512u;
    const size_t rec = (size_t)ent->leaf_node * 512u + ent->data_off;
    uint32_t have = (rsrc ? ent->r_py_len : ent->d_py_len) / block, want = (uint32_t)((len + block - 1u) / block);
    uint32_t add, first, run, b, k, n = 0, used = 0, freebks;
    uint8_t *vbm, *mdb;
    unsigned i;

    if (want <= have)
        return;
    add = want - have;
    while (used < 3u && exts[2u * used + 1u] != 0)
        n += exts[2u * used++ + 1u];
    if (used == 0 || n != have || rec + (rsrc ? 98u : 86u) > ct->len || bm + (v->dr_nm_al_blks + 7u) / 8u > work->len)
        ch_die("unexpected file layout; cannot enlarge the fork");
    vbm = work->p + bm;
    mdb = work->p + v->hfs_base + 1024;
    freebks = ch_rd16(mdb + 34);
    if (add > freebks)
        ch_die("no room on the disk to enlarge the fork");
    first = (uint32_t)exts[2u * used - 2u] + exts[2u * used - 1u];
    for (run = 0; run < add && block_free(v, vbm, first + run); run++)
        ;
    if (run == add) {
        exts[2u * used - 1u] = (uint16_t)(exts[2u * used - 1u] + add);
    } else {
        if (used == 3u)
            ch_die("no free extent to enlarge the fork");
        /* from the allocation pointer to the end, then from block 0; a run does not wrap */
        for (b = ch_rd16(mdb + 16), k = 0, run = 0; k < v->dr_nm_al_blks + add && run < add; k++, b++) {
            if (b >= v->dr_nm_al_blks) {
                b = 0;
                run = 0;
            }
            run = block_free(v, vbm, b) ? run + 1u : 0u;
        }
        if (run < add)
            ch_die("no free run of blocks to enlarge the fork");
        first = b - add;
        exts[2u * used] = (uint16_t)first;
        exts[2u * used + 1u] = (uint16_t)add;
    }
    for (b = first; b < first + add; b++)
        vbm[b >> 3] = (uint8_t)(vbm[b >> 3] | (0x80u >> (b & 7u)));
    ch_wr16(mdb + 34, (uint16_t)(freebks - add));
    *py_len = want * block;
    ch_wr32(ct->p + rec + (rsrc ? 40u : 30u), *py_len);
    for (i = 0; i < 6u; i++)
        ch_wr16(ct->p + rec + (rsrc ? 86u : 74u) + 2u * i, exts[i]);
}

static void grow_data_fork(ch_buf *work, const ch_hfs *v, ch_hfs_file *ent, size_t len, ch_buf *ct)
{
    grow_fork(work, v, ent, len, ct, 0);
}

static void grow_rsrc_fork(ch_buf *work, const ch_hfs *v, ch_hfs_file *ent, size_t len, ch_buf *ct)
{
    grow_fork(work, v, ent, len, ct, 1);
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
#define HFSFS_ASM_MAXW 640u
#define HFSFS_ASM_MAXFIX 192u
enum { L_P2_BACK, L_P3_LOOP, L_P3_NEXT, L_P3_OUT, L_P4_LOOP, L_P4_NEXT,
       L_UM_SAME, L_UM_FREE, L_UM_SLOT, L_UM_POP, L_UM_OUT, L_UM_HIT, L_UM_FORGET, L_UM_DONE,
       L_RM_CLOSE, L_RM_FLUSH, L_RM_TYPE, L_RM_ENTRY, L_RM_NEXT, L_RM_NEXTTYPE, L_RM_UPDATE, L_RM_OUT,
       L_RN_FIRST, L_RN_LAST = L_RN_FIRST + 63,
       L_UM_LABELS };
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
    uint32_t    lab[L_UM_LABELS];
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

/* frozen pef_nil_out_guard: make the function at code+entry treat NIL output-pointer arguments
 * (in regs[]) as pointers to private zero-initialized scratch words (the data section grows by
 * 4 bytes per register), so its stores through them no longer land on 68K low memory $0000. The
 * first instruction (mflr r0) becomes a branch to a stub that substitutes the pointers and
 * continues at entry+4; the stub is 8 words for two registers, keeping the container 16-byte
 * aligned. *out receives the new PEF, *stub the stub's code-section offset, *slot the first
 * scratch word's data-section offset. */
static void pef_nil_out_guard(const uint8_t *pef, size_t len, uint32_t entry,
                              const uint32_t *regs, size_t n_regs,
                              ch_buf *out, uint32_t *stub, uint32_t *slot)
{
    ch_pef p;
    ch_buf code, data_grown, words, grown;
    uint32_t toc, stub_at, start, code_off, i;

    ch_pef_open(pef, len, 0, &p);
    ch_pef_section_image(&p, 0, &code); /* frozen code = pef_dump.section_image(old, 0) */
    if ((size_t)entry + 4 > code.len || ch_rd32(code.p + entry) != 0x7C0802A6u)
        ch_die("code+0x%x does not start with mflr r0", entry);
    toc = ch_pef_fragment_toc(&p);
    ch_pef_close(&p);
    stub_at = (uint32_t)code.len; /* the stub is appended at the end of the code section */
    ch_buf_free(&code);
    pef_grow_data_zero_fill(pef, len, (uint32_t)(4 * n_regs), &data_grown, slot);
    ch_buf_init(&words);
    for (i = 0; i < n_regs; i++) {
        ch_buf_u32(&words, ch_ppc_cmpwi(regs[i], 0));
        ch_buf_u32(&words, 0x40820008u); /* bne +8: a real pointer stays a pointer */
        ch_buf_u32(&words, ch_ppc_addi(regs[i], 2, (int)(*slot + 4 * i - toc)));
    }
    ch_buf_u32(&words, 0x7C0802A6u); /* mflr r0 (the replaced instruction) */
    ch_buf_u32(&words, ch_ppc_branch(stub_at + (uint32_t)words.len, entry + 4, 0));
    ch_pef_grow_code_section(data_grown.p, data_grown.len, words.p, words.len, &grown, &start);
    ch_buf_free(&words);
    ch_buf_free(&data_grown);
    if (start != stub_at)
        ch_die("code growth offset mismatch");
    code_off = ch_rd32(grown.p + 40 + 20); /* section-0 container offset */
    ch_buf_init(out);
    ch_buf_reserve(out, grown.len);
    ch_buf_put(out, grown.p, grown.len);
    ch_buf_free(&grown);
    ch_wr32(out->p + code_off + entry, ch_ppc_branch(entry, stub_at, 0));
    *stub = stub_at;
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

/* ------------------------------------------------------------------ aelib_coercion_fix
 * (MacDraw Pro second launch, 2026-12-03, owner-approved; frozen install_aelib_coercion_fix).
 * One word in AppleEventsLib: the CAEInstallCoercionHandler stub check at code+0x5C00 — "the
 * existing entry is not our classic stub" — retargets to the allocate-and-install path at
 * code+0x5C40, so an existing non-stub default coercion entry is replaced with a new
 * {handler, refcon, flag} record (as AEInstallCoercionHandler does on System 7.5.5) instead of
 * being written through that entry's refcon (NIL for the Blue Box's native 'alis' -> 'fss '
 * coercion, which destroyed 68K low memory $0000-$0008 and the bus-error vector). Same-size
 * fork patch: the frozen install does not touch the catalog. */

#define AELIB_PATH ":System Libraries:AppleEventsBundle:AppleEventsLib"
#define AELIB_SHA256 "c78dda584b9e8ef63a4c7a7756146593b79b8f6c1183ce34689fccba37062880" /* D11E4 original */
#define AELIB_STUB_CHECK 0x5C00    /* _eCAEInstallCoercionHandler: bne cr1 (existing entry is not our stub) */
#define AELIB_ALLOCATE_PATH 0x5C40 /* ... AEAllocate('thnk', 0, 12): new record, then AEInstallDefaultCoercion */

static void apply_aelib_coercion_fix(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                     const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, AELIB_PATH);
    ch_buf old, new_pef, padded;
    char sha[65];
    size_t at;

    (void)in;
    (void)ct; /* the fork size does not change, so the frozen install leaves the catalog alone */
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, AELIB_SHA256) != 0)
        ch_die("AppleEventsLib is not the known D11E4 original; refusing the coercion fix");
    at = (size_t)ch_rd32(old.p + 40 + 20) + AELIB_STUB_CHECK; /* section-0 container offset */
    if (at + 4 > old.len || ch_rd32(old.p + at) != 0x40860008u)
        ch_die("unexpected CAEInstallCoercionHandler stub check");
    ch_buf_init(&new_pef);
    ch_buf_reserve(&new_pef, old.len);
    ch_buf_put(&new_pef, old.p, old.len);
    ch_buf_free(&old);
    /* bne cr1, code+0x5C40 (allocate-and-install path) */
    ch_wr32(new_pef.p + at, 0x40860000u | ((AELIB_ALLOCATE_PATH - AELIB_STUB_CHECK) & 0xFFFC));
    ch_buf_init(&padded);
    ch_buf_put(&padded, new_pef.p, new_pef.len);
    pad_to_physical(&padded, ent->d_py_len, "AppleEventsLib");
    ch_hfs_write_fork(v, work, ent->d_exts, padded.p, padded.len);
    ch_buf_free(&padded);
    ch_buf_free(&new_pef);
}

/* ------------------------------------------------------------------ mixedmode_zero_fill
 * (D4, MacDraw Pro first launch, owner-approved 2026-12-03; frozen install_mixedmode_zero_fill).
 * D11E4's MixedMode fills the words just below the stack pointer with the debug patterns
 * 0xCCCCCCCC (68K -> native switch) and 0xDDDDDDDD / 0xDEADBEEF (native -> 68K). The Blue Box's
 * 68K stack is that stack, so a classic program that reads a function result its callee never
 * wrote gets 0xCCCCCCCC (MacDraw Pro: _HGetState on it). The three words are only ever stored as
 * fill, never compared; they become 0. The pattern is stored literally in the pattern-initialized
 * data, so the 12 bytes change in place. Same-size fork patch: the frozen install does not touch
 * the catalog. */

#define MIXEDMODE_PATH ":System Libraries:68kEnvironment:MixedMode"
#define MIXEDMODE_SHA256 "76d299be8556c8b2aaec0cdac12f0c63d36c012ad219959799994075b68addf2" /* D11E4 original */
/* data+0xF4: the debug fill words */
static const uint8_t mixedmode_fill[12] = {
    0xCC, 0xCC, 0xCC, 0xCC, 0xDD, 0xDD, 0xDD, 0xDD, 0xDE, 0xAD, 0xBE, 0xEF
};

static void apply_mixedmode_zero_fill(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                      const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, MIXEDMODE_PATH);
    ch_buf old, new_pef, padded;
    char sha[65];
    size_t at;

    (void)in;
    (void)ct; /* the fork size does not change, so the frozen install leaves the catalog alone */
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, MIXEDMODE_SHA256) != 0)
        ch_die("MixedMode is not the known D11E4 original; refusing the D4 fill change");
    if (count_occ(old.p, old.len, mixedmode_fill, sizeof mixedmode_fill) != 1)
        ch_die("MixedMode debug fill not found exactly once");
    at = find_first(old.p, old.len, mixedmode_fill, sizeof mixedmode_fill);
    ch_buf_init(&new_pef);
    ch_buf_reserve(&new_pef, old.len);
    ch_buf_put(&new_pef, old.p, old.len);
    ch_buf_free(&old);
    memset(new_pef.p + at, 0, sizeof mixedmode_fill);
    ch_buf_init(&padded);
    ch_buf_put(&padded, new_pef.p, new_pef.len);
    pad_to_physical(&padded, ent->d_py_len, "MixedMode");
    ch_hfs_write_fork(v, work, ent->d_exts, padded.p, padded.len);
    ch_buf_free(&padded);
    ch_buf_free(&new_pef);
}

/* ------------------------------------------------------------------ textcommon_nil_out_guard
 * (D4, owner-approved 2026-12-03; frozen install_textcommon_nil_out_guard). TextCommon's
 * VerifyScriptInfoParams stores its results through its two output pointers (r8, r9)
 * unconditionally. RevertLocaleIdentifierToScriptInfo passes NIL for the ones its caller did not
 * ask for, so every application launch wrote a zero halfword onto 68K low memory $0000
 * (VERIFIED, DingusPPC store watch). NIL outputs now go to private scratch words. */

#define TEXTCOMMON_PATH ":System Libraries:TextCommon"
#define TEXTCOMMON_SHA256 "c2900ff6bf387d0840ccc077387ce718b7f7a2d10a3e5bd37b9a10f9a1d9bb8a" /* D11E4 original */
#define TEXTCOMMON_VERIFY_SCRIPT_INFO 0x208u /* VerifyScriptInfoParams(ctx, script, lang, region, font, *lang, *script) */

static void apply_textcommon_nil_out_guard(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                           const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, TEXTCOMMON_PATH);
    ch_buf old, new_pef;
    char sha[65];
    static const uint32_t out_regs[2] = { 8u, 9u }; /* the two output pointers */
    uint32_t stub, slot;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, TEXTCOMMON_SHA256) != 0)
        ch_die("TextCommon is not the known D11E4 original; refusing the NIL-output guard");
    pef_nil_out_guard(old.p, old.len, TEXTCOMMON_VERIFY_SCRIPT_INFO, out_regs, 2, &new_pef, &stub,
                      &slot);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "TextCommon", &new_pef, ct);
    ch_buf_free(&new_pef);
}

/* ------------------------------------------------------------------ menus_nil_out_guard / menus_mdef0_menuproc
 * (ops 29-30; frozen install_menus_nil_out_guard / install_menus_mdef0_menuproc). Menus is member 1
 * of the MenusBundle cfrg (data-fork offset 0x1F0, length 0x1FF90), so when the member's PEF
 * fragment grows the members after it move down by the growth: the cfrg member table is edited in
 * place in the resource fork, then both forks and the catalog filLgLen go back. Op 29 (D4,
 * owner-approved 2026-12-03): Menus' PtInMenus stores the menu and item it finds through its two
 * output pointers and its caller passes NIL for the item, so menu tracking wrote item numbers
 * (0-3) onto 68K low memory $0000 (VERIFIED, DingusPPC store watch, code+0xF460); NIL outputs now
 * go to private scratch words. Op 30 (FBB-5, owner-approved 2026-12-04, "GetMenu + NewMenu"): on
 * System 7.5.5 a standard menu's menuProc is the handle of the System file's 'MDEF' 0 resource,
 * both for GetMenu and for NewMenu. Copland's GetMenu skips InstallMenuDefinitions when the 'MENU'
 * resource says MDEF 0 (menuProc word 0) and NewMenu never sets one, so menuProc stays nil and
 * HyperCard 2.3 (which inserts only menus with a non-nil menuProc) lost all its menus but Tools.
 * GetMenu's menuProc == 0 branch now goes to its own InstallMenuDefinitions(menu, 'MDEF', 0, 0)
 * call, and NewMenu makes the same call before setting the title. Op 30 runs after op 29 (same
 * member). */

#define MENUSBUNDLE_PATH ":System Libraries:MenusBundle"
#define MENUSBUNDLE_SHA256 "5cce5056560c4a2bf4d44e6edc1fb582afded65dbc4022f1b346c58a45eb931c" /* D11E4 original */
#define MENUSBUNDLE_D4_SHA256 "d8f05dbe44fbba474dfce36c70af7fc589a7713398db1c251531c542b0ef92ae" /* D11E4 + op 29 */
#define MENUS_MEMBER 1u           /* cfrg member 'Menus' */
#define MENUS_PT_IN_MENUS 0xF1E0u /* _ePtInMenus(pt, MenuRef *menu, short *item) */
/* op 30 sites (FBB-5) */
#define MENUS_GETMENU_NIL_PROC 0x13208u       /* _eGetMenu: beq <skip> when the 'MENU' resource's menuProc word is 0 */
#define MENUS_GETMENU_INSTALL 0x132A4u        /* _eGetMenu: InstallMenuDefinitions(menu, 'MDEF', id, 0) */
#define MENUS_NEWMENU_SITE 0x12FC4u           /* _eNewMenu: lwz r3,0x38(r1) (menu), before SetMenuItemText(menu, 0, title) */
#define MENUS_INSTALL_MENU_DEFINITIONS 0x948u /* InstallMenuDefinitions(menu, defType, defID, 0): menuProc = def handle */

typedef struct {
    size_t p;     /* position of the member entry in the resource fork, for in-place editing */
    uint32_t off; /* data-fork offset of the member */
    uint32_t ln;  /* member length */
} ch_menus_member;

/* frozen _cfrg_members: locate 'cfrg' 0 in a resource fork; *out receives a malloc'd member table
 * in member order (the caller frees it). Returns the member count. */
static size_t cfrg_members(const uint8_t *rsrc, size_t len, ch_menus_member **out)
{
    uint32_t doff = ch_rd32(rsrc);
    uint32_t moff = ch_rd32(rsrc + 4);
    uint32_t mlen = ch_rd32(rsrc + 12);
    const uint8_t *m;
    uint32_t tlo, nres, k;
    size_t i;
    ch_menus_member *mem;

    if ((size_t)moff + mlen > len)
        ch_die("resource map runs past the end of the resource fork");
    if (mlen < 26)
        ch_die("resource map is too short for its type-list offset");
    m = rsrc + moff;
    tlo = ch_rd16(m + 24);
    if ((size_t)tlo + 2 > mlen)
        ch_die("resource map type list runs past the end of the map");
    nres = ch_rd16(m + tlo);
    for (k = 0; k <= nres; k++) {
        size_t e = (size_t)tlo + 2 + (size_t)k * 8;
        int16_t rid;
        uint32_t ro, attr_off, n, p;
        if (e + 8 > mlen)
            ch_die("resource map type entry runs past the end of the map");
        if (ch_rd32(m + e) != 0x63667267u) /* 'cfrg' */
            continue;
        ro = ch_rd16(m + e + 6);
        if ((size_t)tlo + ro + 8 > mlen)
            ch_die("cfrg resource header runs past the end of the map");
        rid = (int16_t)ch_rd16(m + tlo + ro);
        if (rid != 0)
            ch_die("expected cfrg 0");
        attr_off = ch_rd32(m + tlo + ro + 4);
        p = doff + (attr_off & 0xFFFFFF) + 4; /* cfrg body */
        if ((size_t)p + 32 > len)
            ch_die("cfrg body runs past the end of the resource fork");
        n = ch_rd32(rsrc + p + 28);
        mem = (ch_menus_member *)ch_xmalloc_array(n, sizeof *mem);
        p += 32;
        for (i = 0; i < n; i++) {
            if ((size_t)p + 42 > len)
                ch_die("cfrg member entry runs past the end of the resource fork");
            mem[i].p = p;
            mem[i].off = ch_rd32(rsrc + p + 24);
            mem[i].ln = ch_rd32(rsrc + p + 28);
            p += ch_rd16(rsrc + p + 40);
        }
        *out = mem;
        return (size_t)n;
    }
    ch_die("no cfrg resource"); /* noreturn: no return statement needed (MSVC C4702) */
}

/* frozen _ppc_bc: conditional branch (no link) from here to target; bo_bi selects the condition.
 * Dies if the displacement is not a multiple of 4 or does not fit the 16-bit signed field. */
static uint32_t pef_ppc_bc(uint32_t here, uint32_t target, uint32_t bo_bi)
{
    int32_t disp = (int32_t)(target - here);
    if ((disp & 3) || disp < -0x8000 || disp >= 0x8000)
        ch_die("bc displacement out of range");
    return bo_bi | ((uint32_t)disp & 0xFFFCu);
}

/* frozen _menus_newmenu_stub: NewMenu's menu gets the standard menu definition the way GetMenu
 * gives it to an MDEF 0 menu: InstallMenuDefinitions(menu, 'MDEF', 0, 0), then r3 = menu (the
 * replaced instruction). 16 words. */
static void menus_newmenu_stub(uint32_t stub, ch_buf *out)
{
    ch_buf_init(out);
    ch_buf_reserve(out, 64);
    ch_buf_u32(out, 0x7C0802A6u); /* mflr r0 */
    ch_buf_u32(out, 0x90010008u); /* stw r0,8(r1) */
    ch_buf_u32(out, 0x9421FFC0u); /* stwu r1,-0x40(r1) */
    ch_buf_u32(out, 0x80610078u); /* lwz r3,0x78(r1) (the caller's 0x38(r1): the menu) */
    ch_buf_u32(out, 0x3C804D44u); /* lis r4,'MD' */
    ch_buf_u32(out, 0x60844546u); /* ori r4,r4,'EF' */
    ch_buf_u32(out, 0x38A00000u); /* li r5,0 */
    ch_buf_u32(out, 0x38C00000u); /* li r6,0 */
    ch_buf_u32(out, ch_ppc_branch(stub + 32, MENUS_INSTALL_MENU_DEFINITIONS, 1));
    ch_buf_u32(out, 0x80610078u); /* lwz r3,0x78(r1) */
    ch_buf_u32(out, 0x38210040u); /* addi r1,r1,0x40 */
    ch_buf_u32(out, 0x80010008u); /* lwz r0,8(r1) */
    ch_buf_u32(out, 0x7C0803A6u); /* mtlr r0 */
    ch_buf_u32(out, CH_PPC_BLRR);
    ch_buf_u32(out, 0x60000000u); /* nop */
    ch_buf_u32(out, 0x60000000u); /* nop */
}

/* frozen menus_mdef0_menuproc_pef: FBB-5 transform on the (D4-guarded) Menus fragment. *out
 * receives the new fragment, *stub_out the NewMenu stub's code-section offset. */
static void menus_mdef0_menuproc_pef(const uint8_t *frag, size_t len, ch_buf *out, uint32_t *stub_out)
{
    static const uint8_t pat_getmenu_nil[20] = {
        0x90, 0xa1, 0x00, 0x4c, 0x80, 0xc1, 0x00, 0x4c, 0x28, 0x06, 0x00, 0x00,
        0x41, 0x82, 0x00, 0xb8, 0x80, 0x61, 0x00, 0x4c
    };
    static const uint8_t pat_getmenu_install[24] = {
        0x80, 0x61, 0x00, 0x38, 0xa8, 0xa1, 0x00, 0x4c, 0x38, 0x80, 0x45, 0x46,
        0x3c, 0x84, 0x4d, 0x44, 0x38, 0xc0, 0x00, 0x00, 0x4b, 0xfe, 0xd6, 0x91
    };
    static const uint8_t pat_newmenu_site[20] = {
        0x80, 0x61, 0x00, 0x38, 0x38, 0x80, 0x00, 0x00, 0x7c, 0x84, 0x07, 0x34,
        0x80, 0xa1, 0x00, 0x5c, 0x48, 0x00, 0x55, 0xa1
    };
    static const uint8_t pat_imd_prologue[12] = {
        0x7c, 0x08, 0x02, 0xa6, 0x90, 0x01, 0x00, 0x08, 0x94, 0x21, 0xff, 0xb0
    };
    ch_pef p;
    ch_buf code, words, grown;
    uint32_t stub, start, code_off;

    ch_pef_open(frag, len, 0, &p);
    ch_pef_section_image(&p, 0, &code); /* frozen code = pef_dump.section_image(frag, 0) */
    ch_pef_close(&p);
    if ((size_t)MENUS_GETMENU_NIL_PROC + 8 > code.len ||
        memcmp(code.p + MENUS_GETMENU_NIL_PROC - 12, pat_getmenu_nil, sizeof pat_getmenu_nil) != 0)
        ch_die("unexpected _eGetMenu bytes at the menuProc == 0 test");
    if ((size_t)MENUS_GETMENU_INSTALL + 0x18 > code.len ||
        memcmp(code.p + MENUS_GETMENU_INSTALL, pat_getmenu_install, sizeof pat_getmenu_install) != 0)
        ch_die("unexpected _eGetMenu bytes at the InstallMenuDefinitions call");
    if ((size_t)MENUS_NEWMENU_SITE + 20 > code.len ||
        memcmp(code.p + MENUS_NEWMENU_SITE, pat_newmenu_site, sizeof pat_newmenu_site) != 0)
        ch_die("unexpected _eNewMenu bytes before SetMenuItemText");
    if ((size_t)MENUS_INSTALL_MENU_DEFINITIONS + 12 > code.len ||
        memcmp(code.p + MENUS_INSTALL_MENU_DEFINITIONS, pat_imd_prologue, sizeof pat_imd_prologue) != 0)
        ch_die("unexpected InstallMenuDefinitions prologue");
    stub = (uint32_t)code.len; /* the stub is appended at the end of the code section */
    ch_buf_free(&code);
    menus_newmenu_stub(stub, &words);
    ch_pef_grow_code_section(frag, len, words.p, words.len, &grown, &start);
    ch_buf_free(&words);
    if (start != stub)
        ch_die("code growth offset mismatch");
    ch_buf_init(out);
    ch_buf_reserve(out, grown.len);
    ch_buf_put(out, grown.p, grown.len);
    ch_buf_free(&grown);
    code_off = ch_rd32(out->p + 40 + 20); /* section-0 container offset */
    ch_wr32(out->p + code_off + MENUS_GETMENU_NIL_PROC,
            pef_ppc_bc(MENUS_GETMENU_NIL_PROC, MENUS_GETMENU_INSTALL, 0x41820000u));
    ch_wr32(out->p + code_off + MENUS_NEWMENU_SITE, ch_ppc_branch(MENUS_NEWMENU_SITE, stub, 1));
    *stub_out = stub;
}

/* Shared tail for the two MenusBundle member installs (frozen cfrg edit + write_fork x3 + catalog
 * filLgLen): the Menus cfrg member grew by `grow`, so its length field takes the new length and
 * every member after it shifts by grow; then the grown data fork, the edited resource fork and the
 * catalog go back. `new_pef` and `rsrc` are consumed. */
static void install_menus_growth(ch_buf *work, ch_hfs *v, const ch_hfs_file *ent,
                                 const ch_menus_member *members, size_t n_members, uint32_t m_off,
                                 uint32_t grow, ch_buf *new_pef, ch_buf *rsrc, ch_buf *ct)
{
    ch_buf padded;
    size_t i, dlen_off;
    uint32_t new_len = (uint32_t)new_pef->len;

    for (i = 0; i < n_members; i++) {
        if (i == MENUS_MEMBER)
            ch_wr32(rsrc->p + members[i].p + 28, members[i].ln + grow);
        else if (members[i].off > m_off)
            ch_wr32(rsrc->p + members[i].p + 24, members[i].off + grow);
    }
    if (new_len > ent->d_py_len)
        ch_die("MenusBundle grows to %lu B, beyond its %u B allocation", (unsigned long)new_len,
               ent->d_py_len);
    ch_buf_init(&padded);
    ch_buf_put(&padded, new_pef->p, new_pef->len);
    ch_buf_zero(&padded, ent->d_py_len - new_pef->len);
    ch_hfs_write_fork(v, work, ent->d_exts, padded.p, padded.len);
    ch_buf_free(&padded);
    ch_buf_free(new_pef);
    ch_buf_init(&padded);
    ch_buf_put(&padded, rsrc->p, rsrc->len);
    pad_to_physical(&padded, ent->r_py_len, "MenusBundle resource fork");
    ch_hfs_write_fork(v, work, ent->r_exts, padded.p, padded.len);
    ch_buf_free(&padded);
    ch_buf_free(rsrc);
    dlen_off = (size_t)ent->leaf_node * 512 + ent->data_off + 26;
    if (dlen_off + 4 > ct->len)
        ch_die("catalog record runs past the end of the catalog fork");
    ch_wr32(ct->p + dlen_off, new_len);
    ch_hfs_write_fork(v, work, v->ct_exts, ct->p, ct->len);
}

static void apply_menus_nil_out_guard(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                      const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, MENUSBUNDLE_PATH);
    ch_buf old, rsrc, frag, new_frag, new;
    ch_menus_member *members;
    size_t n_members, m_off, m_len, grow;
    char sha[65];
    static const uint32_t out_regs[2] = { 4u, 5u }; /* the two output pointers of _ePtInMenus */
    uint32_t stub, slot;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, MENUSBUNDLE_SHA256) != 0)
        ch_die("MenusBundle is not the known D11E4 original; refusing the NIL-output guard");
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    n_members = cfrg_members(rsrc.p, rsrc.len, &members);
    if (n_members <= MENUS_MEMBER)
        ch_die("MenusBundle has no Menus cfrg member");
    m_off = members[MENUS_MEMBER].off;
    m_len = members[MENUS_MEMBER].ln;
    if ((size_t)m_off + m_len > old.len)
        ch_die("Menus member runs past the end of the data fork");
    frag.p = old.p + m_off;
    frag.len = m_len;
    pef_nil_out_guard(frag.p, frag.len, MENUS_PT_IN_MENUS, out_regs, 2, &new_frag, &stub, &slot);
    grow = (uint32_t)(new_frag.len - frag.len);
    if (grow % 16)
        ch_die("Menus member must grow by a multiple of 16 bytes");
    ch_buf_init(&new);
    ch_buf_reserve(&new, old.len + grow);
    ch_buf_put(&new, old.p, m_off);
    ch_buf_put(&new, new_frag.p, new_frag.len);
    ch_buf_put(&new, old.p + m_off + m_len, old.len - m_off - m_len);
    ch_buf_free(&old);
    ch_buf_free(&new_frag);
    install_menus_growth(work, v, ent, members, n_members, (uint32_t)m_off, (uint32_t)grow, &new, &rsrc, ct);
    free(members);
}

static void apply_menus_mdef0_menuproc(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                       const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, MENUSBUNDLE_PATH);
    ch_buf old, rsrc, frag, new_frag, new;
    ch_menus_member *members;
    size_t n_members, m_off, m_len, grow;
    char sha[65];
    uint32_t stub;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, MENUSBUNDLE_D4_SHA256) != 0)
        ch_die("MenusBundle is not D11E4 + the D4 PtInMenus guard; refusing the FBB-5 menuProc fix");
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    n_members = cfrg_members(rsrc.p, rsrc.len, &members);
    if (n_members <= MENUS_MEMBER)
        ch_die("MenusBundle has no Menus cfrg member");
    m_off = members[MENUS_MEMBER].off;
    m_len = members[MENUS_MEMBER].ln;
    if ((size_t)m_off + m_len > old.len)
        ch_die("Menus member runs past the end of the data fork");
    frag.p = old.p + m_off;
    frag.len = m_len;
    menus_mdef0_menuproc_pef(frag.p, frag.len, &new_frag, &stub);
    grow = (uint32_t)(new_frag.len - frag.len);
    if (grow % 16)
        ch_die("Menus member must grow by a multiple of 16 bytes");
    ch_buf_init(&new);
    ch_buf_reserve(&new, old.len + grow);
    ch_buf_put(&new, old.p, m_off);
    ch_buf_put(&new, new_frag.p, new_frag.len);
    ch_buf_put(&new, old.p + m_off + m_len, old.len - m_off - m_len);
    ch_buf_free(&old);
    ch_buf_free(&new_frag);
    install_menus_growth(work, v, ent, members, n_members, (uint32_t)m_off, (uint32_t)grow, &new, &rsrc, ct);
    free(members);
}

/* ------------------------------------------------------------------ menus_divider_leading_hyphen
 * (FBB-18, owner decision 2026-12-20, fix A; see documentation/research/findings/
 * HyperCard_Menu_Dividers_2026-12-20.md). D11E4's Menu Manager treats a classic menu item as a
 * divider only when its Pascal string is exactly "-": every test loads the length byte and the first
 * character as one halfword (lhz) and compares it with 0x012D. HyperCard 2.3 names its dividers
 * "-1", "-2", ..., so they have length 2, are typed as ordinary text and draw as grey "-1" rows,
 * where System 7.5.5 draws divider lines. This op makes the four tests look at the first character
 * only (lbz rX,1(rY) / cmpwi rX,0x2d), so any item whose text begins with a hyphen is a divider, as
 * on 7.5.5. Each site stays two words and the member keeps its size: eight words in place, no stub.
 * The sites, as Menus code-section offsets (D11E4 has the same bytes there, VERIFIED):
 *   +0x1AD0  GetClassicMenuStandardCollectionItems  (the item's kind becomes 'dvdr')
 *   +0x3E9C  _eSetMenuItemText                      (the item is disabled)
 *   +0x55EC  _eGetMenuItemType (MenuAccessors.c)    (returns 'dvdr', so CoreMenu draws a line)
 *   +0x6578  InsertMenuItemInternal                 (the new item is disabled; 20(r6) -> 21(r6))
 * _eSetMenuItemType (+0x5390, li r5,0x12d, which writes "-" into an item set to 'dvdr') is left
 * alone. Known edge case: an empty item text with icon number 45 now also counts as a divider,
 * because the byte after an empty string is the icon field (whether 7.5.5 checks the length is
 * UNKNOWN). DEVIATION from D11E4. Runs after ops 29-30 (the same member, same size); it pins the
 * data fork and the resource fork exactly as op 30 leaves them and refuses any other bytes. */
#define MENUSBUNDLE_D5_SHA256 "e728f5afe390aa396d985561aa3e8bd66c6d98a6f4ea90d101de5c3d97a4c432"      /* D11E4 + ops 29-30 (data fork) */
#define MENUSBUNDLE_D5_RSRC_SHA256 "60e2bdbd7d0f1f501e60b8a0e06526d05df4824898b2ff9974b71794b1076958" /* D11E4 + ops 29-30 (resource fork, cfrg edited) */
#define MENUS_DIVIDER_SITES 4u

static const struct {
    uint32_t off;
    uint32_t before[2];
    uint32_t after[2];
} menus_divider_sites[MENUS_DIVIDER_SITES] = {
    { 0x1AD0u, { 0xA0830000u, 0x2C04012Du }, { 0x88830001u, 0x2C04002Du } },
    { 0x3E9Cu, { 0xA0830000u, 0x2C04012Du }, { 0x88830001u, 0x2C04002Du } },
    { 0x55ECu, { 0xA0A40000u, 0x2C05012Du }, { 0x88A40001u, 0x2C05002Du } },
    { 0x6578u, { 0xA1060014u, 0x2C88012Du }, { 0x89060015u, 0x2C88002Du } },
};

/* Patch the Menus member [m_off, m_off+m_len) of `old` into *out (same length). */
static void menus_divider_fork(const ch_buf *old, size_t m_off, size_t m_len, const char *expect_sha256,
                               ch_buf *out)
{
    char sha[65];
    uint32_t code_off, code_len;
    size_t k;

    ch_sha256_hex(old->p, old->len, sha);
    if (strcmp(sha, expect_sha256) != 0)
        ch_die("MenusBundle is not D11E4 + the D4 guard + the FBB-5 menuProc fix; refusing the FBB-18 "
               "divider patch");
    if (m_off + m_len > old->len || m_len < 68)
        ch_die("Menus member runs past the end of the data fork");
    code_off = ch_rd32(old->p + m_off + 40 + 20); /* section-0 container offset */
    code_len = ch_rd32(old->p + m_off + 40 + 16); /* section-0 container length */
    for (k = 0; k < MENUS_DIVIDER_SITES; k++) {
        const uint8_t *s;
        if ((size_t)code_off + menus_divider_sites[k].off + 8 > m_len ||
            menus_divider_sites[k].off + 8 > code_len)
            ch_die("unexpected Menus bytes at code+0x%x (past the code section)",
                   (unsigned)menus_divider_sites[k].off);
        s = old->p + m_off + code_off + menus_divider_sites[k].off;
        if (ch_rd32(s) != menus_divider_sites[k].before[0] || ch_rd32(s + 4) != menus_divider_sites[k].before[1])
            ch_die("unexpected Menus bytes at code+0x%x", (unsigned)menus_divider_sites[k].off);
    }
    ch_buf_init(out);
    ch_buf_put(out, old->p, old->len);
    for (k = 0; k < MENUS_DIVIDER_SITES; k++) {
        uint8_t *s = out->p + m_off + code_off + menus_divider_sites[k].off;
        ch_wr32(s, menus_divider_sites[k].after[0]);
        ch_wr32(s + 4, menus_divider_sites[k].after[1]);
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_menus_divider_patch(const ch_buf *fork, size_t m_off, size_t m_len,
                                         const char *sha_override, ch_buf *out)
{
    menus_divider_fork(fork, m_off, m_len, sha_override ? sha_override : MENUSBUNDLE_D5_SHA256, out);
}
#endif

static void apply_menus_divider_leading_hyphen(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                               const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, MENUSBUNDLE_PATH);
    ch_buf old, rsrc, new;
    ch_menus_member *members;
    size_t n_members;
    char sha[65];

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    ch_sha256_hex(rsrc.p, rsrc.len, sha);
    if (strcmp(sha, MENUSBUNDLE_D5_RSRC_SHA256) != 0)
        ch_die("MenusBundle's resource fork is not D11E4 + ops 29-30; refusing the FBB-18 divider patch");
    n_members = cfrg_members(rsrc.p, rsrc.len, &members);
    if (n_members <= MENUS_MEMBER)
        ch_die("MenusBundle has no Menus cfrg member");
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    menus_divider_fork(&old, members[MENUS_MEMBER].off, members[MENUS_MEMBER].ln, MENUSBUNDLE_D5_SHA256, &new);
    ch_buf_free(&old);
    ch_buf_free(&rsrc);
    install_d_fork(work, v, ent, "MenusBundle", &new, ct);
    ch_buf_free(&new);
    free(members);
}

/* ------------------------------------------------------------------ memory_handle_check
 * (op 31; frozen memory_handle_check_pef / install_memory_handle_check). FBB-5 (owner-approved
 * 2026-12-04, "GetHandleHeap check"): HyperCard 2.3 builds fake handles for its definition
 * procedures (windowDefProc = address of a global that points at a routine descriptor), and
 * Copland's Window Manager calls HGetState/HLock/HSetState on windowDefProc. System 7.5.5's Memory
 * Manager does not validate handles; Copland's debug Memory library looks the block up
 * (GetHandleHeap -> IsHandleFree reads the master-pointer block header) and faults on the fake
 * handle. Before the lookup, each of the 12 handle calls checks that the handle is a real master
 * pointer of a real heap; if it is not, the call does nothing and returns noErr (HGetState 0,
 * GetHandleSize 0, HandleZone TheZone). */

#define MEMORY_PATH ":System Libraries:Memory"
#define MEMORY_SHA256 "04d02601ae7e2a072fec2f75c5cb89f4f60df538d8bc14fe2d1cf7c8e00ba175" /* D11E4 original */
#define MEMORY_GET_HANDLE_HEAP 0x4DF4u /* GetHandleHeap(h, &heap, &block): every handle call's lookup */
/* helper call targets inside the Memory fragment */
#define MEMORY_IS_ADDRESS_IN_SYS_ZONE 0x669Cu
#define MEMORY_IS_ADDRESS_IN_APP_ZONE 0x672Cu
#define MEMORY_IS_ADDRESS_IN_TEMP_ZONE 0x67BCu
#define MEMORY_GET_SYSTEM_ZONE 0x10C18u
#define MEMORY_GET_APPLICATION_ZONE 0x109ACu
#define MEMORY_GET_TEMP_ZONE 0x10AF0u
#define MEMORY_GET_THE_ZONE 0x10D54u
#define MEMORY_FIND_IN_HEAP_TREE 0x5B90u
#define MEMORY_LM_GET_APPL_ZONE 0x16B00u /* cross-fragment glue (LowMem) */
#define MEMORY_LM_GET_SYS_ZONE 0x16B18u  /* cross-fragment glue (LowMem) */
#define MEMORY_CURRENT_ADDRESS_SPACE_ID 0x168F0u /* cross-fragment glue (Kernel) */
#define MEMORY_TOC 0x1DCu                /* data-section offset of the TOC */
#define MEMORY_NOT_A_HANDLE 1u           /* private return code of the checked lookup (OSErrs are <= 0) */

/* (bl GetHandleHeap, the error halfword at disp(r1), the function's own error-path continuation) */
static const struct {
    const char *name;
    uint32_t site;    /* the bl GetHandleHeap site in the code section */
    uint32_t err;     /* error halfword displacement: sth r3,err(r1) */
    uint32_t exit_to; /* the function's own error-path continuation */
} memory_ghh_sites[12] = {
    { "c_DisposeHandle", 0x12E8, 0x3C, 0x13BC },
    { "c_GetHandleSize", 0x1554, 0x3C, 0x15A4 },
    { "c_SetHandleSize", 0x17F4, 0x3C, 0x1A38 },
    { "c_HandleZone",    0x1B60, 0x38, 0x1B6C },
    { "c_ReallocHandle", 0x2010, 0x38, 0x21D8 },
    { "c_EmptyHandle",   0x38D4, 0x38, 0x3980 },
    { "c_SetHandleLock", 0x3AB4, 0x38, 0x3BFC },
    { "c_SetHandlePurge", 0x3D34, 0x38, 0x3DB8 },
    { "c_MoveHandle",    0x3F70, 0x38, 0x4124 },
    { "c_SetResourceBit", 0x45D0, 0x38, 0x4640 },
    { "c_HGetState",     0x478C, 0x3A, 0x47F0 },
    { "c_HSetState",     0x4930, 0x38, 0x4AEC },
};

/* branch kinds and labels of the checked lookup's fixup pass */
enum { MEMK_B, MEMK_BL, MEMK_BEQ, MEMK_BNE, MEMK_BLT, MEMK_BGE };
enum { MEM_L_APP, MEM_L_TMP, MEM_L_LMAPPL, MEM_L_LMSYS, MEM_L_ZONE, MEM_L_TYPE, MEM_L_REAL,
       MEM_L_OUTZONE, MEM_L_OUTBOUNDS, MEM_L_FAKE, MEM_L_GLUE };

/* frozen _memory_checked_lookup(base, area_disp): GetHandleHeap with a front check (r3 h, r4 &heap,
 * r5 &block). h is a real handle when it lies in a zone (system / application / temp),
 * FindInHeapTree gives the innermost heap containing it, and its master pointer p = *h passes:
 * p == 0 (empty handle, left to GetHandleHeap), or p-0x10 .. p inside that heap, heap2 = h - *(p-4)
 * is that heap (IsMasterPointer) or a heap inside it that contains h, and heap2's type is 3 or 7
 * (the test GetHandleHeap itself makes). The zones are the process's own (system, application,
 * temp) and the classic ones in low memory (ApplZone, SysZone). A real handle tail-calls
 * GetHandleHeap unchanged; anything else returns MEMORY_NOT_A_HANDLE with heap = TheZone, block = 0,
 * touching nothing else. `area_disp` is the TOC displacement of the appended Kernel
 * GetAreaFromAddress import. */
static void memory_checked_lookup(uint32_t base, uint32_t area_disp, ch_buf *out)
{
    ch_buf w;
    struct {
        uint32_t i;
        unsigned kind;
        unsigned label;
    } fix[64];
    size_t n_fix = 0;
    uint32_t lab[MEM_L_GLUE + 1];
    unsigned a;
#define MEM_AT() (base + (uint32_t)w.len)
#define MEM_BL(t) ch_buf_u32(&w, ch_ppc_branch(MEM_AT(), (t), 1u))
#define MEM_FIX(k, l) \
    do { \
        fix[n_fix].i = (uint32_t)(w.len / 4); \
        fix[n_fix].kind = (k); \
        fix[n_fix].label = (l); \
        ch_buf_u32(&w, 0); \
        n_fix++; \
    } while (0)

    ch_buf_init(&w);
    ch_buf_reserve(&w, 1024);
    ch_buf_u32(&w, 0x7C0802A6u); /* mflr r0 */
    ch_buf_u32(&w, 0x90010008u); /* stw r0,8(r1) */
    ch_buf_u32(&w, 0x9421FFB0u); /* stwu r1,-0x50(r1) */
    ch_buf_u32(&w, 0x90610038u); /* stw r3,0x38(r1) */
    ch_buf_u32(&w, 0x9081003Cu); /* stw r4,0x3c(r1) */
    ch_buf_u32(&w, 0x90A10040u); /* stw r5,0x40(r1) */
    MEM_BL(MEMORY_IS_ADDRESS_IN_SYS_ZONE);
    ch_buf_u32(&w, 0x2C030000u); /* cmpwi r3,0 */
    MEM_FIX(MEMK_BEQ, MEM_L_APP);
    MEM_BL(MEMORY_GET_SYSTEM_ZONE);
    MEM_FIX(MEMK_B, MEM_L_ZONE);
    lab[MEM_L_APP] = MEM_AT();
    ch_buf_u32(&w, 0x80610038u); /* lwz r3,0x38(r1) */
    MEM_BL(MEMORY_IS_ADDRESS_IN_APP_ZONE);
    ch_buf_u32(&w, 0x2C030000u);
    MEM_FIX(MEMK_BEQ, MEM_L_TMP);
    MEM_BL(MEMORY_GET_APPLICATION_ZONE);
    MEM_FIX(MEMK_B, MEM_L_ZONE);
    lab[MEM_L_TMP] = MEM_AT();
    ch_buf_u32(&w, 0x80610038u);
    MEM_BL(MEMORY_IS_ADDRESS_IN_TEMP_ZONE);
    ch_buf_u32(&w, 0x2C030000u);
    MEM_FIX(MEMK_BEQ, MEM_L_LMAPPL);
    MEM_BL(MEMORY_GET_TEMP_ZONE);
    MEM_FIX(MEMK_B, MEM_L_ZONE);
    /* the classic zones (low memory ApplZone / SysZone): a classic application's partition heap is
     * not one of its Copland process's zones, but the Toolbox running in that process uses its
     * handles */
    lab[MEM_L_LMAPPL] = MEM_AT();
    MEM_BL(MEMORY_LM_GET_APPL_ZONE);
    ch_buf_u32(&w, 0x80410014u); /* lwz r2,0x14(r1) */
    ch_buf_u32(&w, 0x2C030000u); /* cmpwi r3,0 */
    MEM_FIX(MEMK_BEQ, MEM_L_LMSYS);
    ch_buf_u32(&w, 0x80E10038u); /* lwz r7,0x38(r1) */
    ch_buf_u32(&w, 0x81030018u); /* lwz r8,0x18(r3) */
    ch_buf_u32(&w, 0x7C074040u); /* cmplw r7,r8 */
    MEM_FIX(MEMK_BLT, MEM_L_LMSYS);
    ch_buf_u32(&w, 0x81030040u); /* lwz r8,0x40(r3) */
    ch_buf_u32(&w, 0x7C074040u); /* cmplw r7,r8 */
    MEM_FIX(MEMK_BGE, MEM_L_LMSYS);
    MEM_FIX(MEMK_B, MEM_L_ZONE);
    lab[MEM_L_LMSYS] = MEM_AT();
    MEM_BL(MEMORY_LM_GET_SYS_ZONE);
    ch_buf_u32(&w, 0x80410014u);
    ch_buf_u32(&w, 0x2C030000u);
    MEM_FIX(MEMK_BEQ, MEM_L_OUTZONE);
    ch_buf_u32(&w, 0x80E10038u);
    ch_buf_u32(&w, 0x81030018u);
    ch_buf_u32(&w, 0x7C074040u);
    MEM_FIX(MEMK_BLT, MEM_L_OUTZONE);
    ch_buf_u32(&w, 0x81030040u);
    ch_buf_u32(&w, 0x7C074040u);
    MEM_FIX(MEMK_BGE, MEM_L_OUTZONE);
    lab[MEM_L_ZONE] = MEM_AT();
    ch_buf_u32(&w, 0x7C641B78u); /* mr r4,r3 (zone) */
    ch_buf_u32(&w, 0x80610038u); /* lwz r3,0x38(r1) (h) */
    MEM_BL(MEMORY_FIND_IN_HEAP_TREE);
    ch_buf_u32(&w, 0x2C030000u);
    MEM_FIX(MEMK_BEQ, MEM_L_FAKE);
    ch_buf_u32(&w, 0x7C661B78u); /* mr r6,r3 (heap) */
    ch_buf_u32(&w, 0x80E10038u); /* lwz r7,0x38(r1) (h) */
    ch_buf_u32(&w, 0x81070000u); /* lwz r8,0(r7) (p = *h) */
    ch_buf_u32(&w, 0x2C080000u); /* cmpwi r8,0 */
    MEM_FIX(MEMK_BEQ, MEM_L_REAL);
    ch_buf_u32(&w, 0x81260018u); /* lwz r9,0x18(r6) */
    ch_buf_u32(&w, 0x81460040u); /* lwz r10,0x40(r6) (heap bounds) */
    ch_buf_u32(&w, 0x3968FFF0u); /* addi r11,r8,-0x10 */
    ch_buf_u32(&w, 0x7C0B4840u); /* cmplw r11,r9 */
    MEM_FIX(MEMK_BLT, MEM_L_FAKE);
    ch_buf_u32(&w, 0x7C085040u); /* cmplw r8,r10 */
    MEM_FIX(MEMK_BGE, MEM_L_FAKE);
    ch_buf_u32(&w, 0x8168FFFCu); /* lwz r11,-4(r8) */
    ch_buf_u32(&w, 0x7D6B3850u); /* subf r11,r11,r7 (heap2 = h - off) */
    ch_buf_u32(&w, 0x716C0003u); /* andi. r12,r11,3 */
    MEM_FIX(MEMK_BNE, MEM_L_FAKE);
    ch_buf_u32(&w, 0x7C0B3040u); /* cmplw r11,r6 (heap2 == heap: IsMasterPointer) */
    MEM_FIX(MEMK_BEQ, MEM_L_TYPE);
    ch_buf_u32(&w, 0x7C0B4840u); /* cmplw r11,r9 */
    MEM_FIX(MEMK_BLT, MEM_L_FAKE);
    ch_buf_u32(&w, 0x7C0B5040u); /* cmplw r11,r10 */
    MEM_FIX(MEMK_BGE, MEM_L_FAKE);
    ch_buf_u32(&w, 0x818B0018u); /* lwz r12,0x18(r11) */
    ch_buf_u32(&w, 0x7C076040u); /* cmplw r7,r12 */
    MEM_FIX(MEMK_BLT, MEM_L_FAKE);
    ch_buf_u32(&w, 0x818B0040u); /* lwz r12,0x40(r11) */
    ch_buf_u32(&w, 0x7C076040u); /* cmplw r7,r12 */
    MEM_FIX(MEMK_BGE, MEM_L_FAKE);
    lab[MEM_L_TYPE] = MEM_AT();
    ch_buf_u32(&w, 0x898B001Eu); /* lbz r12,0x1e(r11) (heap type) */
    ch_buf_u32(&w, 0x2C0C0003u); /* cmpwi r12,3 */
    MEM_FIX(MEMK_BEQ, MEM_L_REAL);
    ch_buf_u32(&w, 0x2C0C0007u); /* cmpwi r12,7 */
    MEM_FIX(MEMK_BNE, MEM_L_FAKE);
    lab[MEM_L_REAL] = MEM_AT();
    ch_buf_u32(&w, 0x80610038u); /* reload h, &heap, &block */
    ch_buf_u32(&w, 0x8081003Cu);
    ch_buf_u32(&w, 0x80A10040u);
    ch_buf_u32(&w, 0x38210050u); /* addi r1,r1,0x50 */
    ch_buf_u32(&w, 0x80010008u); /* lwz r0,8(r1) */
    ch_buf_u32(&w, 0x7C0803A6u); /* mtlr r0 */
    ch_buf_u32(&w, ch_ppc_branch(MEM_AT(), MEMORY_GET_HANDLE_HEAP, 0)); /* tail-call GetHandleHeap */
    /* outside every zone of this process: Toolbox heaps shared between processes (window regions)
     * are real heaps here, so check the handle's own heap structurally: heap2 = h - *(p-4), 4-byte
     * aligned, below h and within 64 MB of it, type 3 or 7, and holding both h and p-0x10 .. p. */
    lab[MEM_L_OUTZONE] = MEM_AT();
    MEM_BL(MEMORY_CURRENT_ADDRESS_SPACE_ID);
    ch_buf_u32(&w, 0x80410014u); /* lwz r2,0x14(r1) */
    ch_buf_u32(&w, 0x90610048u); /* stw r3,0x48(r1) */
    ch_buf_u32(&w, 0x80E10038u); /* lwz r7,0x38(r1) (h) */
    ch_buf_u32(&w, 0x81070000u); /* lwz r8,0(r7) (p) */
    ch_buf_u32(&w, 0x2C080000u); /* cmpwi r8,0 */
    MEM_FIX(MEMK_BEQ, MEM_L_REAL);
    ch_buf_u32(&w, 0x710C0003u); /* andi. r12,r8,3 */
    MEM_FIX(MEMK_BNE, MEM_L_FAKE);
    ch_buf_u32(&w, 0x80610048u); /* lwz r3,0x48(r1) (space) */
    ch_buf_u32(&w, 0x3888FFFCu); /* addi r4,r8,-4 */
    ch_buf_u32(&w, 0x38A10044u); /* addi r5,r1,0x44 (&area) */
    MEM_FIX(MEMK_BL, MEM_L_GLUE);
    ch_buf_u32(&w, 0x80410014u); /* lwz r2,0x14(r1) */
    ch_buf_u32(&w, 0x2C030000u); /* cmpwi r3,0 */
    MEM_FIX(MEMK_BNE, MEM_L_FAKE);
    ch_buf_u32(&w, 0x80E10038u); /* reload h, p */
    ch_buf_u32(&w, 0x81070000u);
    ch_buf_u32(&w, 0x8168FFFCu); /* lwz r11,-4(r8) */
    ch_buf_u32(&w, 0x7D6B3850u); /* subf r11,r11,r7 (heap2 = h - off) */
    ch_buf_u32(&w, 0x716C0003u); /* andi. r12,r11,3 */
    MEM_FIX(MEMK_BNE, MEM_L_FAKE);
    ch_buf_u32(&w, 0x7C0B3840u); /* cmplw r11,r7 (heap2 < h) */
    MEM_FIX(MEMK_BGE, MEM_L_FAKE);
    ch_buf_u32(&w, 0x7D8B3850u); /* subf r12,r11,r7 */
    ch_buf_u32(&w, 0x3C000400u); /* lis r0,0x400 */
    ch_buf_u32(&w, 0x7C0C0040u); /* cmplw r12,r0 */
    MEM_FIX(MEMK_BGE, MEM_L_FAKE);
    ch_buf_u32(&w, 0x9161004Cu); /* stw r11,0x4c(r1) (heap2) */
    ch_buf_u32(&w, 0x80610048u); /* lwz r3,0x48(r1) (space) */
    ch_buf_u32(&w, 0x7D645B78u); /* mr r4,r11 (heap2) */
    ch_buf_u32(&w, 0x38A10044u); /* addi r5,r1,0x44 (&area) */
    MEM_FIX(MEMK_BL, MEM_L_GLUE);
    ch_buf_u32(&w, 0x80410014u); /* lwz r2,0x14(r1) */
    ch_buf_u32(&w, 0x2C030000u); /* cmpwi r3,0 */
    MEM_FIX(MEMK_BNE, MEM_L_FAKE);
    ch_buf_u32(&w, 0x80610048u); /* lwz r3,0x48(r1) (space) */
    ch_buf_u32(&w, 0x8081004Cu); /* lwz r4,0x4c(r1) */
    ch_buf_u32(&w, 0x38840040u); /* addi r4,r4,0x40 */
    ch_buf_u32(&w, 0x38A10044u); /* addi r5,r1,0x44 (&area) */
    MEM_FIX(MEMK_BL, MEM_L_GLUE);
    ch_buf_u32(&w, 0x80410014u); /* lwz r2,0x14(r1) */
    ch_buf_u32(&w, 0x2C030000u); /* cmpwi r3,0 */
    MEM_FIX(MEMK_BNE, MEM_L_FAKE);
    ch_buf_u32(&w, 0x80E10038u); /* reload h, p, heap2 */
    ch_buf_u32(&w, 0x81070000u);
    ch_buf_u32(&w, 0x8161004Cu);
    ch_buf_u32(&w, 0x898B001Eu); /* lbz r12,0x1e(r11) */
    ch_buf_u32(&w, 0x2C0C0003u); /* cmpwi r12,3 */
    MEM_FIX(MEMK_BEQ, MEM_L_OUTBOUNDS);
    ch_buf_u32(&w, 0x2C0C0007u); /* cmpwi r12,7 */
    MEM_FIX(MEMK_BNE, MEM_L_FAKE);
    lab[MEM_L_OUTBOUNDS] = MEM_AT();
    ch_buf_u32(&w, 0x812B0018u); /* lwz r9,0x18(r11) */
    ch_buf_u32(&w, 0x814B0040u); /* lwz r10,0x40(r11) */
    ch_buf_u32(&w, 0x7C074840u); /* cmplw r7,r9 */
    MEM_FIX(MEMK_BLT, MEM_L_FAKE);
    ch_buf_u32(&w, 0x7C075040u); /* cmplw r7,r10 */
    MEM_FIX(MEMK_BGE, MEM_L_FAKE);
    ch_buf_u32(&w, 0x3968FFF0u); /* addi r11,r8,-0x10 */
    ch_buf_u32(&w, 0x7C0B4840u); /* cmplw r11,r9 */
    MEM_FIX(MEMK_BLT, MEM_L_FAKE);
    ch_buf_u32(&w, 0x7C085040u); /* cmplw r8,r10 */
    MEM_FIX(MEMK_BGE, MEM_L_FAKE);
    MEM_FIX(MEMK_B, MEM_L_REAL);
    lab[MEM_L_FAKE] = MEM_AT();
    MEM_BL(MEMORY_GET_THE_ZONE);
    ch_buf_u32(&w, 0x8081003Cu); /* lwz r4,0x3c(r1) */
    ch_buf_u32(&w, 0x90640000u); /* stw r3,0(r4) (heap = TheZone) */
    ch_buf_u32(&w, 0x38000000u); /* li r0,0 */
    ch_buf_u32(&w, 0x80A10040u); /* lwz r5,0x40(r1) */
    ch_buf_u32(&w, 0x90050000u); /* stw r0,0(r5) (block = 0) */
    ch_buf_u32(&w, 0x38600000u | MEMORY_NOT_A_HANDLE); /* li r3,1 */
    ch_buf_u32(&w, 0x38210050u); /* addi r1,r1,0x50 */
    ch_buf_u32(&w, 0x80010008u); /* lwz r0,8(r1) */
    ch_buf_u32(&w, 0x7C0803A6u); /* mtlr r0 */
    ch_buf_u32(&w, CH_PPC_BLRR);
    lab[MEM_L_GLUE] = MEM_AT(); /* the cross-fragment call through the new TOC slot */
    ch_buf_u32(&w, 0x81820000u | (area_disp & 0xFFFFu)); /* lwz r12,disp(r2) */
    ch_buf_u32(&w, 0x90410014u); /* stw r2,0x14(r1) */
    ch_buf_u32(&w, 0x800C0000u); /* lwz r0,0(r12) */
    ch_buf_u32(&w, 0x804C0004u); /* lwz r2,4(r12) */
    ch_buf_u32(&w, 0x7C0903A6u); /* mtctr r0 */
    ch_buf_u32(&w, 0x4E800420u); /* bctr */
    for (a = 0; a < n_fix; a++) { /* resolve the branch fixups */
        uint32_t here = base + 4 * fix[a].i;
        uint32_t target = lab[fix[a].label];
        uint32_t enc;
        switch (fix[a].kind) {
        case MEMK_B:
            enc = ch_ppc_branch(here, target, 0);
            break;
        case MEMK_BL:
            enc = ch_ppc_branch(here, target, 1);
            break;
        case MEMK_BEQ:
            enc = pef_ppc_bc(here, target, 0x41820000u);
            break;
        case MEMK_BNE:
            enc = pef_ppc_bc(here, target, 0x40820000u);
            break;
        case MEMK_BLT:
            enc = pef_ppc_bc(here, target, 0x41800000u);
            break;
        default: /* MEMK_BGE */
            enc = pef_ppc_bc(here, target, 0x40800000u);
            break;
        }
        ch_wr32(w.p + 4 * (size_t)fix[a].i, enc);
    }
    for (a = 0; a < (4 - (unsigned)(w.len / 4) % 4) % 4; a++)
        ch_buf_u32(&w, 0x60000000u); /* pad to a multiple of 4 words */
    ch_buf_init(out);
    ch_buf_reserve(out, w.len);
    ch_buf_put(out, w.p, w.len);
    ch_buf_free(&w);
#undef MEM_AT
#undef MEM_BL
#undef MEM_FIX
}

/* frozen _memory_site_stub: replaces the caller's `sth r3,err(r1)` after the lookup: a real handle
 * stores the lookup's result and continues; MEMORY_NOT_A_HANDLE stores noErr and leaves through the
 * function's own error-path continuation (outputs stay at their zero initial values). 8 words. */
static void memory_site_stub(uint32_t stub, uint32_t site, uint32_t err_disp, uint32_t exit_to,
                             ch_buf *out)
{
    uint32_t sth = 0xB0610000u | err_disp;
    ch_buf_init(out);
    ch_buf_reserve(out, 32);
    ch_buf_u32(out, 0x2C030000u | MEMORY_NOT_A_HANDLE);            /* cmpwi r3,1 */
    ch_buf_u32(out, pef_ppc_bc(stub + 4, stub + 16, 0x41820000u)); /* beq not_a_handle */
    ch_buf_u32(out, sth);                                          /* sth r3,err(r1) */
    ch_buf_u32(out, ch_ppc_branch(stub + 12, site + 12, 0));       /* b back */
    ch_buf_u32(out, 0x38600000u);                                  /* not_a_handle: li r3,0 */
    ch_buf_u32(out, sth);                                          /* sth r3,err(r1) */
    ch_buf_u32(out, ch_ppc_branch(stub + 24, exit_to, 0));
    ch_buf_u32(out, 0x60000000u);                                  /* nop */
}

/* frozen memory_handle_check_pef: FBB-5 transform on the Memory fragment. */
static void memory_handle_check_pef(const uint8_t *old, size_t old_len, ch_buf *out)
{
    ch_pef p;
    ch_buf code, relaid, with_import, body, stubs, s, extra;
    uint32_t slot = 0, lookup, body_len, grew_at, new_code_off;
    size_t k;
    const size_t n_sites = sizeof memory_ghh_sites / sizeof memory_ghh_sites[0];

    ch_pef_open(old, old_len, 0, &p);
    ch_pef_section_image(&p, 0, &code); /* frozen code = pef_dump.section_image(old, 0) */
    lookup = (uint32_t)code.len;
    if (ch_pef_fragment_toc(&p) != MEMORY_TOC) {
        ch_pef_close(&p);
        ch_die("unexpected Memory TOC");
    }
    ch_pef_close(&p);
    for (k = 0; k < n_sites; k++) {
        uint8_t want[12];
        uint32_t site = memory_ghh_sites[k].site;
        if ((size_t)site + 12 > code.len)
            ch_die("GetHandleHeap call site runs past the end of the code section");
        ch_wr32(want + 0, ch_ppc_branch(site, MEMORY_GET_HANDLE_HEAP, 1));
        ch_wr32(want + 4, 0x60000000u);
        ch_wr32(want + 8, 0xB0610000u | memory_ghh_sites[k].err);
        if (memcmp(code.p + site, want, sizeof want) != 0)
            ch_die("unexpected %s bytes at its GetHandleHeap call", memory_ghh_sites[k].name);
    }
    ch_buf_free(&code);
    ch_pef_loader_last(old, old_len, &relaid);
    /* sym_class 2 (tvect) and weak = 0 are the frozen pef_append_import defaults. */
    ch_pef_append_import(relaid.p, relaid.len, "Kernel", "GetAreaFromAddress", CH_PEF_TVECT_SYMBOL,
                         0, &with_import, &slot, NULL);
    ch_buf_free(&relaid);
    memory_checked_lookup(lookup, slot - MEMORY_TOC, &body);
    body_len = (uint32_t)body.len;
    ch_buf_init(&stubs);
    for (k = 0; k < n_sites; k++) {
        memory_site_stub(lookup + body_len + 32u * (uint32_t)k, memory_ghh_sites[k].site,
                         memory_ghh_sites[k].err, memory_ghh_sites[k].exit_to, &s);
        ch_buf_put(&stubs, s.p, s.len);
        ch_buf_free(&s);
    }
    ch_buf_init(&extra);
    ch_buf_reserve(&extra, body.len + stubs.len);
    ch_buf_put(&extra, body.p, body.len);
    ch_buf_put(&extra, stubs.p, stubs.len);
    ch_buf_free(&body);
    ch_buf_free(&stubs);
    ch_pef_grow_code_section(with_import.p, with_import.len, extra.p, extra.len, out, &grew_at);
    ch_buf_free(&extra);
    ch_buf_free(&with_import);
    if (grew_at != lookup)
        ch_die("code growth offset mismatch");
    new_code_off = ch_rd32(out->p + 40 + 20); /* section-0 container offset */
    for (k = 0; k < n_sites; k++) {
        uint32_t stub = lookup + body_len + 32u * (uint32_t)k;
        ch_wr32(out->p + new_code_off + memory_ghh_sites[k].site,
                ch_ppc_branch(memory_ghh_sites[k].site, lookup, 1));
        ch_wr32(out->p + new_code_off + memory_ghh_sites[k].site + 8,
                ch_ppc_branch(memory_ghh_sites[k].site + 8, stub, 0));
    }
}

static void apply_memory_handle_check(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                      const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, MEMORY_PATH);
    ch_buf old, new_pef;
    char sha[65];

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, MEMORY_SHA256) != 0)
        ch_die("Memory is not the known D11E4 original; refusing the FBB-5 handle check");
    memory_handle_check_pef(old.p, old.len, &new_pef);
    ch_buf_free(&old);
    if (new_pef.len > ent->d_py_len)
        ch_die("Memory grows to %lu B, beyond its %u B allocation", (unsigned long)new_pef.len,
               ent->d_py_len);
    install_d_fork(work, v, ent, "Memory", &new_pef, ct);
    ch_buf_free(&new_pef);
}

/* ------------------------------------------------------------------ op dispatch */

/* ------------------------------------------------------------------ patchesserver_nil_guard
 * (D4, owner-approved 2026-12-03; frozen install_patchesserver_nil_guard). PatchesServer's
 * InternalInstallPatch, for a trap-address patch, clears the back link of the new entry's
 * successor (entry->next->prev = 0) without checking that there is one. The new entry is usually
 * last, so the store went to $0004 (392 times in one MacDraw run). The routine's reloads of the
 * same stack slots leave room to rewrite the 14 words in place: the same three stores, then the
 * clear only when entry->next is not NIL (as InsertEntryIntoPatchChain already does). Same-size
 * fork patch: the frozen install does not touch the catalog. */

#define PATCHESSERVER_PATH ":System Libraries:PatchesServer"
#define PATCHESSERVER_SHA256 "344b6a79e388a079b634aa75ec07885ca1778c9289bc065ff3a46fd841a56348" /* D11E4 original */
#define PATCHESSERVER_BLOCK 0xCE0u /* InternalInstallPatch, the trap-address special case, 14 words */

static const uint32_t patchesserver_old[14] = {
    0x80a10054u, 0x80c1008cu, 0x90a60004u, 0x80e1008cu, 0x81070000u, 0x81210050u, 0x91090034u,
    0x81410054u, 0x81610050u, 0x914b0038u, 0x81810054u, 0x806c0000u, 0x38800000u, 0x90830004u
};
static const uint32_t patchesserver_new[14] = {
    0x80a10054u, 0x80c1008cu, 0x90a60004u, 0x81060000u, 0x81210050u, 0x91090034u, 0x90a90038u,
    0x80650000u, 0x38800000u, 0x2c030000u, 0x41820008u, 0x90830004u, 0x60000000u, 0x60000000u
};

static void apply_patchesserver_nil_guard(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                          const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, PATCHESSERVER_PATH);
    ch_buf old, padded;
    char sha[65];
    size_t at;
    unsigned k;

    (void)in;
    (void)ct; /* the fork size does not change, so the frozen install leaves the catalog alone */
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, PATCHESSERVER_SHA256) != 0)
        ch_die("PatchesServer is not the known D11E4 original; refusing the NIL-store guard");
    at = (size_t)ch_rd32(old.p + 40 + 20) + PATCHESSERVER_BLOCK; /* section-0 container offset */
    if (at + sizeof patchesserver_old > old.len)
        ch_die("unexpected InternalInstallPatch code");
    for (k = 0; k < 14; k++)
        if (ch_rd32(old.p + at + 4u * k) != patchesserver_old[k])
            ch_die("unexpected InternalInstallPatch code");
    for (k = 0; k < 14; k++)
        ch_wr32(old.p + at + 4u * k, patchesserver_new[k]);
    ch_buf_init(&padded);
    ch_buf_put(&padded, old.p, old.len);
    pad_to_physical(&padded, ent->d_py_len, "PatchesServer");
    ch_hfs_write_fork(v, work, ent->d_exts, padded.p, padded.len);
    ch_buf_free(&padded);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ patches_trap_hook
 * (D3 remainder, owner decision 2026-12-03; frozen install_patches_trap_hook / patches_trap_hook_pef).
 * HyperCard 2.3's PowerPC glue reads the classic trap tables at $0E00/$0400 directly, which D11E4
 * leaves as 0xFFFFFFFF. 68kExceptionVectors mirrors the tables into Blue Box low memory at start-up;
 * this hook lets it re-copy after every NormalizedSetTrapAddress, in the caller's context. Patches
 * gains one zero-filled hook word in its data section (TOC + PATCHES_TRAP_HOOK_DISP) and the
 * function's epilogue calls through it when it is non-zero. */

#define PATCHES_PATH ":System Libraries:RuntimeBundle:Patches"
#define PATCHES_SHA256 "f2dfd4de262c85cd8c58447052a841f3f448e1da9f8e7ab5d6bb3dbb97e28597" /* D11E4 original */
#define PATCHES_SET_EPILOGUE 0x13D8u   /* NormalizedSetTrapAddress: addi r1,r1,96 (every path ends here) */
#define PATCHES_TOC 0xB4u              /* data-section offset of the TOC */
#define PATCHES_TRAP_HOOK_DISP 0xC70u  /* kTrapHookTocDisp in blue_box_68k_exception_vectors.c */

static void apply_patches_trap_hook(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                    const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, PATCHES_PATH);
    ch_pef p;
    ch_buf old, code, data_grown, grown, stubbuf;
    char sha[65];
    uint32_t stub, slot, grow_at, code_off;
    /* frozen check: code[0x13D0:0x13E8] */
    static const uint8_t epilogue[24] = {
        0x80, 0x41, 0x00, 0x14, 0x48, 0x00, 0x00, 0x04, 0x38, 0x21, 0x00, 0x60,
        0x80, 0x01, 0x00, 0x08, 0x7c, 0x08, 0x03, 0xa6, 0x4e, 0x80, 0x00, 0x20
    };

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, PATCHES_SHA256) != 0)
        ch_die("Patches is not the known D11E4 original; refusing the trap-table mirror hook");
    ch_pef_open(old.p, old.len, 0, &p);
    ch_pef_section_image(&p, 0, &code); /* frozen code = pef_dump.section_image(old, 0) */
    ch_pef_close(&p);
    if ((size_t)PATCHES_SET_EPILOGUE + 16 > code.len ||
        memcmp(code.p + PATCHES_SET_EPILOGUE - 8, epilogue, sizeof epilogue) != 0)
        ch_die("unexpected NormalizedSetTrapAddress epilogue");
    stub = (uint32_t)code.len; /* the stub is appended at the end of the code section */
    ch_buf_free(&code);
    pef_grow_data_zero_fill(old.p, old.len, 4u, &data_grown, &slot);
    ch_buf_free(&old);
    if (slot - PATCHES_TOC != PATCHES_TRAP_HOOK_DISP)
        ch_die("hook slot data+0x%x is not TOC+0x%x", slot, PATCHES_TRAP_HOOK_DISP);
    /* frozen _patches_trap_hook_stub: 12 fixed words + the computed tail branch */
    ch_buf_init(&stubbuf);
    ch_buf_u32(&stubbuf, 0x81820000u | PATCHES_TRAP_HOOK_DISP); /* lwz r12,disp(r2) (hook: TVector or 0) */
    ch_buf_u32(&stubbuf, 0x2C0C0000u);                          /* cmpwi r12,0 */
    ch_buf_u32(&stubbuf, 0x41820024u);                          /* beq done (+9 words) */
    ch_buf_u32(&stubbuf, 0x90610058u);                          /* stw r3,0x58(r1) */
    ch_buf_u32(&stubbuf, 0x90410014u);                          /* stw r2,20(r1) */
    ch_buf_u32(&stubbuf, 0x800C0000u);                          /* lwz r0,0(r12) */
    ch_buf_u32(&stubbuf, 0x804C0004u);                          /* lwz r2,4(r12) */
    ch_buf_u32(&stubbuf, 0x7C0903A6u);                          /* mtctr r0 */
    ch_buf_u32(&stubbuf, 0x4E800421u);                          /* bctrl */
    ch_buf_u32(&stubbuf, 0x80410014u);                          /* lwz r2,20(r1) */
    ch_buf_u32(&stubbuf, 0x80610058u);                          /* lwz r3,0x58(r1) */
    ch_buf_u32(&stubbuf, 0x38210060u);                          /* done: addi r1,r1,96 (replaced) */
    ch_buf_u32(&stubbuf, ch_ppc_branch(stub + (uint32_t)stubbuf.len, PATCHES_SET_EPILOGUE + 4u, 0));
    ch_pef_grow_code_section(data_grown.p, data_grown.len, stubbuf.p, stubbuf.len, &grown, &grow_at);
    ch_buf_free(&stubbuf);
    ch_buf_free(&data_grown);
    if (grow_at != stub)
        ch_die("code growth offset mismatch");
    code_off = ch_rd32(grown.p + 40 + 20); /* section-0 container offset (frozen reads from new) */
    ch_wr32(grown.p + code_off + PATCHES_SET_EPILOGUE, ch_ppc_branch(PATCHES_SET_EPILOGUE, stub, 0));
    install_d_fork(work, v, ent, "Patches", &grown, ct);
    ch_buf_free(&grown);
}

/* ------------------------------------------------------------------ qtdil_weak_import
 * (owner decision 2026-12-04; frozen install_qtdil_weak_import / qtdil_weak_import_bundle).
 * QuickTimeLibDIL imports 878 QuickTimeLib symbols, 430 of which D11E4's QuickTimeLib does not
 * export, so it can never load (Mixed Mode: "failed to load DIL ... -2807", then SysError -2526).
 * TranslationExtensionsDIL imports two QuickTimeLib symbols and fails the same way. In both DILs the
 * QuickTimeLib import library and each symbol it imports become weak. Same length; only option and
 * class bytes change, and the frozen install does not touch the catalog. */

#define INTERMEDIATE_LIBS_PATH ":System Libraries:68kEnvironment:IntermediateLibsBundle"
#define INTERMEDIATE_LIBS_SHA256 "02cf8f3b73ebcf764405ff0efc3713456a5b3eacc7dbfe7e01a7a554c57feca6" /* D11E4 original */
#define QTDIL_OFFSET 0x10910u /* QuickTimeLibDIL container in the bundle's data fork (cfrg member) */
#define TEDIL_OFFSET 0x19610u /* TranslationExtensionsDIL container */
#define PEF_WEAK_IMPORT_LIB 0x40u /* kPEFWeakImportLibMask */
#define PEF_WEAK_IMPORT_SYM 0x80u /* kPEFWeakImportSymMask (imported-symbol class byte) */

/* frozen _weak_quicktimelib_import: returns the imported-symbol count of the (last) QuickTimeLib
 * import library it marked; dies if the DIL does not import QuickTimeLib. */
static uint32_t weak_quicktimelib_import(const uint8_t *old, size_t len, uint8_t *new_b, size_t pef,
                                         const char *label)
{
    unsigned i, nsec, n_loader = 0, loader_i = 0;
    size_t ld, sym_base;
    uint32_t nlibs, str_off, k, j, changed = 0;
    static const char want[] = "QuickTimeLib";

    if (pef + 40 > len || memcmp(old + pef, "Joy!peffpwpc", 12) != 0)
        ch_die("no PEF container at the %s offset", label);
    nsec = ch_rd16(old + pef + 32);
    if (pef + 40 + 28 * (size_t)nsec > len)
        ch_die("%s: section headers run past the end of the fork", label);
    for (i = 0; i < nsec; i++)
        if (old[pef + 40 + 28 * (size_t)i + 24] == 4) {
            loader_i = i;
            n_loader++;
        }
    if (n_loader != 1)
        ch_die("%s: expected one loader section", label);
    ld = pef + ch_rd32(old + pef + 40 + 28 * (size_t)loader_i + 20);
    if (ld + 56 > len)
        ch_die("%s: loader header runs past the end of the fork", label);
    nlibs = ch_rd32(old + ld + 24);
    str_off = ch_rd32(old + ld + 40);
    sym_base = ld + 56 + 24 * (size_t)nlibs;
    if (sym_base > len)
        ch_die("%s: import library table runs past the end of the fork", label);
    for (k = 0; k < nlibs; k++) {
        size_t e = ld + 56 + 24 * (size_t)k;
        size_t name = ld + str_off + ch_rd32(old + e);
        uint32_t count = ch_rd32(old + e + 12);
        uint32_t first = ch_rd32(old + e + 16);
        const uint8_t *nul;
        if (name >= len || (nul = memchr(old + name, 0, len - name)) == NULL)
            ch_die("%s: import library name runs past the end of the fork", label);
        if ((size_t)(nul - (old + name)) != sizeof want - 1 || memcmp(old + name, want, sizeof want - 1) != 0)
            continue;
        if (sym_base + 4 * ((size_t)first + count) > len)
            ch_die("%s: imported symbol table runs past the end of the fork", label);
        new_b[e + 20] |= PEF_WEAK_IMPORT_LIB;
        for (j = first; j < first + count; j++)
            new_b[sym_base + 4 * (size_t)j] |= PEF_WEAK_IMPORT_SYM;
        changed = count;
    }
    if (changed == 0)
        ch_die("%s does not import QuickTimeLib", label);
    return changed;
}

static void apply_qtdil_weak_import(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                    const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, INTERMEDIATE_LIBS_PATH);
    ch_buf old, new_b;
    char sha[65];

    (void)in;
    (void)ct; /* same length: the frozen install leaves the catalog alone */
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, INTERMEDIATE_LIBS_SHA256) != 0)
        ch_die("IntermediateLibsBundle is not the known D11E4 original; refusing the QuickTimeLib DIL fix");
    ch_buf_init(&new_b);
    ch_buf_put(&new_b, old.p, old.len);
    (void)weak_quicktimelib_import(old.p, old.len, new_b.p, QTDIL_OFFSET, "QuickTimeLibDIL");
    (void)weak_quicktimelib_import(old.p, old.len, new_b.p, TEDIL_OFFSET, "TranslationExtensionsDIL");
    ch_buf_free(&old);
    pad_to_physical(&new_b, ent->d_py_len, "IntermediateLibsBundle");
    ch_hfs_write_fork(v, work, ent->d_exts, new_b.p, new_b.len);
    ch_buf_free(&new_b);
}

/* ------------------------------------------------------------------ dialogs_classic_focus
 * (owner decisions 2026-12-04 "7.5.5 rules for classic apps" and 2026-12-06 type-select fix;
 * frozen install_dialogs_classic_focus / dialogs_classic_focus_pef / dialogs_focus_refresh_pef).
 * Copland's IsKeyboardSelectableItem asks each item's SOM object, so buttons take the keyboard focus
 * and a classic dialog's first editText item gets no caret. Dialogs gains a zero-filled per-process
 * flag word (TOC + DIALOGS_FOCUS_FLAG_DISP; 68kExceptionVectors sets it in the Blue Box) and the
 * routine's tail branches to a stub that applies the 7.5.5 rule for the classic item types while
 * the flag is set. Second change: SetDialogKeyboardFocusItem no longer skips its Unset/Set pair when
 * the item is unchanged, so Navigation's file-list panel is told it has the focus (type-select). */

#define DIALOGS_PATH ":System Libraries:Dialogs"
#define DIALOGS_F06_SHA256 "98d46e075d22ada4d7fd53254a4988f0752296a16dcf6c43d46862983efbb141" /* D11E4 + F-06 */
#define DIALOGS_TOC 0x3F4u              /* data-section offset of the TOC */
#define DIALOGS_KEYSEL_SITE 0xA68u      /* IsKeyboardSelectableItem: lwz r3,0x38(r1), before the SOM query */
#define DIALOGS_KEYSEL_EPILOGUE 0xA94u  /* IsKeyboardSelectableItem: addi r1,r1,0x40 (shared epilogue) */
#define DIALOGS_FOCUS_FLAG_DISP 0x3000u /* kDialogFocusTocDisp in blue_box_68k_exception_vectors.c */
#define DIALOGS_SETFOCUS_SKIP 0x2DCu    /* _eSetDialogKeyboardFocusItem: beq past Unset/Set when unchanged */
#define DIALOG_ITEM_EDIT_TEXT 16u

/* frozen _dialogs_keysel_stub: 24 words (16-byte multiple) */
static void dialogs_keysel_stub(uint32_t stub, ch_buf *out)
{
    uint32_t w[24];
    unsigned i;
#define DK_AT(i) (stub + 4u * (uint32_t)(i))
    enum { ORIGINAL = 21, NO = 17, YES = 19 };
    w[0] = 0x81820000u | DIALOGS_FOCUS_FLAG_DISP;              /* lwz r12,disp(r2) (flag: 0 = Copland rules) */
    w[1] = 0x2C0C0000u;                                        /* cmpwi r12,0 */
    w[2] = 0x80610038u;                                        /* lwz r3,0x38(r1) (the replaced instruction) */
    w[3] = pef_ppc_bc(DK_AT(3), DK_AT(ORIGINAL), 0x41820000u); /* beq original */
    w[4] = 0xA983000Cu;                                        /* lha r12,0xC(r3) (item type) */
    w[5] = 0x558C067Eu;                                        /* clrlwi r12,r12,25 (itemDisable off) */
    w[6] = 0x2C0C0000u | DIALOG_ITEM_EDIT_TEXT;                /* cmpwi r12,16 */
    w[7] = pef_ppc_bc(DK_AT(7), DK_AT(YES), 0x41820000u);      /* beq yes */
    w[8] = 0x280C0008u;                                        /* cmplwi r12,8 */
    w[9] = pef_ppc_bc(DK_AT(9), DK_AT(13), 0x41810000u);       /* bgt high */
    w[10] = 0x280C0004u;                                       /* cmplwi r12,4 */
    w[11] = pef_ppc_bc(DK_AT(11), DK_AT(NO), 0x40800000u);     /* bge no (4..8: controls, statText) */
    w[12] = ch_ppc_branch(DK_AT(12), DK_AT(ORIGINAL), 0);      /* b original (0..3) */
    w[13] = 0x2C0C0020u;                                       /* high: cmpwi r12,32 (iconItem) */
    w[14] = pef_ppc_bc(DK_AT(14), DK_AT(NO), 0x41820000u);     /* beq no */
    w[15] = 0x2C0C0040u;                                       /* cmpwi r12,64 (picItem) */
    w[16] = pef_ppc_bc(DK_AT(16), DK_AT(ORIGINAL), 0x40820000u); /* bne original */
    w[17] = 0x38600000u;                                       /* no: li r3,0 */
    w[18] = ch_ppc_branch(DK_AT(18), DIALOGS_KEYSEL_EPILOGUE, 0);
    w[19] = 0x38600001u;                                       /* yes: li r3,1 */
    w[20] = ch_ppc_branch(DK_AT(20), DIALOGS_KEYSEL_EPILOGUE, 0);
    w[21] = ch_ppc_branch(DK_AT(21), DIALOGS_KEYSEL_SITE + 4u, 0); /* original: continue (r3 = item) */
    w[22] = w[23] = 0x60000000u;                               /* nop nop */
#undef DK_AT
    ch_buf_init(out);
    for (i = 0; i < 24; i++)
        ch_buf_u32(out, w[i]);
}

static void apply_dialogs_classic_focus(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                        const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, DIALOGS_PATH);
    ch_pef p;
    ch_buf old, code, data_grown, grown, stubbuf;
    char sha[65];
    uint32_t stub, slot, grow_at, code_off, toc;
    size_t at;
    static const uint8_t site[16] = {
        0x48, 0x00, 0x73, 0x11, 0x60, 0x00, 0x00, 0x00, 0x80, 0x61, 0x00, 0x38, 0x80, 0x83, 0x00, 0x08
    };
    static const uint8_t epilogue[4] = { 0x38, 0x21, 0x00, 0x40 };
    static const uint8_t setfocus[12] = {
        0x7C, 0x09, 0x40, 0x00, 0x41, 0x82, 0x00, 0x28, 0x80, 0x61, 0x00, 0x38
    };

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, DIALOGS_F06_SHA256) != 0)
        ch_die("Dialogs is not the known D11E4 + F-06 fragment; refusing the classic dialog-focus fix");
    ch_pef_open(old.p, old.len, 0, &p);
    ch_pef_section_image(&p, 0, &code); /* frozen code = pef_dump.section_image(old, 0) */
    if ((size_t)DIALOGS_KEYSEL_SITE + 8 > code.len ||
        memcmp(code.p + DIALOGS_KEYSEL_SITE - 8, site, sizeof site) != 0)
        ch_die("unexpected IsKeyboardSelectableItem bytes at the item-pointer reload");
    if ((size_t)DIALOGS_KEYSEL_EPILOGUE + 4 > code.len ||
        memcmp(code.p + DIALOGS_KEYSEL_EPILOGUE, epilogue, sizeof epilogue) != 0)
        ch_die("unexpected IsKeyboardSelectableItem epilogue");
    toc = ch_pef_fragment_toc(&p);
    ch_pef_close(&p);
    if (toc != DIALOGS_TOC)
        ch_die("unexpected Dialogs TOC");
    stub = (uint32_t)code.len; /* the stub is appended at the end of the code section */
    ch_buf_free(&code);
    pef_grow_data_zero_fill(old.p, old.len, 4u, &data_grown, &slot);
    ch_buf_free(&old);
    if (slot - DIALOGS_TOC != DIALOGS_FOCUS_FLAG_DISP)
        ch_die("flag slot data+0x%x is not TOC+0x%x", slot, DIALOGS_FOCUS_FLAG_DISP);
    dialogs_keysel_stub(stub, &stubbuf);
    ch_pef_grow_code_section(data_grown.p, data_grown.len, stubbuf.p, stubbuf.len, &grown, &grow_at);
    ch_buf_free(&stubbuf);
    ch_buf_free(&data_grown);
    if (grow_at != stub)
        ch_die("code growth offset mismatch");
    code_off = ch_rd32(grown.p + 40 + 20); /* section-0 container offset (frozen reads from new) */
    ch_wr32(grown.p + code_off + DIALOGS_KEYSEL_SITE, ch_ppc_branch(DIALOGS_KEYSEL_SITE, stub, 0));
    /* frozen dialogs_focus_refresh_pef: beq -> nop at the unchanged-item test */
    at = (size_t)code_off + DIALOGS_SETFOCUS_SKIP;
    if (at + 8 > grown.len || memcmp(grown.p + at - 4, setfocus, sizeof setfocus) != 0)
        ch_die("unexpected SetDialogKeyboardFocusItem bytes at the unchanged-item test");
    ch_wr32(grown.p + at, 0x60000000u);
    install_d_fork(work, v, ent, "Dialogs", &grown, ct);
    ch_buf_free(&grown);
}

/* ------------------------------------------------------------------ label assembler (ops 36-38)
 * A small two-pass word list for the frozen stubs whose branches name labels (the Python builds a
 * list of words and (kind, target) tuples, then resolves each tuple at its address). Targets are a
 * label id or an absolute code-section offset. */

enum { LA_B, LA_BL, LA_BEQ, LA_BNE, LA_BGE };
#define LA_MAXW 160u
#define LA_MAXL 8u
#define LA_ABS (-1)

typedef struct {
    uint32_t base;
    size_t n;
    uint32_t w[LA_MAXW];
    signed char kind[LA_MAXW]; /* -1 = plain word */
    int label[LA_MAXW];        /* label id, or LA_ABS with the target in abs_to */
    uint32_t abs_to[LA_MAXW];
    uint32_t lab[LA_MAXL];
    unsigned char lab_set[LA_MAXL];
} ch_lasm;

static void la_init(ch_lasm *a, uint32_t base)
{
    memset(a, 0, sizeof *a);
    a->base = base;
}
static void la_w(ch_lasm *a, uint32_t word)
{
    if (a->n >= LA_MAXW)
        ch_die("stub assembler overflow");
    a->w[a->n] = word;
    a->kind[a->n] = -1;
    a->n++;
}
static void la_br(ch_lasm *a, int kind, int label, uint32_t abs_to)
{
    if (a->n >= LA_MAXW)
        ch_die("stub assembler overflow");
    a->w[a->n] = 0;
    a->kind[a->n] = (signed char)kind;
    a->label[a->n] = label;
    a->abs_to[a->n] = abs_to;
    a->n++;
}
static void la_label(ch_lasm *a, int id)
{
    a->lab[id] = (uint32_t)(4 * a->n);
    a->lab_set[id] = 1;
}
static void la_emit(const ch_lasm *a, ch_buf *out)
{
    size_t i;
    ch_buf_init(out);
    ch_buf_reserve(out, 4 * a->n);
    for (i = 0; i < a->n; i++) {
        uint32_t here = a->base + 4u * (uint32_t)i, to, x = a->w[i];
        if (a->kind[i] >= 0) {
            if (a->label[i] == LA_ABS) {
                to = a->abs_to[i];
            } else {
                if (!a->lab_set[a->label[i]])
                    ch_die("stub assembler: undefined label");
                to = a->base + a->lab[a->label[i]];
            }
            switch (a->kind[i]) {
            case LA_BEQ: x = pef_ppc_bc(here, to, 0x41820000u); break;
            case LA_BNE: x = pef_ppc_bc(here, to, 0x40820000u); break;
            case LA_BGE: x = pef_ppc_bc(here, to, 0x40800000u); break;
            default: x = ch_ppc_branch(here, to, a->kind[i] == LA_BL); break;
            }
        }
        ch_buf_u32(out, x);
    }
}

/* ------------------------------------------------------------------ quickdraw_gqg_guard
 * (FBB-6, owner 2026-12-05 "Guard _eGetQDGlobals"; frozen install_quickdraw_gqg_guard /
 * quickdraw_gqg_guard_pef / _quickdraw_gqg_guard). When a classic program dies through the 68K
 * exception exit its 68K A5 can be left pointing one byte past CurrentA5, and the CFM termination
 * routines that run during ExitTask read the QuickDraw globals through it and fault. Every reader
 * goes through _eGetQDGlobals, which now returns private, valid globals when the A5 world is
 * unusable (A5 odd or unmapped, *A5 odd, or the globals unmapped; Kernel CurrentAddressSpaceID +
 * GetAreaFromAddress decide "mapped"). The last good (A5, p) pair is cached. Must run after the
 * b2s QuickDraw patches (F-01, F-24q). */

#define QUICKDRAW_PATH ":System Libraries:Quickdraw"
#define QUICKDRAW_B2S_SHA256 "8d72342923a6d843adba2fa6b3552f1b9b0a65883907a1f15cce517b3ce739a3"
#define QUICKDRAW_TOC 0xAD4u
#define QUICKDRAW_GQG_SITE 0xAB30u     /* lwz r4,0(r3) (r3 = the 68K A5) */
#define QUICKDRAW_GQG_EPILOGUE 0xAB48u /* addi r1,r1,0x40; lwz r0,8(r1); mtlr r0; blr */
#define QD_PRIVATE_PORT 208u
#define QD_PRIVATE_RGN 316u
#define QD_PRIVATE_MASTER 328u
#define QD_PRIVATE_SIZE 332u

static const uint8_t quickdraw_gqg_bytes[56] = { /* code +0xAB20 .. +0xAB58 */
    0x38, 0x60, 0x00, 0x0d, 0x54, 0x63, 0x04, 0x3e, 0x48, 0x05, 0xd9, 0x29, 0x80, 0x41, 0x00, 0x14,
    0x80, 0x83, 0x00, 0x00, 0x90, 0x81, 0x00, 0x38, 0x80, 0x61, 0x00, 0x38, 0x38, 0xa0, 0x00, 0xca,
    0x38, 0xa5, 0x00, 0x00, 0x7c, 0x65, 0x18, 0x10, 0x38, 0x21, 0x00, 0x40, 0x80, 0x01, 0x00, 0x08,
    0x7c, 0x08, 0x03, 0xa6, 0x4e, 0x80, 0x00, 0x20
};
static const uint16_t qd_arrow_cursor[34] = {
    0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7C00, 0x7E00, 0x7F00, 0x7F80, 0x7C00, 0x6C00,
    0x4600, 0x0600, 0x0300, 0x0300, 0x0000,
    0xC000, 0xE000, 0xF000, 0xF800, 0xFC00, 0xFE00, 0xFF00, 0xFF80, 0xFFC0, 0xFFE0, 0xFE00,
    0xEF00, 0xCF00, 0x8780, 0x0780, 0x0380, 0x0001, 0x0001
};

enum { QG_SLOW, QG_FALLBACK, QG_DONE, QG_MAPPED, QG_SPACE_GLUE, QG_AREA_GLUE };

static uint32_t qd_d16(int32_t x)
{
    if (x < -0x8000 || x >= 0x8000)
        ch_die("displacement 0x%lx out of range", (long)x);
    return (uint32_t)x & 0xFFFFu;
}

static void quickdraw_gqg_guard(uint32_t base, int32_t cache_disp, int32_t block_disp,
                                int32_t space_disp, int32_t area_disp, ch_buf *out)
{
    ch_lasm a;
    uint32_t ca5 = qd_d16(cache_disp), cp = qd_d16(cache_disp + 4), blk = qd_d16(block_disp);
    unsigned k;

    la_init(&a, base);
    la_w(&a, 0x70600001u); la_br(&a, LA_BNE, QG_FALLBACK, 0);            /* andi. r0,r3,1 (odd A5) */
    la_w(&a, 0x80A20000u | ca5); la_w(&a, 0x7C032840u); la_br(&a, LA_BNE, QG_SLOW, 0);
    la_w(&a, 0x80830000u); la_w(&a, 0x80A20000u | cp); la_w(&a, 0x7C042840u);
    la_br(&a, LA_BNE, QG_SLOW, 0);
    la_w(&a, 0x3864FF36u); la_br(&a, LA_B, LA_ABS, QUICKDRAW_GQG_EPILOGUE); /* addi r3,r4,-0xCA */
    la_label(&a, QG_SLOW);
    la_w(&a, 0x90610038u); la_w(&a, 0x7C641B78u); la_br(&a, LA_BL, QG_MAPPED, 0);
    la_br(&a, LA_BNE, QG_FALLBACK, 0);
    la_w(&a, 0x80810038u); la_w(&a, 0x38840003u); la_br(&a, LA_BL, QG_MAPPED, 0);
    la_br(&a, LA_BNE, QG_FALLBACK, 0);
    la_w(&a, 0x80610038u); la_w(&a, 0x80830000u); la_w(&a, 0x70800001u);
    la_br(&a, LA_BNE, QG_FALLBACK, 0);
    la_w(&a, 0x9081003Cu); la_w(&a, 0x3884FF36u); la_br(&a, LA_BL, QG_MAPPED, 0);
    la_br(&a, LA_BNE, QG_FALLBACK, 0);
    la_w(&a, 0x8081003Cu); la_w(&a, 0x38840003u); la_br(&a, LA_BL, QG_MAPPED, 0);
    la_br(&a, LA_BNE, QG_FALLBACK, 0);
    la_w(&a, 0x80610038u); la_w(&a, 0x90620000u | ca5); la_w(&a, 0x8081003Cu);
    la_w(&a, 0x90820000u | cp);
    la_w(&a, 0x3864FF36u); la_br(&a, LA_B, LA_ABS, QUICKDRAW_GQG_EPILOGUE);
    la_label(&a, QG_FALLBACK);
    la_w(&a, 0x38C20000u | blk);                                          /* addi r6,r2,block */
    la_w(&a, 0x80060000u | QD_PRIVATE_MASTER); la_w(&a, 0x2C000000u);
    la_br(&a, LA_BNE, QG_DONE, 0);                                        /* initialized */
    la_w(&a, 0x38000001u); la_w(&a, 0x9006004Cu);                         /* randSeed (+0x4C) = 1 */
    for (k = 0; k < 34; k++) {                                            /* arrow (+0x5E) */
        la_w(&a, 0x38000000u | qd_arrow_cursor[k]);
        la_w(&a, 0xB0060000u | (0x5Eu + 2u * k));
    }
    la_w(&a, 0x38000000u | 10u); la_w(&a, 0xB0060000u | QD_PRIVATE_RGN);  /* rgnSize = 10 */
    la_w(&a, 0x38A60000u | QD_PRIVATE_RGN);                               /* addi r5,r6,region */
    la_w(&a, 0x38060000u | QD_PRIVATE_MASTER);                            /* addi r0,r6,master */
    la_w(&a, 0x90060000u | (QD_PRIVATE_PORT + 24u));                      /* visRgn = &master */
    la_w(&a, 0x90060000u | (QD_PRIVATE_PORT + 28u));                      /* clipRgn = &master */
    la_w(&a, 0x38060000u | QD_PRIVATE_PORT);                              /* addi r0,r6,port */
    la_w(&a, 0xB00600CCu); la_w(&a, 0x5400843Eu); la_w(&a, 0xB00600CAu);  /* thePort (+0xCA) = &port */
    la_w(&a, 0x90A60000u | QD_PRIVATE_MASTER);                            /* master = &region (last) */
    la_label(&a, QG_DONE);
    la_w(&a, 0x7CC33378u); la_br(&a, LA_B, LA_ABS, QUICKDRAW_GQG_EPILOGUE); /* mr r3,r6 */
    la_label(&a, QG_MAPPED); /* cr0 eq <=> the address in r4 is mapped */
    la_w(&a, 0x7C0802A6u); la_w(&a, 0x90010008u); la_w(&a, 0x9421FFB0u); la_w(&a, 0x9081003Cu);
    la_br(&a, LA_BL, QG_SPACE_GLUE, 0); la_w(&a, 0x80410014u);
    la_w(&a, 0x8081003Cu); la_w(&a, 0x38A10040u);
    la_br(&a, LA_BL, QG_AREA_GLUE, 0); la_w(&a, 0x80410014u);
    la_w(&a, 0x2C030000u);
    la_w(&a, 0x38210050u); la_w(&a, 0x80010008u); la_w(&a, 0x7C0803A6u); la_w(&a, 0x4E800020u);
    for (k = 0; k < 2; k++) {
        la_label(&a, k == 0 ? QG_SPACE_GLUE : QG_AREA_GLUE);
        la_w(&a, 0x81820000u | qd_d16(k == 0 ? space_disp : area_disp));
        la_w(&a, 0x90410014u); la_w(&a, 0x800C0000u); la_w(&a, 0x804C0004u);
        la_w(&a, 0x7C0903A6u); la_w(&a, 0x4E800420u);
    }
    la_emit(&a, out);
}

static void apply_quickdraw_gqg_guard(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                      const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, QUICKDRAW_PATH);
    ch_pef p;
    ch_buf old, code, relaid, imp1, imp2, grown_d, body, grown;
    char sha[65];
    uint32_t space_slot = 0, area_slot = 0, cache, block, guard, grow_at, code_off, toc;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, QUICKDRAW_B2S_SHA256) != 0)
        ch_die("QuickDraw is not the known D11E4 + F-01 + F-24q build; refusing the FBB-6 guard");
    ch_pef_open(old.p, old.len, 0, &p);
    ch_pef_section_image(&p, 0, &code); /* frozen code = pef_dump.section_image(old, 0) */
    if (0xAB20u + sizeof quickdraw_gqg_bytes > code.len ||
        memcmp(code.p + 0xAB20u, quickdraw_gqg_bytes, sizeof quickdraw_gqg_bytes) != 0)
        ch_die("unexpected _eGetQDGlobals bytes");
    toc = ch_pef_fragment_toc(&p);
    ch_pef_close(&p);
    if (toc != QUICKDRAW_TOC)
        ch_die("unexpected QuickDraw TOC");
    guard = (uint32_t)code.len;
    ch_buf_free(&code);
    ch_pef_loader_last(old.p, old.len, &relaid);
    ch_buf_free(&old);
    ch_pef_append_import(relaid.p, relaid.len, "Kernel", "CurrentAddressSpaceID", CH_PEF_TVECT_SYMBOL,
                         0, &imp1, &space_slot, NULL);
    ch_buf_free(&relaid);
    ch_pef_append_import(imp1.p, imp1.len, "Kernel", "GetAreaFromAddress", CH_PEF_TVECT_SYMBOL, 0,
                         &imp2, &area_slot, NULL);
    ch_buf_free(&imp1);
    pef_grow_data_zero_fill(imp2.p, imp2.len, 8u + QD_PRIVATE_SIZE, &grown_d, &cache);
    ch_buf_free(&imp2);
    block = cache + 8u;
    quickdraw_gqg_guard(guard, (int32_t)(cache - QUICKDRAW_TOC), (int32_t)(block - QUICKDRAW_TOC),
                        (int32_t)(space_slot - QUICKDRAW_TOC), (int32_t)(area_slot - QUICKDRAW_TOC),
                        &body);
    ch_pef_grow_code_section(grown_d.p, grown_d.len, body.p, body.len, &grown, &grow_at);
    ch_buf_free(&body);
    ch_buf_free(&grown_d);
    if (grow_at != guard)
        ch_die("code growth offset mismatch");
    code_off = ch_rd32(grown.p + 40 + 20); /* section-0 container offset */
    ch_wr32(grown.p + code_off + QUICKDRAW_GQG_SITE, ch_ppc_branch(QUICKDRAW_GQG_SITE, guard, 0));
    install_d_fork(work, v, ent, "QuickDraw", &grown, ct);
    ch_buf_free(&grown);
}

/* ------------------------------------------------------------------ navigation_default_location
 * (D8 completion, adopted by the owner 2026-12-05; frozen install_navigation_default_location).
 * Every Navigation dialog starts where MetaNavigationPanel::GetDefaultLocation puts it, and D11E4's
 * implementation always returns the Desktop. It now returns the folder named by
 * SFSaveDisk/CurDirStore (validated with FSMakeFSSpec), and the Desktop when they are unset or
 * invalid. The function's prologue branches to a new body appended to the code section. */

#define NAVIGATION_PATH ":System Libraries:Navigation"
#define NAVIGATION_SHA256 "bc8850aa0b8c2751010081c2285dab86073c6c41969266419730f30a11104721" /* D11E4 original */
#define NAV_D8_SHA256 "125e11e6755ff69286ce027d3c6058500f5b2107f4cff06c4706c07dcfbcfe21"     /* after D8 */
#define NAV_GETDEFLOC 0x41A44u        /* MetaNavigationPanelGetDefaultLocation */
#define NAV_DESKTOP_CTOR 0x196Cu      /* __ct__15DesktopIconInfoFv */
#define NAV_DESKTOP_MAKEDESC 0x2124u  /* MakeAEDesc__15DesktopIconInfoCFR6AEDescUcUc */
#define NAV_GLUE_SFSAVEDISK 0x5F364u  /* glue first word 8182fae8 */
#define NAV_GLUE_CURDIRSTORE 0x5F6DCu /* glue first word 8182fad4 */
#define NAV_GLUE_FSMAKEFSSPEC 0x60954u /* glue first word 8182fa70 */
#define NAV_GLUE_AECREATEDESC 0x5F484u /* glue first word 8182f934 */

static const uint8_t nav_getdefloc_bytes[32] = {
    0x7c, 0x08, 0x02, 0xa6, 0x93, 0xe1, 0xff, 0xfc, 0x90, 0x01, 0x00, 0x08, 0x94, 0x21, 0xff, 0xa0,
    0x90, 0x61, 0x00, 0x78, 0x90, 0x81, 0x00, 0x7c, 0x90, 0xa1, 0x00, 0x80, 0x80, 0x62, 0xf8, 0xf0
};

enum { NV_DESKTOP, NV_DONE };

static void navigation_default_location(uint32_t base, ch_buf *out)
{
    ch_lasm a;
    la_init(&a, base);
    la_w(&a, 0x7C0802A6u); la_w(&a, 0x93E1FFFCu); la_w(&a, 0x90010008u); la_w(&a, 0x9421FF60u);
    la_w(&a, 0x7CBF2B78u);                                                /* mr r31,r5 (result) */
    la_br(&a, LA_BL, LA_ABS, NAV_GLUE_SFSAVEDISK); la_w(&a, 0x80410014u);
    la_w(&a, 0x7C630734u); la_w(&a, 0x7C6300D0u); la_w(&a, 0xB0610088u);  /* vRefNum = -SFSaveDisk */
    la_br(&a, LA_BL, LA_ABS, NAV_GLUE_CURDIRSTORE); la_w(&a, 0x80410014u);
    la_w(&a, 0x7C641B79u); la_br(&a, LA_BEQ, NV_DESKTOP, 0);              /* mr. r4,r3 (dirID) */
    la_w(&a, 0xA8610088u); la_w(&a, 0x2C030000u); la_br(&a, LA_BGE, NV_DESKTOP, 0);
    la_w(&a, 0x38000000u); la_w(&a, 0x9801008Cu); la_w(&a, 0x38A1008Cu); la_w(&a, 0x38C10038u);
    la_br(&a, LA_BL, LA_ABS, NAV_GLUE_FSMAKEFSSPEC); la_w(&a, 0x80410014u);
    la_w(&a, 0x2C030000u); la_br(&a, LA_BNE, NV_DESKTOP, 0);
    la_w(&a, 0x3C606673u); la_w(&a, 0x60637320u); la_w(&a, 0x38810038u); la_w(&a, 0x38A00046u);
    la_w(&a, 0x7FE6FB78u);                                                /* 'fss ', &spec, 70, result */
    la_br(&a, LA_BL, LA_ABS, NAV_GLUE_AECREATEDESC); la_w(&a, 0x80410014u);
    la_w(&a, 0x2C030000u); la_br(&a, LA_BEQ, NV_DONE, 0);
    la_label(&a, NV_DESKTOP);
    la_w(&a, 0x38610038u); la_br(&a, LA_BL, LA_ABS, NAV_DESKTOP_CTOR); la_w(&a, 0x60000000u);
    la_w(&a, 0x38610038u); la_w(&a, 0x7FE4FB78u); la_w(&a, 0x38A00000u); la_w(&a, 0x38C00000u);
    la_br(&a, LA_BL, LA_ABS, NAV_DESKTOP_MAKEDESC); la_w(&a, 0x60000000u);
    la_label(&a, NV_DONE);
    la_w(&a, 0x382100A0u); la_w(&a, 0x80010008u); la_w(&a, 0x7C0803A6u); la_w(&a, 0x83E1FFFCu);
    la_w(&a, 0x4E800020u);
    la_emit(&a, out);
}

static void apply_navigation_default_location(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                              const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, NAVIGATION_PATH);
    static const struct { uint32_t off, first; const char *name; } glue[4] = {
        { NAV_GLUE_SFSAVEDISK, 0x8182fae8u, "LMGetSFSaveDisk" },
        { NAV_GLUE_CURDIRSTORE, 0x8182fad4u, "LMGetCurDirStore" },
        { NAV_GLUE_FSMAKEFSSPEC, 0x8182fa70u, "FSMakeFSSpec" },
        { NAV_GLUE_AECREATEDESC, 0x8182f934u, "AECreateDesc" },
    };
    ch_pef p;
    ch_buf old, code, body, grown;
    char sha[65];
    uint32_t at, code_off;
    unsigned k;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, NAVIGATION_SHA256) != 0)
        ch_die("Navigation is not the known D11E4 original; refusing the D8 start-folder patch");
    ch_pef_open(old.p, old.len, 0, &p);
    ch_pef_section_image(&p, 0, &code); /* frozen code = pef_dump.section_image(old, 0) */
    ch_pef_close(&p);
    if ((size_t)NAV_GETDEFLOC + sizeof nav_getdefloc_bytes > code.len ||
        memcmp(code.p + NAV_GETDEFLOC, nav_getdefloc_bytes, sizeof nav_getdefloc_bytes) != 0)
        ch_die("unexpected GetDefaultLocation bytes");
    for (k = 0; k < 4; k++)
        if ((size_t)glue[k].off + 4 > code.len || ch_rd32(code.p + glue[k].off) != glue[k].first)
            ch_die("unexpected %s glue", glue[k].name);
    navigation_default_location((uint32_t)code.len, &body);
    ch_buf_free(&code);
    ch_pef_grow_code_section(old.p, old.len, body.p, body.len, &grown, &at);
    ch_buf_free(&body);
    ch_buf_free(&old);
    code_off = ch_rd32(grown.p + 40 + 20); /* section-0 container offset */
    ch_wr32(grown.p + code_off + NAV_GETDEFLOC, ch_ppc_branch(NAV_GETDEFLOC, at, 0));
    install_d_fork(work, v, ent, "Navigation", &grown, ct);
    ch_buf_free(&grown);
}

/* ------------------------------------------------------------------ navigation_putname_select
 * (adopted by the owner 2026-12-05; frozen install_navigation_putname_select). PutFileDialog's
 * InitDialog puts the default name into the name item but never selects it, so typing goes in
 * front of "untitled". The text-setter call now goes through a stub that makes it and then selects
 * the whole name (SelectItemText(item, 0, 32767)), as 7.5.5's Standard File does. */

#define NAV_PUTNAME_CALL 0x24078u
#define NAV_SELECT_ITEM_TEXT 0x3BF6Cu /* SelectItemText__7CDialogFsss */
#define NAV_PTR_GLUE 0x60C9Cu         /* pointer glue (r12 = transition vector) */

static const uint8_t nav_putname_bytes[24] = { /* +0x24064..+0x2407b */
    0xa8, 0x89, 0x06, 0x3c, 0x80, 0x61, 0x01, 0x68, 0x81, 0x41, 0x01, 0x68,
    0x81, 0x6a, 0x00, 0x00, 0x81, 0x8b, 0x00, 0x3c, 0x48, 0x03, 0xcc, 0x25
};

static void apply_navigation_putname_select(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                            const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, NAVIGATION_PATH);
    ch_pef p;
    ch_buf old, code, body, grown;
    ch_lasm a;
    char sha[65];
    uint32_t at, code_off;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, NAVIGATION_SHA256) != 0 && strcmp(sha, NAV_D8_SHA256) != 0)
        ch_die("Navigation is not a known build; refusing the default-name patch");
    ch_pef_open(old.p, old.len, 0, &p);
    ch_pef_section_image(&p, 0, &code); /* frozen code = pef_dump.section_image(old, 0) */
    ch_pef_close(&p);
    if ((size_t)NAV_PUTNAME_CALL + 4 > code.len ||
        memcmp(code.p + NAV_PUTNAME_CALL - 0x14, nav_putname_bytes, sizeof nav_putname_bytes) != 0)
        ch_die("unexpected PutFileDialog::InitDialog bytes");
    /* frozen _navigation_putname_select */
    la_init(&a, (uint32_t)code.len);
    ch_buf_free(&code);
    la_w(&a, 0x90410014u);                                                /* stw r2,20(r1) */
    la_w(&a, 0x7C0802A6u); la_w(&a, 0x90010008u); la_w(&a, 0x9421FFC0u);
    la_w(&a, 0x90610038u); la_w(&a, 0xB081003Cu);                         /* stw r3; sth r4 */
    la_br(&a, LA_BL, LA_ABS, NAV_PTR_GLUE); la_w(&a, 0x80410014u);        /* the original call */
    la_w(&a, 0x80610038u); la_w(&a, 0xA881003Cu); la_w(&a, 0x38A00000u); la_w(&a, 0x38C07FFFu);
    la_br(&a, LA_BL, LA_ABS, NAV_SELECT_ITEM_TEXT);
    la_w(&a, 0x38210040u); la_w(&a, 0x80010008u); la_w(&a, 0x7C0803A6u); la_w(&a, 0x4E800020u);
    la_emit(&a, &body);
    ch_pef_grow_code_section(old.p, old.len, body.p, body.len, &grown, &at);
    ch_buf_free(&body);
    ch_buf_free(&old);
    code_off = ch_rd32(grown.p + 40 + 20); /* section-0 container offset */
    ch_wr32(grown.p + code_off + NAV_PUTNAME_CALL, ch_ppc_branch(NAV_PUTNAME_CALL, at, 1));
    install_d_fork(work, v, ent, "Navigation", &grown, ct);
    ch_buf_free(&grown);
}

/* ------------------------------------------------------------------ same-size code-site patches (ops 39-44)
 * Frozen _code_site_patch_pef / _install_pef_transform and the fscommon / fontobjects / wrapper
 * variants: the data fork must be the known D11E4 original, the bytes at code+site must match, they
 * are replaced in place, and the fork goes back padded to its physical length. Same size, so the
 * frozen installs never touch the catalog. */

typedef struct {
    uint32_t site;
    const uint8_t *old_b;
    const uint8_t *new_b;
    size_t n;
} ch_site_patch;

/* Check the fork's SHA-256 and every site's old bytes, then write the new bytes (all in memory, no
 * catalog). Dies before touching anything when the hash or any site differs. Split out of
 * install_site_patches so the F-30 unit test can drive it on a synthetic fork. */
static void patch_sites_in_fork(ch_buf *old, const char *sha256, const char *sha_msg,
                                const char *site_msg, const ch_site_patch *ps, size_t n_ps)
{
    char sha[65];
    size_t code_off, k;

    ch_sha256_hex(old->p, old->len, sha);
    if (strcmp(sha, sha256) != 0)
        ch_die("%s", sha_msg);
    code_off = ch_rd32(old->p + 40 + 20); /* section-0 container offset */
    for (k = 0; k < n_ps; k++) {
        size_t at = code_off + ps[k].site;
        if (at + ps[k].n > old->len || memcmp(old->p + at, ps[k].old_b, ps[k].n) != 0)
            ch_die(site_msg, ps[k].site);
    }
    for (k = 0; k < n_ps; k++)
        memcpy(old->p + code_off + ps[k].site, ps[k].new_b, ps[k].n);
}

/* sha_msg / site_msg: the frozen error messages (site_msg gets the site offset as %x) */
static void install_site_patches(ch_buf *work, ch_hfs *v, const ch_hfs_file *files, size_t n_files,
                                 const char *path, const char *sha256, const char *sha_msg,
                                 const char *site_msg, const ch_site_patch *ps, size_t n_ps)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, path);
    ch_buf old;

    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    patch_sites_in_fork(&old, sha256, sha_msg, site_msg, ps, n_ps);
    pad_to_physical(&old, ent->d_py_len, path);
    ch_hfs_write_fork(v, work, ent->d_exts, old.p, old.len);
    ch_buf_free(&old);
}

/* op 39 fscommon_trash_closed_buffers (owner decision 2026-12-05, Option 3): TrashBlockRange's
 * early exit on an empty fork buffer queue becomes unconditional-continue, so a _SetEOF right after
 * an _Open trashes the closed file's stale cached buffers (truncate-and-rewrite data loss). */
static const uint8_t fscommon_old[4] = { 0x41, 0x86, 0x00, 0x0C }; /* beq cr1,+0xC */
static const uint8_t fscommon_new[4] = { 0x48, 0x00, 0x00, 0x0C }; /* b +0xC */

static void apply_fscommon_trash_closed_buffers(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    static const ch_site_patch ps[1] = { { 0x17600u, fscommon_old, fscommon_new, 4 } };
    (void)in;
    (void)ct;
    install_site_patches(work, v, files, n_files, ":System Libraries:FSCommon",
                         "d77e5afe4c7de599fc8b1d10eb76610f8b3533ab70e87bec23b9bca7bb8deeb0",
                         "FSCommon is not the known D11E4 original; refusing the TrashBlockRange patch",
                         "unexpected TrashBlockRange bytes (code+0x%x)", ps, 1);
}

/* op 40 fontobjects_keep_family_set (FBB-7, owner Option 1, 2026-12-07): NewFontFamilySet keeps
 * the family record it replaces (every process's font cache still points at it): the free call and
 * its TOC reload become no-ops. */
static const uint8_t fontobjects_old[8] = { 0x48, 0x00, 0x58, 0x95, 0x80, 0x41, 0x00, 0x14 };
static const uint8_t fontobjects_new[8] = { 0x60, 0x00, 0x00, 0x00, 0x60, 0x00, 0x00, 0x00 };

static void apply_fontobjects_keep_family_set(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                              const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    static const ch_site_patch ps[1] = { { 0x8B54u, fontobjects_old, fontobjects_new, 8 } };
    (void)in;
    (void)ct;
    install_site_patches(work, v, files, n_files, ":System Libraries:FontObjectsBundle",
                         "3695f54e541f056aa4d757276531b21a126a1c7cc6043e68b7d0fe6d7460d332",
                         "FontObjectsBundle is not the known D11E4 original; refusing the family-set patch",
                         "unexpected NewFontFamilySet bytes (code+0x%x)", ps, 1);
}

/* op 41 interrupt_wrappers_full_context (FBB-8, owner Option A, 2026-12-07): SoundBundle's
 * SoundCooperativeTaskWrapper and Retrace's ContextWrapper save and restore all 17 emulator
 * registers (mask -1) instead of 0x4F0F. The frozen install patches both files and records one op. */
static const uint8_t wrapper_mask_old[4] = { 0x38, 0x60, 0x4f, 0x0f }; /* li r3,0x4F0F */
static const uint8_t wrapper_mask_new[4] = { 0x38, 0x60, 0xff, 0xff }; /* li r3,-1 */

static void apply_interrupt_wrappers_full_context(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                  const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    static const ch_site_patch sound[2] = { { 0xE9CCu, wrapper_mask_old, wrapper_mask_new, 4 },
                                            { 0xE9ECu, wrapper_mask_old, wrapper_mask_new, 4 } };
    static const ch_site_patch retrace[2] = { { 0xC0Cu, wrapper_mask_old, wrapper_mask_new, 4 },
                                              { 0xC3Cu, wrapper_mask_old, wrapper_mask_new, 4 } };
    (void)in;
    (void)ct;
    install_site_patches(work, v, files, n_files, ":System Libraries:SoundBundle",
                         "2b1fc13e696016349d1dfd9a7eda4fc1cb35e90db11cb295e8d566e4fdf2e321",
                         "SoundBundle is not the known D11E4 original; refusing the FBB-8 patch",
                         "unexpected SoundBundle bytes at code+0x%x", sound, 2);
    install_site_patches(work, v, files, n_files, ":System Libraries:Retrace",
                         "40553330409a5abf527fd30fab27eddbe680a37f280d6c5419c24a07bd4e7e37",
                         "Retrace is not the known D11E4 original; refusing the FBB-8 patch",
                         "unexpected Retrace bytes at code+0x%x", retrace, 2);
}

/* op 42 inputdevices_name_from_record (F-26, owner option 1, 2026-12-06): each input device's
 * registry name comes from its record's address ((rec >> 3) & 0xFFFFFF), not from gDeviceCount. */
static const uint8_t inputdevices_old[8] = { 0x80, 0x62, 0xff, 0xc0, 0x80, 0xa3, 0x00, 0x00 };
static const uint8_t inputdevices_new[8] = { 0x80, 0xa1, 0x00, 0xac, 0x54, 0xa5, 0xea, 0x3e };

static void apply_inputdevices_name_from_record(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    static const ch_site_patch ps[1] = { { 0x6ECu, inputdevices_old, inputdevices_new, 8 } };
    (void)in;
    (void)ct;
    install_site_patches(work, v, files, n_files, ":Hardware Support:InputDevicesServer",
                         "49c538b0183a03bdf669928c240a5b94c4f61b26e80ce767f8d1b0d505bcf562",
                         "InputDevicesServer is not the known D11E4 original; refusing the patch",
                         "unexpected InputDevicesServer bytes at code+0x%x", ps, 1);
}

/* op 43 devices_refnum0_badunit (F-27, same owner decision): Io_Common's Read/Write/Control/Status
 * with ioRefNum 0 return badUnitErr (-21), as the classic Device Manager does. */
static const uint8_t devices_old[40] = {
    0x80, 0x61, 0x00, 0x7c, 0x80, 0x81, 0x00, 0x78, 0xb0, 0x64, 0x00, 0x06, 0x80, 0x61, 0x00, 0x78,
    0x38, 0x81, 0x00, 0x38, 0x4b, 0xff, 0xed, 0x5d, 0x60, 0x00, 0x00, 0x00, 0xb0, 0x61, 0x00, 0x3c,
    0xa8, 0x81, 0x00, 0x3c, 0x2c, 0x04, 0x00, 0x00
};
static const uint8_t devices_new[40] = {
    0xb0, 0x83, 0x00, 0x06, 0xa8, 0x03, 0x00, 0x18, 0x38, 0x60, 0xff, 0xeb, 0x2c, 0x00, 0x00, 0x00,
    0x41, 0x82, 0x00, 0x10, 0x80, 0x61, 0x00, 0x78, 0x38, 0x81, 0x00, 0x38, 0x4b, 0xff, 0xed, 0x55,
    0xb0, 0x61, 0x00, 0x3c, 0x2c, 0x03, 0x00, 0x00
};

static void apply_devices_refnum0_badunit(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                          const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    static const ch_site_patch ps[1] = { { 0x69C4u, devices_old, devices_new, 40 } };
    (void)in;
    (void)ct;
    install_site_patches(work, v, files, n_files, ":System Libraries:Devices",
                         "226117a9a88f07989d771e95adfd87afb9fd604820f8aa2d70fbdeec16775f23",
                         "Devices is not the known D11E4 original; refusing the patch",
                         "unexpected Devices bytes at code+0x%x", ps, 1);
}

/* op devices_dctl_range (F-31, owner option b, 2026-12-19): _eGetDCtlEntry computes index = ~refNum
 * and returns UTableBase[index] when index < UnitNtryCnt, but compares signed, so refNum 0 (index
 * -1) or any positive refNum reads before the unit table (Disk Copy 6 on pm7100 got 'samB').
 * DEVIATION from D11E4: cmpw -> cmplw at code+0x1470, so a negative index fails the bound and the
 * call returns NIL; every valid driver refNum (index 0..count-1) behaves as before. */
static const uint8_t dctl_old[12] = { 0xa8, 0x81, 0x00, 0x38, 0x7c, 0x04, 0x18, 0x00, 0x41, 0x80, 0x00, 0x0c };
static const uint8_t dctl_new[12] = { 0xa8, 0x81, 0x00, 0x38, 0x7c, 0x04, 0x18, 0x40, 0x41, 0x80, 0x00, 0x0c };

static void apply_devices_dctl_range(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                     const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    static const ch_site_patch ps[1] = { { 0x146Cu, dctl_old, dctl_new, 12 } };
    (void)in;
    (void)ct;
    install_site_patches(work, v, files, n_files, ":System Libraries:Devices",
                         "c29da0bb9713c65246761eb0227a239acd8d1a39665ed0d9ec8cbb861718f99f",
                         "Devices is not D11E4 + the F-27 refNum-0 fix; refusing the F-31 patch",
                         "unexpected Devices bytes at code+0x%x", ps, 1);
}

/* install_member_growth: install_menus_growth for any cfrg member `idx` of a data fork (F-33 onward;
 * the frozen Menus copy above stays as it is). Member idx's length grows by `grow`, every member
 * after it shifts by grow; the grown data fork, the edited resource fork and the catalog's logical
 * length go back. `new_fork` and `rsrc` are consumed. */
static void install_member_growth(ch_buf *work, ch_hfs *v, const ch_hfs_file *ent, const char *name,
                                  const ch_menus_member *members, size_t n_members, size_t idx,
                                  uint32_t m_off, uint32_t grow, ch_buf *new_fork, ch_buf *rsrc,
                                  ch_buf *ct)
{
    ch_buf padded;
    size_t i, dlen_off;
    uint32_t new_len = (uint32_t)new_fork->len;

    for (i = 0; i < n_members; i++) {
        if (i == idx)
            ch_wr32(rsrc->p + members[i].p + 28, members[i].ln + grow);
        else if (members[i].off > m_off)
            ch_wr32(rsrc->p + members[i].p + 24, members[i].off + grow);
    }
    if (new_len > ent->d_py_len)
        ch_die("%s grows to %lu B, beyond its %u B allocation", name, (unsigned long)new_len,
               ent->d_py_len);
    ch_buf_init(&padded);
    ch_buf_put(&padded, new_fork->p, new_fork->len);
    ch_buf_zero(&padded, ent->d_py_len - new_fork->len);
    ch_hfs_write_fork(v, work, ent->d_exts, padded.p, padded.len);
    ch_buf_free(&padded);
    ch_buf_free(new_fork);
    ch_buf_init(&padded);
    ch_buf_put(&padded, rsrc->p, rsrc->len);
    pad_to_physical(&padded, ent->r_py_len, name);
    ch_hfs_write_fork(v, work, ent->r_exts, padded.p, padded.len);
    ch_buf_free(&padded);
    ch_buf_free(rsrc);
    dlen_off = (size_t)ent->leaf_node * 512 + ent->data_off + 26;
    if (dlen_off + 4 > ct->len)
        ch_die("catalog record runs past the end of the catalog fork");
    ch_wr32(ct->p + dlen_off, new_len);
    ch_hfs_write_fork(v, work, v->ct_exts, ct->p, ct->len);
}

/* op coreresources_lang_check (F-33, owner option a, 2026-12-19). DetermineLocalization reads every
 * opened file's 'lang' resources as Copland language descriptors, and LanguagesBoot's
 * LNGRestartResourceIterator then walks offsets taken from them with no bounds check: a program's own
 * 'lang' data (Apple Printer Utility's Japanese font table) sends the resource server outside the
 * buffer and the system stops. DEVIATION from D11E4: after each 'lang' read, a stub appended to the
 * code section checks the walk's bounds (B = the resource, n = its size): n >= 0x34; if the word at
 * B+0x28 is not 0, p = 0x2C + the word at B+0x30, then p+0x1C, q+10 (q = p + u16 at p+0x18) and
 * p + u16 at p+0x1A must lie inside n. A resource that fails makes the whole file unlocalized: both
 * buffers are freed and the function takes its own no-'lang' path (SetLangContainer(this, 0), return
 * -192). Only the restart's reads are checked; later iteration of a resource that passes is as D11E4
 * does it. */
#define CORERES_PATH ":System Libraries:CoreResources"
#define CORERES_SHA256 "cb7c28c4faa4d5e1446f69c28ad59eb29060b5f0bc96b2141e4750e62ae1da1b" /* D11E4 */
#define CORERES_MEMBER 0u           /* the CoreResources fragment; member 1 (448 B) follows it */
#define CORERES_SITE 0xB48Cu        /* lwz r3,316(r1): the read succeeded, load the buffer */
#define CORERES_RESUME 0xB490u      /* lwz r3,16(r3) */
#define CORERES_UNLOCALIZED 0xB1D0u /* the no-'lang' path; it uses r29 as 0 */
#define CORERES_ALLOC_FREE 0x1AC4u  /* Alloc_Free (local) */
#define CORERES_STUB_WORDS 28u

static void coreres_lang_stub(uint32_t s, ch_buf *out)
{
    const uint32_t good = s + 0x58u, bad = s + 0x5Cu;
    uint32_t w[CORERES_STUB_WORDS];
    unsigned k;

    w[0] = 0x8061013Cu;                         /* lwz r3,316(r1)   B (the replaced word) */
    w[1] = 0x80810138u;                         /* lwz r4,312(r1)   n */
    w[2] = 0x28040034u;                         /* cmplwi r4,0x34 */
    w[3] = pef_ppc_bc(s + 0x0Cu, bad, 0x41800000u);  /* blt bad */
    w[4] = 0x80A30028u;                         /* lwz r5,0x28(r3) */
    w[5] = 0x2C050000u;                         /* cmpwi r5,0 */
    w[6] = pef_ppc_bc(s + 0x18u, good, 0x41820000u); /* beq good: nothing to walk */
    w[7] = 0x80A30030u;                         /* lwz r5,0x30(r3) */
    w[8] = 0x38A5002Cu;                         /* addi r5,r5,0x2C  p */
    w[9] = 0x7C052040u;                         /* cmplw r5,r4 */
    w[10] = pef_ppc_bc(s + 0x28u, bad, 0x40800000u); /* bge bad */
    w[11] = 0x7CC52050u;                        /* subf r6,r5,r4   n - p */
    w[12] = 0x2806001Cu;                        /* cmplwi r6,0x1C */
    w[13] = pef_ppc_bc(s + 0x34u, bad, 0x41800000u); /* blt bad */
    w[14] = 0x7CE32A14u;                        /* add r7,r3,r5    B + p */
    w[15] = 0xA1070018u;                        /* lhz r8,0x18(r7) */
    w[16] = 0x3908000Au;                        /* addi r8,r8,10 */
    w[17] = 0x7C083040u;                        /* cmplw r8,r6 */
    w[18] = pef_ppc_bc(s + 0x48u, bad, 0x41810000u); /* bgt bad */
    w[19] = 0xA127001Au;                        /* lhz r9,0x1A(r7) */
    w[20] = 0x7C093040u;                        /* cmplw r9,r6 */
    w[21] = pef_ppc_bc(s + 0x54u, bad, 0x41810000u); /* bgt bad */
    w[22] = ch_ppc_branch(good, CORERES_RESUME, 0);  /* good: b back, r3 = B */
    w[23] = ch_ppc_branch(bad, CORERES_ALLOC_FREE, 1); /* bad: bl Alloc_Free(B) */
    w[24] = 0x80610198u;                        /* lwz r3,408(r1)  the id array */
    w[25] = ch_ppc_branch(s + 0x64u, CORERES_ALLOC_FREE, 1); /* bl Alloc_Free */
    w[26] = 0x3BA00000u;                        /* li r29,0 */
    w[27] = ch_ppc_branch(s + 0x6Cu, CORERES_UNLOCALIZED, 0); /* b the no-'lang' path */
    for (k = 0; k < CORERES_STUB_WORDS; k++) {
        uint8_t b[4];
        ch_wr32(b, w[k]);
        ch_buf_put(out, b, 4);
    }
}

static void apply_coreresources_lang_check(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                           const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    static const uint32_t site_old[2] = { 0x8061013Cu, 0x80630010u };
    static const uint32_t path_old[2] = { 0x806101F8u, 0x38800000u };
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, CORERES_PATH);
    ch_buf old, rsrc, extra, grown, new_fork;
    ch_menus_member *members;
    size_t n_members, m_off, m_len, code_off, code_len, pad;
    uint32_t stub, start;
    char sha[65];
    unsigned k;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, CORERES_SHA256) != 0)
        ch_die("CoreResources is not the known D11E4 original; refusing the F-33 patch");
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    n_members = cfrg_members(rsrc.p, rsrc.len, &members);
    if (n_members <= CORERES_MEMBER)
        ch_die("CoreResources has no cfrg member 0");
    m_off = members[CORERES_MEMBER].off;
    m_len = members[CORERES_MEMBER].ln;
    if (m_off != 0 || m_len > old.len)
        ch_die("unexpected CoreResources cfrg member 0");
    code_off = ch_rd32(old.p + 40 + 20);
    code_len = ch_rd32(old.p + 40 + 16);
    for (k = 0; k < 2; k++) {
        if (ch_rd32(old.p + code_off + CORERES_SITE + 4 * k) != site_old[k] ||
            ch_rd32(old.p + code_off + CORERES_UNLOCALIZED + 4 * k) != path_old[k])
            ch_die("unexpected DetermineLocalization bytes");
    }
    if (ch_rd32(old.p + code_off + CORERES_ALLOC_FREE) != 0x7C0802A6u)
        ch_die("unexpected Alloc_Free prologue");
    /* The code section ends unaligned (0x24EFF): pad to a word, then the stub, then zeros to a
     * multiple of 16 so the sections after it keep their file alignment. */
    pad = (4u - (code_len & 3u)) & 3u;
    stub = (uint32_t)(code_len + pad);
    ch_buf_init(&extra);
    ch_buf_zero(&extra, pad);
    coreres_lang_stub(stub, &extra);
    ch_buf_zero(&extra, (16u - (extra.len & 15u)) & 15u);
    ch_pef_grow_code_section(old.p, m_len, extra.p, extra.len, &grown, &start);
    if (start != code_len)
        ch_die("code growth offset mismatch");
    ch_wr32(grown.p + code_off + CORERES_SITE, ch_ppc_branch(CORERES_SITE, stub, 0));
    ch_buf_init(&new_fork);
    ch_buf_put(&new_fork, grown.p, grown.len);
    ch_buf_put(&new_fork, old.p + m_len, old.len - m_len);
    install_member_growth(work, v, ent, "CoreResources", members, n_members, CORERES_MEMBER,
                          (uint32_t)m_off, (uint32_t)extra.len, &new_fork, &rsrc, ct);
    ch_buf_free(&grown);
    ch_buf_free(&extra);
    ch_buf_free(&old);
    free(members);
}

/* op fontobjects_fond_style_check (F-34, owner 2026-12-19, "check the font record's offsets and skip
 * bad ones"). Every resource file D11E4 opens has its fonts registered (_eFORegisterFontsInFile, one
 * NewFontFamilySet + CheckForValidFOND per FOND, then AddFONDFontObjects). Nothing checks that the
 * record's style table (FOND + ffStylOff, 58 bytes) lies inside the record. MacBench keeps 60-byte
 * private records under FOND (ffStylOff 0x13F6F310) and the Finder dies: first in CountUniqueStyles,
 * and, once that read is covered, in FOND_GetNameTable under AddFONDFontObjects, which reads the
 * resource itself (VERIFIED 2026-12-19, runs 20261219_220842 and 20261219_225041). So a bad record
 * is refused, not repaired. Three DEVIATIONS from D11E4:
 *  1. CheckForValidFOND's copy path (storage 1, the path registration takes when the caller's flag
 *     0x2 is set; the record is a private copy of known size n): a stub appended to the code section
 *     refuses the record when n < 54 (shorter than the fixed header D11E4 itself reads at +52), when
 *     ffStylOff is negative, or when ffStylOff + 58 > n (ffStylOff 0 = no style table, accepted). A
 *     refused record takes D11E4's own invalid-FOND exit: result -1, the copy freed, and
 *     NewFontFamilySet then asserts (line 386) and returns -1, as for D11E4's numAssoc < 0 check.
 *     Only ffStylOff is checked (the fork has 64 bytes of slack); the storage-0 path keeps a pointer
 *     into the resource with no size at hand and is not checked (a known gap);
 *  2. D11E4 stores the copy's address in the family set (code+0x86FC) and then frees the copy on the
 *     way out (MemDbgDisposeVariable at code+0x8758), so every storage-1 entry points at freed memory
 *     (VERIFIED 2026-12-19: a build that only repaired the copy left MacBench's crash unchanged). The
 *     success path now branches past the free (code+0x8714: b +0x44 -> b +0x74, to the function's
 *     return, which loads the same result). DeleteMatchingFontFamilySets frees only storage-3 entries
 *     and the register loop passes only storage 0 or 1, so nothing else frees the copy: it stays
 *     allocated (a small leak per registered FOND), as op 40 keeps replaced family records for the
 *     same reason (other processes' font caches still point at them);
 *  3. the register loop ignores NewFontFamilySet's result and calls AddFONDFontObjects with the family
 *     index of the previous record (92(r1)). code+0x94E4..0x9520 is rewritten in place, same length:
 *     a nonzero result (or the earlier Get1IndResource error, which reaches the same place) now goes
 *     to the next record (code+0x958C). The space comes from reading the list head from r6 instead of
 *     reloading it, and from letting a NULL family entry fall through into its assert (line 671),
 *     which then continues at code+0x9554 exactly as before. */
#define FONTOBJ_PATH ":System Libraries:FontObjectsBundle"
#define FONTOBJ_SHA256 "1bc60fdb4fbaae71c38be2f23849149fbfaa43f8fe328a5fd71247e23d329dfe" /* D11E4 + op 40 */
#define FONTOBJ_MEMBER 0u      /* FontObjects; member 1 (FontObjectGlobals, 608 B) follows it */
#define FONTOBJ_SITE 0x86F4u   /* lwz r3,60(r1): the FOND copy was read, load it */
#define FONTOBJ_RESUME 0x86F8u /* lwz r4,132(r1) */
#define FONTOBJ_FREE 0x8758u   /* the shared exit: free the copy, return 56(r1) */
#define FONTOBJ_STUB_WORDS 15u
#define FONTOBJ_KEEP 0x8714u   /* b to the free (+0x44); becomes b to the return (+0x74) */
#define FONTOBJ_LOOP 0x94E4u   /* register loop, right after bl NewFontFamilySet */
#define FONTOBJ_LOOP_WORDS 16u

static const uint32_t fontobj_loop_old[FONTOBJ_LOOP_WORDS] = {
    0x80810044u, 0x2C040001u, 0x408200A0u, 0x80A2FEACu, 0x80C50000u, 0x90C10060u, 0x80E1005Cu,
    0x54E8103Au, 0x7D083814u, 0x5508103Au, 0x81210060u, 0x39290008u, 0x7D49402Eu, 0x2C8A0000u,
    0x41860008u, 0x48000034u
};
static const uint32_t fontobj_loop_new[FONTOBJ_LOOP_WORDS] = {
    0x2C030000u, /* cmpwi r3,0          NewFontFamilySet's result */
    0x408200A4u, /* bne 0x958C          refused: next record */
    0x80810044u, /* lwz r4,68(r1)       storage, as before */
    0x2C040001u, /* cmpwi r4,1 */
    0x40820098u, /* bne 0x958C */
    0x80A2FEACu, /* lwz r5,-340(r2) */
    0x80C50000u, /* lwz r6,0(r5)        the family list */
    0x90C10060u, /* stw r6,96(r1) */
    0x80E1005Cu, /* lwz r7,92(r1)       family index */
    0x54E8103Au, /* slwi r8,r7,2 */
    0x7D083814u, /* addc r8,r8,r7 */
    0x5508103Au, /* slwi r8,r8,2        index * 20 */
    0x39260008u, /* addi r9,r6,8        (was lwz r9,96(r1); addi r9,r9,8) */
    0x7D49402Eu, /* lwzx r10,r9,r8 */
    0x2C8A0000u, /* cmpwi cr1,r10,0 */
    0x40860034u  /* bne cr1,0x9554     NULL entry falls into the assert at 0x9524 */
};

static void fontobj_style_stub(uint32_t s, ch_buf *out)
{
    const uint32_t bad = s + 0x2Cu, done = s + 0x38u;
    uint32_t w[FONTOBJ_STUB_WORDS];
    unsigned k;

    w[0] = 0x8061003Cu;                              /* lwz r3,60(r1)   the copy (the replaced word) */
    w[1] = 0x80810040u;                              /* lwz r4,64(r1)   its size n */
    w[2] = 0x28040036u;                              /* cmplwi r4,54    the fixed header fits? */
    w[3] = pef_ppc_bc(s + 0x0Cu, bad, 0x41800000u);  /* blt bad */
    w[4] = 0x80A30018u;                              /* lwz r5,0x18(r3) ffStylOff */
    w[5] = 0x2C050000u;                              /* cmpwi r5,0 */
    w[6] = pef_ppc_bc(s + 0x18u, done, 0x41820000u); /* beq done        no style table */
    w[7] = pef_ppc_bc(s + 0x1Cu, bad, 0x41800000u);  /* blt bad         negative offset */
    w[8] = 0x38E5003Au;                              /* addi r7,r5,58   end of the table */
    w[9] = 0x7C072040u;                              /* cmplw r7,r4 */
    w[10] = pef_ppc_bc(s + 0x28u, done, 0x40810000u);/* ble done        the table fits */
    w[11] = 0x38A0FFFFu;                             /* bad: li r5,-1   D11E4's invalid-FOND result */
    w[12] = 0x90A10038u;                             /* stw r5,56(r1) */
    w[13] = ch_ppc_branch(s + 0x34u, FONTOBJ_FREE, 0); /* b 0x8758: free the copy, return -1 */
    w[14] = ch_ppc_branch(done, FONTOBJ_RESUME, 0);  /* done: b back, r3 = the copy */
    for (k = 0; k < FONTOBJ_STUB_WORDS; k++) {
        uint8_t b[4];
        ch_wr32(b, w[k]);
        ch_buf_put(out, b, 4);
    }
}

static void apply_fontobjects_fond_style_check(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                               const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, FONTOBJ_PATH);
    ch_buf old, rsrc, extra, grown, new_fork;
    ch_menus_member *members;
    size_t n_members, m_len, code_off, code_len;
    uint32_t start;
    unsigned k;
    char sha[65];

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, FONTOBJ_SHA256) != 0)
        ch_die("FontObjectsBundle is not D11E4 + the FBB-7 family-set fix; refusing the F-34 patch");
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    n_members = cfrg_members(rsrc.p, rsrc.len, &members);
    if (n_members <= FONTOBJ_MEMBER || members[FONTOBJ_MEMBER].off != 0 ||
        members[FONTOBJ_MEMBER].ln > old.len)
        ch_die("unexpected FontObjectsBundle cfrg member 0");
    m_len = members[FONTOBJ_MEMBER].ln;
    code_off = ch_rd32(old.p + 40 + 20);
    code_len = ch_rd32(old.p + 40 + 16);
    if (code_len & 3u)
        ch_die("FontObjects code section does not end on a word");
    if (ch_rd32(old.p + code_off + FONTOBJ_SITE) != 0x8061003Cu ||
        ch_rd32(old.p + code_off + FONTOBJ_RESUME) != 0x80810084u ||
        ch_rd32(old.p + code_off + FONTOBJ_KEEP) != 0x48000044u)
        ch_die("unexpected CheckForValidFOND bytes");
    for (k = 0; k < FONTOBJ_LOOP_WORDS; k++)
        if (ch_rd32(old.p + code_off + FONTOBJ_LOOP + 4u * k) != fontobj_loop_old[k])
            ch_die("unexpected FORegisterFontsInFile bytes (code+0x%x)", FONTOBJ_LOOP + 4u * k);
    ch_buf_init(&extra);
    fontobj_style_stub((uint32_t)code_len, &extra);
    ch_buf_zero(&extra, (16u - (extra.len & 15u)) & 15u);
    ch_pef_grow_code_section(old.p, m_len, extra.p, extra.len, &grown, &start);
    if (start != code_len)
        ch_die("code growth offset mismatch");
    ch_wr32(grown.p + code_off + FONTOBJ_SITE, ch_ppc_branch(FONTOBJ_SITE, (uint32_t)code_len, 0));
    ch_wr32(grown.p + code_off + FONTOBJ_KEEP, 0x48000074u);
    for (k = 0; k < FONTOBJ_LOOP_WORDS; k++)
        ch_wr32(grown.p + code_off + FONTOBJ_LOOP + 4u * k, fontobj_loop_new[k]);
    ch_buf_init(&new_fork);
    ch_buf_put(&new_fork, grown.p, grown.len);
    ch_buf_put(&new_fork, old.p + m_len, old.len - m_len);
    install_member_growth(work, v, ent, "FontObjectsBundle", members, n_members, FONTOBJ_MEMBER, 0u,
                          (uint32_t)extra.len, &new_fork, &rsrc, ct);
    ch_buf_free(&grown);
    ch_buf_free(&extra);
    ch_buf_free(&old);
    free(members);
}

/* op chooser_no_appletalk (F-30, owner 2026-12-19, "let the Chooser run without AppleTalk"). The
 * Chooser quits silently at start when Open Transport cannot open AppleTalk (pm7500 and pmg3dt:
 * OTAsyncOpenAppleTalkServices returns -3201). Two same-size edits in its code fragment:
 *  P1 code+0xAB90 (OTCreateZonesEnumerator): `beq` (scan failed -> delete the zone list) becomes
 *     `nop`, so the enumerator is returned as a finished, empty list; the Chooser then lays out
 *     its window without a zone list. A working AppleTalk never takes that branch.
 *  P2 code+0x2E0 (AppleTalkLookup::Init): `or r31,r3,r3` becomes `li r31,0`, so a failed NBP
 *     mapper open leaves an empty entity list instead of failing Initialize. No effect when the
 *     mapper opens (r3 is already 0).
 * DEVIATION from D11E4: the Chooser runs without AppleTalk; AppleTalk-only printing still fails. */
static const uint8_t chooser_p1_old[4] = { 0x41, 0x82, 0x00, 0x0C };
static const uint8_t chooser_p1_new[4] = { 0x60, 0x00, 0x00, 0x00 };
static const uint8_t chooser_p2_old[4] = { 0x7C, 0x7F, 0x1B, 0x78 };
static const uint8_t chooser_p2_new[4] = { 0x3B, 0xE0, 0x00, 0x00 };
static const ch_site_patch chooser_ps[2] = { { 0xAB90u, chooser_p1_old, chooser_p1_new, 4 },
                                             { 0x2E0u, chooser_p2_old, chooser_p2_new, 4 } };
#define CHOOSER_SHA256 "a957b03260a28ac1b003b75a0e5a99b86c5e01273115f5f66b0b3aea98dbce8b"
#define CHOOSER_SHA_MSG "Chooser is not the known D11E4 original; refusing the F-30 patch"
#define CHOOSER_SITE_MSG "unexpected Chooser bytes at code+0x%x"

#ifdef GOLDENPATCH_RSRC_TEST
/* F-30 hook: run the Chooser's two-site patch on a synthetic fork. sha_override NULL = the real
 * D11E4 Chooser hash (a synthetic fork then dies on the hash check); non-NULL stands in for it so
 * the site checks and the byte edits can be tested asset-free. */
void ch_stage4b_test_chooser_patch(ch_buf *fork, const char *sha_override)
{
    patch_sites_in_fork(fork, sha_override ? sha_override : CHOOSER_SHA256, CHOOSER_SHA_MSG,
                        CHOOSER_SITE_MSG, chooser_ps, 2);
}
#endif

static void apply_chooser_no_appletalk(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                       const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    install_site_patches(work, v, files, n_files, ":Mac OS Folder:Apple Menu Items:Chooser",
                         CHOOSER_SHA256, CHOOSER_SHA_MSG, CHOOSER_SITE_MSG, chooser_ps, 2);
}

/* op aedatamodel_desc_check (F-32, owner 2026-12-20: "AEDataModel checks that the descriptor is its
 * own and otherwise returns -1704, errAENotAEDesc"). D11E4's AEDataModel reads dataHandle+8
 * unchecked, so a program that passes a descriptor whose dataHandle is not one of the library's own
 * 0x18-byte records (VISE installers: the 'from' attribute's value; the Finder alias path:
 * dataHandle 0x009A0002) takes a task exception. Two sub-descriptor funnels get a guard:
 *  A code+0xDC84 _eAEConvertDescToSubDesc (the word `lwz r4,0x38(r1)`, after the null test)
 *  B code+0xDB68 _eAEConvertAppleEventAttributesToSubDesc (`lwz r7,0x38(r1)`, after its type test)
 * Each becomes a branch to an appended stub that calls Valid(desc) and, when it refuses, returns
 * -1704: A loads -1704 and leaves through its epilogue (+0xDCD4, which returns the result slot's
 * register r3 after addi/lwz/mtlr/blr); B branches to its own existing `li r3,-1704` exit (+0xDB40).
 * Valid(desc): dataHandle D is word aligned, readable for 0x18 bytes (Kernel:CheckUserAccess, one
 * new import), starts with 'aevt' (the tag the library's one allocator stores), and its root (D+8)
 * is 0 or a readable aligned word. dataHandle 0 is never probed (the caller tested AEDescIsNull);
 * root 0 is accepted without a probe (address 0 reads as accessible, measured 2026-12-20). A
 * non-zero probe status is "bad". Appended code is 120 words (480 B): the first 62 as above.
 * Owner 2026-12-20 ("All 8 spots, test first") widened the guard to six more funnels that read a
 * caller descriptor's record before any guarded call (gap analysis; each stub is the same pattern,
 * `lwz r3,<desc slot>; bl Valid; cmpwi; bne fail`, then the displaced word and a branch back):
 *  C1 +0x78B8 _eAEDuplicateDesc (also AECoerceDesc to the same type, the target/reply descriptor of
 *     AECreateAppleEvent): fail = result slot -1704, then the function's own `result != 0` tail +0x79FC
 *  C2 +0x7784 _eAEDisposeDesc, after its null test (null never probes): fail = AEClearDesc on the
 *     descriptor, return -1704 through the epilogue +0x7840
 *  C3 +0x6608 _eAEConvertDescToAEDF: fail = its own `li r3,-1704` (+0x6600)
 *  C4 +0x4EC4 AddUnusedParameter: fail = its null exit +0x4EBC (returns 0; the caller's next,
 *     guarded, call returns -1704)
 *  C5 +0x508C RemoveUnusedParameter: fail = its null exit +0x5084 (same)
 *  C6 +0xBF9C _eAECreateStreamToAppendDescList: no null test in the original and a null list only
 *     faults there (AEGetDescNodeTreeRoot reads 8(0)), and no creator makes a null list, so a null
 *     dataHandle fails too (no probe); fail = *stream = 0, return -1704 through the epilogue +0xC1CC
 *  C7 +0x43B0 AEConvertDescToAppleEvent (the one function behind AECreateAppleEvent, AECustomCreateAppleEvent,
 *     AEConvertAEDFToAppleEvent and AEConvertStreamToAppleEvent), the target address descriptor at 0x80(r1),
 *     found by the sweep after the eight-site run (AECreateAttrsNodeTree, its only user, called
 *     AEGetDescNodeTreeDepth on it unchecked). The guard sits at the top of the function, before the result
 *     event is created, so nothing is allocated yet: a null dataHandle or a refused record leaves through
 *     the function's own epilogue (+0x4764) with -1704 (r31 and LR restored there).
 * DEVIATION from D11E4: a foreign descriptor fails with -1704 instead of faulting; stale
 * (freed, unreused) descriptors still pass. AEGetAppleEventCommonData (no error channel) and the
 * AESubDesc calls stay unguarded. */
#define AEDM_PATH ":System Libraries:AEDataModel"
#define AEDM_SHA256 "81046974f7b90bd55342cc2407ddf67973deff35d0d97ee29b158ef6547d06de"
#define AEDM_CODE_LEN 0xF4D8u
#define AEDM_SITE_A 0xDC84u    /* lwz r4,0x38(r1) */
#define AEDM_RESUME_A 0xDC88u
#define AEDM_EXIT_A 0xDCD4u    /* epilogue: addi r1,r1,64; lwz r0,8(r1); mtlr r0; blr */
#define AEDM_SITE_B 0xDB68u    /* lwz r7,0x38(r1) */
#define AEDM_RESUME_B 0xDB6Cu
#define AEDM_FAIL_B 0xDB40u    /* li r3,-1704 ; b epilogue */
#define AEDM_STUB_WORDS 130u
#define AEDM_STUB_PAD 520u
#define AEDM_CSTUBS 0x100u     /* offset in the appended area of the C1..C6 stubs (after A/B/Valid + pad) */
#define AEDM_C1_SITE 0x78B8u   /* lwz r3,0x78(r1) */
#define AEDM_C1_RESUME 0x78BCu
#define AEDM_C1_FAIL 0x79FCu   /* the function's `result != 0` tail */
#define AEDM_C2_SITE 0x7784u   /* lwz r4,0x58(r1) */
#define AEDM_C2_RESUME 0x7788u
#define AEDM_C2_CLEAR 0xEEC4u  /* _eAEClearDesc glue */
#define AEDM_C2_EXIT 0x7840u   /* epilogue: addi r1,r1,64; ... blr */
#define AEDM_C3_SITE 0x6608u   /* lwz r3,0x78(r1) */
#define AEDM_C3_RESUME 0x660Cu
#define AEDM_C3_FAIL 0x6600u   /* li r3,-1704 ; b epilogue */
#define AEDM_C4_SITE 0x4EC4u   /* lwz r3,0x78(r1) */
#define AEDM_C4_RESUME 0x4EC8u
#define AEDM_C4_FAIL 0x4EBCu   /* li r3,0 ; b epilogue */
#define AEDM_C5_SITE 0x508Cu   /* lwz r3,0x68(r1) */
#define AEDM_C5_RESUME 0x5090u
#define AEDM_C5_FAIL 0x5084u   /* li r3,0 ; b epilogue */
#define AEDM_C6_SITE 0xBF9Cu   /* lwz r3,0x6C(r1) */
#define AEDM_C6_RESUME 0xBFA0u
#define AEDM_C6_EXIT 0xC1CCu   /* epilogue: addi r1,r1,80; lwz r0,8(r1); mtlr r0; blr */
#define AEDM_C7_STUB 0x1DCu    /* offset in the appended area of the C7 stub (after C6) */
#define AEDM_C7_SITE 0x43B0u   /* li r3,0 */
#define AEDM_C7_RESUME 0x43B4u
#define AEDM_C7_EXIT 0x4764u   /* epilogue: addi r1,r1,96; lwz r0,8(r1); mtlr r0; lwz r31,-4(r1); blr */
#define AEDM_ERR_NOT_AE_DESC 0x3860F958u /* li r3,-1704 */

/* unmodified words around the sites (code offset, word) */
static const struct { uint32_t off, w; } aedm_expect[] = {
    { 0xDC6Cu, 0x48001469u }, { 0xDC78u, 0x4182000Cu }, { 0xDC7Cu, 0x3860F935u },
    { 0xDC80u, 0x48000054u }, { 0xDC84u, 0x80810038u }, { 0xDC88u, 0x38A00000u },
    { 0xDCD4u, 0x38210040u },
    { 0xDB3Cu, 0x4182000Cu }, { 0xDB40u, 0x3860F958u }, { 0xDB44u, 0x48000070u },
    { 0xDB5Cu, 0x4186000Cu }, { 0xDB60u, 0x3860F959u }, { 0xDB64u, 0x48000050u },
    { 0xDB68u, 0x80E10038u }, { 0xDB6Cu, 0x39000000u }, { 0xDBB4u, 0x38210040u },
    /* C1..C6 (site, resume word and failure exit of each) */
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

/* The PEF TVector call of Kernel:CheckUserAccess (r3,r4,r5 already set): 7 words. */
#define AEDM_CALL(slot_disp) \
    (0x81820000u | ((slot_disp) & 0xFFFFu)), 0x90410014u, 0x800C0000u, 0x804C0004u, 0x7C0903A6u, \
    0x4E800421u, 0x80410014u

/* The six C stubs (words at s+AEDM_CSTUBS..): lwz r3,slot(r1); bl Valid; cmpwi r3,0; bne fail; the
 * displaced word; b resume; then the failure exit. The shared three-word guard prefix is `guard`. */
static unsigned aedm_guard(uint32_t s, uint32_t *w, unsigned k, uint32_t slot_word, uint32_t valid,
                           uint32_t fail)
{
    const uint32_t a = s + 4u * k;
    w[k] = slot_word;
    w[k + 1] = ch_ppc_branch(a + 4u, valid, 1);
    w[k + 2] = 0x2C030000u;
    w[k + 3] = pef_ppc_bc(a + 12u, fail, 0x40820000u);
    return k + 4u;
}

static void aedm_cstubs(uint32_t s, uint32_t *w)
{
    const uint32_t valid = s + 0x38u;
    uint32_t a, fail;
    unsigned k = AEDM_CSTUBS / 4u;

    /* C1: fail = li r3,-1704; stw r3,0x38(r1); b tail */
    a = s + 4u * k;
    fail = a + 0x18u;
    k = aedm_guard(s, w, k, 0x80610078u, valid, fail);
    w[k++] = 0x80610078u;
    w[k] = ch_ppc_branch(s + 4u * k, AEDM_C1_RESUME, 0);
    k++;
    w[k++] = AEDM_ERR_NOT_AE_DESC;
    w[k++] = 0x90610038u;
    w[k] = ch_ppc_branch(s + 4u * k, AEDM_C1_FAIL, 0);
    k++;

    /* C2: fail = AEClearDesc(desc); restore r2; li r3,-1704; b epilogue */
    a = s + 4u * k;
    fail = a + 0x18u;
    k = aedm_guard(s, w, k, 0x80610058u, valid, fail);
    w[k++] = 0x80810058u;
    w[k] = ch_ppc_branch(s + 4u * k, AEDM_C2_RESUME, 0);
    k++;
    w[k++] = 0x80610058u;
    w[k] = ch_ppc_branch(s + 4u * k, AEDM_C2_CLEAR, 1);
    k++;
    w[k++] = 0x80410014u;
    w[k++] = AEDM_ERR_NOT_AE_DESC;
    w[k] = ch_ppc_branch(s + 4u * k, AEDM_C2_EXIT, 0);
    k++;

    /* C3, C4, C5: fail = a branch to the function's own exit */
    {
        static const struct { uint32_t slot, resume, fail; } c[3] = {
            { 0x80610078u, AEDM_C3_RESUME, AEDM_C3_FAIL },
            { 0x80610078u, AEDM_C4_RESUME, AEDM_C4_FAIL },
            { 0x80610068u, AEDM_C5_RESUME, AEDM_C5_FAIL }
        };
        unsigned i;
        for (i = 0; i < 3; i++) {
            a = s + 4u * k;
            fail = a + 0x18u;
            k = aedm_guard(s, w, k, c[i].slot, valid, fail);
            w[k++] = c[i].slot;
            w[k] = ch_ppc_branch(s + 4u * k, c[i].resume, 0);
            k++;
            w[k] = ch_ppc_branch(s + 4u * k, c[i].fail, 0);
            k++;
        }
    }

    /* C6: a null dataHandle fails without a probe; fail = *stream = 0, li r3,-1704, epilogue */
    a = s + 4u * k;
    fail = a + 0x24u;
    w[k++] = 0x80610068u;                                  /* lwz r3,0x68(r1)  the list descriptor */
    w[k++] = 0x80830004u;                                  /* lwz r4,4(r3)     its dataHandle */
    w[k++] = 0x28040000u;                                  /* cmplwi r4,0 */
    w[k] = pef_ppc_bc(s + 4u * k, fail, 0x41820000u);      /* beq fail */
    k++;
    w[k] = ch_ppc_branch(s + 4u * k, valid, 1);
    k++;
    w[k++] = 0x2C030000u;
    w[k] = pef_ppc_bc(s + 4u * k, fail, 0x40820000u);
    k++;
    w[k++] = 0x8061006Cu;                                  /* displaced lwz r3,0x6C(r1) */
    w[k] = ch_ppc_branch(s + 4u * k, AEDM_C6_RESUME, 0);
    k++;
    w[k++] = 0x80810070u;                                  /* lwz r4,0x70(r1)  the stream pointer */
    w[k++] = 0x38A00000u;                                  /* li r5,0 */
    w[k++] = 0x90A40000u;                                  /* stw r5,0(r4) */
    w[k++] = AEDM_ERR_NOT_AE_DESC;
    w[k] = ch_ppc_branch(s + 4u * k, AEDM_C6_EXIT, 0);
    k++;

    /* C7: top of AEConvertDescToAppleEvent; null dataHandle fails without a probe */
    a = s + 4u * k;
    fail = a + 0x24u;
    w[k++] = 0x80610080u;                                  /* lwz r3,0x80(r1)  the target descriptor */
    w[k++] = 0x80830004u;                                  /* lwz r4,4(r3)     its dataHandle */
    w[k++] = 0x28040000u;                                  /* cmplwi r4,0 */
    w[k] = pef_ppc_bc(s + 4u * k, fail, 0x41820000u);      /* beq fail */
    k++;
    w[k] = ch_ppc_branch(s + 4u * k, valid, 1);
    k++;
    w[k++] = 0x2C030000u;
    w[k] = pef_ppc_bc(s + 4u * k, fail, 0x40820000u);
    k++;
    w[k++] = 0x38600000u;                                  /* displaced li r3,0 */
    w[k] = ch_ppc_branch(s + 4u * k, AEDM_C7_RESUME, 0);
    k++;
    w[k++] = AEDM_ERR_NOT_AE_DESC;
    w[k] = ch_ppc_branch(s + 4u * k, AEDM_C7_EXIT, 0);
}

static void aedm_stub(uint32_t s, uint32_t slot_disp, ch_buf *out)
{
    const uint32_t valid = s + 0x38u, fail_a = s + 0x30u, bad = valid + 0xACu, good = valid + 0xA4u,
                   outl = valid + 0xB0u;
    uint32_t w[AEDM_STUB_WORDS] = {  /* words past Valid (+0xF8) stay 0: padding, then C1..C6 */
        /* A: s+0x00 */
        0x80610058u,                                               /* lwz r3,88(r1)  the descriptor */
        0, 0x2C030000u, 0,                                         /* bl Valid; cmpwi r3,0; bne fail_a */
        0x80810038u, 0,                                            /* displaced lwz r4,56(r1); b resume */
        /* B: s+0x18 */
        0x80610058u, 0, 0x2C030000u, 0,                            /* ... bne AEDM_FAIL_B */
        0x80E10038u, 0,                                            /* displaced lwz r7,56(r1); b resume */
        /* fail_a: s+0x30 */
        AEDM_ERR_NOT_AE_DESC, 0,                                   /* li r3,-1704; b exit */
        /* Valid: s+0x38 */
        0x7C0802A6u, 0x90010008u, 0x9421FFC0u,                     /* mflr r0; stw r0,8(r1); stwu r1,-64(r1) */
        0x80830004u,                                               /* lwz r4,4(r3)   D */
        0x70850003u, 0,                                            /* andi. r5,r4,3; bne bad */
        0x90810038u, 0x7C832378u, 0x38800018u, 0x38A00001u,        /* save D; r3=D r4=0x18 r5=1 */
        AEDM_CALL(slot_disp),
        0x2C030000u, 0,                                            /* cmpwi r3,0; bne bad */
        0x80810038u, 0x80A40000u, 0x3CC06165u, 0x60C67674u,        /* r4=D; r5=*D; r6='aevt' */
        0x7C053040u, 0,                                            /* cmplw r5,r6; bne bad */
        0x80640008u, 0x28030000u, 0,                               /* lwz r3,8(r4); cmplwi r3,0; beq good */
        0x70650003u, 0,                                            /* andi. r5,r3,3; bne bad */
        0x38800004u, 0x38A00001u,
        AEDM_CALL(slot_disp),
        0x2C030000u, 0,                                            /* cmpwi r3,0; bne bad */
        0x38600000u, 0,                                            /* good: li r3,0; b out */
        0x38600001u,                                               /* bad: li r3,1 */
        0x38210040u, 0x80010008u, 0x7C0803A6u, 0x4E800020u         /* out: epilogue, blr */
    };
    unsigned k;

    w[1] = ch_ppc_branch(s + 0x04u, valid, 1);
    w[3] = pef_ppc_bc(s + 0x0Cu, fail_a, 0x40820000u);
    w[5] = ch_ppc_branch(s + 0x14u, AEDM_RESUME_A, 0);
    w[7] = ch_ppc_branch(s + 0x1Cu, valid, 1);
    w[9] = pef_ppc_bc(s + 0x24u, AEDM_FAIL_B, 0x40820000u);
    w[11] = ch_ppc_branch(s + 0x2Cu, AEDM_RESUME_B, 0);
    w[13] = ch_ppc_branch(s + 0x34u, AEDM_EXIT_A, 0);
    w[valid / 4u - s / 4u + 5u] = pef_ppc_bc(valid + 0x14u, bad, 0x40820000u);
    w[(valid + 0x48u - s) / 4u] = pef_ppc_bc(valid + 0x48u, bad, 0x40820000u);
    w[(valid + 0x60u - s) / 4u] = pef_ppc_bc(valid + 0x60u, bad, 0x40820000u);
    w[(valid + 0x6Cu - s) / 4u] = pef_ppc_bc(valid + 0x6Cu, good, 0x41820000u);
    w[(valid + 0x74u - s) / 4u] = pef_ppc_bc(valid + 0x74u, bad, 0x40820000u);
    w[(valid + 0xA0u - s) / 4u] = pef_ppc_bc(valid + 0xA0u, bad, 0x40820000u);
    w[(valid + 0xA8u - s) / 4u] = ch_ppc_branch(valid + 0xA8u, outl, 0);
    aedm_cstubs(s, w);
    ch_buf_init(out);
    for (k = 0; k < AEDM_STUB_WORDS; k++)
        ch_buf_u32(out, w[k]);
}

/* The whole transform on one AEDataModel fork. expect_sha256 pins the input; max_len is the file's
 * physical length. Dies on a wrong hash, unexpected bytes, a TOC displacement out of reach or a
 * grown fork longer than max_len. */
static void aedm_desc_check_pef(const uint8_t *old, size_t old_len, const char *expect_sha256,
                                size_t max_len, ch_buf *out)
{
    ch_pef p;
    ch_buf relaid, with_import, extra, stub;
    uint32_t toc, slot = 0, grew_at, code_off, code_len, disp;
    char sha[65];
    size_t k;

    ch_sha256_hex(old, old_len, sha);
    if (strcmp(sha, expect_sha256) != 0)
        ch_die("AEDataModel is not the known D11E4 original; refusing the F-32 patch");
    if (old_len < 40 + 28 * 3u || ch_rd16(old + 32) < 1 || old[40 + 24] != 0)
        ch_die("unexpected AEDataModel section layout");
    code_off = ch_rd32(old + 40 + 20);
    code_len = ch_rd32(old + 40 + 16);
    if (code_len != AEDM_CODE_LEN || (size_t)code_off + code_len > old_len)
        ch_die("unexpected AEDataModel code section length");
    for (k = 0; k < sizeof aedm_expect / sizeof aedm_expect[0]; k++)
        if (ch_rd32(old + code_off + aedm_expect[k].off) != aedm_expect[k].w)
            ch_die("unexpected AEDataModel bytes at code+0x%x", aedm_expect[k].off);
    ch_pef_open(old, old_len, 0, &p);
    toc = ch_pef_fragment_toc(&p);
    ch_pef_close(&p);
    ch_pef_loader_last(old, old_len, &relaid);
    ch_pef_append_import(relaid.p, relaid.len, "Kernel", "CheckUserAccess", CH_PEF_TVECT_SYMBOL, 0,
                         &with_import, &slot, NULL);
    ch_buf_free(&relaid);
    disp = slot - toc;
    if (slot < toc || disp > 0x7FFFu)
        ch_die("CheckUserAccess TOC slot is out of reach of the TOC base");
    aedm_stub(code_len, disp, &stub);
    ch_buf_init(&extra);
    ch_buf_put(&extra, stub.p, stub.len);
    ch_buf_zero(&extra, AEDM_STUB_PAD - stub.len);
    ch_buf_free(&stub);
    ch_pef_grow_code_section(with_import.p, with_import.len, extra.p, extra.len, out, &grew_at);
    ch_buf_free(&extra);
    ch_buf_free(&with_import);
    if (grew_at != code_len)
        ch_die("code growth offset mismatch");
    if (out->len > max_len)
        ch_die("AEDataModel grows to %lu B, beyond its %lu B allocation", (unsigned long)out->len,
               (unsigned long)max_len);
    code_off = ch_rd32(out->p + 40 + 20);
    ch_wr32(out->p + code_off + AEDM_SITE_A, ch_ppc_branch(AEDM_SITE_A, code_len, 0));
    ch_wr32(out->p + code_off + AEDM_SITE_B, ch_ppc_branch(AEDM_SITE_B, code_len + 0x18u, 0));
    ch_wr32(out->p + code_off + AEDM_C1_SITE, ch_ppc_branch(AEDM_C1_SITE, code_len + AEDM_CSTUBS, 0));
    ch_wr32(out->p + code_off + AEDM_C2_SITE, ch_ppc_branch(AEDM_C2_SITE, code_len + AEDM_CSTUBS + 0x24u, 0));
    ch_wr32(out->p + code_off + AEDM_C3_SITE, ch_ppc_branch(AEDM_C3_SITE, code_len + AEDM_CSTUBS + 0x50u, 0));
    ch_wr32(out->p + code_off + AEDM_C4_SITE, ch_ppc_branch(AEDM_C4_SITE, code_len + AEDM_CSTUBS + 0x6Cu, 0));
    ch_wr32(out->p + code_off + AEDM_C5_SITE, ch_ppc_branch(AEDM_C5_SITE, code_len + AEDM_CSTUBS + 0x88u, 0));
    ch_wr32(out->p + code_off + AEDM_C6_SITE, ch_ppc_branch(AEDM_C6_SITE, code_len + AEDM_CSTUBS + 0xA4u, 0));
    ch_wr32(out->p + code_off + AEDM_C7_SITE, ch_ppc_branch(AEDM_C7_SITE, code_len + AEDM_C7_STUB, 0));
}

#ifdef GOLDENPATCH_RSRC_TEST
/* F-32 hook: the AEDataModel transform on a synthetic fork. sha_override NULL = the real D11E4
 * hash; max_len is the physical length the grown fork must fit in. */
void ch_stage4b_test_aedatamodel_patch(const ch_buf *fork, const char *sha_override, size_t max_len,
                                       ch_buf *out)
{
    aedm_desc_check_pef(fork->p, fork->len, sha_override ? sha_override : AEDM_SHA256, max_len, out);
}
#endif

static void apply_aedatamodel_desc_check(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                         const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, AEDM_PATH);
    ch_buf old, new_pef;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    aedm_desc_check_pef(old.p, old.len, AEDM_SHA256, ent->d_py_len, &new_pef);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "AEDataModel", &new_pef, ct);
    ch_buf_free(&new_pef);
}

/* op aedatamodel_list_coercion (F-70; the Apple menu's "open with the Finder" calls
 * AECoerceDesc(&alias, 'list', &alias) and got -1700). Input is the F-32 output of AEDataModel.
 * The Default coercion table has ('****','list') with the procedure AECoerceDescWrapper (code+0x17B8), written
 * for descriptor-style coercions: the "pointer" must be the 8-byte AEDesc of a list or record. AECoerceDesc
 * hands every other type its raw data, the wrapper's two DebugAsserts (from-type, size 8) fail, and
 * AECoerceDescToAEList then puts the raw bytes in as if they were a descriptor. Three changes, all measured
 * against System 7.5.5 (X1Probe, run 20261223_204820_X-X1_refppc):
 *  1. code+0x181C (the first word of the from-type assert block, reached only for raw data) becomes a branch to
 *     cave 1 at the end of code: when the wanted type is 'list' and the type is not 'null', build a list
 *     (AECreateList) and put the item in as one entry (AEPutPtr(list,1,type,data,size)); a failure disposes the
 *     list and returns -1700. Any other wanted type runs the displaced word and the old code. Programs'
 *     own handlers (Application table) and the cooperative table are tried before the Default table, so they
 *     still win.
 *  2. code+0x3848 (AECoerceAERecordToAEList, the ('reco','list') refcon) becomes a branch to
 *     AECoerceDescToAEList (code+0x3F4C): 7.5.5 gives a record as a list of ONE item (the record), D11E4
 *     gave an empty list.
 *  3. code+0x7B8 (AECoerceDesc, the failed sub-descriptor conversion): a 'null' source returned -1739 and now
 *     returns -1700 like 7.5.5 (other errors and other types are unchanged); cave 2.
 * The cave leaves through code+0x18B0, never through 0x18AC: that word loads r2 from 0x14(r1), which the
 * wrapper's caller fills only after a call, and cave 1's early exits have made none. Appended: 196 B
 * (49 words; 36 + 13); the fork stays within its 81,920 B. */
#define AEDML_IN_SHA256 "91d3a72e511c9d10c1bc0cd5d183d73553fef346b33b8269a1b2395126049bab"
#define AEDML_OUT_SHA256 "511406c522010b5a3b61665f130d3fc0113106e46baa7fe07b73ea718382c4ce"
#define AEDML_CODE_LEN 0xF6E0u
#define AEDML_WORDS 49u
#define AEDML_CAVE2 144u
#define AEDML_SITE_WRAP 0x181Cu
#define AEDML_SITE_RECO 0x3848u
#define AEDML_SITE_NULL 0x7B8u
#define AEDML_WRAP_ORIG 0x1820u
#define AEDML_WRAP_EXIT 0x18B0u
#define AEDML_TO_LIST 0x3F4Cu
#define AEDML_NULL_OK 0x7BCu
#define AEDML_NULL_EXIT 0x880u
#define AEDML_CREATE_LIST 0xF3D4u
#define AEDML_PUT_PTR 0x9D84u
#define AEDML_DISPOSE 0xF0A4u

/* unmodified words (code offset, word) of the F-32 output the three sites and their targets rely on */
static const struct { uint32_t off, w; } aedml_expect[] = {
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

static void aedml_words(uint32_t s, uint32_t *w)
{
    const uint32_t c2 = s + AEDML_CAVE2;
    /* cave 1: word indexes 0..35 */
    const uint32_t orig = s + 34u * 4u, fail = s + 30u * 4u, ok = s + 32u * 4u;
    w[0] = 0x80610064u;                                        /* lwz r3,0x64(r1)  the wanted type */
    w[1] = 0x3C806C69u;                                        /* lis r4,'li' */
    w[2] = 0x60847374u;                                        /* ori r4,r4,'st' */
    w[3] = 0x7C032040u;                                        /* cmplw r3,r4 */
    w[4] = pef_ppc_bc(s + 4u * 4u, orig, 0x40820000u);         /* bne orig */
    w[5] = 0x80610058u;                                        /* lwz r3,0x58(r1)  the type */
    w[6] = 0x3C806E75u;                                        /* lis r4,'nu' */
    w[7] = 0x60846C6Cu;                                        /* ori r4,r4,'ll' */
    w[8] = 0x7C032040u;                                        /* cmplw r3,r4 */
    w[9] = pef_ppc_bc(s + 9u * 4u, fail, 0x41820000u);         /* beq fail */
    w[10] = 0x38600000u;                                       /* li r3,0 */
    w[11] = 0x38800000u;                                       /* li r4,0 */
    w[12] = 0x38A00000u;                                       /* li r5,0 */
    w[13] = 0x80C1006Cu;                                       /* lwz r6,0x6C(r1)  the result */
    w[14] = ch_ppc_branch(s + 14u * 4u, AEDML_CREATE_LIST, 1); /* bl AECreateList */
    w[15] = 0x80410014u;                                       /* lwz r2,0x14(r1) */
    w[16] = 0x2C030000u;                                       /* cmpwi r3,0 */
    w[17] = pef_ppc_bc(s + 17u * 4u, fail, 0x40820000u);       /* bne fail */
    w[18] = 0x8061006Cu;                                       /* lwz r3,0x6C(r1) */
    w[19] = 0x38800001u;                                       /* li r4,1 */
    w[20] = 0x80A10058u;                                       /* lwz r5,0x58(r1)  the type */
    w[21] = 0x80C1005Cu;                                       /* lwz r6,0x5C(r1)  the data */
    w[22] = 0x80E10060u;                                       /* lwz r7,0x60(r1)  the size */
    w[23] = ch_ppc_branch(s + 23u * 4u, AEDML_PUT_PTR, 1);     /* bl AEPutPtr */
    w[24] = 0x80410014u;                                       /* lwz r2,0x14(r1) */
    w[25] = 0x2C030000u;                                       /* cmpwi r3,0 */
    w[26] = pef_ppc_bc(s + 26u * 4u, ok, 0x41820000u);         /* beq ok */
    w[27] = 0x8061006Cu;                                       /* lwz r3,0x6C(r1) */
    w[28] = ch_ppc_branch(s + 28u * 4u, AEDML_DISPOSE, 1);     /* bl AEDisposeDesc */
    w[29] = 0x80410014u;                                       /* lwz r2,0x14(r1) */
    w[30] = 0x3860F95Cu;                                       /* fail: li r3,-1700 */
    w[31] = ch_ppc_branch(s + 31u * 4u, AEDML_WRAP_EXIT, 0);   /* b epilogue */
    w[32] = 0x38600000u;                                       /* ok: li r3,0 */
    w[33] = ch_ppc_branch(s + 33u * 4u, AEDML_WRAP_EXIT, 0);   /* b epilogue */
    w[34] = 0x8122FFA4u;                                       /* orig: the displaced lwz r9,-0x5C(r2) */
    w[35] = ch_ppc_branch(s + 35u * 4u, AEDML_WRAP_ORIG, 0);
    /* cave 2: word indexes 36..48 (AECoerceDesc's failed conversion; r4 = the status, cr0 from cmpwi r4,0) */
    w[36] = pef_ppc_bc(c2, c2 + 12u * 4u, 0x41820000u);        /* beq go */
    w[37] = 0x2C04F935u;                                       /* cmpwi r4,-1739 */
    w[38] = pef_ppc_bc(c2 + 2u * 4u, c2 + 11u * 4u, 0x40820000u); /* bne exit */
    w[39] = 0x80A10088u;                                       /* lwz r5,0x88(r1)  the source descriptor */
    w[40] = 0x80A50000u;                                       /* lwz r5,0(r5)     its type */
    w[41] = 0x3CC06E75u;                                       /* lis r6,'nu' */
    w[42] = 0x60C66C6Cu;                                       /* ori r6,r6,'ll' */
    w[43] = 0x7C053040u;                                       /* cmplw r5,r6 */
    w[44] = pef_ppc_bc(c2 + 8u * 4u, c2 + 11u * 4u, 0x40820000u); /* bne exit */
    w[45] = 0x3880F95Cu;                                       /* li r4,-1700 */
    w[46] = 0x90810058u;                                       /* stw r4,0x58(r1) */
    w[47] = ch_ppc_branch(c2 + 11u * 4u, AEDML_NULL_EXIT, 0);  /* exit: b 0x880 */
    w[48] = ch_ppc_branch(c2 + 12u * 4u, AEDML_NULL_OK, 0);    /* go: b 0x7BC */
}

/* The whole transform on one AEDataModel fork (the F-32 output). A fork that already is the result is
 * returned unchanged. max_len is the file's physical length. */
static void aedml_pef(const uint8_t *old, size_t old_len, const char *in_sha, const char *out_sha, size_t max_len,
                      ch_buf *out)
{
    ch_buf extra;
    uint32_t w[AEDML_WORDS], code_off, code_len, grew_at;
    char sha[65];
    unsigned k;

    ch_sha256_hex(old, old_len, sha);
    if (strcmp(sha, out_sha) == 0) {
        ch_buf_init(out);
        ch_buf_put(out, old, old_len);
        return;
    }
    if (strcmp(sha, in_sha) != 0)
        ch_die("AEDataModel is not the F-32 output; refusing the list-coercion patch");
    if (old_len < 40 + 28 * 3u || ch_rd16(old + 32) < 1 || old[40 + 24] != 0)
        ch_die("unexpected AEDataModel section layout");
    code_off = ch_rd32(old + 40 + 20);
    code_len = ch_rd32(old + 40 + 16);
    if (code_len != AEDML_CODE_LEN || (size_t)code_off + code_len > old_len)
        ch_die("unexpected AEDataModel code section length");
    for (k = 0; k < sizeof aedml_expect / sizeof aedml_expect[0]; k++)
        if (ch_rd32(old + code_off + aedml_expect[k].off) != aedml_expect[k].w)
            ch_die("unexpected AEDataModel bytes at code+0x%x", aedml_expect[k].off);
    aedml_words(code_len, w);
    ch_buf_init(&extra);
    for (k = 0; k < AEDML_WORDS; k++)
        ch_buf_u32(&extra, w[k]);
    ch_pef_grow_code_section(old, old_len, extra.p, extra.len, out, &grew_at);
    ch_buf_free(&extra);
    if (grew_at != code_len)
        ch_die("code growth offset mismatch");
    if (out->len > max_len)
        ch_die("AEDataModel grows to %lu B, beyond its %lu B allocation", (unsigned long)out->len,
               (unsigned long)max_len);
    code_off = ch_rd32(out->p + 40 + 20);
    ch_wr32(out->p + code_off + AEDML_SITE_WRAP, ch_ppc_branch(AEDML_SITE_WRAP, code_len, 0));
    ch_wr32(out->p + code_off + AEDML_SITE_NULL, ch_ppc_branch(AEDML_SITE_NULL, code_len + AEDML_CAVE2, 0));
    ch_wr32(out->p + code_off + AEDML_SITE_RECO, ch_ppc_branch(AEDML_SITE_RECO, AEDML_TO_LIST, 0));
    ch_sha256_hex(out->p, out->len, sha);
    if (strcmp(sha, out_sha) != 0)
        ch_die("AEDataModel list-coercion result is not the known one (%s)", sha);
}

#ifdef GOLDENPATCH_RSRC_TEST
/* X1 hook: the transform on a synthetic fork. NULL overrides = the real pins; max_len is the physical
 * length the grown fork must fit in. */
void ch_stage4b_test_aedatamodel_list_patch(const ch_buf *fork, const char *in_sha_override,
                                            const char *out_sha_override, size_t max_len, ch_buf *out)
{
    aedml_pef(fork->p, fork->len, in_sha_override ? in_sha_override : AEDML_IN_SHA256,
              out_sha_override ? out_sha_override : AEDML_OUT_SHA256, max_len, out);
}
#endif

static void apply_aedatamodel_list_coercion(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                            const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, AEDM_PATH);
    ch_buf old, new_pef;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    aedml_pef(old.p, old.len, AEDML_IN_SHA256, AEDML_OUT_SHA256, ent->d_py_len, &new_pef);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "AEDataModel", &new_pef, ct);
    ch_buf_free(&new_pef);
}

/* op finder_about_enable (B4 A+, owner 2026-12-20, option A+ "About This Macintosh"). The Finder's
 * Apple menu is built by TAppleMenu::AddAppleMenuItems; its call SetMenuItemEnableState(menu, 1, x)
 * for item 1 ("About This Macintosh...") passes x = 0. Copland's Menus stores that argument raw as
 * the item's state byte, and CoreMenu's DrawItem reads the byte as a mask (0x02 = the item text,
 * 0x04 = the mark, 0x10 = the command key), so the item is enabled for MenuSelect (non-zero) yet its
 * text is drawn dimmed. Every other Finder call that enables an item passes 0xFF.
 * One byte, at Finder data-fork file offset 0x15058B (code+0x14AB6B): `li r5,0` (38 A0 00 00)
 * becomes `li r5,0xFF` (38 A0 00 FF). The words around the site (the load of the item index and the
 * following `bl` to the SetMenuItemEnableState glue) are checked too.
 * DEVIATION from D11E4: the About item is drawn enabled. */
#define FINDER_ABOUT_SHA256 "96ec7d7b9afd09b445031920ab91eb77779bcbe5fc466067dbd5859aaaf35fef"
#define FINDER_ABOUT_SHA_MSG "Finder is not the known golden-path Finder; refusing the About-enable patch"
#define FINDER_ABOUT_SITE_MSG "unexpected Finder bytes at code+0x%x (AddAppleMenuItems)"
static const uint8_t finder_about_ctx1[8] = { 0x80, 0x7F, 0x00, 0x0C, 0x7F, 0xA4, 0xEB, 0x78 };
static const uint8_t finder_about_old[4] = { 0x38, 0xA0, 0x00, 0x00 };
static const uint8_t finder_about_new[4] = { 0x38, 0xA0, 0x00, 0xFF };
static const uint8_t finder_about_ctx2[8] = { 0x48, 0x02, 0x95, 0x2D, 0x80, 0x41, 0x00, 0x14 };
/* the data-fork file offset 0x150588 is code+0x14AB68 (the code section starts at file 0x5A20) */
static const ch_site_patch finder_about_ps[3] = { { 0x14AB60u, finder_about_ctx1, finder_about_ctx1, 8 },
                                                  { 0x14AB68u, finder_about_old, finder_about_new, 4 },
                                                  { 0x14AB6Cu, finder_about_ctx2, finder_about_ctx2, 8 } };

#ifdef GOLDENPATCH_RSRC_TEST
/* finder_about_enable hook: the site patch on a synthetic fork (sha_override as the F-30 hook). */
void ch_stage4b_test_finder_about_patch(ch_buf *fork, const char *sha_override)
{
    patch_sites_in_fork(fork, sha_override ? sha_override : FINDER_ABOUT_SHA256, FINDER_ABOUT_SHA_MSG,
                        FINDER_ABOUT_SITE_MSG, finder_about_ps, 3);
}
#endif

static void apply_finder_about_enable(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                      const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    install_site_patches(work, v, files, n_files, FINDER_PATH_SUFFIX, FINDER_ABOUT_SHA256,
                         FINDER_ABOUT_SHA_MSG, FINDER_ABOUT_SITE_MSG, finder_about_ps, 3);
}

/* op coremenu_nilport_wmgr (B4 HyperCard difference B, owner 2026-12-20). CoreMenu's
 * GetItemTextWidth measures an item's text in GetPort(); HyperCard leaves the port nil while it
 * builds menus, so ComputeTextObjectWidth fails (BAD_GRAF_PORT, CoreMenu.c:614) and the function
 * returns the width of an uninitialised local. 7.5.5 measures in the Window Manager port instead.
 * At code+0x494 (`lwz r6,0x3C(r1)`, the port just returned through the out slot) a branch goes to an
 * appended stub: it reloads the port; a non-nil port continues at +0x498 unchanged; a nil port calls
 * LowMem:LMGetWMgrPort (one new import) and continues with that port in r6. The only registers the
 * following code needs are r6 (the port) and r3 (the item's text object), so the stub saves r3 in
 * the frame's unused word at 72(r1) around the call; the call saves/restores the TOC in 20(r1) as
 * the F-32 stub does. Appended code is 15 words padded to 64 B.
 * DEVIATION from D11E4: a nil port measures in WMgrPort instead of failing. */
#define COREMENU_PATH ":System Libraries:CoreMenusAndControls:CoreMenu"
#define COREMENU_SHA256 "e63e960fefc48fad1aa002a7628fb712f90075e99152fdebe5ff2081b7e00c20"
#define COREMENU_CODE_LEN 0x7324u
#define COREMENU_SITE 0x494u    /* lwz r6,0x3C(r1) */
#define COREMENU_RESUME 0x498u  /* li r8,0 */
#define COREMENU_STUB_WORDS 15u
#define COREMENU_STUB_PAD 64u
static const struct { uint32_t off, w; } coremenu_expect[] = {
    { 0x458u, 0x7C0802A6u }, { 0x460u, 0x9421FFB0u }, { 0x484u, 0x480066ADu }, { 0x488u, 0x80410014u },
    { 0x490u, 0x38630114u }, { 0x494u, 0x80C1003Cu }, { 0x498u, 0x39000000u }, { 0x4ACu, 0x48006C85u },
    { 0x4B0u, 0x80410014u }
};

static void coremenu_stub(uint32_t s, uint32_t slot_disp, ch_buf *out)
{
    uint32_t w[COREMENU_STUB_WORDS] = {
        0x80C1003Cu,                             /* lwz r6,0x3C(r1)   the displaced instruction */
        0x28060000u,                             /* cmplwi r6,0 */
        0,                                       /* beq call */
        0,                                       /* b resume (a port: unchanged path) */
        0x90610048u,                             /* call: stw r3,72(r1) */
        0x81820000u | (slot_disp & 0xFFFFu),     /* lwz r12,disp(r2)  LMGetWMgrPort's TVector */
        0x90410014u, 0x800C0000u, 0x804C0004u,   /* stw r2,20(r1); lwz r0,0(r12); lwz r2,4(r12) */
        0x7C0903A6u, 0x4E800421u,                /* mtctr r0; bctrl */
        0x80410014u,                             /* lwz r2,20(r1) */
        0x7C661B78u,                             /* mr r6,r3 */
        0x80610048u,                             /* lwz r3,72(r1) */
        0                                        /* b resume */
    };
    unsigned k;

    w[2] = pef_ppc_bc(s + 0x08u, s + 0x10u, 0x41820000u);
    w[3] = ch_ppc_branch(s + 0x0Cu, COREMENU_RESUME, 0);
    w[14] = ch_ppc_branch(s + 0x38u, COREMENU_RESUME, 0);
    ch_buf_init(out);
    for (k = 0; k < COREMENU_STUB_WORDS; k++)
        ch_buf_u32(out, w[k]);
}

/* CoreMenu exports only data, so the fragment's TOC comes from its init routine's transition vector
 * (data section 1, word 1) instead of an exported one. */
static uint32_t coremenu_toc(const ch_pef *p)
{
    ch_buf img;
    uint32_t toc;
    if (p->entry_sec[1] != 1)
        ch_die("CoreMenu has no init transition vector in the data section");
    ch_pef_section_image(p, 1, &img);
    if ((size_t)p->entry_off[1] + 8 > img.len)
        ch_die("CoreMenu init transition vector runs past the end of the data section");
    toc = ch_rd32(img.p + p->entry_off[1] + 4);
    ch_buf_free(&img);
    return toc;
}

/* The whole transform on one CoreMenu fork; same contract as aedm_desc_check_pef. */
static void coremenu_nilport_pef(const uint8_t *old, size_t old_len, const char *expect_sha256,
                                 size_t max_len, ch_buf *out)
{
    ch_pef p;
    ch_buf relaid, with_import, extra, stub;
    uint32_t toc, slot = 0, grew_at, code_off, code_len;
    int32_t disp;
    char sha[65];
    size_t k;

    ch_sha256_hex(old, old_len, sha);
    if (strcmp(sha, expect_sha256) != 0)
        ch_die("CoreMenu is not the known D11E4 original; refusing the nil-port patch");
    if (old_len < 40 + 28 * 3u || ch_rd16(old + 32) < 1 || old[40 + 24] != 0)
        ch_die("unexpected CoreMenu section layout");
    code_off = ch_rd32(old + 40 + 20);
    code_len = ch_rd32(old + 40 + 16);
    if (code_len != COREMENU_CODE_LEN || (size_t)code_off + code_len > old_len)
        ch_die("unexpected CoreMenu code section length");
    for (k = 0; k < sizeof coremenu_expect / sizeof coremenu_expect[0]; k++)
        if (ch_rd32(old + code_off + coremenu_expect[k].off) != coremenu_expect[k].w)
            ch_die("unexpected CoreMenu bytes at code+0x%x", coremenu_expect[k].off);
    ch_pef_open(old, old_len, 0, &p);
    toc = coremenu_toc(&p);
    ch_pef_close(&p);
    ch_pef_loader_last(old, old_len, &relaid);
    ch_pef_append_import(relaid.p, relaid.len, "LowMem", "LMGetWMgrPort", CH_PEF_TVECT_SYMBOL, 0,
                         &with_import, &slot, NULL);
    ch_buf_free(&relaid);
    disp = (int32_t)slot - (int32_t)toc;
    if (disp < -0x8000 || disp > 0x7FFF)
        ch_die("LMGetWMgrPort TOC slot is out of reach of the TOC base");
    coremenu_stub(code_len, (uint32_t)disp, &stub);
    ch_buf_init(&extra);
    ch_buf_put(&extra, stub.p, stub.len);
    ch_buf_zero(&extra, COREMENU_STUB_PAD - stub.len);
    ch_buf_free(&stub);
    ch_pef_grow_code_section(with_import.p, with_import.len, extra.p, extra.len, out, &grew_at);
    ch_buf_free(&extra);
    ch_buf_free(&with_import);
    if (grew_at != code_len)
        ch_die("code growth offset mismatch");
    if (out->len > max_len)
        ch_die("CoreMenu grows to %lu B, beyond its %lu B allocation", (unsigned long)out->len,
               (unsigned long)max_len);
    code_off = ch_rd32(out->p + 40 + 20);
    ch_wr32(out->p + code_off + COREMENU_SITE, ch_ppc_branch(COREMENU_SITE, code_len, 0));
}

#ifdef GOLDENPATCH_RSRC_TEST
/* CoreMenu hook: the transform on a synthetic fork (sha_override as the F-32 hook). */
void ch_stage4b_test_coremenu_patch(const ch_buf *fork, const char *sha_override, size_t max_len,
                                    ch_buf *out)
{
    coremenu_nilport_pef(fork->p, fork->len, sha_override ? sha_override : COREMENU_SHA256, max_len, out);
}
#endif

static void apply_coremenu_nilport_wmgr(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                        const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, COREMENU_PATH);
    ch_buf old, new_pef;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    coremenu_nilport_pef(old.p, old.len, COREMENU_SHA256, ent->d_py_len, &new_pef);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "CoreMenu", &new_pef, ct);
    ch_buf_free(&new_pef);
}

/* op interfacelib_newgestaltvalue and op draglib_tegethiliteregion (B4 batch 3 Part A, owner
 * 2026-12-19: "add the two missing calls in our own layer"). Two programs fail to load because a
 * library D11E4 ships as a loader-only "public name" lacks a symbol its real provider has:
 * InterfaceLib has no NewGestaltValue (Gestalt exports it, class tvect), and DragLib has no
 * TEGetHiliteRgn (TextEdit exports it; the Drag member re-exports it, DragLib does not). Both
 * fragments are one loader section that re-exports other libraries' imports (section -3), so each op
 * only adds one import-library entry, one imported symbol and one re-export through
 * ch_pef_add_reexport (the export hash tables are re-laid, the existing exports are unchanged).
 *  - InterfaceLib (`:System Libraries:RuntimeBundle:InterfaceLib`, cfrg length 0 = the whole fork)
 *    gets a SECOND import-library entry `Gestalt` with the one symbol NewGestaltValue instead of
 *    the existing entry growing to 5: the symbols of a library entry are contiguous, so extending
 *    it would renumber every later import and every export that refers to one, while a second
 *    entry of the same name is the layout the F-32 op already boot-tests (AEDataModel's second
 *    `Kernel` entry). The new entry copies the existing Gestalt entry's version words (0/0 in
 *    D11E4, like every library here). Installed with install_d_fork; the fork grows from 81,440 to
 *    81,504 B inside its 81,920 B allocation and cfrg keeps length 0.
 *  - DragLib (cfrg member 1 of `:System Libraries:Drag`, 1,520 B at offset 58,784) imports
 *    TEGetHiliteRgn DIRECTLY from `TextEdit` (a new entry; DragLib has only a `Drag` entry) rather
 *    than through Drag's re-export, so no second hop through another loader-only re-export is needed.
 *    The member grows to 1,584 B; DragClassicAESupport (member 2) shifts by 64 (install_member_growth).
 * DEVIATION from D11E4: two more exported names. Each op pins the SHA-256 of the data fork (and
 * the resource fork) it expects, so it refuses any other bytes. */
#define INTERFACELIB_PATH ":System Libraries:RuntimeBundle:InterfaceLib"
#define INTERFACELIB_SHA256 "03e378694be005b7e612d4917612025329564992881f75ebc1a8a60196ecf1e6"
#define INTERFACELIB_RSRC_SHA256 "2923a6cdce069be3e5cb8bf04e57729cf03da0dbc922f24ed416ac46873fd96e"
#define DRAG_PATH ":System Libraries:Drag"
#define DRAG_SHA256 "06c827303b11ebd9e57ca5ff4b66ce2b012a0915ea8e099674167bfb592c6b2b"
#define DRAG_RSRC_SHA256 "943317b5af5f8452cfd8dab63da404e6cd29a36003ca387155541c01bf22e148"
#define DRAGLIB_MEMBER_SHA256 "1248b0f9bff2e1de2efb0784233d2901467e98070ee665df6713982046982509"
#define DRAGLIB_MEMBER 1u
#define DRAG_N_MEMBERS 3u
static const uint32_t draglib_members_off[DRAG_N_MEMBERS] = { 0u, 58784u, 60304u };
static const uint32_t draglib_members_len[DRAG_N_MEMBERS] = { 58784u, 1520u, 1952u };

static int linkage_has_lib(const ch_pef_linkage *l, const char *name, uint32_t *count)
{
    uint32_t i;
    for (i = 0; i < l->n_libs; i++)
        if (strcmp(l->libs[i].name, name) == 0) {
            if (count)
                *count = l->libs[i].count;
            return 1;
        }
    return 0;
}

static int linkage_has_export(const ch_pef_linkage *l, const char *name)
{
    uint32_t i;
    for (i = 0; i < l->n_exps; i++)
        if (strcmp(l->exps[i].name, name) == 0)
            return 1;
    return 0;
}

static int linkage_has_import(const ch_pef_linkage *l, const char *name)
{
    uint32_t i;
    for (i = 0; i < l->n_imps; i++)
        if (strcmp(l->imps[i].name, name) == 0)
            return 1;
    return 0;
}

/* The InterfaceLib transform; same contract as aedm_desc_check_pef (max_len = physical length). */
static void interfacelib_newgestalt_pef(const uint8_t *old, size_t old_len, const char *expect_sha256,
                                        size_t max_len, ch_buf *out)
{
    ch_pef_linkage l;
    char sha[65], err[160];
    uint32_t gcount = 0;

    ch_sha256_hex(old, old_len, sha);
    if (strcmp(sha, expect_sha256) != 0)
        ch_die("InterfaceLib is not the known D11E4 original; refusing the NewGestaltValue patch");
    if (ch_pef_linkage_read(old, old_len, &l, err, sizeof err) != 0)
        ch_die("unexpected InterfaceLib layout: %s", err);
    if (!linkage_has_lib(&l, "Gestalt", &gcount) || gcount != 4 || linkage_has_export(&l, "NewGestaltValue") ||
        linkage_has_import(&l, "NewGestaltValue"))
        ch_die("unexpected InterfaceLib imports/exports (Gestalt entry or NewGestaltValue)");
    ch_pef_linkage_free(&l);
    ch_pef_add_reexport(old, old_len, "Gestalt", "NewGestaltValue", CH_PEF_TVECT_SYMBOL, out);
    if (out->len > max_len)
        ch_die("InterfaceLib grows to %lu B, beyond its %lu B allocation", (unsigned long)out->len,
               (unsigned long)max_len);
}

/* The DragLib member transform: member = the 1,520 B member bytes; out is padded to 16. */
static void draglib_tegethilite_pef(const uint8_t *old, size_t old_len, const char *expect_sha256,
                                    size_t max_len, ch_buf *out)
{
    ch_pef_linkage l;
    char sha[65], err[160];

    ch_sha256_hex(old, old_len, sha);
    if (strcmp(sha, expect_sha256) != 0)
        ch_die("DragLib is not the known D11E4 original; refusing the TEGetHiliteRgn patch");
    if (ch_pef_linkage_read(old, old_len, &l, err, sizeof err) != 0)
        ch_die("unexpected DragLib layout: %s", err);
    if (l.n_libs != 1 || strcmp(l.libs[0].name, "Drag") != 0 || linkage_has_lib(&l, "TextEdit", NULL) ||
        linkage_has_export(&l, "TEGetHiliteRgn") || linkage_has_import(&l, "TEGetHiliteRgn"))
        ch_die("unexpected DragLib imports/exports (library list or TEGetHiliteRgn)");
    ch_pef_linkage_free(&l);
    ch_pef_add_reexport(old, old_len, "TextEdit", "TEGetHiliteRgn", CH_PEF_TVECT_SYMBOL, out);
    if (out->len > max_len)
        ch_die("DragLib grows to %lu B, beyond its %lu B allocation", (unsigned long)out->len,
               (unsigned long)max_len);
}

#ifdef GOLDENPATCH_RSRC_TEST
/* Batch-3 hooks: the transforms on synthetic loader-only forks (sha_override as the F-32 hook). */
void ch_stage4b_test_interfacelib_patch(const ch_buf *fork, const char *sha_override, size_t max_len,
                                        ch_buf *out)
{
    interfacelib_newgestalt_pef(fork->p, fork->len, sha_override ? sha_override : INTERFACELIB_SHA256,
                                max_len, out);
}

void ch_stage4b_test_draglib_patch(const ch_buf *member, const char *sha_override, size_t max_len,
                                   ch_buf *out)
{
    draglib_tegethilite_pef(member->p, member->len, sha_override ? sha_override : DRAGLIB_MEMBER_SHA256,
                            max_len, out);
}
#endif

static void apply_interfacelib_newgestaltvalue(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                               const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, INTERFACELIB_PATH);
    ch_buf old, rsrc, new_pef;
    ch_menus_member *members;
    size_t n_members;
    char sha[65];

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    ch_sha256_hex(rsrc.p, rsrc.len, sha);
    if (strcmp(sha, INTERFACELIB_RSRC_SHA256) != 0)
        ch_die("InterfaceLib's resource fork is not the known D11E4 original; refusing the "
               "NewGestaltValue patch");
    n_members = cfrg_members(rsrc.p, rsrc.len, &members);
    if (n_members != 1 || members[0].off != 0 || members[0].ln != 0)
        ch_die("unexpected InterfaceLib cfrg (one member, offset 0, length 0 expected)");
    free(members);
    ch_buf_free(&rsrc);
    interfacelib_newgestalt_pef(old.p, old.len, INTERFACELIB_SHA256, ent->d_py_len, &new_pef);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "InterfaceLib", &new_pef, ct);
    ch_buf_free(&new_pef);
}

static void apply_draglib_tegethiliteregion(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                            const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, DRAG_PATH);
    ch_buf old, rsrc, member, new_member, new_fork;
    ch_menus_member *members;
    size_t n_members, m_off, m_len, k;
    char sha[65];

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, DRAG_SHA256) != 0)
        ch_die("Drag is not the known D11E4 original; refusing the TEGetHiliteRgn patch");
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    ch_sha256_hex(rsrc.p, rsrc.len, sha);
    if (strcmp(sha, DRAG_RSRC_SHA256) != 0)
        ch_die("Drag's resource fork is not the known D11E4 original; refusing the TEGetHiliteRgn patch");
    n_members = cfrg_members(rsrc.p, rsrc.len, &members);
    if (n_members != DRAG_N_MEMBERS)
        ch_die("unexpected Drag cfrg (three members expected)");
    for (k = 0; k < DRAG_N_MEMBERS; k++)
        if (members[k].off != draglib_members_off[k] || members[k].ln != draglib_members_len[k])
            ch_die("unexpected Drag cfrg member %lu", (unsigned long)k);
    m_off = members[DRAGLIB_MEMBER].off;
    m_len = members[DRAGLIB_MEMBER].ln;
    if (m_off + m_len > old.len)
        ch_die("Drag cfrg member 1 runs past the end of the fork");
    ch_buf_init(&member);
    ch_buf_put(&member, old.p + m_off, m_len);
    draglib_tegethilite_pef(member.p, member.len, DRAGLIB_MEMBER_SHA256,
                            m_len + (ent->d_py_len - old.len), &new_member);
    ch_buf_free(&member);
    ch_buf_init(&new_fork);
    ch_buf_put(&new_fork, old.p, m_off);
    ch_buf_put(&new_fork, new_member.p, new_member.len);
    ch_buf_put(&new_fork, old.p + m_off + m_len, old.len - m_off - m_len);
    install_member_growth(work, v, ent, "Drag", members, n_members, DRAGLIB_MEMBER, (uint32_t)m_off,
                          (uint32_t)(new_member.len - m_len), &new_fork, &rsrc, ct);
    ch_buf_free(&new_member);
    ch_buf_free(&old);
    free(members);
}

/* ------------------------------------------------------------------ soundbundle_queue_full_interrupts
 * (FBB-16, owner decision 2026-12-21 "go with your recommendations", fix A; see
 * documentation/failures/FBB-16_sound-queue-full-status-register.md). InsertInQueue starts with
 * BlockAllInterrupts (DisableCooperativeInterrupts) and its normal path ends with
 * EnableCooperativeInterrupts. The queue-full path instead calls SetStatusRegister(0), which runs a
 * 68K routine that loads SR with 0: that clears the supervisor bit, the 68K stack pointer becomes 0
 * and the program dies (Speedometer 3.06). This op points that call at the same
 * EnableCooperativeInterrupts glue the normal path uses (code+0x1D188) and reloads the TOC, as the
 * normal path does: the queue-full path now ends with cooperative interrupts enabled again. Two
 * words change, 8 bytes in all, at code+0x72CC; the resource fork is untouched.
 *   before  48 00 50 DD  60 00 00 00   bl SetStatusRegister ; nop
 *   after   48 01 5E BD  80 41 00 14   bl glue(+0x1D188)    ; lwz r2,20(r1)
 * code+0x7368 (the normal path's bl to the same glue plus its TOC reload, 48 01 5E 21 80 41 00 14)
 * is checked and left alone: it proves the call target. Runs after interrupt_wrappers_full_context
 * (FBB-8), which patches the same file; the op pins the data fork exactly as that op leaves it and
 * the exact result. DEVIATION from D11E4. */
#define SOUNDBUNDLE_PATH ":System Libraries:SoundBundle"
#define SOUNDBUNDLE_QF_SHA256 "e4bea6d5b69a744d216090288e655dd77e6e76e2bc6446474fee43c71a4a6f4b"     /* D11E4 + FBB-8 (data fork) */
#define SOUNDBUNDLE_QF_OUT_SHA256 "0d58394c43bb44198c07714e7954ab13246814136c70861e902f7f0a4f8e1477" /* the exact result */

static const uint8_t soundbundle_qf_old[8] = { 0x48, 0x00, 0x50, 0xDD, 0x60, 0x00, 0x00, 0x00 };
static const uint8_t soundbundle_qf_new[8] = { 0x48, 0x01, 0x5E, 0xBD, 0x80, 0x41, 0x00, 0x14 };
static const uint8_t soundbundle_qf_ref[8] = { 0x48, 0x01, 0x5E, 0x21, 0x80, 0x41, 0x00, 0x14 };

/* Patch the SoundBundle data fork *fork in place; dies on any other bytes. The checked results hash
 * is skipped when sha_out is NULL (never in production). */
static void soundbundle_queue_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    static const ch_site_patch ps[2] = { { 0x72CCu, soundbundle_qf_old, soundbundle_qf_new, 8 },
                                         { 0x7368u, soundbundle_qf_ref, soundbundle_qf_ref, 8 } };
    char sha[65];

    if (fork->len < 44)
        ch_die("SoundBundle is not D11E4 + the FBB-8 patch; refusing the FBB-16 patch");
    patch_sites_in_fork(fork, sha_in, "SoundBundle is not D11E4 + the FBB-8 patch; refusing the FBB-16 patch",
                        "unexpected SoundBundle bytes at code+0x%x", ps, 2);
    if (sha_out) {
        ch_sha256_hex(fork->p, fork->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the FBB-16 SoundBundle result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_soundbundle_queue_patch(ch_buf *fork, const char *sha_in_override,
                                             const char *sha_out_override)
{
    soundbundle_queue_fork(fork, sha_in_override ? sha_in_override : SOUNDBUNDLE_QF_SHA256,
                           sha_out_override ? sha_out_override : SOUNDBUNDLE_QF_OUT_SHA256);
}
#endif

static void apply_soundbundle_queue_full_interrupts(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                    const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, SOUNDBUNDLE_PATH);
    ch_buf old;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    soundbundle_queue_fork(&old, SOUNDBUNDLE_QF_SHA256, SOUNDBUNDLE_QF_OUT_SHA256);
    install_d_fork(work, v, ent, "SoundBundle", &old, ct);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ menus_showmenu_once
 * (FBB-17, owner decision 2026-12-21 "go with your recommendations", fix A; see
 * documentation/failures/FBB-17_drawmenubar-showwindow-recursion.md). D11E4's DrawMenuBar re-shows
 * the menu-bar window with ShowWindow every time (_eDrawMenuBar -> _eDrawMenu -> _eShowMenu(menuBar)
 * -> ShowWindow). A 68K program that patches ShowWindow to call DrawMenuBar afterwards (SimpleText's
 * Color Menu add-on) then recurses until the stack ends. In _eShowMenu, when the menu is the root
 * menu (the menu bar) and the Menu Manager's "menu bar shown" byte (globals r2+21332, byte +5) is
 * already set, the new code skips ShowWindow; otherwise it sets that byte BEFORE it calls
 * ShowWindow, so a nested DrawMenuBar from the program's ShowWindow patch finds it set and stops.
 * Seventeen words at Menus code+0xE7C0 are rewritten in place (the last two, the call and the TOC
 * reload, are unchanged); the member keeps its size and the resource fork is untouched. Runs after
 * menus_divider_leading_hyphen and pins its output exactly (both forks) and the exact result.
 * DEVIATION from D11E4. */
#define MENUSBUNDLE_SM_SHA256 "521345afbfcefb74a20ac4f042acb1d6cac5b1e38354fcd8697e263301727c51"      /* D11E4 + ops 29-30 + FBB-18 (data fork) */
#define MENUSBUNDLE_SM_RSRC_SHA256 "60e2bdbd7d0f1f501e60b8a0e06526d05df4824898b2ff9974b71794b1076958" /* unchanged since ops 29-30 */
#define MENUSBUNDLE_SM_OUT_SHA256 "5751846152b064f4419179e9b770beb719a60b2baff715d094684c235fe41403"  /* the exact result */
#define MENUS_SHOWMENU_SITE 0xE7C0u
#define MENUS_SHOWMENU_WORDS 17u

static const uint32_t menus_showmenu_before[MENUS_SHOWMENU_WORDS] = {
    0xB0610038u, 0xA0810038u, 0x2C040000u, 0x40810038u, 0x80A2FFFCu, 0x38A50054u, 0xA0C10038u, 0x54C63032u,
    0x7CA53214u, 0x38A5FFC0u, 0x90A1003Cu, 0x80E1003Cu, 0x81070004u, 0x91010040u, 0x80610040u, 0x48009C11u,
    0x80410014u
};
static const uint32_t menus_showmenu_after[MENUS_SHOWMENU_WORDS] = {
    0x5464043Fu, 0x41820040u, 0x38A25354u, 0x80C50020u, 0x80E10068u, 0x7C073040u, 0x40820018u, 0x88C50005u,
    0x2C060000u, 0x40820020u, 0x38C00001u, 0x98C50005u, 0x54863032u, 0x7CC53214u, 0x80660018u, 0x48009C11u,
    0x80410014u
};

/* Patch the Menus member [m_off, m_off+m_len) of `old` into *out (same length). */
static void menus_showmenu_fork(const ch_buf *old, size_t m_off, size_t m_len, const char *sha_in,
                                const char *sha_out, ch_buf *out)
{
    char sha[65];
    uint32_t code_off, code_len;
    size_t k, at;

    ch_sha256_hex(old->p, old->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("MenusBundle is not D11E4 + the D4 guard + the FBB-5 menuProc fix + the FBB-18 divider fix; "
               "refusing the FBB-17 ShowMenu patch");
    if (m_off + m_len > old->len || m_len < 68)
        ch_die("Menus member runs past the end of the data fork");
    code_off = ch_rd32(old->p + m_off + 40 + 20); /* section-0 container offset */
    code_len = ch_rd32(old->p + m_off + 40 + 16); /* section-0 container length */
    if ((size_t)code_off + MENUS_SHOWMENU_SITE + 4 * MENUS_SHOWMENU_WORDS > m_len ||
        MENUS_SHOWMENU_SITE + 4 * MENUS_SHOWMENU_WORDS > code_len)
        ch_die("unexpected Menus bytes at code+0x%x (past the code section)", (unsigned)MENUS_SHOWMENU_SITE);
    at = m_off + code_off + MENUS_SHOWMENU_SITE;
    for (k = 0; k < MENUS_SHOWMENU_WORDS; k++)
        if (ch_rd32(old->p + at + 4 * k) != menus_showmenu_before[k])
            ch_die("unexpected Menus bytes at code+0x%x", (unsigned)(MENUS_SHOWMENU_SITE + 4 * k));
    ch_buf_init(out);
    ch_buf_put(out, old->p, old->len);
    for (k = 0; k < MENUS_SHOWMENU_WORDS; k++)
        ch_wr32(out->p + at + 4 * k, menus_showmenu_after[k]);
    ch_sha256_hex(out->p, out->len, sha);
    if (strcmp(sha, sha_out) != 0)
        ch_die("the FBB-17 MenusBundle result is not the expected bytes");
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_menus_showmenu_patch(const ch_buf *fork, size_t m_off, size_t m_len,
                                          const char *sha_in_override, const char *sha_out_override,
                                          ch_buf *out)
{
    menus_showmenu_fork(fork, m_off, m_len, sha_in_override ? sha_in_override : MENUSBUNDLE_SM_SHA256,
                        sha_out_override ? sha_out_override : MENUSBUNDLE_SM_OUT_SHA256, out);
}
#endif

static void apply_menus_showmenu_once(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                      const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, MENUSBUNDLE_PATH);
    ch_buf old, rsrc, new;
    ch_menus_member *members;
    size_t n_members;
    char sha[65];

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    ch_sha256_hex(rsrc.p, rsrc.len, sha);
    if (strcmp(sha, MENUSBUNDLE_SM_RSRC_SHA256) != 0)
        ch_die("MenusBundle's resource fork is not D11E4 + ops 29-30; refusing the FBB-17 ShowMenu patch");
    n_members = cfrg_members(rsrc.p, rsrc.len, &members);
    if (n_members <= MENUS_MEMBER)
        ch_die("MenusBundle has no Menus cfrg member");
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    menus_showmenu_fork(&old, members[MENUS_MEMBER].off, members[MENUS_MEMBER].ln, MENUSBUNDLE_SM_SHA256,
                        MENUSBUNDLE_SM_OUT_SHA256, &new);
    ch_buf_free(&old);
    ch_buf_free(&rsrc);
    install_d_fork(work, v, ent, "MenusBundle", &new, ct);
    ch_buf_free(&new);
    free(members);
}

/* ------------------------------------------------------------------ commtoolbox_c_order_glue
 * (FBB-15, owner decision 2026-12-21 "go with your recommendations", fix B; see
 * documentation/failures/FBB-15_ctb-argument-order.md). The 68K Communications Toolbox glue in
 * :System Libraries:CommToolbox (reached through _CommToolboxDispatch) copies the caller's parameter
 * bytes unchanged onto the stack (Pascal order) and then JSRs to a routine descriptor from one of five
 * tables (CTBUtilities, Connections, Terminals, FileTransfers, CommResources); all 166 descriptors
 * declare C order, so the callee reads its arguments reversed (GraphicConverter's AppendDITL gets
 * 0x000203F1 as its dialog and faults). The glue is the pattern-initialized data section (section 1,
 * the last section in the file; unpacked 0x200 B, total 0x204 B). Fix B replaces the glue's call
 * section so it pushes the parameter bytes in C order, as the descriptors declare, and removes the
 * stack clean-up that did nothing.
 *
 * The new image is built at apply time FROM the original image, by a recipe, so this source carries
 * no bytes of Apple's glue (AGENTS.md rule 3): the new call section is our own code (assembly in the
 * comments of commtoolbox_new_tail). The recipe, as offsets in the unpacked section image:
 *   - four copy ranges of the old image (commtoolbox_copy) make new[0x00..0xEE); the old ranges
 *     [0x2C,0x38) (three `clr.l -4/-8/-12(a6)`), [0x8A,0x8E) and [0xDA,0xDE) (two `cmp.w #0,d0`)
 *     are left out;
 *   - the displacements that changed distance are re-encoded (commtoolbox_fix): the ten
 *     `pea d16(pc)` to the message strings (the strings do not move) and the three exits that went
 *     to the old error path at 0x126, which now go to the new error label at 0x128;
 *   - new[0xEE..0x134) is the 70-byte new call section (our code);
 *   - new[0x134..0x200) = old[0x134..0x200), the strings.
 * The data fork, the old image, the new image and the new PEF are pinned by SHA-256. The resource
 * fork is untouched. DEVIATION from D11E4. */
#define COMMTOOLBOX_PATH ":System Libraries:CommToolbox"
#define COMMTOOLBOX_SHA256 "71aa7e42fd4c699a2cdab5a19acc986888e377e4513b3a7cd082b72aa2512bd1"        /* D11E4 original (data fork) */
#define COMMTOOLBOX_IMG_SHA256 "9825bc0ed849142db0503548ee573eeadff932b44b52ebbe71132fabc7dad18e"    /* section 1 unpacked, 0x204 B */
#define COMMTOOLBOX_NEW_IMG_SHA256 "ad70d3d247082ad55ab9f9cc69c7affd132620310366fdd3f3d6043578da8fe2" /* the new image, 0x200 B */
#define COMMTOOLBOX_NEW_SHA256 "521af687aa5b14050dcff2456825dafc89845e46bf90cd50d6fd986ac7d7713b"     /* the exact new data fork */
#define COMMTOOLBOX_DATA_SECTION 1u
#define COMMTOOLBOX_IMG_LEN 0x200u

/* old[from, to) lands at new[0x..] consecutively, in this order (the head 0x00..0x1A is the 68K
 * code fragment's own entry stub and is copied with the rest of the first range) */
static const struct {
    uint32_t from, to;
} commtoolbox_copy[4] = {
    { 0x000u, 0x02Cu }, /* head, entry, link/movem/move.w/move.l/and.l */
    { 0x038u, 0x08Au }, /* from the first selector test to the first CodeFragmentDispatch result */
    { 0x08Eu, 0x0DAu }, /* from the first exit branch to the second result */
    { 0x0DEu, 0x102u }, /* from the second exit branch to the end of the old call section's lookup loop */
};
#define COMMTOOLBOX_NEW_TAIL_AT 0x0EEu /* where the new call section starts (copied ranges end here) */
#define COMMTOOLBOX_NEW_TAIL_LEN 70u
#define COMMTOOLBOX_STRINGS_AT 0x134u  /* old[0x134..0x200) = new[0x134..0x200) */

/* displacement fixes, as (offset in the NEW image, width in bytes, new big-endian value): ten
 * `pea d16(pc)` strings (their targets do not move), the first exit `bne.w`, the other two exits. */
static const struct {
    uint32_t at;
    uint32_t width;
    uint32_t value;
} commtoolbox_fix[13] = {
    { 0x036u, 2, 0x0110u }, { 0x040u, 2, 0x0148u }, { 0x04Au, 2, 0x011Eu }, { 0x054u, 2, 0x017Cu },
    { 0x05Eu, 2, 0x014Eu }, /* pea: the five connection-call strings */
    { 0x080u, 2, 0x00A8u }, /* bne.w error (new 0x128) */
    { 0x090u, 2, 0x00C2u }, { 0x09Au, 2, 0x00FCu }, { 0x0A4u, 2, 0x00CEu }, { 0x0AEu, 2, 0x0130u },
    { 0x0B8u, 2, 0x0102u }, /* pea: the five resource-lookup strings */
    { 0x0CBu, 1, 0x5Cu },   /* bne.s error */
    { 0x0E7u, 1, 0x40u },   /* beq.s error */
};

/* The new call section, new[0xEE..0x134), our own code (m68k, assembled with `as -m68020`); the
 * CodeFragmentDispatch calls and everything before are the copied-and-fixed ranges above. */
static const uint8_t commtoolbox_new_tail[COMMTOOLBOX_NEW_TAIL_LEN] = {
    0xD1, 0xD9,                         /* 0xEE  match:  adda.l (%a1)+,%a0                          */
    0x26, 0x29, 0x00, 0x0C,             /* 0xF0          move.l 12(%a1),%d3                          */
    0xEC, 0x8B,                         /* 0xF4          lsr.l  #6,%d3                               */
    0x74, 0xCC,                         /* 0xF6          moveq  #-52,%d2                             */
    0xDE, 0xC2,                         /* 0xF8          adda.w %d2,%sp                              */
    0x70, 0x00,                         /* 0xFA  fill:   moveq  #0,%d0                               */
    0x30, 0x20,                         /* 0xFC          move.w -(%a0),%d0                           */
    0x72, 0x03,                         /* 0xFE          moveq  #3,%d1                               */
    0xC2, 0x83,                         /* 0x100         and.l  %d3,%d1                              */
    0x55, 0x01,                         /* 0x102         subq.b #2,%d1                               */
    0x67, 0x0C,                         /* 0x104         beq.s  store                                */
    0x65, 0x08,                         /* 0x106         bcs.s  byte                                 */
    0x48, 0x40,                         /* 0x108         swap   %d0                                  */
    0x30, 0x20,                         /* 0x10A         move.w -(%a0),%d0                           */
    0x48, 0x40,                         /* 0x10C         swap   %d0                                  */
    0x60, 0x02,                         /* 0x10E         bra.s  store                                */
    0xE0, 0x48,                         /* 0x110 byte:   lsr.w  #8,%d0                               */
    0x2F, 0x80, 0x20, 0x34,             /* 0x112 store:  move.l %d0,52(%sp,%d2.w)                    */
    0x58, 0x42,                         /* 0x116         addq.w #4,%d2                               */
    0xE4, 0x8B,                         /* 0x118         lsr.l  #2,%d3                               */
    0x66, 0xDE,                         /* 0x11A         bne.s  fill                                 */
    0x4E, 0x91,                         /* 0x11C         jsr    (%a1)                                */
    0x4C, 0xEE, 0x00, 0xFC, 0xFD, 0xE8, /* 0x11E done:   movem.l -536(%fp),%d2-%d7                   */
    0x4E, 0x5E,                         /* 0x124         unlk   %fp                                  */
    0x4E, 0x75,                         /* 0x126         rts                                         */
    0x48, 0x7A, 0x00, 0x0A,             /* 0x128 error:  pea    msg(%pc)                             */
    0xAB, 0xFF,                         /* 0x12C         trap $ABFF                                  */
    0x60, 0xEE,                         /* 0x12E         bra.s  done                                 */
    0x4E, 0x71,                         /* 0x130         nop                                         */
    0x4E, 0x71,                         /* 0x132         nop                                         */
};

/* Build the new unpacked image (exactly COMMTOOLBOX_IMG_LEN B) from the old one into *out. old_len
 * must be at least that; the hashes are the old image's (all old_len bytes) and the new image's. */
static void commtoolbox_image(const uint8_t *old, size_t old_len, const char *sha_in, const char *sha_out,
                              ch_buf *out)
{
    char sha[65];
    size_t k, w;

    if (old_len < COMMTOOLBOX_IMG_LEN)
        ch_die("CommToolbox's glue image is shorter than %u B; refusing the FBB-15 patch",
               (unsigned)COMMTOOLBOX_IMG_LEN);
    ch_sha256_hex(old, old_len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("CommToolbox's glue image is not the known D11E4 original; refusing the FBB-15 patch");
    ch_buf_init(out);
    for (k = 0; k < sizeof commtoolbox_copy / sizeof commtoolbox_copy[0]; k++)
        ch_buf_put(out, old + commtoolbox_copy[k].from, commtoolbox_copy[k].to - commtoolbox_copy[k].from);
    if (out->len != COMMTOOLBOX_NEW_TAIL_AT)
        ch_die("FBB-15 recipe error: copied ranges end at 0x%x, not 0x%x", (unsigned)out->len,
               (unsigned)COMMTOOLBOX_NEW_TAIL_AT);
    for (k = 0; k < sizeof commtoolbox_fix / sizeof commtoolbox_fix[0]; k++) {
        if (commtoolbox_fix[k].at + commtoolbox_fix[k].width > out->len)
            ch_die("FBB-15 recipe error: fix at 0x%x is outside the copied ranges", (unsigned)commtoolbox_fix[k].at);
        for (w = 0; w < commtoolbox_fix[k].width; w++)
            out->p[commtoolbox_fix[k].at + w] =
                (uint8_t)(commtoolbox_fix[k].value >> (8 * (commtoolbox_fix[k].width - 1 - w)));
    }
    ch_buf_put(out, commtoolbox_new_tail, COMMTOOLBOX_NEW_TAIL_LEN);
    if (out->len != COMMTOOLBOX_STRINGS_AT)
        ch_die("FBB-15 recipe error: the new call section ends at 0x%x, not 0x%x", (unsigned)out->len,
               (unsigned)COMMTOOLBOX_STRINGS_AT);
    ch_buf_put(out, old + COMMTOOLBOX_STRINGS_AT, COMMTOOLBOX_IMG_LEN - COMMTOOLBOX_STRINGS_AT);
    ch_sha256_hex(out->p, out->len, sha);
    if (strcmp(sha, sha_out) != 0)
        ch_die("the FBB-15 CommToolbox glue image is not the expected bytes");
}

/* Rebuild the CommToolbox PEF *pef (the whole data fork): unpack section 1, run the recipe, re-pack
 * with ch_pef_replace_last_pidata. The three hashes pin the old image, the new image and the new PEF
 * (sha_pef_out may be NULL only in tests). */
static void commtoolbox_pef(const uint8_t *pef, size_t len, const char *sha_pef_in, const char *sha_img_in,
                            const char *sha_img_out, const char *sha_pef_out, ch_buf *out)
{
    char sha[65];
    ch_pef p;
    ch_buf img, new_img, packed, verify;

    ch_sha256_hex(pef, len, sha);
    if (strcmp(sha, sha_pef_in) != 0)
        ch_die("CommToolbox is not the known D11E4 original; refusing the FBB-15 patch");
    ch_pef_open(pef, len, 0, &p);
    if (p.nsec <= COMMTOOLBOX_DATA_SECTION || p.sec[COMMTOOLBOX_DATA_SECTION].kind != 2 ||
        p.sec[COMMTOOLBOX_DATA_SECTION].unpacked_len != COMMTOOLBOX_IMG_LEN)
        ch_die("CommToolbox section 1 is not a 0x%x B pattern-initialized data section",
               (unsigned)COMMTOOLBOX_IMG_LEN);
    ch_pef_section_image(&p, COMMTOOLBOX_DATA_SECTION, &img);
    ch_buf_init(&new_img);
    commtoolbox_image(img.p, img.len, sha_img_in, sha_img_out, &new_img);
    ch_buf_free(&img);
    ch_pef_replace_last_pidata(pef, len, new_img.p, new_img.len, &packed);
    ch_pef_close(&p);
    ch_pef_open(packed.p, packed.len, 0, &p);
    ch_pef_section_image(&p, COMMTOOLBOX_DATA_SECTION, &verify);
    ch_pef_close(&p);
    if (verify.len < new_img.len || memcmp(verify.p, new_img.p, new_img.len) != 0)
        ch_die("re-encoded CommToolbox data does not unpack to the new glue image");
    ch_buf_free(&verify);
    ch_buf_free(&new_img);
    if (sha_pef_out) {
        ch_sha256_hex(packed.p, packed.len, sha);
        if (strcmp(sha, sha_pef_out) != 0)
            ch_die("the FBB-15 CommToolbox result is not the expected bytes");
    }
    ch_buf_free(out);
    *out = packed;
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_commtoolbox_image(const uint8_t *old, size_t old_len, const char *sha_in_override,
                                       const char *sha_out_override, ch_buf *out)
{
    commtoolbox_image(old, old_len, sha_in_override ? sha_in_override : COMMTOOLBOX_IMG_SHA256,
                      sha_out_override ? sha_out_override : COMMTOOLBOX_NEW_IMG_SHA256, out);
}

void ch_stage4b_test_commtoolbox_pef(const uint8_t *pef, size_t len, const char *sha_pef_in,
                                     const char *sha_img_in, const char *sha_img_out, ch_buf *out)
{
    ch_buf_init(out);
    commtoolbox_pef(pef, len, sha_pef_in ? sha_pef_in : COMMTOOLBOX_SHA256,
                    sha_img_in ? sha_img_in : COMMTOOLBOX_IMG_SHA256,
                    sha_img_out ? sha_img_out : COMMTOOLBOX_NEW_IMG_SHA256, NULL, out);
}
#endif

static void apply_commtoolbox_c_order_glue(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                           const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, COMMTOOLBOX_PATH);
    ch_buf old, new_pef;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_buf_init(&new_pef);
    commtoolbox_pef(old.p, old.len, COMMTOOLBOX_SHA256, COMMTOOLBOX_IMG_SHA256, COMMTOOLBOX_NEW_IMG_SHA256,
                    COMMTOOLBOX_NEW_SHA256, &new_pef);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "CommToolbox", &new_pef, ct);
    ch_buf_free(&new_pef);
}

/* ------------------------------------------------------------------ memory_purge_debugger_and_memazerr
 * (FBB-19, owner decision "FBB-19 fix C + memAZErr -113", 2026-12-21). Three edits in the D11E4 Memory
 * library (:System Libraries:Memory), all with the project's own instructions; the code section starts
 * at container offset 0x80 and the sites are code-relative.
 *  1. code+0xFAA8 (PurgeAndMakeAlignedSpace): li r11,4 becomes li r11,0, so the routine no longer
 *     calls Debugger() (end-user fix C; dev images that keep a debugger lose that call too).
 *  2. SetPtrSize, code+0x29A4..+0x2A0C (27 words): the zone-validity test now reloads the pointer
 *     and calls IsAddressInSysZone (+0x669C), then IsAddressInTempZone (+0x67BC); a pointer in
 *     neither zone calls the Debugger glue (+0x164D0), restores r2, sets the result to -113
 *     (memAZErr) and branches to the exit (+0x2BF0). Branch table (site -> target):
 *       +0x29A8 bl +0x669C   +0x29B0 bne +0x2A10   +0x29B8 bl +0x67BC   +0x29C0 bne +0x2A10
 *       +0x29C4 bl +0x164D0  +0x29D4 b   +0x2BF0   rest nop.
 *  3. PtrZone, code+0x2C6C..+0x2CD4 (27 words): the same two zone tests; otherwise the Debugger glue,
 *     a returned zone of 0, memAZErr -113 and a branch to the exit (+0x2D38):
 *       +0x2C70 bl +0x669C   +0x2C78 bne +0x2CD8   +0x2C80 bl +0x67BC   +0x2C88 bne +0x2CD8
 *       +0x2C8C bl +0x164D0  +0x2CA4 b   +0x2D38   rest nop.
 * The input hash pins every byte; besides it only the single old word of edit 1 and the first and
 * last old word of each block are checked. The whole fork is hashed after patching. Same size;
 * runs after memory_handle_check and the other Memory ops. DEVIATION from D11E4. */
#define MEMPURGE_IN_SHA256 "68a4e58557e92b8c4b61864404f964762e125ab08ab0e623ec78db88e8e7f5d8"  /* D11E4 + the earlier Memory ops (data fork) */
#define MEMPURGE_OUT_SHA256 "99c3eb46f87e3db0906df9c677a29dec000c4f852567273719db8f6b2a520742" /* the exact result */
#define MEMPURGE_PURGE_SITE 0xFAA8u
#define MEMPURGE_SETPTR_SITE 0x29A4u
#define MEMPURGE_PTRZONE_SITE 0x2C6Cu
#define MEMPURGE_BLOCK_WORDS 27u

static const uint32_t mempurge_setptr_new[MEMPURGE_BLOCK_WORDS] = {
    0x80610078u, 0x48003CF5u, 0x2C030000u, 0x40820060u, 0x80610078u, 0x48003E05u, 0x2C030000u, 0x40820050u,
    0x48013B0Du, 0x80410014u, 0x3860FF8Fu, 0xB061003Cu, 0x4800021Cu, 0x60000000u, 0x60000000u, 0x60000000u,
    0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u,
    0x60000000u, 0x60000000u, 0x60000000u
};
static const uint32_t mempurge_ptrzone_new[MEMPURGE_BLOCK_WORDS] = {
    0x8061006Cu, 0x48003A2Du, 0x2C030000u, 0x40820060u, 0x8061006Cu, 0x48003B3Du, 0x2C030000u, 0x40820050u,
    0x48013845u, 0x80410014u, 0x38600000u, 0x90610038u, 0x3860FF8Fu, 0xB0610040u, 0x48000094u, 0x60000000u,
    0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u,
    0x60000000u, 0x60000000u, 0x60000000u
};

/* Patch the Memory data fork *fork in place; dies on any other bytes. sha_out NULL skips the result
 * check (never in production). */
static void memory_purge_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    static const struct {
        uint32_t site;
        uint32_t old_word;
    } anchors[5] = { { MEMPURGE_PURGE_SITE, 0x39600004u },
                     { MEMPURGE_SETPTR_SITE, 0x4800E275u },
                     { MEMPURGE_SETPTR_SITE + 4 * (MEMPURGE_BLOCK_WORDS - 1), 0x480001E4u },
                     { MEMPURGE_PTRZONE_SITE, 0x4800DFADu },
                     { MEMPURGE_PTRZONE_SITE + 4 * (MEMPURGE_BLOCK_WORDS - 1), 0x48000064u } };
    char sha[65];
    size_t code_off, k;
    uint8_t *code;

    if (fork->len < 44)
        ch_die("Memory is not the expected fork; refusing the FBB-19 patch");
    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("Memory is not D11E4 + the earlier Memory ops; refusing the FBB-19 patch");
    code_off = ch_rd32(fork->p + 40 + 20); /* section-0 container offset */
    for (k = 0; k < 5; k++)
        if (code_off + anchors[k].site + 4 > fork->len ||
            ch_rd32(fork->p + code_off + anchors[k].site) != anchors[k].old_word)
            ch_die("unexpected Memory bytes at code+0x%x", (unsigned)anchors[k].site);
    code = fork->p + code_off;
    ch_wr32(code + MEMPURGE_PURGE_SITE, 0x39600000u);
    for (k = 0; k < MEMPURGE_BLOCK_WORDS; k++) {
        ch_wr32(code + MEMPURGE_SETPTR_SITE + 4 * k, mempurge_setptr_new[k]);
        ch_wr32(code + MEMPURGE_PTRZONE_SITE + 4 * k, mempurge_ptrzone_new[k]);
    }
    if (sha_out) {
        ch_sha256_hex(fork->p, fork->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the FBB-19 Memory result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_memory_purge_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    memory_purge_fork(fork, sha_in_override ? sha_in_override : MEMPURGE_IN_SHA256,
                      sha_out_override ? sha_out_override : MEMPURGE_OUT_SHA256);
}
#endif

static void apply_memory_purge_debugger_and_memazerr(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                     const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, MEMORY_PATH);
    ch_buf old;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    memory_purge_fork(&old, MEMPURGE_IN_SHA256, MEMPURGE_OUT_SHA256);
    install_d_fork(work, v, ent, "Memory", &old, ct);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ files_getdiraccess_quiet_refusal
 * (F-39, owner decision A, 2026-12-22).
 * What D11E4 does: both native entry points of PBHGetDirAccess in the Files library (:System Libraries:Files)
 * are compiled with a constant flag that takes a "Not implemented" branch: it calls DebugStr and then stores
 * -50 (paramErr) in ioResult. System 7.5.5 returns -50 for this call on a volume without access control, so
 * D11E4's result code was right; only its debugger message was not.
 * DEVIATION from D11E4: in that branch the start of the DebugStr call (lwz r3,-524(r2)) becomes b +0x10, to
 * D11E4's own code that loads the parameter block, puts -50 in ioResult and returns. The flags stay as D11E4
 * has them. The version of 2026-12-21, which switched the call on, is replaced by this one.
 * The code section starts at file offset 0x3130; the two sites are code-relative:
 *  - _ePBHGetDirAccessSync  code+0xB610
 *  - _ePBHGetDirAccessAsync code+0xB710
 * Input data fork SHA-256 d9800073... (202,776 B, D11E4 + the earlier Files op files_zero_write). Same size.
 * The whole fork is hashed before and after; ten words of each branch are checked in between. */
#define GETDIRACCESS_IN_SHA256 "d9800073f66313e65cd86027a1432d3d05001b752593593df496fd45f1f18f46"
#define GETDIRACCESS_OUT_SHA256 "82004bf3769932f43023b8be7d6c3381a6f119568501ebd5f4b6466eb961ac37"
#define GETDIRACCESS_CONTEXT 0xB604u /* first checked word, sync; async = + GETDIRACCESS_ASYNC_STEP */
#define GETDIRACCESS_ASYNC_STEP 0x100u
#define GETDIRACCESS_CONTEXT_WORDS 10u
#define GETDIRACCESS_PATCH_WORD 3u   /* code+0xB610 and code+0xB710 */
#define GETDIRACCESS_NEW_WORD 0x48000010u /* b +0x10 */

/* Patch the Files data fork *fork in place; dies on any other bytes. sha_out NULL skips the result
 * check (never in production). */
static void files_getdiraccess_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    static const uint32_t context[2][GETDIRACCESS_CONTEXT_WORDS] = {
        { 0x38800000u, 0x2C840000u, 0x4086002Cu, 0x8062FDF4u, 0x30634D44u,
          0x4801A611u, 0x80410014u, 0x80610078u, 0x3880FFCEu, 0xB0830010u },
        { 0x38800000u, 0x2C840000u, 0x4086002Cu, 0x8062FDF4u, 0x30634D9Cu,
          0x4801A511u, 0x80410014u, 0x80610058u, 0x3880FFCEu, 0xB0830010u }
    };
    char sha[65];
    size_t code_off, k, w;

    if (fork->len < 44)
        ch_die("Files is not the expected fork; refusing the F-39 patch");
    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("Files is not D11E4 + the earlier Files op; refusing the F-39 patch");
    code_off = ch_rd32(fork->p + 40 + 20); /* section-0 container offset */
    for (k = 0; k < 2; k++) {
        for (w = 0; w < GETDIRACCESS_CONTEXT_WORDS; w++) {
            size_t at = GETDIRACCESS_CONTEXT + k * GETDIRACCESS_ASYNC_STEP + 4 * w;
            if (code_off + at + 4 > fork->len || ch_rd32(fork->p + code_off + at) != context[k][w])
                ch_die("unexpected Files bytes at code+0x%x", (unsigned)at);
        }
    }
    for (k = 0; k < 2; k++)
        ch_wr32(fork->p + code_off + GETDIRACCESS_CONTEXT + k * GETDIRACCESS_ASYNC_STEP + 4 * GETDIRACCESS_PATCH_WORD,
                GETDIRACCESS_NEW_WORD);
    if (sha_out) {
        ch_sha256_hex(fork->p, fork->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the F-39 Files result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_files_getdiraccess_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    files_getdiraccess_fork(fork, sha_in_override ? sha_in_override : GETDIRACCESS_IN_SHA256,
                            sha_out_override ? sha_out_override : GETDIRACCESS_OUT_SHA256);
}
#endif

static void apply_files_getdiraccess_quiet_refusal(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                            const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, FILES_PATH);
    ch_buf old;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    files_getdiraccess_fork(&old, GETDIRACCESS_IN_SHA256, GETDIRACCESS_OUT_SHA256);
    install_d_fork(work, v, ent, "Files", &old, ct);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ fscommon_mapped_eof_growth
 * (FBB-20 part 1; owner decisions "FBB-20: C, trace then fix at the source" and "Skip if unchanged",
 * 2026-12-21). D11E4 FSCommon's DoBackingRead raises a file's logical EOF on a page-in when a flag test on
 * the request passes, so reading a mapped file can make it longer. The change (nine words in place at
 * code+0xA600) raises the logical EOF on page-in only for scratch (VM) backing objects. It runs after
 * fscommon_trash_closed_buffers.
 * Input data fork SHA-256 eb91ab37... (188,880 B, D11E4 + the earlier FSCommon op); the exact result is
 * 34cff960... . Same size. The whole fork is hashed before and after; the nine old words are compared.
 * DEVIATION from D11E4. */
#define FSCOMMON_PATH ":System Libraries:FSCommon"
#define EOFGROW_IN_SHA256 "eb91ab37fd496f5731cf795f3b55e2bacc26bd34e6bc360e5af55ab5dfd8925c"
#define EOFGROW_OUT_SHA256 "34cff96045afe39460213ea62c991bac7ce48fc6acc73ee73cc27cc6c1003f12"
#define EOFGROW_SITE 0xA600u

static const uint8_t eofgrow_old[36] = {
    0x80, 0xa1, 0x00, 0x98, 0x38, 0xa5, 0x00, 0x2c, 0x80, 0xc5, 0x00, 0x2c, 0x38, 0xe0, 0x08, 0x00,
    0x60, 0xe7, 0x04, 0x00, 0x7c, 0xc6, 0x38, 0x38, 0x28, 0x06, 0x00, 0x00, 0x41, 0x82, 0x00, 0x74,
    0x81, 0x01, 0x00, 0x44
};
static const uint8_t eofgrow_new[36] = {
    0x81, 0x01, 0x00, 0x44, 0x81, 0x28, 0x00, 0x60, 0x81, 0x29, 0x00, 0x2c, 0x71, 0x29, 0x00, 0x02,
    0x41, 0x82, 0x00, 0x80, 0x80, 0xa1, 0x00, 0x98, 0x80, 0xc5, 0x00, 0x58, 0x70, 0xc6, 0x0c, 0x00,
    0x41, 0x82, 0x00, 0x70
};

/* Patch the FSCommon data fork *fork in place; dies on any other bytes. sha_out NULL skips the result
 * check (never in production). */
static void fscommon_eof_growth_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    static const ch_site_patch ps[1] = { { EOFGROW_SITE, eofgrow_old, eofgrow_new, 36 } };
    char sha[65];

    if (fork->len < 44)
        ch_die("FSCommon is not the expected fork; refusing the FBB-20 patch");
    patch_sites_in_fork(fork, sha_in, "FSCommon is not D11E4 + the earlier FSCommon op; refusing the FBB-20 patch",
                        "unexpected FSCommon bytes at code+0x%x", ps, 1);
    if (sha_out) {
        ch_sha256_hex(fork->p, fork->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the FBB-20 FSCommon result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_fscommon_eof_growth_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    fscommon_eof_growth_fork(fork, sha_in_override ? sha_in_override : EOFGROW_IN_SHA256,
                             sha_out_override ? sha_out_override : EOFGROW_OUT_SHA256);
}
#endif

static void apply_fscommon_mapped_eof_growth(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                             const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, FSCOMMON_PATH);
    ch_buf old;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    fscommon_eof_growth_fork(&old, EOFGROW_IN_SHA256, EOFGROW_OUT_SHA256);
    pad_to_physical(&old, ent->d_py_len, FSCOMMON_PATH);
    ch_hfs_write_fork(v, work, ent->d_exts, old.p, old.len);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ coreresources_exact_length
 * (FBB-20 part 2; owner decisions "FBB-20: C, trace then fix at the source" and "Skip if unchanged",
 * 2026-12-21). When D11E4 CoreResources destroys a modern resource container it sets the file's EOF to the
 * container's length whether or not anything changed, and UpdateResFile leaves a file that really grew at
 * its old length until the close (which, with fscommon_mapped_eof_growth, no page-in raises any more).
 *  A. code+0x195B4..+0x195F8 (18 words, same length, no branch enters it): the length and date are written
 *     only when the container's own "has changed" flag (this+119) is set; the dead store of the status
 *     (204(r29), never read again) goes away. addic where D11E4 uses addic.
 *  B. UpdateResFile__16TModernContainer, code+0x17068: b +4 becomes b stub. The stub, appended to the code
 *     section, grows the resource fork to the container's length (this+96) when the container changed and
 *     the fork is shorter (never truncating while the area is mapped), keeps an earlier error, and returns
 *     to +0x1706C. r30/r31 are not used after +0x17064 and the epilogue reloads them.
 *  C. SetFileAttributes__16TModernContainer, code+0x167BC..+0x167F0 (14 words, same length, no branch enters
 *     it): the Resource Manager client passes the file's attribute byte on every update or close of a
 *     writable file, so D11E4's unconditional HasChanged(1) stamped a new modification date on a file
 *     nobody edited. Only a different value is an edit: the byte is stored and this+119 set only then; the
 *     flag is never cleared here. 88(r1) gets r29 (the constant 0 that 80(r1) held) directly.
 * Input data fork 94f44b03... (164,928 B, what coreresources_lang_check leaves); the exact result is
 * b4e5a857... (165,072 B). Runs after coreresources_lang_check. cfrg member 0 grows by 144 B.
 * DEVIATION from D11E4. */
#define CORERES_LEN_IN_SHA256 "94f44b03ec497d5f56aa474bf3d911985facb4bc74fff64a3b47e2f277d16aa5"
#define CORERES_LEN_OUT_SHA256 "b4e5a8574352332cd9cae1a64f642eb7d53e3aa36ad38f97d8c0a2713416eb62"
#define CORERES_LEN_WINDOW 0x195B4u
#define CORERES_LEN_WINDOW_WORDS 18u
#define CORERES_ATTR_WINDOW 0x167BCu
#define CORERES_ATTR_WINDOW_WORDS 14u
#define CORERES_LEN_UPDATE_SITE 0x17068u /* b +4 */
#define CORERES_LEN_UPDATE_RESUME 0x1706Cu
#define CORERES_GET_FORK_LENGTH 0x3F30u /* RMCGetForkLengthFromRef(ref, fork, &len) */
#define CORERES_SET_EOF_GLUE 0x1A874u   /* FSMappedFileSetAbsoluteEOF glue */
#define CORERES_LEN_STUB_WORDS 32u

static void coreres_length_stub(uint32_t s, ch_buf *out)
{
    const uint32_t keep = s + 0x74u, done = s + 0x7Cu;
    uint32_t w[CORERES_LEN_STUB_WORDS];
    unsigned k;

    w[0] = 0x83E10068u;                                   /* lwz r31,104(r1)   this */
    w[1] = 0x881F0077u;                                   /* lbz r0,119(r31) */
    w[2] = 0x28000000u;                                   /* cmplwi r0,0 */
    w[3] = pef_ppc_bc(s + 0x0Cu, done, 0x41820000u);      /* beq out: nothing changed */
    w[4] = 0x7C7E1B78u;                                   /* mr r30,r3         the flush status */
    w[5] = 0x9421FFB0u;                                   /* stwu r1,-80(r1) */
    w[6] = 0x807F0028u;                                   /* lwz r3,40(r31)    FSObjectRef */
    w[7] = 0x28030000u;                                   /* cmplwi r3,0 */
    w[8] = pef_ppc_bc(s + 0x20u, keep, 0x41820000u);      /* beq keep */
    w[9] = 0x38800002u;                                   /* li r4,2           resource fork */
    w[10] = 0x38A10038u;                                  /* addi r5,r1,56 */
    w[11] = ch_ppc_branch(s + 0x2Cu, CORERES_GET_FORK_LENGTH, 1);
    w[12] = 0x2C030000u;                                  /* cmpwi r3,0 */
    w[13] = pef_ppc_bc(s + 0x34u, keep, 0x40820000u);     /* bne keep */
    w[14] = 0x80010038u;                                  /* lwz r0,56(r1) */
    w[15] = 0x809F0060u;                                  /* lwz r4,96(r31)    the length needed */
    w[16] = 0x7C002040u;                                  /* cmplw r0,r4 */
    w[17] = pef_ppc_bc(s + 0x44u, keep, 0x40800000u);     /* bge keep */
    w[18] = 0x90810044u;                                  /* stw r4,68(r1) */
    w[19] = 0x38000000u;                                  /* li r0,0 */
    w[20] = 0x90010040u;                                  /* stw r0,64(r1) */
    w[21] = 0x807F0054u;                                  /* lwz r3,84(r31) */
    w[22] = 0x38810040u;                                  /* addi r4,r1,64 */
    w[23] = 0x38A10048u;                                  /* addi r5,r1,72 */
    w[24] = ch_ppc_branch(s + 0x60u, CORERES_SET_EOF_GLUE, 1);
    w[25] = 0x80410014u;                                  /* lwz r2,20(r1) */
    w[26] = 0x2C1E0000u;                                  /* cmpwi r30,0 */
    w[27] = pef_ppc_bc(s + 0x6Cu, keep, 0x40820000u);     /* bne keep: an earlier error wins */
    w[28] = 0x7C7E1B78u;                                  /* mr r30,r3 */
    w[29] = 0x7FC3F378u;                                  /* keep: mr r3,r30 */
    w[30] = 0x38210050u;                                  /* addi r1,r1,80 */
    w[31] = ch_ppc_branch(done, CORERES_LEN_UPDATE_RESUME, 0); /* out: b back */
    for (k = 0; k < CORERES_LEN_STUB_WORDS; k++) {
        uint8_t b[4];
        ch_wr32(b, w[k]);
        ch_buf_put(out, b, 4);
    }
}

/* Build the patched CoreResources data fork in *out (initialised here) from `old`, whose cfrg member 0 is
 * [0, m_len); *grow receives the bytes added to that member. Dies on any other bytes. sha_out NULL skips
 * the result check (never in production). */
static void coreres_exact_length_fork(const ch_buf *old, size_t m_len, const char *sha_in, const char *sha_out,
                                      ch_buf *out, uint32_t *grow)
{
    static const uint32_t window_old[CORERES_LEN_WINDOW_WORDS] = {
        0x38600000u, 0x907D00B8u, 0x807D0118u, 0x80630060u, 0x907D00BCu, 0x807D0118u,
        0x80630054u, 0x309D00B8u, 0x30BD00C0u, 0x4800129Du, 0x80410014u, 0x907D00CCu,
        0x807D0118u, 0x88630074u, 0x28830000u, 0x40860014u, 0x807D0118u, 0x80630054u
    };
    static const uint32_t window_new[CORERES_LEN_WINDOW_WORDS] = {
        0x80DD0118u, /* lwz r6,280(r29)     this */
        0x88060077u, /* lbz r0,119(r6)      "has changed" */
        0x28800000u, /* cmplwi cr1,r0,0 */
        0x41860024u, /* beq cr1,+0x195E4    unchanged */
        0x38000000u, /* li r0,0 */
        0x901D00B8u, /* stw r0,184(r29) */
        0x80060060u, /* lwz r0,96(r6) */
        0x901D00BCu, /* stw r0,188(r29) */
        0x80660054u, /* lwz r3,84(r6) */
        0x309D00B8u, /* addic r4,r29,184 */
        0x30BD00C0u, /* addic r5,r29,192 */
        0x48001295u, /* bl +0x1A874 */
        0x80410014u, /* +0x195E4: lwz r2,20(r1) */
        0x80DD0118u, /* lwz r6,280(r29) */
        0x88660074u, /* lbz r3,116(r6) */
        0x28830000u, /* cmplwi cr1,r3,0 */
        0x40860010u, /* bne cr1,+0x19604 */
        0x80660054u  /* lwz r3,84(r6) */
    };
    static const uint32_t attr_old[CORERES_ATTR_WINDOW_WORDS] = {
        0x80610088u, 0x4BFFD291u, 0x80610088u, 0x80830078u, 0x8861008Cu, 0x98640016u, 0x80610088u,
        0x38800001u, 0x4BFFF1CDu, 0x80610088u, 0x4BFFD385u, 0x387D0000u, 0x80810050u, 0x90810058u
    };
    static const uint32_t attr_new[CORERES_ATTR_WINDOW_WORDS] = {
        0x80610088u, /* lwz r3,136(r1)      this */
        0x4BFFD291u, /* bl +0x13A50 */
        0x80610088u, /* lwz r3,136(r1) */
        0x80830078u, /* lwz r4,120(r3) */
        0x88A1008Cu, /* lbz r5,140(r1)      the new attribute byte */
        0x88040016u, /* lbz r0,22(r4)       the current one */
        0x7C002840u, /* cmplw r0,r5 */
        0x41820010u, /* beq +0x167E8        same value: not an edit, skip the store and flag */
        0x98A40016u, /* stb r5,22(r4) */
        0x38000001u, /* li r0,1 */
        0x98030077u, /* stb r0,119(r3)      "has changed" */
        0x4BFFD381u, /* +0x167E8: bl +0x13B68 (both paths, as D11E4) */
        0x387D0000u, /* addi r3,r29,0 */
        0x93A10058u  /* stw r29,88(r1) */
    };
    ch_buf extra, grown;
    size_t code_off, code_len, pad, k;
    uint32_t stub, start;
    char sha[65];

    if (old->len < 40 + 3 * 28 || m_len > old->len)
        ch_die("CoreResources is not the expected fork; refusing the FBB-20 patch");
    ch_sha256_hex(old->p, old->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("CoreResources is not what coreresources_lang_check leaves; refusing the FBB-20 patch");
    code_off = ch_rd32(old->p + 40 + 20); /* section-0 container offset */
    code_len = ch_rd32(old->p + 40 + 16);
    if (code_off + code_len > m_len || CORERES_SET_EOF_GLUE + 4 > code_len ||
        CORERES_LEN_WINDOW + 4 * CORERES_LEN_WINDOW_WORDS > code_len)
        ch_die("unexpected CoreResources layout; refusing the FBB-20 patch");
    for (k = 0; k < CORERES_LEN_WINDOW_WORDS; k++)
        if (ch_rd32(old->p + code_off + CORERES_LEN_WINDOW + 4 * k) != window_old[k])
            ch_die("unexpected CoreResources bytes at code+0x%x", (unsigned)(CORERES_LEN_WINDOW + 4 * k));
    for (k = 0; k < CORERES_ATTR_WINDOW_WORDS; k++)
        if (ch_rd32(old->p + code_off + CORERES_ATTR_WINDOW + 4 * k) != attr_old[k])
            ch_die("unexpected CoreResources bytes at code+0x%x", (unsigned)(CORERES_ATTR_WINDOW + 4 * k));
    if (ch_rd32(old->p + code_off + CORERES_LEN_UPDATE_SITE) != 0x48000004u)
        ch_die("unexpected CoreResources bytes at code+0x%x", (unsigned)CORERES_LEN_UPDATE_SITE);
    if (ch_rd32(old->p + code_off + CORERES_GET_FORK_LENGTH) != 0x7C0802A6u)
        ch_die("unexpected CoreResources bytes at code+0x%x", (unsigned)CORERES_GET_FORK_LENGTH);
    if (ch_rd32(old->p + code_off + CORERES_SET_EOF_GLUE) != 0x818201BCu)
        ch_die("unexpected CoreResources bytes at code+0x%x", (unsigned)CORERES_SET_EOF_GLUE);
    /* The code section ends unaligned: pad to a word, then the stub, then zeros to a multiple of 16 so
     * the sections after it keep their file alignment. */
    pad = (4u - (code_len & 3u)) & 3u;
    stub = (uint32_t)(code_len + pad);
    ch_buf_init(&extra);
    ch_buf_zero(&extra, pad);
    coreres_length_stub(stub, &extra);
    ch_buf_zero(&extra, (16u - (extra.len & 15u)) & 15u);
    ch_pef_grow_code_section(old->p, m_len, extra.p, extra.len, &grown, &start);
    if (start != code_len)
        ch_die("code growth offset mismatch");
    for (k = 0; k < CORERES_LEN_WINDOW_WORDS; k++)
        ch_wr32(grown.p + code_off + CORERES_LEN_WINDOW + 4 * k, window_new[k]);
    for (k = 0; k < CORERES_ATTR_WINDOW_WORDS; k++)
        ch_wr32(grown.p + code_off + CORERES_ATTR_WINDOW + 4 * k, attr_new[k]);
    ch_wr32(grown.p + code_off + CORERES_LEN_UPDATE_SITE, ch_ppc_branch(CORERES_LEN_UPDATE_SITE, stub, 0));
    ch_buf_init(out);
    ch_buf_put(out, grown.p, grown.len);
    ch_buf_put(out, old->p + m_len, old->len - m_len);
    *grow = (uint32_t)extra.len;
    ch_buf_free(&grown);
    ch_buf_free(&extra);
    if (sha_out) {
        ch_sha256_hex(out->p, out->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the FBB-20 CoreResources result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_coreres_exact_length_patch(const ch_buf *fork, size_t m_len, const char *sha_in_override,
                                                const char *sha_out_override, ch_buf *out)
{
    uint32_t grow;
    coreres_exact_length_fork(fork, m_len, sha_in_override ? sha_in_override : CORERES_LEN_IN_SHA256,
                              sha_out_override ? sha_out_override : CORERES_LEN_OUT_SHA256, out, &grow);
}
#endif

static void apply_coreresources_exact_length(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                             const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, CORERES_PATH);
    ch_buf old, rsrc, new_fork;
    ch_menus_member *members;
    size_t n_members;
    uint32_t grow;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    n_members = cfrg_members(rsrc.p, rsrc.len, &members);
    if (n_members <= CORERES_MEMBER || members[CORERES_MEMBER].off != 0)
        ch_die("unexpected CoreResources cfrg member 0");
    coreres_exact_length_fork(&old, members[CORERES_MEMBER].ln, CORERES_LEN_IN_SHA256, CORERES_LEN_OUT_SHA256,
                              &new_fork, &grow);
    install_member_growth(work, v, ent, "CoreResources", members, n_members, CORERES_MEMBER, 0, grow,
                          &new_fork, &rsrc, ct);
    ch_buf_free(&old);
    free(members);
}

/* ------------------------------------------------------------------ coreresources_map_body_check
 * (F-35, F-36; 2026-12-22). D11E4 checks only the four header numbers of a resource map
 * (TModernContainer::Validate, run before every open and by RMCValidate) and then follows the type list,
 * the reference lists, the name offsets and the data offsets with no limit: a damaged file (F-36), or the
 * same structure inside a 'lang' resource at +0x2C, where the F-33 stub checks only the first offsets
 * (F-35), sends the resource server outside its buffer. DEVIATION from D11E4: a leaf routine appended to
 * the CoreResources code section, map_body_ok(base, size, mode), walks every one of those offsets first
 * (32-bit unsigned, no sum that can wrap; r0, r3-r12, cr0, cr1 and ctr only, no stack). It reads what the
 * reader reads:
 *  mode 0 (a resource fork, limits = the whole mapped fork, not the map length in the header): size >= 16,
 *    the map (30 bytes) inside; the type count is the signed word at map+0x1C, plus 1; type list at
 *    map + u16[map+0x18] + 2, 8 B each; each type's signed count at +4, plus 1, references at
 *    type list + u16[+6], 12 B each; a name offset other than 0xFFFF is signed, from map + u16[map+0x1A],
 *    and the Pascal string fits; data offset (24 bits) from the data start leaves room for the length word.
 *    The length word itself is not checked (D11E4 survives a too large one).
 *  mode 1 ('lang'; what LanguagesBoot reads): the type count is the word at the type list, unsigned
 *    offsets, and each data length fits too.
 * Two hooks, each on the existing error path of its caller, so callers see errors they already know:
 *  A. Validate, code+0x16EC0: `lwz r3,80(r1)` becomes `b stubV`. When the header checks passed
 *     (80(r1) = 0) stubV runs mode 0 on this->+0x5C / +0x60 and, if it fails, stores 707 (the header
 *     check's own result). `this` is at 168(r1) and the LR is saved at 152(r1), so `bl` is free.
 *  B. the F-33 stub, word 22 (`b resume`, the good exit): `b stubL`. It runs mode 1 on B+0x2C, n-0x2C
 *     when u32[B+0x28] != 0; a failure goes to the F-33 stub's own refusal (both buffers freed, the file
 *     is unlocalized).
 * Input data fork b4e5a857... (what coreresources_exact_length leaves; cfrg member 0 grows by 448 B).
 * Words from build/f35_38 assembler sources; the unit tests run the table against a C twin. */
#define CORERES_MAP_IN_SHA256 CORERES_LEN_OUT_SHA256
#define CORERES_MAP_OUT_SHA256 "6fdb8b6b0b62dbeca1fac057b0d98abacf8d642eda0ca2593681f8de216edb4f"
#define CORERES_VALIDATE_SITE 0x16EC0u   /* lwz r3,80(r1): the header checks are done */
#define CORERES_VALIDATE_RESUME 0x16EC8u /* bne cr1: r3 != 0 = refused */
#define CORERES_VALIDATE_STWU 0x16D68u   /* stwu r1,-144(r1) */
#define CORERES_VALIDATE_SAVE 0x16D74u   /* stw r3,168(r1): this */
#define CORERES_F33_STUB 0x24F00u        /* where coreresources_lang_check appended its stub */
#define CORERES_F33_GOOD (CORERES_F33_STUB + 0x58u)
#define CORERES_F33_BAD (CORERES_F33_STUB + 0x5Cu)
#define CORERES_MAP_WORDS 85u
#define CORERES_MAP_VSTUB_WORDS 13u
#define CORERES_MAP_LSTUB_WORDS 12u

static const uint32_t coreres_map_body_words[CORERES_MAP_WORDS] = {
    0x2C850000u, 0x28040010u, 0x41800144u, 0x80C30000u, 0x80E30004u, 0x7C072040u, /* cr1 = mode 0; d, m */
    0x41810134u, 0x7C072050u, 0x2800001Eu, 0x41800128u, 0x7D233A14u, 0xA109001Au, /* size-m >= 0x1E; r9 = map */
    0x7D083A14u, 0xA1490018u, 0x7CEA3A14u, 0x40860014u, 0xA8A9001Cu, 0x34A50001u, /* nl, tl; mode 0: s16 count+1 */
    0x408100FCu, 0x48000018u, 0x38070002u, 0x7C002040u, 0x418100F4u, 0x7CA33A2Eu, /* mode 1: tl+2 <= size */
    0x38A50001u, 0x39270002u, 0x7C092040u, 0x418100E0u, 0x7C092050u, 0x54AB1838u, /* e; e+8*types <= size */
    0x7C0B0040u, 0x418100D0u, 0x7D834A14u, 0x4086000Cu, 0xA96C0004u, 0x48000008u, /* type_loop: ref count */
    0xA16C0004u, 0x356B0001u, 0x408100A0u, 0xA14C0006u, 0x7D4A3A14u, 0x7C0A2040u, /* r = tl + u16[e+6] */
    0x418100A4u, 0x7D6903A6u, 0x1D6B000Cu, 0x7C0A2050u, 0x7C0B0040u, 0x41810090u, /* r+12*refs <= size */
    0x7D835214u, 0xA16C0002u, 0x280BFFFFu, 0x41820028u, 0x40860008u, 0x7D6B0734u, /* ref_loop: name */
    0x7D6B4214u, 0x7C0B2040u, 0x4080006Cu, 0x7C0358AEu, 0x7D6B2050u, 0x7C005840u, /* p < size; len < size-p */
    0x4080005Cu, 0x816C0004u, 0x556B023Eu, 0x7C062040u, 0x4181004Cu, 0x7D6B3214u, /* o; d <= size; q = d+o */
    0x7C0B2040u, 0x41810040u, 0x7C0B2050u, 0x28000004u, 0x41800034u, 0x41860014u, /* size-q >= 4 */
    0x7D83582Eu, 0x3000FFFCu, 0x7C0C0040u, 0x41810020u, 0x394A000Cu, 0x4200FF8Cu, /* mode 1: length fits */
    0x39290008u, 0x34A5FFFFu, 0x4181FF40u, 0x38600000u, 0x4E800020u, 0x38600001u, /* next; good: 0; bad: 1 */
    0x4E800020u
};

/* stubV at code offset s; the routine is at `body`. */
static void coreres_map_validate_stub(uint32_t s, uint32_t body, uint32_t w[CORERES_MAP_VSTUB_WORDS])
{
    const uint32_t back = s + 0x30u;
    w[0] = 0x80610050u;                              /* lwz r3,80(r1)      the replaced word */
    w[1] = 0x2C830000u;                              /* cmpwi cr1,r3,0 */
    w[2] = pef_ppc_bc(s + 0x08u, back, 0x40860000u); /* bne cr1: already refused */
    w[3] = 0x80A100A8u;                              /* lwz r5,168(r1)     this */
    w[4] = 0x8065005Cu;                              /* lwz r3,0x5C(r5)    the mapped fork */
    w[5] = 0x80850060u;                              /* lwz r4,0x60(r5)    its length */
    w[6] = 0x38A00000u;                              /* li r5,0 */
    w[7] = ch_ppc_branch(s + 0x1Cu, body, 1);
    w[8] = 0x2C830000u;                              /* cmpwi cr1,r3,0 */
    w[9] = pef_ppc_bc(s + 0x24u, back, 0x41860000u); /* beq cr1: good */
    w[10] = 0x386002C3u;                             /* li r3,707 */
    w[11] = 0x90610050u;                             /* stw r3,80(r1) */
    w[12] = ch_ppc_branch(back, CORERES_VALIDATE_RESUME, 0); /* cr1: ne = refused */
}

/* stubL at code offset s: entered with r3 = B (the 'lang' resource) and r4 = n. */
static void coreres_map_lang_stub(uint32_t s, uint32_t body, uint32_t w[CORERES_MAP_LSTUB_WORDS])
{
    const uint32_t good = s + 0x2Cu;
    w[0] = 0x80A30028u;                              /* lwz r5,0x28(r3) */
    w[1] = 0x2C050000u;                              /* cmpwi r5,0 */
    w[2] = pef_ppc_bc(s + 0x08u, good, 0x41820000u); /* beq: no map to walk */
    w[3] = 0x3863002Cu;                              /* addi r3,r3,0x2C */
    w[4] = 0x3884FFD4u;                              /* addi r4,r4,-0x2C   n >= 0x34 (F-33) */
    w[5] = 0x38A00001u;                              /* li r5,1 */
    w[6] = ch_ppc_branch(s + 0x18u, body, 1);
    w[7] = 0x2C830000u;                              /* cmpwi cr1,r3,0 */
    w[8] = 0x8061013Cu;                              /* lwz r3,316(r1)     B again */
    w[9] = pef_ppc_bc(s + 0x24u, good, 0x41860000u); /* beq cr1: good */
    w[10] = ch_ppc_branch(s + 0x28u, CORERES_F33_BAD, 0);
    w[11] = ch_ppc_branch(good, CORERES_RESUME, 0);
}

static void put_words(ch_buf *out, const uint32_t *w, size_t n)
{
    size_t k;
    for (k = 0; k < n; k++) {
        uint8_t b[4];
        ch_wr32(b, w[k]);
        ch_buf_put(out, b, 4);
    }
}

/* Build the patched CoreResources data fork in *out (initialised here) from `old`, whose cfrg member 0 is
 * [0, m_len); *grow receives the bytes added to that member. Dies on any other bytes. sha_out NULL skips
 * the result check (never in production). */
static void coreres_map_body_fork(const ch_buf *old, size_t m_len, const char *sha_in, const char *sha_out,
                                  ch_buf *out, uint32_t *grow)
{
    static const struct { uint32_t off, word; } need[] = {
        { CORERES_VALIDATE_STWU, 0x9421FF70u },
        { CORERES_VALIDATE_SAVE, 0x906100A8u },
        { CORERES_VALIDATE_SITE, 0x80610050u },
        { CORERES_VALIDATE_SITE + 4u, 0x2C830000u },
        { CORERES_VALIDATE_RESUME, 0x40860028u },
        { CORERES_F33_STUB, 0x8061013Cu },
        { CORERES_F33_STUB + 4u, 0x80810138u },
        { CORERES_F33_GOOD, 0x4BFE6538u },
        { CORERES_F33_BAD, 0x4BFDCB69u }
    };
    ch_buf extra, grown;
    uint32_t v[CORERES_MAP_VSTUB_WORDS], l[CORERES_MAP_LSTUB_WORDS];
    uint32_t body, vstub, lstub, start;
    size_t code_off, code_len, pad, k;
    char sha[65];

    if (old->len < 40 + 3 * 28 || m_len > old->len)
        ch_die("CoreResources is not the expected fork; refusing the F-36 patch");
    ch_sha256_hex(old->p, old->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("CoreResources is not what coreresources_exact_length leaves; refusing the F-36 patch");
    code_off = ch_rd32(old->p + 40 + 20); /* section-0 container offset */
    code_len = ch_rd32(old->p + 40 + 16);
    if (code_off + code_len > m_len || CORERES_F33_BAD + 4 > code_len)
        ch_die("unexpected CoreResources layout; refusing the F-36 patch");
    for (k = 0; k < sizeof need / sizeof need[0]; k++)
        if (ch_rd32(old->p + code_off + need[k].off) != need[k].word)
            ch_die("unexpected CoreResources bytes at code+0x%x", (unsigned)need[k].off);
    pad = (4u - (code_len & 3u)) & 3u;
    body = (uint32_t)(code_len + pad);
    vstub = body + 4u * CORERES_MAP_WORDS;
    lstub = vstub + 4u * CORERES_MAP_VSTUB_WORDS;
    coreres_map_validate_stub(vstub, body, v);
    coreres_map_lang_stub(lstub, body, l);
    ch_buf_init(&extra);
    ch_buf_zero(&extra, pad);
    put_words(&extra, coreres_map_body_words, CORERES_MAP_WORDS);
    put_words(&extra, v, CORERES_MAP_VSTUB_WORDS);
    put_words(&extra, l, CORERES_MAP_LSTUB_WORDS);
    ch_buf_zero(&extra, (16u - (extra.len & 15u)) & 15u);
    ch_pef_grow_code_section(old->p, m_len, extra.p, extra.len, &grown, &start);
    if (start != code_len)
        ch_die("code growth offset mismatch");
    ch_wr32(grown.p + code_off + CORERES_VALIDATE_SITE, ch_ppc_branch(CORERES_VALIDATE_SITE, vstub, 0));
    ch_wr32(grown.p + code_off + CORERES_F33_GOOD, ch_ppc_branch(CORERES_F33_GOOD, lstub, 0));
    ch_buf_init(out);
    ch_buf_put(out, grown.p, grown.len);
    ch_buf_put(out, old->p + m_len, old->len - m_len);
    *grow = (uint32_t)extra.len;
    ch_buf_free(&grown);
    ch_buf_free(&extra);
    if (sha_out) {
        ch_sha256_hex(out->p, out->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the F-36 CoreResources result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_coreres_map_body_patch(const ch_buf *fork, size_t m_len, const char *sha_in_override,
                                            const char *sha_out_override, ch_buf *out)
{
    uint32_t grow;
    coreres_map_body_fork(fork, m_len, sha_in_override ? sha_in_override : CORERES_MAP_IN_SHA256,
                          sha_out_override ? sha_out_override : CORERES_MAP_OUT_SHA256, out, &grow);
}

const uint32_t *ch_stage4b_test_map_body_words(size_t *n)
{
    *n = CORERES_MAP_WORDS;
    return coreres_map_body_words;
}
#endif

static void apply_coreresources_map_body_check(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                               const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, CORERES_PATH);
    ch_buf old, rsrc, new_fork;
    ch_menus_member *members;
    size_t n_members;
    uint32_t grow;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    n_members = cfrg_members(rsrc.p, rsrc.len, &members);
    if (n_members <= CORERES_MEMBER || members[CORERES_MEMBER].off != 0)
        ch_die("unexpected CoreResources cfrg member 0");
    coreres_map_body_fork(&old, members[CORERES_MEMBER].ln, CORERES_MAP_IN_SHA256, CORERES_MAP_OUT_SHA256,
                          &new_fork, &grow);
    install_member_growth(work, v, ent, "CoreResources", members, n_members, CORERES_MEMBER, 0, grow,
                          &new_fork, &rsrc, ct);
    ch_buf_free(&old);
    free(members);
}

/* ------------------------------------------------------------------ fontobjects_directory_check
 * (F-37, 2026-12-22). D11E4's FTResourceGetDirectory (code+0x7550) accepts a short read (-607) of the
 * 28-byte 'sfnt' header, so a resource shorter than 12 bytes gives a table count from uninitialised stack,
 * and never checks the count against the resource's size. The directory goes into a global cache that every
 * font call validates, so one bad font stops all later ones. DEVIATION from D11E4: code+0x75AC..+0x76CB is
 * rewritten in place (72 words, the same length; the body had redundant reloads): RMCGetResourceSize first
 * (the glue at +0xE550, argument order as its other callers; size in 104(r1)), leave with 0 on any error
 * or size < 12; after the header read leave with 0, before TCNewDirectoryCache, when the version word is 0,
 * the count is over 0x1000 or 12 + 16*count exceeds the size. The rest is D11E4's sequence; "leave with 0"
 * is its own path for a failed read (code+0x76CC, 56(r1) = 0). The window is entered only at its start.
 * Input data fork 7f57b901... (D11E4 + FBB-7 + F-34); same size, no catalog change. */
#define FONTDIR_IN_SHA256 "7f57b901d512d120e3ba126eb18967ca48f04efe776390026bdef2a229e5a37c"
#define FONTDIR_OUT_SHA256 "85f60dd5e414c777ced3f15347e11d43f1df3d1f31e03807649e9d579aea17e2"
#define FONTDIR_WINDOW 0x75ACu
#define FONTDIR_WORDS 72u

static const uint32_t fontdir_old[FONTDIR_WORDS] = {
    0x38A1003Cu, 0x90A1005Cu, 0x38C1005Cu, 0x38E00001u, 0x90E60008u, 0x3900001Cu,
    0x91060004u, 0x81210098u, 0x80690008u, 0x81410098u, 0x808A000Cu, 0x38A00000u,
    0x4800719Du, 0x80410014u, 0x9061006Cu, 0x8081006Cu, 0x2C040000u, 0x41820014u,
    0x80A1006Cu, 0x2C85FDA1u, 0x41860008u, 0x480000CCu, 0x38C1003Cu, 0xA0E60004u,
    0x54E72036u, 0x38E7000Cu, 0x3901005Cu, 0x90E80004u, 0x81210098u, 0x80690000u,
    0x80880004u, 0x4BFFCC55u, 0x60000000u, 0x90610070u, 0x80810070u, 0x28040000u,
    0x40820008u, 0x4800008Cu, 0x80610070u, 0x4BFFDE7Du, 0x60000000u, 0x9061005Cu,
    0x80810098u, 0x80640008u, 0x80A10098u, 0x8085000Cu, 0x38C1005Cu, 0x38A00000u,
    0x4800710Du, 0x80410014u, 0x9061006Cu, 0x8081006Cu, 0x2C040000u, 0x41820028u,
    0x80A1006Cu, 0x2C85FDA1u, 0x4186001Cu, 0x80C10098u, 0x80660000u, 0x80810070u,
    0x4BFFCD1Du, 0x60000000u, 0x48000028u, 0x3861005Cu, 0x80A30004u, 0x38A50018u,
    0x80810098u, 0x80640000u, 0x80810070u, 0x4BFFCF15u, 0x60000000u, 0x90610038u
};
static const uint32_t fontdir_new[FONTDIR_WORDS] = {
    0x81210098u, 0x80690008u, 0x8089000Cu, 0x38A10068u, /* p = 152(r1); r3, r4 = p[2], p[3]; r5 = &size */
    0x48006F95u, 0x80410014u, 0x2C030000u, 0x40820104u, /* bl RMCGetResourceSize; error: leave */
    0x81010068u, 0x2808000Cu, 0x418000F8u,              /* size < 12: leave */
    0x38A1003Cu, 0x90A1005Cu, 0x38E0001Cu, 0x90E10060u, /* iov = { &header, 28, 1 } */
    0x38E00001u, 0x90E10064u,
    0x81210098u, 0x80690008u, 0x8089000Cu, 0x38A00000u, 0x38C1005Cu, /* RMCReadResource */
    0x48007175u, 0x80410014u, 0x2C030000u, 0x4182000Cu, 0x2C03FDA1u, 0x408200B4u, /* 0 or -607 */
    0x80A1003Cu, 0x2C050000u, 0x418200A8u,              /* version 0: leave */
    0xA0E10040u, 0x28071000u, 0x4181009Cu,              /* count > 0x1000: leave */
    0x54E72036u, 0x38E7000Cu, 0x81010068u, 0x7C074040u, 0x41810088u, /* 12 + 16*count > size: leave */
    0x90E10060u, 0x81210098u, 0x80690000u, 0x7CE43B78u, /* iov length = n; r3 = p[0], r4 = n */
    0x4BFFCC25u, 0x90610070u, 0x28030000u, 0x41820068u, /* TCNewDirectoryCache; none: leave */
    0x4BFFDE5Du, 0x9061005Cu,                           /* TCCacheToDirectory: the read buffer */
    0x81210098u, 0x80690008u, 0x8089000Cu, 0x38A00000u, 0x38C1005Cu, /* RMCReadResource */
    0x480070F5u, 0x80410014u, 0x2C030000u, 0x41820020u, 0x2C03FDA1u, 0x41820018u,
    0x81210098u, 0x80690000u, 0x80810070u, 0x4BFFCD11u, 0x48000020u, /* TCDisposeDirectoryCache */
    0x81210098u, 0x80690000u, 0x80810070u, 0x80A10060u, 0x38A50018u, /* TCInitDirectoryCache(p[0], c, n+24) */
    0x4BFFCF11u, 0x90610038u
};

/* Patch the FontObjectsBundle data fork in place. sha_out NULL skips the result check (never in
 * production). */
static void fontobj_directory_fork(ch_buf *old, const char *sha_in, const char *sha_out)
{
    static const struct { uint32_t off, word; } need[] = {
        { 0x7550u, 0x7C0802A6u }, { 0x7558u, 0x9421FF80u }, { 0x755Cu, 0x90610098u },
        { 0x76CCu, 0x4BFFCB39u }, /* bl TCReleaseAccess, the leave path */
        { 0x427Cu, 0x7C0802A6u }, { 0x54C4u, 0x7C0802A6u }, { 0x43B8u, 0x7C0802A6u },
        { 0x45D4u, 0x7C0802A6u }, { 0xE550u, 0x8182FE20u }, { 0xE778u, 0x8182FDF8u }
    };
    size_t code_off, code_len, k;
    char sha[65];

    ch_sha256_hex(old->p, old->len, sha);
    if (old->len < 40 + 28 || strcmp(sha, sha_in) != 0)
        ch_die("FontObjectsBundle is not D11E4 + the FBB-7 and F-34 fixes; refusing the F-37 patch");
    code_off = ch_rd32(old->p + 40 + 20);
    code_len = ch_rd32(old->p + 40 + 16);
    if (code_off + code_len > old->len || 0xE778u + 4u > code_len)
        ch_die("unexpected FontObjectsBundle layout; refusing the F-37 patch");
    for (k = 0; k < sizeof need / sizeof need[0]; k++)
        if (ch_rd32(old->p + code_off + need[k].off) != need[k].word)
            ch_die("unexpected FontObjectsBundle bytes at code+0x%x", (unsigned)need[k].off);
    for (k = 0; k < FONTDIR_WORDS; k++)
        if (ch_rd32(old->p + code_off + FONTDIR_WINDOW + 4 * k) != fontdir_old[k])
            ch_die("unexpected FontObjectsBundle bytes at code+0x%x", (unsigned)(FONTDIR_WINDOW + 4 * k));
    for (k = 0; k < FONTDIR_WORDS; k++)
        ch_wr32(old->p + code_off + FONTDIR_WINDOW + 4 * k, fontdir_new[k]);
    if (sha_out) {
        ch_sha256_hex(old->p, old->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the F-37 FontObjectsBundle result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_fontobjects_directory_patch(ch_buf *fork, const char *sha_in_override,
                                                 const char *sha_out_override)
{
    fontobj_directory_fork(fork, sha_in_override ? sha_in_override : FONTDIR_IN_SHA256,
                           sha_out_override ? sha_out_override : FONTDIR_OUT_SHA256);
}
#endif

static void apply_fontobjects_directory_check(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                              const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, FONTOBJ_PATH);
    ch_buf old;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    fontobj_directory_fork(&old, FONTDIR_IN_SHA256, FONTDIR_OUT_SHA256);
    pad_to_physical(&old, ent->d_py_len, "FontObjectsBundle");
    ch_hfs_write_fork(v, work, ent->d_exts, old.p, old.len);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ patches_unimplemented_trap_set
 * (FBB-14). D11E4 ignores _SetToolTrapAddress / _SetTrapAddress on a trap it does not implement, so a
 * program's own trap is never installed and calling it is fatal in Mixed Mode. DEVIATION from D11E4, in
 * NormalizedSetTrapAddress only (same length, no growth): that kind of entry (3) turns the trap's own
 * routine descriptor into a plain 68K record (procInfo 0, ISA 0, the "procDescriptor is an index" flag 0x20
 * cleared) and takes Apple's normal path (code+0x1310), which stores the handler address. The shared entry
 * behind the index is left alone: hundreds of unimplemented traps use it.
 *  code+0x1294  bgt for an unknown kind: to the assert at code+0x134C, not to the reused block
 *  code+0x133C  kind 3 entry (4 words; kind 4 shares it and still asserts): kind 3 branches to the block
 *  code+0x1394  the dead assert block (8 words; nothing else enters code+0x1394..0x13D7), reused;
 *               patches_shared_record_copy uses the rest of it, from code+0x13B4
 * Input data fork b122d874..., the result 4edb27b6... (both 14,724 B). */
#define PATCHSET_IN_SHA256 "b122d8743974f16cd604bd0812dd6402e3945357e7731577219c85fd6bfbff80"
#define PATCHSET_OUT_SHA256 "4edb27b6249df08600fea676f7732749681bd1ed36edc422e8d5b23a8f426ee3"
#define PATCHSET_WORDS 13u

static const struct { uint32_t off, old_w, new_w; } patchset_words[PATCHSET_WORDS] = {
    { 0x1294u, 0x41810100u, 0x418100B8u }, /* bgt 0x134C          unknown kind: assert */
    { 0x133Cu, 0x38600000u, 0x80610044u }, /* lwz r3,68(r1)       the kind */
    { 0x1340u, 0x2C030000u, 0x2C030003u }, /* cmpwi r3,3 */
    { 0x1344u, 0x41820008u, 0x40820008u }, /* bne 0x134C */
    { 0x1348u, 0x48000090u, 0x4800004Cu }, /* b 0x1394 */
    { 0x1394u, 0x38600000u, 0x80810040u }, /* lwz r4,64(r1)       the trap's routine descriptor */
    { 0x1398u, 0x2C030000u, 0x38A00000u }, /* li r5,0 */
    { 0x139Cu, 0x41820008u, 0x90A4000Cu }, /* stw r5,12(r4)       procInfo */
    { 0x13A0u, 0x48000038u, 0x98A40011u }, /* stb r5,17(r4)       ISA */
    { 0x13A4u, 0x388200BCu, 0xA0C40012u }, /* lhz r6,18(r4)       flags */
    { 0x13A8u, 0x30A4089Cu, 0x70C6FFDFu }, /* andi. r6,r6,0xFFDF */
    { 0x13ACu, 0x30E408A4u, 0xB0C40012u }, /* sth r6,18(r4) */
    { 0x13B0u, 0x310408C0u, 0x4BFFFF60u }  /* b 0x1310            Apple's normal path */
};

/* Patch the Patches data fork in place. sha_out NULL skips the result check (never in production). */
static void patches_trap_set_fork(ch_buf *old, const char *sha_in, const char *sha_out)
{
    size_t code_off, code_len, k;
    char sha[65];

    ch_sha256_hex(old->p, old->len, sha);
    if (old->len < 40 + 28 || strcmp(sha, sha_in) != 0)
        ch_die("Patches is not the known input; refusing the FBB-14 patch");
    code_off = ch_rd32(old->p + 40 + 20);
    code_len = ch_rd32(old->p + 40 + 16);
    if (code_off + code_len > old->len || patchset_words[PATCHSET_WORDS - 1].off + 4u > code_len)
        ch_die("unexpected Patches layout; refusing the FBB-14 patch");
    for (k = 0; k < PATCHSET_WORDS; k++)
        if (ch_rd32(old->p + code_off + patchset_words[k].off) != patchset_words[k].old_w)
            ch_die("unexpected Patches bytes at code+0x%x", (unsigned)patchset_words[k].off);
    for (k = 0; k < PATCHSET_WORDS; k++)
        ch_wr32(old->p + code_off + patchset_words[k].off, patchset_words[k].new_w);
    if (sha_out) {
        ch_sha256_hex(old->p, old->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the FBB-14 Patches result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_patches_trap_set_patch(ch_buf *fork, const char *sha_in_override,
                                            const char *sha_out_override)
{
    patches_trap_set_fork(fork, sha_in_override ? sha_in_override : PATCHSET_IN_SHA256,
                          sha_out_override ? sha_out_override : PATCHSET_OUT_SHA256);
}
#endif

static void apply_patches_unimplemented_trap_set(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                 const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, PATCHES_PATH);
    ch_buf old;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    patches_trap_set_fork(&old, PATCHSET_IN_SHA256, PATCHSET_OUT_SHA256);
    pad_to_physical(&old, ent->d_py_len, "Patches");
    ch_hfs_write_fork(v, work, ent->d_exts, old.p, old.len);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ patches_shared_record_copy
 * (FBB-22). NGetTrapAddress of a selector trap makes SetUpTrapAddressPatch patch the transition vector of every
 * record, with blocks from the calling program's pool. That is right for D11E4's records, which name their code
 * by an index resolved to a different vector in every program. A record holding one vector for all programs (the
 * four _OSDispatch records of this repository's 68kExceptionVectors) would keep the patch after that program
 * quits, and the next program would follow it into freed memory. DEVIATION from D11E4: a record whose reserved1
 * byte (record +4; 0 in all of D11E4's, read by nothing) is not 0 takes the path Apple already has for the
 * unimplemented handlers (code+0x7C8): the vector's two words are copied for the program, the vector is not
 * written. Both halves belong together and this table always has both.
 *  code+0x7B4   the redundant reload of r3 (it already holds the vector): r5 = the record index
 *  code+0x7B8   bl DoesVectorPointToUnimplementedHandler: bl code+0x13B4
 *  code+0x13B4  9 words, the rest of the dead assert block that patches_unimplemented_trap_set reused up to
 *               0x13B0: marked record (descriptor in 136(r1)'s TrapSpec) r3 = 1 and return, else on to Apple's
 *               test at code+0x2050 with r3 and LR unchanged
 * Input data fork 4edb27b6... (patches_unimplemented_trap_set's result), the result 6347e186... (14,724 B). */
#define PATCHSHARED_IN_SHA256 PATCHSET_OUT_SHA256
#define PATCHSHARED_OUT_SHA256 "6347e186a3670e06a18a3e1302a645e8cba2a8c9e04cd118bee4829aa8c293c7"
#define PATCHSHARED_WORDS 11u

static const struct { uint32_t off, old_w, new_w; } patchshared_words[PATCHSHARED_WORDS] = {
    { 0x07B4u, 0x80610060u, 0x80A10050u }, /* lwz r5,80(r1)        the record index */
    { 0x07B8u, 0x48001899u, 0x48000BFDu }, /* bl 0x13B4 */
    { 0x13B4u, 0x38603F2Au, 0x80810088u }, /* lwz r4,136(r1)       the TrapSpec */
    { 0x13B8u, 0x3C633F2Au, 0x80840004u }, /* lwz r4,4(r4)         its routine descriptor */
    { 0x13BCu, 0x38802000u, 0x1CA50014u }, /* mulli r5,r5,20 */
    { 0x13C0u, 0x38C00000u, 0x7CA52214u }, /* add r5,r5,r4 */
    { 0x13C4u, 0x39200346u, 0x88A50010u }, /* lbz r5,16(r5)        record[i].reserved1 */
    { 0x13C8u, 0x7CCA3378u, 0x2C050000u }, /* cmpwi r5,0 */
    { 0x13CCu, 0x48000F11u, 0x41820C84u }, /* beq 0x2050           Apple's test, returns to 0x7BC */
    { 0x13D0u, 0x80410014u, 0x38600001u }, /* li r3,1              copy, do not patch */
    { 0x13D4u, 0x48000004u, 0x4E800020u }  /* blr */
};

/* Patch the Patches data fork in place. sha_out NULL skips the result check (never in production). */
static void patches_shared_record_fork(ch_buf *old, const char *sha_in, const char *sha_out)
{
    size_t code_off, code_len, k;
    char sha[65];

    ch_sha256_hex(old->p, old->len, sha);
    if (old->len < 40 + 28 || strcmp(sha, sha_in) != 0)
        ch_die("Patches is not the known input; refusing the FBB-22 patch");
    code_off = ch_rd32(old->p + 40 + 20);
    code_len = ch_rd32(old->p + 40 + 16);
    if (code_off + code_len > old->len || patchshared_words[PATCHSHARED_WORDS - 1].off + 4u > code_len)
        ch_die("unexpected Patches layout; refusing the FBB-22 patch");
    for (k = 0; k < PATCHSHARED_WORDS; k++)
        if (ch_rd32(old->p + code_off + patchshared_words[k].off) != patchshared_words[k].old_w)
            ch_die("unexpected Patches bytes at code+0x%x", (unsigned)patchshared_words[k].off);
    for (k = 0; k < PATCHSHARED_WORDS; k++)
        ch_wr32(old->p + code_off + patchshared_words[k].off, patchshared_words[k].new_w);
    if (sha_out) {
        ch_sha256_hex(old->p, old->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the FBB-22 Patches result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_patches_shared_record_patch(ch_buf *fork, const char *sha_in_override,
                                                 const char *sha_out_override)
{
    patches_shared_record_fork(fork, sha_in_override ? sha_in_override : PATCHSHARED_IN_SHA256,
                               sha_out_override ? sha_out_override : PATCHSHARED_OUT_SHA256);
}
#endif

static void apply_patches_shared_record_copy(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                             const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, PATCHES_PATH);
    ch_buf old;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    patches_shared_record_fork(&old, PATCHSHARED_IN_SHA256, PATCHSHARED_OUT_SHA256);
    pad_to_physical(&old, ent->d_py_len, "Patches");
    ch_hfs_write_fork(v, work, ent->d_exts, old.p, old.len);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ lowmem_hwcfgflags (FBB-14).
 * D11E4's _InitLowMemForSys fills low memory with $FF and never sets HWCfgFlags ($0B22), so it reads $FFFF:
 * every hardware bit set, among them bit 9 (A/UX). A program that tests that bit then makes an A/UX call.
 * DEVIATION from D11E4: the word is set to $EC00, the value measured on System 7.5.5 (PowerPC).
 * In place, five words at code+0xB78..0xB88: the second RegisterAppLowMem(0x398, 4) of the function. The range
 * is already registered by the call at code+0x790..0x7A0 and RegisterAnAddress (code+0x10F8) leaves its table
 * unchanged for a range it already holds. $0B22 is in no registered (per-process) range, so one store serves all.
 * code+0xB8C (lwz r2,20(r1)) stays.
 * Input data fork 963bb019... (as extracted from D11E4; 126,736 B), same length out. */
#define LOWMEM_PATH ":System Libraries:LowMem"
#define HWCFG_IN_SHA256 "963bb0196c4bace4c3d1263bc67b6e91ec873849791c11dfc9ddce1fbb718e9e"
#define HWCFG_OUT_SHA256 "818b292d7a39e1941a9cf0b99397e2e7407fdb9b30f613149f2037bbc264f569"
#define HWCFG_AT 0xB78u
#define HWCFG_WORDS 5u

static const uint32_t hwcfg_old[HWCFG_WORDS] = {
    0x38600398u, 0x5463043Eu, 0x38800004u, 0x5484043Eu, 0x480132FDu /* RegisterAppLowMem(0x398, 4) */
};
static const uint32_t hwcfg_new[HWCFG_WORDS] = {
    0x3860EC00u,                           /* li  r3,-0x1400   ($EC00) */
    0xB0600B22u,                           /* sth r3,0xB22(0)  HWCfgFlags */
    0x60000000u, 0x60000000u, 0x60000000u  /* nop */
};

/* Patch the LowMem data fork in place. sha_out NULL skips the result check (never in production). */
static void lowmem_hwcfg_fork(ch_buf *old, const char *sha_in, const char *sha_out)
{
    size_t code_off, code_len, k;
    char sha[65];

    ch_sha256_hex(old->p, old->len, sha);
    if (old->len < 40 + 28 || strcmp(sha, sha_in) != 0)
        ch_die("LowMem is not the known input; refusing the HWCfgFlags patch");
    code_off = ch_rd32(old->p + 40 + 20);
    code_len = ch_rd32(old->p + 40 + 16);
    if (code_off + code_len > old->len || HWCFG_AT + 4u * HWCFG_WORDS > code_len)
        ch_die("unexpected LowMem layout; refusing the HWCfgFlags patch");
    for (k = 0; k < HWCFG_WORDS; k++)
        if (ch_rd32(old->p + code_off + HWCFG_AT + 4 * k) != hwcfg_old[k])
            ch_die("unexpected LowMem bytes at code+0x%x", (unsigned)(HWCFG_AT + 4 * k));
    for (k = 0; k < HWCFG_WORDS; k++)
        ch_wr32(old->p + code_off + HWCFG_AT + 4 * k, hwcfg_new[k]);
    if (sha_out) {
        ch_sha256_hex(old->p, old->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the HWCfgFlags LowMem result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_lowmem_hwcfg_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    lowmem_hwcfg_fork(fork, sha_in_override ? sha_in_override : HWCFG_IN_SHA256,
                      sha_out_override ? sha_out_override : HWCFG_OUT_SHA256);
}
#endif

static void apply_lowmem_hwcfgflags(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                    const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, LOWMEM_PATH);
    ch_buf old;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    lowmem_hwcfg_fork(&old, HWCFG_IN_SHA256, HWCFG_OUT_SHA256);
    pad_to_physical(&old, ent->d_py_len, "LowMem");
    ch_hfs_write_fork(v, work, ent->d_exts, old.p, old.len);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ appleeventslib_null_target
 * (F-40, 2026-12-21). D11E4's classic AECreateAppleEvent (_eCAECreateAppleEvent, AppleEventsLib code+0x4E78)
 * hands a target descriptor with a NULL dataHandle on to AEDataModel, which cannot convert it (-1704 since
 * the F-32 guard, -108 before it), so a program that creates an Apple event before it knows the address
 * fails. System 7.5.5 accepts such a target whatever its type and keeps the caller's type (measured).
 * The function's redundant reloads leave room: 32 words at code+0x4EE8..+0x4F64 are rewritten in place (no
 * branch enters the window except at its first word). When the converted target has no dataHandle, an
 * empty descriptor of the caller's type is made with AECreateDesc into r1+56, which the function already
 * disposes of; r4 is 0 there from the test. If AECreateDesc fails the handle stays NULL and F-32 returns
 * -1704 as before.
 * Input data fork 53df6ca6... (42,822 B, what aelib_coercion_fix leaves); the exact result is d7018bb1... .
 * Same size. Runs after aelib_coercion_fix. DEVIATION from D11E4. */
#define AENULL_IN_SHA256 "53df6ca667e07512f02d37a553d7d4016b2e4c198a77c31ad5f6dd9d33ee0acc"
#define AENULL_OUT_SHA256 "d7018bb1dbd3999ef78b75932847cce69c3fe17fe1d49fcc7327f55bce090cbd"
#define AENULL_WINDOW 0x4EE8u
#define AENULL_WINDOW_WORDS 32u

/* Patch the AppleEventsLib data fork *fork in place; dies on any other bytes. sha_out NULL skips the result
 * check (never in production). */
static void aelib_null_target_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    static const uint32_t window_old[AENULL_WINDOW_WORDS] = {
        0x60000000u, 0x80610070u, 0x38810038u, 0x4BFFCBA9u, 0x60000000u, 0x90610040u, 0x80810040u, 0x2C040000u,
        0x41820010u, 0x80610040u, 0x7C630734u, 0x48000074u, 0x80610068u, 0x8081006Cu, 0x38A10038u, 0xA8C10076u,
        0x80E10078u, 0x39010044u, 0x480023B5u, 0x80410014u, 0x90610040u, 0x80810040u, 0x2C040000u, 0x40820030u,
        0x38610044u, 0x8081007Cu, 0x4BFFDD15u, 0x60000000u, 0x90610040u, 0x80810040u, 0x2C040000u, 0x41820010u
    };
    static const uint32_t window_new[AENULL_WINDOW_WORDS] = {
        0x80610070u, /* lwz r3,112(r1) */
        0x38810038u, /* addi r4,r1,56 */
        0x4BFFCBADu, /* bl +0x1A9C  CAEConvertClassicToDesc */
        0x90610040u, /* stw r3,64(r1) */
        0x2C030000u, /* cmpwi r3,0 */
        0x40820084u, /* bne +0x4F80 */
        0x8081003Cu, /* lwz r4,60(r1)     the target's dataHandle */
        0x28040000u, /* cmplwi r4,0 */
        0x4082001Cu, /* bne +0x4F24 */
        0x80610038u, /* lwz r3,56(r1)     the caller's type */
        0x60000000u, /* nop */
        0x38A00000u, /* li r5,0 */
        0x38C10038u, /* addi r6,r1,56 */
        0x48002339u, /* bl +0x7254  AECreateDesc glue */
        0x80410014u, /* lwz r2,20(r1) */
        0x80610068u, /* +0x4F24: lwz r3,104(r1) */
        0x8081006Cu, /* lwz r4,108(r1) */
        0x38A10038u, /* addi r5,r1,56 */
        0xA8C10076u, /* lha r6,118(r1) */
        0x80E10078u, /* lwz r7,120(r1) */
        0x39010044u, /* addi r8,r1,68 */
        0x480023A9u, /* bl +0x72E4  AECreateAppleEvent glue */
        0x80410014u, /* lwz r2,20(r1) */
        0x90610040u, /* stw r3,64(r1) */
        0x2C030000u, /* cmpwi r3,0 */
        0x40820028u, /* bne +0x4F74 */
        0x38610044u, /* addi r3,r1,68 */
        0x8081007Cu, /* lwz r4,124(r1) */
        0x4BFFDD0Du, /* bl +0x2C64  CAEMakeClassicForDesc */
        0x90610040u, /* stw r3,64(r1) */
        0x2C030000u, /* cmpwi r3,0 */
        0x41820010u  /* beq +0x4F74 */
    };
    char sha[65];
    size_t code_off, k;
    uint8_t *code;

    if (fork->len < 44)
        ch_die("AppleEventsLib is not the expected fork; refusing the F-40 patch");
    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("AppleEventsLib is not what aelib_coercion_fix leaves; refusing the F-40 patch");
    code_off = ch_rd32(fork->p + 40 + 20); /* section-0 container offset */
    if (code_off + AENULL_WINDOW + 4 * AENULL_WINDOW_WORDS > fork->len)
        ch_die("unexpected AppleEventsLib layout; refusing the F-40 patch");
    code = fork->p + code_off;
    for (k = 0; k < AENULL_WINDOW_WORDS; k++)
        if (ch_rd32(code + AENULL_WINDOW + 4 * k) != window_old[k])
            ch_die("unexpected AppleEventsLib bytes at code+0x%x", (unsigned)(AENULL_WINDOW + 4 * k));
    for (k = 0; k < AENULL_WINDOW_WORDS; k++)
        ch_wr32(code + AENULL_WINDOW + 4 * k, window_new[k]);
    if (sha_out) {
        ch_sha256_hex(fork->p, fork->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the F-40 AppleEventsLib result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_aelib_null_target_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    aelib_null_target_fork(fork, sha_in_override ? sha_in_override : AENULL_IN_SHA256,
                           sha_out_override ? sha_out_override : AENULL_OUT_SHA256);
}
#endif

static void apply_appleeventslib_null_target(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                             const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, AELIB_PATH);
    ch_buf old;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    aelib_null_target_fork(&old, AENULL_IN_SHA256, AENULL_OUT_SHA256);
    pad_to_physical(&old, ent->d_py_len, "AppleEventsLib");
    ch_hfs_write_fork(v, work, ent->d_exts, old.p, old.len);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ appleeventslib_handler_result_sign (FBB-21).
 * programs' 68K Apple event handlers: keep the sign of the 16-bit result.
 * What D11E4 does: CallUniversalProc is told that a handler returns two bytes (an OSErr), and AppleEventsLib
 * stores the whole register and later reloads it as a long, so a negative error comes out as a large positive
 * number (errAEEventNotHandled, -1708, as 63828) and is not taken for the error it is.
 * DEVIATION from D11E4: the two places that hand such a result back reload its low half word sign-extended:
 * CAECallAppleEventHandler (code+0x1538) and CAEStubCoercionHandler (code+0x5B18). The other values that reach
 * the second word are OSErr results of this library's own calls and of the Apple event data manager, so the
 * sign extension does not change them. No other word of the fork changes and the length stays.
 * Input data fork d7018bb1... (what appleeventslib_null_target leaves). */
#define AESIGN_IN_SHA256 AENULL_OUT_SHA256
#define AESIGN_OUT_SHA256 "1a017ddad5bcb1e625ddbf6e3fdca3653bb47e48a2c6fb2b1ea023b807c473b1"
#define AESIGN_WORDS 2u

static const uint32_t aesign_at[AESIGN_WORDS] = { 0x1538u, 0x5B18u };
static const uint32_t aesign_old[AESIGN_WORDS] = {
    0x8061004Cu, /* lwz r3,76(r1) */
    0x80610048u  /* lwz r3,72(r1) */
};
static const uint32_t aesign_new[AESIGN_WORDS] = {
    0xA861004Eu, /* lha r3,78(r1) */
    0xA861004Au  /* lha r3,74(r1) */
};

/* Patch the AppleEventsLib data fork in place. sha_out NULL skips the result check (never in production). */
static void aelib_result_sign_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    char sha[65];
    size_t code_off, k;

    if (fork->len < 40 + 28)
        ch_die("AppleEventsLib is not the expected fork; refusing the FBB-21 patch");
    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("AppleEventsLib is not what appleeventslib_null_target leaves; refusing the FBB-21 patch");
    code_off = ch_rd32(fork->p + 40 + 20); /* section-0 container offset */
    if (code_off + aesign_at[AESIGN_WORDS - 1] + 4 > fork->len)
        ch_die("unexpected AppleEventsLib layout; refusing the FBB-21 patch");
    for (k = 0; k < AESIGN_WORDS; k++)
        if (ch_rd32(fork->p + code_off + aesign_at[k]) != aesign_old[k])
            ch_die("unexpected AppleEventsLib bytes at code+0x%x", (unsigned)aesign_at[k]);
    for (k = 0; k < AESIGN_WORDS; k++)
        ch_wr32(fork->p + code_off + aesign_at[k], aesign_new[k]);
    if (sha_out) {
        ch_sha256_hex(fork->p, fork->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the FBB-21 AppleEventsLib result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_aelib_result_sign_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    aelib_result_sign_fork(fork, sha_in_override ? sha_in_override : AESIGN_IN_SHA256,
                           sha_out_override ? sha_out_override : AESIGN_OUT_SHA256);
}
#endif

static void apply_appleeventslib_handler_result_sign(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                     const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, AELIB_PATH);
    ch_buf old;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    aelib_result_sign_fork(&old, AESIGN_IN_SHA256, AESIGN_OUT_SHA256);
    pad_to_physical(&old, ent->d_py_len, "AppleEventsLib");
    ch_hfs_write_fork(v, work, ent->d_exts, old.p, old.len);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ emulator_ostrap_spelling_retry
 * (FBB-23).
 * What D11E4 does: GetTrapAddress and SetTrapAddress reach the Emulator library's Mixed Mode record search with
 * the caller's trap word as the selector. The library lists only some spellings of the two traps; for any other
 * the search fails and raises Mixed Mode error 28, which is fatal. System 7.5.5 accepts those spellings.
 * DEVIATION from D11E4: before raising that error for an OS call (selectorInfo 0x8B), a routine appended to
 * the code section maps the spelling to the listed one that 7.5.5 treats the same and searches once more:
 * bit 8 is dropped; an unlisted set goes to the OS table; $A546-style gets choose the table by bit 11 of the
 * number in 68K D0. A spelling that is still unknown ends in the same error as before. Only the branch at
 * code+0x116C and the appended routine differ; section 0 grows from 0x13E0 to 0x1450 bytes and the data
 * section moves up with it (the fork grows by 0x70 bytes inside its allocation).
 * Input data fork 6e0541ab... (as extracted from D11E4; 5,872 bytes). On the beige G3 the F-20 pre-patch has
 * already changed one byte of this fork (code+0x16F, Init68KEmulator), so that build has its own pair of hashes. */
#define EMULATOR_PATH ":System Libraries:68kEnvironment:Emulator"
#define SPELL_IN_SHA256 "6e0541ab34b5c5116715eda6d9073c1a51087a9535441be8cbc044d84b466d0c"
#define SPELL_OUT_SHA256 "5b6b968497ec05bd0e406b1977776814eb045caef491a9bd6501061a719bcbac"
#define SPELL_G3_IN_SHA256 "d1b73308982ae8145e9d74a9251a3f2a7085e39380461d4e33f31c71a16da34e"
#define SPELL_G3_OUT_SHA256 "3464f97c5496848f1b339d4c058b3d07ba3142b0cdaefbc566b1a7779afa67cd"
#define SPELL_IN_LEN 5872u
#define SPELL_CODE_OFF 0x2D0u   /* section 0 in the file */
#define SPELL_CODE_LEN 0x13E0u  /* before; the routine is appended here */
#define SPELL_GROW 0x70u
#define SPELL_DATA_OFF 0x16B0u  /* section 1 in the file, before */
#define SPELL_SITE 0x116Cu      /* b +0xF68 (the fatal error) */
#define SPELL_BRANCH 0x48000274u /* b +0x13E0 */

/* code offsets and the words the routine relies on: how r5/r7/r8 are set up, where it returns to (+0xE4C),
 * the error path it falls back to (+0xF68), the record layout, and the default-record path before the site */
static const struct {
    uint32_t at, word;
} spell_context[] = {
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

/* the appended routine, 26 instructions; the rest of the 0x70 bytes is zero */
static const uint32_t spell_routine[] = {
    0x88870007u, 0x2A04008Bu, 0x4092FB80u, 0x70C4F6FEu, 0x68DB0100u, 0x2A04A446u,
    0x40920020u, 0x70C40001u, 0x3B60A247u, 0x40820014u, 0x3B60A746u, 0x55040529u,
    0x40820008u, 0x3B60A346u, 0xA0670008u, 0x38630001u, 0x7C6903A6u, 0x38A70006u,
    0x84850014u, 0x7E04D800u, 0x4012FFF8u, 0x38A5FFF0u, 0x4092FB30u, 0x88850005u,
    0x2A840001u, 0x4BFFFA08u
};

/* Rewrite the Emulator data fork (the buffer grows). sha_out NULL skips the result check (never in
 * production). */
static void emulator_spelling_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    ch_buf out;
    char sha[65];
    size_t k;
    uint8_t *s0, *s1;

    if (fork->len != SPELL_IN_LEN)
        ch_die("Emulator is not the expected fork; refusing the trap-spelling patch");
    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("Emulator is not the known input; refusing the trap-spelling patch");
    s0 = fork->p + 40; /* section headers: +8 total, +12 unpacked, +16 container length, +20 offset */
    s1 = fork->p + 68;
    if (ch_rd32(s0 + 8) != SPELL_CODE_LEN || ch_rd32(s0 + 12) != SPELL_CODE_LEN ||
        ch_rd32(s0 + 16) != SPELL_CODE_LEN || ch_rd32(s0 + 20) != SPELL_CODE_OFF ||
        ch_rd32(s1 + 20) != SPELL_DATA_OFF)
        ch_die("unexpected Emulator layout; refusing the trap-spelling patch");
    for (k = 0; k < sizeof spell_context / sizeof spell_context[0]; k++)
        if (ch_rd32(fork->p + SPELL_CODE_OFF + spell_context[k].at) != spell_context[k].word)
            ch_die("unexpected Emulator bytes at code+0x%x", (unsigned)spell_context[k].at);

    ch_buf_init(&out);
    ch_buf_put(&out, fork->p, SPELL_DATA_OFF);
    ch_buf_zero(&out, SPELL_GROW);
    ch_buf_put(&out, fork->p + SPELL_DATA_OFF, fork->len - SPELL_DATA_OFF);
    for (k = 0; k < sizeof spell_routine / sizeof spell_routine[0]; k++)
        ch_wr32(out.p + SPELL_DATA_OFF + 4 * k, spell_routine[k]);
    ch_wr32(out.p + SPELL_CODE_OFF + SPELL_SITE, SPELL_BRANCH);
    ch_wr32(out.p + 40 + 8, SPELL_CODE_LEN + SPELL_GROW);
    ch_wr32(out.p + 40 + 12, SPELL_CODE_LEN + SPELL_GROW);
    ch_wr32(out.p + 40 + 16, SPELL_CODE_LEN + SPELL_GROW);
    ch_wr32(out.p + 68 + 20, SPELL_DATA_OFF + SPELL_GROW);
    ch_buf_free(fork);
    *fork = out;
    if (sha_out) {
        ch_sha256_hex(fork->p, fork->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the trap-spelling Emulator result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_emulator_spelling_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    emulator_spelling_fork(fork, sha_in_override ? sha_in_override : SPELL_IN_SHA256,
                           sha_out_override ? sha_out_override : SPELL_OUT_SHA256);
}
#endif

static void apply_emulator_ostrap_spelling_retry(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                 const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, EMULATOR_PATH);
    ch_buf old;

    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    emulator_spelling_fork(&old, in->gossamer ? SPELL_G3_IN_SHA256 : SPELL_IN_SHA256,
                           in->gossamer ? SPELL_G3_OUT_SHA256 : SPELL_OUT_SHA256);
    install_d_fork(work, v, ent, "Emulator", &old, ct); /* size guard, new logical length in the catalog */
    ch_buf_free(&old);
}

/* op system_menus_add (B4 HyperCard difference C, owner 2026-12-20: "add them, test first").
 * Copland's System file has no MENU resources; 7.5.5's has the standard Apple, File and Edit menus,
 * IDs -16473, -16472, -16471. HyperCard asks for -16471 at start-up (one Menus.c:481 assert per
 * launch) and, when it opens a dialog of kind 5, swaps that Edit menu in so Cut/Copy/Paste work in the
 * dialog's text fields. The three records are written here from the classic MENU layout (menu ID,
 * width, height, a zero MDEF word pair, the enable-flag long, the title, then per item the text, an
 * icon byte, a command-key byte, a mark byte and a style byte, ended by a zero byte); the menu-ID
 * field is the positive number. They carry only the standard menu words, no bytes of any Apple file.
 * The data section gains 160 B (4-byte length prefixes included) and the map 44 B (one type entry,
 * three references); the fork's logical length does not change, the growth is taken from the zero
 * slack after the map, and the op refuses when it does not fit.
 * DEVIATION from D11E4: three more resources in System. */
#define SYSTEM_PATH ":Mac OS Folder:System"
#define SYSTEM_SHA256 "7d439b5a904dc07ceb821275567440ae7b3742febac640254f3e92bb389dc8a3"
#define SYSMENU_APPLE_ID (-16473)
#define SYSMENU_COUNT 3u

typedef struct {
    const char *text; /* Mac Roman bytes, no NUL inside */
    uint8_t cmd;      /* command-key character, 0 = none */
} sysmenu_item;

static void sysmenu_record(ch_buf *b, int id, uint32_t enable_flags, const char *title,
                           const sysmenu_item *items, size_t n_items)
{
    size_t i;
    ch_buf_u16(b, (uint16_t)(-id)); /* the menu-ID field holds the positive number */
    ch_buf_u16(b, 0);               /* menu width: computed when the menu is built */
    ch_buf_u16(b, 0);               /* menu height: ditto */
    ch_buf_u32(b, 0);               /* MDEF 0 + the unused word */
    ch_buf_u32(b, enable_flags);
    ch_buf_u8(b, (uint8_t)strlen(title));
    ch_buf_put(b, title, strlen(title));
    for (i = 0; i < n_items; i++) {
        ch_buf_u8(b, (uint8_t)strlen(items[i].text));
        ch_buf_put(b, items[i].text, strlen(items[i].text));
        ch_buf_u8(b, 0);            /* icon */
        ch_buf_u8(b, items[i].cmd); /* command key */
        ch_buf_u8(b, 0);            /* mark */
        ch_buf_u8(b, 0);            /* style */
    }
    ch_buf_u8(b, 0); /* end of items */
}

/* The three records in ID order (-16473, -16472, -16471); rec[k] receives record k. */
static void sysmenu_records(ch_buf rec[SYSMENU_COUNT])
{
    static const sysmenu_item apple[] = { { "About ^0\xC9", 0 }, { "-", 0 } };
    static const sysmenu_item file[] = { { "Close", 'W' }, { "Quit", 'Q' } };
    static const sysmenu_item edit[] = { { "Undo", 'Z' }, { "-", 0 },  { "Cut", 'X' },
                                         { "Copy", 'C' }, { "Paste", 'V' }, { "Clear", 0 } };
    unsigned k;
    for (k = 0; k < SYSMENU_COUNT; k++)
        ch_buf_init(&rec[k]);
    sysmenu_record(&rec[0], -16473, 0xFFFFFFFBu, "\x14", apple, 2);
    sysmenu_record(&rec[1], -16472, 0xFFFFFFFFu, "File", file, 2);
    sysmenu_record(&rec[2], -16471, 0x0000007Bu, "Edit", edit, 6);
}

/* The transform on one System resource fork: rsrc (rlen = the fork's logical length, which the
 * output keeps) -> *out. Dies on a wrong hash, an unexpected layout, a MENU type already present or
 * growth beyond the slack. */
static void system_menus_fork(const uint8_t *rsrc, size_t rlen, const char *expect_sha256, ch_buf *out)
{
    ch_buf rec[SYSMENU_COUNT], nm, data_new;
    rsrc_fork f;
    uint32_t doff, moff, dlen, mlen, tlist_off, nlo, ntypes, max_end, type_end, i, add_data = 0,
             add_map = 8u + 12u * SYSMENU_COUNT;
    size_t k, new_len;
    char sha[65];
    uint8_t header[16];

    ch_sha256_hex(rsrc, rlen, sha);
    if (strcmp(sha, expect_sha256) != 0)
        ch_die("System is not the known D11E4 original; refusing the system_menus_add patch");
    rsrc_parse(rsrc, rlen, &f); /* bounds-checks the header, the type list and every reference */
    doff = f.doff;
    dlen = f.dlen;
    mlen = f.mlen;
    moff = f.moff;
    tlist_off = ch_rd16(f.map_sec + 24);
    nlo = ch_rd16(f.map_sec + 26);
    ntypes = (uint32_t)ch_rd16(f.map_sec + tlist_off) + 1;
    if (moff != doff + dlen || mlen < 28)
        ch_die("unexpected System resource fork layout (the map does not follow the data)");
    max_end = type_end = tlist_off + 2 + 8 * ntypes;
    for (i = 0; i < ntypes; i++) {
        uint32_t to = tlist_off + 2 + 8 * i, cnt = (uint32_t)ch_rd16(f.map_sec + to + 4) + 1,
                 end = tlist_off + ch_rd16(f.map_sec + to + 6) + 12 * cnt;
        if (memcmp(f.map_sec + to, "MENU", 4) == 0)
            ch_die("System already has MENU resources; refusing the system_menus_add patch");
        if (ch_rd16(f.map_sec + to + 6) + tlist_off < type_end)
            ch_die("unexpected System resource fork layout (a reference list inside the type list)");
        if (end > max_end)
            max_end = end;
    }
    if (nlo < max_end || nlo > mlen)
        ch_die("unexpected System resource fork layout (the name list overlaps the references)");
    if (ntypes >= 0xFFFFu)
        ch_die("System resource fork has too many types");

    sysmenu_records(rec);
    ch_buf_init(&data_new);
    for (k = 0; k < SYSMENU_COUNT; k++) {
        ch_buf_u32(&data_new, (uint32_t)rec[k].len);
        ch_buf_put(&data_new, rec[k].p, rec[k].len);
    }
    add_data = (uint32_t)data_new.len;
    new_len = (size_t)doff + dlen + add_data + mlen + add_map;
    if (new_len > rlen)
        ch_die("system_menus_add needs %lu more bytes than the System fork's logical length",
               (unsigned long)(new_len - rlen));
    for (k = (size_t)moff + mlen; k < rlen; k++)
        if (rsrc[k] != 0)
            ch_die("unexpected System resource fork layout (data after the map)");
    if ((uint64_t)dlen + add_data >= 0x01000000u)
        ch_die("System resource data section too large for 24-bit offsets");

    /* the new map */
    ch_buf_init(&nm);
    ch_buf_put(&nm, f.map_sec, tlist_off);
    ch_buf_u16(&nm, (uint16_t)ntypes); /* count - 1 of the type list: one more type */
    for (i = 0; i < ntypes; i++) {
        uint32_t to = tlist_off + 2 + 8 * i;
        ch_buf_put(&nm, f.map_sec + to, 6);
        ch_buf_u16(&nm, (uint16_t)(ch_rd16(f.map_sec + to + 6) + 8));
    }
    ch_buf_put(&nm, "MENU", 4);
    ch_buf_u16(&nm, SYSMENU_COUNT - 1);
    ch_buf_u16(&nm, (uint16_t)(max_end - tlist_off + 8));
    ch_buf_put(&nm, f.map_sec + type_end, max_end - type_end);
    {
        uint32_t off = dlen;
        for (k = 0; k < SYSMENU_COUNT; k++) {
            ch_buf_u16(&nm, (uint16_t)(SYSMENU_APPLE_ID + (int)k));
            ch_buf_u16(&nm, 0xFFFFu); /* no name */
            ch_buf_u32(&nm, off);     /* attribute byte 0 + 24-bit offset */
            ch_buf_zero(&nm, 4);      /* handle slot */
            off += 4 + (uint32_t)rec[k].len;
        }
    }
    ch_buf_put(&nm, f.map_sec + max_end, mlen - max_end);
    ch_wr16(nm.p + 26, (uint16_t)(nlo + add_map));
    ch_wr32(header + 0, doff);
    ch_wr32(header + 4, doff + dlen + add_data);
    ch_wr32(header + 8, dlen + add_data);
    ch_wr32(header + 12, mlen + add_map);
    memcpy(nm.p, header, 16); /* the map starts with a copy of the fork header */

    ch_buf_init(out);
    ch_buf_put(out, header, 16);
    ch_buf_put(out, rsrc + 16, (size_t)doff + dlen - 16);
    ch_buf_put(out, data_new.p, data_new.len);
    ch_buf_put(out, nm.p, nm.len);
    ch_buf_zero(out, rlen - out->len);
    for (k = 0; k < SYSMENU_COUNT; k++)
        ch_buf_free(&rec[k]);
    ch_buf_free(&data_new);
    ch_buf_free(&nm);
    rsrc_free(&f);
}

#ifdef GOLDENPATCH_RSRC_TEST
/* system_menus_add hook: the transform on a synthetic fork (sha_override as the F-32 hook). */
void ch_stage4b_test_system_menus(const uint8_t *rsrc, size_t rlen, const char *sha_override,
                                  ch_buf *out)
{
    system_menus_fork(rsrc, rlen, sha_override ? sha_override : SYSTEM_SHA256, out);
}
#endif

static void apply_system_menus_add(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                   const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, SYSTEM_PATH);
    ch_buf rsrc, out;

    (void)in;
    (void)ct; /* the fork's logical length does not change: no catalog edit */
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    system_menus_fork(rsrc.p, rsrc.len, SYSTEM_SHA256, &out);
    ch_hfs_write_fork(v, work, ent->r_exts, out.p, out.len);
    ch_buf_free(&out);
    ch_buf_free(&rsrc);
}

/* op 44 kernelcore_evnt_max (F-29, owner 2026-12-07): the 'EVNT' ID category maximum rises from
 * 32,767 (li r4,32767) to 131,072 (lis r4,2), so the File Manager cache's buffer locks fit above
 * 512 MB. */
static const uint8_t kernelcore_old[4] = { 0x38, 0x80, 0x7f, 0xff };
static const uint8_t kernelcore_new[4] = { 0x3c, 0x80, 0x00, 0x02 };

static void apply_kernelcore_evnt_max(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                      const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    static const ch_site_patch ps[1] = { { 0xB594u, kernelcore_old, kernelcore_new, 4 } };
    (void)in;
    (void)ct;
    install_site_patches(work, v, files, n_files, ":System Libraries:KernelCore",
                         "8181a09947a4855cdd8254f39d35e576ada3b3d36e03d2222c48fca14ab80f9d",
                         "KernelCore is not the known D11E4 original; refusing the patch",
                         "unexpected KernelCore bytes at code+0x%x", ps, 1);
}

/* op kernelcore_msg_timer_cancel (failure F-71; owner repair of the dead-timer
 * defect): when a kernel process is deleted while one of its tasks is blocked in ReceiveMessageSync or
 * SendMessageSync WITH a finite time limit, TerminationHandlerForMsgReceiveQueue (code+0x57564) and
 * TerminationHandlerForMsgSendQueue (code+0x571E4) never cancel the task's sync timer, so the timer element
 * stays queued after the task block is freed and reused. TerminateQueueBlocked (code+0xFDD8) is the
 * reference: `H = 68(r1); if (H[12]) CancelSyncTimer(56(r1), 60(r1))`. Three same-size sites, all or none:
 *   code+0x4A14  28 zero bytes of padding (0x4A00..0x4A33 lies between two exception-vector handlers; only
 *                0x4A14..0x4A2F is used) become the stub
 *                  lwz r5,68(r1); lbz r6,12(r5); cmpwi r6,0; beqlr; lwz r3,56(r1); lbz r4,60(r1);
 *                  b CancelSyncTimer (code+0xE318)
 *   code+0x57644 and code+0x572E0 (where each handler has won the atomic termination bit): `li r3,1;
 *                clrlwi r3,r3,24` becomes `bl stub; li r3,1` (LR is dead there, r2 was just restored).
 * Runs after kernelcore_evnt_max: the input is D11E4 + that op. Same size, no catalog edit.
 * DEVIATION from D11E4. */
#define KC_TIMER_IN_SHA256 "c254b84dc28ff712db4a90c0d926416f28c3cb0877a8b7897b799fce5694b6a0"  /* D11E4 + kernelcore_evnt_max */
#define KC_TIMER_OUT_SHA256 "59ceddafb8debdfba34859f94eee524013e1d7be024066ab921667aa9ac29e19" /* the exact result */

static const uint8_t kc_timer_stub_old[28] = { 0 };
static const uint8_t kc_timer_stub_new[28] = {
    0x80, 0xA1, 0x00, 0x44, 0x88, 0xC5, 0x00, 0x0C, 0x2C, 0x06, 0x00, 0x00, 0x4D, 0x82, 0x00, 0x20,
    0x80, 0x61, 0x00, 0x38, 0x88, 0x81, 0x00, 0x3C, 0x48, 0x00, 0x98, 0xEC
};
static const uint8_t kc_timer_recv_old[8] = { 0x38, 0x60, 0x00, 0x01, 0x54, 0x63, 0x06, 0x3E };
static const uint8_t kc_timer_recv_new[8] = { 0x4B, 0xFA, 0xD3, 0xD1, 0x38, 0x60, 0x00, 0x01 };
static const uint8_t kc_timer_send_new[8] = { 0x4B, 0xFA, 0xD7, 0x35, 0x38, 0x60, 0x00, 0x01 };

/* Patch the KernelCore data fork *fork in place; dies on any other bytes. The result hash is checked
 * unless sha_out is NULL (never in production). */
static void kernelcore_timer_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    static const ch_site_patch ps[3] = {
        { 0x4A14u, kc_timer_stub_old, kc_timer_stub_new, 28 },
        { 0x57644u, kc_timer_recv_old, kc_timer_recv_new, 8 },
        { 0x572E0u, kc_timer_recv_old, kc_timer_send_new, 8 }
    };
    static const char *const sha_msg =
        "KernelCore is not D11E4 + kernelcore_evnt_max; refusing the message timer patch";
    char sha[65];

    if (fork->len < 44)
        ch_die("%s", sha_msg);
    patch_sites_in_fork(fork, sha_in, sha_msg, "unexpected KernelCore bytes at code+0x%x", ps, 3);
    if (sha_out) {
        ch_sha256_hex(fork->p, fork->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the KernelCore message timer result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_kcore_timer(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    kernelcore_timer_fork(fork, sha_in_override ? sha_in_override : KC_TIMER_IN_SHA256,
                          sha_out_override ? sha_out_override : KC_TIMER_OUT_SHA256);
}
#endif

static void apply_kernelcore_msg_timer_cancel(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                              const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, ":System Libraries:KernelCore");
    ch_buf old;

    (void)in;
    (void)ct; /* same size: no catalog edit */
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    kernelcore_timer_fork(&old, KC_TIMER_IN_SHA256, KC_TIMER_OUT_SHA256);
    pad_to_physical(&old, ent->d_py_len, ":System Libraries:KernelCore");
    ch_hfs_write_fork(v, work, ent->d_exts, old.p, old.len);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ early_pool_for_ceiling
 * (F-28, owner Option 1 + per-machine sizing, 2026-12-07; frozen install_early_pool_for_ceiling /
 * set_early_pool_layout / early_pool_layout / _mag_exports). The kernel-resident early pool's
 * static buffers in MemAllocatorGlobals grow to the tested size for the machine's RAM ceiling
 * (section size + export offsets), and MemAllocators _eMemAllocatorsInitializeEarly passes the
 * matching sizes. The resident-pool buffers keep their size. goldenpatch.c accepts only the machine
 * default ceiling (pm7500 1024, gossamer 768), so the frozen `ceiling > 256` branch always runs. */

#define MAG_PATH ":System Libraries:MemAllocatorGlobals"
#define MA_PATH ":System Libraries:MemAllocators"
#define EP_MB 0x100000u

static const char *const mag_exports[5] = {
    "ggDefaultGlobalSysAllocator", "ggKernelResidentBigBlockSpace", "ggKernelResidentPageSpace",
    "ggResidentBigBlockSpace", "ggResidentPageSpace"
};
static const uint32_t ma_early_size_sites[2] = { 0x440Cu, 0x442Cu }; /* lis r6,MB*16 / lis r10,MB*16 */
static const uint32_t ma_early_size_ops[2] = { 0x3CC00000u, 0x3D400000u };

/* frozen _mag_exports: pos[k] = file offset of export k's value word, val[k] = its value */
static void mag_export_table(const uint8_t *buf, size_t len, size_t pos[5], uint32_t val[5])
{
    uint32_t loader_off, str_off, eh_off, eh_p, exp_c, i;
    size_t str_base, sym_base;
    unsigned seen = 0, k;

    if (len < 92)
        ch_die("MemAllocatorGlobals is too short");
    loader_off = ch_rd32(buf + 88);
    if ((size_t)loader_off + 56 > len)
        ch_die("MemAllocatorGlobals loader header runs past the end of the fork");
    str_off = ch_rd32(buf + loader_off + 40);
    eh_off = ch_rd32(buf + loader_off + 44);
    eh_p = ch_rd32(buf + loader_off + 48);
    exp_c = ch_rd32(buf + loader_off + 52);
    if (eh_p > 20)
        ch_die("MemAllocatorGlobals export hash table is implausibly large");
    str_base = (size_t)loader_off + str_off;
    sym_base = (size_t)loader_off + eh_off + ((size_t)1 << eh_p) * 4 + (size_t)exp_c * 4;
    for (i = 0; i < exp_c; i++) {
        size_t eo = sym_base + (size_t)i * 10, name;
        uint32_t cls_name, v;
        int key = -1;
        if (eo + 8 > len)
            ch_die("MemAllocatorGlobals export table runs past the end of the fork");
        cls_name = ch_rd32(buf + eo);
        v = ch_rd32(buf + eo + 4);
        name = str_base + (cls_name & 0xFFFFFFu);
        for (k = 0; k < 5 && key < 0; k++) {
            size_t kl = strlen(mag_exports[k]);
            /* frozen: name = buf[name : name + 64]; name.startswith(key) */
            if (kl <= 64 && name + kl <= len && memcmp(buf + name, mag_exports[k], kl) == 0)
                key = (int)k;
        }
        if (key < 0)
            ch_die("unexpected MemAllocatorGlobals export");
        pos[key] = eo + 4;
        val[key] = v;
        seen |= 1u << key;
    }
    if (seen != 0x1Fu)
        ch_die("MemAllocatorGlobals exports are not the expected five");
}

static void apply_early_pool_for_ceiling(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                         const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    /* frozen F28_LAYOUTS: ceiling MB -> (kernel BigBlock MB, kernel page MB) */
    static const struct { long long ceiling; uint32_t krbb, krp; } layouts[4] = {
        { 256, 1, 1 }, { 768, 3, 2 }, { 1024, 4, 3 }, { 1280, 4, 4 }
    };
    const ch_hfs_file *mag_e = ch_hfs_find(files, n_files, MAG_PATH);
    const ch_hfs_file *ma_e = ch_hfs_find(files, n_files, MA_PATH);
    ch_buf mag, ma;
    size_t pos[5];
    uint32_t val[5], offs[5], old_mb[4], sizes[4], code, off;
    long long want;
    unsigned k;
    int li = -1;

    (void)ct;
    if (in->ram_ceiling_mb <= 256)
        ch_die("early_pool_for_ceiling needs a RAM ceiling above 256 MB");
    want = in->ram_ceiling_mb < 1280 ? in->ram_ceiling_mb : 1280;
    for (k = 0; k < 4 && li < 0; k++)
        if (layouts[k].ceiling >= want)
            li = (int)k;
    if (li < 0)
        ch_die("no tested F-28 layout for %lld MB", in->ram_ceiling_mb);
    /* frozen early_pool_layout */
    ch_hfs_read_fork_buf(v, work, mag_e->d_exts, mag_e->d_lg_len, &mag);
    if (mag.len < 52 || memcmp(mag.p, "Joy!peffpwpc", 12) != 0)
        ch_die("MemAllocatorGlobals missing Joy!peffpwpc magic");
    mag_export_table(mag.p, mag.len, pos, val);
    offs[0] = val[1];
    offs[1] = val[2];
    offs[2] = val[3];
    offs[3] = val[4];
    offs[4] = ch_rd32(mag.p + 48);
    if (val[0] != 0 || offs[0] != 8)
        ch_die("MemAllocatorGlobals layout not recognised");
    for (k = 0; k < 4; k++) {
        if (offs[k + 1] <= offs[k] || (offs[k + 1] - offs[k]) % EP_MB)
            ch_die("MemAllocatorGlobals buffer sizes are not whole MB");
        old_mb[k] = (offs[k + 1] - offs[k]) / EP_MB;
    }
    /* frozen set_early_pool_layout */
    sizes[0] = layouts[li].krbb;
    sizes[1] = layouts[li].krp;
    sizes[2] = old_mb[2];
    sizes[3] = old_mb[3];
    ch_hfs_read_fork_buf(v, work, ma_e->d_exts, ma_e->d_lg_len, &ma);
    code = ch_rd32(ma.p + 40 + 20);
    for (k = 0; k < 2; k++) {
        size_t at = (size_t)code + ma_early_size_sites[k];
        if (at + 4 > ma.len || ch_rd32(ma.p + at) != (ma_early_size_ops[k] | (old_mb[k] * 16u)))
            ch_die("MemAllocators code+0x%x = %08x, expected %08x", ma_early_size_sites[k],
                   at + 4 > ma.len ? 0u : ch_rd32(ma.p + at), ma_early_size_ops[k] | (old_mb[k] * 16u));
    }
    off = 8;
    for (k = 0; k < 4; k++) {
        ch_wr32(mag.p + pos[k + 1], off);
        off += sizes[k] * EP_MB;
    }
    ch_wr32(mag.p + 48, off);
    for (k = 0; k < 2; k++)
        ch_wr32(ma.p + code + ma_early_size_sites[k], ma_early_size_ops[k] | (sizes[k] * 16u));
    ch_hfs_write_fork(v, work, mag_e->d_exts, mag.p, mag.len);
    ch_hfs_write_fork(v, work, ma_e->d_exts, ma.p, ma.len);
    ch_buf_free(&mag);
    ch_buf_free(&ma);
}

/* ------------------------------------------------------------------ gestalt_hardware_hook
 * (D12, owner decision 2026-12-03/04; frozen install_gestalt_hardware_hook / gestalt_hardware_hook_pef /
 * _gestalt_orphan_stub). Gestalt's boot-time orphan table hard-codes the machine identity. Gestalt
 * gets a weak import of the project library GestaltHardware (GestaltHardware_OrphanTable), and
 * InstallOrphanSelectors' entry branches to a stub that, when the import is bound, asks the library
 * for a table with values derived from the running hardware. Without the library the import stays
 * nil and Gestalt behaves as before. */

#define GESTALT_PATH ":System Libraries:Gestalt"
#define GESTALT_SHA256 "87abae5fda5b42b6ac3aa2fd71cf9a3debad4d1b8d8973cf43e5b47cc74eff64" /* D11E4 original */
#define GESTALT_TOC 0xC0u
#define GESTALT_INSTALL_ORPHANS 0x1CD8u    /* InstallOrphanSelectors entry (mflr r0) */
#define GESTALT_ORPHAN_TABLE_DISP 0xFFE4u  /* -0x1C: TOC slot holding the orphan table's address */
#define GESTALT_HARDWARE_LIB "GestaltHardware"
#define GESTALT_HARDWARE_SYM "GestaltHardware_OrphanTable"

static void apply_gestalt_hardware_hook(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                        const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, GESTALT_PATH);
    static const uint8_t prologue[16] = {
        0x7c, 0x08, 0x02, 0xa6, 0x90, 0x01, 0x00, 0x08, 0x94, 0x21, 0xff, 0x70, 0x80, 0x62, 0xff, 0xe4
    };
    ch_pef p;
    ch_buf old, code, relaid, imp, words, grown;
    char sha[65];
    uint32_t slot = 0, stub, toc, grow_at, code_off;
    int32_t disp;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, GESTALT_SHA256) != 0)
        ch_die("Gestalt is not the known D11E4 original; refusing the hardware-selector hook");
    ch_pef_open(old.p, old.len, 0, &p);
    ch_pef_section_image(&p, 0, &code); /* frozen code = pef_dump.section_image(old, 0) */
    if ((size_t)GESTALT_INSTALL_ORPHANS + 16 > code.len ||
        memcmp(code.p + GESTALT_INSTALL_ORPHANS, prologue, sizeof prologue) != 0)
        ch_die("unexpected InstallOrphanSelectors prologue");
    toc = ch_pef_fragment_toc(&p);
    ch_pef_close(&p);
    if (toc != GESTALT_TOC)
        ch_die("unexpected Gestalt TOC");
    stub = (uint32_t)code.len;
    ch_buf_free(&code);
    ch_pef_loader_last(old.p, old.len, &relaid);
    ch_buf_free(&old);
    ch_pef_append_import(relaid.p, relaid.len, GESTALT_HARDWARE_LIB, GESTALT_HARDWARE_SYM,
                         CH_PEF_TVECT_SYMBOL, 1, &imp, &slot, NULL);
    ch_buf_free(&relaid);
    disp = (int32_t)(slot - GESTALT_TOC);
    if (disp < -0x8000 || disp >= 0x8000)
        ch_die("import slot out of TOC range");
    /* frozen _gestalt_orphan_stub: 20 words + tail branch, padded to a 16-byte multiple */
    ch_buf_init(&words);
    ch_buf_u32(&words, 0x7C0802A6u); /* mflr r0 */
    ch_buf_u32(&words, 0x90010008u); /* stw r0,8(r1) */
    ch_buf_u32(&words, 0x9421FFC0u); /* stwu r1,-64(r1) */
    ch_buf_u32(&words, 0x81820000u | ((uint32_t)disp & 0xFFFFu)); /* lwz r12,disp(r2) (weak) */
    ch_buf_u32(&words, 0x2C0C0000u); /* cmpwi r12,0 */
    ch_buf_u32(&words, 0x4182002Cu); /* beq done */
    ch_buf_u32(&words, 0x90410014u); /* stw r2,20(r1) */
    ch_buf_u32(&words, 0x80620000u | GESTALT_ORPHAN_TABLE_DISP); /* lwz r3,-0x1C(r2) (D11E4 table) */
    ch_buf_u32(&words, 0x800C0000u); /* lwz r0,0(r12) */
    ch_buf_u32(&words, 0x804C0004u); /* lwz r2,4(r12) */
    ch_buf_u32(&words, 0x7C0903A6u); /* mtctr r0 */
    ch_buf_u32(&words, 0x4E800421u); /* bctrl */
    ch_buf_u32(&words, 0x80410014u); /* lwz r2,20(r1) */
    ch_buf_u32(&words, 0x2C030000u); /* cmpwi r3,0 */
    ch_buf_u32(&words, 0x41820008u); /* beq done */
    ch_buf_u32(&words, 0x90620000u | GESTALT_ORPHAN_TABLE_DISP); /* stw r3,-0x1C(r2) */
    ch_buf_u32(&words, 0x38210040u); /* done: addi r1,r1,64 */
    ch_buf_u32(&words, 0x80010008u); /* lwz r0,8(r1) */
    ch_buf_u32(&words, 0x7C0803A6u); /* mtlr r0 */
    ch_buf_u32(&words, 0x7C0802A6u); /* mflr r0 (the replaced instruction) */
    ch_buf_u32(&words, ch_ppc_branch(stub + (uint32_t)words.len, GESTALT_INSTALL_ORPHANS + 4u, 0));
    while (words.len % 16)
        ch_buf_u32(&words, 0x60000000u); /* keep the code section 16-byte aligned */
    ch_pef_grow_code_section(imp.p, imp.len, words.p, words.len, &grown, &grow_at);
    ch_buf_free(&words);
    ch_buf_free(&imp);
    if (grow_at != stub)
        ch_die("code growth offset mismatch");
    code_off = ch_rd32(grown.p + 40 + 20); /* section-0 container offset */
    ch_wr32(grown.p + code_off + GESTALT_INSTALL_ORPHANS, ch_ppc_branch(GESTALT_INSTALL_ORPHANS, stub, 0));
    install_d_fork(work, v, ent, "Gestalt", &grown, ct);
    ch_buf_free(&grown);
}

/* ------------------------------------------------------------------ block_storage_server
 * (G3, owner decisions 2026-12-06; frozen install_block_storage_server /
 * block_storage_server_replacement). D11E4's BlockStorageServer is replaced by the project's
 * D11E4-matching rebuild (the canonical PEF goldenpatch.c has already checked), written over the
 * old one in its existing allocation (zero-padded) with the catalog's logical data-fork length set.
 * The resource fork is not touched. */

#define BLOCK_STORAGE_SERVER_PATH ":Hardware Support:BlockStorageServer"
#define BLOCK_STORAGE_SERVER_D11E4_SHA256 "2fceaa2201d1f366c66fe924fca52f52f5cf6ce2404e774463919d931dc46248"

static void apply_block_storage_server(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                       const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, BLOCK_STORAGE_SERVER_PATH);
    ch_buf old, new_pef;
    char sha[65];

    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    ch_buf_free(&old);
    if (strcmp(sha, BLOCK_STORAGE_SERVER_D11E4_SHA256) != 0)
        ch_die("BlockStorageServer is not the D11E4 original; refusing to replace it");
    if (ch_read_file(in->bss_pef, &new_pef) != 0)
        ch_die("cannot read %s", in->bss_pef);
    if (new_pef.len < 12 || memcmp(new_pef.p, "Joy!peffpwpc", 12) != 0)
        ch_die("replacement BlockStorageServer is not a PowerPC PEF container");
    if (new_pef.len > ent->d_py_len)
        ch_die("BlockStorageServer rebuild is %lu B, beyond its %u B allocation",
               (unsigned long)new_pef.len, ent->d_py_len);
    install_d_fork(work, v, ent, "BlockStorageServer", &new_pef, ct);
    ch_buf_free(&new_pef);
}

/* ------------------------------------------------------------------ ops 48-50: post-write file adds
 * The frozen tool writes the image and then adds three files to it with hfsutils
 * (_hcopy_macbinary_keep_dates: hmount / hcopy -m / humount, then a timestamp restore).
 * hfs_hcopy.c reproduces that sequence's bytes; these wrappers build the file contents exactly as
 * the frozen add_library_file() / add_keepsake_file() do. */

/* frozen library_cfrg(): the sibling's one-member cfrg 0, re-sized for the new member name */
static void library_cfrg(const uint8_t *tmpl, size_t tmpl_len, const char *lib_name, ch_buf *out)
{
    size_t name_len = strlen(lib_name), size = 42 + 1 + name_len, body_len;
    uint8_t member[42];
    if (tmpl_len < 32 + 43 || ch_rd32(tmpl + 28) != 1)
        ch_die("expected a one-member cfrg resource");
    size += (4 - size % 4) % 4;
    memcpy(member, tmpl + 32, sizeof member);
    ch_wr16(member + 40, (uint16_t)size);
    ch_buf_put(out, tmpl, 32);
    ch_buf_put(out, member, sizeof member);
    ch_buf_u8(out, (uint8_t)name_len);
    ch_buf_put(out, lib_name, name_len);
    body_len = sizeof member + 1 + name_len;
    ch_buf_zero(out, size - body_len);
}

/* frozen _resource_fork_single(): a resource fork holding one resource */
static void resource_fork_single(uint32_t rtype, int16_t rid, const uint8_t *body, size_t body_len, ch_buf *out)
{
    uint8_t hdr[16], map[50];
    uint32_t data_len = (uint32_t)(4 + body_len);
    memset(map, 0, sizeof map);
    ch_wr32(hdr, 256);
    ch_wr32(hdr + 4, 256 + data_len);
    ch_wr32(hdr + 8, data_len);
    ch_wr32(hdr + 12, (uint32_t)sizeof map);
    memcpy(map, hdr, 16);
    ch_wr16(map + 24, 28);              /* type list offset */
    ch_wr16(map + 26, (uint16_t)sizeof map); /* name list offset */
    ch_wr16(map + 28, 0);               /* types - 1 */
    ch_wr32(map + 30, rtype);
    ch_wr16(map + 34, 0);               /* resources - 1 */
    ch_wr16(map + 36, 2 + 8);           /* reference list offset */
    ch_wr16(map + 38, (uint16_t)rid);
    ch_wr16(map + 40, 0xFFFF);          /* no name */
    ch_wr32(map + 42, 0);               /* attributes + data offset 0 */
    ch_buf_put(out, hdr, sizeof hdr);
    ch_buf_zero(out, 240);
    ch_buf_u32(out, (uint32_t)body_len);
    ch_buf_put(out, body, body_len);
    ch_buf_put(out, map, sizeof map);
}

/* frozen add_library_file(): the sibling's last 'cfrg' type entry, its first resource */
static void sibling_cfrg(const uint8_t *r, size_t len, const char *sibling_path,
                         const uint8_t **tmpl, size_t *tmpl_len)
{
    uint32_t doff, moff, tl, i, n;
    const uint8_t *t;
    *tmpl = NULL;
    if (len < 16)
        ch_die("%s: resource fork too short", sibling_path);
    doff = ch_rd32(r);
    moff = ch_rd32(r + 4);
    if ((uint64_t)moff + 28 > len)
        ch_die("%s: resource map runs past the fork", sibling_path);
    tl = ch_rd16(r + moff + 24);
    if ((uint64_t)moff + tl + 2 > len)
        ch_die("%s: resource type list runs past the fork", sibling_path);
    t = r + moff + tl;
    n = (uint32_t)ch_rd16(t) + 1;
    for (i = 0; i < n; i++) {
        uint32_t ro, ao, ln;
        uint64_t at;
        if ((uint64_t)moff + tl + 10 + 8 * i > len)
            ch_die("%s: resource type list runs past the fork", sibling_path);
        if (ch_rd32(t + 2 + 8 * i) != 0x63667267u) /* 'cfrg' */
            continue;
        ro = ch_rd16(t + 2 + 8 * i + 6);
        if ((uint64_t)moff + tl + ro + 8 > len)
            ch_die("%s: cfrg reference runs past the fork", sibling_path);
        ao = ch_rd32(t + ro + 4) & 0xFFFFFFu;
        at = (uint64_t)doff + ao;
        if (at + 4 > len)
            ch_die("%s: cfrg data runs past the fork", sibling_path);
        ln = ch_rd32(r + at);
        if (at + 4 + ln > len)
            ch_die("%s: cfrg data runs past the fork", sibling_path);
        *tmpl = r + at + 4;
        *tmpl_len = ln;
    }
    if (!*tmpl)
        ch_die("%s has no cfrg resource", sibling_path);
}

static void add_library_file(ch_buf *work, ch_hfs *v, const ch_hfs_file *files, size_t n_files,
                             const ch_buf *ct, const char *sibling_path, const char *lib_name,
                             const char *pef_path)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, sibling_path);
    ch_buf rsrc, cfrg, fork, pef;
    const uint8_t *tmpl;
    size_t tmpl_len, rec = (size_t)ent->leaf_node * 512 + ent->data_off;
    ch_hcopy_file f;

    ch_buf_init(&cfrg);
    ch_buf_init(&fork);
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    sibling_cfrg(rsrc.p, rsrc.len, sibling_path, &tmpl, &tmpl_len);
    library_cfrg(tmpl, tmpl_len, lib_name, &cfrg);
    resource_fork_single(0x63667267u /* 'cfrg' */, 0, cfrg.p, cfrg.len, &fork);
    if (ch_read_file(pef_path, &pef) != 0)
        ch_die("cannot read %s", pef_path);
    if (rec + 52 > ct->len)
        ch_die("%s: catalog record runs past the catalog", sibling_path);

    memset(&f, 0, sizeof f);
    f.folder_id = ent->par_id;
    f.name = lib_name;
    f.type = (const uint8_t *)"shlb";
    f.creator = (const uint8_t *)"maxx";
    f.data = pef.p;
    f.data_len = pef.len;
    f.rsrc = fork.p;
    f.rsrc_len = fork.len;
    f.cr_dat = ch_rd32(ct->p + rec + 44); /* filCrDat / filMdDat of the sibling */
    f.md_dat = ch_rd32(ct->p + rec + 48);
    f.label = sibling_path;
    ch_hcopy_add_file(work, v, &f);

    ch_buf_free(&rsrc);
    ch_buf_free(&cfrg);
    ch_buf_free(&fork);
    ch_buf_free(&pef);
}

static void apply_add_vectors_file(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                   const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    add_library_file(work, v, files, n_files, ct, SIXTYEIGHTK_ENV_PATH, BLUE_BOX_VECTORS_LIB,
                     in->vectors_pef);
}

#define GESTALT_HARDWARE_LIB "GestaltHardware"

static void apply_add_gestalt_library(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                      const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    add_library_file(work, v, files, n_files, ct, GESTALT_PATH, GESTALT_HARDWARE_LIB, in->gestalt_pef);
}

/* frozen KEEPSAKE_* (tracked build input, read from the source tree as the frozen REPO_ROOT does;
 * in end-user mode from the given files root, where the end-user patcher keeps its patch files) */
#define KEEPSAKE_REL "/config/pict/keepsake.pict"
#define KEEPSAKE_SHA256 "5f4038661b9dd1746c5a169624eb43070511cbe078a01df0fc999fafa3036b2b"
#define KEEPSAKE_NAME "Bikes In Beaufort"
#define KEEPSAKE_SIBLING ":Mac OS Folder:Preferences:ColorSync\xE2\x84\xA2 Profiles:Default System Profile"
/* the sibling's folders in Mac Roman, for the frozen end-user branch (_ensure_keepsake_folder) */
static const char *const keepsake_folders[3] = { "Mac OS Folder", "Preferences", "ColorSync\xAA Profiles" };

/* Whether a file path ends with suffix (ch_hfs_find without its die on zero matches). */
static int has_file(const ch_hfs_file *files, size_t n, const char *suffix)
{
    size_t i, sl = strlen(suffix);
    for (i = 0; i < n; i++) {
        size_t pl = strlen(files[i].path);
        if (pl >= sl && strcmp(files[i].path + pl - sl, suffix) == 0)
            return 1;
    }
    return 0;
}

static void apply_add_keepsake(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                               const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const char *root = in->files_root ? in->files_root : GOLDENPATCH_SOURCE_ROOT;
    size_t plen = strlen(root) + sizeof KEEPSAKE_REL;
    char *pict_path = ch_xmalloc(plen);
    ch_buf pict;
    char sha[65];
    ch_hcopy_file f;

    snprintf(pict_path, plen, "%s%s", root, KEEPSAKE_REL);
    if (ch_read_file(pict_path, &pict) != 0)
        ch_die("cannot read %s", pict_path);
    ch_sha256_hex(pict.p, pict.len, sha);
    if (strcmp(sha, KEEPSAKE_SHA256) != 0)
        ch_die("%s does not match its pinned hash (%.16s...)", pict_path, KEEPSAKE_SHA256);

    memset(&f, 0, sizeof f);
    if (!in->end_user || has_file(files, n_files, KEEPSAKE_SIBLING)) {
        const ch_hfs_file *sib = ch_hfs_find(files, n_files, KEEPSAKE_SIBLING);
        size_t rec = (size_t)sib->leaf_node * 512 + sib->data_off;
        if (rec + 52 > ct->len)
            ch_die("%s: catalog record runs past the catalog", KEEPSAKE_SIBLING);
        f.folder_id = sib->par_id;
        f.cr_dat = ch_rd32(ct->p + rec + 44);
        f.md_dat = ch_rd32(ct->p + rec + 48);
    } else {
        /* frozen end-user branch (add_keepsake_file -> _ensure_keepsake_folder): a fresh volume has
         * no sibling; the file goes into the sibling's folder, dated like "Mac OS Folder". The frozen
         * code creates missing folders with hfsutils; here they must already exist (the end-user
         * patcher builds them into the volume), and the frozen code then writes nothing. */
        uint32_t id = 2;
        size_t base_rec;
        unsigned k;
        for (k = 0; k < 3; k++) {
            uint32_t next = ch_hcopy_child_folder(ct, id, keepsake_folders[k]);
            if (next == 0)
                ch_die("end-user volume: folder %u of %s is missing (the patcher creates it)", k + 1,
                       KEEPSAKE_SIBLING);
            if (k == 0) {
                base_rec = ch_hcopy_folder_record(ct, next);
                f.cr_dat = ch_rd32(ct->p + base_rec + 10);
                f.md_dat = ch_rd32(ct->p + base_rec + 14);
            }
            id = next;
        }
        f.folder_id = id;
    }
    f.name = KEEPSAKE_NAME;
    f.type = (const uint8_t *)"PICT";
    f.creator = (const uint8_t *)"ttxt";
    f.data = pict.p;
    f.data_len = pict.len;
    f.label = KEEPSAKE_SIBLING;
    ch_hcopy_add_file(work, v, &f);
    ch_buf_free(&pict);
    free(pict_path);
}

/* ------------------------------------------------------------------ B4 batch 11 (2026-12-22): in-place word patches
 * A small shared form for ops that only rewrite instructions of section 0 (the code section): the whole input is
 * pinned by SHA-256, every old word is checked before the first write, and the result is pinned too. A fork that
 * is not the input (already patched, or half patched) is refused. */
typedef struct ch_word_patch {
    uint32_t off, old_w, new_w; /* off: from the start of the code section */
} ch_word_patch;

#define N_WORDS(t) (sizeof(t) / sizeof((t)[0]))

static void word_patch_fork(ch_buf *old, const char *name, const char *tag, const char *sha_in, const char *sha_out,
                            const ch_word_patch *w, size_t n)
{
    size_t code_off, code_len, k;
    char sha[65];

    ch_sha256_hex(old->p, old->len, sha);
    if (old->len < 40 + 28 || strcmp(sha, sha_in) != 0)
        ch_die("%s is not the known input; refusing the %s patch", name, tag);
    code_off = ch_rd32(old->p + 40 + 20);
    code_len = ch_rd32(old->p + 40 + 16);
    for (k = 0; k < n; k++) {
        if (code_off + code_len > old->len || w[k].off + 4u > code_len)
            ch_die("unexpected %s layout; refusing the %s patch", name, tag);
        if (ch_rd32(old->p + code_off + w[k].off) != w[k].old_w)
            ch_die("unexpected %s bytes at code+0x%x", name, (unsigned)w[k].off);
    }
    for (k = 0; k < n; k++)
        ch_wr32(old->p + code_off + w[k].off, w[k].new_w);
    if (sha_out) {
        ch_sha256_hex(old->p, old->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the %s %s result is not the expected bytes", tag, name);
    }
}

/* Same length out: read the data fork, patch it, write it back. The catalog record does not change. */
static void apply_word_patch(ch_buf *work, ch_hfs *v, const ch_hfs_file *files, size_t n_files, const char *path,
                             const char *name, const char *tag, const char *sha_in, const char *sha_out,
                             const ch_word_patch *w, size_t n)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, path);
    ch_buf old;

    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    word_patch_fork(&old, name, tag, sha_in, sha_out, w, n);
    pad_to_physical(&old, ent->d_py_len, name);
    ch_hfs_write_fork(v, work, ent->d_exts, old.p, old.len);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ windows_context_layer_type (F-41).
 * D11E4's SetupContextLayer makes an 'appl' window layer only for processes of four file types (ƒNDR, APPC,
 * APPL, FNDR). A program of an unusual type that loads Windows gets the line-698 assert and no layer, so its
 * windows have nowhere to go. DEVIATION from D11E4: the fall-through at code+0xC58 goes to the layer block too.
 * System 7.5.5 has no such gate. The four accepted types take the same path as before. */
#define WINDOWS_CONTEXT_LAYER_TYPE_IN_SHA256 "5fd566691b56622f9f0f83b40366a1e0d467a75d852a4604aae42b8971e90650"
#define WINDOWS_CONTEXT_LAYER_TYPE_OUT_SHA256 "881d0c70a0a0ea15df5b345350f905fcdb35fdb47e731c6ed482acce0d7ed1ce"

static const ch_word_patch ctxtype_words[] = {
    { 0x00C58u, 0x480000A0u, 0x48000004u }, /* b 0xCF8 (the line-698 assert) -> b +4, into the layer block */
};

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_context_layer_type_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    word_patch_fork(fork, "Windows", "F-41", sha_in_override ? sha_in_override : WINDOWS_CONTEXT_LAYER_TYPE_IN_SHA256,
                    sha_out_override ? sha_out_override : WINDOWS_CONTEXT_LAYER_TYPE_OUT_SHA256, ctxtype_words, N_WORDS(ctxtype_words));
}
#endif

static void apply_windows_context_layer_type(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                             const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    apply_word_patch(work, v, files, n_files, WINDOWS_PATH, "Windows", "F-41", WINDOWS_CONTEXT_LAYER_TYPE_IN_SHA256,
                     WINDOWS_CONTEXT_LAYER_TYPE_OUT_SHA256, ctxtype_words, N_WORDS(ctxtype_words));
}

/* ------------------------------------------------------------------ windows_float_wdef_class (F-45).
 * D11E4's NewWindowCommon makes a window modal (class 0) by its variant number alone (variant 1 created in front,
 * or variant 3 at the back). Apple's floating window type, procID 1985 (WDEF 124, variant 1), therefore counts as
 * a dialog, and showing it greys every menu of the program. DEVIATION from D11E4: if procID >> 4 is 124 the class
 * stays 2 (an ordinary window); every other window takes the original rule, rewritten more compactly in the same
 * 18 words at code+0x1C008. Runs after windows_context_layer_type, on its result. */
#define WINDOWS_FLOAT_WDEF_CLASS_IN_SHA256 WINDOWS_CONTEXT_LAYER_TYPE_OUT_SHA256
#define WINDOWS_FLOAT_WDEF_CLASS_OUT_SHA256 "c22c659532b7728fb0829b85da3ac9371237c7f6c166298a1b1b7baa73eb85bf"

static const ch_word_patch floatclass_words[] = {
    { 0x1C008u, 0x54A5073Eu, 0x7CA62670u },
    { 0x1C00Cu, 0x2C850001u, 0x2C86007Cu },
    { 0x1C010u, 0x4086001Cu, 0x41860040u },
    { 0x1C014u, 0x80C100ACu, 0x54A5073Eu },
    { 0x1C018u, 0x38E0FFFFu, 0x80C100ACu },
    { 0x1C01Cu, 0x7F063840u, 0x2C850001u },
    { 0x1C020u, 0x409A000Cu, 0x40860010u },
    { 0x1C024u, 0x39000000u, 0x2F06FFFFu },
    { 0x1C028u, 0xB1010074u, 0x409A0028u },
    { 0x1C02Cu, 0xA92100AAu, 0x48000014u },
    { 0x1C030u, 0x5529073Eu, 0x2F850003u },
    { 0x1C034u, 0x2F890003u, 0x409E001Cu },
    { 0x1C038u, 0x409E0018u, 0x28060000u },
    { 0x1C03Cu, 0x814100ACu, 0x40820014u },
    { 0x1C040u, 0x280A0000u, 0x39000000u },
    { 0x1C044u, 0x4082000Cu, 0xB1010074u },
    { 0x1C048u, 0x39600000u, 0x60000000u },
    { 0x1C04Cu, 0xB1610074u, 0x60000000u },
};

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_float_wdef_class_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    word_patch_fork(fork, "Windows", "F-45", sha_in_override ? sha_in_override : WINDOWS_FLOAT_WDEF_CLASS_IN_SHA256,
                    sha_out_override ? sha_out_override : WINDOWS_FLOAT_WDEF_CLASS_OUT_SHA256, floatclass_words, N_WORDS(floatclass_words));
}
#endif

static void apply_windows_float_wdef_class(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                           const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    apply_word_patch(work, v, files, n_files, WINDOWS_PATH, "Windows", "F-45", WINDOWS_FLOAT_WDEF_CLASS_IN_SHA256,
                     WINDOWS_FLOAT_WDEF_CLASS_OUT_SHA256, floatclass_words, N_WORDS(floatclass_words));
}

/* ------------------------------------------------------------------ resources_rejoin_chain_priority (F-42).
 * When a program has changed the top map in low memory itself, D11E4's RecreateShadow gives the files that left
 * the chain priority 6 ("not searched"), but nothing gives a file that comes back its priority 0: a program that
 * puts a resource map back by hand has a file that stays unsearched and unlinked. DEVIATION from D11E4: in the
 * 20-word window at code+0xD900 (two words keep their value) the loop over the new chain sets a priority of 6
 * back to 0 before the relink; a dead store of the status and some register reloads make the room. No branch
 * enters the window except at its first word. */
#define RESOURCES_REJOIN_CHAIN_PRIORITY_IN_SHA256 "5103af733b0e8674749369fc1b699ff95bf503326a4076a12cd07395519ecbbe"
#define RESOURCES_REJOIN_CHAIN_PRIORITY_OUT_SHA256 "e5e9c18c6b182726b142d92ce7346ce73ec0c10ef06244236ddda027dff6b1c3"

static const ch_word_patch rejoin_words[] = {
    { 0x0D900u, 0x81810044u, 0x80810044u },
    { 0x0D904u, 0x91810048u, 0x90810048u },
    { 0x0D908u, 0x80610048u, 0x28040000u },
    { 0x0D90Cu, 0x2B830000u, 0x41820044u },
    { 0x0D910u, 0x419E0040u, 0x38A00001u },
    { 0x0D914u, 0x80810048u, 0x98A40021u },
    { 0x0D918u, 0x38A00001u, 0x80040024u },
    { 0x0D91Cu, 0x98A40021u, 0x28000006u },
    { 0x0D920u, 0x80C10048u, 0x4082000Cu },
    { 0x0D924u, 0x81060010u, 0x38000000u },
    { 0x0D928u, 0x80E80000u, 0x90040024u },
    { 0x0D92Cu, 0x80670010u, 0x81040010u },
    { 0x0D930u, 0x38810048u, 0x80E80000u },
    { 0x0D934u, 0x4BFFC8F1u, 0x80670010u },
    { 0x0D938u, 0x60000000u, 0x38810048u },
    { 0x0D93Cu, 0xB061003Cu, 0x4BFFC8E9u },
    { 0x0D940u, 0x80810048u, 0x80810048u },
    { 0x0D944u, 0x28040000u, 0x28040000u },
    { 0x0D948u, 0x41820008u, 0x4082FFC8u },
    { 0x0D94Cu, 0x4BFFFFC8u, 0x60000000u },
};

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_rejoin_chain_priority_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    word_patch_fork(fork, "Resources", "F-42", sha_in_override ? sha_in_override : RESOURCES_REJOIN_CHAIN_PRIORITY_IN_SHA256,
                    sha_out_override ? sha_out_override : RESOURCES_REJOIN_CHAIN_PRIORITY_OUT_SHA256, rejoin_words, N_WORDS(rejoin_words));
}
#endif

static void apply_resources_rejoin_chain_priority(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                  const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    apply_word_patch(work, v, files, n_files, RESOURCES_PATH, "Resources", "F-42", RESOURCES_REJOIN_CHAIN_PRIORITY_IN_SHA256,
                     RESOURCES_REJOIN_CHAIN_PRIORITY_OUT_SHA256, rejoin_words, N_WORDS(rejoin_words));
}

/* ------------------------------------------------------------------ appleeventslib_desc_info_owner (F-44 step 1).
 * D11E4 keeps a pointer to a native info block at data+4 inside an Apple event's handle. A program that copies an
 * event byte by byte gets a copy that shares the block, and disposing either one frees it under the other: a crash
 * in the program, and then in the Finder. System 7.5.5's handle is self-contained. DEVIATION from D11E4: the first
 * handle becomes the block's owner and only the owner frees it (the magic and owner words are wiped first); a failed
 * conversion clears its result and the two readers that used it test for that. After this, a copy that outlives
 * the original reads as -1704 instead of crashing. 57 words. Runs after appleeventslib_handler_result_sign. */
#define APPLEEVENTSLIB_DESC_INFO_OWNER_IN_SHA256 AESIGN_OUT_SHA256
#define APPLEEVENTSLIB_DESC_INFO_OWNER_OUT_SHA256 "c540afa6a69212b67c99080d79e4add4bb80c1bbaf198776b506d05323389cf0"

static const ch_word_patch aeowner_words[] = {
    { 0x01048u, 0x40820008u, 0x408201D8u },
    { 0x010E4u, 0x40820008u, 0x4082013Cu },
    { 0x01B44u, 0x80A2FFC4u, 0x806100ACu },
    { 0x01B48u, 0x31050010u, 0x48000E5Du },
    { 0x01B4Cu, 0x38603F2Au, 0x4800042Cu },
    { 0x02E38u, 0x90E10038u, 0x28070000u },
    { 0x02E3Cu, 0x81010038u, 0x4182FFE4u },
    { 0x02E40u, 0x81280000u, 0x81270000u },
    { 0x02E44u, 0x39406C69u, 0x3D40949Au },
    { 0x02E48u, 0x3D4A6B65u, 0x614A9396u },
    { 0x02E4Cu, 0x7D4A50F8u, 0x7C095040u },
    { 0x02E50u, 0x7C895040u, 0x4082FFD0u },
    { 0x02E54u, 0x4186000Cu, 0x8181005Cu },
    { 0x02E58u, 0x3860F958u, 0x90EC0000u },
    { 0x02E5Cu, 0x48000014u, 0x60000000u },
    { 0x02E60u, 0x81610038u, 0x60000000u },
    { 0x02E64u, 0x8181005Cu, 0x60000000u },
    { 0x02E68u, 0x916C0000u, 0x60000000u },
    { 0x02F80u, 0x90610018u, 0x80A30004u },
    { 0x02F84u, 0x9081001Cu, 0x80C50000u },
    { 0x02F88u, 0x80610018u, 0x90860004u },
    { 0x02F8Cu, 0x80830004u, 0x80040004u },
    { 0x02F90u, 0x80A40000u, 0x28000000u },
    { 0x02F94u, 0x80C1001Cu, 0x40820008u },
    { 0x02F98u, 0x90C50004u, 0x90A40004u },
    { 0x02FDCu, 0x80610058u, 0x4BFFFBD9u },
    { 0x02FE0u, 0x4BFFFBD5u, 0x2C030000u },
    { 0x02FE4u, 0x60000000u, 0x41820080u },
    { 0x02FE8u, 0x2C030000u, 0x80810058u },
    { 0x02FECu, 0x4082000Cu, 0x80A40004u },
    { 0x02FF0u, 0x3860F958u, 0x80C50000u },
    { 0x02FF4u, 0x48000074u, 0x83E60004u },
    { 0x02FF8u, 0x80810058u, 0x281F0000u },
    { 0x02FFCu, 0x80A40004u, 0x41820068u },
    { 0x03000u, 0x80C50000u, 0x813F0000u },
    { 0x03004u, 0x80E60004u, 0x3D40949Au },
    { 0x03008u, 0x90E10038u, 0x614A9396u },
    { 0x0300Cu, 0x81010038u, 0x7C095040u },
    { 0x03010u, 0x28880000u, 0x40820054u },
    { 0x03014u, 0x41860050u, 0x817F0004u },
    { 0x03018u, 0x81210038u, 0x7C0B2840u },
    { 0x0301Cu, 0x8149000Cu, 0x40820048u },
    { 0x03020u, 0x2B0A0000u, 0x38000000u },
    { 0x03024u, 0x419A0014u, 0x901F0000u },
    { 0x03028u, 0x81610038u, 0x901F0004u },
    { 0x0302Cu, 0x806B000Cu, 0x807F000Cu },
    { 0x03030u, 0x4800495Du, 0x28030000u },
    { 0x03034u, 0x80410014u, 0x4182000Cu },
    { 0x03038u, 0x80610038u, 0x48004955u },
    { 0x0303Cu, 0x48004909u, 0x80410014u },
    { 0x03040u, 0x80410014u, 0x7FE3FB78u },
    { 0x03044u, 0x7C7F1B78u, 0x48004901u },
    { 0x03048u, 0x7FE3FB78u, 0x80410014u },
    { 0x03054u, 0x60000000u, 0x7FE3FB78u },
    { 0x03058u, 0x80610038u, 0x48004905u },
    { 0x0305Cu, 0x48004901u, 0x80410014u },
    { 0x03060u, 0x80410014u, 0x60000000u },
};

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_desc_info_owner_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    word_patch_fork(fork, "AppleEventsLib", "F-44", sha_in_override ? sha_in_override : APPLEEVENTSLIB_DESC_INFO_OWNER_IN_SHA256,
                    sha_out_override ? sha_out_override : APPLEEVENTSLIB_DESC_INFO_OWNER_OUT_SHA256, aeowner_words, N_WORDS(aeowner_words));
}
#endif

static void apply_appleeventslib_desc_info_owner(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                 const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    apply_word_patch(work, v, files, n_files, AELIB_PATH, "AppleEventsLib", "F-44", APPLEEVENTSLIB_DESC_INFO_OWNER_IN_SHA256,
                     APPLEEVENTSLIB_DESC_INFO_OWNER_OUT_SHA256, aeowner_words, N_WORDS(aeowner_words));
}

/* ------------------------------------------------------------------ privateinterfacelib_fragregisterfilelibs (F-43).
 * System 7.5.5's PrivateInterfaceLib exports FragRegisterFileLibs (a re-export of the Code Fragment Manager's);
 * Copland has the call only in CodeFragments, so a program that looks for it in PrivateInterfaceLib silently
 * skips registering its library folders and later finds none of them. The fragment is loader-only: DEVIATION
 * from D11E4, it gets a third re-export (section -3) from "CodeFragments". 272 -> 352 bytes; the two old exports
 * and their keys are unchanged, and its cfrg says "whole fork", so the resource fork stays.
 * Built from the input with ch_pef_add_reexport, as the other added re-exports are; the helper keeps the old
 * string table with its two pad bytes and appends the two new names after them. */
#define PRIVATEIF_PATH ":System Libraries:RuntimeBundle:PrivateInterfaceLib"
#define PRIVATEIF_IN_SHA256 "3b0b080a8c8e36c947e84e6ac2861068267561ed5a7c222b24441dfa98d1affc"
#define PRIVATEIF_OUT_SHA256 "3f1fb9516df216f302e4846d5af04f22f04729e864d1ca9f46778d649e89606b"
#define PRIVATEIF_RSRC_SHA256 "3b03093d3542ae660fd35c4c14521ab344984186b68448f3cbe5264973c83168"

/* The PrivateInterfaceLib transform: max_len = the fork's allocation. */
static void privateif_fragregister_fork(ch_buf *fork, const char *sha_in, const char *sha_out, size_t max_len)
{
    ch_buf new_pef;
    char sha[65];

    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("PrivateInterfaceLib is not the known input; refusing the F-43 patch");
    ch_pef_add_reexport(fork->p, fork->len, "CodeFragments", "FragRegisterFileLibs", CH_PEF_TVECT_SYMBOL, &new_pef);
    if (sha_out) {
        ch_sha256_hex(new_pef.p, new_pef.len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the F-43 PrivateInterfaceLib result is not the expected bytes");
    }
    if (new_pef.len > max_len)
        ch_die("PrivateInterfaceLib grows to %lu B, beyond its %lu B allocation", (unsigned long)new_pef.len,
               (unsigned long)max_len);
    ch_buf_free(fork);
    *fork = new_pef;
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_privateif_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                     size_t max_len)
{
    privateif_fragregister_fork(fork, sha_in_override ? sha_in_override : PRIVATEIF_IN_SHA256,
                                sha_out_override ? sha_out_override : PRIVATEIF_OUT_SHA256, max_len);
}
#endif

static void apply_privateinterfacelib_fragregisterfilelibs(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                           const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, PRIVATEIF_PATH);
    ch_buf old, rsrc;
    char sha[65];

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    ch_sha256_hex(rsrc.p, rsrc.len, sha);
    if (strcmp(sha, PRIVATEIF_RSRC_SHA256) != 0)
        ch_die("PrivateInterfaceLib's resource fork is not the known D11E4 original; refusing the F-43 patch");
    ch_buf_free(&rsrc);
    privateif_fragregister_fork(&old, PRIVATEIF_IN_SHA256, PRIVATEIF_OUT_SHA256, ent->d_py_len);
    install_d_fork(work, v, ent, "PrivateInterfaceLib", &old, ct);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ resources_decompress_limits (F-38).
 * D11E4's two decompressors follow a compressed resource's data with no limit, and their callers read the
 * compressed bytes to (block end - their length) without asking whether that length fits the block: a damaged
 * resource overwrites the heap. DEVIATION from D11E4: our own bounded decoders
 * (source/copland/system/resource_decompress_limits.c) stand in the two old routines' places, the library does
 * not grow, and the call that reads the compressed bytes goes through a stub that compares both sizes with the
 * block first. A violation is -186 (CantDecompress). Well-formed resources expand to the same bytes.
 * The blob is linked at its place in the code section: the first area is its bytes from 0, the second its
 * bytes from RDL_AREA2 - RDL_AREA1; both end at the old traceback tables, which stay. Runs after
 * resources_rejoin_chain_priority, on its result (that op's window is elsewhere). */
#define RDL_AREA1 0xFD08u
#define RDL_AREA1_LEN 0xC44u
#define RDL_AREA2 0x10BB8u
#define RDL_AREA2_LEN 0x494u
#define RDL_HOOK_DONN 0x65F4u   /* bl import glue 0x11250 -> bl the stub at 0x10FD4 */
#define RDL_HOOK_GREGGY 0x61A4u /* bl import glue 0x11250 -> bl the stub at 0x11008 */
#define RDL_IN_SHA256 RESOURCES_REJOIN_CHAIN_PRIORITY_OUT_SHA256
#define RDL_OUT_SHA256 "ecaec6d572974491bcc978ff3d9adadc172194719d22424fc6478eb30d98b93a"

static const ch_word_patch rdl_words[] = {
    /* the two hooks, and the first word of each old routine (mflr r0 -> the new entry) */
    { RDL_HOOK_GREGGY, 0x4800B0ADu, 0x4800AE65u },
    { RDL_HOOK_DONN, 0x4800AC5Du, 0x4800A9E1u },
    { RDL_AREA1, 0x7C0802A6u, 0x80E10000u },
    { RDL_AREA2, 0x7C0802A6u, 0x80E10000u },
};

static void rdl_fork(ch_buf *old, const char *sha_in, const char *sha_out)
{
    /* the decompressor code's size, checked when compiled (a constant `if` is C4127 under MSVC) */
    const size_t area2_in_blob = RDL_AREA2 - RDL_AREA1;
    typedef char rdl_blob_size[(sizeof ch_rdl_blob == RDL_AREA2 - RDL_AREA1 + RDL_AREA2_LEN) ? 1 : -1];
    size_t code_off;

    (void)sizeof(rdl_blob_size);
    /* checks the input and the old words, writes the four words; the areas follow, then the result check */
    word_patch_fork(old, "Resources", "F-38", sha_in, NULL, rdl_words, N_WORDS(rdl_words));
    code_off = ch_rd32(old->p + 40 + 20);
    if (code_off + ch_rd32(old->p + 40 + 16) < code_off + RDL_AREA2 + RDL_AREA2_LEN ||
        code_off + RDL_AREA2 + RDL_AREA2_LEN > old->len)
        ch_die("unexpected Resources layout; refusing the F-38 patch");
    memcpy(old->p + code_off + RDL_AREA1, ch_rdl_blob, RDL_AREA1_LEN);
    memcpy(old->p + code_off + RDL_AREA2, ch_rdl_blob + area2_in_blob, RDL_AREA2_LEN);
    if (sha_out) {
        char sha[65];

        ch_sha256_hex(old->p, old->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the F-38 Resources result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_decompress_limits_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    rdl_fork(fork, sha_in_override ? sha_in_override : RDL_IN_SHA256,
             sha_out_override ? sha_out_override : RDL_OUT_SHA256);
}
#endif

static void apply_resources_decompress_limits(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                              const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, RESOURCES_PATH);
    ch_buf old;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    rdl_fork(&old, RDL_IN_SHA256, RDL_OUT_SHA256);
    pad_to_physical(&old, ent->d_py_len, "Resources");
    ch_hfs_write_fork(v, work, ent->d_exts, old.p, old.len);
    ch_buf_free(&old);
}

/* ------------------------------------------------------------------ finder_keep_start_folder (F-46).
 * D11E4's Finder checks two folder numbers of the volume at each start: drFndrInfo[0] as "the System 7 folder"
 * (it wants a 'zsys' System and an 'FNDR' Finder there) and drFndrInfo[5] as the Copland folder. Ours hold the
 * same folder and Copland's two files have other types, so the first check fails and the Finder writes 0. A
 * Power Mac 7100 starts from that number: its second start finds no disk (the cleared start folder).
 * DEVIATION from D11E4: in TDisk::VerifySystemFolder, version 0 also counts as valid when its folder is the one
 * SystemDirID gives for version 1. Version 1, a version 0 folder of its own and the boot block exception are as
 * before. The room is in the function itself: two reloads of registers that still hold the arguments, the
 * linker's no-ops after three calls inside the fragment and three pairs of instructions that have a one-word
 * form; the checks that follow move up into it. */
#define STARTFOLDER_IN_SHA256 "094c654efd30d57845a0a6f79cd8f287b67123308e3be1892bba3a9f1a4fa6a8"
#define STARTFOLDER_OUT_SHA256 "ae7f36aea568f9bbc3eb4c44c2c213c5d3547053db829336142f6a28322cca15"

static const ch_word_patch startfolder_words[] = {
    { 0x498B8u, 0x7F83E378u, 0x480021D5u }, /* r3/r4 still hold the arguments: SystemDirID(disk, version) */
    { 0x498BCu, 0x7FA4EB78u, 0x7C7E1B79u }, /* mr. r30,r3 (was mr + cmpwi) */
    { 0x498C0u, 0x480021CDu, 0x41820118u }, /* no folder number: nothing to do */
    { 0x498C4u, 0x60000000u, 0x2C1D0000u }, /* version 0? */
    { 0x498C8u, 0x7C7E1B78u, 0x40820018u }, /* no: the original checks */
    { 0x498CCu, 0x2C1E0000u, 0x7F83E378u }, /* r3 = disk */
    { 0x498D0u, 0x41820108u, 0x38800001u }, /* r4 = 1 */
    { 0x498D4u, 0x3BE00000u, 0x480021B9u }, /* SystemDirID(disk, 1): the Copland folder */
    { 0x498D8u, 0x7FA3EB78u, 0x7C03F000u }, /* the same folder? */
    { 0x498DCu, 0xA89C0088u, 0x418200FCu }, /* yes: valid, leave */
    { 0x498E0u, 0x7FC5F378u, 0x3BE00000u }, /* from here the original checks, moved up */
    { 0x498E4u, 0x4BFCA8D1u, 0x7FA3EB78u },
    { 0x498E8u, 0x60000000u, 0xA89C0088u },
    { 0x498ECu, 0x5460063Eu, 0x7FC5F378u },
    { 0x498F0u, 0x28000000u, 0x4BFCA8C5u },
    { 0x498F4u, 0x41820028u, 0x5460063Fu }, /* clrlwi. (was clrlwi + cmplwi) */
    { 0x498F8u, 0x7FA3EB78u, 0x41820024u },
    { 0x498FCu, 0xA89C0088u, 0x7FA3EB78u },
    { 0x49900u, 0x7FC5F378u, 0xA89C0088u },
    { 0x49904u, 0x4BFCA71Du, 0x7FC5F378u },
    { 0x49908u, 0x60000000u, 0x4BFCA719u },
    { 0x4990Cu, 0x5460063Eu, 0x5460063Fu }, /* clrlwi. (was clrlwi + cmplwi) */
    { 0x49910u, 0x28000000u, 0x4182000Cu },
    { 0x49914u, 0x41820008u, 0x3BE00001u },
    { 0x49918u, 0x3BE00001u, 0x60000000u }, /* spare */
};

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_start_folder_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    word_patch_fork(fork, "Finder", "F-46", sha_in_override ? sha_in_override : STARTFOLDER_IN_SHA256,
                    sha_out_override ? sha_out_override : STARTFOLDER_OUT_SHA256, startfolder_words,
                    N_WORDS(startfolder_words));
}
#endif

static void apply_finder_keep_start_folder(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                           const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    apply_word_patch(work, v, files, n_files, FINDER_PATH_SUFFIX, "Finder", "F-46", STARTFOLDER_IN_SHA256,
                     STARTFOLDER_OUT_SHA256, startfolder_words, N_WORDS(startfolder_words));
}

/* ------------------------------------------------------------------ fbufati_setsyncs_crtc.
 * The display driver's set-sync control call keeps the state at card+0xCC and calls HALSetSyncs(card, state)
 * (code+0x3308; also from ProgramCrtc after every mode set). D11E4's body only reaches the external DAC of the
 * older ATI cards, so a Rage (Beige G3) never goes dark. DEVIATION from D11E4: the routine first writes the
 * low byte of CRTC_GEN_CNTL (register base at card+0xF4, register 0x1C): HSYNC_DIS (bit 2) and VSYNC_DIS
 * (bit 3) follow state bits 0 and 1, DISPLAY_DIS (bit 6) is set if either is set; composite (state bit 2)
 * is ignored. Then it branches to DAC_Programming (code+0x3494) with the arguments the old body passed.
 * The 15 words of the old body; no frame, and no traceback table follows it. ProgramCrtc's own
 * read-modify-write of the register keeps these three bits. */
#define FBUFATI_PATH ":Hardware Support:FBufATIPlugin"
#define FBUFATI_SETSYNCS_IN_SHA256 "ac55bfafd8827b86504f4ba0c5e4ea2164cb0a28399f8aed465b64aad38c99b0"
#define FBUFATI_SETSYNCS_OUT_SHA256 "91fd04ce24ad768592dc70de5496c6b7da8069ab331019006ee6073164ddbfe1"

static const ch_word_patch setsyncs_words[] = {
    { 0x03308u, 0x7C0802A6u, 0x80E300F4u }, /* lwz r7,244(r3) */
    { 0x0330Cu, 0x90010008u, 0x548507BEu }, /* clrlwi r5,r4,30 */
    { 0x03310u, 0x9421FFC0u, 0x88C7001Cu }, /* lbz r6,28(r7) */
    { 0x03314u, 0x90610058u, 0x70C600B3u }, /* andi. r6,r6,0xB3 */
    { 0x03318u, 0x9081005Cu, 0x50A6173Au }, /* rlwimi r6,r5,2,28,29 */
    { 0x0331Cu, 0x80610058u, 0x2C050000u }, /* cmpwi r5,0 */
    { 0x03320u, 0x3880FFFFu, 0x41820008u }, /* beq +8 */
    { 0x03324u, 0x80C1005Cu, 0x60C60040u }, /* ori r6,r6,0x40 */
    { 0x03328u, 0x54C507BEu, 0x98C7001Cu }, /* stb r6,28(r7) */
    { 0x0332Cu, 0x48000169u, 0x7C0006ACu }, /* eieio */
    { 0x03330u, 0x60000000u, 0x3880FFFFu }, /* li r4,-1 */
    { 0x03334u, 0x80010048u, 0x48000160u }, /* b DAC_Programming */
    { 0x03338u, 0x38210040u, 0x60000000u },
    { 0x0333Cu, 0x7C0803A6u, 0x60000000u },
    { 0x03340u, 0x4E800020u, 0x60000000u },
};

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_fbufati_setsyncs_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    word_patch_fork(fork, "FBufATIPlugin", "set-sync", sha_in_override ? sha_in_override : FBUFATI_SETSYNCS_IN_SHA256,
                    sha_out_override ? sha_out_override : FBUFATI_SETSYNCS_OUT_SHA256, setsyncs_words,
                    N_WORDS(setsyncs_words));
}
#endif

static void apply_fbufati_setsyncs_crtc(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                        const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    apply_word_patch(work, v, files, n_files, FBUFATI_PATH, "FBufATIPlugin", "set-sync", FBUFATI_SETSYNCS_IN_SHA256,
                     FBUFATI_SETSYNCS_OUT_SHA256, setsyncs_words, N_WORDS(setsyncs_words));
}

/* ------------------------------------------------------------------ menus_item_title_release.
 * A non-classic menu item record is 0x28 bytes (array at aux+0x14, records 0..count, record 0 = the menu title).
 * Its first field is an HIImagingObjects image that the item owns (only InitializeImageRef, code+0x7E64, creates
 * it). D11E4's _eDeleteMenuItem (code+0x76BC) moves the later records over a deleted one and _eDisposeMenu
 * (code+0x13360) frees the array, both without releasing that image: memory grows while the Finder rebuilds
 * three items on every idle pass. DEVIATION from D11E4:
 *   - InitializeImageRef clears the slot after a successful release, and with type 0 stops there and returns 0
 *     (its two old callers pass 'txto'); its release-error assert is gone, the callers assert on the result.
 *   - _eDeleteMenuItem calls InitializeImageRef(env, record, 0, -) before the BlockMoveData, in place of the
 *     GetVariableSize error assert. The index test at code+0x7984 is now unsigned, so a negative index takes
 *     the existing out-of-range return instead of reading in front of the array.
 *   - _eDisposeMenu does the same for records count..0 (skipped when there is no array) before it disposes the
 *     collection and the array; its asserts for a missing array or collection are gone.
 * The Environment is a zeroed local; no frame changes, no growth. 72 words of the Menus member; the other
 * fields are flags, IDs, a submenu reference and a caller-owned icon suite (+4). */
#define MENUS_ITEMTITLE_IN_SHA256 MENUSBUNDLE_SM_OUT_SHA256
#define MENUS_ITEMTITLE_OUT_SHA256 "312119d4e5fa315edbef2e8441d0e5109b0f63b2d90714dc8a12517ed55ea0ea"

static const ch_word_patch itemtitle_words[] = {
    { 0x07E8Cu, 0x418200B0u, 0x4182007Cu },
    { 0x07EF4u, 0x80810040u, 0x2C030000u },
    { 0x07EF8u, 0x2C040000u, 0x40820128u },
    { 0x07EFCu, 0x40820008u, 0x80A1006Cu },
    { 0x07F00u, 0x4800003Cu, 0x38000000u },
    { 0x07F04u, 0x38C2056Cu, 0x90050000u },
    { 0x07F08u, 0x30A62600u, 0x80010070u },
    { 0x07F0Cu, 0x80E2FF7Cu, 0x2C000000u },
    { 0x07F10u, 0x30C72610u, 0x4082002Cu },
    { 0x07F14u, 0x31072644u, 0x38600000u },
    { 0x07F18u, 0x38603F2Au, 0x4800010Cu },
    { 0x07F1Cu, 0x3C633F2Au, 0x60000000u },
    { 0x07F20u, 0x38802000u, 0x60000000u },
    { 0x07F24u, 0x38E00000u, 0x60000000u },
    { 0x07F28u, 0x39200E38u, 0x60000000u },
    { 0x07F2Cu, 0x7CEA3B78u, 0x60000000u },
    { 0x07F30u, 0x4800FA8Du, 0x60000000u },
    { 0x07F34u, 0x80410014u, 0x60000000u },
    { 0x07F38u, 0x480000E8u, 0x60000000u },
    { 0x07984u, 0x7C052000u, 0x7C052040u },
    { 0x07AFCu, 0x9061006Cu, 0x38800000u },
    { 0x07B00u, 0x8081006Cu, 0x90810050u },
    { 0x07B04u, 0x2C040000u, 0x90810054u },
    { 0x07B08u, 0x40820008u, 0x90810058u },
    { 0x07B0Cu, 0x48000034u, 0x9081005Cu },
    { 0x07B10u, 0x38C2056Cu, 0xA8A100AEu },
    { 0x07B14u, 0x30A62538u, 0x1CA50028u },
    { 0x07B18u, 0x31062548u, 0x80C10038u },
    { 0x07B1Cu, 0x38603F2Au, 0x80860014u },
    { 0x07B20u, 0x3C633F2Au, 0x7C842A14u },
    { 0x07B24u, 0x38802000u, 0x38610050u },
    { 0x07B28u, 0x38C00000u, 0x38A00000u },
    { 0x07B2Cu, 0x7CC73378u, 0x48000339u },
    { 0x07B30u, 0x39200DD9u, 0x38610050u },
    { 0x07B34u, 0x7CCA3378u, 0x4800F691u },
    { 0x07B38u, 0x4800FE85u, 0x80410014u },
    { 0x07B3Cu, 0x80410014u, 0x60000000u },
    { 0x13520u, 0x41820008u, 0x41820048u },
    { 0x13524u, 0x48000034u, 0xA0A30028u },
    { 0x13528u, 0x38C24344u, 0x90A10058u },
    { 0x1352Cu, 0x30A60290u, 0x80A10038u },
    { 0x13530u, 0x310602ACu, 0x80850014u },
    { 0x13534u, 0x38603F2Au, 0x80A10058u },
    { 0x13538u, 0x3C633F2Au, 0x1CA50028u },
    { 0x1353Cu, 0x38802000u, 0x7C842A14u },
    { 0x13540u, 0x38C00000u, 0x3861003Cu },
    { 0x13544u, 0x7CC73378u, 0x38A00000u },
    { 0x13548u, 0x39200275u, 0x4BFF491Du },
    { 0x1354Cu, 0x7CCA3378u, 0x80610058u },
    { 0x13550u, 0x4800446Du, 0x3463FFFFu },
    { 0x13554u, 0x80410014u, 0x90610058u },
    { 0x13558u, 0x80610038u, 0x4080FFD4u },
    { 0x1355Cu, 0x80830010u, 0x3861003Cu },
    { 0x13560u, 0x28040000u, 0x48003C65u },
    { 0x13564u, 0x41820008u, 0x80410014u },
    { 0x13568u, 0x48000034u, 0x80610038u },
    { 0x1356Cu, 0x38C24344u, 0x80630010u },
    { 0x13570u, 0x30A602B8u, 0x48003D2Du },
    { 0x13574u, 0x310602D8u, 0x80410014u },
    { 0x13578u, 0x38603F2Au, 0x60000000u },
    { 0x1357Cu, 0x3C633F2Au, 0x60000000u },
    { 0x13580u, 0x38802000u, 0x60000000u },
    { 0x13584u, 0x38C00000u, 0x60000000u },
    { 0x13588u, 0x7CC73378u, 0x60000000u },
    { 0x1358Cu, 0x39200276u, 0x60000000u },
    { 0x13590u, 0x7CCA3378u, 0x60000000u },
    { 0x13594u, 0x48004429u, 0x60000000u },
    { 0x13598u, 0x80410014u, 0x60000000u },
    { 0x1359Cu, 0x80810038u, 0x60000000u },
    { 0x135A0u, 0x80640010u, 0x60000000u },
    { 0x135A4u, 0x48003CF9u, 0x60000000u },
    { 0x135A8u, 0x80410014u, 0x60000000u },
};

static void menus_itemtitle_fork(const ch_buf *old, size_t m_off, size_t m_len, const char *sha_in,
                                 const char *sha_out, ch_buf *out)
{
    char sha[65];
    uint32_t code_off, code_len;
    size_t k;

    ch_sha256_hex(old->p, old->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("MenusBundle is not the known input; refusing the item title patch");
    if (m_off + m_len > old->len || m_len < 68)
        ch_die("Menus member runs past the end of the data fork");
    code_off = ch_rd32(old->p + m_off + 40 + 20); /* section-0 container offset */
    code_len = ch_rd32(old->p + m_off + 40 + 16); /* section-0 container length */
    for (k = 0; k < N_WORDS(itemtitle_words); k++) {
        const ch_word_patch *w = &itemtitle_words[k];
        if ((size_t)code_off + w->off + 4 > m_len || w->off + 4u > code_len)
            ch_die("unexpected Menus bytes at code+0x%x (past the code section)", (unsigned)w->off);
        if (ch_rd32(old->p + m_off + code_off + w->off) != w->old_w)
            ch_die("unexpected Menus bytes at code+0x%x", (unsigned)w->off);
    }
    ch_buf_init(out);
    ch_buf_put(out, old->p, old->len);
    for (k = 0; k < N_WORDS(itemtitle_words); k++)
        ch_wr32(out->p + m_off + code_off + itemtitle_words[k].off, itemtitle_words[k].new_w);
    ch_sha256_hex(out->p, out->len, sha);
    if (strcmp(sha, sha_out) != 0)
        ch_die("the item title MenusBundle result is not the expected bytes");
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_menus_item_title_patch(const ch_buf *fork, size_t m_off, size_t m_len,
                                            const char *sha_in_override, const char *sha_out_override, ch_buf *out)
{
    menus_itemtitle_fork(fork, m_off, m_len, sha_in_override ? sha_in_override : MENUS_ITEMTITLE_IN_SHA256,
                         sha_out_override ? sha_out_override : MENUS_ITEMTITLE_OUT_SHA256, out);
}
#endif

static void apply_menus_item_title_release(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                           const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, MENUSBUNDLE_PATH);
    ch_buf old, rsrc, new;
    ch_menus_member *members;
    size_t n_members;
    char sha[65];

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    ch_sha256_hex(rsrc.p, rsrc.len, sha);
    if (strcmp(sha, MENUSBUNDLE_SM_RSRC_SHA256) != 0)
        ch_die("MenusBundle's resource fork is not D11E4 + ops 29-30; refusing the item title patch");
    n_members = cfrg_members(rsrc.p, rsrc.len, &members);
    if (n_members <= MENUS_MEMBER)
        ch_die("MenusBundle has no Menus cfrg member");
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    menus_itemtitle_fork(&old, members[MENUS_MEMBER].off, members[MENUS_MEMBER].ln, MENUS_ITEMTITLE_IN_SHA256,
                         MENUS_ITEMTITLE_OUT_SHA256, &new);
    ch_buf_free(&old);
    ch_buf_free(&rsrc);
    install_d_fork(work, v, ent, "MenusBundle", &new, ct);
    ch_buf_free(&new);
    free(members);
}

/* ------------------------------------------------------------------ gx_reset_public_entry_depth.
 * ResetPublicEntry(code+0x3F68C), a leaf that QuickDraw GX's public routines call after a non-zero error
 * recovery value. It returns 1 for value 1 (abort: the caller returns without DoPublicExit) and 0 otherwise
 * (retry: the body runs again and ends with DoPublicExit). D11E4 stores the public-entry depth the wrong way
 * round: 1 on abort, 0 on retry. DEVIATION from D11E4: the depth is (value != 1); the return value is the same.
 * The three words after the new blr are unreachable and left as they were. */
#define GXCG_PATH ":System Libraries:GXCoreGraphics"
#define GXCG_DEPTH_IN_SHA256 "798cef2fbd3586166cbe69f1e4eb7a8fcdc607bf42e21ae97460ec7600818cde"
#define GXCG_DEPTH_OUT_SHA256 "a59ab5f4faacbd355d18498c804e83e248fff686d37f793c27582cae093c34cf"

static const ch_word_patch gxdepth_words[] = {
    { 0x3F6D8u, 0x80A10018u, 0x80A10018u },
    { 0x3F6DCu, 0x2C850001u, 0x80E2FFECu },
    { 0x3F6E0u, 0x40860020u, 0x81070000u },
    { 0x3F6E4u, 0x80E2FFECu, 0x81480010u },
    { 0x3F6E8u, 0x81070000u, 0x68A30001u },
    { 0x3F6ECu, 0x81480010u, 0x7C630034u },
    { 0x3F6F0u, 0x39600001u, 0x5463D97Eu },
    { 0x3F6F4u, 0x916A0030u, 0x686B0001u },
    { 0x3F6F8u, 0x5563063Eu, 0x916A0030u },
    { 0x3F6FCu, 0x4E800020u, 0x4E800020u },
};

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_gx_reset_entry_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    word_patch_fork(fork, "GXCoreGraphics", "GX entry depth", sha_in_override ? sha_in_override : GXCG_DEPTH_IN_SHA256,
                    sha_out_override ? sha_out_override : GXCG_DEPTH_OUT_SHA256, gxdepth_words,
                    N_WORDS(gxdepth_words));
}
#endif

static void apply_gx_reset_public_entry_depth(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                              const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    apply_word_patch(work, v, files, n_files, GXCG_PATH, "GXCoreGraphics", "GX entry depth", GXCG_DEPTH_IN_SHA256,
                     GXCG_DEPTH_OUT_SHA256, gxdepth_words, N_WORDS(gxdepth_words));
}

/* ------------------------------------------------------------------ nvram_heathrow_direct.
 * NVRAMPluginInit (code+0x0) sets the addressing flag at globals+4: 1 = direct (byte n at base + n*0x10, one
 * base from the nvram node's "AAPL,address"), 0 = Grand Central's banked pair of addresses. D11E4 picks direct
 * only for root "compatible" == "AAPL,e407". The Beige G3's Heathrow needs it too: with the banked scheme the
 * bank number lands in NVRAM byte 0, the server's read-back fails and the caller of a parameter memory write
 * waits for ever. DEVIATION from D11E4: direct if the sixth character of "compatible" is 'e' or 'G'
 * ("AAPL,e..." / "AAPL,G..."), and the string buffer (r1+80..103) is offered as 24 bytes instead of 20, which
 * holds "AAPL,Gossamer\0MacRISC\0". The CStrCmp import is no longer called. */
#define NVRAMPLUGIN_PATH ":Hardware Support:NVRAMCudaPluginGrC"
#define NVRAMPLUGIN_IN_SHA256 "cfd30f65c33d1e1bef4b90f038f6db060843d61fd3c2b5fe469d356609671b9f"
#define NVRAMPLUGIN_OUT_SHA256 "ac40cd358f9f8b35d4555b9f59cec05ce37dba30a1b7a3836ee82e62e149d7a0"

static const ch_word_patch nvramdirect_words[] = {
    { 0x0005Cu, 0x38800014u, 0x38800018u },
    { 0x000A0u, 0x388200B8u, 0x88610055u },
    { 0x000A4u, 0x30840020u, 0x38C20190u },
    { 0x000A8u, 0x38610050u, 0x38E00001u },
    { 0x000ACu, 0x48000979u, 0x2C030065u },
    { 0x000B0u, 0x80410014u, 0x41820010u },
    { 0x000B4u, 0x2C030000u, 0x2C030047u },
    { 0x000B8u, 0x40820014u, 0x41820008u },
    { 0x000BCu, 0x38820190u, 0x38E00000u },
    { 0x000C0u, 0x38A00001u, 0x90E60004u },
    { 0x000C4u, 0x90A40004u, 0x60000000u },
    { 0x000C8u, 0x48000010u, 0x60000000u },
    { 0x000CCu, 0x38C20190u, 0x60000000u },
    { 0x000D0u, 0x38E00000u, 0x60000000u },
    { 0x000D4u, 0x90E60004u, 0x60000000u },
};

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_nvram_heathrow_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    word_patch_fork(fork, "NVRAMCudaPluginGrC", "NVRAM addressing",
                    sha_in_override ? sha_in_override : NVRAMPLUGIN_IN_SHA256,
                    sha_out_override ? sha_out_override : NVRAMPLUGIN_OUT_SHA256, nvramdirect_words,
                    N_WORDS(nvramdirect_words));
}
#endif

static void apply_nvram_heathrow_direct(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                        const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    apply_word_patch(work, v, files, n_files, NVRAMPLUGIN_PATH, "NVRAMCudaPluginGrC", "NVRAM addressing",
                     NVRAMPLUGIN_IN_SHA256, NVRAMPLUGIN_OUT_SHA256, nvramdirect_words, N_WORDS(nvramdirect_words));
}

/* ------------------------------------------------------------------ files_async_record_release.
 * Every _ePB...Async routine allocates a 24-byte request record (MMemoryAllocateDefault) and nothing frees it.
 * Record: +0 queue link, +4 type, +8 implementation, +12 parameter block, +16 completion glue, +20 result,
 * +22 flags (bit 0 synchronous: the record is on the caller's stack; bit 1 asynchronous: allocated).
 * DEVIATION from D11E4:
 *   - IORequestProcess (code+0x19E58) no longer posts to the cooperative interrupt queue. Asynchronous with a
 *     completion routine: it sets +16 and +4 and returns. Otherwise it sets +16 = 0, then stores the result.
 *   - IORequestAsyncTaskHandler (+0x19C5C), after it has removed the record from the queue: bit 0 signals the
 *     waiter as before. Otherwise it releases the queue lock and, only with bit 1 set, posts the record (+16
 *     non-zero) or frees it (+16 zero). Its asserts are written more compactly; the one after QHdrDequeue is gone.
 *   - IORequestPerContextCompletionRoutine (+0x1A058) frees the record after the completion routine returns.
 *     Neither the record nor the parameter block is read afterwards.
 *   - IORequestIssue (+0x19A0C), queue not empty: the flags are copied to r1+62 before QHdrEnqueue and tested
 *     there, because the handler can now free the record before the caller continues. Its EndLockedSection
 *     assert in that branch is gone.
 * No frame changes, no growth. The free runs on the program's handler task or cooperative interrupt task; the
 * record is a small block of D11E4's DefaultAllocator, whose small-block lists are updated atomically. */
#define FILES_ASYNCREC_IN_SHA256 GETDIRACCESS_OUT_SHA256
#define FILES_ASYNCREC_OUT_SHA256 "a263e53f4f037166273fd4847ec26e0a2ca90dce61b55d69da154ff78bd57a27"

static const ch_word_patch asyncrec_words[] = {
    { 0x19B48u, 0x8082FFD4u, 0xA0830016u },
    { 0x19B4Cu, 0x4800C275u, 0xB081003Eu },
    { 0x19B50u, 0x80410014u, 0x8082FFD4u },
    { 0x19B54u, 0x90610038u, 0x4800C26Du },
    { 0x19B58u, 0x80810038u, 0x80410014u },
    { 0x19B5Cu, 0x2C040000u, 0x2C030000u },
    { 0x19B80u, 0x90610038u, 0x60000000u },
    { 0x19B84u, 0x80810038u, 0x60000000u },
    { 0x19B88u, 0x2C040000u, 0x60000000u },
    { 0x19B8Cu, 0x41820014u, 0x60000000u },
    { 0x19B90u, 0x8062FF70u, 0x60000000u },
    { 0x19B94u, 0x306300E8u, 0x60000000u },
    { 0x19B98u, 0x4800C091u, 0x60000000u },
    { 0x19B9Cu, 0x80410014u, 0x60000000u },
    { 0x19BA0u, 0x80610058u, 0xA081003Eu },
    { 0x19BA4u, 0xA0830016u, 0x60000000u },
    { 0x19C98u, 0x9061003Cu, 0x2C030000u },
    { 0x19C9Cu, 0x8081003Cu, 0x41820014u },
    { 0x19CA0u, 0x2C040000u, 0x8062FF70u },
    { 0x19CA4u, 0x41820014u, 0x30630188u },
    { 0x19CA8u, 0x8062FF70u, 0x4800BF81u },
    { 0x19CACu, 0x30630188u, 0x80410014u },
    { 0x19CB0u, 0x4800BF79u, 0x8082FFD8u },
    { 0x19CB4u, 0x80410014u, 0x80640000u },
    { 0x19CB8u, 0x8082FFD8u, 0x38800002u },
    { 0x19CBCu, 0x80640000u, 0x4800B925u },
    { 0x19CC0u, 0x38800002u, 0x80410014u },
    { 0x19CC4u, 0x4800B91Du, 0x2C030000u },
    { 0x19CC8u, 0x80410014u, 0x41820014u },
    { 0x19CCCu, 0x9061003Cu, 0x8062FF70u },
    { 0x19CD0u, 0x8081003Cu, 0x306301C4u },
    { 0x19CD4u, 0x2C040000u, 0x4800BF55u },
    { 0x19CD8u, 0x41820014u, 0x80410014u },
    { 0x19CDCu, 0x8062FF70u, 0x8062FFD0u },
    { 0x19CE0u, 0x306301C4u, 0x4800B919u },
    { 0x19CE4u, 0x4800BF45u, 0x80410014u },
    { 0x19CE8u, 0x80410014u, 0x2C030000u },
    { 0x19CECu, 0x8062FFD0u, 0x41820014u },
    { 0x19CF0u, 0x4800B909u, 0x8062FF70u },
    { 0x19CF4u, 0x80410014u, 0x30630200u },
    { 0x19CF8u, 0x9061003Cu, 0x4800BF31u },
    { 0x19CFCu, 0x8081003Cu, 0x80410014u },
    { 0x19D00u, 0x2C040000u, 0x8062FFD4u },
    { 0x19D04u, 0x41820014u, 0x80830002u },
    { 0x19D08u, 0x8062FF70u, 0x90810040u },
    { 0x19D0Cu, 0x30630200u, 0x8062FFD0u },
    { 0x19D10u, 0x4800BF19u, 0x4800BB59u },
    { 0x19D18u, 0x8062FFD4u, 0x2C030000u },
    { 0x19D1Cu, 0x80830002u, 0x41820014u },
    { 0x19D20u, 0x90810040u, 0x8062FF70u },
    { 0x19D24u, 0x8062FFD0u, 0x30630224u },
    { 0x19D28u, 0x4800BB41u, 0x4800BF01u },
    { 0x19D30u, 0x9061003Cu, 0x80610040u },
    { 0x19D34u, 0x8081003Cu, 0x2C030000u },
    { 0x19D38u, 0x2C040000u, 0x4182FF3Cu },
    { 0x19D3Cu, 0x41820014u, 0x4800011Du },
    { 0x19D40u, 0x8062FF70u, 0x8062FFD0u },
    { 0x19D44u, 0x30630224u, 0x4800B8B5u },
    { 0x19D48u, 0x4800BEE1u, 0x80410014u },
    { 0x19D4Cu, 0x80410014u, 0x2C030000u },
    { 0x19D50u, 0x80610040u, 0x41820014u },
    { 0x19D54u, 0x2C030000u, 0x8062FF70u },
    { 0x19D58u, 0x4182FF1Cu, 0x3063024Cu },
    { 0x19D5Cu, 0x80610040u, 0x4800BECDu },
    { 0x19D60u, 0x480000F9u, 0x80410014u },
    { 0x19D64u, 0x60000000u, 0x80610040u },
    { 0x19D68u, 0x8062FFD0u, 0x8082FFD4u },
    { 0x19D6Cu, 0x4800B88Du, 0x4800BB75u },
    { 0x19D74u, 0x9061003Cu, 0x80610040u },
    { 0x19D78u, 0x8081003Cu, 0xA0830016u },
    { 0x19D7Cu, 0x2C040000u, 0x548507FFu },
    { 0x19D80u, 0x41820014u, 0x41820034u },
    { 0x19D84u, 0x8062FF70u, 0x80A2FFD8u },
    { 0x19D88u, 0x3063024Cu, 0x80650000u },
    { 0x19D8Cu, 0x4800BE9Du, 0x38800001u },
    { 0x19D90u, 0x80410014u, 0x4800B8C9u },
    { 0x19D94u, 0x80610040u, 0x80410014u },
    { 0x19D98u, 0x8082FFD4u, 0x2C030000u },
    { 0x19D9Cu, 0x4800BB45u, 0x41820014u },
    { 0x19DA0u, 0x80410014u, 0x8062FF70u },
    { 0x19DA4u, 0x9061003Cu, 0x30630298u },
    { 0x19DA8u, 0x8081003Cu, 0x4800BE81u },
    { 0x19DACu, 0x2C040000u, 0x80410014u },
    { 0x19DB0u, 0x41820014u, 0x4BFFFF50u },
    { 0x19DB4u, 0x8062FF70u, 0x8062FFD0u },
    { 0x19DB8u, 0x30630270u, 0x4800BAB1u },
    { 0x19DBCu, 0x4800BE6Du, 0x80410014u },
    { 0x19DC0u, 0x80410014u, 0x80610040u },
    { 0x19DC4u, 0x80610040u, 0xA0830016u },
    { 0x19DC8u, 0xA0830016u, 0x548407BDu },
    { 0x19DCCu, 0x548407FFu, 0x4182FF10u },
    { 0x19DD0u, 0x4182FF48u, 0x80A30010u },
    { 0x19DD4u, 0x80A2FFD8u, 0x2C050000u },
    { 0x19DD8u, 0x80650000u, 0x4182003Cu },
    { 0x19DDCu, 0x38800001u, 0x4800BB7Du },
    { 0x19DE0u, 0x4800B879u, 0x80410014u },
    { 0x19DE4u, 0x80410014u, 0x80810040u },
    { 0x19DE8u, 0x9061003Cu, 0x38A00000u },
    { 0x19DECu, 0x8081003Cu, 0x38C00000u },
    { 0x19DF0u, 0x2C040000u, 0x4800BA31u },
    { 0x19DF4u, 0x4182FF24u, 0x80410014u },
    { 0x19DF8u, 0x8062FF70u, 0x2C030000u },
    { 0x19DFCu, 0x30630298u, 0x41820014u },
    { 0x19E00u, 0x4800BE29u, 0x8062FF70u },
    { 0x19E04u, 0x80410014u, 0x30630368u },
    { 0x19E08u, 0x4BFFFF10u, 0x4800BE21u },
    { 0x19E0Cu, 0x4BFFFF0Cu, 0x80410014u },
    { 0x19E10u, 0x4BFFFE64u, 0x4BFFFECCu },
    { 0x19E14u, 0x4BFFFF04u, 0x48000ED9u },
    { 0x19E18u, 0x4BFFFE5Cu, 0x4BFFFEC4u },
    { 0x19ED8u, 0x548407BDu, 0x80C3000Cu },
    { 0x19EDCu, 0x41820070u, 0x548407BDu },
    { 0x19EE0u, 0x80A10058u, 0x41820024u },
    { 0x19EE4u, 0x80C5000Cu, 0x80E6000Cu },
    { 0x19EE8u, 0x80E6000Cu, 0x2C070000u },
    { 0x19EECu, 0x2C870000u, 0x41820018u },
    { 0x19EF0u, 0x4186005Cu, 0x3902029Cu },
    { 0x19EF4u, 0x3902029Cu, 0x91030010u },
    { 0x19EF8u, 0x81210058u, 0x39600005u },
    { 0x19EFCu, 0x91090010u, 0xB1630004u },
    { 0x19F00u, 0x81410058u, 0x48000060u },
    { 0x19F04u, 0x39600005u, 0x38000000u },
    { 0x19F08u, 0xB16A0004u, 0x90030010u },
    { 0x19F0Cu, 0x4800BA4Du, 0xA8830014u },
    { 0x19F10u, 0x80410014u, 0xB0860010u },
    { 0x19F14u, 0x80810058u, 0x4800004Cu },
    { 0x19F18u, 0x38A00000u, 0x60000000u },
    { 0x19F1Cu, 0x7CA62B78u, 0x60000000u },
    { 0x19F20u, 0x4800B901u, 0x60000000u },
    { 0x19F24u, 0x80410014u, 0x60000000u },
    { 0x19F28u, 0x90610038u, 0x60000000u },
    { 0x19F2Cu, 0x80810038u, 0x60000000u },
    { 0x19F30u, 0x2C040000u, 0x60000000u },
    { 0x19F34u, 0x4182002Cu, 0x60000000u },
    { 0x19F38u, 0x8062FF70u, 0x60000000u },
    { 0x19F3Cu, 0x30630368u, 0x60000000u },
    { 0x19F40u, 0x4800BCE9u, 0x60000000u },
    { 0x19F44u, 0x80410014u, 0x60000000u },
    { 0x19F48u, 0x48000018u, 0x60000000u },
    { 0x19F4Cu, 0x80610058u, 0x60000000u },
    { 0x19F50u, 0xA8830014u, 0x60000000u },
    { 0x19F54u, 0x80A10058u, 0x60000000u },
    { 0x19F58u, 0x80C5000Cu, 0x60000000u },
    { 0x19F5Cu, 0xB0860010u, 0x60000000u },
    { 0x1A06Cu, 0x806100A8u, 0xA8830014u },
    { 0x1A070u, 0xA8830014u, 0x80C3000Cu },
    { 0x1A074u, 0x80A100A8u, 0xB0860010u },
    { 0x1A078u, 0x80C5000Cu, 0x3BE10038u },
    { 0x1A07Cu, 0xB0860010u, 0x7FE4FB78u },
    { 0x1A080u, 0x38810038u, 0x38604F0Fu },
    { 0x1A084u, 0x38604F0Fu, 0x4800C085u },
    { 0x1A088u, 0x7C9F2378u, 0x80410014u },
    { 0x1A08Cu, 0x4800C07Du, 0x80A100A8u },
    { 0x1A090u, 0x80410014u, 0x80A5000Cu },
    { 0x1A094u, 0x808100A8u, 0x8065000Cu },
    { 0x1A098u, 0x80A4000Cu, 0x38809802u },
    { 0x1A09Cu, 0x8065000Cu, 0x3C840001u },
    { 0x1A0A0u, 0x80C100A8u, 0x4800C081u },
    { 0x1A0A4u, 0x80A6000Cu, 0x80410014u },
    { 0x1A0A8u, 0x38809802u, 0x7FE4FB78u },
    { 0x1A0ACu, 0x3C840001u, 0x38604F0Fu },
    { 0x1A0B0u, 0x4800C071u, 0x4800C089u },
    { 0x1A0B8u, 0x7FE4FB78u, 0x806100A8u },
    { 0x1A0BCu, 0x38604F0Fu, 0x48000C31u },
    { 0x1A0C0u, 0x4800C079u, 0x38210090u },
    { 0x1A0C4u, 0x80410014u, 0x80010008u },
    { 0x1A0C8u, 0x38210090u, 0x7C0803A6u },
    { 0x1A0CCu, 0x80010008u, 0x83E1FFFCu },
    { 0x1A0D0u, 0x7C0803A6u, 0x4E800020u },
    { 0x1A0D4u, 0x83E1FFFCu, 0x60000000u },
    { 0x1A0D8u, 0x4E800020u, 0x60000000u },
};

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_files_async_record_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    word_patch_fork(fork, "Files", "async record", sha_in_override ? sha_in_override : FILES_ASYNCREC_IN_SHA256,
                    sha_out_override ? sha_out_override : FILES_ASYNCREC_OUT_SHA256, asyncrec_words,
                    N_WORDS(asyncrec_words));
}
#endif

static void apply_files_async_record_release(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                             const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    apply_word_patch(work, v, files, n_files, FILES_PATH, "Files", "async record", FILES_ASYNCREC_IN_SHA256,
                     FILES_ASYNCREC_OUT_SHA256, asyncrec_words, N_WORDS(asyncrec_words));
}

/* ------------------------------------------------------------------ files_allocate_count (F-64, Allocate slack count).
 * AllocateCommon asks FSStreamAllocate for what the caller wants plus the slack (physical minus logical size,
 * S64 at 136(r1)), gets the growth of the PHYSICAL size back and takes the slack off that count again, so
 * Allocate and AllocContig on a file whose last block is not full report -34 and too small a count although
 * the space was given. Two words: the low word of the slack is set to 0 after the request used it (r4 is 0:
 * this point is reached only by the beq at code+0x140F4; the high word is always 0), and the next load takes
 * the same pointer from r5, because r7 is no longer loaded here. After files_async_record_release. A second
 * run leaves the library as it is. */
#define FILES_ALLOCCOUNT_OUT_SHA256 "30c3e5cc2f3a565157f0c44411160d2ece6813f273893b340c4a6eedba4bac2c"

static const ch_word_patch alloccount_words[] = {
    { 0x140F0u, 0x2C040000u, 0x2C040000u }, /* cmpwi r4,0 (context) */
    { 0x140F4u, 0x41820008u, 0x41820008u }, /* beq 0x140FC (context) */
    { 0x140FCu, 0x80A1003Cu, 0x80A1003Cu }, /* lwz r5,60(r1) (context) */
    { 0x14104u, 0x80E1003Cu, 0x9081008Cu }, /* lwz r7,60(r1) -> stw r4,140(r1) */
    { 0x14108u, 0x81070008u, 0x81050008u }, /* lwz r8,8(r7) -> lwz r8,8(r5) */
    { 0x14168u, 0x39010088u, 0x39010088u }, /* addi r8,r1,136: the later subtraction reads the slack (context) */
    { 0x1416Cu, 0x80E80004u, 0x80E80004u }, /* lwz r7,4(r8) (context) */
};

/* word_patch_fork for an op whose second run leaves the library as it is: the exact result is accepted. */
static void word_patch_fork_once(ch_buf *fork, const char *name, const char *tag, const char *sha_in,
                                 const char *sha_out, const ch_word_patch *w, size_t n)
{
    char sha[65];

    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_out) == 0)
        return;
    word_patch_fork(fork, name, tag, sha_in, sha_out, w, n);
}

static void files_allocate_count_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    word_patch_fork_once(fork, "Files", "Allocate slack count", sha_in, sha_out, alloccount_words,
                         N_WORDS(alloccount_words));
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_files_allocate_count_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    files_allocate_count_fork(fork, sha_in_override ? sha_in_override : FILES_ASYNCREC_OUT_SHA256,
                              sha_out_override ? sha_out_override : FILES_ALLOCCOUNT_OUT_SHA256);
}
#endif

static void apply_files_allocate_count(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in, const ch_hfs_file *files,
                                       size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, FILES_PATH);
    ch_buf fork;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    files_allocate_count_fork(&fork, FILES_ASYNCREC_OUT_SHA256, FILES_ALLOCCOUNT_OUT_SHA256);
    pad_to_physical(&fork, ent->d_py_len, "Files");
    ch_hfs_write_fork(v, work, ent->d_exts, fork.p, fork.len);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ lists_missing_cell_length (F-67).
 * _eLGetCell (code+0x2274) stored 0 in *dataLen for a cell that does not exist. System 7.5.5 leaves *dataLen and
 * the buffer as they are (measured, 68K and PowerPC), and ResEdit's "Create New Resource" relies on that: in an
 * empty file it took the 0 for a free cell, added no row and created nothing. That one store goes; the assert
 * before it and an existing empty cell (length 0) stay. A second run leaves the library as it is. */
#define LISTS_PATH ":System Libraries:Lists"
#define LISTS_CELLLEN_IN_SHA256 "77833f6b8ddc52413bfcb93cd5aac80c06fccbde80d32a0f51385aa71b93f78a"
#define LISTS_CELLLEN_OUT_SHA256 "ba39e027fe2bc88da825fa0ac67954745852cfe3b90e97bc120229b785bce31e"

static const ch_word_patch cellen_words[] = {
    { 0x22F4u, 0x4800006Cu, 0x4800006Cu }, /* b 0x2360: the path of the missing cell (context) */
    { 0x2360u, 0x8061006Cu, 0x8061006Cu }, /* lwz r3,108(r1): dataLen (context) */
    { 0x2364u, 0x38800000u, 0x38800000u }, /* li r4,0 (context) */
    { 0x2368u, 0xB0830000u, 0x60000000u }, /* sth r4,0(r3) -> nop */
    { 0x236Cu, 0x38210050u, 0x38210050u }, /* addi r1,r1,80 (context) */
};

static void lists_cell_length_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    word_patch_fork_once(fork, "Lists", "missing cell length", sha_in, sha_out, cellen_words, N_WORDS(cellen_words));
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_lists_cell_length_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    lists_cell_length_fork(fork, sha_in_override ? sha_in_override : LISTS_CELLLEN_IN_SHA256,
                           sha_out_override ? sha_out_override : LISTS_CELLLEN_OUT_SHA256);
}
#endif

static void apply_lists_missing_cell_length(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                            const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, LISTS_PATH);
    ch_buf fork;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    lists_cell_length_fork(&fork, LISTS_CELLLEN_IN_SHA256, LISTS_CELLLEN_OUT_SHA256);
    pad_to_physical(&fork, ent->d_py_len, "Lists");
    ch_hfs_write_fork(v, work, ent->d_exts, fork.p, fork.len);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ lists_last_click_glue
 * (FBB-24: 68K calls with structure results). LLastClick returns a Cell through a hidden result
 * pointer; Lists exports LLastClick_TrapTableGlue for the 68K binding, but that routine returned
 * (h << 16) | (v | 0xFFFF). It returns the stored Cell unchanged now. After lists_missing_cell_length.
 * A second run leaves the library as it is. */
#define LISTS_LASTCLICK_OUT_SHA256 "d0a0c105e9f4d42f974183bb373d3f6d910f1efdb92403809346c5b2894394a0"

static const ch_word_patch lastclick_words[] = {
    { 0x7B4Cu, 0x90810040u, 0x90810040u }, /* stw r4,64(r1): the Cell (context) */
    { 0x7B68u, 0x90C10048u, 0x90C10048u }, /* stw r6,72(r1): the value it built (context) */
    { 0x7B6Cu, 0x80610048u, 0x80610040u }, /* lwz r3,72(r1) -> lwz r3,64(r1) */
    { 0x7B70u, 0x38210050u, 0x38210050u }, /* addi r1,r1,80 (context) */
};

static void lists_last_click_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    word_patch_fork_once(fork, "Lists", "LLastClick glue", sha_in, sha_out, lastclick_words,
                         N_WORDS(lastclick_words));
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_lists_last_click_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    lists_last_click_fork(fork, sha_in_override ? sha_in_override : LISTS_CELLLEN_OUT_SHA256,
                          sha_out_override ? sha_out_override : LISTS_LASTCLICK_OUT_SHA256);
}
#endif

static void apply_lists_last_click_glue(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                        const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, LISTS_PATH);
    ch_buf fork;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    lists_last_click_fork(&fork, LISTS_CELLLEN_OUT_SHA256, LISTS_LASTCLICK_OUT_SHA256);
    pad_to_physical(&fork, ent->d_py_len, "Lists");
    ch_hfs_write_fork(v, work, ent->d_exts, fork.p, fork.len);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ intermediatelibs_struct_results
 * (FBB-24: 68K calls with structure results). Mixed Mode passes no result pointer, so three 68K
 * calls must not reach the native routine directly:
 *   ListsDIL imports LLastClick_TrapTableGlue instead of LLastClick;
 *   TextEditDIL imports TEGetPoint_TrapTableGlue instead of TEGetPoint;
 *   TextUtilsDIL gets a glue of its own for FindScriptRun (TextUtils exports none): a code section and a
 *   transition vector in the DIL's data, and slot 3 of its table points at that vector.
 * The three containers grow, so they are written anew at the end of the data fork and the cfrg members
 * point there; every other container stays where it is. A second run leaves the bundle as it is. */
#define INTERMEDIATE_STRUCT_DATA_IN_SHA256 "a7c8c977e4e69ca67af6c183e61e7ee33ba8c25394579da31bd525a3ca2d1610"
#define INTERMEDIATE_STRUCT_RSRC_IN_SHA256 "8f13be9457945674e4a7726eb6e476baa0c2282fec9c1c76fce6ad27be9a3dcb"
#define INTERMEDIATE_STRUCT_DATA_OUT_SHA256 "64b7622f4815872c16a4f3b5152a604a1a525475ddc367ea2f7f9486f47d5e05"
#define INTERMEDIATE_STRUCT_RSRC_OUT_SHA256 "240a3ec2eb304f3c1fb50ba09ffbf199cc5e56f137ae324cbf90c415e99e327d"

#define DIL_HDR 40u          /* PEF container header */
#define DIL_SEC 28u          /* section header */
#define DIL_LDR_HDR 56u      /* loader header */
#define DIL_LDR_LIB 24u      /* imported library entry */
#define DIL_SLOT_FINDSCRIPT 3u
#define DIL_TEXTUTILS_DATA 160u /* 40 slots */

/* FindScriptRun(textPtr, textLen, VAR lenUsed) as Mixed Mode calls it (procInfo 0xFE0): the native routine
 * takes the address of its 2-byte result first; the result goes back in the low half of r3. r2 is the DIL's
 * data section; the word at 160 is the imported TextUtils vector. */
static const uint32_t find_script_run_glue[19] = {
    0x7C0802A6u, /* mflr r0 */
    0x90010008u, /* stw r0,8(r1) */
    0x9421FFC0u, /* stwu r1,-64(r1) */
    0x7CA62B78u, /* mr r6,r5: lenUsed */
    0x7C852378u, /* mr r5,r4: textLen */
    0x7C641B78u, /* mr r4,r3: textPtr */
    0x38610038u, /* addi r3,r1,56: the result */
    0x818200A0u, /* lwz r12,160(r2): FindScriptRun */
    0x90410014u, /* stw r2,20(r1) */
    0x800C0000u, /* lwz r0,0(r12) */
    0x804C0004u, /* lwz r2,4(r12) */
    0x7C0903A6u, /* mtctr r0 */
    0x4E800421u, /* bctrl */
    0x80410014u, /* lwz r2,20(r1) */
    0xA0610038u, /* lhz r3,56(r1): script and variant */
    0x38210040u, /* addi r1,r1,64 */
    0x80010008u, /* lwz r0,8(r1) */
    0x7C0803A6u, /* mtlr r0 */
    0x4E800020u  /* blr */
};

/* The loader section of a two-section DIL (data, then loader at the end of the container). */
static void dil_loader(const uint8_t *c, size_t len, const char *label, size_t *off, size_t *n)
{
    uint32_t lo, ln;

    if (len < DIL_HDR + 2u * DIL_SEC || memcmp(c, "Joy!peffpwpc", 12) != 0 || ch_rd16(c + 32) != 2 ||
        ch_rd16(c + 34) != 1 || c[DIL_HDR + DIL_SEC + 24] != 4)
        ch_die("%s: not the expected PEF container", label);
    ln = ch_rd32(c + DIL_HDR + DIL_SEC + 16);
    lo = ch_rd32(c + DIL_HDR + DIL_SEC + 20);
    if (lo > len || ln != len - lo || ln < DIL_LDR_HDR)
        ch_die("%s: the loader section is not the end of the container", label);
    *off = lo;
    *n = ln;
}

/* The import-symbol word of `name`, as an offset into the loader section; checks the table bounds. */
static size_t dil_find_import(const uint8_t *ld, size_t n, const char *name, const char *label)
{
    uint32_t nlib = ch_rd32(ld + 24), nsym = ch_rd32(ld + 28), str = ch_rd32(ld + 40), hash = ch_rd32(ld + 44);
    size_t base, want = strlen(name) + 1u;
    uint32_t i;

    base = DIL_LDR_HDR + (size_t)DIL_LDR_LIB * nlib;
    if (nlib > 16u || nsym > 4096u || base + 4u * (size_t)nsym > n || str > hash || hash > n)
        ch_die("%s: the loader tables run past the section", label);
    for (i = 0; i < nsym; i++) {
        size_t at = (size_t)str + (ch_rd32(ld + base + 4u * (size_t)i) & 0x00FFFFFFu);
        if (at + want <= (size_t)hash && memcmp(ld + at, name, want) == 0)
            return base + 4u * (size_t)i;
    }
    ch_die("%s does not import %s", label, name);
}

/* The container with the import `name` renamed to `new_name`: the new string goes at the end of the loader
 * strings (the old one stays, unused), the export hash tables after it move. */
static void dil_rename_import(const uint8_t *c, size_t len, const char *name, const char *new_name,
                              const char *label, ch_buf *out)
{
    size_t lo, n, word, start = out->len, hash, strings;
    uint32_t cls;
    ch_buf ld;

    dil_loader(c, len, label, &lo, &n);
    word = dil_find_import(c + lo, n, name, label);
    hash = ch_rd32(c + lo + 44);
    strings = ch_rd32(c + lo + 40);
    cls = ch_rd32(c + lo + word) & 0xFF000000u;
    ch_buf_init(&ld);
    ch_buf_put(&ld, c + lo, hash);
    ch_buf_put(&ld, new_name, strlen(new_name) + 1u);
    ch_buf_align(&ld, 4);
    ch_wr32(ld.p + 44, (uint32_t)ld.len);
    ch_wr32(ld.p + word, cls | (uint32_t)(hash - strings));
    ch_buf_put(&ld, c + lo + hash, n - hash);
    ch_buf_put(out, c, lo);
    ch_wr32(out->p + start + DIL_HDR + DIL_SEC + 16, (uint32_t)ld.len);
    ch_buf_put(out, ld.p, ld.len);
    ch_buf_free(&ld);
}

/* TextUtilsDIL with the FindScriptRun glue: section 0 code, 1 data, 2 loader. Data word 40 takes the import
 * that slot 3 had, words 41 and 42 are the glue's transition vector, and slot 3 points at it. */
static void dil_find_script_run(const uint8_t *c, size_t len, const char *label, ch_buf *out)
{
    static const uint8_t zero_pidata[3] = { 0x00, 0x81, 0x20 }; /* 160 zero bytes */
    const size_t code_len = sizeof find_script_run_glue, data_len = DIL_TEXTUTILS_DATA + 12u;
    size_t lo, n, start = out->len, code_off, data_off, ld_off, word;
    uint32_t relo, str, nrel, first, count, k;
    ch_buf ld;

    dil_loader(c, len, label, &lo, &n);
    if (ch_rd32(c + DIL_HDR + 8) != DIL_TEXTUTILS_DATA || ch_rd32(c + DIL_HDR + 12) != DIL_TEXTUTILS_DATA ||
        ch_rd32(c + DIL_HDR + 16) != sizeof zero_pidata || c[DIL_HDR + 24] != 2 ||
        (size_t)ch_rd32(c + DIL_HDR + 20) + sizeof zero_pidata > len ||
        memcmp(c + ch_rd32(c + DIL_HDR + 20), zero_pidata, sizeof zero_pidata) != 0)
        ch_die("%s: unexpected data section", label);
    word = dil_find_import(c + lo, n, "FindScriptRun", label);
    relo = ch_rd32(c + lo + 36);
    str = ch_rd32(c + lo + 40);
    /* one relocation header, directly after the import symbols */
    k = (uint32_t)(DIL_LDR_HDR + DIL_LDR_LIB * ch_rd32(c + lo + 24) + 4u * ch_rd32(c + lo + 28));
    if (ch_rd32(c + lo + 32) != 1u || (size_t)k + 12u > n || relo != k + 12u || relo > str)
        ch_die("%s: unexpected relocation tables", label);
    count = ch_rd32(c + lo + k + 4);
    first = ch_rd32(c + lo + k + 8);
    nrel = (str - relo) / 2u;
    /* SmSetSectD(0), then one SmByImport per slot: slot 3 is the fifth instruction */
    if (ch_rd16(c + lo + k) != 0u || first != 0u || count != nrel || count != DIL_TEXTUTILS_DATA / 4u + 1u ||
        ch_rd16(c + lo + relo) != 0x6400u ||
        (uint32_t)ch_rd16(c + lo + relo + 2u * (DIL_SLOT_FINDSCRIPT + 1u)) !=
            0x6000u + (uint32_t)((word - DIL_LDR_HDR - DIL_LDR_LIB * ch_rd32(c + lo + 24)) / 4u))
        ch_die("%s: unexpected relocations", label);

    ch_buf_init(&ld);
    ch_buf_put(&ld, c + lo, str);
    ch_wr16(ld.p + k, 1u);                                                /* relocates section 1 */
    ch_wr32(ld.p + k + 4, count + 2u);
    ch_wr16(ld.p + relo, 0x6401u);                                        /* SmSetSectD(1) */
    ch_wr16(ld.p + relo + 2u * (DIL_SLOT_FINDSCRIPT + 1u), 0x4200u);      /* slot 3: plus the data section */
    ch_buf_u16(&ld, ch_rd16(c + lo + relo + 2u * (DIL_SLOT_FINDSCRIPT + 1u))); /* word 40: FindScriptRun */
    ch_buf_u16(&ld, 0x4600u);                                             /* words 41, 42: a transition vector */
    ch_wr32(ld.p + 40, str + 4u);
    ch_wr32(ld.p + 44, ch_rd32(c + lo + 44) + 4u);
    ch_buf_put(&ld, c + lo + str, n - str);
    /* the exported table (ProcPtrData) is in section 1 now */
    {
        uint32_t exports = ch_rd32(ld.p + 52), hash = ch_rd32(ld.p + 44), power = ch_rd32(ld.p + 48);
        size_t sym = (size_t)hash + 4u * ((size_t)1u << (power & 15u)) + 4u * (size_t)exports;
        if (exports != 1u || power != 0u || sym + 10u > ld.len || ch_rd16(ld.p + sym + 8) != 0u)
            ch_die("%s: unexpected export table", label);
        ch_wr16(ld.p + sym + 8, 1u);
    }

    code_off = (DIL_HDR + 3u * DIL_SEC + 15u) & ~(size_t)15u;
    data_off = (code_off + code_len + 15u) & ~(size_t)15u;
    ld_off = (data_off + data_len + 15u) & ~(size_t)15u;
    ch_buf_put(out, c, DIL_HDR);
    ch_wr16(out->p + start + 32, 3u);
    ch_wr16(out->p + start + 34, 2u);
    /* code: name, address, total, unpacked, packed, offset, kind 0, share 4 (all processes), alignment 2^4 */
    ch_buf_u32(out, 0xFFFFFFFFu);
    ch_buf_u32(out, 0);
    ch_buf_u32(out, (uint32_t)code_len);
    ch_buf_u32(out, (uint32_t)code_len);
    ch_buf_u32(out, (uint32_t)code_len);
    ch_buf_u32(out, (uint32_t)code_off);
    ch_buf_u32(out, 0x00040400u);
    /* data: kind 1 (not packed), share 1 (per process), alignment 2^3, as before */
    ch_buf_u32(out, 0xFFFFFFFFu);
    ch_buf_u32(out, 0);
    ch_buf_u32(out, (uint32_t)data_len);
    ch_buf_u32(out, (uint32_t)data_len);
    ch_buf_u32(out, (uint32_t)data_len);
    ch_buf_u32(out, (uint32_t)data_off);
    ch_buf_u32(out, 0x01010300u);
    ch_buf_put(out, c + DIL_HDR + DIL_SEC, DIL_SEC);
    ch_wr32(out->p + start + DIL_HDR + 2u * DIL_SEC + 16, (uint32_t)ld.len);
    ch_wr32(out->p + start + DIL_HDR + 2u * DIL_SEC + 20, (uint32_t)ld_off);
    ch_buf_zero(out, code_off - (out->len - start));
    for (k = 0; k < sizeof find_script_run_glue / 4u; k++)
        ch_buf_u32(out, find_script_run_glue[k]);
    ch_buf_zero(out, data_off - (out->len - start));
    ch_buf_zero(out, data_len);
    ch_wr32(out->p + start + data_off + 4u * DIL_SLOT_FINDSCRIPT, DIL_TEXTUTILS_DATA + 4u);
    ch_buf_zero(out, ld_off - (out->len - start));
    ch_buf_put(out, ld.p, ld.len);
    ch_buf_free(&ld);
}

/* The offset in the resource fork of the cfrg 0 member called `name`. */
static size_t dil_cfrg_member(const uint8_t *r, size_t len, const char *name, const char *file)
{
    uint32_t data_off, map_off, tl, ntypes, i, at, count, k;
    size_t p, want = strlen(name);

    if (len < 16)
        ch_die("%s: the resource fork is too short", file);
    data_off = ch_rd32(r);
    map_off = ch_rd32(r + 4);
    if (map_off > len || len - map_off < 30)
        ch_die("%s: bad resource map", file);
    tl = map_off + ch_rd16(r + map_off + 24);
    if (tl > len || len - tl < 2)
        ch_die("%s: bad resource type list", file);
    ntypes = (ch_rd16(r + tl) + 1u) & 0xFFFFu;
    for (i = 0; i < ntypes; i++) {
        size_t e = (size_t)tl + 2u + 8u * (size_t)i;
        size_t ref;
        if (e + 8u > len || memcmp(r + e, "cfrg", 4) != 0)
            continue;
        ref = (size_t)tl + ch_rd16(r + e + 6);
        if (ref + 12u > len)
            break;
        at = data_off + (ch_rd32(r + ref + 4) & 0x00FFFFFFu);
        if ((size_t)at + 4u + 32u > len)
            break;
        at += 4u;
        count = ch_rd32(r + at + 28);
        p = (size_t)at + 32u;
        for (k = 0; k < count; k++) {
            if (p + 43u > len || p + 43u + r[p + 42] > len || ch_rd16(r + p + 40) < 43u + r[p + 42])
                ch_die("IntermediateLibsBundle: bad cfrg member");
            if (r[p + 42] == want && memcmp(r + p + 43, name, want) == 0)
                return p;
            p += ch_rd16(r + p + 40);
        }
        break;
    }
    ch_die("%s: no cfrg member %s", file, name);
}

/* The data and resource fork of the bundle, both forks changed or neither. */
static void struct_results_forks(ch_buf *data, ch_buf *rsrc, const char *data_in, const char *data_out,
                                 const char *rsrc_in, const char *rsrc_out)
{
    static const struct {
        const char *member, *name, *glue;
    } dils[3] = {
        { "ListsDIL", "LLastClick", "LLastClick_TrapTableGlue" },
        { "TextEditDIL", "TEGetPoint", "TEGetPoint_TrapTableGlue" },
        { "TextUtilsDIL", "FindScriptRun", NULL },
    };
    char dsha[65], rsha[65];
    ch_buf next;
    size_t k;

    ch_sha256_hex(data->p, data->len, dsha);
    ch_sha256_hex(rsrc->p, rsrc->len, rsha);
    if (strcmp(dsha, data_out) == 0 && strcmp(rsha, rsrc_out) == 0)
        return;
    if (strcmp(dsha, data_in) != 0 || strcmp(rsha, rsrc_in) != 0)
        ch_die("IntermediateLibsBundle is not the known input; refusing the structure result patch");
    ch_buf_init(&next);
    ch_buf_put(&next, data->p, data->len);
    for (k = 0; k < 3; k++) {
        size_t m = dil_cfrg_member(rsrc->p, rsrc->len, dils[k].member, "IntermediateLibsBundle");
        uint32_t off = ch_rd32(rsrc->p + m + 24), len = ch_rd32(rsrc->p + m + 28), at;

        if (off > data->len || len > data->len - off)
            ch_die("%s: the cfrg member lies outside the data fork", dils[k].member);
        ch_buf_align(&next, 16);
        at = (uint32_t)next.len;
        if (dils[k].glue)
            dil_rename_import(data->p + off, len, dils[k].name, dils[k].glue, dils[k].member, &next);
        else
            dil_find_script_run(data->p + off, len, dils[k].member, &next);
        ch_wr32(rsrc->p + m + 24, at);
        ch_wr32(rsrc->p + m + 28, (uint32_t)next.len - at);
    }
    ch_buf_free(data);
    *data = next;
    if (data_out[0]) {
        ch_sha256_hex(data->p, data->len, dsha);
        ch_sha256_hex(rsrc->p, rsrc->len, rsha);
        if (strcmp(dsha, data_out) != 0 || strcmp(rsha, rsrc_out) != 0)
            ch_die("the structure result patch result is not the expected bytes");
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_struct_results_patch(ch_buf *data, ch_buf *rsrc, const char *data_in, const char *data_out,
                                          const char *rsrc_in, const char *rsrc_out)
{
    struct_results_forks(data, rsrc, data_in ? data_in : INTERMEDIATE_STRUCT_DATA_IN_SHA256,
                         data_out ? data_out : INTERMEDIATE_STRUCT_DATA_OUT_SHA256,
                         rsrc_in ? rsrc_in : INTERMEDIATE_STRUCT_RSRC_IN_SHA256,
                         rsrc_out ? rsrc_out : INTERMEDIATE_STRUCT_RSRC_OUT_SHA256);
}
#endif

static void apply_intermediatelibs_struct_results(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                  const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, INTERMEDIATE_LIBS_PATH);
    ch_buf data, rsrc;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &data);
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    struct_results_forks(&data, &rsrc, INTERMEDIATE_STRUCT_DATA_IN_SHA256, INTERMEDIATE_STRUCT_DATA_OUT_SHA256,
                         INTERMEDIATE_STRUCT_RSRC_IN_SHA256, INTERMEDIATE_STRUCT_RSRC_OUT_SHA256);
    pad_to_physical(&rsrc, ent->r_py_len, "IntermediateLibsBundle");
    ch_hfs_write_fork(v, work, ent->r_exts, rsrc.p, rsrc.len);
    install_d_fork(work, v, ent, "IntermediateLibsBundle", &data, ct); /* the data fork grows */
    ch_buf_free(&rsrc);
    ch_buf_free(&data);
}

/* ------------------------------------------------------------------ displays_apply_saved_prefs (F-53).
 * Saved display settings were not applied at the next start. _eDMInstallDisplayManager (DisplayLib) sets byte
 * +37 of the Display Manager globals to 1 (code+0xCEC li r7,1; code+0xCF0 stb r7,37(r6)). While it is 1,
 * DM_InternalMakeDisplaysMatchScrn (+0x12BB0, +0x12D04) throws the saved mode away and skips the gray/colour
 * step. Only DMFinalInit can clear it, and only if byte +150 is 2, which nothing in the library sets.
 * DEVIATION from D11E4: the byte is stored as 0, so the saved "Display Preferences" are applied at start.
 * One word changes; the four around it are checked and left as they are. DisplayLib is a cfrg member of the
 * Displays library's data fork, so the offsets below are relative to the member's code section. */
#define DISPLAYS_PATH ":System Libraries:Displays"
#define DISPLAYS_MEMBER_OFF 0xEE0u
#define DISPLAYS_PREFS_IN_SHA256 "d52a8781822d6617f0190c5cef547b6f185d5d6f4df765e13fad7125146fe9a0"
#define DISPLAYS_PREFS_OUT_SHA256 "33992789388e26a15994291518aa5a9f9e321114e74d8e6c2f5fb4ee14fa82e7"
#define DISPLAYS_PREFS_RSRC_SHA256 "3293b6c8bc7dacd2e2706f12063bb19fb047400de2c07962b4e342990442ecef"

static const ch_word_patch dispprefs_words[] = {
    { 0x00CE8u, 0x80C1004Cu, 0x80C1004Cu },
    { 0x00CECu, 0x38E00001u, 0x38E00000u },
    { 0x00CF0u, 0x98E60025u, 0x98E60025u },
    { 0x00CF4u, 0x48000004u, 0x48000004u },
    { 0x00CF8u, 0x81010048u, 0x81010048u },
};

static void displays_prefs_fork(const ch_buf *old, size_t m_off, size_t m_len, const char *sha_in,
                                const char *sha_out, ch_buf *out)
{
    char sha[65];
    uint32_t code_off, code_len;
    size_t k;

    ch_sha256_hex(old->p, old->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("Displays is not the known input; refusing the saved display settings patch");
    if (m_off + m_len > old->len || m_len < 68)
        ch_die("DisplayLib member runs past the end of the data fork");
    code_off = ch_rd32(old->p + m_off + 40 + 20); /* section-0 container offset */
    code_len = ch_rd32(old->p + m_off + 40 + 16); /* section-0 container length */
    for (k = 0; k < N_WORDS(dispprefs_words); k++) {
        const ch_word_patch *w = &dispprefs_words[k];
        if ((size_t)code_off + w->off + 4 > m_len || w->off + 4u > code_len)
            ch_die("unexpected DisplayLib bytes at code+0x%x (past the code section)", (unsigned)w->off);
        if (ch_rd32(old->p + m_off + code_off + w->off) != w->old_w)
            ch_die("unexpected DisplayLib bytes at code+0x%x", (unsigned)w->off);
    }
    ch_buf_init(out);
    ch_buf_put(out, old->p, old->len);
    for (k = 0; k < N_WORDS(dispprefs_words); k++)
        ch_wr32(out->p + m_off + code_off + dispprefs_words[k].off, dispprefs_words[k].new_w);
    ch_sha256_hex(out->p, out->len, sha);
    if (strcmp(sha, sha_out) != 0)
        ch_die("the saved display settings result is not the expected bytes");
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_displays_prefs_patch(const ch_buf *fork, size_t m_off, size_t m_len,
                                          const char *sha_in_override, const char *sha_out_override, ch_buf *out)
{
    displays_prefs_fork(fork, m_off, m_len, sha_in_override ? sha_in_override : DISPLAYS_PREFS_IN_SHA256,
                        sha_out_override ? sha_out_override : DISPLAYS_PREFS_OUT_SHA256, out);
}
#endif

static void apply_displays_apply_saved_prefs(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                             const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, DISPLAYS_PATH);
    ch_buf old, rsrc, new;
    ch_menus_member *members;
    size_t n_members, i;
    char sha[65];

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    ch_sha256_hex(rsrc.p, rsrc.len, sha);
    if (strcmp(sha, DISPLAYS_PREFS_RSRC_SHA256) != 0)
        ch_die("Displays' resource fork is not the known input; refusing the saved display settings patch");
    n_members = cfrg_members(rsrc.p, rsrc.len, &members);
    for (i = 0; i < n_members && members[i].off != DISPLAYS_MEMBER_OFF; i++)
        ;
    if (i == n_members)
        ch_die("Displays has no DisplayLib cfrg member at 0x%x", (unsigned)DISPLAYS_MEMBER_OFF);
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    displays_prefs_fork(&old, members[i].off, members[i].ln, DISPLAYS_PREFS_IN_SHA256, DISPLAYS_PREFS_OUT_SHA256,
                        &new);
    ch_buf_free(&old);
    ch_buf_free(&rsrc);
    install_d_fork(work, v, ent, "Displays", &new, ct);
    ch_buf_free(&new);
    free(members);
}

/* ------------------------------------------------------------------ quickdrawtext_narrow_glyphs (F-56).
 * Text drawn over its background (srcOr) was garbled on 2- and 4-bit screens; copy mode was correct. A 1-bit
 * glyph at most 8 pixels wide has ONE byte per row; TBMonoTo1 and TBMonoTo8 (QuickdrawText) have a branch for
 * that, TBMonoTo2And4 has none, so its four drawing routines read a halfword and advance by 2: rows 1, 3, 5,
 * ... and then the next glyph's bytes.
 * DEVIATION from D11E4: the four routines are replaced by our own leaf routines inside their old space (the
 * traceback tables stay). Each takes the same arguments (r3 destination, r4 source, r5 row bytes, r6 shift,
 * r7 rows) and reads the glyph width where TBMonoTo2And4 keeps it (112(r1) on entry; it is their only caller):
 * for a width of 8 or less it reads one byte per row into the upper half of the halfword and advances by 1.
 * No read beyond the last row. The old code is checked by the file's hash and is not copied here. */
#define QDTEXT_PATH ":System Libraries:QuickdrawText"
#define QDTEXT_CODE_OFF 0xB30u
#define QDTEXT_IN_SHA256 "fd36bf042f5d66f0f0c7fe16155b3346fe305a8efc5ece7f604c497d41b6be9b"
#define QDTEXT_OUT_SHA256 "c5ac9c87e20ed9e84e4d1b5372407fd3691f7bc04a40d0c853eec411cf0c627d"

static const uint32_t qdtext_new_words[] = {
    0x2C070000u, 0x4C810020u, 0x81010070u, 0x7CE903A6u, 0x28880008u, 0x41850014u,
    0x89240000u, 0x38840001u, 0x5529402Eu, 0x4800000Cu, 0xA1240000u, 0x38840002u,
    0x7D293430u, 0x8142FFF8u, 0x814A0000u, 0x814A0000u, 0x552BCDFCu, 0x552C0DFCu,
    0x7D6A5A2Eu, 0x7D8A622Eu, 0x556B801Eu, 0x7D6B6214u, 0x80030000u, 0x7C005B78u,
    0x90030000u, 0x7C632A14u, 0x4200FFACu, 0x4E800020u, 0x2C070000u, 0x4C810020u,
    0x81010070u, 0x7CE903A6u, 0x28880008u, 0x41850014u, 0x89240000u, 0x38840001u,
    0x5529402Eu, 0x4800000Cu, 0xA1240000u, 0x38840002u, 0x5529801Eu, 0x7D293430u,
    0x8142FFF8u, 0x814A0000u, 0x814A0000u, 0x552B4DFCu, 0x552C8DFCu, 0x7D6A5A2Eu,
    0x7D8A622Eu, 0x556B801Eu, 0x7D6B6214u, 0x80030000u, 0x7C005B78u, 0x90030000u,
    0x552BCDFCu, 0x552C0DFCu, 0x7D6A5A2Eu, 0x7D8A622Eu, 0x556B801Eu, 0x7D6B6214u,
    0x80030004u, 0x7C005B78u, 0x90030004u, 0x7C632A14u, 0x4200FF84u, 0x4E800020u,
    0x2C070000u, 0x4C810020u, 0x81010070u, 0x7CE903A6u, 0x28880008u, 0x41850014u,
    0x89240000u, 0x38840001u, 0x5529402Eu, 0x4800000Cu, 0xA1240000u, 0x38840002u,
    0x7D293430u, 0x8142FFF8u, 0x814A0000u, 0x814A0004u, 0x552BD5BAu, 0x7D6A582Eu,
    0x80030000u, 0x7C005B78u, 0x90030000u, 0x552B15BAu, 0x7D6A582Eu, 0x80030004u,
    0x7C005B78u, 0x90030004u, 0x7C632A14u, 0x4200FFA8u, 0x4E800020u, 0x2C070000u,
    0x4C810020u, 0x81010070u, 0x7CE903A6u, 0x28880008u, 0x41850014u, 0x89240000u,
    0x38840001u, 0x5529402Eu, 0x4800000Cu, 0xA1240000u, 0x38840002u, 0x5529801Eu,
    0x7D293430u, 0x8142FFF8u, 0x814A0000u, 0x814A0004u, 0x552B55BAu, 0x7D6A582Eu,
    0x80030000u, 0x7C005B78u, 0x90030000u, 0x552B95BAu, 0x7D6A582Eu, 0x80030004u,
    0x7C005B78u, 0x90030004u, 0x552BD5BAu, 0x7D6A582Eu, 0x80030008u, 0x7C005B78u,
    0x90030008u, 0x552B15BAu, 0x7D6A582Eu, 0x8003000Cu, 0x7C005B78u, 0x9003000Cu,
    0x7C632A14u, 0x4200FF7Cu, 0x4E800020u,
};

static const struct {
    uint32_t off, len, first_old, new_at, new_n; /* code offset, old length, first old word, part of the array */
} qdtext_routines[] = {
    { 0x31F8u, 0x00C8u, 0x9421FFC0u,   0u,  28u }, /* WordFast2 */
    { 0x3088u, 0x0150u, 0x9421FFB0u,  28u,  38u }, /* BigWordFast2 */
    { 0x3B3Cu, 0x00DCu, 0x9421FFC0u,  66u,  29u }, /* WordFast4 */
    { 0x39B4u, 0x0168u, 0x9421FFC0u,  95u,  40u }, /* BigWordFast4 */
};

static void qdtext_fork(const ch_buf *old, const char *sha_in, const char *sha_out, ch_buf *out)
{
    char sha[65];
    size_t r;
    uint32_t i;

    ch_sha256_hex(old->p, old->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("QuickdrawText is not the known input; refusing the narrow glyph patch");
    for (r = 0; r < N_WORDS(qdtext_routines); r++) {
        size_t at = QDTEXT_CODE_OFF + qdtext_routines[r].off, len = qdtext_routines[r].len;
        if (at + len + 4 > old->len || ch_rd32(old->p + at) != qdtext_routines[r].first_old ||
            ch_rd32(old->p + at + len - 4) != 0x4E800020u /* blr */ || ch_rd32(old->p + at + len) != 0)
            ch_die("unexpected QuickdrawText bytes at code+0x%x", (unsigned)qdtext_routines[r].off);
    }
    ch_buf_init(out);
    ch_buf_put(out, old->p, old->len);
    for (r = 0; r < N_WORDS(qdtext_routines); r++) {
        uint8_t *p = out->p + QDTEXT_CODE_OFF + qdtext_routines[r].off;
        for (i = 0; i < qdtext_routines[r].len / 4u; i++)
            ch_wr32(p + 4u * i, i < qdtext_routines[r].new_n ? qdtext_new_words[qdtext_routines[r].new_at + i]
                                                           : 0x60000000u /* nop */);
    }
    ch_sha256_hex(out->p, out->len, sha);
    if (strcmp(sha, sha_out) != 0)
        ch_die("the narrow glyph result is not the expected bytes");
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_qdtext_patch(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                  ch_buf *out)
{
    qdtext_fork(fork, sha_in_override ? sha_in_override : QDTEXT_IN_SHA256,
                sha_out_override ? sha_out_override : QDTEXT_OUT_SHA256, out);
}
#endif

static void apply_quickdrawtext_narrow_glyphs(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                              const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, QDTEXT_PATH);
    ch_buf old, new;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    qdtext_fork(&old, QDTEXT_IN_SHA256, QDTEXT_OUT_SHA256, &new);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "QuickdrawText", &new, ct);
    ch_buf_free(&new);
}

/* ------------------------------------------------------------------ theme_bw_picture_lists (F-57).
 * Below 8 bits buttons, check boxes, arrows, the close box and corners were white. Each 'pxm#' list of a theme
 * has a depth limit at +14 (8 in all of them): below it AppearanceBundle draws the list's black-and-white
 * bitmaps, from it on the colour pictures. In "Default Theme" 86 of 92 lists, in "Z Theme" 26 of 100, have
 * blank bitmaps only.
 * DEVIATION from D11E4: in exactly those lists the limit is 1, so the pictures are drawn at every depth. Lists
 * with a real bitmap stay as they are. Layout: flags u32 (bit 0: one mask for all), rect, depth u16, limit
 * u16, 6 bytes, count u16 at +22, then from +24 the masks, the bitmaps and the pictures. */
#define THEME_DEFAULT_PATH ":Themes:Default Theme"
#define THEME_Z_PATH ":Themes:Z Theme"
#define THEME_OLD_LIMIT 8u
#define THEME_NEW_LIMIT 1u

typedef struct {
    const char *sha_in, *sha_out;
} theme_pin;

/* A theme is known by its resource fork's own content: the bytes up to the end of its resource map. The bytes
 * after the map are not used and must be zero, so their number does not matter. It differs by where the disk
 * comes from: "Default Theme" of D11E4 is 109,467 bytes long (the Power Patcher copies it like that from the
 * release), the same file on the B2 disk the developer images start from has 1,125 zero bytes more. */
static const theme_pin theme_default_pins[] = {
    { "df0e6cdcea3c0bf28225963301c46137310caa132007e2c88727d85e666a9965",
      "a91241f774d3d2621ed56639c8835f870c63f266ce4c91a20c941d6acf44061b" },
};
static const theme_pin theme_z_pins[] = {
    { "ea6542161df3c757e5a90ad89776677d168377a0c1ad0773c45a3a1eb01e8be7",
      "a39176240e7a56e39caf38ad8a56732311a6ad406858f9a022a041100d787f3c" },
};
#define THEME_DEFAULT_LISTS 86u
#define THEME_Z_LISTS 26u

/* The used part of the resource fork p[0..len): up to the end of its resource map. Zero bytes may follow. */
static size_t theme_used_length(const uint8_t *p, size_t len)
{
    uint32_t map_off, map_len;
    size_t i;

    if (len < 16)
        ch_die("theme resource fork is too short");
    map_off = ch_rd32(p + 4);
    map_len = ch_rd32(p + 12);
    if (map_off > len || map_len > len - map_off)
        ch_die("theme resource map is out of range");
    for (i = (size_t)map_off + map_len; i < len; i++)
        if (p[i] != 0)
            ch_die("theme fork has data after its resource map");
    return (size_t)map_off + map_len;
}

/* Set the limit of every all-blank list of the resource fork p[0..len) in place; returns how many. */
static unsigned theme_limit_blank_lists(uint8_t *p, size_t len)
{
    uint32_t data_off, map_off, map_len, type_list, n_types, t, k;
    unsigned changed = 0;
    const uint8_t *map;

    if (len < 16)
        ch_die("theme resource fork is too short");
    data_off = ch_rd32(p);
    map_off = ch_rd32(p + 4);
    map_len = ch_rd32(p + 12);
    if (map_off > len || map_len > len - map_off || map_len < 30 || data_off > len)
        ch_die("theme resource map is out of range");
    map = p + map_off;
    type_list = ch_rd16(map + 24);
    if (type_list + 2u > map_len)
        ch_die("theme resource type list is out of range");
    n_types = (ch_rd16(map + type_list) + 1u) & 0xFFFFu;
    for (t = 0; t < n_types; t++) {
        const uint8_t *te;
        uint32_t n_res, refs;
        if (type_list + 2u + 8u * (t + 1u) > map_len)
            ch_die("theme resource type list is out of range");
        te = map + type_list + 2u + 8u * t;
        if (ch_rd32(te) != 0x70786D23u /* 'pxm#' */)
            continue;
        n_res = ch_rd16(te + 4) + 1u;
        refs = type_list + ch_rd16(te + 6);
        for (k = 0; k < n_res; k++) {
            const uint8_t *re;
            uint8_t *d;
            uint32_t at, n, w, h, count, masks, row, first, size, i;
            if (refs + 12u * (k + 1u) > map_len)
                ch_die("theme reference list is out of range");
            re = map + refs + 12u * k;
            at = data_off + (ch_rd32(re + 4) & 0xFFFFFFu);
            if ((re[4] & 1u) != 0 || at > len || len - at < 4)
                ch_die("theme 'pxm#' resource is compressed or out of range");
            n = ch_rd32(p + at);
            if (n < 24 || n > len - at - 4)
                ch_die("theme 'pxm#' resource runs past the fork");
            d = p + at + 4;
            h = (uint32_t)(ch_rd16(d + 8) - ch_rd16(d + 4)) & 0xFFFFu;
            w = (uint32_t)(ch_rd16(d + 10) - ch_rd16(d + 6)) & 0xFFFFu;
            count = ch_rd16(d + 22);
            masks = (d[3] & 1u) != 0 ? 1u : count;
            if (w > 1024u || h > 1024u || count > 1024u)
                ch_die("theme 'pxm#' list has an impossible size");
            row = (w + 15u) / 16u * 2u;
            first = 24u + row * h * masks; /* the black-and-white bitmaps */
            size = row * h * count;
            if (first > n || size > n - first)
                ch_die("theme 'pxm#' list is shorter than its bitmaps");
            for (i = 0; i < size && d[first + i] == 0; i++)
                ;
            if (i != size || ch_rd16(d + 14) != THEME_OLD_LIMIT)
                continue;
            d[14] = 0;
            d[15] = THEME_NEW_LIMIT;
            changed++;
        }
    }
    return changed;
}

static void theme_fork(const ch_buf *old, const theme_pin *pins, size_t n_pins, unsigned want, const char *name,
                       ch_buf *out)
{
    char sha[65];
    size_t i;
    unsigned changed;
    size_t used = theme_used_length(old->p, old->len);

    ch_sha256_hex(old->p, used, sha);
    for (i = 0; i < n_pins && strcmp(sha, pins[i].sha_in) != 0; i++)
        ;
    if (i == n_pins)
        ch_die("%s is not the known input; refusing the theme picture list patch", name);
    ch_buf_init(out);
    ch_buf_put(out, old->p, old->len);
    changed = theme_limit_blank_lists(out->p, out->len);
    if (changed != want)
        ch_die("%s: %u picture lists with blank bitmaps, expected %u", name, changed, want);
    ch_sha256_hex(out->p, used, sha); /* the patch changes bytes in place: the map stays where it was */
    if (strcmp(sha, pins[i].sha_out) != 0)
        ch_die("the theme picture list result is not the expected bytes");
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_theme_patch(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                 unsigned want, int z_theme, ch_buf *out)
{
    theme_pin pin;
    if (sha_in_override) {
        pin.sha_in = sha_in_override;
        pin.sha_out = sha_out_override;
        theme_fork(fork, &pin, 1, want, "theme", out);
    } else if (z_theme) {
        theme_fork(fork, theme_z_pins, N_WORDS(theme_z_pins), THEME_Z_LISTS, "Z Theme", out);
    } else {
        theme_fork(fork, theme_default_pins, N_WORDS(theme_default_pins), THEME_DEFAULT_LISTS, "Default Theme", out);
    }
}
#endif

static void install_theme(ch_buf *work, ch_hfs *v, const ch_hfs_file *ent, const theme_pin *pins, size_t n_pins,
                          unsigned want, const char *name)
{
    ch_buf old, new;

    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &old);
    theme_fork(&old, pins, n_pins, want, name, &new);
    ch_buf_free(&old);
    pad_to_physical(&new, ent->r_py_len, name); /* the length stays; no catalog change */
    ch_hfs_write_fork(v, work, ent->r_exts, new.p, new.len);
    ch_buf_free(&new);
}

static void apply_theme_bw_picture_lists(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                         const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    install_theme(work, v, ch_hfs_find(files, n_files, THEME_DEFAULT_PATH), theme_default_pins,
                  N_WORDS(theme_default_pins), THEME_DEFAULT_LISTS, "Default Theme");
    install_theme(work, v, ch_hfs_find(files, n_files, THEME_Z_PATH), theme_z_pins, N_WORDS(theme_z_pins),
                  THEME_Z_LISTS, "Z Theme");
}

/* ------------------------------------------------------------------ themes_default_menu_scroll_arrows
 * A menu that is taller than the screen scrolls, and Menus reserves a strip at the top or bottom for the scroll arrow
 * (SetupMenuScrolling: 16 pixels, plus what is left over after whole rows are fitted, so 16 to 33 pixels). The arrow is
 * drawn by AppearanceMenu::DrawScrollArrow: DrawLayout(layout 0x100 for the first-level menu, 0x101 for a submenu,
 * the whole menu rect, part 1 = up, part 2 = down, flags 2). DrawLayout (AppearanceUtil) draws only the layout elements
 * whose mask has the bit of the part (parts 1 and 2 are bits 1 and 2, so masks 0x2 and 0x4), whose required flags are
 * all in the flags and none of whose excluded flags are in them. The 'layo' 0x100 and 0x101 of "Default Theme" have
 * elements with the masks 0x100 and 0x300 only (border, background, tear-off), so the arrow call drew nothing and the
 * strip stayed empty. ("Z Theme" 0x101 has two such elements, but with its own art, a pole and a flame, which does not
 * fit; its 0x100 has none.)
 * DEVIATION from D11E4: both layouts get seven more header entries and two more elements, appended at the end:
 *   entries (1-based, after the old n): n+1 the middle between left and right (kind 2); n+2 and n+3 that middle minus 5
 *   and plus 6 (the 11 pixel wide glyph); n+4 and n+5 the menu top plus 5 and plus 11; n+6 and n+7 the menu bottom minus
 *   11 and minus 5. Element A: mask 0x2 (part 1, up), no required and no excluded flags, the rectangle top+5 to top+11
 *   by middle-5 to middle+6, a 'pxm#' of the new id 7234. Element B: mask 0x4 (part 2, down), bottom-11 to bottom-5,
 *   the 'pxm#' 7235. The old header entries keep their numbers, the old elements keep their bytes and their order; only
 *   the counts (+6 of the resource, the u16 before the elements) change. So the parts that AppearanceMenu asks for
 *   besides the arrows (8, 9 and 6) select exactly the same elements as before.
 * The glyph is the 11 x 6 triangle that CoreMenu's own DrawScrollArrow draws, redrawn here from our own words as two
 * 'pxm#' lists of one black picture each (depth 2, the colour table 7105 of Apple's own 9 x 5 triangle, which maps pixel
 * value 0 to black), mask = bitmap = the triangle. No Apple picture data is copied.
 * The rectangle given to DrawScrollArrow is the whole menu rect (Menus offsets it to 0,0), not the strip, so the strip's
 * own height (which depends on the rows) is not known to a layout: the arrow sits in the 16 pixels at the menu edge that
 * are the strip's guaranteed part, 5 pixels from the edge and from the strip's inner side there; at most 17 pixels of
 * spare background lie behind it.
 * GetThemeData (AppearanceMain) does not call GetResource: it searches two tables linearly, 'tdat' 0 (in AppearanceBundle:
 * the standard ids) and 'tdat' 1 (in the theme: its own pictures), 16 byte entries counted from the resource size, and a
 * picture that has no entry gives a null handle, which DrawPart skips without an error. So 'tdat' 1 gets two more entries
 * ('pxm#' 7234 and 7235, physical id the same, flags 0 as in the neighbours); the table is not sorted and has no fixed size.
 * The fork is rebuilt (resources keep their order; the two layouts move and grow by 192 bytes each, 'tdat' 1 grows by 32,
 * two 76 byte resources and two 12 byte references are added; 592 bytes more in all) into the 1,125 zero bytes that follow the map
 * of "Default Theme" in D11E4's image, so the fork keeps its length and no catalog entry changes. The unchanged parse
 * must reproduce the old map byte for byte before anything is edited. */
#define TARROW_ID_UP 7234
#define TARROW_ID_DOWN 7235
#define TARROW_CLUT 7105
#define TARROW_N_ENT 7u
#define TARROW_MAX_RES 4096u
#define TARROW_MAX_TYPES 64u
#define TARROW_PXM_LEN 72u
#define TARROW_REL 0x4000 /* + i: the (1-based) header entry n+1+i */

typedef struct {
    uint32_t type;
    uint16_t name;
    int16_t id;
    uint8_t attr;
    uint32_t handle;
    uint32_t off, len; /* in the data section: the 4 byte length is at off */
    const uint8_t *data;
    const uint8_t *new_data; /* NULL: unchanged */
    uint32_t new_len;
} tarrow_res;

typedef struct {
    uint32_t type, first, count;
} tarrow_type;

typedef struct {
    const char *sha_in, *sha_out;
    const char *sha_layo[2];      /* the old 'layo' 0x100 and 0x101 */
    const char *sha_new_layo[2];  /* the new ones; NULL = not checked (test forks) */
    const char *sha_pxm[2];       /* the new 'pxm#' lists up, down; NULL = not checked */
    const char *sha_tdat[2];      /* the old and the new 'tdat' 1; NULL = not checked */
} tarrow_pins;

static const tarrow_pins tarrow_real = {
    /* the used part, as theme_bw_picture_lists leaves it, and the used part of the result */
    "a91241f774d3d2621ed56639c8835f870c63f266ce4c91a20c941d6acf44061b",
    "c674aa787bfbda7ad0d38745f69c3657e1885786ed7ac185b87b4b4fad8f0ce7",
    { "f5ef917ed9917b7c583d6006613a52e2507f332985119fa3e1c11c8ad5af7caf", "e4e644cc76b25b55d2aca8a86794214f43f1e098d5bd2091e9e60d524592ea21" },
    { "b319ad573b16fc9f12424501a3d1f6b74d4f348c45ed347a430b034903e999f2",
      "79c812950c216c3926a196c98567619dbe38998386979237b96319556b62d2ff" },
    { "86f995d054f33fcc8b39d2891c39ca2717cf791b1f85cad3ecea437f77fc6d91",
      "2b36597523ca1f593c25e3a601bfb36416d8b95d2d1dd89d4adc46df0229ddb5" },
    { "11954843f771751c441f05e3b3465d99322e628d752f22ca740c7c7722214492", "5fb4befdd0568a7513d74ddcac03a05a49744866193ddec3b1496f65bb1cc078" },
};

/* entries: kind, offset, boundary a, snap type, snap amount, boundary b */
static const int16_t tarrow_ent[TARROW_N_ENT][6] = {
    { 2, 0, -2, 0, 0, -4 },                   /* middle of left and right */
    { 0, -5, TARROW_REL + 0, 0, 0, 0 },       /* glyph left */
    { 0, 6, TARROW_REL + 0, 0, 0, 0 },        /* glyph right */
    { 0, 5, -1, 0, 0, 0 },                    /* top + 5 */
    { 0, 11, -1, 0, 0, 0 },                   /* top + 11 */
    { 0, -11, -3, 0, 0, 0 },                  /* bottom - 11 */
    { 0, -5, -3, 0, 0, 0 },                   /* bottom - 5 */
};
/* elements: mask, top, left, bottom, right, picture id */
static const int16_t tarrow_el[2][6] = {
    { 2, TARROW_REL + 3, TARROW_REL + 1, TARROW_REL + 4, TARROW_REL + 2, TARROW_ID_UP },
    { 4, TARROW_REL + 5, TARROW_REL + 1, TARROW_REL + 6, TARROW_REL + 2, TARROW_ID_DOWN },
};
static const uint16_t tarrow_tri[6] = { 0xFFE0u, 0x7FC0u, 0x3F80u, 0x1F00u, 0x0E00u, 0x0400u }; /* pointing down */

static void tarrow_make_pxm(uint8_t *o, int up)
{
    unsigned y;

    memset(o, 0, TARROW_PXM_LEN);
    ch_wr16(o + 8, 6);                       /* rect 0, 0, 6, 11 */
    ch_wr16(o + 10, 11);
    ch_wr16(o + 12, 2);                      /* depth of the picture */
    ch_wr16(o + 14, 1);                      /* colour pictures from depth 1 on */
    ch_wr16(o + 20, (uint16_t)TARROW_CLUT);
    ch_wr16(o + 22, 1);
    for (y = 0; y < 6; y++) {
        uint16_t row = tarrow_tri[up ? 5 - y : y];
        ch_wr16(o + 24 + 2 * y, row);        /* mask */
        ch_wr16(o + 36 + 2 * y, row);        /* black and white bitmap */
    }                                        /* the 24 bytes of the picture stay 0 = black */
}

static int16_t tarrow_ref(int16_t v, unsigned n)
{
    return v >= TARROW_REL ? (int16_t)(n + 1u + (unsigned)(v - TARROW_REL)) : v;
}

/* the new 'layo': the old header entries, the 7 new ones, count + 2, the old elements, the 2 new ones */
static void tarrow_new_layo(const uint8_t *old, uint32_t len, const char *what, ch_buf *out)
{
    uint32_t n, count, i, at;

    if (len < 10)
        ch_die("%s: 'layo' is too short", what);
    n = ch_rd16(old + 6);
    if (8u + 16u * n + 2u > len)
        ch_die("%s: 'layo' header table runs past the resource", what);
    count = ch_rd16(old + 8 + 16 * n);
    if (len != 8u + 16u * n + 2u + 40u * count)
        ch_die("%s: 'layo' is not %u header entries and %u elements long", what, n, count);
    if (n + TARROW_N_ENT > 0x7FFEu || count + 2u > 0xFFFFu)
        ch_die("%s: 'layo' is too large to grow", what);
    for (i = 0; i < count; i++)
        if ((ch_rd32(old + 8 + 16 * n + 2 + 40 * i + 8) & 6u) != 0)
            ch_die("%s: 'layo' already has an element for the scroll arrows (parts 1 and 2)", what);
    ch_buf_init(out);
    ch_buf_put(out, old, 8u + 16u * n);
    ch_wr16(out->p + 6, (uint16_t)(n + TARROW_N_ENT));
    for (i = 0; i < TARROW_N_ENT; i++) {
        unsigned k;
        for (k = 0; k < 6; k++)
            ch_buf_u16(out, (uint16_t)tarrow_ref(tarrow_ent[i][k], n));
        ch_buf_u16(out, 0);
        ch_buf_u16(out, 0);
    }
    ch_buf_u16(out, (uint16_t)(count + 2u));
    ch_buf_put(out, old + 8 + 16 * n + 2, 40u * count);
    at = (uint32_t)out->len;
    for (i = 0; i < 2; i++) {
        ch_buf_u32(out, 0);                  /* required flags */
        ch_buf_u32(out, 0);                  /* excluded flags */
        ch_buf_u32(out, (uint32_t)tarrow_el[i][0]);
        ch_buf_u16(out, (uint16_t)tarrow_ref(tarrow_el[i][1], n));
        ch_buf_u16(out, (uint16_t)tarrow_ref(tarrow_el[i][2], n));
        ch_buf_u16(out, (uint16_t)tarrow_ref(tarrow_el[i][3], n));
        ch_buf_u16(out, (uint16_t)tarrow_ref(tarrow_el[i][4], n));
        ch_buf_u32(out, 0);
        ch_buf_u32(out, 0x70786D23u);        /* 'pxm#' */
        ch_buf_u16(out, (uint16_t)tarrow_el[i][5]);
        ch_buf_u16(out, 1);                  /* draw state 1, as Apple's menu pieces */
        ch_buf_u32(out, 0);
        ch_buf_u32(out, 0);
    }
    if (out->len != at + 80u)
        ch_die("%s: internal error, the new elements are not 80 bytes", what);
}

static void tarrow_check_sha(const uint8_t *p, size_t n, const char *want, const char *what)
{
    char sha[65];

    if (want == NULL)
        return;
    ch_sha256_hex(p, n, sha);
    if (strcmp(sha, want) != 0)
        ch_die("%s is not the expected bytes (%s)", what, sha);
}

/* Writes the data section and the map of `items` (in map order; types[t] has counts[t] of them): the resources that have
 * `data` keep their order by old offset, the ones without come last. The map header words 0..15 are the fork's header
 * (the caller sets the sizes), 16..27 are copied from `map`; names are copied from map + nname. */
static void tarrow_serialise(const uint8_t *map, uint32_t nname, uint32_t map_len, uint32_t nt, const tarrow_type *types,
                             const uint32_t *counts, const tarrow_res *items, size_t n_items, ch_buf *data, ch_buf *mp)
{
    size_t *ord = (size_t *)malloc((n_items + 1u) * sizeof *ord);
    uint32_t *newoff = (uint32_t *)calloc(n_items + 1u, sizeof *newoff);
    size_t b, c, m = 0;
    uint32_t t, refoff;

    if (ord == NULL || newoff == NULL)
        ch_die("out of memory");
    ch_buf_init(data);
    for (b = 0; b < n_items; b++)
        if (items[b].data != NULL)
            ord[m++] = b;
    for (b = 1; b < m; b++) { /* insertion sort by old offset */
        size_t cur = ord[b];
        for (c = b; c > 0 && items[ord[c - 1]].off > items[cur].off; c--)
            ord[c] = ord[c - 1];
        ord[c] = cur;
    }
    for (b = 0; b < m; b++) {
        const tarrow_res *r = &items[ord[b]];
        newoff[ord[b]] = (uint32_t)data->len;
        ch_buf_u32(data, r->new_data != NULL ? r->new_len : r->len);
        ch_buf_put(data, r->new_data != NULL ? r->new_data : r->data, r->new_data != NULL ? r->new_len : r->len);
    }
    for (b = 0; b < n_items; b++)
        if (items[b].data == NULL) {
            newoff[b] = (uint32_t)data->len;
            ch_buf_u32(data, items[b].new_len);
            ch_buf_put(data, items[b].new_data, items[b].new_len);
        }
    ch_buf_init(mp);
    ch_buf_zero(mp, 28);
    memcpy(mp->p + 16, map + 16, 12);
    ch_buf_u16(mp, (uint16_t)(nt - 1u));
    refoff = 2u + 8u * nt;
    for (t = 0; t < nt; t++) {
        ch_buf_u32(mp, types[t].type);
        ch_buf_u16(mp, (uint16_t)(counts[t] - 1u));
        ch_buf_u16(mp, (uint16_t)refoff);
        refoff += 12u * counts[t];
    }
    for (b = 0; b < n_items; b++) {
        ch_buf_u16(mp, (uint16_t)items[b].id);
        ch_buf_u16(mp, items[b].name);
        ch_buf_u32(mp, ((uint32_t)items[b].attr << 24) | newoff[b]);
        ch_buf_u32(mp, items[b].handle);
    }
    ch_wr16(mp->p + 26, (uint16_t)mp->len);
    ch_buf_put(mp, map + nname, map_len - nname);
    ch_wr32(mp->p + 8, (uint32_t)data->len);
    ch_wr32(mp->p + 12, (uint32_t)mp->len);
    ch_wr32(mp->p + 0, 256u);
    ch_wr32(mp->p + 4, 256u + (uint32_t)data->len);
    free(ord);
    free(newoff);
}


/* 'tdat' 1: entries of 16 bytes (type, logical id, physical id, flags, 6 bytes of 0). Returns it plus the two arrows. */
static int tarrow_tdat_has(const uint8_t *p, uint32_t len, uint32_t type, int id)
{
    uint32_t i;

    for (i = 0; i + 16u <= len; i += 16u)
        if (ch_rd32(p + i) == type && (int16_t)ch_rd16(p + i + 4) == id)
            return 1;
    return 0;
}

static void tarrow_tdat(const uint8_t *old, uint32_t len, const tarrow_pins *pins, ch_buf *out)
{
    unsigned a;

    if (len % 16u != 0 || len == 0 || len / 16u > 0x7FF0u)
        ch_die("'tdat' 1 is not a table of 16 byte entries");
    tarrow_check_sha(old, len, pins->sha_tdat[0], "'tdat' 1");
    if (!tarrow_tdat_has(old, len, 0x636C7574u, TARROW_CLUT))
        ch_die("'tdat' 1 has no entry for the colour table of the scroll arrows");
    for (a = 0; a < 2; a++)
        if (tarrow_tdat_has(old, len, 0x70786D23u, a ? TARROW_ID_DOWN : TARROW_ID_UP))
            ch_die("'tdat' 1 already has an entry for a scroll arrow picture");
    ch_buf_init(out);
    ch_buf_put(out, old, len);
    for (a = 0; a < 2; a++) {
        ch_buf_u32(out, 0x70786D23u);        /* 'pxm#' */
        ch_buf_u16(out, (uint16_t)(a ? TARROW_ID_DOWN : TARROW_ID_UP));
        ch_buf_u16(out, (uint16_t)(a ? TARROW_ID_DOWN : TARROW_ID_UP)); /* physical id = logical id */
        ch_buf_u32(out, 0);                  /* flags 0 like the neighbours, pad */
        ch_buf_u32(out, 0);                  /* handle slot */
    }
    tarrow_check_sha(out->p, out->len, pins->sha_tdat[1], "the new 'tdat' 1");
}

/* out is as long as old where the result fits into that, else room bytes (the fork's allocation). */
static void theme_arrows_fork(const ch_buf *old, const tarrow_pins *pins, size_t room, ch_buf *out)
{
    const uint8_t *p = old->p;
    size_t len = old->len, i, k, nres = 0;
    uint32_t data_off, map_off, data_len, map_len, tl, nt, t, nname;
    const uint8_t *map;
    tarrow_res *res, *all;
    tarrow_type types[TARROW_MAX_TYPES];
    uint32_t counts[TARROW_MAX_TYPES], ncounts[TARROW_MAX_TYPES];
    ch_buf newdata, newmap, chk_data, chk_map, lay[2];
    uint8_t pxm[2][TARROW_PXM_LEN];
    int found[2] = { -1, -1 };
    int pxm_type = -1, tdat = -1;
    ch_buf tdat_new;
    size_t at = 0, a;
    char sha[65];

    ch_sha256_hex(p, theme_used_length(p, len), sha);
    if (strcmp(sha, pins->sha_in) != 0)
        ch_die("Default Theme is not the known input; refusing the scroll arrow patch");
    if (len < 256)
        ch_die("theme resource fork is too short");
    data_off = ch_rd32(p);
    map_off = ch_rd32(p + 4);
    data_len = ch_rd32(p + 8);
    map_len = ch_rd32(p + 12);
    if (data_off != 256u || map_off != data_off + data_len || map_len < 30u || map_off > len || map_len > len - map_off)
        ch_die("theme resource header is not the known layout");
    map = p + map_off;
    tl = ch_rd16(map + 24);
    nname = ch_rd16(map + 26);
    if (tl != 28u || nname > map_len)
        ch_die("theme resource map is not the known layout");
    nt = (ch_rd16(map + tl) + 1u) & 0xFFFFu;
    if (nt > TARROW_MAX_TYPES || tl + 2u + 8u * nt > map_len)
        ch_die("theme resource type list is out of range");
    res = (tarrow_res *)calloc(TARROW_MAX_RES + 2u, sizeof *res);
    all = (tarrow_res *)calloc(TARROW_MAX_RES + 2u, sizeof *all);
    if (res == NULL || all == NULL)
        ch_die("out of memory");
    for (t = 0; t < nt; t++) {
        const uint8_t *te = map + tl + 2 + 8 * t;
        uint32_t cnt = ch_rd16(te + 4) + 1u, refs = tl + ch_rd16(te + 6);

        types[t].type = ch_rd32(te);
        types[t].first = (uint32_t)nres;
        types[t].count = cnt;
        counts[t] = cnt;
        if (types[t].type == 0x70786D23u)
            pxm_type = (int)t;
        if (refs + 12u * cnt > nname || nres + cnt > TARROW_MAX_RES)
            ch_die("theme reference list is out of range");
        for (k = 0; k < cnt; k++) {
            const uint8_t *re = map + refs + 12 * k;
            tarrow_res *r = &res[nres++];
            uint32_t off24 = ch_rd32(re + 4) & 0xFFFFFFu;

            r->type = types[t].type;
            r->id = (int16_t)ch_rd16(re);
            r->name = ch_rd16(re + 2);
            r->attr = re[4];
            r->handle = ch_rd32(re + 8);
            r->off = off24;
            if ((r->attr & 1u) != 0)
                ch_die("theme resource is compressed");
            if (off24 > data_len || data_len - off24 < 4u)
                ch_die("theme resource is out of range");
            r->len = ch_rd32(p + data_off + off24);
            if (r->len > data_len - off24 - 4u)
                ch_die("theme resource runs past the data section");
            r->data = p + data_off + off24 + 4u;
            if (r->type == 0x74646174u && r->id == 1) {
                if (tdat >= 0)
                    ch_die("theme has two 'tdat' 1");
                tdat = (int)(nres - 1u);
            }
            if (r->type == 0x6C61796Fu && (r->id == 0x100 || r->id == 0x101)) {
                if (found[r->id - 0x100] >= 0)
                    ch_die("theme has two 'layo' with the same id");
                found[r->id - 0x100] = (int)(nres - 1u);
            }
        }
    }
    if (pxm_type < 0 || found[0] < 0 || found[1] < 0)
        ch_die("theme has no 'pxm#' type or no 'layo' 0x100 / 0x101");
    if (tdat < 0)
        ch_die("theme has no 'tdat' 1 (the table GetThemeData searches for the theme's own pictures)");
    for (i = 0; i < nres; i++)
        if (res[i].type == 0x70786D23u && (res[i].id == TARROW_ID_UP || res[i].id == TARROW_ID_DOWN))
            ch_die("theme already has a 'pxm#' with the id of a scroll arrow");
    /* the unchanged parse must give back the data section and the map byte for byte */
    tarrow_serialise(map, nname, map_len, nt, types, counts, res, nres, &chk_data, &chk_map);
    if (chk_data.len != data_len || memcmp(chk_data.p, p + data_off, data_len) != 0 || chk_map.len != map_len ||
        memcmp(chk_map.p + 16, map + 16, map_len - 16u) != 0 || memcmp(chk_map.p, p, 16) != 0)
        ch_die("theme resource fork is not in the layout the scroll arrow patch rebuilds");
    ch_buf_free(&chk_data);
    ch_buf_free(&chk_map);
    /* the new resources */
    for (i = 0; i < 2; i++) {
        tarrow_res *r = &res[found[i]];

        tarrow_check_sha(r->data, r->len, pins->sha_layo[i], i ? "layo 0x101" : "layo 0x100");
        tarrow_new_layo(r->data, r->len, i ? "layo 0x101" : "layo 0x100", &lay[i]);
        tarrow_check_sha(lay[i].p, lay[i].len, pins->sha_new_layo[i], i ? "the new layo 0x101" : "the new layo 0x100");
        r->new_data = lay[i].p;
        r->new_len = (uint32_t)lay[i].len;
    }
    /* GetThemeData finds a picture only through a 16 byte entry of a 'tdat' table (type, id, physical id, flags, pad,
     * handle slot): 'tdat' 0 of AppearanceBundle for the standard ids, 'tdat' 1 of the theme for its own. The two new
     * pictures need entries, and so does the colour table they use. */
    tarrow_tdat(res[tdat].data, res[tdat].len, pins, &tdat_new);
    res[tdat].new_data = tdat_new.p;
    res[tdat].new_len = (uint32_t)tdat_new.len;
    tarrow_make_pxm(pxm[0], 1);
    tarrow_make_pxm(pxm[1], 0);
    tarrow_check_sha(pxm[0], TARROW_PXM_LEN, pins->sha_pxm[0], "the new 'pxm#' 7234 (up)");
    tarrow_check_sha(pxm[1], TARROW_PXM_LEN, pins->sha_pxm[1], "the new 'pxm#' 7235 (down)");
    for (t = 0; t < nt; t++) {
        ncounts[t] = counts[t] + ((int)t == pxm_type ? 2u : 0u);
        for (a = 0; a < counts[t]; a++)
            all[at++] = res[types[t].first + a];
        if ((int)t == pxm_type)
            for (a = 0; a < 2; a++) {
                tarrow_res *r = &all[at++];
                r->type = 0x70786D23u;
                r->id = (int16_t)(a ? TARROW_ID_DOWN : TARROW_ID_UP);
                r->name = 0xFFFFu;
                r->attr = res[types[t].first].attr;
                r->new_data = pxm[a];
                r->new_len = TARROW_PXM_LEN;
            }
    }
    tarrow_serialise(map, nname, map_len, nt, types, ncounts, all, at, &newdata, &newmap);
    ch_buf_init(out);
    ch_buf_put(out, p, 256);
    ch_wr32(out->p + 4, 256u + (uint32_t)newdata.len);
    ch_wr32(out->p + 8, (uint32_t)newdata.len);
    ch_wr32(out->p + 12, (uint32_t)newmap.len);
    ch_buf_put(out, newdata.p, newdata.len);
    ch_buf_put(out, newmap.p, newmap.len);
    if (out->len > len && out->len > room)
        ch_die("the scroll arrow patch needs %lu bytes more than the fork has room for",
               (unsigned long)(out->len - (room > len ? room : len)));
    ch_sha256_hex(out->p, out->len, sha);
    if (pins->sha_out != NULL && strcmp(sha, pins->sha_out) != 0)
        ch_die("the scroll arrow result is not the expected bytes (%s)", sha);
    ch_buf_zero(out, (out->len > len ? room : len) - out->len);
    ch_buf_free(&newdata);
    ch_buf_free(&newmap);
    ch_buf_free(&lay[0]);
    ch_buf_free(&lay[1]);
    ch_buf_free(&tdat_new);
    free(res);
    free(all);
}

#ifdef GOLDENPATCH_RSRC_TEST
/* pins == NULL: the real ones. Otherwise sha_in/sha_out and the four resource pins are those of a test fork. */
void ch_stage4b_test_theme_arrows(const ch_buf *fork, const char *sha_in, const char *sha_out, const char *const *sha_layo,
                                  size_t room, ch_buf *out)
{
    tarrow_pins pins;

    if (sha_in == NULL) {
        theme_arrows_fork(fork, &tarrow_real, room, out);
        return;
    }
    memset(&pins, 0, sizeof pins);
    pins.sha_in = sha_in;
    pins.sha_out = sha_out;
    if (sha_layo != NULL) {
        pins.sha_layo[0] = sha_layo[0];
        pins.sha_layo[1] = sha_layo[1];
    }
    theme_arrows_fork(fork, &pins, room, out);
}
#endif

static void apply_themes_default_menu_scroll_arrows(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                    const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, THEME_DEFAULT_PATH);
    ch_buf old, new;
    uint32_t length;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &old);
    theme_arrows_fork(&old, &tarrow_real, ent->r_py_len, &new);
    ch_buf_free(&old);
    length = (uint32_t)new.len;
    pad_to_physical(&new, ent->r_py_len, "Default Theme");
    ch_hfs_write_fork(v, work, ent->r_exts, new.p, new.len);
    ch_buf_free(&new);
    if (length != ent->r_lg_len) { /* a fork without the spare bytes: its new length goes into the catalog */
        size_t rec = (size_t)ent->leaf_node * 512u + ent->data_off;

        if (rec + 40u > ct->len)
            ch_die("catalog record runs past the end of the catalog fork");
        ch_wr32(ct->p + rec + 36u, length);
        ch_hfs_write_fork(v, work, v->ct_exts, ct->p, ct->len);
    }
}

/* ------------------------------------------------------------------ appearancebundle_frame_rings (F-57).
 * In black and white (1 bit) pop-ups and push buttons had no frame. FrameLoop (AppearanceBundle) draws the
 * SECOND ring description of a 'frme' resource at depth 1, and that description has 0 rings in all 76 frames
 * of "Default Theme" (one frame of "Z Theme" has rings there).
 * DEVIATION from D11E4: at depth 1 the second description is used only when its ring count (+6) is not 0,
 * else the colour rings. Twelve words at code+0xA554, rewritten in place; r12 holds the first description
 * and r10 the ring size there. */
#define APPBUNDLE_PATH ":System Libraries:AppearanceBundle"
#define APPBUNDLE_FRAME_IN_SHA256 "bfc41aef9f81b736597a9ebe93c64bb98a5c5b3ab8ad4d320cac003cb8961122"
#define APPBUNDLE_FRAME_OUT_SHA256 "e03b7132b838e64d259d87b175455f67141e37a38eae52d3aa3418369e71ba68"
#define APPBUNDLE_CODE_OFF 0x1950u

static const ch_word_patch frame_words[] = {
    { 0x0A554u, 0xA06100FAu, 0xA06100FAu },
    { 0x0A558u, 0x2F830001u, 0x2F830001u },
    { 0x0A55Cu, 0x409E0028u, 0x409E0028u },
    { 0x0A560u, 0x8081005Cu, 0xA10C0006u },
    { 0x0A564u, 0x38840008u, 0x7D0A41D6u },
    { 0x0A568u, 0x38840000u, 0x7C8C4214u },
    { 0x0A56Cu, 0x80A1005Cu, 0xA0A4000Eu },
    { 0x0A570u, 0xA1050006u, 0x2F850000u },
    { 0x0A574u, 0x80C10058u, 0x419E0010u },
    { 0x0A578u, 0x7D0641D6u, 0x38840008u },
    { 0x0A57Cu, 0x7C844214u, 0x9081005Cu },
    { 0x0A580u, 0x9081005Cu, 0x60000000u },
};

static void frame_fork(const ch_buf *old, const char *sha_in, const char *sha_out, ch_buf *out)
{
    char sha[65];
    size_t k;

    ch_sha256_hex(old->p, old->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("AppearanceBundle is not the known input; refusing the frame ring patch");
    for (k = 0; k < N_WORDS(frame_words); k++)
        if (APPBUNDLE_CODE_OFF + (size_t)frame_words[k].off + 4 > old->len ||
            ch_rd32(old->p + APPBUNDLE_CODE_OFF + frame_words[k].off) != frame_words[k].old_w)
            ch_die("unexpected AppearanceBundle bytes at code+0x%x", (unsigned)frame_words[k].off);
    ch_buf_init(out);
    ch_buf_put(out, old->p, old->len);
    for (k = 0; k < N_WORDS(frame_words); k++)
        ch_wr32(out->p + APPBUNDLE_CODE_OFF + frame_words[k].off, frame_words[k].new_w);
    ch_sha256_hex(out->p, out->len, sha);
    if (strcmp(sha, sha_out) != 0)
        ch_die("the frame ring result is not the expected bytes");
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_frame_patch(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                 ch_buf *out)
{
    frame_fork(fork, sha_in_override ? sha_in_override : APPBUNDLE_FRAME_IN_SHA256,
               sha_out_override ? sha_out_override : APPBUNDLE_FRAME_OUT_SHA256, out);
}
#endif

static void apply_appearancebundle_frame_rings(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                               const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, APPBUNDLE_PATH);
    ch_buf old, new;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    frame_fork(&old, APPBUNDLE_FRAME_IN_SHA256, APPBUNDLE_FRAME_OUT_SHA256, &new);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "AppearanceBundle", &new, ct);
    ch_buf_free(&new);
}

/* ------------------------------------------------------------------ quickdraw_clip_row_end (F-59).
 * The routines that draw a row dot by dot through a clip mask wrote one word to the right of a picture whose right
 * edge ends on a word boundary: after the last full store the count of free dots is back at "dots per word", and the
 * code after the loop, meant for a half-filled word, only asks whether that count is above 0. DEVIATION from D11E4:
 * it runs only when a dot has gone into the word since the last full store. 18 routines, in place:
 *  - 12 test "last dot?" after the full store: that branch now goes to the row end.
 *  - SBIdxToAnySlabClip, SBDirToIdxClip: the loop end is written shorter and the tail test compares the count with
 *    dots per word.
 *  - SBDirToBitMapClip, SBDir32To16Clip, SBDir16To32Clip: dots per word is a constant (32, 2, 1).
 *  - SBAntiAliasIndOr16Clip: the same comparison, and the tail takes the mask word of the word it writes (-4 from
 *    the pointer, which has moved on); before, it painted right of the edge or dropped a half-filled last word.
 *  - In the last six, the branch for a width of 0 or less goes to the row end. */
#define QUICKDRAW_CLIP_IN_SHA256 "4d3d8281b8254eb39bc25f2b5de609f54826b2fb5a369453b2ce8619c7f38b69" /* after gqg guard */
#define QUICKDRAW_CLIP_OUT_SHA256 "28476ef8fbb39a5a1fc9a5b7c4ad5ec7f0afecd2f758d49902fa7e8cb82d9e31"

static const ch_word_patch clip_row_words[] = {
    { 0x54D40u, 0x41820010u, 0x41820090u },
    { 0x552BCu, 0x41820010u, 0x41820090u },
    { 0x5583Cu, 0x41820010u, 0x41820090u },
    { 0x55DB8u, 0x41820010u, 0x41820090u },
    { 0x56208u, 0x41820010u, 0x41820090u },
    { 0x566C0u, 0x41820010u, 0x4182008Cu },
    { 0x56B9Cu, 0x419E0010u, 0x419E0090u },
    { 0x573C8u, 0x41800188u, 0x41800210u },
    { 0x57530u, 0x39800001u, 0x3863FFFFu },
    { 0x57534u, 0x7D8C0734u, 0xB06100D0u },
    { 0x57538u, 0x7C6C1810u, 0x2F030000u },
    { 0x5753Cu, 0xB06100D0u, 0x4098FE90u },
    { 0x57540u, 0xA94100D0u, 0x60000000u },
    { 0x57544u, 0x2F0A0000u, 0x60000000u },
    { 0x57548u, 0x41980008u, 0x60000000u },
    { 0x5754Cu, 0x4BFFFE80u, 0x808100C0u },
    { 0x57550u, 0x808100C0u, 0x81810074u },
    { 0x57554u, 0x2F840000u, 0x7F846000u },
    { 0x57558u, 0x409D0080u, 0x409C0080u },
    { 0x57AD0u, 0x419E0010u, 0x419E0090u },
    { 0x57EB0u, 0x418001FCu, 0x41800284u },
    { 0x5808Cu, 0x39800001u, 0x3863FFFFu },
    { 0x58090u, 0x7D8C0734u, 0xB06100E0u },
    { 0x58094u, 0x7C6C1810u, 0x2F030000u },
    { 0x58098u, 0xB06100E0u, 0x4098FE1Cu },
    { 0x5809Cu, 0xA94100E0u, 0x60000000u },
    { 0x580A0u, 0x2F0A0000u, 0x60000000u },
    { 0x580A4u, 0x41980008u, 0x60000000u },
    { 0x580A8u, 0x4BFFFE0Cu, 0x808100D0u },
    { 0x580ACu, 0x808100D0u, 0x81810070u },
    { 0x580B0u, 0x2F840000u, 0x7F846000u },
    { 0x580B4u, 0x409D0080u, 0x409C0080u },
    { 0x58AF4u, 0x419E0010u, 0x419E0090u },
    { 0x59570u, 0x419E0010u, 0x419E0090u },
    { 0x5990Cu, 0x4180023Cu, 0x418002C4u },
    { 0x59B4Cu, 0x2F840000u, 0x2F840020u },
    { 0x59B50u, 0x409D0080u, 0x409C0080u },
    { 0x5A758u, 0x419E0010u, 0x419E0090u },
    { 0x5AA68u, 0x418001A0u, 0x41800228u },
    { 0x5AC0Cu, 0x2F840000u, 0x2F840002u },
    { 0x5AC10u, 0x409D0080u, 0x409C0080u },
    { 0x5B424u, 0x419E0010u, 0x419E0090u },
    { 0x5B720u, 0x41800220u, 0x418002A4u },
    { 0x5B944u, 0x2F840000u, 0x2F840001u },
    { 0x5B948u, 0x409D007Cu, 0x409C007Cu },
    { 0x5D774u, 0x40810184u, 0x408101D0u },
    { 0x5D8E8u, 0x81210080u, 0x2F080000u },
    { 0x5D8ECu, 0x2F090000u, 0x4199FE8Cu },
    { 0x5D8F0u, 0x40990008u, 0x81410078u },
    { 0x5D8F4u, 0x4BFFFE84u, 0x81610044u },
    { 0x5D8F8u, 0x81410078u, 0x7F8A5800u },
    { 0x5D8FCu, 0x2F8A0000u, 0x419E0048u },
    { 0x5D900u, 0x409D0044u, 0x60000000u },
    { 0x5D908u, 0x81670000u, 0x8167FFFCu },
    { 0x5D920u, 0x80660000u, 0x8066FFFCu },
};

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_clip_row_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    word_patch_fork(fork, "Quickdraw", "clip row end", sha_in_override ? sha_in_override : QUICKDRAW_CLIP_IN_SHA256,
                    sha_out_override ? sha_out_override : QUICKDRAW_CLIP_OUT_SHA256, clip_row_words,
                    N_WORDS(clip_row_words));
}
#endif

static void apply_quickdraw_clip_row_end(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                         const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    apply_word_patch(work, v, files, n_files, QUICKDRAW_PATH, "Quickdraw", "clip row end", QUICKDRAW_CLIP_IN_SHA256,
                     QUICKDRAW_CLIP_OUT_SHA256, clip_row_words, N_WORDS(clip_row_words));
}

/* ------------------------------------------------------------------ quickdraw_16to32_left_out_dots (F-61).
 * SBCopyDir16To32Clip (code+0x56310) changed dots that the clip mask leaves out inside a row: the dot drawn before
 * was ORed into them. DEVIATION from D11E4: the word of a left-out dot is now the old destination dot alone. The
 * clear of the word between two dots is a shift by the constant 32, which the compiler turned into a rotate by 0
 * (code+0x5654c); the drawn path does not need the clear. One word. */
#define QUICKDRAW_1632_OUT_SHA256 "b23f8e9e8e05043278fdcb960348797462e2573d625e4415a343779f77848132"

static const ch_word_patch qd1632_words[] = {
    { 0x56630u, 0x7C632378u, 0x7C832378u }, /* or r3,r3,r4 -> mr r3,r4 */
};

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_qd1632_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    word_patch_fork(fork, "Quickdraw", "16 to 32 left-out dots",
                    sha_in_override ? sha_in_override : QUICKDRAW_CLIP_OUT_SHA256,
                    sha_out_override ? sha_out_override : QUICKDRAW_1632_OUT_SHA256, qd1632_words,
                    N_WORDS(qd1632_words));
}
#endif

static void apply_quickdraw_16to32_left_out_dots(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                 const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    apply_word_patch(work, v, files, n_files, QUICKDRAW_PATH, "Quickdraw", "16 to 32 left-out dots",
                     QUICKDRAW_CLIP_OUT_SHA256, QUICKDRAW_1632_OUT_SHA256, qd1632_words, N_WORDS(qd1632_words));
}

#define SOUNDFPI_PATH ":System Libraries:SoundFPI"
#define SOUNDFPI_OWN_SHA256 "0ebe55c2001dbcbe55147ca7f38ea071b88aa101b85f32fecb4a6ab54be05d4a"

/* The data fork of the file at path has the SHA-256 want; otherwise ch_die with why. */
static void require_data_fork(const ch_buf *work, ch_hfs *v, const ch_hfs_file *files, size_t n_files,
                              const char *path, const char *want, const char *why)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, path);
    ch_buf old;
    char sha[65];

    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    ch_buf_free(&old);
    if (strcmp(sha, want) != 0)
        ch_die("%s", why);
}

/* ------------------------------------------------------------------ sound_family_output_info.
 * SoundFamilyServer (code+0x1728) takes messages to the object in the registry's "SoundOutObjectID": word 0 = 0
 * opens the output; any other word 0 is a debugger stop and -50 (code+0x1888..0x18A4). DEVIATION from D11E4:
 * any other word 0 calls the sound plug-in's SoundPlugInSetInfo (record+0x18) in the server's task with
 * word 1 (the selector) and the address of word 2 (the value), and replies with its result. The record is
 * the message's refCon (r1+76); r8 still points at the message contents. The call goes through the
 * fragment's own pointer glue (code+0x1E64), the one InstallPlugIn calls SoundPlugInInit with. D11E4 sound
 * drivers read two arguments only. A third one is there all the same: r5 still holds the address of the
 * received message's control block (r1+60, set at code+0x1814 and not changed up to the call). Our driver
 * uses it for sound input (sound_input_driver.h): the sender's process and reply room are in the block, and
 * the reply pointer and size at r1+164 and r1+168 (104 and 108 bytes from the block; 0 before the call, loaded
 * after it at code+0x18C0) send samples back by value. No further word is needed. */
#define SOUNDFAMILY_PATH ":Hardware Support:SoundFamily"
#define SOUNDFAMILY_IN_SHA256 "5060e30fbe8237a84328f2cae96a28225d109c185d1dfbe6ed5388402575a3a8"
#define SOUNDFAMILY_OUT_SHA256 "cfd5100fade1c1cd1fff73ba6284e90ae849b2e846245da102238cacfdd1bc92"

static const ch_word_patch soundfamily_words[] = {
    { 0x01888u, 0x38A0FFCEu, 0x80C1004Cu }, /* lwz r6,76(r1): the plug-in's record */
    { 0x0188Cu, 0x90A1009Cu, 0x80680004u }, /* lwz r3,4(r8): selector */
    { 0x01890u, 0x8062FFDCu, 0x38880008u }, /* addi r4,r8,8: address of the value */
    { 0x01894u, 0x30630D1Cu, 0x81860018u }, /* lwz r12,24(r6): SoundPlugInSetInfo */
    { 0x01898u, 0x4800026Du, 0x480005CDu }, /* bl the pointer glue */
    { 0x0189Cu, 0x80410014u, 0x80410014u }, /* lwz r2,20(r1) */
    { 0x018A0u, 0x48000018u, 0x9061009Cu }, /* stw r3,156(r1): the reply status */
    { 0x018A4u, 0x48000014u, 0x48000014u }, /* b to the reply */
};

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_sound_family_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    word_patch_fork(fork, "SoundFamily", "sound output setting",
                    sha_in_override ? sha_in_override : SOUNDFAMILY_IN_SHA256,
                    sha_out_override ? sha_out_override : SOUNDFAMILY_OUT_SHA256, soundfamily_words,
                    N_WORDS(soundfamily_words));
}
#endif

static void apply_sound_family_output_info(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                           const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    require_data_fork(work, v, files, n_files, SOUNDFPI_PATH, SOUNDFPI_OWN_SHA256,
                      "SoundFPI is not the project's library; the three sound operations go together");
    apply_word_patch(work, v, files, n_files, SOUNDFAMILY_PATH, "SoundFamily", "sound output setting",
                     SOUNDFAMILY_IN_SHA256, SOUNDFAMILY_OUT_SHA256, soundfamily_words, N_WORDS(soundfamily_words));
}

/* ------------------------------------------------------------------ sound_component_volume.
 * SoundBundle's output device component keeps the main volume ('hvol') in its own storage and drops the mute,
 * so neither reaches the sound chip and the value is gone when the component closes. DEVIATION from D11E4:
 * __SoundComponentGetInfo (code+0xDEF0) reads 'hvol' and 'hmut' with SoundFamilyGetOutputInfo, and
 * __SoundComponentSetInfo (code+0xE454) passes them to SoundFamilySetOutputInfo ('hvol' is still kept at
 * storage+0x38). Both calls are new imports from SoundFPI (our library). Their results are not passed on: a
 * non-zero result of these component routines is a debugger stop, and the read gives the default when it
 * fails. Every other selector runs the unchanged code.
 *
 * SoundBundle's data fork holds two fragments, listed in its 'cfrg' resource: "Sound" (the first 0x28A40 bytes,
 * the one patched) and "SoundLib" behind it. "Sound" grows, so "SoundLib" moves up unchanged and the two cfrg
 * numbers that name the boundary are rewritten.
 *
 * The new code is appended to the code section: four short stubs and two import glues. The data section's new
 * slots are more than 32 KB from the TOC base (data+0x38C), so the glues take two instructions to load one.
 * Stack: r1+116 = the info pointer or value, r1+104 = the component's storage, r1+64 is free in
 * __SoundComponentGetInfo's frame. e340 is a dead word behind the new branch at e33c; it serves as the
 * near target for the conditional branch of the 'hmut' case at e49c. */
#define SOUNDBUNDLE_VOLUME_IN_SHA256 "0d58394c43bb44198c07714e7954ab13246814136c70861e902f7f0a4f8e1477"
#define SOUNDBUNDLE_VOLUME_OUT_SHA256 "89b6d352d9f31c4cb7ec9fd5f1cfbec01ef1fe862e5f79293b3ab4d01ab9c241"
#define SB_TOC 0x38Cu
#define SB_SOUND_LENGTH 0x28A40u /* "Sound": data fork offset 0, this long */
#define SB_LIB_LENGTH 0x930u     /* "SoundLib" behind it */

static void sb_glue(ch_buf *c, uint32_t slot)
{
    uint32_t disp = slot - SB_TOC;

    ch_buf_u32(c, 0x3D820000u | (((disp + 0x8000u) >> 16) & 0xFFFFu)); /* addis r12,r2,hi */
    ch_buf_u32(c, ch_ppc_lwz(12, (int)(disp & 0xFFFFu), 12));
    ch_buf_u32(c, ch_ppc_stw(2, 20, 1));
    ch_buf_u32(c, ch_ppc_lwz(0, 0, 12));
    ch_buf_u32(c, ch_ppc_lwz(2, 4, 12));
    ch_buf_u32(c, 0x7C0903A6u); /* mtctr r0 */
    ch_buf_u32(c, 0x4E800420u); /* bctr */
}

static void sb_selector(ch_buf *c, uint32_t selector)
{
    ch_buf_u32(c, 0x3C600000u | (selector >> 16));     /* lis r3,hi */
    ch_buf_u32(c, 0x60630000u | (selector & 0xFFFFu)); /* ori r3,r3,lo */
}

/* The two places in the cfrg member records that hold (offset, length): each must occur exactly once. */
static void sb_cfrg_set(ch_buf *rsrc, uint32_t offset, uint32_t length, uint32_t new_offset, uint32_t new_length)
{
    size_t i, at = 0, n = 0;

    for (i = 0; i + 8 <= rsrc->len; i += 2) {
        if (ch_rd32(rsrc->p + i) == offset && ch_rd32(rsrc->p + i + 4) == length) {
            at = i;
            n++;
        }
    }
    if (n != 1)
        ch_die("SoundBundle's cfrg resource is not the known one; refusing the sound volume patch");
    ch_wr32(rsrc->p + at, new_offset);
    ch_wr32(rsrc->p + at + 4, new_length);
}

static void sound_component_volume_fork(const ch_buf *old, ch_buf *rsrc, const char *sha_in, const char *sha_out,
                                        ch_buf *out)
{
    ch_buf grown;
    uint32_t sound_length;
    static const struct { uint32_t off, word; } site[] = {
        { 0xE33Cu, 0x81810068u }, { 0xE340u, 0x816C0038u }, { 0xE3C4u, 0x81410074u },
        { 0xE73Cu, 0x81410074u }, { 0xE49Cu, 0x418202D8u },
    };
    ch_buf last, a, b, c;
    uint32_t get_slot = 0, set_slot = 0, code_off, base, s1, s2, s3, s4, gg, gs, at, w;
    char sha[65];
    size_t i;

    ch_sha256_hex(old->p, old->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("SoundBundle is not the known input; refusing the sound volume patch");
    if (old->len != SB_SOUND_LENGTH + SB_LIB_LENGTH)
        ch_die("SoundBundle's data fork is not two known fragments; refusing the sound volume patch");
    ch_pef_loader_last(old->p, SB_SOUND_LENGTH, &last);
    ch_pef_append_import(last.p, last.len, "SoundFPI", "SoundFamilyGetOutputInfo", CH_PEF_TVECT_SYMBOL, 0, &a,
                         &get_slot, NULL);
    ch_pef_append_import(a.p, a.len, "SoundFPI", "SoundFamilySetOutputInfo", CH_PEF_TVECT_SYMBOL, 0, &b,
                         &set_slot, NULL);
    code_off = ch_rd32(b.p + 40 + 20);
    base = ch_rd32(b.p + 40 + 16); /* code section size before the growth */
    for (i = 0; i < sizeof site / sizeof site[0]; i++) {
        if (site[i].off + 4 > base || ch_rd32(b.p + code_off + site[i].off) != site[i].word)
            ch_die("unexpected SoundBundle bytes at code+0x%x", (unsigned)site[i].off);
    }

    s1 = base;            /* 6 words */
    s2 = s1 + 6u * 4u;    /* 9 words */
    s3 = s2 + 9u * 4u;    /* 8 words */
    s4 = s3 + 8u * 4u;    /* 6 words */
    gg = s4 + 6u * 4u;    /* 7 words */
    gs = gg + 7u * 4u;    /* 7 words */
    ch_buf_init(&c);
    at = s1; /* read the volume into *info */
    sb_selector(&c, 0x68766F6Cu); /* 'hvol' */
    ch_buf_u32(&c, ch_ppc_lwz(4, 116, 1));
    ch_buf_u32(&c, ch_ppc_branch(at + 12, gg, 1));
    ch_buf_u32(&c, ch_ppc_lwz(2, 20, 1));
    ch_buf_u32(&c, ch_ppc_branch(at + 20, 0xE3F8u, 0));
    at = s2; /* read the mute into *(short *)info */
    sb_selector(&c, 0x686D7574u); /* 'hmut' */
    ch_buf_u32(&c, ch_ppc_addi(4, 1, 64));
    ch_buf_u32(&c, ch_ppc_branch(at + 12, gg, 1));
    ch_buf_u32(&c, ch_ppc_lwz(2, 20, 1));
    ch_buf_u32(&c, ch_ppc_lwz(3, 64, 1));
    ch_buf_u32(&c, ch_ppc_lwz(4, 116, 1));
    ch_buf_u32(&c, 0xB0640000u); /* sth r3,0(r4) */
    ch_buf_u32(&c, ch_ppc_branch(at + 32, 0xE3F8u, 0));
    at = s3; /* keep the volume as before, then set it */
    ch_buf_u32(&c, ch_ppc_lwz(4, 116, 1));
    ch_buf_u32(&c, ch_ppc_lwz(11, 104, 1));
    ch_buf_u32(&c, ch_ppc_stw(4, 56, 11));
    sb_selector(&c, 0x68766F6Cu);
    ch_buf_u32(&c, ch_ppc_branch(at + 20, gs, 1));
    ch_buf_u32(&c, ch_ppc_lwz(2, 20, 1));
    ch_buf_u32(&c, ch_ppc_branch(at + 28, 0xE774u, 0));
    at = s4; /* set the mute */
    sb_selector(&c, 0x686D7574u);
    ch_buf_u32(&c, ch_ppc_lwz(4, 116, 1));
    ch_buf_u32(&c, ch_ppc_branch(at + 12, gs, 1));
    ch_buf_u32(&c, ch_ppc_lwz(2, 20, 1));
    ch_buf_u32(&c, ch_ppc_branch(at + 20, 0xE774u, 0));
    sb_glue(&c, get_slot);
    sb_glue(&c, set_slot);

    ch_pef_grow_code_section(b.p, b.len, c.p, c.len, &grown, &w);
    if (w != base)
        ch_die("SoundBundle code section grew at an unexpected offset");
    sound_length = ((uint32_t)grown.len + 15u) & ~15u;
    ch_buf_init(out);
    ch_buf_put(out, grown.p, grown.len);
    ch_buf_zero(out, sound_length - grown.len);
    ch_buf_put(out, old->p + SB_SOUND_LENGTH, SB_LIB_LENGTH);
    sb_cfrg_set(rsrc, 0, SB_SOUND_LENGTH, 0, sound_length);
    sb_cfrg_set(rsrc, SB_SOUND_LENGTH, SB_LIB_LENGTH, sound_length, SB_LIB_LENGTH);
    code_off = ch_rd32(out->p + 40 + 20);
    ch_wr32(out->p + code_off + 0xE33Cu, ch_ppc_branch(0xE33Cu, s1, 0));
    ch_wr32(out->p + code_off + 0xE340u, ch_ppc_branch(0xE340u, s4, 0));
    ch_wr32(out->p + code_off + 0xE3C4u, ch_ppc_branch(0xE3C4u, s2, 0));
    ch_wr32(out->p + code_off + 0xE73Cu, ch_ppc_branch(0xE73Cu, s3, 0));
    ch_wr32(out->p + code_off + 0xE49Cu, 0x41820000u | ((0xE340u - 0xE49Cu) & 0xFFFCu)); /* beq */

    ch_sha256_hex(out->p, out->len, sha);
    if (strcmp(sha, sha_out) != 0)
        ch_die("SoundBundle after the sound volume patch is not the expected bytes (sha256 %s)", sha);
    ch_buf_free(&last);
    ch_buf_free(&a);
    ch_buf_free(&b);
    ch_buf_free(&c);
    ch_buf_free(&grown);
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_sound_component_patch(const ch_buf *fork, ch_buf *rsrc, const char *sha_in_override,
                                           const char *sha_out_override, ch_buf *out)
{
    sound_component_volume_fork(fork, rsrc, sha_in_override ? sha_in_override : SOUNDBUNDLE_VOLUME_IN_SHA256,
                                sha_out_override ? sha_out_override : SOUNDBUNDLE_VOLUME_OUT_SHA256, out);
}
#endif

static void apply_sound_component_volume(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                         const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, SOUNDBUNDLE_PATH);
    ch_buf old, rsrc, new_pef;

    (void)in;
    require_data_fork(work, v, files, n_files, SOUNDFPI_PATH, SOUNDFPI_OWN_SHA256,
                      "SoundFPI is not the project's library; the three sound operations go together");
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    sound_component_volume_fork(&old, &rsrc, SOUNDBUNDLE_VOLUME_IN_SHA256, SOUNDBUNDLE_VOLUME_OUT_SHA256, &new_pef);
    install_d_fork(work, v, ent, "SoundBundle", &new_pef, ct);
    pad_to_physical(&rsrc, ent->r_py_len, "SoundBundle resource fork");
    ch_hfs_write_fork(v, work, ent->r_exts, rsrc.p, rsrc.len);
    ch_buf_free(&rsrc);
    ch_buf_free(&old);
    ch_buf_free(&new_pef);
}

/* ------------------------------------------------------------------ components_connection_list (F-63, component
 * connection list). FindProcessConnectionEntryForCurrentProcess (code+0x2210) appends a new entry to a
 * component's list and never sets the entry's "previous" pointer (+20). When the program quits,
 * _UnloadComponent (code+0x5870) cannot unlink it, the freed entry stays on the list and the next program
 * calls code of a program that is gone. Six words, same length: the new entry (r3) now gets the old last
 * entry (r4) as its previous one. A second run leaves the library as it is. */
#define COMPONENTS_PATH ":System Libraries:Components"
#define COMPONENTS_LIST_IN_SHA256 "f0064df9466e76808ced5e8e0ceaf65c2db9acacbfd30662ee121250630f9ca2"
#define COMPONENTS_LIST_OUT_SHA256 "c98a6820677790ddd7ce6c71e5562d6a7d3ddafc828094260a4c511655d59482"

static const ch_word_patch complist_words[] = {
    { 0x232Cu, 0x81410068u, 0x81410068u }, /* lwz r10,104(r1) (context) */
    { 0x2330u, 0x816A0050u, 0x816A0050u }, /* lwz r11,80(r10) (context) */
    { 0x2334u, 0x2C8B0000u, 0x2C8B0000u }, /* cmpwi cr1,r11,0 (context) */
    { 0x2338u, 0x41860014u, 0x80610040u }, /* beq cr1 -> lwz r3,64(r1) */
    { 0x233Cu, 0x80610040u, 0x41860014u }, /* lwz r3,64(r1) -> beq cr1,0x2350 */
    { 0x2340u, 0x80810038u, 0x80810038u }, /* lwz r4,56(r1) (context) */
    { 0x2344u, 0x90640010u, 0x90640010u }, /* stw r3,16(r4) (context) */
    { 0x2348u, 0x48000010u, 0x90830014u }, /* b 0x2358 -> stw r4,20(r3) */
    { 0x234Cu, 0x80A10040u, 0x4800000Cu }, /* lwz r5,64(r1) -> b 0x2358 */
    { 0x2350u, 0x81810068u, 0x906A0050u }, /* lwz r12,104(r1) -> stw r3,80(r10) (empty list) */
    { 0x2354u, 0x90AC0050u, 0x60000000u }, /* stw r5,80(r12) -> nop */
    { 0x2358u, 0x80610040u, 0x80610040u }, /* lwz r3,64(r1) (context) */
};

static void component_list_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    word_patch_fork_once(fork, "Components", "component connection list", sha_in, sha_out, complist_words,
                         N_WORDS(complist_words));
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_component_list_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    component_list_fork(fork, sha_in_override ? sha_in_override : COMPONENTS_LIST_IN_SHA256,
                        sha_out_override ? sha_out_override : COMPONENTS_LIST_OUT_SHA256);
}
#endif

static void apply_components_connection_list(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                             const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, COMPONENTS_PATH);
    ch_buf fork;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    component_list_fork(&fork, COMPONENTS_LIST_IN_SHA256, COMPONENTS_LIST_OUT_SHA256);
    pad_to_physical(&fork, ent->d_py_len, "Components");
    ch_hfs_write_fork(v, work, ent->d_exts, fork.p, fork.len);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ components_moved_table and
 * components_moved_instances (F-75, gray screen at the start). After components_connection_list.
 * The registered-component table (0x54-byte records, base G+0x18; G = *(0x28A)) grows by allocating a new
 * block and freeing the old one (code+0x23AC); so does the instance table (0x20-byte records, base G+0,
 * code+0x26F4). Functions keep a record or instance pointer in their frame while code outside the Component
 * Manager runs, and that code may register components: they then read and write the freed block.
 *
 * components_moved_table, the record table: the `bl` of each such call goes to an appended stub. It remembers
 * the table base, calls the original target (only r0, r11, r12 changed before: arguments intact), and adds
 * new base - old base to the named stack slots of the CALLER's frame (a slot that holds 0 where marked stays
 * 0). Indexes do not change when the table grows. Glue targets: the stub saves and reloads r2 as the site
 * expects. _LoadComponent's stub also keeps the record's generation byte (+0x29); if the component was
 * unregistered while it loaded, it writes nothing into the record and leaves by _LoadComponent's own failure
 * exit (code+0x5824, returns 0).
 *
 * components_moved_instances, the instance table: in place, same length. PowerPCCallComponent and
 * _DelegateComponentCall take the component's A5 (instance+12) before the call into a free slot (0x5C, 0x40)
 * and restore A5 by that copy. _CloseComponent derives the instance again from its ID
 * (_ValidComponentInstance, a leaf) after the calls; nil = the close routine closed it: nothing is changed.
 *
 * Left alone: LoadAndLockCode, _GetComponentInfoPrivate, _GetComponentIconSuite and getComponentVersion's
 * resource part make only File, Resource and Memory Manager calls between taking and using the record;
 * _OpenComponent uses the record before CallComponentOpen only; CloneComponent and
 * _RegisterComponentResource derive it again. PowerPCCallComponent and _DelegateComponentCall now restore A5
 * exactly when they set it.
 * Not repaired, seen by reading only: _UnloadComponent keeps a process connection entry (76(r1)) over
 * CloseConnection at code+0x59C4; that table moves only when all its 60 entries are in use and closing code
 * opens a component. */
#define COMPONENTS_TABLE_OUT_SHA256 "cd012afea884589c0ab2471b29ef32b8590ef2f28f86695402d3434c92b8cc35"
#define COMPONENTS_INST_OUT_SHA256 "5781e31f09515810082e485f90fc2691bc311b625f22aef3812ab98fc3bc4dca"

#define CMT_FAIL_EXIT 0x5824u /* _LoadComponent: li r3,0; b 0x5840 */

static const struct cmt_stub {
    uint32_t target;
    uint16_t slot[2]; /* offsets in the caller's frame; 0 = none */
    uint8_t nil0;     /* slot[0] may hold 0, which stays */
    uint8_t glue;     /* the site is followed by lwz r2,20(r1) */
    uint8_t check;    /* _LoadComponent: compare the generation byte */
} cmt_stubs[] = {
    { 0x8138u, { 0x1B8u, 0 }, 0, 1, 0 },     /* ResolveCodeFragment, GetDiskFragment */
    { 0x8150u, { 0x1B8u, 0 }, 0, 1, 0 },     /* ResolveCodeFragment, GetMemFragment */
    { 0x7C28u, { 0x38u, 0 }, 0, 1, 0 },      /* _UnregisterComponent, CallComponentUnregister */
    { 0x5540u, { 0x3Cu, 0 }, 0, 0, 0 },      /* _UnloadComponent, CloseComponentConnection */
    { 0x7928u, { 0x38u, 0 }, 0, 1, 0 },      /* _DestroyComponent, CloseComponent */
    { 0x5C14u, { 0x38u, 0x68u }, 1, 0, 0 },  /* DestroyOlder, getComponentVersion */
    { 0x7FE8u, { 0x38u, 0x68u }, 1, 1, 0 },  /* DestroyOlder, DestroyComponent */
    { 0x7FE8u, { 0x38u, 0 }, 1, 1, 0 },      /* KillHeapComponents, DestroyComponent */
    { 0x55B0u, { 0x3Cu, 0 }, 0, 0, 1 },      /* _LoadComponent, ResolveComponentMainRoutine */
};

static const struct {
    uint32_t off;
    unsigned stub;
} cmt_sites[] = {
    { 0x1CB8u, 0 }, { 0x1DF4u, 0 }, { 0x1CF0u, 1 }, { 0x1E2Cu, 1 }, { 0x4524u, 2 }, { 0x5978u, 3 },
    { 0x59C4u, 3 }, { 0x5BB8u, 4 }, { 0x5E64u, 5 }, { 0x5E94u, 5 }, { 0x5EB0u, 6 }, { 0x5FD8u, 7 },
    { 0x57DCu, 8 },
};

enum { CMT_STUB_WORDS = 40 };

/* The words of one stub at code offset `at`; returns their number. */
static unsigned cmt_stub_words(const struct cmt_stub *s, uint32_t at, uint32_t *w)
{
    unsigned n = 0, k;

    w[n++] = 0x7C0802A6u; /* mflr r0 */
    w[n++] = 0x90010008u; /* stw r0,8(r1) */
    if (s->glue)
        w[n++] = 0x90410014u; /* stw r2,0x14(r1): for the site's reload */
    w[n++] = 0x9421FFC0u;     /* stwu r1,-0x40(r1) */
    w[n++] = 0x8180028Au;     /* lwz r12,0x28A(0) */
    w[n++] = 0x818C0018u;     /* lwz r12,0x18(r12) */
    w[n++] = 0x91810038u;     /* stw r12,0x38(r1) */
    if (s->check) {
        w[n++] = 0x89630029u; /* lbz r11,0x29(r3) */
        w[n++] = 0x9161003Cu; /* stw r11,0x3C(r1) */
    }
    w[n] = ch_ppc_branch(at + 4u * n, s->target, 1);
    n++;
    if (s->glue)
        w[n++] = 0x80410014u; /* lwz r2,0x14(r1) */
    w[n++] = 0x8180028Au;     /* lwz r12,0x28A(0) */
    w[n++] = 0x818C0018u;     /* lwz r12,0x18(r12) */
    w[n++] = 0x81610038u;     /* lwz r11,0x38(r1) */
    w[n++] = 0x7D6B6050u;     /* subf r11,r11,r12 */
    if (s->check)
        w[n++] = 0x8001003Cu; /* lwz r0,0x3C(r1) */
    w[n++] = 0x38210040u;     /* addi r1,r1,0x40 */
    for (k = 0; k < 2u && s->slot[k]; k++) {
        w[n++] = 0x81810000u | s->slot[k]; /* lwz r12,SLOT(r1) */
        if (k == 0 && s->nil0) {
            w[n++] = 0x2C0C0000u; /* cmpwi r12,0 */
            w[n++] = 0x4182000Cu; /* beq +12 */
        }
        w[n++] = 0x7D8C5A14u;              /* add r12,r12,r11 */
        w[n++] = 0x91810000u | s->slot[k]; /* stw r12,SLOT(r1) */
    }
    if (s->check) {
        w[n++] = 0x898C0029u; /* lbz r12,0x29(r12) */
        w[n++] = 0x7C0C0000u; /* cmpw r12,r0 */
        w[n++] = 0x40820010u; /* bne +16 */
    }
    w[n++] = 0x80010008u; /* lwz r0,8(r1) */
    w[n++] = 0x7C0803A6u; /* mtlr r0 */
    w[n++] = 0x4E800020u; /* blr */
    if (s->check) {
        w[n] = ch_ppc_branch(at + 4u * n, CMT_FAIL_EXIT, 0); /* the exit reloads LR itself */
        n++;
    }
    return n;
}

static void cmt_patch(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    enum { N_STUBS = sizeof cmt_stubs / sizeof cmt_stubs[0], N_SITES = sizeof cmt_sites / sizeof cmt_sites[0] };
    uint8_t extra[4 * CMT_STUB_WORDS * N_STUBS] = { 0 };
    uint32_t at[N_STUBS], words[CMT_STUB_WORDS], code_off, code_len, len = 0, grown_at;
    ch_buf grown;
    char sha[65];
    unsigned i, k, n;

    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_out) == 0)
        return;
    if (fork->len < 40 + 28 || strcmp(sha, sha_in) != 0)
        ch_die("Components is not the known input; refusing the moved-table patch (sha256 %s)", sha);
    code_off = ch_rd32(fork->p + 40 + 20);
    code_len = ch_rd32(fork->p + 40 + 16);
    if ((uint64_t)code_off + code_len > fork->len || code_len % 4u)
        ch_die("unexpected Components layout; refusing the moved-table patch");
    for (i = 0; i < N_SITES; i++)
        if (cmt_sites[i].off + 4u > code_len ||
            ch_rd32(fork->p + code_off + cmt_sites[i].off) !=
                ch_ppc_branch(cmt_sites[i].off, cmt_stubs[cmt_sites[i].stub].target, 1))
            ch_die("unexpected Components bytes at code+0x%x", (unsigned)cmt_sites[i].off);

    for (i = 0; i < N_STUBS; i++) {
        at[i] = code_len + len;
        n = cmt_stub_words(&cmt_stubs[i], at[i], words);
        for (k = 0; k < n; k++)
            ch_wr32(extra + len + 4u * k, words[k]);
        len += 4u * n;
    }
    len = (len + 15u) & ~15u; /* the sections behind keep their alignment */
    ch_pef_grow_code_section(fork->p, fork->len, extra, len, &grown, &grown_at);
    if (grown_at != code_len)
        ch_die("unexpected Components layout; refusing the moved-table patch");
    for (i = 0; i < N_SITES; i++)
        ch_wr32(grown.p + code_off + cmt_sites[i].off,
                ch_ppc_branch(cmt_sites[i].off, at[cmt_sites[i].stub], 1));
    ch_sha256_hex(grown.p, grown.len, sha);
    if (sha_out[0] && strcmp(sha, sha_out) != 0) /* "": only the tests' synthetic fork */
        ch_die("the moved-table Components result is not the expected bytes (sha256 %s)", sha);
    ch_buf_free(fork);
    *fork = grown;
}

static const ch_word_patch cmi_words[] = {
    /* PowerPCCallComponent */
    { 0x00ECu, 0x81010048u, 0x8126000Cu }, /* lwz r9,12(r6) */
    { 0x00F0u, 0x8128000Cu, 0x9121005Cu }, /* stw r9,0x5C(r1) */
    { 0x0144u, 0x80810048u, 0x80A1005Cu }, /* lwz r5,0x5C(r1) */
    { 0x0148u, 0x80A4000Cu, 0x60000000u }, /* nop */
    /* _DelegateComponentCall */
    { 0x0298u, 0x81010044u, 0x8126000Cu }, /* lwz r9,12(r6) */
    { 0x029Cu, 0x8128000Cu, 0x91210040u }, /* stw r9,0x40(r1) */
    { 0x02F0u, 0x80810044u, 0x80A10040u }, /* lwz r5,0x40(r1) */
    { 0x02F4u, 0x80A4000Cu, 0x60000000u }, /* nop */
    /* _CloseComponent */
    { 0x7028u, 0x80810038u, 0x80610068u }, /* lwz r3,0x68(r1): the instance ID */
    { 0x702Cu, 0x80A40000u, 0x4BFFD079u }, /* bl _ValidComponentInstance (0x40A4) */
    { 0x7030u, 0x90A10044u, 0x2C030000u }, /* cmpwi r3,0 */
    { 0x7034u, 0x80C0028Au, 0x4182006Cu }, /* beq 0x70A0 */
    { 0x7038u, 0xA8E6000Cu, 0x80C0028Au }, /* lwz r6,0x28A(0) */
    { 0x703Cu, 0x38E7FFFFu, 0xA8E6000Cu }, /* lha r7,12(r6): the instance count */
    { 0x7040u, 0xB0E6000Cu, 0x38E7FFFFu }, /* addi r7,r7,-1 */
    { 0x7044u, 0x81010038u, 0xB0E6000Cu }, /* sth r7,12(r6) */
    { 0x7048u, 0x39200000u, 0x39200000u }, /* li r9,0 */
    { 0x704Cu, 0x91280000u, 0x91230000u }, /* stw r9,0(r3) */
    { 0x7050u, 0x81410038u, 0x88830005u }, /* lbz r4,5(r3) */
    { 0x7054u, 0x896A0005u, 0x38840001u }, /* addi r4,r4,1 */
    { 0x7058u, 0x396B0001u, 0x5484067Fu }, /* clrlwi. r4,r4,25 */
    { 0x705Cu, 0x996A0005u, 0x40820008u }, /* bne +8 */
    { 0x7060u, 0x81810038u, 0x38800001u }, /* li r4,1 */
    { 0x7064u, 0x886C0005u, 0x60840080u }, /* ori r4,r4,0x80 */
    { 0x7068u, 0x5463067Eu, 0x98830005u }, /* stb r4,5(r3) */
    { 0x706Cu, 0x986C0005u, 0x48000034u }, /* b 0x70A0 */
    { 0x7070u, 0x398C0005u, 0x60000000u }, /* nop up to 0x709F */
    { 0x7074u, 0x888C0000u, 0x60000000u },
    { 0x7078u, 0x2C040000u, 0x60000000u },
    { 0x707Cu, 0x40820014u, 0x60000000u },
    { 0x7080u, 0x80A10038u, 0x60000000u },
    { 0x7084u, 0x88E50005u, 0x60000000u },
    { 0x7088u, 0x38E70001u, 0x60000000u },
    { 0x708Cu, 0x98E50005u, 0x60000000u },
    { 0x7090u, 0x80C10038u, 0x60000000u },
    { 0x7094u, 0x89260005u, 0x60000000u },
    { 0x7098u, 0x61290080u, 0x60000000u },
    { 0x709Cu, 0x99260005u, 0x60000000u },
};

static void cmi_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    word_patch_fork_once(fork, "Components", "moved-instances", sha_in, sha_out, cmi_words, N_WORDS(cmi_words));
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_components_moved_table_patch(ch_buf *fork, const char *sha_in_override,
                                                  const char *sha_out_override)
{
    cmt_patch(fork, sha_in_override ? sha_in_override : COMPONENTS_LIST_OUT_SHA256,
              sha_out_override ? sha_out_override : COMPONENTS_TABLE_OUT_SHA256);
}

void ch_stage4b_test_components_moved_instances_patch(ch_buf *fork, const char *sha_in_override,
                                                      const char *sha_out_override)
{
    cmi_fork(fork, sha_in_override ? sha_in_override : COMPONENTS_TABLE_OUT_SHA256,
             sha_out_override ? sha_out_override : COMPONENTS_INST_OUT_SHA256);
}
#endif

static void apply_components_moved_table(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                         const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, COMPONENTS_PATH);
    ch_hfs_file grown = *ent;
    ch_buf fork;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    cmt_patch(&fork, COMPONENTS_LIST_OUT_SHA256, COMPONENTS_TABLE_OUT_SHA256);
    grow_data_fork(work, v, &grown, fork.len, ct);
    install_d_fork(work, v, &grown, "Components", &fork, ct);
    ch_buf_free(&fork);
}

static void apply_components_moved_instances(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                             const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, COMPONENTS_PATH);
    ch_buf fork;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    cmi_fork(&fork, COMPONENTS_TABLE_OUT_SHA256, COMPONENTS_INST_OUT_SHA256);
    pad_to_physical(&fork, ent->d_py_len, "Components");
    ch_hfs_write_fork(v, work, ent->d_exts, fork.p, fork.len);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ sound_shared_output (F-62, shared sound output).
 * All programs share one open sound output, but it belonged to the program that used it first; when that one
 * quit, the others crashed. After sound_component_volume. Five parts, all or nothing:
 *
 * 1. INIT_Sound (code+0xF044): only the first process (SystemProcess, which never quits) goes on; later ones
 *    return at once (0xF0A0). It registers the output component for everyone, runs InitSoundMgr and then calls
 *    the routine at 0xC188 (from the nop at 0xF25C).
 * 2. The converters. A converter component ('sift', 'sdec') first needed while another program is current fails
 *    to load from the mixer in SystemProcess (error -201): every 16-bit and every compressed sound was silent.
 *    The routine at 0xC188 opens every 'sift' and then every 'sdec' once, in SystemProcess, and keeps them open
 *    on purpose; then it opens one silent sampledSynth channel that it keeps too. It replaces the body of
 *    TryRomBeep. __SysBeep calls TryRomBeep twice (0x38EC, 0x3914), so 0xC180 stays a routine that returns 0:
 *    TryRomBeep beeps only when Gestalt 'romv' is 117 or 630 (Mac Plus, SE) and returns 0 on every Power Mac.
 * 3. __MakeSoundComponentChain no longer calls CurResFile (0x5ECC) or UseResFile (0x6304, 0x634C). The calls
 *    only saved the current resource file and put it back; with the converters already loaded nothing between
 *    them changes it. Measured: with them, 500 ResourceContext.c line 285 and 6 ResourceShadow messages in a run
 *    of 24 sounds; without them none.
 * 4. The first fragment gets a termination routine: its exported SndAppDead, D11E4's own clean-up for a
 *    program that quits with a sound still playing, which nothing called. And in 'nift' -16561 (the mixer),
 *    AllocateVolumeTable's table area belonged to the program that added a sound; now the first call makes it
 *    for all 20 sounds of the mixer and later calls return at once.
 * 5. A program's callbacks save its own 68K registers. SoundCooperativeTaskWrapper (code+0xE990) saves them with
 *    the MixedMode of the process that opened the output, which is now SystemProcess, but a callback runs on the
 *    context of the program that owns it: its 68K code overwrote the registers of the code it interrupted
 *    (Lemmings 1.5.2 halted at the start of a level). The seven calls of CallUniversalProc for a program's
 *    routines (0x365C, 0x7CC0, 0xB4B0, 0xB684, 0xB6B0, 0xB7A8, 0xB7D4) go through a routine that saves and
 *    restores all of them (mask -1: D0-D7, A0-A7 and the CCR, 17 longs) with the MixedMode of the calling
 *    instance. It takes the place of SetStatusRegister and its traceback table (0xC3A8..0xC418), which nothing
 *    calls, branches to or points to. The wrapper in SoundCooperativeTaskWrapper stays.
 *
 * 'cfrg' and the second fragment stay. A second run leaves both forks as they are; one fork patched and the
 * other not is refused. */
#define SOUND_SHARED_IN_SHA256 SOUNDBUNDLE_VOLUME_OUT_SHA256
#define SOUND_SHARED_OUT_SHA256 "80a2b36b89a4914a5b36a615a8ccb89f67ab0356c61ebe6309a82d01472fde27"
#define SOUND_SHARED_RSRC_IN_SHA256 "a546dd9fe7b9596c1e007cd01f39ce7e9d2ebfc3b7344579f5962e61bacaaa6d"
#define SOUND_SHARED_RSRC_OUT_SHA256 "a30f3952072e1e3da9cf77e6fa9959f6bf840f2dc6e9b012e34343e722b12b5e"
#define SB_APPDEAD_NAME "SndAppDead"
#define SB_APPDEAD_TVECT 0x8D0u /* in the data section */
#define SB_APPDEAD_CODE 0x4C30u
#define SB_MIXER_ID (-16561)
#define SB_MIXER_SIZE 28912u

static const ch_word_patch shared_init_words[] = {
    { 0x0365Cu, 0x48018FEDu, 0x48008D4Du }, /* CloseCompletionCommon */
    { 0x05ECCu, 0x48016EE5u, 0x60000000u }, /* bl CurResFile */
    { 0x05ED0u, 0x80410014u, 0x60000000u },
    { 0x06304u, 0x4801665Du, 0x60000000u }, /* bl UseResFile */
    { 0x06308u, 0x80410014u, 0x60000000u },
    { 0x0634Cu, 0x48016615u, 0x60000000u }, /* bl UseResFile */
    { 0x06350u, 0x80410014u, 0x60000000u },
    { 0x07CC0u, 0x48014989u, 0x480046E9u }, /* ProcessCmd, callBackCmd */
    { 0x0B4B0u, 0x48011199u, 0x48000EF9u }, /* DoubleBufferComplete */
    { 0x0B684u, 0x48010FC5u, 0x48000D25u }, /* NextDoubleBuffer */
    { 0x0B6B0u, 0x48010F99u, 0x48000CF9u }, /* NextDoubleBuffer */
    { 0x0B7A8u, 0x48010EA1u, 0x48000C01u }, /* NextDoubleBuffer */
    { 0x0B7D4u, 0x48010E75u, 0x48000BD5u }, /* NextDoubleBuffer */
    { 0x0C180u, 0x7C0802A6u, 0x38600000u }, /* li r3,0 */
    { 0x0C184u, 0x90010008u, 0x4E800020u }, /* blr: TryRomBeep returns 0 */
    { 0x0C188u, 0x9421FFB0u, 0x7C0802A6u }, /* the preload: mflr r0 */
    { 0x0C18Cu, 0xB061006Au, 0x90010008u },
    { 0x0C190u, 0x38600000u, 0x9421FFA0u }, /* stwu r1,-96(r1) */
    { 0x0C194u, 0x90610038u, 0x38000000u },
    { 0x0C198u, 0x9861003Cu, 0x9001003Cu }, /* ComponentDescription at r1+56: clear subtype, */
    { 0x0C19Cu, 0x38810040u, 0x90010040u },
    { 0x0C1A0u, 0x38606D76u, 0x90010044u },
    { 0x0C1A4u, 0x3C63726Fu, 0x90010048u },
    { 0x0C1A8u, 0x48011179u, 0x3C607369u }, /* r3 = 'sift' */
    { 0x0C1ACu, 0x80410014u, 0x60636674u },
    { 0x0C1B0u, 0xB0610044u, 0x90610038u }, /* componentType */
    { 0x0C1B4u, 0xA8810044u, 0x38600000u }, /* FindNextComponent(0, &description) */
    { 0x0C1B8u, 0x2C040000u, 0x9061004Cu },
    { 0x0C1BCu, 0x41820018u, 0x8061004Cu }, /* next: r3 = last found */
    { 0x0C1C0u, 0x8062FF10u, 0x38810038u },
    { 0x0C1C4u, 0x306326F8u, 0x480106C5u }, /* bl FindNextComponent */
    { 0x0C1C8u, 0x48010F79u, 0x80410014u },
    { 0x0C1CCu, 0x80410014u, 0x9061004Cu },
    { 0x0C1D0u, 0x48000064u, 0x2C030000u }, /* none left: 0xC1E4 */
    { 0x0C1D4u, 0x80610040u, 0x41820010u },
    { 0x0C1D8u, 0x2C030075u, 0x48010FE1u }, /* bl OpenComponent (kept open) */
    { 0x0C1DCu, 0x41820014u, 0x80410014u },
    { 0x0C1E0u, 0x80810040u, 0x4BFFFFDCu }, /* b 0xC1BC */
    { 0x0C1E4u, 0x2C840276u, 0x80610038u }, /* 'sdec' done too? */
    { 0x0C1E8u, 0x41860018u, 0x3C807364u },
    { 0x0C1ECu, 0x48000024u, 0x60846563u },
    { 0x0C1F0u, 0x38A011DCu, 0x90810038u },
    { 0x0C1F4u, 0x3CA50040u, 0x7C032000u },
    { 0x0C1F8u, 0x90A10038u, 0x4082FFBCu }, /* after 'sift': again for 'sdec' (0xC1B4) */
    { 0x0C1FCu, 0x48000014u, 0x38000000u }, /* chan = 0 */
    { 0x0C200u, 0x38C029B4u, 0x90010050u },
    { 0x0C204u, 0x3CC60040u, 0x38610050u }, /* SndNewChannel(&chan, sampledSynth, 0, 0) */
    { 0x0C208u, 0x90C10038u, 0x38800005u },
    { 0x0C20Cu, 0x48000004u, 0x38A00000u },
    { 0x0C210u, 0x80E10038u, 0x38C00000u },
    { 0x0C214u, 0x2B070000u, 0x4BFF7A99u }, /* bl SndNewChannel (code+0x3CAC) */
    { 0x0C218u, 0x419A001Cu, 0x60000000u },
    { 0x0C21Cu, 0xA861006Au, 0x38210060u },
    { 0x0C220u, 0x81810038u, 0x80010008u },
    { 0x0C224u, 0x4801118Du, 0x7C0803A6u },
    { 0x0C228u, 0x80410014u, 0x4E800020u }, /* blr */
    { 0x0C3A8u, 0x7C0802A6u, 0x7C0802A6u }, /* mflr r0 */
    { 0x0C3ACu, 0x90010008u, 0x90010008u },
    { 0x0C3B0u, 0x9421FFC0u, 0x90410014u }, /* the caller's r2, which it reloads */
    { 0x0C3B4u, 0xB061005Au, 0x9421FF70u }, /* stwu r1,-144(r1) */
    { 0x0C3B8u, 0x8062FF48u, 0x90610038u }, /* procedure, procInfo and arguments */
    { 0x0C3BCu, 0x38810038u, 0x9081003Cu },
    { 0x0C3C0u, 0x80A30000u, 0x90A10040u },
    { 0x0C3C4u, 0x90A40000u, 0x90C10044u },
    { 0x0C3C8u, 0xA0A30004u, 0x3860FFFFu }, /* li r3,-1: every register */
    { 0x0C3CCu, 0xB0A40004u, 0x38810048u }, /* 17 longs at r1+72 */
    { 0x0C3D0u, 0x7C832378u, 0x48010F99u }, /* bl GetEmulatorRegisterMultiple */
    { 0x0C3D4u, 0xA8A1005Au, 0x80410014u },
    { 0x0C3D8u, 0x38801002u, 0x80610038u },
    { 0x0C3DCu, 0x4801026Du, 0x8081003Cu },
    { 0x0C3E0u, 0x80410014u, 0x80A10040u },
    { 0x0C3E4u, 0x38210040u, 0x80C10044u },
    { 0x0C3E8u, 0x80010008u, 0x48010261u }, /* bl CallUniversalProc */
    { 0x0C3ECu, 0x7C0803A6u, 0x80410014u },
    { 0x0C3F0u, 0x4E800020u, 0x9061008Cu }, /* its result */
    { 0x0C3F4u, 0x00000000u, 0x3860FFFFu }, /* li r3,-1: every register */
    { 0x0C3F8u, 0x00002041u, 0x38810048u }, /* 17 longs at r1+72 */
    { 0x0C3FCu, 0x80000001u, 0x48010F3Du }, /* bl SetEmulatorRegisterMultiple */
    { 0x0C400u, 0x0000004Cu, 0x80410014u },
    { 0x0C404u, 0x00115365u, 0x8061008Cu },
    { 0x0C408u, 0x74537461u, 0x38210090u },
    { 0x0C40Cu, 0x74757352u, 0x80010008u },
    { 0x0C410u, 0x65676973u, 0x7C0803A6u }, /* mtlr r0 */
    { 0x0C414u, 0x74657200u, 0x4E800020u }, /* blr */
    { 0x0F0A0u, 0x40820100u, 0x408201C0u }, /* initialized before: bne 0xF1A0 -> bne 0xF260 (return) */
    { 0x0F0A4u, 0x38810050u, 0x38810050u }, /* (context) */
    { 0x0F220u, 0x7D050734u, 0x38A00001u }, /* RegisterComponent: global = 1 */
    { 0x0F258u, 0x4BFF9665u, 0x4BFF9665u }, /* bl InitSoundMgr (context) */
    { 0x0F25Cu, 0x60000000u, 0x4BFFCF2Du }, /* bl 0xC188: the preload */
    { 0x0F260u, 0x38600000u, 0x38600000u }, /* li r3,0 (context) */
};

/* offsets in the 'nift' resource */
static const ch_word_patch shared_mixer_words[] = {
    { 0x2314u, 0x80830670u, 0x80830694u },
    { 0x2320u, 0x48003309u, 0x38600000u },
    { 0x2324u, 0x80410014u, 0x48000204u },
    { 0x237Cu, 0xA8680676u, 0x38600013u },
    { 0x2460u, 0xA9070676u, 0x39000013u },
};

/* The data-section offset of the fragment's exported transition vector `name`; dies when there is none. */
static uint32_t sb_export_tvect(const ch_pef *p, const char *name)
{
    size_t key_base = p->lo + p->hash_off + ((size_t)1 << p->hash_pow) * 4;
    size_t sym_base = key_base + (size_t)p->n_exp * 4;
    size_t strs = p->lo + p->str_off, len = strlen(name);
    uint32_t i;

    for (i = 0; i < p->n_exp; i++) {
        uint32_t key = ch_pef_u32(p, key_base + (size_t)i * 4);
        uint32_t ca = ch_pef_u32(p, sym_base + (size_t)i * 10);
        size_t noff = strs + (ca & 0xFFFFFFu);
        if ((key >> 16) != len || noff + len > p->len || memcmp(p->data + noff, name, len) != 0)
            continue;
        if (((ca >> 24) & 0xFu) != CH_PEF_TVECT_SYMBOL || ch_pef_u16(p, sym_base + (size_t)i * 10 + 8) != 1)
            break;
        return ch_pef_u32(p, sym_base + (size_t)i * 10 + 4);
    }
    ch_die("SoundBundle does not export %s as a transition vector; refusing the shared sound output patch", name);
}

static void sb_set_termination(ch_buf *fork)
{
    ch_pef p;
    ch_buf data;
    uint32_t tv;
    size_t at;

    ch_pef_open(fork->p, fork->len, 0, &p);
    if (p.nsec < 2 || p.entry_sec[2] != -1 || p.entry_off[2] != 0)
        ch_die("SoundBundle already has a termination routine; refusing the shared sound output patch");
    tv = sb_export_tvect(&p, SB_APPDEAD_NAME);
    ch_pef_section_image(&p, 1, &data);
    if (tv != SB_APPDEAD_TVECT || (size_t)tv + 8 > data.len || ch_rd32(data.p + tv) != SB_APPDEAD_CODE)
        ch_die("SoundBundle's %s is not the known routine; refusing the shared sound output patch",
               SB_APPDEAD_NAME);
    at = p.lo + 16; /* loader header: termSection, termOffset */
    ch_buf_free(&data);
    ch_pef_close(&p);
    ch_wr32(fork->p + at, 1u);
    ch_wr32(fork->p + at + 4, tv);
}

static void sb_patch_mixer(ch_buf *rsrc)
{
    rsrc_fork f;
    size_t i, k, base = 0;
    unsigned n = 0;

    rsrc_parse(rsrc->p, rsrc->len, &f);
    for (i = 0; i < f.n_refs; i++) {
        const rsrc_ref *r = &f.refs[i];
        if (memcmp(r->type, "nift", 4) != 0 || r->id != SB_MIXER_ID)
            continue;
        if (r->size != SB_MIXER_SIZE || (uint64_t)r->off + 4 + r->size > f.dlen)
            ch_die("unexpected SoundBundle mixer size; refusing the shared sound output patch");
        base = (size_t)f.doff + r->off + 4;
        n++;
    }
    rsrc_free(&f);
    if (n != 1)
        ch_die("SoundBundle has no single mixer resource; refusing the shared sound output patch");
    for (k = 0; k < N_WORDS(shared_mixer_words); k++) {
        const ch_word_patch *w = &shared_mixer_words[k];
        if (ch_rd32(rsrc->p + base + w->off) != w->old_w)
            ch_die("unexpected SoundBundle mixer bytes at 0x%x", (unsigned)w->off);
        ch_wr32(rsrc->p + base + w->off, w->new_w);
    }
}

/* Patch both forks in memory; dies on any other bytes, before the caller writes anything. */
static void sound_shared_forks(ch_buf *data, ch_buf *rsrc, const char *sha_in, const char *sha_out,
                               const char *rsha_in, const char *rsha_out)
{
    char sha[65], rsha[65];

    ch_sha256_hex(data->p, data->len, sha);
    ch_sha256_hex(rsrc->p, rsrc->len, rsha);
    if (strcmp(sha, sha_out) == 0 && strcmp(rsha, rsha_out) == 0)
        return;
    if (strcmp(rsha, rsha_in) != 0)
        ch_die("SoundBundle's resource fork is not the known input; refusing the shared sound output patch");
    word_patch_fork(data, "SoundBundle", "shared sound output", sha_in, NULL, shared_init_words,
                    N_WORDS(shared_init_words));
    sb_set_termination(data);
    sb_patch_mixer(rsrc);
    ch_sha256_hex(data->p, data->len, sha);
    ch_sha256_hex(rsrc->p, rsrc->len, rsha);
    if (strcmp(sha, sha_out) != 0 || strcmp(rsha, rsha_out) != 0)
        ch_die("SoundBundle after the shared sound output patch is not the expected bytes");
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_sound_shared_patch(ch_buf *data, ch_buf *rsrc, const char *sha_in_override,
                                        const char *sha_out_override, const char *rsha_in_override,
                                        const char *rsha_out_override)
{
    sound_shared_forks(data, rsrc, sha_in_override ? sha_in_override : SOUND_SHARED_IN_SHA256,
                       sha_out_override ? sha_out_override : SOUND_SHARED_OUT_SHA256,
                       rsha_in_override ? rsha_in_override : SOUND_SHARED_RSRC_IN_SHA256,
                       rsha_out_override ? rsha_out_override : SOUND_SHARED_RSRC_OUT_SHA256);
}
#endif

static void apply_sound_shared_output(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                      const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, SOUNDBUNDLE_PATH);
    ch_buf data, rsrc;

    (void)in;
    (void)ct;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &data);
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    sound_shared_forks(&data, &rsrc, SOUND_SHARED_IN_SHA256, SOUND_SHARED_OUT_SHA256, SOUND_SHARED_RSRC_IN_SHA256,
                       SOUND_SHARED_RSRC_OUT_SHA256);
    pad_to_physical(&data, ent->d_py_len, "SoundBundle");
    pad_to_physical(&rsrc, ent->r_py_len, "SoundBundle resource fork");
    ch_hfs_write_fork(v, work, ent->d_exts, data.p, data.len);
    ch_hfs_write_fork(v, work, ent->r_exts, rsrc.p, rsrc.len);
    ch_buf_free(&data);
    ch_buf_free(&rsrc);
}

/* ------------------------------------------------------------------ sound_output_rate (44.1 kHz output).
 * After sound_shared_output. D11E4's output component only stores the rate ('srat') in SetInfo (code+0xE454):
 * neither the mixer nor the chip hears of it, and with the output now kept open nothing reads it again.
 * DEVIATION from D11E4: the case at 0xE5B8 first asks the chip, with SoundFamilySetOutputInfo('crat', rate)
 * through the glue sound_component_volume added. Only our plug-in knows 'crat' and takes 22050 and 44100;
 * D11E4's Power Mac 7100 driver takes 'srat' but leaves the chip as it is.
 *   - taken: the rate is stored (storage+56+4) and put into the output description (+20+12), and the mixer
 *     (+12), if there is one, gets 'srat' the way every unknown selector does (0xE754): it tells each playing
 *     sound's converters and corrects the sound clock;
 *   - refused and 44100: the old rate stays, the result is -225, without this routine's debugger message
 *     (SetSoundOutputInfo still stops on any error, as for every invalid rate);
 *   - refused, any other rate: D11E4's code, unchanged (22050 on the 7100, and the rates only stored).
 *   - a selector it does not know, for source 0: -205 (the guard below), not the mixer;
 * The rate is not set again in SetupHardware: SystemProcess opens the output at start-up and keeps it, and the
 * chip keeps its rate. "Sound" grows by 33 words; "SoundLib" moves up and 'cfrg' is rewritten.
 * Also in OpenOutputDevice (0x8BD8), a DEVIATION from D11E4, where Get/SetSoundOutputInfo(0, ..) works on a fresh
 * instance of the default output: the default is now looked up BEFORE the list of open outputs is searched, so the
 * shared instance is reached. Without this the new rate set the chip through an instance of its own and never
 * reached the mixer of the sounds that play (the two blocks change places, same length). */
#define SOUND_RATE_IN_SHA256 SOUND_SHARED_OUT_SHA256
#define SOUND_RATE_OUT_SHA256 "c5819274118baaa017579dbb55f579106a5929d7a275bd8e7d733eb23c78e2e9"
#define SOUND_RATE_RSRC_IN_SHA256 SOUND_SHARED_RSRC_OUT_SHA256
#define SOUND_RATE_RSRC_OUT_SHA256 "36087f62b51736541227d67daae02817e54ecdac7c926178498d75a29c11d9ae"
#define SB_RATE_SITE 0xE5B8u       /* lwz r11,116(r1): the rate */
#define SB_OPEN_AT 0x8C14u         /* OpenOutputDevice: the search of the open outputs, then the default look-up */
#define SB_OPEN_WORDS 45u
static const uint32_t sb_open_old[SB_OPEN_WORDS] = {
    0x38800000u, 0x90810040u, 0x80A10038u, 0x80C50000u, 0x90C10044u, 0x80E10044u,
    0x2C070000u, 0x41820050u, 0x81010044u, 0x81280004u, 0x91210048u, 0x81410048u,
    0x816A0004u, 0x81810068u, 0x7C8B6040u, 0x40860014u, 0x80610048u, 0x80830000u,
    0x90810040u, 0x48000020u, 0x80A10044u, 0x80C50000u, 0x90C10044u, 0x80E10044u,
    0x2F070000u, 0x419A0008u, 0x4BFFFFB8u, 0x81010040u, 0x2B880000u, 0x409E011Cu,
    0x81210068u, 0x28090000u, 0x40820034u, 0x38610068u, 0x48013A3Du, 0x80410014u,
    0xB061004Cu, 0xA881004Cu, 0x2C040000u, 0x41820018u, 0x8062FF10u, 0x30630778u,
    0x48014485u, 0x80410014u, 0x48000150u,
};
static const uint32_t sb_open_new[SB_OPEN_WORDS] = {
    0x81210068u, 0x28090000u, 0x40820034u, 0x38610068u, 0x48013AB5u, 0x80410014u,
    0xB061004Cu, 0xA881004Cu, 0x2C040000u, 0x41820018u, 0x8062FF10u, 0x30630778u,
    0x480144FDu, 0x80410014u, 0x480001C8u, 0x38800000u, 0x90810040u, 0x80A10038u,
    0x80C50000u, 0x90C10044u, 0x80E10044u, 0x2C070000u, 0x41820050u, 0x81010044u,
    0x81280004u, 0x91210048u, 0x81410048u, 0x816A0004u, 0x81810068u, 0x7C8B6040u,
    0x40860014u, 0x80610048u, 0x80830000u, 0x90810040u, 0x48000020u, 0x80A10044u,
    0x80C50000u, 0x90C10044u, 0x80E10044u, 0x2F070000u, 0x419A0008u, 0x4BFFFFB8u,
    0x81010040u, 0x2B880000u, 0x409E00E0u,
};
#define SB_SET_GLUE 0x1D454u       /* SoundFamilySetOutputInfo, added by sound_component_volume */
#define SB_RATE_AT 0x1D470u        /* the end of "Sound"'s code section */
#define SB_UNKNOWN_SITE 0xE750u    /* lwz r12,104(r1): SetInfo's default case, "pass to the mixer" */
#define SB_GUARD_AT (SB_RATE_AT + 26u * 4u)

static void sb_rate_code(ch_buf *c)
{
    const uint32_t at = SB_RATE_AT, rate_44k_high = 0xAC44u;

    sb_selector(c, 0x63726174u); /* 'crat' */
    ch_buf_u32(c, ch_ppc_lwz(4, 116, 1));
    ch_buf_u32(c, ch_ppc_branch(at + 12, SB_SET_GLUE, 1));
    ch_buf_u32(c, ch_ppc_lwz(2, 20, 1));
    ch_buf_u32(c, 0x2C030000u);              /* cmpwi r3,0 */
    ch_buf_u32(c, 0x40820000u | (17 - 6) * 4); /* bne: refused */
    ch_buf_u32(c, ch_ppc_lwz(4, 116, 1));
    ch_buf_u32(c, ch_ppc_lwz(12, 104, 1));
    ch_buf_u32(c, ch_ppc_stw(4, 60, 12));
    ch_buf_u32(c, ch_ppc_stw(4, 32, 12));
    ch_buf_u32(c, ch_ppc_lwz(3, 12, 12));    /* the mixer */
    ch_buf_u32(c, 0x2C030000u);
    ch_buf_u32(c, 0x41820000u | (15 - 13) * 4); /* beq: none */
    ch_buf_u32(c, ch_ppc_branch(at + 56, SB_UNKNOWN_SITE + 4u, 0));
    ch_buf_u32(c, ch_ppc_stw(3, 56, 1));     /* noErr */
    ch_buf_u32(c, ch_ppc_branch(at + 64, 0xE774u, 0));
    ch_buf_u32(c, ch_ppc_lwz(4, 116, 1));    /* refused */
    ch_buf_u32(c, 0x3CA00000u | rate_44k_high); /* lis r5 */
    ch_buf_u32(c, 0x7C042800u);              /* cmpw r4,r5 */
    ch_buf_u32(c, 0x41820000u | (23 - 20) * 4); /* beq */
    ch_buf_u32(c, ch_ppc_lwz(11, 116, 1));   /* the word the branch replaced */
    ch_buf_u32(c, ch_ppc_branch(at + 88, SB_RATE_SITE + 4, 0));
    ch_buf_u32(c, ch_ppc_addi(3, 0, -225));  /* siInvalidSampleRate */
    ch_buf_u32(c, ch_ppc_stw(3, 56, 1));
    ch_buf_u32(c, ch_ppc_branch(at + 100, 0xE790u, 0));
}

/* SetInfo's default case hands every selector it does not know to the mixer with the caller's source. Source 0
 * (SetSoundOutputInfo) has no mixer on a fresh instance, but the shared output has one, and it would read a
 * component through address 0. Answer badChannel (-205) instead, as the mixer's GetInfo does. */
static void sb_guard_code(ch_buf *c)
{
    ch_buf_u32(c, ch_ppc_lwz(3, 108, 1));    /* the source */
    ch_buf_u32(c, 0x2C030000u);              /* cmpwi r3,0 */
    ch_buf_u32(c, 0x41820000u | (5 - 2) * 4); /* beq: none */
    ch_buf_u32(c, ch_ppc_lwz(12, 104, 1));   /* the word the branch replaced */
    ch_buf_u32(c, ch_ppc_branch(SB_GUARD_AT + 16, SB_UNKNOWN_SITE + 4u, 0));
    ch_buf_u32(c, ch_ppc_addi(3, 0, -205));  /* badChannel */
    ch_buf_u32(c, ch_ppc_branch(SB_GUARD_AT + 24, 0xE76Cu, 0)); /* store it, D11E4's end */
}

/* Patch both forks; dies on any other bytes, before the caller writes anything. A second run changes nothing. */
static void sound_output_rate_forks(ch_buf *data, ch_buf *rsrc, const char *sha_in, const char *sha_out,
                                    const char *rsha_in, const char *rsha_out)
{
    ch_buf code, grown, out;
    uint32_t code_off, sound_length, new_length, w;
    char sha[65], rsha[65];

    ch_sha256_hex(data->p, data->len, sha);
    ch_sha256_hex(rsrc->p, rsrc->len, rsha);
    if (strcmp(sha, sha_out) == 0 && strcmp(rsha, rsha_out) == 0)
        return;
    if (strcmp(sha, sha_in) != 0 || strcmp(rsha, rsha_in) != 0 || data->len <= SB_LIB_LENGTH)
        ch_die("SoundBundle is not the known input; refusing the sound output rate patch");
    sound_length = (uint32_t)data->len - SB_LIB_LENGTH;
    code_off = ch_rd32(data->p + 40 + 20);
    if (ch_rd32(data->p + 40 + 16) != SB_RATE_AT || code_off + SB_RATE_AT > sound_length
        || ch_rd32(data->p + code_off + SB_RATE_SITE) != 0x81610074u
        || ch_rd32(data->p + code_off + SB_UNKNOWN_SITE) != 0x81810068u
        || ch_rd32(data->p + code_off + SB_SET_GLUE) != 0x3D820001u)
        ch_die("unexpected SoundBundle layout; refusing the sound output rate patch");
    for (w = 0; w < SB_OPEN_WORDS; w++)
        if (ch_rd32(data->p + code_off + SB_OPEN_AT + 4u * w) != sb_open_old[w])
            ch_die("unexpected SoundBundle OpenOutputDevice; refusing the sound output rate patch");
    ch_buf_init(&code);
    sb_rate_code(&code);
    sb_guard_code(&code);
    ch_pef_grow_code_section(data->p, sound_length, code.p, code.len, &grown, &w);
    if (w != SB_RATE_AT)
        ch_die("SoundBundle code section grew at an unexpected offset");
    new_length = ((uint32_t)grown.len + 15u) & ~15u;
    ch_buf_init(&out);
    ch_buf_put(&out, grown.p, grown.len);
    ch_buf_zero(&out, new_length - grown.len);
    ch_buf_put(&out, data->p + sound_length, SB_LIB_LENGTH);
    sb_cfrg_set(rsrc, 0, sound_length, 0, new_length);
    sb_cfrg_set(rsrc, sound_length, SB_LIB_LENGTH, new_length, SB_LIB_LENGTH);
    code_off = ch_rd32(out.p + 40 + 20);
    ch_wr32(out.p + code_off + SB_RATE_SITE, ch_ppc_branch(SB_RATE_SITE, SB_RATE_AT, 0));
    ch_wr32(out.p + code_off + SB_UNKNOWN_SITE, ch_ppc_branch(SB_UNKNOWN_SITE, SB_GUARD_AT, 0));
    for (w = 0; w < SB_OPEN_WORDS; w++)
        ch_wr32(out.p + code_off + SB_OPEN_AT + 4u * w, sb_open_new[w]);
    ch_buf_free(data);
    *data = out;
    ch_buf_free(&code);
    ch_buf_free(&grown);
    ch_sha256_hex(data->p, data->len, sha);
    ch_sha256_hex(rsrc->p, rsrc->len, rsha);
    if (strcmp(sha, sha_out) != 0 || strcmp(rsha, rsha_out) != 0)
        ch_die("SoundBundle after the sound output rate patch is not the expected bytes (sha256 %s %s)", sha, rsha);
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_sound_rate_patch(ch_buf *data, ch_buf *rsrc, const char *sha_in_override,
                                      const char *sha_out_override, const char *rsha_in_override,
                                      const char *rsha_out_override)
{
    sound_output_rate_forks(data, rsrc, sha_in_override ? sha_in_override : SOUND_RATE_IN_SHA256,
                            sha_out_override ? sha_out_override : SOUND_RATE_OUT_SHA256,
                            rsha_in_override ? rsha_in_override : SOUND_RATE_RSRC_IN_SHA256,
                            rsha_out_override ? rsha_out_override : SOUND_RATE_RSRC_OUT_SHA256);
}
#endif

static void apply_sound_output_rate(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                    const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, SOUNDBUNDLE_PATH);
    ch_buf data, rsrc;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &data);
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    sound_output_rate_forks(&data, &rsrc, SOUND_RATE_IN_SHA256, SOUND_RATE_OUT_SHA256, SOUND_RATE_RSRC_IN_SHA256,
                            SOUND_RATE_RSRC_OUT_SHA256);
    install_d_fork(work, v, ent, "SoundBundle", &data, ct);
    pad_to_physical(&rsrc, ent->r_py_len, "SoundBundle resource fork");
    ch_hfs_write_fork(v, work, ent->r_exts, rsrc.p, rsrc.len);
    ch_buf_free(&data);
    ch_buf_free(&rsrc);
}

/* ------------------------------------------------------------------ our own files (B4 batch 12).
 * Three installs put the project's own power, sound output and "Sounds & Monitors" files on the disk. The PEFs
 * are read from --system-files (config/pef/canonical) and pinned by SHA-256. The "Energy" control panel
 * (energy_install, B4 batch 14, at the end of the table) comes the same way. */
typedef struct {
    const char *path;       /* catalog path suffix of the D11E4 file whose data fork is replaced */
    const char *name;       /* for messages */
    const char *d11e4_sha;  /* its data fork before the replacement */
    const char *pef;        /* file name below --system-files */
    const char *pef_sha;
} ch_own_fork;

#define POWERSERVER_PATH ":Hardware Support:PowerServer"
/* with the disk time (batch 14); POWERSERVER_B12_SHA256 is the build before it, which disk_rest replaces */
#define POWERSERVER_OWN_SHA256 "5d20816ebad7b7a13ab65d762e406368ad1295a23832e65225f673f0aa1ddfc6"
#define POWERSERVER_B12_SHA256 "25203678da8df53c61410861b5ff0d485c273bee40654537ef5ecbe26b6c78c5"

static const ch_own_fork power_forks[] = {
    { POWERSERVER_PATH, "PowerServer", "1ee35a40937308177af7c5f7336ccaa045fdf432b47cfb6a470b190c4efd1ef9",
      "PowerServer.pef", POWERSERVER_OWN_SHA256 },
    { ":System Libraries:Power", "Power", "e2af269719f2f00adacc49312459cb8a3e2a7fc857a80f50df7f72baf13003fd",
      "Power.pef", "fd7536a1c41e8b7f6ea22115622581bd7b951c6fc1e06c97455cd90682958a48" },
    { ":System Libraries:InputDevices", "InputDevices",
      "a48786189f8a585b7086d6c40202852009590f9cddac1ba475af0201d661951d", "InputDevices.pef",
      "678597bafe1c7b85c01882de2874de2aa224d9f6e81194a35fb86854d1a7f236" },
};

static const ch_own_fork sound_forks[] = {
    { ":Hardware Support:AwacsGCPlugIn", "AwacsGCPlugIn",
      "4f4aaec1f8b38d5fe66105331f75e1437e1bfd75b5d2b494664a7e6c9256e73b", "AwacsGCPlugIn.pef",
      "7082ef6bf1a5f02b18bec1048ffcab6094939312e7df9c713abb4c8aeb7ca6f8" },
    { SOUNDFPI_PATH, "SoundFPI", "e5523cc21bca781287074dcff2c3cae8f7361603bb989309bc21156ed1615312",
      "SoundFPI.pef", SOUNDFPI_OWN_SHA256 },
};

/* Read <--system-files>/name; ch_die unless it is the pinned PEF. */
static void read_own_pef(const ch_stage4b_inputs *in, const char *name, const char *sha_want, ch_buf *out)
{
    size_t n;
    char *path, sha[65];

    if (!in->system_dir)
        ch_die("--system-files DIR is required (the project's power, sound and panel files)");
    n = strlen(in->system_dir) + strlen(name) + 2;
    path = ch_xmalloc(n);
    snprintf(path, n, "%s/%s", in->system_dir, name);
    if (ch_read_file(path, out) != 0)
        ch_die("cannot read %s", path);
    ch_sha256_hex(out->p, out->len, sha);
    if (strcmp(sha, sha_want) != 0)
        ch_die("%s does not match its pinned hash (%.16s...)", path, sha_want);
    free(path);
}

/* Every fork is checked before the first one is written. The resource forks stay: each 'cfrg' names the
 * whole data fork. */
static void install_own_forks(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in, const ch_hfs_file *files,
                              size_t n_files, ch_buf *ct, const ch_own_fork *forks, size_t n)
{
    char why[160];
    size_t i;

    for (i = 0; i < n; i++) {
        snprintf(why, sizeof why, "%s is not the D11E4 original; refusing to replace it", forks[i].name);
        require_data_fork(work, v, files, n_files, forks[i].path, forks[i].d11e4_sha, why);
    }
    for (i = 0; i < n; i++) {
        ch_buf pef;
        const ch_hfs_file *ent;
        read_own_pef(in, forks[i].pef, forks[i].pef_sha, &pef);
        ent = ch_hfs_find(files, n_files, forks[i].path);
        if (pef.len > ent->d_py_len)
            ch_hcopy_grow_data_fork(work, v, ct, ent, pef.p, pef.len); /* AwacsGCPlugIn with recording */
        else
            install_d_fork(work, v, ent, forks[i].name, &pef, ct);
        ch_buf_free(&pef);
    }
}

static void apply_power_family_install(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                       const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    install_own_forks(work, v, in, files, n_files, ct, power_forks, sizeof power_forks / sizeof power_forks[0]);
}

/* The three sound operations go together: our SoundFPI exports the two routines that the patched SoundBundle
 * imports. This one refuses a disk the other two cannot take; they refuse a disk without our SoundFPI. */
static void apply_sound_output_install(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                       const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    require_data_fork(work, v, files, n_files, SOUNDFAMILY_PATH, SOUNDFAMILY_IN_SHA256,
                      "SoundFamily cannot take the sound output setting patch; refusing the sound install");
    require_data_fork(work, v, files, n_files, SOUNDBUNDLE_PATH, SOUNDBUNDLE_VOLUME_IN_SHA256,
                      "SoundBundle cannot take the sound volume patch; refusing the sound install");
    install_own_forks(work, v, in, files, n_files, ct, sound_forks, sizeof sound_forks / sizeof sound_forks[0]);
}

/* ------------------------------------------------------------------ sound_input_install (sound recording).
 * After sound_output_rate. D11E4's SoundBundle exports the whole Sound Input Manager, and 22 of its routines
 * are shells: DebugStr, then "no error". DEVIATION from D11E4: they now go to the project's library
 * "SoundInput" (source/copland/system/sound_input_copland.c), installed next to SoundBundle.
 *
 * SoundBundle imports one data symbol from it, "SoundInputTable" (a count and one transition vector for each
 * routine), weakly: the Code Fragment Manager loads the library with SoundBundle, one data section for each
 * program, and leaves the slot 0 when the library is not there (not tried on a machine). Each shell's first
 * three words become "li r11,<offset in the table>; li r0,<answer without the library>; b <common>". The
 * common code, appended to the code section, calls through the table and restores r2; without the library it
 * answers as a Mac without input does (sound_input_core.h: values still to be measured). SetupSndHeader is
 * not a shell in D11E4 and stays. "Sound" grows; "SoundLib" moves up and 'cfrg' is rewritten.
 *
 * INIT_Sound sets Gestalt 'snd ' to 0x1C8F, which names no sound input, so programs that ask first (SimpleText
 * 1.3 for "Record...") never call the library. Its call of InitSoundMgr (code+0xF258) now goes through a second
 * routine appended to the code: InitSoundMgr, then the table's entry SoundInputAnnounce, which adds the input
 * bits where the driver finds an input. */
#define SOUND_INPUT_LIB "SoundInput"
#define SOUND_INPUT_PEF_SHA256 "d94c7abbf25344b3cc2bba85cd40f5857e0a7e1ea043689083f35513af4eefc2"
#define SOUND_INPUT_IN_SHA256 SOUND_RATE_OUT_SHA256
#define SOUND_INPUT_OUT_SHA256 "b461fd7e030e8a18e754ab682854bc8e83fc493d61384a9c1618d7883f363fb4"
#define SOUND_INPUT_RSRC_IN_SHA256 SOUND_RATE_RSRC_OUT_SHA256
#define SOUND_INPUT_RSRC_OUT_SHA256 "87dd5fd82f34f9527796a00490796fc16f5a7a7340cf68e0fa8cc8bdaea5ef79"
#define SB_INPUT_UNMEASURED (-32768) /* SI_TO_BE_MEASURED */
#define SB_INPUT_VERSION 0x01048000u
#define SB_INPUT_SHELLS 22u
#define SB_INPUT_ANNOUNCE 22u        /* SoundInputAnnounce's place in the table; not a shell */
#define SB_INIT_SOUND_CALL 0xF258u   /* INIT_Sound: bl InitSoundMgr */
#define SB_INIT_SOUND_MGR 0x88BCu
#define SB_INPUT_VERSION_AT 17u      /* SPBVersion's place in the table */
#define SB_INPUT_TRAP_AT 18u         /* SPBVersionTrap's */

/* The shells in the order of SoundInputTable: code offset, and the answer without the library. */
static const struct {
    uint32_t at;
    int err;
} sb_input_shell[SB_INPUT_SHELLS] = {
    { 0x0FA74u, SB_INPUT_UNMEASURED }, /* SPBSignInDevice */
    { 0x0FAD4u, SB_INPUT_UNMEASURED }, /* SPBSignOutDevice */
    { 0x0FB30u, -221 },                /* SPBGetIndexedDevice: siBadSoundInDevice */
    { 0x0FB98u, SB_INPUT_UNMEASURED }, /* SPBOpenDevice */
    { 0x0FBFCu, SB_INPUT_UNMEASURED }, /* SPBCloseDevice */
    { 0x0FC58u, SB_INPUT_UNMEASURED }, /* SPBRecord */
    { 0x0FCB4u, SB_INPUT_UNMEASURED }, /* SPBRecordToFile */
    { 0x0FD18u, SB_INPUT_UNMEASURED }, /* SPBPauseRecording */
    { 0x0FD78u, SB_INPUT_UNMEASURED }, /* SPBResumeRecording */
    { 0x0FDD8u, SB_INPUT_UNMEASURED }, /* SPBStopRecording */
    { 0x0FE34u, SB_INPUT_UNMEASURED }, /* SPBGetRecordingStatus */
    { 0x0FEB0u, SB_INPUT_UNMEASURED }, /* SPBGetDeviceInfo */
    { 0x0FF14u, SB_INPUT_UNMEASURED }, /* SPBSetDeviceInfo */
    { 0x0FF78u, SB_INPUT_UNMEASURED }, /* SPBMillisecondsToBytes */
    { 0x0FFE0u, SB_INPUT_UNMEASURED }, /* SPBBytesToMilliseconds */
    { 0x0F5C8u, SB_INPUT_UNMEASURED }, /* SPBGetDefaultDevice */
    { 0x0F628u, SB_INPUT_UNMEASURED }, /* SPBSetDefaultDevice */
    { 0x0F938u, 0 },                   /* SPBVersion: gives the version through r3 */
    { 0x0F8E4u, 0 },                   /* SPBVersionTrap: returns the version */
    { 0x0F9A8u, SB_INPUT_UNMEASURED }, /* SndRecord */
    { 0x0FA0Cu, SB_INPUT_UNMEASURED }, /* SndRecordToFile */
    { 0x107D4u, SB_INPUT_UNMEASURED }, /* SetupAIFFHeader */
};

/* The code all shells share; `at` is where it starts, `disp` the table slot's distance from the TOC base. */
static void sb_input_code(ch_buf *c, uint32_t disp)
{
    static const uint32_t call[] = {
        0x7D8C582Eu, /* lwzx r12,r12,r11 */
        0x7C0802A6u, /* mflr r0 */
        0x90010008u, /* stw r0,8(r1) */
        0x9421FFC0u, /* stwu r1,-64(r1) */
        0x90410014u, /* stw r2,20(r1) */
        0x800C0000u, /* lwz r0,0(r12) */
        0x7C0903A6u, /* mtctr r0 */
        0x804C0004u, /* lwz r2,4(r12) */
        0x4E800421u, /* bctrl */
        0x80410014u, /* lwz r2,20(r1) */
        0x38210040u, /* addi r1,r1,64 */
        0x80010008u, /* lwz r0,8(r1) */
        0x7C0803A6u, /* mtlr r0 */
        0x4E800020u, /* blr */
    };
    size_t i;

    ch_buf_u32(c, 0x3D820000u | (((disp + 0x8000u) >> 16) & 0xFFFFu)); /* addis r12,r2,hi */
    ch_buf_u32(c, ch_ppc_lwz(12, (int)(disp & 0xFFFFu), 12));
    ch_buf_u32(c, 0x2C0C0000u);                                        /* cmpwi r12,0 */
    ch_buf_u32(c, 0x41820000u | (uint32_t)((N_WORDS(call) + 1u) * 4u)); /* beq: no library */
    for (i = 0; i < N_WORDS(call); i++)
        ch_buf_u32(c, call[i]);
    /* no library */
    ch_buf_u32(c, 0x2C0B0000u | (4u + 4u * SB_INPUT_VERSION_AT)); /* cmpwi r11,SPBVersion */
    ch_buf_u32(c, 0x41820000u | 20u);                             /* beq to lis r12 */
    ch_buf_u32(c, 0x2C0B0000u | (4u + 4u * SB_INPUT_TRAP_AT));    /* cmpwi r11,SPBVersionTrap */
    ch_buf_u32(c, 0x41820000u | 28u);                             /* beq to lis r3 */
    ch_buf_u32(c, 0x7C030378u);                                   /* mr r3,r0 */
    ch_buf_u32(c, 0x4E800020u);                                   /* blr */
    ch_buf_u32(c, 0x3D800000u | (SB_INPUT_VERSION >> 16));        /* lis r12,hi */
    ch_buf_u32(c, 0x618C0000u | (SB_INPUT_VERSION & 0xFFFFu));    /* ori r12,r12,lo */
    ch_buf_u32(c, 0x91830000u);                                   /* stw r12,0(r3) */
    ch_buf_u32(c, 0x4E800020u);                                   /* blr */
    ch_buf_u32(c, 0x3C600000u | (SB_INPUT_VERSION >> 16));        /* lis r3,hi */
    ch_buf_u32(c, 0x60630000u | (SB_INPUT_VERSION & 0xFFFFu));    /* ori r3,r3,lo */
    ch_buf_u32(c, 0x4E800020u);                                   /* blr */
}

/* The routine INIT_Sound calls instead of InitSoundMgr; `at` is where it starts in the code. */
static void sb_announce_code(ch_buf *c, uint32_t at, uint32_t disp)
{
    static const uint32_t call[] = {
        0x800C0000u, /* lwz r0,0(r12): the table's count */
        0x28000000u | (SB_INPUT_ANNOUNCE + 1u), /* cmplwi r0,23 */
        0x41800000u | 32u,                      /* blt done */
        0x818C0000u | (4u + 4u * SB_INPUT_ANNOUNCE), /* lwz r12,entry(r12) */
        0x90410014u, /* stw r2,20(r1) */
        0x800C0000u, /* lwz r0,0(r12) */
        0x7C0903A6u, /* mtctr r0 */
        0x804C0004u, /* lwz r2,4(r12) */
        0x4E800421u, /* bctrl */
        0x80410014u, /* lwz r2,20(r1) */
        0x38210040u, /* done: addi r1,r1,64 */
        0x80010008u, /* lwz r0,8(r1) */
        0x7C0803A6u, /* mtlr r0 */
        0x4E800020u, /* blr */
    };
    size_t i;

    ch_buf_u32(c, 0x7C0802A6u); /* mflr r0 */
    ch_buf_u32(c, 0x90010008u); /* stw r0,8(r1) */
    ch_buf_u32(c, 0x9421FFC0u); /* stwu r1,-64(r1) */
    ch_buf_u32(c, ch_ppc_branch(at + 12u, SB_INIT_SOUND_MGR, 1));
    ch_buf_u32(c, 0x3D820000u | (((disp + 0x8000u) >> 16) & 0xFFFFu)); /* addis r12,r2,hi */
    ch_buf_u32(c, ch_ppc_lwz(12, (int)(disp & 0xFFFFu), 12));
    ch_buf_u32(c, 0x2C0C0000u);       /* cmpwi r12,0 */
    ch_buf_u32(c, 0x41820000u | 44u); /* beq done: no library */
    for (i = 0; i < N_WORDS(call); i++)
        ch_buf_u32(c, call[i]);
}

static void sound_input_forks(ch_buf *data, ch_buf *rsrc, const char *sha_in, const char *sha_out,
                              const char *rsha_in, const char *rsha_out)
{
    ch_buf last, linked, grown, c, out;
    uint32_t slot = 0, code_off, base, w, sound_old, lib_at, sound_length, i, announce;
    char sha[65], rsha[65];
    size_t end;

    ch_sha256_hex(data->p, data->len, sha);
    ch_sha256_hex(rsrc->p, rsrc->len, rsha);
    if (strcmp(sha, sha_in) != 0 || strcmp(rsha, rsha_in) != 0)
        ch_die("SoundBundle is not the known input; refusing the sound input patch");
    if (data->len <= SB_LIB_LENGTH)
        ch_die("SoundBundle's data fork is not two known fragments; refusing the sound input patch");
    lib_at = (uint32_t)data->len - SB_LIB_LENGTH; /* "SoundLib" */
    sound_old = lib_at;
    /* The patches before this one pad "Sound" to 16 bytes behind its last section; drop that. */
    end = 0;
    for (i = 0; i < ch_rd16(data->p + 32) && 40u + 28u * (i + 1u) <= sound_old; i++) {
        const uint8_t *h = data->p + 40u + 28u * i;
        if (ch_rd32(h + 16) != 0 && (size_t)ch_rd32(h + 20) + ch_rd32(h + 16) > end)
            end = (size_t)ch_rd32(h + 20) + ch_rd32(h + 16);
    }
    if (end == 0 || end > sound_old)
        ch_die("SoundBundle's first fragment is damaged; refusing the sound input patch");
    ch_pef_loader_last(data->p, end, &last);
    ch_pef_append_import(last.p, last.len, SOUND_INPUT_LIB, "SoundInputTable", 1u /* data */, 1, &linked, &slot,
                         NULL);
    code_off = ch_rd32(linked.p + 40 + 20);
    base = ch_rd32(linked.p + 40 + 16);
    for (i = 0; i < SB_INPUT_SHELLS; i++) {
        const uint8_t *p = linked.p + code_off + sb_input_shell[i].at;
        if (sb_input_shell[i].at + 12u > base || ch_rd32(p) != 0x7C0802A6u || ch_rd32(p + 4) != 0x90010008u ||
            ch_rd32(p + 8) != 0x9421FFC0u)
            ch_die("unexpected SoundBundle bytes at code+0x%x", (unsigned)sb_input_shell[i].at);
    }
    if (SB_INIT_SOUND_CALL + 4u > base ||
        ch_rd32(linked.p + code_off + SB_INIT_SOUND_CALL) != ch_ppc_branch(SB_INIT_SOUND_CALL, SB_INIT_SOUND_MGR, 1))
        ch_die("unexpected SoundBundle bytes at code+0x%x", (unsigned)SB_INIT_SOUND_CALL);
    ch_buf_init(&c);
    sb_input_code(&c, slot - SB_TOC);
    announce = base + (uint32_t)c.len;
    sb_announce_code(&c, announce, slot - SB_TOC);
    ch_pef_grow_code_section(linked.p, linked.len, c.p, c.len, &grown, &w);
    if (w != base)
        ch_die("SoundBundle code section grew at an unexpected offset");
    sound_length = ((uint32_t)grown.len + 15u) & ~15u;
    ch_buf_init(&out);
    ch_buf_put(&out, grown.p, grown.len);
    ch_buf_zero(&out, sound_length - grown.len);
    ch_buf_put(&out, data->p + lib_at, SB_LIB_LENGTH);
    /* The member's length is what 'cfrg' names; the fragment may be padded less than that. */
    sb_cfrg_set(rsrc, 0, sound_old, 0, sound_length);
    sb_cfrg_set(rsrc, sound_old, SB_LIB_LENGTH, sound_length, SB_LIB_LENGTH);
    code_off = ch_rd32(out.p + 40 + 20);
    for (i = 0; i < SB_INPUT_SHELLS; i++) {
        uint32_t at = sb_input_shell[i].at;
        ch_wr32(out.p + code_off + at, 0x39600000u | (4u + 4u * i));                    /* li r11,offset */
        ch_wr32(out.p + code_off + at + 4, 0x38000000u | ((uint32_t)sb_input_shell[i].err & 0xFFFFu)); /* li r0 */
        ch_wr32(out.p + code_off + at + 8, ch_ppc_branch(at + 8, base, 0));
    }
    ch_wr32(out.p + code_off + SB_INIT_SOUND_CALL, ch_ppc_branch(SB_INIT_SOUND_CALL, announce, 1));
    ch_sha256_hex(out.p, out.len, sha);
    ch_sha256_hex(rsrc->p, rsrc->len, rsha);
    if (strcmp(sha, sha_out) != 0 || strcmp(rsha, rsha_out) != 0)
        ch_die("SoundBundle after the sound input patch is not the expected bytes (sha256 %s, resource %s)", sha,
               rsha);
    data->len = 0;
    ch_buf_put(data, out.p, out.len);
    ch_buf_free(&out);
    ch_buf_free(&last);
    ch_buf_free(&linked);
    ch_buf_free(&c);
    ch_buf_free(&grown);
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_sound_input_patch(ch_buf *data, ch_buf *rsrc, const char *sha_in_override,
                                       const char *sha_out_override, const char *rsha_in_override,
                                       const char *rsha_out_override)
{
    sound_input_forks(data, rsrc, sha_in_override ? sha_in_override : SOUND_INPUT_IN_SHA256,
                      sha_out_override ? sha_out_override : SOUND_INPUT_OUT_SHA256,
                      rsha_in_override ? rsha_in_override : SOUND_INPUT_RSRC_IN_SHA256,
                      rsha_out_override ? rsha_out_override : SOUND_INPUT_RSRC_OUT_SHA256);
}
#endif

static void apply_sound_input_install(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                      const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, SOUNDBUNDLE_PATH);
    ch_buf data, rsrc, pef;
    char *path;
    size_t n;

    if (has_file(files, n_files, ":System Libraries:" SOUND_INPUT_LIB))
        ch_die("the disk already has a \"SoundInput\" library; refusing the sound input install");
    require_data_fork(work, v, files, n_files, SOUNDFPI_PATH, SOUNDFPI_OWN_SHA256,
                      "SoundFPI is not the project's library; SoundInput needs it");
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &data);
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    sound_input_forks(&data, &rsrc, SOUND_INPUT_IN_SHA256, SOUND_INPUT_OUT_SHA256, SOUND_INPUT_RSRC_IN_SHA256,
                      SOUND_INPUT_RSRC_OUT_SHA256);
    read_own_pef(in, SOUND_INPUT_LIB ".pef", SOUND_INPUT_PEF_SHA256, &pef); /* checked before any write */
    ch_buf_free(&pef);
    install_d_fork(work, v, ent, "SoundBundle", &data, ct);
    pad_to_physical(&rsrc, ent->r_py_len, "SoundBundle resource fork");
    ch_hfs_write_fork(v, work, ent->r_exts, rsrc.p, rsrc.len);
    ch_buf_free(&data);
    ch_buf_free(&rsrc);
    n = strlen(in->system_dir) + sizeof "/" SOUND_INPUT_LIB ".pef";
    path = ch_xmalloc(n);
    snprintf(path, n, "%s/%s.pef", in->system_dir, SOUND_INPUT_LIB);
    add_library_file(work, v, files, n_files, ct, SOUNDFPI_PATH, SOUND_INPUT_LIB, path);
    free(path);
}

#define PANEL_NAME "Sounds & Monitors"
#define PANEL_STARTUP_NAME "Control Panels Startup"
#define ENERGY_NAME "Energy"

typedef struct {
    const char *folder; /* in "Mac OS Folder" */
    const char *name;
    const char *type;
    const char *pef;
    const char *pef_sha;
    uint32_t size_kb;
    uint16_t size_flags;
    const char *creator;
} ch_own_program;

static const ch_own_program panel_programs[2] = {
    { "Control Panels", PANEL_NAME, "APPL", "SoundsMonitors.pef",
      "ee7b3784904cbe093761ebc18bb3ac147b62c8352870c2c100b790da82527f87", 512, 0x58E0u, "SMon" },
    { "Extensions", PANEL_STARTUP_NAME, "appe", "ControlPanelsStartup.pef",
      "dd340badc5e900d1bf2b6bce6266bc21b829291c8c8dec81a6bc9f6b1439c2c0", 256, 0x1480u, "SMon" },
};

static const ch_own_program energy_program = {
    "Control Panels", ENERGY_NAME, "APPL", "Energy.pef",
    "fe7995c2e83176d13039d19fef14f809015a6a96e8833f21506bd0315f30555d", 384, 0x58E0u, "CpEn" };

/* One new program file in a folder: the PEF as its data fork, rsrc as its resource fork. */
static void add_program_file(ch_buf *work, ch_hfs *v, uint32_t folder, const char *name, const char *type,
                             const char *creator, const ch_buf *pef, const ch_buf *rsrc, uint32_t cr_dat,
                             uint32_t md_dat)
{
    ch_hcopy_file f;

    memset(&f, 0, sizeof f);
    f.folder_id = folder;
    f.name = name;
    f.type = (const uint8_t *)type;
    f.creator = (const uint8_t *)creator;
    f.data = pef->p;
    f.data_len = pef->len;
    f.rsrc = rsrc->p;
    f.rsrc_len = rsrc->len;
    f.cr_dat = cr_dat;
    f.md_dat = md_dat;
    f.label = name;
    ch_hcopy_add_file(work, v, &f);
}

/* One new file of each entry, with the forks mkcfmapp writes and the dates of "Mac OS Folder". "Control
 * Panels" is created when the disk has none (a disk built from the release). */
static void install_own_programs(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in, ch_buf *ct,
                                 const ch_own_program *programs, size_t n)
{
    uint32_t system, cr_dat, md_dat;
    size_t rec, i;

    system = ch_hcopy_child_folder(ct, 2, "Mac OS Folder");
    if (system == 0)
        ch_die("the disk has no \"Mac OS Folder\"");
    rec = ch_hcopy_folder_record(ct, system);
    cr_dat = ch_rd32(ct->p + rec + 10);
    md_dat = ch_rd32(ct->p + rec + 14);
    for (i = 0; i < n; i++) {
        const ch_own_program *prog = &programs[i];
        ch_buf now, pef, rsrc;
        uint32_t folder;

        ch_buf_init(&now); /* the catalog as the previous step left it */
        ch_hfs_read_fork_buf(v, work, v->ct_exts, v->ct_fl_sz, &now);
        folder = ch_hcopy_child_folder(&now, system, prog->folder);
        ch_buf_free(&now);
        if (folder == 0)
            folder = ch_hcopy_add_folder(work, v, system, prog->folder, cr_dat, md_dat);
        read_own_pef(in, prog->pef, prog->pef_sha, &pef);
        ch_cfmapp_rsrc(prog->name, 0, prog->size_kb, prog->size_flags, &rsrc);
        add_program_file(work, v, folder, prog->name, prog->type, prog->creator, &pef, &rsrc, cr_dat, md_dat);
        ch_buf_free(&pef);
        ch_buf_free(&rsrc);
    }
}

static void apply_sounds_monitors_install(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                          const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    if (has_file(files, n_files, ":Mac OS Folder:Control Panels:" PANEL_NAME) ||
        has_file(files, n_files, ":Mac OS Folder:Extensions:" PANEL_STARTUP_NAME))
        ch_die("\"" PANEL_NAME "\" is already on the disk; refusing to install it again");
    install_own_programs(work, v, in, ct, panel_programs, 2);
}

/* energy_install: the "Energy" control panel; "Control Panels Startup" (above) sets its times again. */
static void apply_energy_install(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in, const ch_hfs_file *files,
                                 size_t n_files, ch_buf *ct)
{
    if (has_file(files, n_files, ":Mac OS Folder:Control Panels:" ENERGY_NAME))
        ch_die("\"" ENERGY_NAME "\" is already on the disk; refusing to install it again");
    install_own_programs(work, v, in, ct, &energy_program, 1);
}

/* ------------------------------------------------------------------ shutdown_helper_install, finder_shutdown_asks
 * (F-58). D11E4's Finder switched off or restarted without asking any open program. The first operation adds our
 * helper twice to "Mac OS Folder", as "Shut Down Helper" and as "Restart Helper" (background only; the name says
 * which was chosen). The second makes the Finder's 'shut'/'rest' case start it instead of ShutDownApplication; the
 * helper asks the programs and answers with an 'ansr' event, which D11E4's Finder already handles. */
#define SHUTDOWN_HELPER_PEF "ShutdownHelper.pef"
#define SHUTDOWN_HELPER_PEF_SHA256 "f388cfc9a4e1e9193dd3d859560c59879f136d20128dbf325aad69c5366ed121"
#define SHUTDOWN_HELPER_NAME "Shut Down Helper"
#define RESTART_HELPER_NAME "Restart Helper"

static void apply_shutdown_helper_install(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                          const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    static const char *const names[2] = { SHUTDOWN_HELPER_NAME, RESTART_HELPER_NAME };
    uint32_t system, cr_dat, md_dat;
    ch_buf pef;
    size_t rec, i;

    if (has_file(files, n_files, ":Mac OS Folder:" SHUTDOWN_HELPER_NAME) ||
        has_file(files, n_files, ":Mac OS Folder:" RESTART_HELPER_NAME))
        ch_die("a shut down helper is already on the disk; refusing to install it again");
    system = ch_hcopy_child_folder(ct, 2, "Mac OS Folder");
    if (system == 0)
        ch_die("the disk has no \"Mac OS Folder\"");
    rec = ch_hcopy_folder_record(ct, system);
    cr_dat = ch_rd32(ct->p + rec + 10);
    md_dat = ch_rd32(ct->p + rec + 14);
    read_own_pef(in, SHUTDOWN_HELPER_PEF, SHUTDOWN_HELPER_PEF_SHA256, &pef);
    for (i = 0; i < 2; i++) {
        ch_buf rsrc;
        ch_hcopy_file f;

        ch_cfmapp_rsrc(names[i], 0, 256, 0x14C0u, &rsrc); /* background only, takes high-level events */
        memset(&f, 0, sizeof f);
        f.folder_id = system;
        f.name = names[i];
        f.type = (const uint8_t *)"APPL"; /* not 'appe': nothing starts it with the system */
        f.creator = (const uint8_t *)"SdHp";
        f.data = pef.p;
        f.data_len = pef.len;
        f.rsrc = rsrc.p;
        f.rsrc_len = rsrc.len;
        f.cr_dat = cr_dat;
        f.md_dat = md_dat;
        f.label = names[i];
        ch_hcopy_add_file(work, v, &f);
        ch_buf_free(&rsrc);
    }
    ch_buf_free(&pef);
}

/* Command__12TApplication+0x7BC is "bl ShutDownApplication" with r3 = 0 (switch off) or 1 (restart). The new code,
 * appended to the code section, starts the helper with FindFolder, FSMakeFSSpec and LaunchApplication. When that
 * fails it shows the Finder's alert with its text 6900/17, "The application ... can not be opened because an
 * unexpected error occurred", with the helper's name, and the Mac stays on. */
#define FINDER_SHUTDOWN_IN_SHA256 "ae7f36aea568f9bbc3eb4c44c2c213c5d3547053db829336142f6a28322cca15"
#define FINDER_SHUTDOWN_OUT_SHA256 "336881adab73b50e3fafa55a4e5837853be43c49db2e7d3c7342117724aff471"
#define FINDER_SHUTDOWN_CALL 0x32680u
#define FINDER_SHUTDOWN_APPLICATION 0x2C2A0u
#define FINDER_FINDFOLDER_GLUE 0x1763F0u
#define FINDER_FSMAKEFSSPEC_GLUE 0x177548u
#define FINDER_LAUNCHAPPLICATION_GLUE 0x176F48u
#define FINDER_DISPLAYALERT 0xA71D4u

static void finder_shutdown_code(uint32_t base, ch_buf *out)
{
    ch_lasm a;
    size_t mflr_at, pick_restart, pick_off, k;
    uint8_t names[36];
    enum { L_FAIL, L_DONE, L_OFF, L_HAVE };

    la_init(&a, base);
    la_w(&a, 0x7C0802A6u); la_w(&a, 0x90010008u);      /* mflr r0; stw r0,8(r1) */
    la_w(&a, 0x93E1FFFCu); la_w(&a, 0x93C1FFF8u);      /* save r31, r30 */
    la_w(&a, 0x9421FF00u);                             /* stwu r1,-256(r1) */
    la_w(&a, 0x7C7F1B78u);                             /* r31 = restart */
    la_w(&a, 0x48000005u);                             /* bl .+4: where are we */
    mflr_at = a.n;
    la_w(&a, 0x7FC802A6u);                             /* mflr r30 */
    la_w(&a, 0x2C1F0000u);                             /* cmpwi r31,0 */
    la_br(&a, LA_BEQ, L_OFF, 0);
    pick_restart = a.n;
    la_w(&a, 0x3BDE0000u);                             /* addi r30,r30,"Restart Helper" */
    la_br(&a, LA_B, L_HAVE, 0);
    la_label(&a, L_OFF);
    pick_off = a.n;
    la_w(&a, 0x3BDE0000u);                             /* addi r30,r30,"Shut Down Helper" */
    la_label(&a, L_HAVE);
    /* FindFolder(kOnSystemDisk, 'macs', false, &vRefNum (64), &dirID (68)) */
    la_w(&a, 0x38608000u); la_w(&a, 0x3C806D61u); la_w(&a, 0x60846373u); la_w(&a, 0x38A00000u);
    la_w(&a, 0x38C10040u); la_w(&a, 0x38E10044u);
    la_br(&a, LA_BL, LA_ABS, FINDER_FINDFOLDER_GLUE); la_w(&a, 0x80410014u);
    la_w(&a, 0x7C630735u);                             /* extsh. r3,r3 */
    la_br(&a, LA_BNE, L_FAIL, 0);
    /* FSMakeFSSpec(vRefNum, dirID, name, &spec (72)) */
    la_w(&a, 0xA8610040u); la_w(&a, 0x80810044u); la_w(&a, 0x7FC5F378u); la_w(&a, 0x38C10048u);
    la_br(&a, LA_BL, LA_ABS, FINDER_FSMAKEFSSPEC_GLUE); la_w(&a, 0x80410014u);
    la_w(&a, 0x7C630735u);
    la_br(&a, LA_BNE, L_FAIL, 0);
    /* LaunchParamBlockRec at 144..187: zero, then 'LC', 32, continue | noFileFlags | dontSwitch, &spec */
    la_w(&a, 0x38000000u);
    for (k = 144; k < 188; k += 4)
        la_w(&a, 0x90010000u | (uint32_t)k);           /* stw r0,k(r1) */
    la_w(&a, 0x38004C43u); la_w(&a, 0xB0010096u);      /* sth 'LC',150(r1) */
    la_w(&a, 0x38000020u); la_w(&a, 0x90010098u);      /* stw 32,152(r1) */
    la_w(&a, 0x38004A00u); la_w(&a, 0xB001009Eu);      /* sth 0x4A00,158(r1) */
    la_w(&a, 0x38010048u); la_w(&a, 0x900100A0u);      /* stw &spec,160(r1) */
    la_w(&a, 0x38610090u);                             /* addi r3,r1,144 */
    la_br(&a, LA_BL, LA_ABS, FINDER_LAUNCHAPPLICATION_GLUE); la_w(&a, 0x80410014u);
    la_w(&a, 0x7C630735u);
    la_br(&a, LA_BEQ, L_DONE, 0);
    la_label(&a, L_FAIL);                              /* DisplayAlert(6900, 17, name, 0, 0, 0, 0) */
    la_w(&a, 0x38601AF4u); la_w(&a, 0x38800011u); la_w(&a, 0x7FC5F378u); la_w(&a, 0x38C00000u);
    la_w(&a, 0x38E00000u); la_w(&a, 0x39000000u); la_w(&a, 0x39200000u);
    la_br(&a, LA_BL, LA_ABS, FINDER_DISPLAYALERT); la_w(&a, 0x60000000u);
    la_label(&a, L_DONE);
    la_w(&a, 0x38210100u);                             /* addi r1,r1,256 */
    la_w(&a, 0x83E1FFFCu); la_w(&a, 0x83C1FFF8u);
    la_w(&a, 0x80010008u); la_w(&a, 0x7C0803A6u); la_w(&a, 0x4E800020u);
    /* the two names follow the code, as Pascal strings */
    memset(names, 0, sizeof names);
    names[0] = sizeof SHUTDOWN_HELPER_NAME - 1;
    memcpy(names + 1, SHUTDOWN_HELPER_NAME, sizeof SHUTDOWN_HELPER_NAME - 1);
    names[20] = sizeof RESTART_HELPER_NAME - 1;
    memcpy(names + 21, RESTART_HELPER_NAME, sizeof RESTART_HELPER_NAME - 1);
    a.w[pick_off] |= (uint32_t)(4 * (a.n - mflr_at));
    a.w[pick_restart] |= (uint32_t)(4 * (a.n - mflr_at) + 20);
    la_emit(&a, out);
    ch_buf_put(out, names, sizeof names);
}

static void finder_shutdown_fork(const ch_buf *old, const char *sha_in, const char *sha_out, ch_buf *out)
{
    static const struct {
        uint32_t off, w;
    } want[] = {
        { FINDER_SHUTDOWN_APPLICATION, 0x7C0802A6u }, { FINDER_FINDFOLDER_GLUE, 0x81828394u },
        { FINDER_FSMAKEFSSPEC_GLUE, 0x818282ECu },    { FINDER_LAUNCHAPPLICATION_GLUE, 0x818287A8u },
        { FINDER_DISPLAYALERT, 0x7C0802A6u },
    };
    size_t code_off, code_len, k;
    ch_buf body;
    uint32_t at;
    char sha[65];

    ch_sha256_hex(old->p, old->len, sha);
    if (old->len < 40 + 28 || strcmp(sha, sha_in) != 0)
        ch_die("Finder is not the known input; refusing the shut down patch");
    code_off = ch_rd32(old->p + 40 + 20);
    code_len = ch_rd32(old->p + 40 + 16);
    if (code_off + code_len > old->len || code_len < FINDER_FSMAKEFSSPEC_GLUE + 4u)
        ch_die("unexpected Finder layout; refusing the shut down patch");
    for (k = 0; k < N_WORDS(want); k++)
        if (ch_rd32(old->p + code_off + want[k].off) != want[k].w)
            ch_die("unexpected Finder bytes at code+0x%x", (unsigned)want[k].off);
    if (ch_rd32(old->p + code_off + FINDER_SHUTDOWN_CALL) !=
        ch_ppc_branch(FINDER_SHUTDOWN_CALL, FINDER_SHUTDOWN_APPLICATION, 1))
        ch_die("unexpected Finder bytes at code+0x%x", (unsigned)FINDER_SHUTDOWN_CALL);
    finder_shutdown_code((uint32_t)code_len, &body);
    ch_pef_grow_code_section(old->p, old->len, body.p, body.len, out, &at);
    ch_buf_free(&body);
    if (at != (uint32_t)code_len)
        ch_die("unexpected Finder code growth");
    ch_wr32(out->p + ch_rd32(out->p + 40 + 20) + FINDER_SHUTDOWN_CALL, ch_ppc_branch(FINDER_SHUTDOWN_CALL, at, 1));
    ch_sha256_hex(out->p, out->len, sha);
    if (sha_out != NULL && strcmp(sha, sha_out) != 0)
        ch_die("the Finder shut down result is not the expected bytes");
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_finder_shutdown(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                     ch_buf *out)
{
    finder_shutdown_fork(fork, sha_in_override ? sha_in_override : FINDER_SHUTDOWN_IN_SHA256,
                         sha_out_override ? sha_out_override : FINDER_SHUTDOWN_OUT_SHA256, out);
}
#endif

static void apply_finder_shutdown_asks(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                       const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, FINDER_PATH_SUFFIX);
    ch_buf old, new;

    (void)in;
    if (!has_file(files, n_files, ":Mac OS Folder:" SHUTDOWN_HELPER_NAME) ||
        !has_file(files, n_files, ":Mac OS Folder:" RESTART_HELPER_NAME))
        ch_die("the shut down helper is not on the disk; refusing the Finder shut down patch");
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    finder_shutdown_fork(&old, FINDER_SHUTDOWN_IN_SHA256, FINDER_SHUTDOWN_OUT_SHA256, &new);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "Finder", &new, ct);
    ch_buf_free(&new);
}

/* ------------------------------------------------------------------ sleep_helper_install, finder_sleep_item
 * The "Sleep" of the Finder's menus ('fmnu' 512 and 518) has the command 'lkws', which D11E4's Finder switches off
 * in SetupMenu and answers with nothing in Command. The first operation adds our "Sleep Helper" to "Mac OS Folder"
 * (background only; puts the Mac into light sleep). The second switches the item on and makes it start the helper,
 * through the code finder_shutdown_asks added: a failed launch shows the same alert with "Sleep Helper". The creator
 * is not the shut down helpers' 'SdHp': a running shut down helper takes a later program of its own creator for its
 * successor. */
#define SLEEP_HELPER_PEF "SleepHelper.pef"
#define SLEEP_HELPER_PEF_SHA256 "a1915f711ca51e6875092a73ca2a03e6d7a294a3df120b290380ae9d43cca1ce"
#define SLEEP_HELPER_NAME "Sleep Helper"

static void apply_sleep_helper_install(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                       const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    uint32_t system;
    ch_buf pef, rsrc;
    ch_hcopy_file f;
    size_t rec;

    if (has_file(files, n_files, ":Mac OS Folder:" SLEEP_HELPER_NAME))
        ch_die("the sleep helper is already on the disk; refusing to install it again");
    system = ch_hcopy_child_folder(ct, 2, "Mac OS Folder");
    if (system == 0)
        ch_die("the disk has no \"Mac OS Folder\"");
    rec = ch_hcopy_folder_record(ct, system);
    read_own_pef(in, SLEEP_HELPER_PEF, SLEEP_HELPER_PEF_SHA256, &pef);
    ch_cfmapp_rsrc(SLEEP_HELPER_NAME, 0, 256, 0x14C0u, &rsrc); /* as the shut down helpers */
    memset(&f, 0, sizeof f);
    f.folder_id = system;
    f.name = SLEEP_HELPER_NAME;
    f.type = (const uint8_t *)"APPL";
    f.creator = (const uint8_t *)"SpHp";
    f.data = pef.p;
    f.data_len = pef.len;
    f.rsrc = rsrc.p;
    f.rsrc_len = rsrc.len;
    f.cr_dat = ch_rd32(ct->p + rec + 10);
    f.md_dat = ch_rd32(ct->p + rec + 14);
    f.label = SLEEP_HELPER_NAME;
    ch_hcopy_add_file(work, v, &f);
    ch_buf_free(&rsrc);
    ch_buf_free(&pef);
}

/* Three places in the Finder. The dispatch of 'lkws' is sent elsewhere:
 *   SetupMenu__12TApplication+0x40 (code+0x31C7C): "beq" now to code+0x31E1C, which switches the item on.
 *   Command__12TApplication+0x11C (code+0x31FE0): "beq" now to code+0x32568, the case of 'slep', which no menu
 *   item of D11E4 has. There two words call the appended ones, then leave the command at code+0x32854.
 * The appended words make the stack frame of the F-58 code, point r30 at "Sleep Helper" and go on in that code
 * where it has its name (word 13): FindFolder, FSMakeFSSpec, LaunchApplication or the alert, and its return. */
#define FINDER_SLEEP_IN_SHA256 FINDER_SHUTDOWN_OUT_SHA256
#define FINDER_SLEEP_OUT_SHA256 "16abea5cb66575f95bece8c2e801ea004980f5f302288db38b9808d88332ab5e"
#define FINDER_SLEEP_SETUP 0x31C7Cu   /* "beq" of 'lkws' in SetupMenu */
#define FINDER_SLEEP_DISPATCH 0x31FE0u /* "beq" of 'lkws' in Command */
#define FINDER_SLEEP_ENABLE 0x31E1Cu
#define FINDER_SLEEP_COMMAND 0x32568u
#define FINDER_SLEEP_DONE 0x32854u
#define FINDER_SHUTDOWN_CODE 0x184604u                        /* where finder_shutdown_asks put its code */
#define FINDER_SHUTDOWN_NAMED (FINDER_SHUTDOWN_CODE + 13u * 4u) /* r30 = the program's name from here on */

static void finder_sleep_code(uint32_t base, ch_buf *out)
{
    ch_lasm a;
    size_t mflr_at;
    uint8_t name[28]; /* with the nine words before it: 64 bytes, so the section after the code stays aligned */

    la_init(&a, base);
    la_w(&a, 0x7C0802A6u); la_w(&a, 0x90010008u);      /* mflr r0; stw r0,8(r1) */
    la_w(&a, 0x93E1FFFCu); la_w(&a, 0x93C1FFF8u);      /* save r31, r30 */
    la_w(&a, 0x9421FF00u);                             /* stwu r1,-256(r1) */
    la_w(&a, 0x48000005u);                             /* bl .+4: where are we */
    mflr_at = a.n;
    la_w(&a, 0x7FC802A6u);                             /* mflr r30 */
    la_w(&a, 0x3BDE0000u);                             /* addi r30,r30,"Sleep Helper" */
    la_br(&a, LA_B, LA_ABS, FINDER_SHUTDOWN_NAMED);
    a.w[mflr_at + 1] |= (uint32_t)(4 * (a.n - mflr_at));
    la_emit(&a, out);
    memset(name, 0, sizeof name);
    name[0] = sizeof SLEEP_HELPER_NAME - 1;
    memcpy(name + 1, SLEEP_HELPER_NAME, sizeof SLEEP_HELPER_NAME - 1);
    ch_buf_put(out, name, sizeof name);
}

static void finder_sleep_fork(const ch_buf *old, const char *sha_in, const char *sha_out, ch_buf *out)
{
    static const struct {
        uint32_t off, w;
    } want[] = {
        { FINDER_SLEEP_SETUP, 0x418200B4u },         { FINDER_SLEEP_ENABLE, 0x38000002u },
        { FINDER_SLEEP_DISPATCH, 0x41820874u },
        { FINDER_SLEEP_COMMAND, 0x80628E5Cu },       { FINDER_SLEEP_COMMAND + 4u, 0x80630000u },
        { FINDER_SLEEP_DONE, 0x800104D8u },          { FINDER_SHUTDOWN_CODE, 0x7C0802A6u },
        { FINDER_SHUTDOWN_NAMED, 0x38608000u },
    };
    size_t code_off, code_len, k;
    ch_buf body;
    uint32_t at;
    uint8_t *code;
    char sha[65];

    ch_sha256_hex(old->p, old->len, sha);
    if (old->len < 40 + 28 || strcmp(sha, sha_in) != 0)
        ch_die("Finder is not the known input; refusing the sleep patch");
    code_off = ch_rd32(old->p + 40 + 20);
    code_len = ch_rd32(old->p + 40 + 16);
    if (code_off + code_len > old->len || code_len < FINDER_SHUTDOWN_NAMED + 4u)
        ch_die("unexpected Finder layout; refusing the sleep patch");
    for (k = 0; k < N_WORDS(want); k++)
        if (ch_rd32(old->p + code_off + want[k].off) != want[k].w)
            ch_die("unexpected Finder bytes at code+0x%x", (unsigned)want[k].off);
    finder_sleep_code((uint32_t)code_len, &body);
    ch_pef_grow_code_section(old->p, old->len, body.p, body.len, out, &at);
    ch_buf_free(&body);
    if (at != (uint32_t)code_len)
        ch_die("unexpected Finder code growth");
    code = out->p + ch_rd32(out->p + 40 + 20);
    /* "beq" (0x41820000) with the new distance in its low half */
    ch_wr32(code + FINDER_SLEEP_SETUP, 0x41820000u | (FINDER_SLEEP_ENABLE - FINDER_SLEEP_SETUP));
    ch_wr32(code + FINDER_SLEEP_DISPATCH, 0x41820000u | (FINDER_SLEEP_COMMAND - FINDER_SLEEP_DISPATCH));
    ch_wr32(code + FINDER_SLEEP_COMMAND, ch_ppc_branch(FINDER_SLEEP_COMMAND, at, 1));
    ch_wr32(code + FINDER_SLEEP_COMMAND + 4u,
            ch_ppc_branch(FINDER_SLEEP_COMMAND + 4u, FINDER_SLEEP_DONE, 0));
    ch_sha256_hex(out->p, out->len, sha);
    if (sha_out != NULL && strcmp(sha, sha_out) != 0)
        ch_die("the Finder sleep result is not the expected bytes");
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_finder_sleep(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                  ch_buf *out)
{
    finder_sleep_fork(fork, sha_in_override ? sha_in_override : FINDER_SLEEP_IN_SHA256,
                      sha_out_override ? sha_out_override : FINDER_SLEEP_OUT_SHA256, out);
}
#endif

static void apply_finder_sleep_item(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                    const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, FINDER_PATH_SUFFIX);
    ch_buf old, new;

    (void)in;
    if (!has_file(files, n_files, ":Mac OS Folder:" SLEEP_HELPER_NAME))
        ch_die("the sleep helper is not on the disk; refusing the Finder sleep patch");
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    finder_sleep_fork(&old, FINDER_SLEEP_IN_SHA256, FINDER_SLEEP_OUT_SHA256, &new);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "Finder", &new, ct);
    ch_buf_free(&new);
}

/* ------------------------------------------------------------------ finder_resolve_alias_tokens (F-70)
 * Choosing a control panel, a folder alias or a folder that was never opened in the Apple menu did nothing and
 * showed no alert. TsmItem::Open sends the Finder "open" ('aevt'/'odoc') with a list of one alias; the Finder's
 * TCoreSuite::DoOpen (code+0x11C728) takes '----' and calls TDescriptor::Resolve, then TTokenDescriptor::TokenObject,
 * then the object's AECommand. In D11E4's Finder Resolve (TDescriptor::Resolve(const TAETransaction&, short,
 * TDescriptor*), code+0x10E38; the other overload, code+0x10D90, calls it) is a stub: it returns a null token without
 * looking at the descriptor, so TokenObject fails with -1728 and ProcessError drops the error (the sender is told
 * errn 0). Measured with a trace Finder (build/x1r_work/logs/x1t_r3.log): DoOpen is followed at once by ProcessError,
 * no AECommand, for an alias list, an 'fss ' list and a bare alias alike. (The eleven callers of Resolve are the
 * Finder's other Apple event handlers; none of them can have worked.)
 * The new Resolve covers what the Apple menu and every program that opens items in the Finder send: a descriptor
 * that is an alias, an 'fss ' (coerced to an alias by the Finder's own handler) or a list of them, with the
 * semantics of TDescriptor::CountItems/GetNthItem (a lone item counts as a list of one). For each item: the alias is
 * followed with FollowFinderAlias (no from-file, no logon, as the Alias Manager takes a nil from-file), the
 * FSSpec becomes the Finder's object with TDesktop::FromName(desktop, vRefNum, name, parID), exactly as
 * AliasToIcon does at its end, and TTokenDescriptor::AdoptToken puts it into the token (it merges a second item
 * with the first through the Finder's merge procedure). An 'obj ' item is skipped (the token stays null, -1728
 * as before): the Finder's object-specifier resolver, ResolveObjectSpecifier (code+0x9FAC8), is NOT switched on here.
 * A failing alias or a missing object Fails (an alias error, or 0x01F4001D as AliasToIcon) as AliasToIcon does; DoOpen
 * catches it.
 * The entry word at code+0x10E38 becomes a branch to the appended code (85 words; 352 B with padding). DEVIATION from
 * D11E4: Apple Events that name items by alias or FSSpec now resolve in the Finder. */
#define FINDER_RESOLVE_IN_SHA256 FINDER_SLEEP_OUT_SHA256
#define FINDER_RESOLVE_OUT_SHA256 "6f478119c0cec40acfcf02c5aaecbe756506b34729aa38fb6ece2ce775674f2c"
#define FINDER_RESOLVE_ENTRY 0x10E38u
#define FINDER_RESOLVE_END 0x10EA0u
enum { RS_LOOP, RS_DONE, RS_HAVE, RS_SKIP, RS_ERRA, RS_ERRB };

static void finder_resolve_code(uint32_t base, ch_buf *out)
{
    ch_lasm a;
    ch_buf raw;
    size_t pad;

    la_init(&a, base);
    la_w(&a, 0x7C0802A6u); /* mflr r0 */
    la_w(&a, 0x90010008u); /* stw r0,8(r1) */
    la_w(&a, 0xBF61FFECu); /* stmw r27,-20(r1) */
    la_w(&a, 0x9421FDE0u); /* stwu r1,-0x220(r1) */
    la_w(&a, 0x7C7F1B78u); /* mr r31,r3  ret */
    la_w(&a, 0x7C9E2378u); /* mr r30,r4  the descriptor */
    la_w(&a, 0x3C606E75u); /* lis r3,'nu' */
    la_w(&a, 0x38636C6Cu); /* addi r3,r3,'ll' */
    la_w(&a, 0x907F0000u); /* stw r3,0(r31) */
    la_w(&a, 0x38000000u); /* li r0,0 */
    la_w(&a, 0x901F0004u); /* stw r0,4(r31) */
    la_w(&a, 0x7FC3F378u); /* mr r3,r30 */
    la_br(&a, LA_BL, LA_ABS, 0xF69Cu); /* CountItems */
    la_w(&a, 0x7C7D1B78u); /* mr r29,r3  n */
    la_w(&a, 0x3B800001u); /* li r28,1  i */
    la_label(&a, RS_LOOP);
    la_w(&a, 0x2C1D0000u); /* cmpwi r29,0 */
    la_br(&a, LA_BEQ, RS_DONE, 0); /* beq done */
    la_w(&a, 0x38610050u); /* addi r3,r1,0x50 */
    la_w(&a, 0x7FC4F378u); /* mr r4,r30 */
    la_w(&a, 0x7F85E378u); /* mr r5,r28 */
    la_w(&a, 0x3CC02A2Au); /* lis r6,'**' */
    la_w(&a, 0x60C62A2Au); /* ori r6,r6,'**' */
    la_w(&a, 0x38E00000u); /* li r7,0 */
    la_br(&a, LA_BL, LA_ABS, 0xF770u); /* GetNthItem */
    la_w(&a, 0x80010050u); /* lwz r0,0x50(r1)  the item type */
    la_w(&a, 0x3C60616Cu); /* lis r3,'al' */
    la_w(&a, 0x60636973u); /* ori r3,r3,'is' */
    la_w(&a, 0x7C001840u); /* cmplw r0,r3 */
    la_br(&a, LA_BEQ, RS_HAVE, 0); /* beq have */
    la_w(&a, 0x3C806F62u); /* lis r4,'ob' */
    la_w(&a, 0x60846A20u); /* ori r4,r4,'j ' */
    la_w(&a, 0x7C002040u); /* cmplw r0,r4 */
    la_br(&a, LA_BEQ, RS_SKIP, 0); /* beq skip */
    la_w(&a, 0x38610058u); /* addi r3,r1,0x58 */
    la_w(&a, 0x38810050u); /* addi r4,r1,0x50 */
    la_w(&a, 0x3CA0616Cu); /* lis r5,'al' */
    la_w(&a, 0x60A56973u); /* ori r5,r5,'is' */
    la_br(&a, LA_BL, LA_ABS, 0xEC68u); /* Coerce */
    la_w(&a, 0x38610050u); /* addi r3,r1,0x50 */
    la_br(&a, LA_BL, LA_ABS, 0xDF98u); /* Dispose */
    la_w(&a, 0x80610058u); /* lwz r3,0x58(r1) */
    la_w(&a, 0x8001005Cu); /* lwz r0,0x5C(r1) */
    la_w(&a, 0x90610050u); /* stw r3,0x50(r1) */
    la_w(&a, 0x90010054u); /* stw r0,0x54(r1) */
    la_label(&a, RS_HAVE);
    la_w(&a, 0x38600000u); /* li r3,0  fromFile */
    la_w(&a, 0x80810054u); /* lwz r4,0x54(r1)  the alias handle */
    la_w(&a, 0x38A00000u); /* li r5,0  no logon */
    la_w(&a, 0x38C10060u); /* addi r6,r1,0x60  FSSpec */
    la_w(&a, 0x38E100B0u); /* addi r7,r1,0xB0  wasChanged */
    la_br(&a, LA_BL, LA_ABS, 0x176660u); /* FollowFinderAlias glue */
    la_w(&a, 0x80410014u); /* lwz r2,0x14(r1) */
    la_w(&a, 0x7C630735u); /* extsh. r3,r3 */
    la_br(&a, LA_BNE, RS_ERRA, 0); /* bne erra */
    la_w(&a, 0x38610110u); /* addi r3,r1,0x110  the TString */
    la_w(&a, 0x38810066u); /* addi r4,r1,0x66  the name */
    la_br(&a, LA_BL, LA_ABS, 0x1EDE4u); /* TString::TString(uchar*) */
    la_w(&a, 0x81228DACu); /* lwz r9,-0x7254(r2) */
    la_w(&a, 0x80690000u); /* lwz r3,0(r9)  the Desktop */
    la_w(&a, 0xA8810060u); /* lha r4,0x60(r1)  vRefNum */
    la_w(&a, 0x38A10110u); /* addi r5,r1,0x110 */
    la_w(&a, 0x80C10062u); /* lwz r6,0x62(r1)  parID */
    la_br(&a, LA_BL, LA_ABS, 0x3FDCCu); /* TDesktop::FromName */
    la_w(&a, 0x2C030000u); /* cmpwi r3,0 */
    la_br(&a, LA_BEQ, RS_ERRB, 0); /* beq errb */
    la_w(&a, 0x7C641B78u); /* mr r4,r3 */
    la_w(&a, 0x7FE3FB78u); /* mr r3,r31 */
    la_br(&a, LA_BL, LA_ABS, 0x125F8u); /* AdoptToken */
    la_label(&a, RS_SKIP);
    la_w(&a, 0x38610050u); /* addi r3,r1,0x50 */
    la_br(&a, LA_BL, LA_ABS, 0xDF98u); /* Dispose */
    la_w(&a, 0x3B9C0001u); /* addi r28,r28,1 */
    la_w(&a, 0x3BBDFFFFu); /* addi r29,r29,-1 */
    la_br(&a, LA_B, RS_LOOP, 0); /* b loop */
    la_label(&a, RS_DONE);
    la_w(&a, 0x80010228u); /* lwz r0,0x228(r1) */
    la_w(&a, 0x38210220u); /* addi r1,r1,0x220 */
    la_w(&a, 0x7C0803A6u); /* mtlr r0 */
    la_w(&a, 0xBB61FFECu); /* lmw r27,-20(r1) */
    la_w(&a, 0x4E800020u); /* blr */
    la_label(&a, RS_ERRA);
    la_w(&a, 0x38800000u); /* li r4,0 */
    la_br(&a, LA_BL, LA_ABS, 0x222Cu); /* Fail */
    la_w(&a, 0x60000000u); /* nop */
    la_label(&a, RS_ERRB);
    la_w(&a, 0x3C6001F4u); /* lis r3,0x1F4 */
    la_w(&a, 0x6063001Du); /* ori r3,r3,0x1D */
    la_w(&a, 0x38800000u); /* li r4,0 */
    la_br(&a, LA_BL, LA_ABS, 0x222Cu); /* Fail */
    la_w(&a, 0x60000000u); /* nop */
    la_emit(&a, &raw);
    pad = (16u - (raw.len & 15u)) & 15u;
    ch_buf_init(out);
    ch_buf_put(out, raw.p, raw.len);
    while (pad--)
        ch_buf_u32(out, 0x60000000u); /* nop */
    ch_buf_free(&raw);
}

static void finder_resolve_fork(const ch_buf *old, const char *sha_in, const char *sha_out, ch_buf *out)
{
    static const struct {
        uint32_t off, w;
    } want[] = {
        { FINDER_RESOLVE_ENTRY, 0x7C0802A6u },      { FINDER_RESOLVE_ENTRY + 4u, 0x93E1FFFCu },
        { FINDER_RESOLVE_END, 0x4E800020u },        { 0xF69Cu, 0x7C0802A6u },  /* CountItems */
        { 0xF770u, 0x7C0802A6u },                   { 0xEC68u, 0x7C0802A6u },  /* GetNthItem, Coerce */
        { 0xDF98u, 0x7C0802A6u },                   { 0x1EDE4u, 0x7C0802A6u }, /* Dispose, TString(uchar*) */
        { 0x3FDCCu, 0x7C0802A6u },                  { 0x125F8u, 0x7C0802A6u }, /* FromName, AdoptToken */
        { 0x222Cu, 0x7C0802A6u },                   { 0x176660u, 0x81828010u }, /* Fail, FollowFinderAlias glue */
    };
    size_t code_off, code_len, k;
    ch_buf body;
    uint32_t at;
    uint8_t *code;
    char sha[65];

    ch_sha256_hex(old->p, old->len, sha);
    if (old->len < 40 + 28 || strcmp(sha, sha_in) != 0)
        ch_die("Finder is not the known input; refusing the Resolve patch");
    code_off = ch_rd32(old->p + 40 + 20);
    code_len = ch_rd32(old->p + 40 + 16);
    if (code_off + code_len > old->len || code_len < 0x176660u + 4u)
        ch_die("unexpected Finder layout; refusing the Resolve patch");
    for (k = 0; k < N_WORDS(want); k++)
        if (ch_rd32(old->p + code_off + want[k].off) != want[k].w)
            ch_die("unexpected Finder bytes at code+0x%x", (unsigned)want[k].off);
    finder_resolve_code((uint32_t)code_len, &body);
    ch_pef_grow_code_section(old->p, old->len, body.p, body.len, out, &at);
    ch_buf_free(&body);
    if (at != (uint32_t)code_len)
        ch_die("unexpected Finder code growth");
    code = out->p + ch_rd32(out->p + 40 + 20);
    ch_wr32(code + FINDER_RESOLVE_ENTRY, ch_ppc_branch(FINDER_RESOLVE_ENTRY, at, 0));
    ch_sha256_hex(out->p, out->len, sha);
    if (sha_out != NULL && sha_out[0] != 0 && strcmp(sha, sha_out) != 0)
        ch_die("the Finder Resolve result is not the expected bytes (%s)", sha);
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_finder_resolve(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                    ch_buf *out)
{
    finder_resolve_fork(fork, sha_in_override ? sha_in_override : FINDER_RESOLVE_IN_SHA256,
                        sha_out_override ? sha_out_override : FINDER_RESOLVE_OUT_SHA256, out);
}
#endif

static void apply_finder_resolve_alias_tokens(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                              const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, FINDER_PATH_SUFFIX);
    ch_buf old, new;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    finder_resolve_fork(&old, FINDER_RESOLVE_IN_SHA256, FINDER_RESOLVE_OUT_SHA256, &new);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "Finder", &new, ct);
    ch_buf_free(&new);
}

/* ------------------------------------------------------------------ finder_apple_menu_doc_to_finder (F-70, part 2)
 * TsmItem::Open (the Apple menu's own code, code+0x14C380) opens a document through its owning program:
 * FindApplication (running processes with the creator, then the desktop database of the volume and of every
 * volume: PBDTGetAPPL) and LaunchWithDocuments(program). When no program is found it does nothing at all: the
 * `beq` at code+0x14C4C0 leaves the function, so the pick shows no alert and no window. (Folders, aliases and
 * control panels already go to the Finder, which opens them with its own database and its own alerts; the
 * Finder's double-click on the same document found SimpleText where the menu did not, on the F-70 test disk.)
 * The branch now goes to the code that sends the item to the Finder (code+0x14C4E4, the path of aliases): the
 * Finder looks the program up itself, opens the document, or shows its alert (application not found).
 * One word: 41 82 00 58 -> 41 82 00 24 (beq to code+0x14C518 becomes beq to code+0x14C4E4).
 * DEVIATION from D11E4: an Apple menu document whose program the desktop database does not know is handed to
 * the Finder instead of being dropped. */
#define FINDER_APMENU_IN_SHA256 FINDER_RESOLVE_OUT_SHA256
#define FINDER_APMENU_SHA_MSG "Finder is not the known input; refusing the Apple menu document patch"
#define FINDER_APMENU_SITE_MSG "unexpected Finder bytes at code+0x%x (TsmItem::Open)"
static const uint8_t finder_apmenu_ctx1[8] = { 0x7C, 0x7F, 0x1B, 0x78, 0x28, 0x1F, 0x00, 0x00 };
static const uint8_t finder_apmenu_old[4] = { 0x41, 0x82, 0x00, 0x58 };
static const uint8_t finder_apmenu_new[4] = { 0x41, 0x82, 0x00, 0x24 };
static const uint8_t finder_apmenu_ctx2[8] = { 0x7F, 0xC3, 0xF3, 0x78, 0x48, 0x00, 0x03, 0xC9 };
static const ch_site_patch finder_apmenu_ps[3] = { { 0x14C4B8u, finder_apmenu_ctx1, finder_apmenu_ctx1, 8 },
                                                   { 0x14C4C0u, finder_apmenu_old, finder_apmenu_new, 4 },
                                                   { 0x14C4E4u, finder_apmenu_ctx2, finder_apmenu_ctx2, 8 } };

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_finder_apmenu_patch(ch_buf *fork, const char *sha_override)
{
    patch_sites_in_fork(fork, sha_override ? sha_override : FINDER_APMENU_IN_SHA256, FINDER_APMENU_SHA_MSG,
                        FINDER_APMENU_SITE_MSG, finder_apmenu_ps, 3);
}
#endif

static void apply_finder_apple_menu_doc_to_finder(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                  const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    install_site_patches(work, v, files, n_files, FINDER_PATH_SUFFIX, FINDER_APMENU_IN_SHA256,
                         FINDER_APMENU_SHA_MSG, FINDER_APMENU_SITE_MSG, finder_apmenu_ps, 3);
}

/* ------------------------------------------------------------------ finder_apple_menu_folder_alias_submenu
 * A real folder in Apple Menu Items already becomes a submenu: TsmItem::Constructor (code+0x14C230) sets item+0x15C
 * (is a folder), +0x160 (the folder's dirID) and +0x50 (its volume) for a directory, and TAppleMenu::AddAppleMenuItems
 * (+0x14AAA4) then attaches a child menu, which TAppleMenu::MenuSelectionChangedProc (+0x14AF7C) fills from a fresh
 * TsmFolder on every hover. An ALIAS to a folder (the "Control Panels" entry, as System 7.5.5 keeps it) stayed a plain row.
 * After the constructor's own work (hook: the word at code+0x14C2DC, `li r0,0`, becomes a branch to appended code
 * that does that word and the next one first) the code looks at the file's Finder flags. If the item is a file
 * with the alias bit (0x8000): it opens the alias file's resource fork read-only, loads 'alis' 0 and calls the Alias
 * Manager's FollowFinderAlias with the alias file as from-file and logon false. In D11E4's Aliases library that call
 * is MatchAlias with rules 0x500 (search, search relative first) and WITHOUT kARMMountVol, so no volume is mounted and
 * no mount dialog can come up while the menu is built (read in Aliases code+0x2F2C; the Alias Manager's
 * dialogs are all behind the mount path). The result is an FSSpec; the code asks the file system about it with
 * PBGetCatInfo (index 0) and only when that call succeeds AND the target has the directory bit does it set +0x160 (the
 * target's own dirID), +0x50 (its volume) and +0x15C (1). Every other outcome (no resource fork, no 'alis', alias not
 * resolved, target a file, any error) leaves the row exactly as it is without the patch: the three fields are written
 * after the last call. The alias file's own spec (item+0) is not touched, so aliases to documents and programs open as
 * before. The current resource file is restored. If the alias file was already open (the Resources library then hands
 * back the existing file's reference number and does NOT make it the current resource file, read in ResourcesLib
 * ModernOpenResFileCommon), the code leaves that file alone (no CloseResFile of another client's file) and leaves
 * the row as it is. It tells by two numbers: CurResFile after the open is not the number returned, or, when that
 * file was already the current one, the number returned is the one that was current before the open. A file opened
 * here cannot get that number, because the file current before the open still holds it.
 * The code runs in a frame of its own (0xB0 bytes below the constructor's); every call is followed by the TOC reload
 * `lwz r2,0x14(r1)` like the constructor's calls. It uses only volatile registers and the stack, r27-r31 are the
 * constructor's and stay unchanged.
 * General: every alias to a folder in Apple Menu Items becomes a submenu. To restrict it to one entry compare the name
 * at item+0x58 (Pascal string) with "Control Panels" before the stwu (the only place that knows the name).
 * One hook word plus 82 appended words (no padding). DEVIATION from D11E4: folder aliases in Apple Menu Items are submenus. */
#define FINDER_FSUB_IN_SHA256 "26029b1951281b8120b632b54be937a0d11372d9ab8bbc48e4c50ffd3ac7e4ed"
#define FINDER_FSUB_OUT_SHA256 "9a9ae86e7da0aadfa0db9946854eeba777dbacc4017845933f5af7468afa3937"
#define FINDER_FSUB_HOOK 0x14C2DCu
#define FINDER_FSUB_BACK 0x14C2E4u
enum { FS_CLOSE, FS_NORES, FS_POP, FS_EXIT };

static void finder_fsub_code(uint32_t base, ch_buf *out)
{
    ch_lasm a;
    ch_buf raw;

    la_init(&a, base);
    la_w(&a, 0x38000000U); /* li r0,0 */
    la_w(&a, 0x901F0158U); /* stw r0,344(r31) */
    la_w(&a, 0x881E001EU); /* lbz r0,30(r30) */
    la_w(&a, 0x70000010U); /* andi. r0,r0,16 */
    la_br(&a, LA_BNE, FS_EXIT, 0);
    la_w(&a, 0xA01E0028U); /* lhz r0,40(r30) */
    la_w(&a, 0x70008000U); /* andi. r0,r0,32768 */
    la_br(&a, LA_BEQ, FS_EXIT, 0);
    la_w(&a, 0x9421FF50U); /* stwu r1,-176(r1) */
    la_w(&a, 0x3800FFFFU); /* li r0,-1 */
    la_w(&a, 0x9001008CU); /* stw r0,140(r1) */
    la_br(&a, LA_BL, LA_ABS, 0x174110u); /* CUR */
    la_w(&a, 0x80410014U); /* lwz r2,20(r1) */
    la_w(&a, 0xB0610038U); /* sth r3,56(r1) */
    la_w(&a, 0x7FE3FB78U); /* mr r3,r31 */
    la_w(&a, 0x38800001U); /* li r4,1 */
    la_br(&a, LA_BL, LA_ABS, 0x176C00u); /* OPENRES */
    la_w(&a, 0x80410014U); /* lwz r2,20(r1) */
    la_w(&a, 0xB061003AU); /* sth r3,58(r1) */
    la_w(&a, 0x7C600735U); /* extsh. r0,r3 */
    la_br(&a, LA_BEQ, FS_NORES, 0);
    la_w(&a, 0x2C00FFFFU); /* cmpwi r0,-1 */
    la_br(&a, LA_BEQ, FS_NORES, 0);
    la_br(&a, LA_BL, LA_ABS, 0x174110u); /* CUR */
    la_w(&a, 0x80410014U); /* lwz r2,20(r1) */
    la_w(&a, 0x7C630734U); /* extsh r3,r3 */
    la_w(&a, 0xA801003AU); /* lha r0,58(r1) */
    la_w(&a, 0x7C030000U); /* cmpw r3,r0 */
    la_br(&a, LA_BNE, FS_NORES, 0);
    la_w(&a, 0xA8610038U); /* lha r3,56(r1) */
    la_w(&a, 0x7C030000U); /* cmpw r3,r0 */
    la_br(&a, LA_BEQ, FS_NORES, 0); /* current before the open: open, and current, before us */
    la_w(&a, 0x3C60616CU); /* lis r3,24940 */
    la_w(&a, 0x60636973U); /* ori r3,r3,26995 */
    la_w(&a, 0x38800000U); /* li r4,0 */
    la_br(&a, LA_BL, LA_ABS, 0x1752B0u); /* GET1 */
    la_w(&a, 0x80410014U); /* lwz r2,20(r1) */
    la_w(&a, 0x9061003CU); /* stw r3,60(r1) */
    la_w(&a, 0x2C030000U); /* cmpwi r3,0 */
    la_br(&a, LA_BEQ, FS_CLOSE, 0);
    la_w(&a, 0x7FE3FB78U); /* mr r3,r31 */
    la_w(&a, 0x8081003CU); /* lwz r4,60(r1) */
    la_w(&a, 0x38A00000U); /* li r5,0 */
    la_w(&a, 0x38C10044U); /* addi r6,r1,68 */
    la_w(&a, 0x38E10040U); /* addi r7,r1,64 */
    la_br(&a, LA_BL, LA_ABS, 0x176660u); /* FOLLOW */
    la_w(&a, 0x80410014U); /* lwz r2,20(r1) */
    la_w(&a, 0x7C630734U); /* extsh r3,r3 */
    la_w(&a, 0x9061008CU); /* stw r3,140(r1) */
    la_label(&a, FS_CLOSE);
    la_w(&a, 0xA861003AU); /* lha r3,58(r1) */
    la_br(&a, LA_BL, LA_ABS, 0x176348u); /* CLOSERES */
    la_w(&a, 0x80410014U); /* lwz r2,20(r1) */
    la_label(&a, FS_NORES);
    la_w(&a, 0xA8610038U); /* lha r3,56(r1) */
    la_br(&a, LA_BL, LA_ABS, 0x174230u); /* USERES */
    la_w(&a, 0x80410014U); /* lwz r2,20(r1) */
    la_w(&a, 0x8001008CU); /* lwz r0,140(r1) */
    la_w(&a, 0x2C000000U); /* cmpwi r0,0 */
    la_br(&a, LA_BNE, FS_POP, 0);
    la_w(&a, 0xA8010044U); /* lha r0,68(r1) */
    la_w(&a, 0xB01E0016U); /* sth r0,22(r30) */
    la_w(&a, 0x80010046U); /* lwz r0,70(r1) */
    la_w(&a, 0x901E0030U); /* stw r0,48(r30) */
    la_w(&a, 0x3801004AU); /* addi r0,r1,74 */
    la_w(&a, 0x901E0012U); /* stw r0,18(r30) */
    la_w(&a, 0x38000000U); /* li r0,0 */
    la_w(&a, 0xB01E001CU); /* sth r0,28(r30) */
    la_w(&a, 0x7FC3F378U); /* mr r3,r30 */
    la_br(&a, LA_BL, LA_ABS, 0x1761F8u); /* GETCAT */
    la_w(&a, 0x80410014U); /* lwz r2,20(r1) */
    la_w(&a, 0x7C600735U); /* extsh. r0,r3 */
    la_br(&a, LA_BNE, FS_POP, 0);
    la_w(&a, 0x881E001EU); /* lbz r0,30(r30) */
    la_w(&a, 0x70000010U); /* andi. r0,r0,16 */
    la_br(&a, LA_BEQ, FS_POP, 0);
    la_w(&a, 0x801E0030U); /* lwz r0,48(r30) */
    la_w(&a, 0x901F0160U); /* stw r0,352(r31) */
    la_w(&a, 0xA8010044U); /* lha r0,68(r1) */
    la_w(&a, 0xB01F0050U); /* sth r0,80(r31) */
    la_w(&a, 0x38000001U); /* li r0,1 */
    la_w(&a, 0x981F015CU); /* stb r0,348(r31) */
    la_label(&a, FS_POP);
    la_w(&a, 0x382100B0U); /* addi r1,r1,176 */
    la_label(&a, FS_EXIT);
    la_br(&a, LA_B, LA_ABS, 0x14C2E4u); /* back to the constructor */
    la_emit(&a, &raw);
    ch_buf_init(out);
    ch_buf_put(out, raw.p, raw.len);
    ch_buf_free(&raw);
}

static void finder_fsub_fork(const ch_buf *old, const char *sha_in, const char *sha_out, ch_buf *out)
{
    static const struct {
        uint32_t off, w;
    } want[] = {
        { 0x14C230u, 0x7C0802A6u }, { 0x14C26Cu, 0x48029F8Du }, { 0x14C274u, 0x881E001Eu },
        { FINDER_FSUB_HOOK, 0x38000000u }, { FINDER_FSUB_HOOK + 4u, 0x901F0158u },
        { FINDER_FSUB_BACK, 0x800100C8u },
        { 0x174110u, 0x818289B4u }, { 0x174230u, 0x81828960u }, { 0x176348u, 0x81828984u },
        { 0x176C00u, 0x818289ACu }, { 0x1752B0u, 0x81828958u }, { 0x176660u, 0x81828010u },
        { 0x1761F8u, 0x81828324u }, /* glue: CurResFile, UseResFile, CloseResFile, FSpOpenResFile, Get1Resource,
                                       FollowFinderAlias, PBGetCatInfoSync */
    };
    size_t code_off, code_len, k;
    ch_buf body;
    uint32_t at;
    uint8_t *code;
    char sha[65];

    ch_sha256_hex(old->p, old->len, sha);
    if (old->len < 40 + 28 || strcmp(sha, sha_in) != 0)
        ch_die("Finder is not the known input; refusing the folder alias submenu patch");
    code_off = ch_rd32(old->p + 40 + 20);
    code_len = ch_rd32(old->p + 40 + 16);
    if (code_off + code_len > old->len || code_len < 0x176C00u + 4u)
        ch_die("unexpected Finder layout; refusing the folder alias submenu patch");
    for (k = 0; k < N_WORDS(want); k++)
        if (ch_rd32(old->p + code_off + want[k].off) != want[k].w)
            ch_die("unexpected Finder bytes at code+0x%x (folder alias submenu)", (unsigned)want[k].off);
    finder_fsub_code((uint32_t)code_len, &body);
    ch_pef_grow_code_section(old->p, old->len, body.p, body.len, out, &at);
    ch_buf_free(&body);
    if (at != (uint32_t)code_len)
        ch_die("unexpected Finder code growth");
    code = out->p + ch_rd32(out->p + 40 + 20);
    ch_wr32(code + FINDER_FSUB_HOOK, ch_ppc_branch(FINDER_FSUB_HOOK, at, 0));
    ch_sha256_hex(out->p, out->len, sha);
    if (sha_out != NULL && sha_out[0] != 0 && strcmp(sha, sha_out) != 0)
        ch_die("the Finder folder alias submenu result is not the expected bytes (%s)", sha);
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_finder_fsub(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                 ch_buf *out)
{
    finder_fsub_fork(fork, sha_in_override ? sha_in_override : FINDER_FSUB_IN_SHA256,
                     sha_out_override ? sha_out_override : FINDER_FSUB_OUT_SHA256, out);
}
#endif

static void apply_finder_apple_menu_folder_alias_submenu(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                         const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, FINDER_PATH_SUFFIX);
    ch_buf old, new;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    finder_fsub_fork(&old, FINDER_FSUB_IN_SHA256, FINDER_FSUB_OUT_SHA256, &new);
    ch_buf_free(&old);
    install_d_fork(work, v, ent, "Finder", &new, ct);
    ch_buf_free(&new);
}

/* ------------------------------------------------------------------ systemprocess_one_finder (F-55).
 * A program that ends before the Finder has installed itself makes the program list ask SystemProcess for a
 * Finder ('sys ' 'fndr'); LaunchFinderApp (code+0xF8) started a second one without looking. It now keeps the
 * process serial number of its last successful launch and returns noErr without launching while
 * GetProcessInformation (new import from Processes) still knows that process. A Finder that has ended is
 * launched again. The number is kept in 8 new zero bytes at data+1432; the new import's slot is data+1428
 * (TOC = data+0x54). Two branches lead to 48 appended words:
 *   code+0xF8  (mflr r0): number 0,0, or unknown to GetProcessInformation: go on at code+0xFC; else blr, r3 = 0
 *   code+0x29C (sth r3,128(r1), LaunchApplication's result): after noErr keep launchProcessSN, the field at +20
 *              of the parameter block at 244(r1); go on at code+0x2A0 */
#define SYSTEMPROCESS_PATH ":System Libraries:SystemProcess"
#define SYSTEMPROCESS_IN_SHA256 "ced0f8a73da37c33d49264faff89d706cfe5bccdd7a74a52757c20e3be6580af"
#define SYSTEMPROCESS_OUT_SHA256 "102fa6389ffa8b76fd521095f450815624f1e449c8a189ac2f92c4bac8a53dba"
#define SP_CODE_LEN 0x918u
#define SP_SLOT 1428u
#define SP_DATA_TOTAL 1440u /* the import's slot grows the section to 1432; 8 bytes more */
#define SP_GO 37            /* word of the branch back to code+0xFC */
#define SP_KEEP 38          /* first word reached from code+0x29C */
#define SP_BACK 45          /* word of the branch back to code+0x2A0 */

static const uint32_t sp_words[48] = {
    0x81620544u, 0x81820548u, 0x7D606379u, 0x41820084u, 0x7C0802A6u, 0x90010008u, 0x9421FF70u, 0x90610078u,
    0x9081007Cu, 0x90A10080u, 0x90C10084u, 0x38000000u, 0x3980003Cu, 0x91810038u, 0x9001003Cu, 0x90010070u,
    0x38620544u, 0x38810038u, 0x81820540u, 0x90410014u, 0x800C0000u, 0x804C0004u, 0x7C0903A6u, 0x4E800421u,
    0x80410014u, 0x7C600735u, 0x80610078u, 0x8081007Cu, 0x80A10080u, 0x80C10084u, 0x38210090u, 0x80010008u,
    0x7C0803A6u, 0x4082000Cu, 0x38600000u, 0x4E800020u, 0x7C0802A6u, 0x00000000u, 0xB0610080u, 0x7C600735u,
    0x40820014u, 0x81610108u, 0x8181010Cu, 0x91620544u, 0x91820548u, 0x00000000u, 0x60000000u, 0x60000000u,
};

static void systemprocess_one_finder_fork(const ch_buf *old, const char *sha_in, const char *sha_out, ch_buf *out)
{
    ch_buf imp, c, grown;
    uint32_t slot = 0, code_off, at = 0, i;
    char sha[65];

    ch_sha256_hex(old->p, old->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("SystemProcess is not the known input; refusing the one-Finder patch");
    ch_pef_append_import(old->p, old->len, "Processes", "GetProcessInformation", CH_PEF_TVECT_SYMBOL, 0, &imp,
                         &slot, NULL);
    code_off = ch_rd32(imp.p + 40 + 20);
    if (slot != SP_SLOT || ch_rd32(imp.p + 40 + 16) != SP_CODE_LEN ||
        ch_rd32(imp.p + 40 + 28 + 8) != SP_SLOT + 4u || ch_rd32(imp.p + code_off + 0xF8u) != 0x7C0802A6u ||
        ch_rd32(imp.p + code_off + 0x29Cu) != 0xB0610080u)
        ch_die("unexpected SystemProcess layout; refusing the one-Finder patch");
    ch_wr32(imp.p + 40 + 28 + 8, SP_DATA_TOTAL);
    ch_buf_init(&c);
    for (i = 0; i < 48u; i++) {
        uint32_t word = sp_words[i];
        if (i == SP_GO)
            word = ch_ppc_branch(SP_CODE_LEN + 4u * i, 0xFCu, 0);
        else if (i == SP_BACK)
            word = ch_ppc_branch(SP_CODE_LEN + 4u * i, 0x2A0u, 0);
        ch_buf_u32(&c, word);
    }
    ch_pef_grow_code_section(imp.p, imp.len, c.p, c.len, &grown, &at);
    if (at != SP_CODE_LEN)
        ch_die("SystemProcess code section grew at an unexpected offset");
    code_off = ch_rd32(grown.p + 40 + 20);
    ch_wr32(grown.p + code_off + 0xF8u, ch_ppc_branch(0xF8u, SP_CODE_LEN, 0));
    ch_wr32(grown.p + code_off + 0x29Cu, ch_ppc_branch(0x29Cu, SP_CODE_LEN + 4u * SP_KEEP, 0));
    ch_buf_init(out);
    ch_buf_put(out, grown.p, grown.len);
    ch_sha256_hex(out->p, out->len, sha);
    if (strcmp(sha, sha_out) != 0)
        ch_die("SystemProcess after the one-Finder patch is not the expected bytes (sha256 %s)", sha);
    ch_buf_free(&imp);
    ch_buf_free(&c);
    ch_buf_free(&grown);
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_one_finder_patch(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                      ch_buf *out)
{
    systemprocess_one_finder_fork(fork, sha_in_override ? sha_in_override : SYSTEMPROCESS_IN_SHA256,
                                  sha_out_override ? sha_out_override : SYSTEMPROCESS_OUT_SHA256, out);
}
#endif

static void apply_systemprocess_one_finder(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                           const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, SYSTEMPROCESS_PATH);
    ch_buf old, new_pef;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    systemprocess_one_finder_fork(&old, SYSTEMPROCESS_IN_SHA256, SYSTEMPROCESS_OUT_SHA256, &new_pef);
    install_d_fork(work, v, ent, "SystemProcess", &new_pef, ct);
    ch_buf_free(&old);
    ch_buf_free(&new_pef);
}

/* ------------------------------------------------------------------ quicktime_library_install (item L14).
 * D11E4's installed QuickTimeLib is a placeholder: 971 exports that only call DebugStr. The same release holds
 * the complete native library in "Optional Pieces/QuickTimeLib"; it is Apple's and never committed, so it is
 * read from the user's own release (--quicktime-library PATH: the data fork; PATH.rsrc: the resource fork, raw
 * or AppleDouble). Both forks of the installed file are replaced; name, type, creator, CNID and dates stay.
 * The data fork holds three fragments (cfrg 0): QuickTimeLib (front), QuickTimeComponentsLib and
 * QuickTimeInternalLib. The front one gets the 11 placeholder names the complete library lacks, so programs
 * built against the placeholder still bind: four calls renamed since (re-exports of the front's existing
 * imports from QuickTimeComponentsLib; same parameters and component selectors 257, 258, 262, 261) and seven
 * obsolete music calls that only return badComponentSelector, as QuickTime 3.0 does. The other two fragments
 * move up unchanged and the three cfrg offset/length pairs follow them. */
#define QUICKTIME_LIB_PATH ":System Libraries:QuickTimeLib"
#define QT_PLACEHOLDER_DATA_SHA256 "1e9fed932d0e00254dd7a030fb45383c43d7f2df75e9fa3dfe4b9611f3a75600"
#define QT_PLACEHOLDER_RSRC_SHA256 "8847a9d95751c2f733154d656a9bf357da9d0583dd54b93101696cc23cc75576"
#define QT_SOURCE_DATA_SHA256 "04904fa5495d0a31c152a1c849b7407b228d0918557ac530e33633ed278a41a5"
#define QT_SOURCE_RSRC_SHA256 "620c96392a6f6f464d7f376facef4a02f9fad162f3519f41ca8fdfe328705d39"
#define QT_OUT_DATA_SHA256 "a42bfe427cd68b15e68940b00e4e4b090da6a8b69f023174e6d4aacb33024636"
#define QT_OUT_RSRC_SHA256 "c28109b5582bd2b418fb02bc8ef9ca2edf5d20e23d1576dc6a21e3d27d4a0656"

static const ch_pef_alias qt_renamed[4] = {
    { "GetVideoMediaGraphicsMode", "VideoMediaGetGraphicsMode" },
    { "SetVideoMediaGraphicsMode", "VideoMediaSetGraphicsMode" },
    { "GetVideoMediaStatistics", "VideoMediaGetStatistics" },
    { "ResetVideoMediaStatistics", "VideoMediaResetStatistics" },
};
static const char *const qt_obsolete[7] = {
    "MusicGetController",     "MusicGetInstrument", "MusicGetInstrumentNumber", "MusicSetFlatInstrument",
    "MusicSetInstrument",     "MusicStoreInstrument", "NASetFlatInstrument",
};
/* lis r3,0x8001 ; addi r3,r3,-32766 ; blr: returns 0x80008002 (badComponentSelector) */
static const uint8_t qt_bad_selector_code[12] = {
    0x3C, 0x60, 0x80, 0x01, 0x38, 0x63, 0x80, 0x02, 0x4E, 0x80, 0x00, 0x20,
};

/* The resource fork in raw form: the file as it is, or entry 2 of an AppleDouble file. */
static void qt_raw_resource_fork(const char *path, const ch_buf *file, ch_buf *out)
{
    ch_buf_init(out);
    if (file->len >= 4 && ch_rd32(file->p) == 0x00051607u) {
        unsigned i, n = file->len >= 26 ? ch_rd16(file->p + 24) : 0u;
        for (i = 0; i < n && 26u + 12u * (size_t)(i + 1u) <= file->len; i++) {
            const uint8_t *e = file->p + 26u + 12u * (size_t)i;
            uint32_t off = ch_rd32(e + 4), len = ch_rd32(e + 8);
            if (ch_rd32(e) != 2u)
                continue;
            if (off > file->len || len > file->len - off)
                break;
            ch_buf_put(out, file->p + off, len);
            return;
        }
        ch_die("%s: not an AppleDouble file with a resource fork", path);
    }
    ch_buf_put(out, file->p, file->len);
}

/* Both forks of the library at path (and path.rsrc), checked against the hashes. */
static void qt_read_source(const char *path, const char *data_sha, const char *rsrc_sha, ch_buf *data,
                           ch_buf *rsrc)
{
    char sha[65];
    char *rpath;
    ch_buf file;
    size_t n;

    if (!path)
        ch_die("the QuickTime library is needed: --quicktime-library PATH (the data fork of "
               "\"Optional Pieces/QuickTimeLib\" in your D11E4 release, its resource fork beside it as PATH.rsrc)");
    ch_buf_init(data);
    if (ch_read_file(path, data) != 0)
        ch_die("cannot read the QuickTime library: %s", path);
    n = strlen(path) + sizeof ".rsrc";
    rpath = (char *)ch_xmalloc(n);
    snprintf(rpath, n, "%s.rsrc", path);
    ch_buf_init(&file);
    if (ch_read_file(rpath, &file) != 0)
        ch_die("cannot read the QuickTime library's resource fork: %s", rpath);
    qt_raw_resource_fork(rpath, &file, rsrc);
    ch_sha256_hex(data->p, data->len, sha);
    if (strcmp(sha, data_sha) != 0)
        ch_die("%s is not D11E4's QuickTimeLib data fork", path);
    ch_sha256_hex(rsrc->p, rsrc->len, sha);
    if (strcmp(sha, rsrc_sha) != 0)
        ch_die("%s does not hold D11E4's QuickTimeLib resource fork", rpath);
    ch_buf_free(&file);
    free(rpath);
}

/* The new data fork replaces *data; the cfrg numbers in *rsrc are written in place. */
static void qt_build_forks(ch_buf *data, ch_buf *rsrc)
{
    static const char *const names[3] = { "QuickTimeLib", "QuickTimeComponentsLib", "QuickTimeInternalLib" };
    ch_cfrg_member *m = NULL;
    size_t n = 0, k, at[3], len[3], end = 0;
    ch_buf front, front2, next;

    if (ch_cfrg_read(rsrc->p, rsrc->len, &m, &n) != 1 || n != 3)
        ch_die("QuickTimeLib: unexpected cfrg resource");
    for (k = 0; k < 3; k++) {
        size_t off = m[k].offset, l = m[k].length;
        if (strcmp((const char *)m[k].name, names[k]) != 0 || m[k].where != 1 ||
            off != ((end + 15u) & ~(size_t)15u) || off > data->len || l == 0 || l > data->len - off)
            ch_die("QuickTimeLib: unexpected layout of the fragments");
        for (; end < off; end++)
            if (data->p[end] != 0)
                ch_die("QuickTimeLib: unexpected layout of the fragments");
        end = off + l;
        at[k] = off;
        len[k] = l;
    }
    if (end != data->len)
        ch_die("QuickTimeLib: unexpected layout of the fragments");
    free(m);

    ch_pef_add_export_aliases(data->p, len[0], "QuickTimeComponentsLib", qt_renamed, 4, &front);
    ch_pef_add_local_function(front.p, front.len, qt_bad_selector_code, sizeof qt_bad_selector_code,
                              qt_obsolete, 7, &front2);
    ch_buf_init(&next);
    for (k = 0; k < 3; k++) {
        size_t mo = dil_cfrg_member(rsrc->p, rsrc->len, names[k], "QuickTimeLib");
        uint32_t off, l;
        ch_buf_align(&next, 16);
        off = (uint32_t)next.len;
        if (k == 0)
            ch_buf_put(&next, front2.p, front2.len);
        else
            ch_buf_put(&next, data->p + at[k], len[k]);
        l = (uint32_t)next.len - off;
        ch_wr32(rsrc->p + mo + 24, off);
        ch_wr32(rsrc->p + mo + 28, l);
    }
    ch_buf_free(&front);
    ch_buf_free(&front2);
    ch_buf_free(data);
    *data = next;
}

/* The disk's file must be the placeholder: replace both its forks with data and rsrc. */
static void qt_install(ch_buf *work, ch_hfs *v, const ch_hfs_file *found, const char *placeholder_data_sha,
                       const char *placeholder_rsrc_sha, const ch_buf *data, const ch_buf *rsrc, ch_buf *ct)
{
    ch_hfs_file ent = *found;
    ch_buf old_data, old_rsrc, padded;
    char dsha[65], rsha[65];
    size_t rec;

    ch_hfs_read_fork_buf(v, work, ent.d_exts, ent.d_lg_len, &old_data);
    ch_hfs_read_fork_buf(v, work, ent.r_exts, ent.r_lg_len, &old_rsrc);
    ch_sha256_hex(old_data.p, old_data.len, dsha);
    ch_sha256_hex(old_rsrc.p, old_rsrc.len, rsha);
    if (strcmp(dsha, placeholder_data_sha) != 0 || strcmp(rsha, placeholder_rsrc_sha) != 0)
        ch_die("QuickTimeLib on the disk is not D11E4's placeholder; refusing to replace it");
    ch_buf_free(&old_data);
    ch_buf_free(&old_rsrc);
    grow_data_fork(work, v, &ent, data->len, ct);
    grow_rsrc_fork(work, v, &ent, rsrc->len, ct);
    ch_buf_init(&padded);
    ch_buf_put(&padded, rsrc->p, rsrc->len);
    pad_to_physical(&padded, ent.r_py_len, "QuickTimeLib resource fork");
    ch_hfs_write_fork(v, work, ent.r_exts, padded.p, padded.len);
    ch_buf_free(&padded);
    rec = (size_t)ent.leaf_node * 512u + ent.data_off;
    ch_wr32(ct->p + rec + 36u, (uint32_t)rsrc->len);
    install_d_fork(work, v, &ent, "QuickTimeLib", data, ct); /* writes the catalog fork too */
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_qt_read(const char *path, const char *data_sha, const char *rsrc_sha, ch_buf *data,
                             ch_buf *rsrc)
{
    qt_read_source(path, data_sha, rsrc_sha, data, rsrc);
}

void ch_stage4b_test_qt_build(ch_buf *data, ch_buf *rsrc)
{
    qt_build_forks(data, rsrc);
}

void ch_stage4b_test_qt_install(ch_buf *work, ch_hfs *v, const ch_hfs_file *ent, const char *data_sha,
                                const char *rsrc_sha, const ch_buf *data, const ch_buf *rsrc, ch_buf *ct)
{
    qt_install(work, v, ent, data_sha, rsrc_sha, data, rsrc, ct);
}
#endif

static void apply_quicktime_library_install(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                            const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    ch_buf data, rsrc;
    char dsha[65], rsha[65];

    qt_read_source(in->quicktime_library, QT_SOURCE_DATA_SHA256, QT_SOURCE_RSRC_SHA256, &data, &rsrc);
    qt_build_forks(&data, &rsrc);
    ch_sha256_hex(data.p, data.len, dsha);
    ch_sha256_hex(rsrc.p, rsrc.len, rsha);
    if (strcmp(dsha, QT_OUT_DATA_SHA256) != 0 || strcmp(rsha, QT_OUT_RSRC_SHA256) != 0)
        ch_die("the new QuickTimeLib is not the expected bytes (data %s, resources %s)", dsha, rsha);
    qt_install(work, v, ch_hfs_find(files, n_files, QUICKTIME_LIB_PATH), QT_PLACEHOLDER_DATA_SHA256,
               QT_PLACEHOLDER_RSRC_SHA256, &data, &rsrc, ct);
    ch_buf_free(&data);
    ch_buf_free(&rsrc);
}

/* ------------------------------------------------------------------ start_library_install (B4 batch 19, L1).
 * D11E4's Start library stops in the debugger on its six Get and Set calls (default start-up device, default OS,
 * waiting time). DEVIATION from D11E4: our library (source/copland/system/start_library.c) keeps them in parameter
 * RAM, where the Toolbox ROM keeps them. Open Firmware's "boot-device" is not offered. */
#define START_PATH ":System Libraries:Start"
#define START_D11E4_SHA256 "7a1cb71057114663249e57eb3f20e112b88084729171ac2da69b490ed5881464"

static const ch_own_fork start_forks[] = {
    { START_PATH, "Start", START_D11E4_SHA256, "Start.pef",
      "339fc8fed31dd044ce8a2c6bf8f4018a758d8179c7f71ad317267caed49b816c" },
};

static void apply_start_library_install(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                        const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    install_own_forks(work, v, in, files, n_files, ct, start_forks, sizeof start_forks / sizeof start_forks[0]);
}

/* ------------------------------------------------------------------ shutdown_warning_install (B4 batch 19, X3).
 * "Shut Down Warning" in "Mac OS Folder": the message after a session that did not end with Shut Down or Restart.
 * "Control Panels Startup" starts it (source/copland/system/shutdown_state.h). Not an 'appe': nothing else starts
 * it. */
#define SHUTDOWN_WARNING_NAME "Shut Down Warning"
#define SHUTDOWN_WARNING_PEF_SHA256 "e476609b6ef3a09b5f1f0b067c2e848bcd83b16514db6070a5669eef649a3838"

static const ch_own_program warning_program = {
    NULL, SHUTDOWN_WARNING_NAME, "APPL", "ShutdownWarning.pef", SHUTDOWN_WARNING_PEF_SHA256, 256, 0x58E0u, "SdWn" };

static void apply_shutdown_warning_install(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                           const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    uint32_t system, cr_dat, md_dat;
    ch_buf pef, rsrc;
    size_t rec;

    if (has_file(files, n_files, ":Mac OS Folder:" SHUTDOWN_WARNING_NAME))
        ch_die("\"" SHUTDOWN_WARNING_NAME "\" is already on the disk; refusing to install it again");
    system = ch_hcopy_child_folder(ct, 2, "Mac OS Folder");
    if (system == 0)
        ch_die("the disk has no \"Mac OS Folder\"");
    rec = ch_hcopy_folder_record(ct, system);
    cr_dat = ch_rd32(ct->p + rec + 10);
    md_dat = ch_rd32(ct->p + rec + 14);
    read_own_pef(in, warning_program.pef, warning_program.pef_sha, &pef);
    ch_cfmapp_rsrc(warning_program.name, 0, warning_program.size_kb, warning_program.size_flags, &rsrc);
    add_program_file(work, v, system, warning_program.name, warning_program.type, warning_program.creator, &pef,
                     &rsrc, cr_dat, md_dat);
    ch_buf_free(&pef);
    ch_buf_free(&rsrc);
}

/* ------------------------------------------------------------------ navigation_documents_folder (B4 batch 19, X5).
 * DEVIATION from D11E4, the setting "Documents folder" of General Controls. A background program cannot choose the
 * folder for other programs, so GetDefaultLocation reads the setting itself: the branch that
 * navigation_default_location put at its entry now goes to this wrapper. When "Documents Folder On" is in the
 * Preferences folder, the result is the FSSpec of "Documents" at the top of the start disk, made when nothing of
 * that name is there. Without the file, and after any error, the D8 body runs as before. A file called
 * "Documents" counts as an error. All calls are ones Navigation already imports.
 * Frame (0xD0): 0x38 vRefNum, 0x3C dirID, 0x40 new folder's ID, 0x44..0x4C r3..r5, 0x50 FSSpec of the folder (and
 * first of the file), 0x98 the file's name, 0xB0 "Documents", 0xBC FInfo. */
#define NAV_PUTNAME_SHA256 "76546d20c382688dc62887d724c2a0c69cd0d024c0006124834fff009e239924" /* D8 + name */
#define NAV_DOCS_SHA256 "a0d06b57e074b55d77282f451462aed70829243d279489897c165fb7b0ef098c"
#define NAV_GLUE_FINDFOLDER 0x5F034u   /* glue first word 8182faa4 */
#define NAV_GLUE_FSPDIRCREATE 0x5F13Cu /* glue first word 8182fa6c */
#define NAV_GLUE_FSPGETFINFO 0x5FC4Cu  /* glue first word 8182fa9c */

enum { ND_MAKE, ND_RESULT, ND_ORIG };

/* `string` as words stored from off(r1); the last word is padded with zeros. */
static void la_store_string(ch_lasm *a, const char *string, size_t bytes, unsigned off)
{
    size_t i, k;
    for (i = 0; i < bytes; i += 4) {
        uint32_t word = 0;
        for (k = 0; k < 4; k++)
            word = (word << 8) | (i + k < bytes ? (uint32_t)(uint8_t)string[i + k] : 0u);
        la_w(a, 0x3C000000u | (word >> 16));      /* lis r0 */
        la_w(a, 0x60000000u | (word & 0xFFFFu));  /* ori r0,r0 */
        la_w(a, 0x90010000u | (off + (unsigned)i)); /* stw r0,off(r1) */
    }
}

static void la_call(ch_lasm *a, uint32_t glue)
{
    la_br(a, LA_BL, LA_ABS, glue);
    la_w(a, 0x80410014u); /* lwz r2,20(r1) */
}

static void navigation_documents_wrapper(uint32_t base, uint32_t d8_body, ch_buf *out)
{
    ch_lasm a;
    la_init(&a, base);
    la_w(&a, 0x7C0802A6u); la_w(&a, 0x90010008u); la_w(&a, 0x9421FF30u);    /* mflr, stw, stwu -0xD0 */
    la_w(&a, 0x90610044u); la_w(&a, 0x90810048u); la_w(&a, 0x90A1004Cu);    /* r3, r4, r5 */
    la_store_string(&a, "\x13" "Documents Folder On", 20, 0x98u);
    la_store_string(&a, "\x09" "Documents", 10, 0xB0u);
    la_w(&a, 0x38608000u);                                                /* FindFolder(kOnSystemDisk, */
    la_w(&a, 0x3C807072u); la_w(&a, 0x60846566u); la_w(&a, 0x38A00000u);    /*  'pref', false, */
    la_w(&a, 0x38C10038u); la_w(&a, 0x38E1003Cu);                         /*  &vref, &dirID) */
    la_call(&a, NAV_GLUE_FINDFOLDER);
    la_w(&a, 0x2C030000u); la_br(&a, LA_BNE, ND_ORIG, 0);
    la_w(&a, 0xA8610038u); la_w(&a, 0x8081003Cu);                         /* FSMakeFSSpec of the setting */
    la_w(&a, 0x38A10098u); la_w(&a, 0x38C10050u);
    la_call(&a, NAV_GLUE_FSMAKEFSSPEC);
    la_w(&a, 0x2C030000u); la_br(&a, LA_BNE, ND_ORIG, 0);
    la_w(&a, 0xA8610038u); la_w(&a, 0x38800002u);                         /* FSMakeFSSpec(vref, root, */
    la_w(&a, 0x38A100B0u); la_w(&a, 0x38C10050u);                         /*  "Documents", &spec) */
    la_call(&a, NAV_GLUE_FSMAKEFSSPEC);
    la_w(&a, 0x2C03FFD5u); la_br(&a, LA_BEQ, ND_MAKE, 0);                  /* fnfErr */
    la_w(&a, 0x2C030000u); la_br(&a, LA_BNE, ND_ORIG, 0);
    la_w(&a, 0x38610050u); la_w(&a, 0x388100BCu);                         /* FSpGetFInfo: noErr = a file */
    la_call(&a, NAV_GLUE_FSPGETFINFO);
    la_w(&a, 0x2C030000u); la_br(&a, LA_BEQ, ND_ORIG, 0);
    la_br(&a, LA_B, ND_RESULT, 0);
    la_label(&a, ND_MAKE);
    la_w(&a, 0x38610050u); la_w(&a, 0x38800000u); la_w(&a, 0x38A10040u);    /* FSpDirCreate(&spec, 0, &id) */
    la_call(&a, NAV_GLUE_FSPDIRCREATE);
    la_w(&a, 0x2C030000u); la_br(&a, LA_BNE, ND_ORIG, 0);
    la_label(&a, ND_RESULT);
    la_w(&a, 0x3C606673u); la_w(&a, 0x60637320u);                         /* AECreateDesc('fss ', */
    la_w(&a, 0x38810050u); la_w(&a, 0x38A00046u); la_w(&a, 0x80C1004Cu);    /*  &spec, 70, result) */
    la_call(&a, NAV_GLUE_AECREATEDESC);
    la_w(&a, 0x2C030000u); la_br(&a, LA_BNE, ND_ORIG, 0);
    la_w(&a, 0x382100D0u); la_w(&a, 0x80010008u); la_w(&a, 0x7C0803A6u); la_w(&a, 0x4E800020u);
    la_label(&a, ND_ORIG);
    la_w(&a, 0x80610044u); la_w(&a, 0x80810048u); la_w(&a, 0x80A1004Cu);
    la_w(&a, 0x382100D0u); la_w(&a, 0x80010008u); la_w(&a, 0x7C0803A6u);
    la_br(&a, LA_B, LA_ABS, d8_body);
    la_emit(&a, out);
}

static void apply_navigation_documents_folder(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                              const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, NAVIGATION_PATH);
    static const struct { uint32_t off, first; const char *name; } glue[5] = {
        { NAV_GLUE_FINDFOLDER, 0x8182faa4u, "FindFolder" },
        { NAV_GLUE_FSMAKEFSSPEC, 0x8182fa70u, "FSMakeFSSpec" },
        { NAV_GLUE_FSPGETFINFO, 0x8182fa9cu, "FSpGetFInfo" },
        { NAV_GLUE_FSPDIRCREATE, 0x8182fa6cu, "FSpDirCreate" },
        { NAV_GLUE_AECREATEDESC, 0x8182f934u, "AECreateDesc" },
    };
    ch_pef p;
    ch_buf old, code, body, grown;
    char sha[65];
    uint32_t at, code_off, entry, d8;
    unsigned k;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    ch_sha256_hex(old.p, old.len, sha);
    if (strcmp(sha, NAV_PUTNAME_SHA256) != 0)
        ch_die("Navigation is not the build with the start folder and default name patches; refusing the "
               "Documents folder patch");
    ch_pef_open(old.p, old.len, 0, &p);
    ch_pef_section_image(&p, 0, &code);
    ch_pef_close(&p);
    if ((size_t)NAV_GETDEFLOC + 4 > code.len)
        ch_die("unexpected GetDefaultLocation bytes");
    entry = ch_rd32(code.p + NAV_GETDEFLOC);
    d8 = NAV_GETDEFLOC + (((entry & 0x03FFFFFCu) ^ 0x02000000u) - 0x02000000u);
    if ((entry & 0xFC000003u) != 0x48000000u || (size_t)d8 + 20 > code.len ||
        ch_rd32(code.p + d8) != 0x7C0802A6u || ch_rd32(code.p + d8 + 16) != 0x7CBF2B78u)
        ch_die("unexpected GetDefaultLocation bytes");
    for (k = 0; k < 5; k++)
        if ((size_t)glue[k].off + 4 > code.len || ch_rd32(code.p + glue[k].off) != glue[k].first)
            ch_die("unexpected %s glue", glue[k].name);
    navigation_documents_wrapper((uint32_t)code.len, d8, &body);
    ch_buf_free(&code);
    ch_pef_grow_code_section(old.p, old.len, body.p, body.len, &grown, &at);
    ch_buf_free(&body);
    ch_buf_free(&old);
    code_off = ch_rd32(grown.p + 40 + 20); /* section-0 container offset */
    ch_wr32(grown.p + code_off + NAV_GETDEFLOC, ch_ppc_branch(NAV_GETDEFLOC, at, 0));
    ch_sha256_hex(grown.p, grown.len, sha);
    if (strcmp(sha, NAV_DOCS_SHA256) != 0)
        ch_die("the Documents folder patch of Navigation did not give its pinned result (%s)", sha);
    install_d_fork(work, v, ent, "Navigation", &grown, ct);
    ch_buf_free(&grown);
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_navigation_documents(uint32_t base, uint32_t d8_body, ch_buf *out)
{
    navigation_documents_wrapper(base, d8_body, out);
}
#endif

/* ------------------------------------------------------------------ nvram_server_read_reply (B4 batch 19, L1).
 * NVRAMServerTask's plugin read (commands 4, 6, 8, 10; code+0x1930) frees the buffer and the message before it
 * answers with them, and sets no status when the read succeeds. Same instructions, in the order: status (0 or
 * -19), ReplyToMessage, the two PoolDeallocate calls, EndReadLockedSection. D11E4 itself sends none of these
 * commands; the Start library sends 8 to read Open Firmware's variables. */
static const uint8_t nvram_reply_old[104] = {
    0x90, 0x61, 0x01, 0x50, 0x80, 0x81, 0x01, 0x50, 0x2c, 0x04, 0x00, 0x00, 0x41, 0x82, 0x00, 0x0c,
    0x38, 0xa0, 0xff, 0xed, 0x90, 0xa1, 0x01, 0x4c, 0x80, 0x61, 0x01, 0x54, 0x48, 0x00, 0x0a, 0x99,
    0x80, 0x41, 0x00, 0x14, 0x80, 0x61, 0x00, 0x44, 0x48, 0x00, 0x0a, 0x8d, 0x80, 0x41, 0x00, 0x14,
    0x38, 0x82, 0x04, 0x38, 0x80, 0x64, 0x00, 0x00, 0x38, 0x63, 0x00, 0x08, 0x48, 0x00, 0x08, 0x39,
    0x80, 0x41, 0x00, 0x14, 0x80, 0x81, 0x00, 0x3c, 0x80, 0x64, 0x00, 0x00, 0x80, 0xa1, 0x00, 0x44,
    0x80, 0xc5, 0x00, 0x10, 0x80, 0x81, 0x01, 0x4c, 0x80, 0xa1, 0x01, 0x54, 0x48, 0x00, 0x08, 0xd9,
    0x80, 0x41, 0x00, 0x14, 0x90, 0x61, 0x00, 0x38 };
static const uint8_t nvram_reply_new[104] = {
    0x38, 0xa0, 0x00, 0x00, 0x2c, 0x03, 0x00, 0x00, 0x41, 0x82, 0x00, 0x08, 0x38, 0xa0, 0xff, 0xed,
    0x90, 0xa1, 0x01, 0x4c, 0x90, 0x61, 0x01, 0x50, 0x80, 0x81, 0x00, 0x3c, 0x80, 0x64, 0x00, 0x00,
    0x80, 0xe1, 0x00, 0x44, 0x80, 0xc7, 0x00, 0x10, 0x80, 0x81, 0x01, 0x4c, 0x80, 0xa1, 0x01, 0x54,
    0x48, 0x00, 0x09, 0x05, 0x80, 0x41, 0x00, 0x14, 0x90, 0x61, 0x00, 0x38, 0x80, 0x61, 0x01, 0x54,
    0x48, 0x00, 0x0a, 0x75, 0x80, 0x41, 0x00, 0x14, 0x80, 0x61, 0x00, 0x44, 0x48, 0x00, 0x0a, 0x69,
    0x80, 0x41, 0x00, 0x14, 0x38, 0x82, 0x04, 0x38, 0x80, 0x64, 0x00, 0x00, 0x38, 0x63, 0x00, 0x08,
    0x48, 0x00, 0x08, 0x15, 0x80, 0x41, 0x00, 0x14 };

static void apply_nvram_server_read_reply(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                          const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    static const ch_site_patch ps[1] = { { 0x1930u, nvram_reply_old, nvram_reply_new, sizeof nvram_reply_old } };
    (void)in;
    (void)ct;
    install_site_patches(work, v, files, n_files, ":Hardware Support:NVRAMServer",
                         "f6aafec1b74be3fa9c224a0868e45d682e70719df8157746a4281e6889109c79",
                         "NVRAMServer is not the known D11E4 original; refusing the read-reply patch",
                         "unexpected NVRAMServerTask bytes at 0x%x", ps, 1);
}

/* ------------------------------------------------------------------ gx_window_clip_follows_visrgn (F-72).
 * QuickDraw GX keeps the clip of a window's view port until GXUpdateGrafPort reports a change. Windows calls it in
 * the process that causes the change, and GXCoreGraphics' data is per process: when another program's window comes to
 * the front, the notice finds neither a graphics client nor the window record there and is dropped, so the drawing
 * program paints over that window. DEVIATION from D11E4: GXDrawShape, before it compares the change seeds
 * (code+0xBC460), runs an appended routine. For each view port of the drawn transform and each of its parents that
 * belongs to a window with a record in the current client's list, it makes a signature of the window's visRgn,
 * contRgn, portRect and bounds origin. A signature that differs from the one kept in the record's unused fifth word
 * (+16; the record is 20 bytes, words 0..3 are used) invalidates the view port as GXUpdateGrafPort(0, window) does.
 * The routine only reads the window and its regions and allocates nothing. Only windows being drawn into are read:
 * Windows never reports a disposed window to GXCoreGraphics, so other records may point at freed memory.
 * A second run leaves the library as it is. */
#define GXCG_CLIP_OUT_SHA256 "16cb4b9774f5ac1203a7268ede192b2741e544d044216ca7adace8f77779a108"
#define GXCG_CLIP_CODE_LENGTH 0xFA348u
#define GXCG_CLIP_SITE 0xBC460u            /* in GXDrawShape */
#define GXCG_CLIP_SITE_WORD 0x8062DBD4u    /* lwz r3,-9260(r2) */
#define GXCG_CLIP_INVALIDATEPORT 0x939DCu  /* InvalidatePort */
#define GXCG_CLIP_UNSCRAMBLE 0xF40F4u      /* the glue for GXMemory's _UnscrambleMaster */
#define GXCG_CLIP_WORDS 124u
#define GXCG_CLIP_BL_INVALIDATE 75u
#define GXCG_CLIP_BL_UNSCRAMBLE 82u

static const uint32_t gxclip_code[GXCG_CLIP_WORDS] = {
    /* 0 mflr r0; 1 stw r0,8(r1); 2 lwz r3,68(r1): the drawn transform; 3 stwu r1,-96(r1) */
    0x7C0802A6u, 0x90010008u, 0x80610044u, 0x9421FFA0u, 0x93410048u, 0x9361004Cu,
    0x93810050u, 0x93A10054u, 0x93C10058u, 0x93E1005Cu, 0x28030000u, 0x41820134u,
    /* 12 lwz r4,-3692(r2); 13 lwz r30,0(r4): current client; 16 lha r29,78(r3): view port count */
    0x8082F194u, 0x83C40000u, 0x281E0000u, 0x41820124u, 0xABA3004Eu, 0x3BE30050u,
    /* 18 next_port:; 23 lwz r28,8(r30): the client's view ports */
    0x2C1D0000u, 0x40810114u, 0x3BBDFFFFu, 0x80BF0000u, 0x3BFF0004u, 0x839E0008u,
    /* 24 find_port: */
    0x281C0000u, 0x4182FFE4u, 0x80DC0014u, 0x7C062800u, 0x4182000Cu, 0x839C0020u,
    /* 31 found_port: li r27,16; 32 chain: lwz r26,168(r28): the port's window */
    0x4BFFFFE8u, 0x3B600010u, 0x835C00A8u, 0x281A0000u, 0x418200B4u, 0x73400001u,
    /* 37 lwz r7,28(r30): window records; 38 find_info: */
    0x408200ACu, 0x80FE001Cu, 0x28070000u, 0x418200A0u, 0x81070008u, 0x7C08D040u,
    0x40820014u, 0x81070004u, 0x813C0014u, 0x7C084800u, 0x4182000Cu, 0x80E70000u,
    /* 49 found_info: li r10,0; 50 visRgn; 52 contRgn */
    0x4BFFFFD8u, 0x39400000u, 0x807A0018u, 0x480000C1u, 0x807A0076u, 0x480000B9u,
    /* 54 portRect; 58 bounds origin, as PortBits */
    0x809A0010u, 0x48000105u, 0x809A0014u, 0x480000FDu, 0xA89A0006u, 0x2C040000u,
    0x809A0008u, 0x40800020u, 0x80BA0002u, 0x28050000u, 0x41820014u, 0x80A50000u,
    /* 69 origin: bl mix; 70 lwz r8,16(r7): last signature */
    0x28050000u, 0x41820008u, 0x80850006u, 0x480000CDu, 0x81070010u, 0x7C085000u,
    /* 73 stw r10,16(r7); 75 bl InvalidatePort; 76 port byte 4 |= 1 */
    0x4182001Cu, 0x91470010u, 0x7F83E378u, 0x48000001u, 0x889C0004u, 0x60840001u,
    /* 79 parent:; 82 bl _UnscrambleMaster glue */
    0x989C0004u, 0x377BFFFFu, 0x4182FF08u, 0x7F83E378u, 0x48000001u, 0x80410014u,
    /* 84 lwz r28,-4(r3): parent view port; 88 done: */
    0x8383FFFCu, 0x281C0000u, 0x4082FF28u, 0x4BFFFEECu, 0x83410048u, 0x8361004Cu,
    0x83810050u, 0x83A10054u, 0x83C10058u, 0x83E1005Cu, 0x38210060u, 0x80010008u,
    /* 97 lwz r3,-9260(r2): the replaced instruction; 98 blr; 99 region: */
    0x7C0803A6u, 0x8062DBD4u, 0x4E800020u, 0x38800001u, 0x28030000u, 0x4182004Cu,
    0x80630000u, 0x38800002u, 0x28030000u, 0x4182003Cu, 0xA0A30000u, 0x2805000Au,
    0x4180000Cu, 0x28057FFFu, 0x40810008u, 0x38A0000Au, 0x54A5F87Eu, 0x7CA903A6u,
    0xA0830000u, 0x38630002u, 0x1D4A0021u, 0x7D4A2214u, 0x4200FFF0u, 0x4E800020u,
    /* 120 mix:; 123 nop */
    0x1D4A0021u, 0x7D4A2214u, 0x4E800020u, 0x60000000u,
};

/* Words the routine relies on: the site, InvalidatePort's first words and the glue. */
static const ch_word_patch gxclip_guard[] = {
    { GXCG_CLIP_SITE, GXCG_CLIP_SITE_WORD, 0 },
    { GXCG_CLIP_INVALIDATEPORT, 0x7C0802A6u, 0 },
    { GXCG_CLIP_INVALIDATEPORT + 4u, 0x90010008u, 0 },
    { GXCG_CLIP_UNSCRAMBLE, 0x8182DDF8u, 0 },
    { GXCG_CLIP_UNSCRAMBLE + 4u, 0x90410014u, 0 },
};

static void gxclip_patch(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    ch_buf extra, grown;
    uint32_t stub, code_len, code_off;
    char sha[65];
    size_t i;

    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_out) == 0)
        return;
    if (fork->len < 40 + 28 || strcmp(sha, sha_in) != 0)
        ch_die("GXCoreGraphics is not the known input; refusing the window clip patch");
    code_len = ch_rd32(fork->p + 40 + 16);
    code_off = ch_rd32(fork->p + 40 + 20);
    if (code_len != GXCG_CLIP_CODE_LENGTH || (size_t)code_off + code_len > fork->len)
        ch_die("unexpected GXCoreGraphics layout; refusing the window clip patch");
    for (i = 0; i < N_WORDS(gxclip_guard); i++)
        if (ch_rd32(fork->p + code_off + gxclip_guard[i].off) != gxclip_guard[i].old_w)
            ch_die("unexpected GXCoreGraphics bytes at code+0x%x", (unsigned)gxclip_guard[i].off);

    ch_buf_init(&extra);
    for (i = 0; i < GXCG_CLIP_WORDS; i++) {
        uint32_t word = gxclip_code[i];
        const uint32_t at = code_len + 4u * (uint32_t)i;

        if (i == GXCG_CLIP_BL_INVALIDATE)
            word = ch_ppc_branch(at, GXCG_CLIP_INVALIDATEPORT, 1);
        else if (i == GXCG_CLIP_BL_UNSCRAMBLE)
            word = ch_ppc_branch(at, GXCG_CLIP_UNSCRAMBLE, 1);
        ch_buf_u32(&extra, word);
    }
    ch_pef_grow_code_section(fork->p, fork->len, extra.p, extra.len, &grown, &stub);
    ch_buf_free(&extra);
    ch_wr32(grown.p + code_off + GXCG_CLIP_SITE, ch_ppc_branch(GXCG_CLIP_SITE, stub, 1));
    ch_buf_free(fork);
    *fork = grown;
    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_out) != 0)
        ch_die("the GXCoreGraphics window clip result is not the expected bytes (sha256 %s)", sha);
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_gx_window_clip_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    gxclip_patch(fork, sha_in_override ? sha_in_override : GXCG_DEPTH_OUT_SHA256,
                 sha_out_override ? sha_out_override : GXCG_CLIP_OUT_SHA256);
}
/* the appended words as they stand in the table (the two calls are still empty) */
void ch_stage4b_test_gx_window_clip_code(uint32_t w[124]) { memcpy(w, gxclip_code, sizeof gxclip_code); }
#endif

static void apply_gx_window_clip_follows_visrgn(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, GXCG_PATH);
    ch_menus_member *members = NULL;
    ch_buf fork, rsrc;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->r_exts, ent->r_lg_len, &rsrc);
    /* one fragment that is the whole data fork, so the fork may grow without a cfrg edit */
    if (cfrg_members(rsrc.p, rsrc.len, &members) != 1 || members[0].off != 0 || members[0].ln != 0)
        ch_die("unexpected GXCoreGraphics cfrg (one member, offset 0, length 0 expected)");
    free(members);
    ch_buf_free(&rsrc);
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    gxclip_patch(&fork, GXCG_DEPTH_OUT_SHA256, GXCG_CLIP_OUT_SHA256);
    install_d_fork(work, v, ent, "GXCoreGraphics", &fork, ct);
    ch_buf_free(&fork);
}

typedef void (*ch_stage4b_fn)(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                              const ch_hfs_file *files, size_t n_files, ch_buf *ct);

typedef struct {
    const char *name; /* the reference op name, verbatim */
    unsigned gossamer_only;
    ch_stage4b_fn fn; /* NULL = not yet ported */
} ch_stage4b_op;

/* ------------------------------------------------------------------ disk_rest (B4 batch 14).
 * Puts our Block Storage plug-in "BSDiskRest" in front of D11E4's BSSCSIDisk, which keeps doing all disk I/O,
 * unchanged, as the library "BSSCSIDiskApple". 1. A new boot member (type 'maxb') in "System Libraries" with
 * D11E4's data fork, and its resource fork with the new name in 'cfrg' 0. The loader takes every 'maxb' file of
 * that folder, so nothing else lists it. 2. The data fork of "Hardware Support:BSSCSIDisk" becomes our plug-in.
 * 3. A PowerServer of batch 12 is replaced. Everything is checked before the first write: the disk has no driver
 * if step 2 lands without step 1. A disk that already has all of it is left as it is. */
#define BSSCSIDISK_PATH ":Hardware Support:BSSCSIDisk"
#define DISK_APPLE_NAME "BSSCSIDiskApple"
#define DISK_APPLE_PATH ":System Libraries:" DISK_APPLE_NAME
#define BSSCSIDISK_DATA_SHA256 "677f9c3a79d70b849090df69a1e184ed1e4ef19b62304069a2f5752f55556c63"
#define BSSCSIDISK_RSRC_SHA256 "7513998b27fcd2c51b4a59a3d59597e05a2565d255a0776c1cab57fab1cb076f"
#define DISK_APPLE_RSRC_SHA256 "52f83f3c44f4e55ef4edf5dd4cb35d49c17d53e1d9a921e3a273c1113ebccbaa"
#define DISK_REST_PEF "BSDiskRest.pef"
#define DISK_REST_PEF_SHA256 "247783036019bee1389c8f37e8c55b75c1f35437049702cbae257b877a070347"

/* The resource fork of the moved plug-in: the original's, its 'cfrg' 0 naming DISK_APPLE_NAME (4 bytes more),
 * the data offsets behind it and the header moved along. The input is pinned by hash. */
static void disk_apple_rsrc(const ch_buf *orig, ch_buf *out)
{
    const uint8_t *r = orig->p;
    uint32_t doff = ch_rd32(r), moff = ch_rd32(r + 4), dlen = ch_rd32(r + 8), mlen = ch_rd32(r + 12);
    uint32_t tl = moff + ch_rd16(r + moff + 24), n = (uint32_t)ch_rd16(r + tl) + 1, i, j, at = 0, len, grow;
    uint8_t *map;
    ch_buf cfrg;

    for (i = 0; i < n; i++) {
        const uint8_t *t = r + tl + 2 + 8 * i;
        if (ch_rd32(t) == 0x63667267u) /* 'cfrg' */
            at = ch_rd32(r + tl + ch_rd16(t + 6) + 4) & 0xFFFFFFu;
    }
    len = ch_rd32(r + doff + at);
    ch_buf_init(&cfrg);
    library_cfrg(r + doff + at + 4, len, DISK_APPLE_NAME, &cfrg);
    grow = (uint32_t)cfrg.len - len;

    ch_buf_init(out);
    ch_buf_put(out, r, doff + at);
    ch_buf_u32(out, (uint32_t)cfrg.len);
    ch_buf_put(out, cfrg.p, cfrg.len);
    ch_buf_put(out, r + doff + at + 4 + len, orig->len - (doff + at + 4 + len));
    ch_wr32(out->p + 4, moff + grow);
    ch_wr32(out->p + 8, dlen + grow);
    map = out->p + moff + grow;
    ch_wr32(map, doff);
    ch_wr32(map + 4, moff + grow);
    ch_wr32(map + 8, dlen + grow);
    ch_wr32(map + 12, mlen);
    for (i = 0; i < n; i++) {
        uint8_t *t = out->p + tl + grow + 2 + 8 * i;
        uint8_t *ref = out->p + tl + grow + ch_rd16(t + 6);
        for (j = 0; j <= ch_rd16(t + 4); j++, ref += 12) {
            uint32_t word = ch_rd32(ref + 4);
            if ((word & 0xFFFFFFu) > at)
                ch_wr32(ref + 4, word + grow);
        }
    }
    ch_buf_free(&cfrg);
}

/* SHA-256 of one fork equals want. */
static int panel_fork_is(const ch_buf *work, ch_hfs *v, const uint16_t exts[6], uint32_t len, const char *want)
{
    ch_buf b;
    char sha[65];

    ch_hfs_read_fork_buf(v, work, exts, len, &b);
    ch_sha256_hex(b.p, b.len, sha);
    ch_buf_free(&b);
    return strcmp(sha, want) == 0;
}

static void apply_disk_rest(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in, const ch_hfs_file *files,
                            size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *disk = ch_hfs_find(files, n_files, BSSCSIDISK_PATH);
    const ch_hfs_file *server = ch_hfs_find(files, n_files, POWERSERVER_PATH);
    int upgrade = panel_fork_is(work, v, server->d_exts, server->d_lg_len, POWERSERVER_B12_SHA256);
    int server_new = panel_fork_is(work, v, server->d_exts, server->d_lg_len, POWERSERVER_OWN_SHA256);
    size_t rec = (size_t)disk->leaf_node * 512 + disk->data_off, now_n;
    ch_hfs_file *now_files = NULL;
    ch_buf data, rsrc, moved, plugin, new_server, now;
    uint32_t system, folder, need, block = v->dr_al_blk_siz;
    ch_hcopy_file f;

    read_own_pef(in, DISK_REST_PEF, DISK_REST_PEF_SHA256, &plugin);
    if (has_file(files, n_files, DISK_APPLE_PATH)) {
        const ch_hfs_file *apple = ch_hfs_find(files, n_files, DISK_APPLE_PATH);
        if (!server_new || !panel_fork_is(work, v, disk->d_exts, disk->d_lg_len, DISK_REST_PEF_SHA256) ||
            !panel_fork_is(work, v, disk->r_exts, disk->r_lg_len, BSSCSIDISK_RSRC_SHA256) ||
            !panel_fork_is(work, v, apple->d_exts, apple->d_lg_len, BSSCSIDISK_DATA_SHA256) ||
            !panel_fork_is(work, v, apple->r_exts, apple->r_lg_len, DISK_APPLE_RSRC_SHA256))
            ch_die("the disk has only part of the disk rest plug-in, or another one; refusing");
        ch_buf_free(&plugin);
        return;
    }
    if (!panel_fork_is(work, v, disk->d_exts, disk->d_lg_len, BSSCSIDISK_DATA_SHA256) ||
        !panel_fork_is(work, v, disk->r_exts, disk->r_lg_len, BSSCSIDISK_RSRC_SHA256))
        ch_die("BSSCSIDisk is not the D11E4 plug-in; refusing the disk rest install");
    if (!upgrade && !server_new)
        ch_die("PowerServer is not the project's server; power_family_install goes first");
    ch_buf_init(&new_server);
    if (upgrade) {
        ch_buf_free(&new_server);
        read_own_pef(in, "PowerServer.pef", POWERSERVER_OWN_SHA256, &new_server);
    }
    if (plugin.len > disk->d_py_len || new_server.len > server->d_py_len || rec + 52 > ct->len)
        ch_die("the disk rest files do not fit where they go");
    system = ch_hcopy_child_folder(ct, 2, "Mac OS Folder");
    folder = system ? ch_hcopy_child_folder(ct, system, "System Libraries") : 0;
    if (folder == 0)
        ch_die("the disk has no \"Mac OS Folder:System Libraries\"");

    ch_hfs_read_fork_buf(v, work, disk->d_exts, disk->d_lg_len, &data);
    ch_hfs_read_fork_buf(v, work, disk->r_exts, disk->r_lg_len, &rsrc);
    disk_apple_rsrc(&rsrc, &moved);
    need = ((uint32_t)data.len + block - 1) / block + ((uint32_t)moved.len + block - 1) / block;
    if (ch_rd16(work->p + v->hfs_base + 1024 + 34) < need) /* drFreeBks */
        ch_die("no room on the disk for \"" DISK_APPLE_NAME "\" (%u free blocks needed)", (unsigned)need);

    memset(&f, 0, sizeof f);
    f.folder_id = folder;
    f.name = DISK_APPLE_NAME;
    f.type = (const uint8_t *)"maxb";
    f.creator = (const uint8_t *)"maxx";
    f.data = data.p;
    f.data_len = data.len;
    f.rsrc = moved.p;
    f.rsrc_len = moved.len;
    f.cr_dat = ch_rd32(ct->p + rec + 44); /* filCrDat / filMdDat of BSSCSIDisk */
    f.md_dat = ch_rd32(ct->p + rec + 48);
    f.label = DISK_APPLE_NAME;
    ch_hcopy_add_file(work, v, &f);

    /* the new catalog record may have moved the others */
    ch_buf_init(&now);
    ch_hfs_read_fork_buf(v, work, v->ct_exts, v->ct_fl_sz, &now);
    now_n = ch_hfs_parse_catalog(now.p, now.len, &now_files);
    install_d_fork(work, v, ch_hfs_find(now_files, now_n, BSSCSIDISK_PATH), "BSSCSIDisk", &plugin, &now);
    if (upgrade)
        install_d_fork(work, v, ch_hfs_find(now_files, now_n, POWERSERVER_PATH), "PowerServer", &new_server, &now);

    ch_hfs_free_catalog(now_files, now_n);
    ch_buf_free(&now);
    ch_buf_free(&data);
    ch_buf_free(&rsrc);
    ch_buf_free(&moved);
    ch_buf_free(&plugin);
    ch_buf_free(&new_server);
}

/* ------------------------------------------------------------------ hfsfs_busy_unmount_mark (F-54).
 * After the privilege changes above. At Shut Down open files keep VolumeUnmount from closing the start-up disk, so
 * HFS never sets drAtrb's "unmounted cleanly" bit, although it has just flushed the disk. DEVIATION from D11E4: that
 * busy exit (code+0xDAB8) writes the bit to the MDB on the disk (vcb+142 stays without it), and the next block
 * written to that volume first takes it off again, because catalog and bitmap reach the disk without an MDB merge.
 * No mark: locked or read-only volume, volume with a "No Copland Mount" marker, any error on the way. The volumes
 * that carry the mark are kept in 8 new data words; with all in use a further volume gets no mark. */
#define HFSUM_IN_SHA256 "af786f5470512f48afb19b81567dd6ec3a8c4e41571e7612dd9e2ba6888ff6dc"
#define HFSUM_OUT_SHA256 "104437786d44c99986e89fb6867e344f27f2493d6271b1ae86e9e05bcaedf534"
#define HFSUM_BUSY_SITE 0xDAB8u   /* b 0xDCD0: IsVolumeQuiescent failed, after a good VolumeFlush_Cache */
#define HFSUM_BUSY_EXIT 0xDCD0u
#define HFSUM_WRITE_PROC 0x1C48Cu /* HFSWriteBlockSGProc: mflr r0; the cache writes every volume block here */
#define HFSUM_WRITE_ASYNC 0x1C5A0u
#define HFSUM_CB_FIELDS 0x1E448u  /* VolumeFlush_CBFields: merges the MDB into the cache */
#define HFSUM_FLUSH_CACHE 0x1E79Cu
#define HFSUM_READ_MDB 0xD4A4u    /* ReadMDBRaw(vol, buffer): from the device */
#define HFSUM_CONN_WRITE 0x21BFCu /* glue BSStoreConnWrite: past the cache */
#define HFSUM_CONN_FLUSH 0x220ACu
#define HFSUM_TOC 0x270u          /* data-section offset of the TOC */
#define HFSUM_SLOTS 8u

static void um_mr(ch_hfsfs_asm *a, unsigned d, unsigned s) { a_i(a, 0x7C000378u | (s << 21) | (d << 16) | (s << 11)); }
static void um_lhz(ch_hfsfs_asm *a, unsigned d, unsigned disp, unsigned r)
{ a_i(a, 0xA0000000u | (d << 21) | (r << 16) | disp); }
static void um_call(ch_hfsfs_asm *a, uint32_t target) { a_b(a, 0, 0, target, 1); }
static void um_bdnz(ch_hfsfs_asm *a, uint32_t to) { a_bc(a, 16u, 0u, 0, 0, to); }

/* Write the 512 bytes at 0x40(r1) over the primary MDB of the volume at vol_at(r1), then flush; on any error go to
 * `fail`. */
static void um_write_mdb(ch_hfsfs_asm *a, unsigned vol_at, int fail)
{
    a_lwz(a, 5, vol_at, 1);
    a_lwz(a, 3, 116, 5);                       /* the store connection */
    a_addi(a, 4, 0, 0);
    a_lwz(a, 5, 104, 5);                       /* block size */
    a_i(a, 0x54A5083Cu);                       /* slwi r5,r5,1: block 2, as ReadMDBRaw */
    a_addi(a, 6, 0, 512);
    a_addi(a, 7, 1, 0x40);
    um_call(a, HFSUM_CONN_WRITE);
    a_lwz(a, 2, 20, 1);
    a_cmpwi(a, 3, 0);
    a_bne(a, 1, fail, 0, 0);
    a_lwz(a, 5, vol_at, 1);
    a_lwz(a, 3, 116, 5);
    um_call(a, HFSUM_CONN_FLUSH);
    a_lwz(a, 2, 20, 1);
    a_cmpwi(a, 3, 0);
    a_bne(a, 1, fail, 0, 0);
}

/* Read the MDB into 0x40(r1) for the volume in r3; on an error or a wrong signature go to `fail`. */
static void um_read_mdb(ch_hfsfs_asm *a, int fail)
{
    a_addi(a, 4, 1, 0x40);
    um_call(a, HFSUM_READ_MDB);
    a_cmpwi(a, 3, 0);
    a_bne(a, 1, fail, 0, 0);
    um_lhz(a, 0, 0x40, 1);
    a_cmpwi(a, 0, 0x4244);                     /* 'BD' */
    a_bne(a, 1, fail, 0, 0);
}

/* The busy exit's code (entry[0]) and the guard of the two write procs (entry[1], entry[2]); slots = the data words,
 * relative to r2. */
static void hfsum_stubs(ch_hfsfs_asm *a, uint32_t slots, uint32_t entry[3])
{
    static const uint32_t proc[2] = { HFSUM_WRITE_PROC, HFSUM_WRITE_ASYNC };
    uint32_t loop;
    unsigned k;

    entry[0] = a_pc(a);                        /* frame: 56 flags, 68 volume, 76 VCB, 80 the error */
    a_lwz(a, 3, 56, 1);
    a_andis_(a, 0, 3, 0x1000);                 /* IsMaxwellVolume */
    a_beq(a, 1, L_UM_OUT, 0, 0);
    a_lwz(a, 4, 76, 1);
    um_lhz(a, 0, 142, 4);
    a_i(a, 0x70008080u);                       /* andi. r0,r0,0x8080: locked */
    a_bne(a, 1, L_UM_OUT, 0, 0);
    a_lwz(a, 5, 68, 1);
    a_lwz(a, 0, 44, 5);
    a_andis_(a, 0, 0, 0x2000);                 /* read-only */
    a_bne(a, 1, L_UM_OUT, 0, 0);
    a_i(a, 0x94210000u | (0x10000u - 0x260u)); /* stwu r1,-0x260(r1) */
    a_stw(a, 5, 0x240, 1);
    a_addi(a, 7, 2, slots);                    /* a slot: the volume's own, else a free one */
    a_addi(a, 0, 0, HFSUM_SLOTS);
    a_i(a, 0x7C0903A6u);                       /* mtctr r0 */
    loop = a_pc(a);
    a_lwz(a, 8, 0, 7);
    a_cmplw(a, 0, 8, 5);
    a_beq(a, 1, L_UM_SLOT, 0, 0);
    a_addi(a, 7, 7, 4);
    um_bdnz(a, loop);
    a_addi(a, 7, 2, slots);
    a_i(a, 0x7C0903A6u);
    a_label(a, L_UM_FREE);
    a_lwz(a, 8, 0, 7);
    a_cmpwi(a, 8, 0);
    a_beq(a, 1, L_UM_SLOT, 0, 0);
    a_addi(a, 7, 7, 4);
    um_bdnz(a, a->lab[L_UM_FREE]);
    a_b(a, 1, L_UM_POP, 0, 0);
    a_label(a, L_UM_SLOT);
    a_stw(a, 7, 0x244, 1);
    um_mr(a, 3, 5);
    um_call(a, HFSUM_CB_FIELDS);
    a_cmpwi(a, 3, 0);
    a_bne(a, 1, L_UM_POP, 0, 0);
    a_lwz(a, 3, 0x240, 1);
    um_call(a, HFSUM_FLUSH_CACHE);
    a_cmpwi(a, 3, 0);
    a_bne(a, 1, L_UM_POP, 0, 0);
    a_lwz(a, 3, 0x240, 1);
    um_read_mdb(a, L_UM_POP);
    um_lhz(a, 0, 0x4A, 1);
    a_i(a, 0x60000100u);                       /* ori r0,r0,0x100 */
    a_i(a, 0xB001004Au);                       /* sth r0,0x4A(r1) */
    a_lwz(a, 7, 0x244, 1);                     /* remembered before the write */
    a_lwz(a, 5, 0x240, 1);
    a_stw(a, 5, 0, 7);
    um_write_mdb(a, 0x240, L_UM_POP);
    a_label(a, L_UM_POP);
    a_addi(a, 1, 1, 0x260);
    a_label(a, L_UM_OUT);
    a_b(a, 0, 0, HFSUM_BUSY_EXIT, 0);

    for (k = 0; k < 2u; k++) {                 /* r3 = the volume; r3..r6 are the proc's arguments */
        entry[1 + k] = a_pc(a);
        a_addi(a, 11, 2, slots);
        a_addi(a, 0, 0, HFSUM_SLOTS);
        a_i(a, 0x7C0903A6u);
        loop = a_pc(a);
        a_lwz(a, 12, 0, 11);
        a_cmplw(a, 0, 12, 3);
        a_i(a, 0x41820000u | 20u);             /* beq: 5 words on */
        a_addi(a, 11, 11, 4);
        um_bdnz(a, loop);
        a_i(a, 0x7C0802A6u);                   /* mflr r0: the word the branch replaced */
        a_b(a, 0, 0, proc[k] + 4u, 0);
        a_i(a, 0x7C0802A6u);                   /* marked */
        a_stw(a, 0, 8, 1);
        a_i(a, 0x94210000u | (0x10000u - 0x280u));
        a_stw(a, 3, 0x240, 1);
        a_stw(a, 4, 0x244, 1);
        a_stw(a, 5, 0x248, 1);
        a_stw(a, 6, 0x24C, 1);
        a_stw(a, 11, 0x260, 1);
        a_b(a, 1, L_UM_HIT, 0, 1);
        a_lwz(a, 3, 0x240, 1);
        a_lwz(a, 4, 0x244, 1);
        a_lwz(a, 5, 0x248, 1);
        a_lwz(a, 6, 0x24C, 1);
        a_addi(a, 1, 1, 0x280);
        a_lwz(a, 0, 8, 1);
        a_i(a, 0x7C0803A6u);                   /* mtlr r0; r0 stays the return address */
        a_b(a, 0, 0, proc[k] + 4u, 0);
    }

    /* called by both guards, on their frame: take the mark off the disk, then forget the volume */
    a_label(a, L_UM_HIT);
    a_i(a, 0x7C0802A6u);
    a_stw(a, 0, 0x264, 1);
    um_read_mdb(a, L_UM_DONE);
    um_lhz(a, 0, 0x4A, 1);
    a_i(a, 0x700C0100u);                       /* andi. r12,r0,0x100 */
    a_beq(a, 1, L_UM_FORGET, 0, 0);
    a_i(a, 0x5400062Cu);                       /* rlwinm r0,r0,0,24,22 */
    a_i(a, 0xB001004Au);
    um_write_mdb(a, 0x240, L_UM_DONE);
    a_label(a, L_UM_FORGET);
    a_lwz(a, 11, 0x260, 1);
    a_addi(a, 0, 0, 0);
    a_stw(a, 0, 0, 11);
    a_label(a, L_UM_DONE);
    a_lwz(a, 0, 0x264, 1);
    a_i(a, 0x7C0803A6u);
    a_i(a, 0x4E800020u);
}

static void hfsum_patch(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    static const uint32_t site[3] = { HFSUM_BUSY_SITE, HFSUM_WRITE_PROC, HFSUM_WRITE_ASYNC };
    static const uint32_t word[3] = { 0x48000218u, 0x7C0802A6u, 0x7C0802A6u };
    ch_buf grown, data, zeros;
    ch_hfsfs_asm a;
    char sha[65];
    uint32_t code_off, stub, slot, entry[3];
    size_t nw, k;

    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("HFSFileSystem is not the known input; refusing the busy unmount mark (sha256 %s)", sha);
    code_off = ch_rd32(fork->p + 40 + 20);
    for (k = 0; k < 3u; k++)
        if (code_off + site[k] + 4u > fork->len || ch_rd32(fork->p + code_off + site[k]) != word[k])
            ch_die("unexpected HFSFileSystem bytes; refusing the busy unmount mark");
    memset(&a, 0, sizeof a);
    hfsum_stubs(&a, 0, entry); /* for the length only */
    nw = a.nw;
    ch_buf_init(&zeros);
    ch_buf_zero(&zeros, 4u * (uint32_t)nw);
    ch_pef_grow_code_section(fork->p, fork->len, zeros.p, zeros.len, &grown, &stub);
    ch_buf_free(&zeros);
    pef_grow_data_zero_fill(grown.p, grown.len, 4u * HFSUM_SLOTS, &data, &slot);
    ch_buf_free(&grown);
    if (slot < HFSUM_TOC || slot - HFSUM_TOC >= 0x8000u - 4u * HFSUM_SLOTS)
        ch_die("HFSFileSystem data words are out of the TOC's reach");
    memset(&a, 0, sizeof a);
    a.base = stub;
    hfsum_stubs(&a, slot - HFSUM_TOC, entry);
    if (a_bytes(&a) != nw || code_off + stub + 4u * (uint32_t)nw > data.len)
        ch_die("HFSFileSystem stub length changed");
    for (k = 0; k < nw; k++)
        ch_wr32(data.p + code_off + stub + 4u * (uint32_t)k, a.w[k]);
    for (k = 0; k < 3u; k++)
        ch_wr32(data.p + code_off + site[k], ch_ppc_branch(site[k], entry[k], 0));
    ch_buf_free(fork);
    *fork = data;
    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_out) != 0)
        ch_die("HFSFileSystem after the busy unmount mark is not the expected bytes (sha256 %s)", sha);
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_hfs_unmount_mark(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    hfsum_patch(fork, sha_in_override ? sha_in_override : HFSUM_IN_SHA256,
                sha_out_override ? sha_out_override : HFSUM_OUT_SHA256);
}
#endif

static void apply_hfsfs_busy_unmount_mark(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                          const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, HFSFS_PATH);
    ch_buf fork;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    hfsum_patch(&fork, HFSUM_IN_SHA256, HFSUM_OUT_SHA256);
    install_d_fork(work, v, ent, "HFSFileSystem", &fork, ct);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ resources_map_changed (F-66).
 * D11E4's Resources never sets mapChanged (0x20) in the file record's attributes (+24), so CloseResFile and
 * the end of a program write every change, also one the program has withdrawn by clearing the bit, and
 * GetResFileAttrs never shows it (measured on 7.5.5: set by ChangedResource, SetResInfo and SetResAttrs;
 * AddResource and RemoveResource set 0x60; also on a read-only file, as long as the call succeeds).
 * ChangedResource after a size change gives 0x60 on 7.5.5; here it stays 0x20.
 * RsrcFile_Update keeps 0x60 out of the container's attributes and clears it after a good
 * RMCUpdateResFile; NewFile masks it on load. CloseResFile and RsrcFile_TermNormal call the update only
 * while 0x20 is set; otherwise nothing is marshalled from the changes. What WriteResource has already
 * taken (the entry's committed data, +20; not added, not removed) is still written, with the committed
 * bytes, and the container is flushed. A read-only file (RsrcFile_IsReadOnly) is left alone. An explicit
 * UpdateResFile is not gated. */
#define RMC_IN_SHA256 RDL_OUT_SHA256
#define RMC_OUT_SHA256 "303652bd93c006e2aafe2b1bd9b521a4b03b4204b0eba47aa445cf6944e8977e"
#define RMC_CHANGED_SITE 0x1E30u  /* _eRMChangedResource: lwz r3,64(r1), after all paths */
#define RMC_ATTRS_SITE 0x1490u    /* _eRMSetResAttributes: lwz r3,56(r1), after all paths */
#define RMC_INFO_SITE 0x1F08u     /* _eRMSetResInfo: sth r3,64(r1), RsrcDir_SetInfo's result */
#define RMC_ADD_SITE 0x1D64u      /* _eRMAddResource: lwz r3,104(r1), success only */
#define RMC_REMOVE_SITE 0x1FF0u   /* _eRMRemoveResource: stw r3,56(r1), RsrcDir_RemoveEntry's result */
#define RMC_SETATTR_SITE 0xA410u  /* RsrcFile_Update: bl RMCSetFileAttributes */
#define RMC_UPDATED_SITE 0xA434u  /* RsrcFile_Update: sth r3,56(r1), RMCUpdateResFile's result */
#define RMC_NEWFILE_SITE 0xA78Cu  /* NewFile: lwz r3,88(r1), after RMCGetFileAttributes */
#define RMC_CLOSE_SITE 0x292Cu    /* _eRMCloseResFile: bl UpdateResFile (own export) */
#define RMC_TERM_SITE 0x99B8u     /* RsrcFile_TermNormal: bl RsrcFile_Update */
#define RMC_WRITE_ENTRY 0x8834u   /* WriteResourceToContain(directory, entry) */
#define RMC_FILE_UPDATE 0xA394u
#define RMC_IS_READONLY 0xA610u
#define RMC_GLUE_UPDATE 0x11310u  /* RMCUpdateResFile */
#define RMC_GLUE_SETATTR 0x11478u /* RMCSetFileAttributes */
#define RMC_GLUE_EXPORT 0x11460u  /* UpdateResFile */
#define RMC_NSITES 10u

static const ch_word_patch rmc_sites[RMC_NSITES] = { /* new_w unused: each becomes a bl to its stub */
    { RMC_CHANGED_SITE, 0x80610040u, 0u }, { RMC_ATTRS_SITE, 0x80610038u, 0u },
    { RMC_INFO_SITE, 0xB0610040u, 0u },    { RMC_ADD_SITE, 0x80610068u, 0u },
    { RMC_REMOVE_SITE, 0x90610038u, 0u },  { RMC_SETATTR_SITE, 0x48007069u, 0u },
    { RMC_UPDATED_SITE, 0xB0610038u, 0u }, { RMC_NEWFILE_SITE, 0x80610058u, 0u },
    { RMC_CLOSE_SITE, 0x4800EB35u, 0u },   { RMC_TERM_SITE, 0x480009DDu, 0u },
};

/* set `bits` in the attributes of the record in r4, return */
static void rmc_mark(ch_hfsfs_asm *a, unsigned bits)
{
    a_i(a, 0x88040018u);        /* lbz r0,24(r4) */
    a_i(a, 0x60000000u | bits); /* ori r0,r0,bits */
    a_i(a, 0x98040018u);        /* stb r0,24(r4) */
    a_i(a, 0x4E800020u);
}

static void rmc_stubs(ch_hfsfs_asm *a, uint32_t entry[RMC_NSITES])
{
    const uint32_t bnelr = 0x4C820020u, blr = 0x4E800020u, mask = 0x540006F0u; /* rlwinm r0,r0,0,27,24: ~0x60 */

    entry[0] = a_pc(a); /* ChangedResource */
    a_lwz(a, 3, 64, 1); a_cmpwi(a, 3, 0); a_i(a, bnelr); a_lwz(a, 4, 56, 1); rmc_mark(a, 0x20u);
    entry[1] = a_pc(a); /* SetResAttrs */
    a_lwz(a, 3, 56, 1); a_cmpwi(a, 3, 0); a_i(a, bnelr); a_lwz(a, 4, 60, 1); rmc_mark(a, 0x20u);
    entry[2] = a_pc(a); /* SetResInfo */
    a_i(a, 0xB0610040u); a_i(a, 0x7C600735u) /* extsh. r0,r3 */; a_i(a, bnelr); a_lwz(a, 4, 56, 1);
    rmc_mark(a, 0x20u);
    entry[3] = a_pc(a); /* AddResource, success path */
    a_lwz(a, 4, 60, 1); a_lwz(a, 3, 104, 1); rmc_mark(a, 0x60u);
    entry[4] = a_pc(a); /* RemoveResource */
    a_stw(a, 3, 56, 1); a_cmpwi(a, 3, 0); a_i(a, bnelr); a_lwz(a, 4, 60, 1); rmc_mark(a, 0x60u);
    entry[5] = a_pc(a); /* RsrcFile_Update: the container does not get 0x60 */
    a_i(a, 0x548406F0u); /* rlwinm r4,r4,0,27,24 */
    a_b(a, 0, 0, RMC_GLUE_SETATTR, 0);
    entry[6] = a_pc(a); /* RsrcFile_Update: written, so no longer changed */
    a_i(a, 0xB0610038u); a_i(a, 0x7C600735u); a_i(a, bnelr); a_lwz(a, 4, 88, 1);
    a_i(a, 0x88040018u); a_i(a, mask); a_i(a, 0x98040018u); a_i(a, blr);
    entry[7] = a_pc(a); /* NewFile */
    a_lwz(a, 4, 56, 1); a_i(a, 0x88040018u); a_i(a, mask); a_i(a, 0x98040018u); a_lwz(a, 3, 88, 1);
    a_i(a, blr);
    entry[8] = a_pc(a); /* CloseResFile: r3 = refnum, the record is at 56(r1) */
    a_lwz(a, 11, 56, 1);
    a_i(a, 0x898B0018u); /* lbz r12,24(r11) */
    a_i(a, 0x71800020u); /* andi. r0,r12,0x20 */
    a_beq(a, 1, L_RM_CLOSE, 0, 0);
    a_b(a, 0, 0, RMC_GLUE_EXPORT, 0);
    a_label(a, L_RM_CLOSE);
    a_stw(a, 2, 20, 1);  /* the caller reloads r2 from here */
    a_i(a, 0x7D635B78u); /* mr r3,r11 */
    a_b(a, 1, L_RM_FLUSH, 0, 0);
    entry[9] = a_pc(a); /* RsrcFile_TermNormal: r3 = record */
    a_i(a, 0x89830018u); /* lbz r12,24(r3) */
    a_i(a, 0x71800020u);
    a_beq(a, 1, L_RM_FLUSH, 0, 0);
    a_b(a, 0, 0, RMC_FILE_UPDATE, 0);

    /* flush(record): committed data only, then the container. r31 record, r30 directory, r29 type,
     * r28 entry; 56(r1) the entry's attributes. */
    a_label(a, L_RM_FLUSH);
    a_i(a, 0x7C0802A6u); a_stw(a, 0, 8, 1); a_i(a, 0x9421FFB0u); /* stwu r1,-80(r1) */
    a_stw(a, 2, 20, 1);
    a_stw(a, 28, 64, 1); a_stw(a, 29, 68, 1); a_stw(a, 30, 72, 1); a_stw(a, 31, 76, 1);
    a_i(a, 0x7C7F1B78u); /* mr r31,r3 */
    a_b(a, 0, 0, RMC_IS_READONLY, 1);
    a_cmpwi(a, 3, 0);
    a_bne(a, 1, L_RM_OUT, 0, 0);
    a_lwz(a, 30, 20, 31); a_lwz(a, 29, 4, 30);
    a_label(a, L_RM_TYPE);
    a_cmplwi(a, 0, 29, 0); a_beq(a, 1, L_RM_UPDATE, 0, 0);
    a_lwz(a, 28, 4, 29);
    a_label(a, L_RM_ENTRY);
    a_cmplwi(a, 0, 28, 0); a_beq(a, 1, L_RM_NEXTTYPE, 0, 0);
    a_lwz(a, 0, 20, 28); a_cmpwi(a, 0, 0); a_beq(a, 1, L_RM_NEXT, 0, 0);   /* nothing committed */
    a_i(a, 0x881C001Du); a_cmpwi(a, 0, 0); a_bne(a, 1, L_RM_NEXT, 0, 0);   /* lbz r0,29(r28): removed */
    a_i(a, 0x881C001Eu); a_cmpwi(a, 0, 0); a_bne(a, 1, L_RM_NEXT, 0, 0);   /* lbz r0,30(r28): added */
    a_i(a, 0xA81C0006u); a_stw(a, 0, 56, 1);                               /* lha r0,6(r28) */
    a_i(a, 0x540007FAu); a_i(a, 0xB01C0006u);                              /* clear resChanged: */
    a_i(a, 0x7FC3F378u); a_i(a, 0x7F84E378u);                              /* mr r3,r30; mr r4,r28 */
    a_b(a, 0, 0, RMC_WRITE_ENTRY, 1);                                      /* writes the committed bytes */
    a_i(a, 0xA81C0006u); a_lwz(a, 4, 56, 1);
    a_i(a, 0x508007BCu); a_i(a, 0xB01C0006u);                              /* and give the flag back */
    a_label(a, L_RM_NEXT);
    a_lwz(a, 28, 32, 28); a_b(a, 1, L_RM_ENTRY, 0, 0);
    a_label(a, L_RM_NEXTTYPE);
    a_lwz(a, 29, 12, 29); a_b(a, 1, L_RM_TYPE, 0, 0);
    a_label(a, L_RM_UPDATE);
    a_lwz(a, 3, 4, 31);
    a_b(a, 0, 0, RMC_GLUE_UPDATE, 1);
    a_lwz(a, 2, 20, 1);
    a_label(a, L_RM_OUT);
    a_lwz(a, 28, 64, 1); a_lwz(a, 29, 68, 1); a_lwz(a, 30, 72, 1); a_lwz(a, 31, 76, 1);
    a_addi(a, 1, 1, 80); a_lwz(a, 0, 8, 1); a_i(a, 0x7C0803A6u); a_i(a, blr);
}

static void rmc_patch(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    ch_buf grown, zeros;
    ch_hfsfs_asm a;
    char sha[65];
    uint32_t code_off, stub, entry[RMC_NSITES];
    size_t nw, k;

    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("Resources is not the known input; refusing the F-66 patch (sha256 %s)", sha);
    code_off = ch_rd32(fork->p + 40 + 20);
    for (k = 0; k < RMC_NSITES; k++)
        if (code_off + rmc_sites[k].off + 4u > fork->len ||
            ch_rd32(fork->p + code_off + rmc_sites[k].off) != rmc_sites[k].old_w)
            ch_die("unexpected Resources bytes; refusing the F-66 patch");
    memset(&a, 0, sizeof a);
    rmc_stubs(&a, entry); /* for the length only */
    nw = a.nw;
    ch_buf_init(&zeros);
    ch_buf_zero(&zeros, 4u * (uint32_t)nw);
    ch_pef_grow_code_section(fork->p, fork->len, zeros.p, zeros.len, &grown, &stub);
    ch_buf_free(&zeros);
    memset(&a, 0, sizeof a);
    a.base = stub;
    rmc_stubs(&a, entry);
    if (a_bytes(&a) != nw || code_off + stub + 4u * (uint32_t)nw > grown.len)
        ch_die("Resources stub length changed");
    for (k = 0; k < nw; k++)
        ch_wr32(grown.p + code_off + stub + 4u * (uint32_t)k, a.w[k]);
    for (k = 0; k < RMC_NSITES; k++)
        ch_wr32(grown.p + code_off + rmc_sites[k].off, ch_ppc_branch(rmc_sites[k].off, entry[k], 1));
    ch_buf_free(fork);
    *fork = grown;
    if (sha_out) {
        ch_sha256_hex(fork->p, fork->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the F-66 Resources result is not the expected bytes (sha256 %s)", sha);
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_map_changed(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    rmc_patch(fork, sha_in_override ? sha_in_override : RMC_IN_SHA256,
              sha_out_override ? sha_out_override : RMC_OUT_SHA256);
}
#endif

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_grow_data_fork(ch_buf *work, const ch_hfs *v, ch_hfs_file *ent, size_t len, ch_buf *ct)
{
    grow_data_fork(work, v, ent, len, ct);
}
#endif

static void apply_resources_map_changed(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                        const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, RESOURCES_PATH);
    ch_hfs_file grown = *ent; /* the stubs do not fit in the fork's allocation blocks */
    ch_buf fork;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    rmc_patch(&fork, RMC_IN_SHA256, RMC_OUT_SHA256);
    grow_data_fork(work, v, &grown, fork.len, ct);
    install_d_fork(work, v, &grown, "Resources", &fork, ct);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ coreresources_tree_links (part of F-68).
 * D11E4 defect: TBinaryTree::Delete (code+0x129B0) takes a node out of the tree but leaves its own left (+4)
 * and right (+8) links, TRecord::SetRecordID writes the ID only, and TBinaryTree::Insert (code+0x12CE8) hangs
 * a node in as a leaf without touching them. A record moved by TModernContainer::SetResourceInfo (Delete,
 * SetRecordID, Insert) therefore comes back with its old children, and the tree gets a loop that the next walk
 * never leaves. No new ID reached the container before resources_renamed_lookup.
 * Delete's common exit now clears both links of the node it returns; the two branches into the middle of that
 * exit go to its start. No caller uses the links of a deleted node: they take the next one first. */
#define CRTL_IN_SHA256 CORERES_MAP_OUT_SHA256
#define CRTL_OUT_SHA256 "42355f6db1fc42914a51487c2bf36d667386ba1220b8d50a23b44a1a5444844b"
#define CRTL_NWORDS 5u

static const struct { uint32_t off, old_w, new_w; } crtl_words[CRTL_NWORDS] = {
    { 0x12AA4u, 0x480001E8u, 0x480001E0u }, /* b 0x12C84 */
    { 0x12B84u, 0x48000108u, 0x48000100u }, /* b 0x12C84 */
    { 0x12C88u, 0x90610048u, 0x38000000u }, /* li r0,0 (r3 = the node, loaded at 0x12C84) */
    { 0x12C8Cu, 0x80610048u, 0x90030004u }, /* stw r0,4(r3) */
    { 0x12C90u, 0x48000004u, 0x90030008u }, /* stw r0,8(r3) */
};

static void crtl_patch(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    char sha[65];
    uint32_t code_off;
    unsigned k;

    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("CoreResources is not the known input; refusing the tree-link patch (sha256 %s)", sha);
    code_off = ch_rd32(fork->p + 40 + 20);
    for (k = 0; k < CRTL_NWORDS; k++)
        if (code_off + crtl_words[k].off + 4u > fork->len
            || ch_rd32(fork->p + code_off + crtl_words[k].off) != crtl_words[k].old_w)
            ch_die("unexpected CoreResources bytes; refusing the tree-link patch");
    for (k = 0; k < CRTL_NWORDS; k++)
        ch_wr32(fork->p + code_off + crtl_words[k].off, crtl_words[k].new_w);
    if (sha_out) {
        ch_sha256_hex(fork->p, fork->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the tree-link CoreResources result is not the expected bytes (sha256 %s)", sha);
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_tree_links(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    crtl_patch(fork, sha_in_override ? sha_in_override : CRTL_IN_SHA256,
               sha_out_override ? sha_out_override : CRTL_OUT_SHA256);
}
#endif

static void apply_coreresources_tree_links(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                           const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, CORERES_PATH);
    ch_buf fork;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    crtl_patch(&fork, CRTL_IN_SHA256, CRTL_OUT_SHA256);
    install_d_fork(work, v, ent, "CoreResources", &fork, ct);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ resources_renamed_lookup (F-68).
 * RsrcDir_SetInfo writes a new ID over the old one in the directory entry; the container learns it only at
 * UpdateResFile. Every lookup until then, and the update itself, asked the container for the new ID: the
 * rename was never saved, data written after it was lost, and a RemoveResource after it removed nothing.
 * The entry grows from 36 to 44 bytes: +36 the ID the container has, +38 a flag (not 0: they differ), +40 the
 * ID the container had when this update began. SetInfo remembers the first one; renaming back to it clears the
 * flag; the container lookups use +36 while the flag is set, the information pass's new ID included. A
 * CloseResFile with mapChanged cleared (F-66) does not run RsrcDir_Update, so the new ID is dropped.
 * The container keys its records by type and ID in a binary tree that silently does not insert a second record
 * of one key, and a record outside the tree is not written. So no two records may ever get the same ID:
 * RsrcDir_Update, before it adds or writes anything, gives all renamed resources their new IDs itself.
 *  1. Each goes to a free ID from 16384 up (two can then swap IDs, or pass one along).
 *  2. A new ID that stays taken is refused: it belongs to a resource that is not renamed away, to a resource
 *     being added, or to an earlier renamed one (directory order) wanting the same ID. A refused resource goes
 *     back to the ID it had, which can refuse another in turn; this repeats until nothing changes.
 *     If that old ID was meanwhile given to an added resource, it keeps the free ID from step 1 in the file.
 *  3. The others get their new IDs.
 * A refused resource keeps the program's ID in memory and its flag: its data and other changes are saved where
 * the container has it, and a later update saves the new ID once it is free. (Before this operation the
 * rename was ignored; System 7.5.5, which works on map entries, keeps two resources with one ID.)
 * A failing step puts every ID back and RsrcFile_Update answers the error. */
#define RN_IN_SHA256 RMC_OUT_SHA256
#define RN_OUT_SHA256 "6ff7306ef82a286e0a92317bae6e5ad5517c597cd597f0262c22f2452580bff5"
#define RN_SIZE_OLD 0x38C00024u  /* li r6,36 */
#define RN_SIZE_NEW 0x38C0002Cu  /* li r6,44 */
#define RN_NEWENTRY_SIZE 0x7858u
#define RN_DISPOSE_SIZE 0x7A80u
#define RN_INIT_SITE 0x78DCu     /* NewResourceEntry: stw r6,12(r11), r6 = 0 */
#define RN_SETINFO_SITE 0x4FBCu  /* RsrcDir_SetInfo: sth r5,4(r6) */
#define RN_MOVE_SITE 0x4CE0u     /* RsrcDir_Update: bl AddMarkedResourcesToContainer */
#define RN_ERR_SITE 0xA3FCu      /* RsrcFile_Update: the nop after bl RsrcDir_Update */
#define RN_ADD_MARKED 0x8DA0u
#define RN_TEMP_FIRST 0x4000u    /* the first ID tried in step 1 */
#define RN_UPDATE_EXIT 0x4D04u   /* RsrcDir_Update's epilogue */
#define RN_GLUE_FIND 0x112E0u    /* RMCFindResourceByID(container, type, id, &ref) */
#define RN_GLUE_SETINFO 0x11748u /* RMCSetResourceInfo(container, ref, id, name); no name keeps the name */
#define RN_NLOOK 11u
#define RN_NSTUBS 8u             /* init, SetInfo, error, move, then the lookup stubs for r6..r9 */
#define RN_NSITES (RN_NLOOK + 6u)

/* the ten container lookups by an entry's ID and the ID the information pass sets: lha r5,4(rX) */
static const uint32_t rn_look_at[RN_NLOOK] = { 0x50ECu, 0x5334u, 0x56C8u, 0x57FCu, 0x5934u,
                                              0x5BD8u, 0x5F14u, 0x886Cu, 0x8CB4u, 0x8FC0u, 0x9020u };
static const uint32_t rn_look_reg[RN_NLOOK] = { 8u, 7u, 8u, 7u, 8u, 9u, 6u, 6u, 9u, 6u, 6u };

enum { RN_INIT, RN_SETINFO, RN_ERR, RN_MOVE, RN_LOOK6 };

/* _lwz-like forms the small assembler does not have */
static void rn_d(ch_hfsfs_asm *a, uint32_t op, unsigned d, unsigned disp, unsigned r)
{
    a_i(a, (op << 26) | (d << 21) | (r << 16) | (disp & 0xFFFFu));
}
#define RN_LBZ(d, o, r) rn_d(a, 34u, d, o, r)
#define RN_STB(d, o, r) rn_d(a, 38u, d, o, r)
#define RN_LHA(d, o, r) rn_d(a, 42u, d, o, r)
#define RN_STH(d, o, r) rn_d(a, 44u, d, o, r)
#define RN_LI(d, v) a_addi(a, d, 0, v)
#define RN_MR(d, s) a_i(a, 0x7C000378u | ((s) << 21) | ((d) << 16) | ((s) << 11))
#define RN_EXTSH(r) a_i(a, 0x7C000734u | ((r) << 21) | ((r) << 16))
#define RN_CMPW(x, y) a_i(a, 0x7C000000u | ((x) << 16) | ((y) << 11))

/* a frame that keeps r2 at 20(r1) for the glue; 64(r1) up holds r25..r31 of the move */
static void rn_enter(ch_hfsfs_asm *a, unsigned size)
{
    a_i(a, 0x7C0802A6u); a_stw(a, 0, 8, 1); a_i(a, 0x94210000u | (0x10000u - size)); /* stwu r1,-size(r1) */
    a_stw(a, 2, 20, 1);
}

static void rn_leave(ch_hfsfs_asm *a, unsigned size)
{
    a_addi(a, 1, 1, size); a_lwz(a, 0, 8, 1); a_i(a, 0x7C0803A6u);
}

/* RMCFindResourceByID(*r31, type of the entry r30, id in r5, &56(r1)); r3 = its result, sign-extended */
static void rn_find(ch_hfsfs_asm *a)
{
    a_lwz(a, 3, 0, 31); a_lwz(a, 4, 0, 30); a_addi(a, 6, 1, 56);
    a_b(a, 0, 0, RN_GLUE_FIND, 1);
    a_lwz(a, 2, 20, 1); RN_EXTSH(3);
}

enum { RL_TYPE, RL_ENTRY, RL_NEXT, RL_NEXTTYPE, RL_END, RL_N };
enum { RS_RETYPE, RS_HELD, RS_TEMP, RS_OUT_RETYPE, RS_HELD_LOOP, RS_HELD_NEXT, RS_HELD_ASK, RS_HELD_YES,
       RS_HELD_OUT, RS_CAND, RS_SCAN, RS_ASK, RS_TAKEN, RS_OUT_TEMP, RS_REPEAT, RS_SAME, RS_ADV, RS_BLOCK,
       RS_STORE, RS_KEEP, RS_FAIL, RS_N };
#define RN_SUB(x) (L_RN_FIRST + (x))
#define RN_LOOP(n, x) (L_RN_FIRST + RS_N + (n) * RL_N + (x))
#define RN_BLT(lab) a_bc(a, 12u, 0u, 1, lab, 0)
#define RN_BGT(lab) a_bc(a, 12u, 1u, 1, lab, 0)

/* for every renamed entry that is not removed: r29 its type node, r30 the entry */
static void rn_each(ch_hfsfs_asm *a, int n)
{
    a_lwz(a, 29, 4, 31);
    a_label(a, RN_LOOP(n, RL_TYPE));
    a_cmplwi(a, 0, 29, 0); a_beq(a, 1, RN_LOOP(n, RL_END), 0, 0);
    a_lwz(a, 30, 4, 29);
    a_label(a, RN_LOOP(n, RL_ENTRY));
    a_cmplwi(a, 0, 30, 0); a_beq(a, 1, RN_LOOP(n, RL_NEXTTYPE), 0, 0);
    RN_LBZ(0, 38, 30); a_cmpwi(a, 0, 0); a_beq(a, 1, RN_LOOP(n, RL_NEXT), 0, 0);
    RN_LBZ(0, 29, 30); a_cmpwi(a, 0, 0); a_bne(a, 1, RN_LOOP(n, RL_NEXT), 0, 0); /* removed */
}

static void rn_next(ch_hfsfs_asm *a, int n)
{
    a_label(a, RN_LOOP(n, RL_NEXT));
    a_lwz(a, 30, 32, 30); a_b(a, 1, RN_LOOP(n, RL_ENTRY), 0, 0);
    a_label(a, RN_LOOP(n, RL_NEXTTYPE));
    a_lwz(a, 29, 12, 29); a_b(a, 1, RN_LOOP(n, RL_TYPE), 0, 0);
    a_label(a, RN_LOOP(n, RL_END));
}

static void rn_call(ch_hfsfs_asm *a, int sub) { a_b(a, 1, RN_SUB(sub), 0, 1); }

static void rn_fail_if_nonzero(ch_hfsfs_asm *a)
{
    a_cmpwi(a, 3, 0); a_bne(a, 1, RN_SUB(RS_FAIL), 0, 0);
}

/* the move's three routines: r31 directory, r30 entry, r29 type node, r28 the next free ID to try */
static void rn_routines(ch_hfsfs_asm *a)
{
    const uint32_t blr = 0x4E800020u;

    a_label(a, RN_SUB(RS_RETYPE)); /* give r30's record the ID r5; r3 = 0 or the error */
    rn_enter(a, 64u);
    a_stw(a, 5, 60, 1);
    RN_LHA(5, 36, 30);
    rn_find(a);
    a_cmpwi(a, 3, 0); a_bne(a, 1, RN_SUB(RS_OUT_RETYPE), 0, 0);
    a_lwz(a, 3, 0, 31); a_lwz(a, 4, 56, 1); a_lwz(a, 5, 60, 1); RN_LI(6, 0);
    a_b(a, 0, 0, RN_GLUE_SETINFO, 1);
    a_lwz(a, 2, 20, 1); a_cmpwi(a, 3, 0); a_bne(a, 1, RN_SUB(RS_OUT_RETYPE), 0, 0);
    a_lwz(a, 0, 60, 1); RN_STH(0, 36, 30);
    a_label(a, RN_SUB(RS_OUT_RETYPE));
    rn_leave(a, 64u); a_i(a, blr);

    a_label(a, RN_SUB(RS_HELD)); /* is the ID r5 taken? r3 = 0 no, 1 yes, negative an error */
    rn_enter(a, 64u);
    a_stw(a, 5, 60, 1);
    a_lwz(a, 27, 4, 29); /* an entry being added will take its ID */
    a_label(a, RN_SUB(RS_HELD_LOOP));
    a_cmplwi(a, 0, 27, 0); a_beq(a, 1, RN_SUB(RS_HELD_ASK), 0, 0);
    RN_LBZ(0, 30, 27); a_cmpwi(a, 0, 0); a_beq(a, 1, RN_SUB(RS_HELD_NEXT), 0, 0);
    RN_LHA(0, 4, 27); RN_CMPW(0, 5); a_beq(a, 1, RN_SUB(RS_HELD_YES), 0, 0);
    a_label(a, RN_SUB(RS_HELD_NEXT));
    a_lwz(a, 27, 32, 27); a_b(a, 1, RN_SUB(RS_HELD_LOOP), 0, 0);
    a_label(a, RN_SUB(RS_HELD_ASK));
    rn_find(a);
    a_cmpwi(a, 3, 0); a_beq(a, 1, RN_SUB(RS_HELD_YES), 0, 0);
    a_cmpwi(a, 3, 0xFF40u); a_bne(a, 1, RN_SUB(RS_HELD_OUT), 0, 0); /* not -192: that error */
    RN_LI(3, 0); a_b(a, 1, RN_SUB(RS_HELD_OUT), 0, 0);
    a_label(a, RN_SUB(RS_HELD_YES));
    RN_LI(3, 1);
    a_label(a, RN_SUB(RS_HELD_OUT));
    rn_leave(a, 64u); a_i(a, blr);

    a_label(a, RN_SUB(RS_TEMP)); /* give r30's record a free ID; r3 = 0 or the error */
    rn_enter(a, 64u);
    a_label(a, RN_SUB(RS_CAND));
    a_lwz(a, 27, 4, 29); /* no directory entry may have it, */
    a_label(a, RN_SUB(RS_SCAN));
    a_cmplwi(a, 0, 27, 0); a_beq(a, 1, RN_SUB(RS_ASK), 0, 0);
    RN_LHA(0, 4, 27); RN_CMPW(0, 28); a_beq(a, 1, RN_SUB(RS_TAKEN), 0, 0);
    a_lwz(a, 27, 32, 27); a_b(a, 1, RN_SUB(RS_SCAN), 0, 0);
    a_label(a, RN_SUB(RS_ASK)); /* nor the container */
    RN_MR(5, 28);
    rn_find(a);
    a_cmpwi(a, 3, 0); a_beq(a, 1, RN_SUB(RS_TAKEN), 0, 0);
    a_cmpwi(a, 3, 0xFF40u); a_bne(a, 1, RN_SUB(RS_OUT_TEMP), 0, 0);
    RN_MR(5, 28); a_addi(a, 28, 28, 1);
    rn_call(a, RS_RETYPE);
    a_b(a, 1, RN_SUB(RS_OUT_TEMP), 0, 0);
    a_label(a, RN_SUB(RS_TAKEN));
    RN_LI(3, 0xFF3Eu); /* -194 if no ID is left */
    a_addi(a, 28, 28, 1); a_cmpwi(a, 28, 0x7FFFu); a_bne(a, 1, RN_SUB(RS_CAND), 0, 0);
    a_label(a, RN_SUB(RS_OUT_TEMP));
    rn_leave(a, 64u); a_i(a, blr);
}

/* RsrcDir_Update's bl AddMarkedResourcesToContainer, r3 = directory: all renamed resources get their IDs.
 * Flag while here: 1 untouched, 2 at a free ID and undecided, 3 refused, 4 at its new ID. */
static void rn_move(ch_hfsfs_asm *a)
{
    unsigned r;

    rn_enter(a, 112u);
    for (r = 25u; r < 32u; r++)
        a_stw(a, r, 64u + 4u * (r - 25u), 1);
    RN_MR(31, 3); RN_LI(28, RN_TEMP_FIRST);
    rn_each(a, 0); /* remember where each one is */
    RN_LHA(0, 36, 30); RN_STH(0, 40, 30); RN_LI(0, 1); RN_STB(0, 38, 30);
    rn_next(a, 0);
    rn_each(a, 1); /* step 1 */
    rn_call(a, RS_TEMP); rn_fail_if_nonzero(a);
    RN_LI(0, 2); RN_STB(0, 38, 30);
    rn_next(a, 1);
    a_label(a, RN_SUB(RS_REPEAT)); /* step 2 */
    RN_LI(26, 0);
    rn_each(a, 2);
    RN_LBZ(0, 38, 30); a_cmpwi(a, 0, 2); a_bne(a, 1, RN_LOOP(2, RL_NEXT), 0, 0);
    RN_LHA(5, 4, 30); rn_call(a, RS_HELD);
    a_cmpwi(a, 3, 0); RN_BLT(RN_SUB(RS_FAIL)); RN_BGT(RN_SUB(RS_BLOCK));
    a_lwz(a, 27, 4, 29); /* an earlier undecided one wants the same ID? */
    a_label(a, RN_SUB(RS_SAME));
    a_cmplw(a, 0, 27, 30); a_beq(a, 1, RN_LOOP(2, RL_NEXT), 0, 0);
    RN_LBZ(0, 38, 27); a_cmpwi(a, 0, 2); a_bne(a, 1, RN_SUB(RS_ADV), 0, 0);
    RN_LBZ(0, 29, 27); a_cmpwi(a, 0, 0); a_bne(a, 1, RN_SUB(RS_ADV), 0, 0);
    RN_LHA(0, 4, 27); RN_LHA(5, 4, 30); RN_CMPW(0, 5); a_beq(a, 1, RN_SUB(RS_BLOCK), 0, 0);
    a_label(a, RN_SUB(RS_ADV));
    a_lwz(a, 27, 32, 27); a_b(a, 1, RN_SUB(RS_SAME), 0, 0);
    a_label(a, RN_SUB(RS_BLOCK)); /* refused: back to the old ID if that is still free */
    RN_LI(0, 3); RN_STB(0, 38, 30); RN_LI(26, 1);
    RN_LHA(5, 40, 30); rn_call(a, RS_HELD);
    a_cmpwi(a, 3, 0); RN_BLT(RN_SUB(RS_FAIL)); a_bne(a, 1, RN_LOOP(2, RL_NEXT), 0, 0);
    RN_LHA(5, 40, 30); rn_call(a, RS_RETYPE); rn_fail_if_nonzero(a);
    rn_next(a, 2);
    a_cmpwi(a, 26, 0); a_bne(a, 1, RN_SUB(RS_REPEAT), 0, 0);
    rn_each(a, 3); /* step 3 */
    RN_LBZ(0, 38, 30); a_cmpwi(a, 0, 2); a_bne(a, 1, RN_LOOP(3, RL_NEXT), 0, 0);
    RN_LHA(5, 4, 30); rn_call(a, RS_RETYPE); rn_fail_if_nonzero(a);
    RN_LI(0, 4); RN_STB(0, 38, 30);
    rn_next(a, 3);
    rn_each(a, 4); /* at its new ID: the flag goes; refused: it stays */
    RN_LBZ(0, 38, 30); a_cmpwi(a, 0, 4); RN_LI(0, 0); a_beq(a, 1, RN_SUB(RS_STORE), 0, 0);
    RN_LI(0, 1);
    a_label(a, RN_SUB(RS_STORE));
    RN_STB(0, 38, 30);
    rn_next(a, 4);
    RN_MR(3, 31);
    for (r = 25u; r < 32u; r++)
        a_lwz(a, r, 64u + 4u * (r - 25u), 1);
    rn_leave(a, 112u);
    a_b(a, 0, 0, RN_ADD_MARKED, 0);

    a_label(a, RN_SUB(RS_FAIL)); /* every ID back where it was; RsrcDir_Update ends with the error */
    RN_MR(26, 3);
    rn_each(a, 5);
    RN_LHA(0, 36, 30); RN_LHA(5, 40, 30); RN_CMPW(0, 5); a_beq(a, 1, RN_LOOP(5, RL_NEXT), 0, 0);
    rn_call(a, RS_TEMP);
    rn_next(a, 5);
    rn_each(a, 6);
    RN_LHA(0, 36, 30); RN_LHA(5, 40, 30); RN_CMPW(0, 5); a_beq(a, 1, RN_SUB(RS_KEEP), 0, 0);
    rn_call(a, RS_RETYPE);
    a_label(a, RN_SUB(RS_KEEP));
    RN_LI(0, 1); RN_STB(0, 38, 30);
    rn_next(a, 6);
    RN_MR(3, 26);
    for (r = 25u; r < 32u; r++)
        a_lwz(a, r, 64u + 4u * (r - 25u), 1);
    rn_leave(a, 112u);
    a_b(a, 0, 0, RN_UPDATE_EXIT, 0);
}

static void rn_stubs(ch_hfsfs_asm *a, uint32_t entry[RN_NSTUBS])
{
    const uint32_t blr = 0x4E800020u;
    unsigned k;

    entry[RN_INIT] = a_pc(a); /* NewResourceEntry, r6 = 0 */
    a_stw(a, 6, 12, 11); a_stw(a, 6, 36, 11); a_stw(a, 6, 40, 11); a_i(a, blr);

    entry[RN_SETINFO] = a_pc(a); /* r6 entry, r5 new ID */
    RN_LBZ(0, 30, 6); a_cmpwi(a, 0, 0); a_bne(a, 1, L_RN_FIRST + 60, 0, 0); /* not in the container yet */
    RN_LBZ(0, 38, 6); a_cmpwi(a, 0, 0); a_bne(a, 1, L_RN_FIRST + 61, 0, 0);
    RN_LHA(0, 4, 6); RN_CMPW(0, 5); a_beq(a, 1, L_RN_FIRST + 60, 0, 0);
    RN_STH(0, 36, 6); RN_LI(0, 1); RN_STB(0, 38, 6);
    a_b(a, 1, L_RN_FIRST + 60, 0, 0);
    a_label(a, L_RN_FIRST + 61);
    RN_LHA(0, 36, 6); RN_CMPW(0, 5); a_bne(a, 1, L_RN_FIRST + 60, 0, 0);
    RN_LI(0, 0); RN_STB(0, 38, 6); /* back to the container's ID */
    a_label(a, L_RN_FIRST + 60);
    RN_STH(5, 4, 6); a_i(a, blr);

    entry[RN_ERR] = a_pc(a); /* RsrcFile_Update: an error of the move is the update's result */
    a_cmpwi(a, 3, 0); a_beqlr(a, 0); RN_STH(3, 56, 1); a_i(a, blr);

    entry[RN_MOVE] = a_pc(a);
    rn_move(a);
    rn_routines(a);

    for (k = 0; k < 4u; k++) { /* the lookups: r5 = the ID the container has for the entry in r6..r9 */
        entry[RN_LOOK6 + k] = a_pc(a);
        RN_LBZ(0, 38, 6u + k); a_cmpwi(a, 0, 0); RN_LHA(5, 4, 6u + k); a_beqlr(a, 0);
        RN_LHA(5, 36, 6u + k); a_i(a, blr);
    }
}

static void rn_patch(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    uint32_t at[RN_NSITES], old[RN_NSITES], new_w[RN_NSITES];
    ch_buf grown, zeros;
    ch_hfsfs_asm a;
    char sha[65];
    uint32_t code_off, stub, entry[RN_NSTUBS];
    size_t nw, k;

    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("Resources is not the known input; refusing the F-68 patch (sha256 %s)", sha);
    at[0] = RN_NEWENTRY_SIZE; old[0] = RN_SIZE_OLD;
    at[1] = RN_DISPOSE_SIZE;  old[1] = RN_SIZE_OLD;
    at[2] = RN_INIT_SITE;     old[2] = 0x90CB000Cu;
    at[3] = RN_SETINFO_SITE;  old[3] = 0xB0A60004u;
    at[4] = RN_MOVE_SITE;     old[4] = 0x480040C1u;
    at[5] = RN_ERR_SITE;      old[5] = 0x60000000u;
    for (k = 0; k < RN_NLOOK; k++) {
        at[6u + k] = rn_look_at[k];
        old[6u + k] = 0xA8A00004u | (rn_look_reg[k] << 16); /* lha r5,4(rX) */
    }
    code_off = ch_rd32(fork->p + 40 + 20);
    for (k = 0; k < RN_NSITES; k++)
        if (code_off + at[k] + 4u > fork->len || ch_rd32(fork->p + code_off + at[k]) != old[k])
            ch_die("unexpected Resources bytes; refusing the F-68 patch");
    memset(&a, 0, sizeof a);
    rn_stubs(&a, entry); /* for the length only */
    nw = a.nw;
    ch_buf_init(&zeros);
    ch_buf_zero(&zeros, 4u * (uint32_t)nw);
    ch_pef_grow_code_section(fork->p, fork->len, zeros.p, zeros.len, &grown, &stub);
    ch_buf_free(&zeros);
    memset(&a, 0, sizeof a);
    a.base = stub;
    rn_stubs(&a, entry);
    if (a_bytes(&a) != nw || code_off + stub + 4u * (uint32_t)nw > grown.len)
        ch_die("Resources stub length changed");
    for (k = 0; k < nw; k++)
        ch_wr32(grown.p + code_off + stub + 4u * (uint32_t)k, a.w[k]);
    new_w[0] = new_w[1] = RN_SIZE_NEW;
    new_w[2] = ch_ppc_branch(at[2], entry[RN_INIT], 1);
    new_w[3] = ch_ppc_branch(at[3], entry[RN_SETINFO], 1);
    new_w[4] = ch_ppc_branch(at[4], entry[RN_MOVE], 1);
    new_w[5] = ch_ppc_branch(at[5], entry[RN_ERR], 1);
    for (k = 0; k < RN_NLOOK; k++)
        new_w[6u + k] = ch_ppc_branch(rn_look_at[k], entry[RN_LOOK6 + rn_look_reg[k] - 6u], 1);
    for (k = 0; k < RN_NSITES; k++)
        ch_wr32(grown.p + code_off + at[k], new_w[k]);
    ch_buf_free(fork);
    *fork = grown;
    if (sha_out) {
        ch_sha256_hex(fork->p, fork->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("the F-68 Resources result is not the expected bytes (sha256 %s)", sha);
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_renamed_lookup(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    rn_patch(fork, sha_in_override ? sha_in_override : RN_IN_SHA256,
             sha_out_override ? sha_out_override : RN_OUT_SHA256);
}
#endif

static void apply_resources_renamed_lookup(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                           const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, RESOURCES_PATH);
    ch_hfs_file grown = *ent;
    ch_buf fork;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    rn_patch(&fork, RN_IN_SHA256, RN_OUT_SHA256);
    grow_data_fork(work, v, &grown, fork.len, ct);
    install_d_fork(work, v, &grown, "Resources", &fork, ct);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ psmotherboard_gc_bat_supervisor (Beige G3).
 * F-69. F-22's repair (prepatch_f22_2; an end-user volume gets the same words from the Power Patcher) makes
 * PSMotherboard set DBAT3 over Grand Central's registers with "ori r3,r3,7": block length 256 KB, Vs=1, Vp=1.
 * Vp=1 lets every program in user mode read and write the interrupt, DMA, sound and VIA registers there, past
 * the page tables, which give user mode no access (the ISO suite's finding on the G3: 6D000000-6D03FFFF readable
 * although CheckUserAccess refuses). This one bit is cleared, "ori r3,r3,6": the block stays for the code F-22
 * needs it for, the supervisor code that reaches Grand Central through gGrandCentralBase at interrupt level
 * (PSMotherboard's interrupt enable and disable); Vs stays 1.
 * Who else reaches the block: PSMotherboard gives each Grand Central node the "AAPL,address" gGrandCentralBase
 * plus its "reg" offset (read in updateGrandCentralNode), so the sound plug-in's codec (+0x14000) and DMA registers (+0x8800, +0x8900) lie in the
 * block; NVRAM (+0x60000) lies beyond it and does not depend on this BAT. On the Power Mac 7500, which never gets
 * the BAT, the same plug-in sets up the codec at every start although user mode has no access there, and a G3
 * start with Vp=0 did the same without an exception: the plug-in runs in supervisor mode (STRONGLY SUPPORTED; its
 * MSR was not read). No program needs the block: on the 7500 none has such a mapping. That no D11E4 driver or the
 * 68K environment ever reaches it from user mode on the G3 was not proved from their code. Live, G3, Vp=0
 * (2026-12-23): ISO-1 to ISO-6 passed with no unexpected exception, and a sound run on the plug-in of B4 batch 15
 * recorded its test sounds (all 25 marks) (documentation/failures/F-69_beige-g3-grand-central-user-access.md).
 * The input is the file as gossamer_identity leaves it (F-22's output plus the identity stub); F-22's own
 * prepatch is unchanged, so the pins of earlier images stay reproducible. A second run is refused. */
#define PSM_GCBAT_IN_SHA256 "2dcd9578de70d9c5697f7ea3e89b82b26318bd660570b926027a8745524fdd53"
#define PSM_GCBAT_OUT_SHA256 "787db759f337387985400bdb66244d707b7622e697d703f6ec7c25b21b0d7949"

static const ch_word_patch gcbat_words[] = {
    { 0x60ECu, 0x80630008u, 0x80630008u }, /* lwz r3,8(r3): gGrandCentralBase (context) */
    { 0x60F0u, 0x60630007u, 0x60630006u }, /* ori r3,r3,7 -> ori r3,r3,6: DBAT3U Vp=0 */
    { 0x60F4u, 0x7C7E83A6u, 0x7C7E83A6u }, /* mtdbatu 3,r3 (context) */
};

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_gc_bat_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    word_patch_fork(fork, "PSMotherboard", "Grand Central BAT",
                    sha_in_override ? sha_in_override : PSM_GCBAT_IN_SHA256,
                    sha_out_override ? sha_out_override : PSM_GCBAT_OUT_SHA256, gcbat_words, N_WORDS(gcbat_words));
}
#endif

static void apply_psmotherboard_gc_bat_supervisor(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                  const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    (void)in;
    (void)ct;
    apply_word_patch(work, v, files, n_files, PSMOTHERBOARD_PATH, "PSMotherboard", "Grand Central BAT",
                     PSM_GCBAT_IN_SHA256, PSM_GCBAT_OUT_SHA256, gcbat_words, N_WORDS(gcbat_words));
}

/* ------------------------------------------------------------------ placeholder_panels_install.
 * The control panels whose system services are not built yet (owner decision 2026-12-23): 23 files in "Control
 * Panels", all with the same program as data fork. What a copy shows is its resource 'CpPD' 128, made here from
 * placeholder_panels_table.h (the project's own data, the same bytes as `make placeholder-cppd`). The program is
 * read from --system-files. Both are pinned; everything is checked before the first byte is written. */
#define PLACEHOLDER_PEF "PlaceholderPanels.pef"
#define PLACEHOLDER_PEF_SHA256 "42a3310836c7732d4d2f193d82d5e4dd8434826d592124f7af851abfd9eb7e74"
/* the 23 descriptions one after the other, in the table's order */
#define PLACEHOLDER_CPPD_SHA256 "b5696e4c04b73981ed0f6e3d14d6d55d9e5501def77f178575eb9e6094785949"
#define PLACEHOLDER_SIZE_KB 384u
#define PLACEHOLDER_CPPD_ROOM 8192u

/* The cfrg member name: the file name without its bytes outside ASCII ("QuickTime Settings" has no trademark
 * sign there). CFM starts an application by the member's usage and data-fork locator, not by this name, and
 * the project's cfrg names are ASCII. */
static void placeholder_member_name(const char *name, char out[32])
{
    size_t n = 0;

    for (; *name && n < 31; name++)
        if ((unsigned char)*name < 0x80)
            out[n++] = *name;
    out[n] = 0;
}

static void apply_placeholder_panels_install(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                             const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    static uint8_t cppd[PLACEHOLDER_CPPD_ROOM];
    ch_buf pef, all, rsrc[kPlaceholderPanelCount];
    uint32_t system, folder, cr_dat, md_dat, block, free_blocks, need = 0;
    size_t rec;
    char sha[65];
    int i;

    (void)files;
    (void)n_files;
    read_own_pef(in, PLACEHOLDER_PEF, PLACEHOLDER_PEF_SHA256, &pef);
    ch_buf_init(&all);
    for (i = 0; i < kPlaceholderPanelCount; i++) {
        const PpPanel *p = &kPlaceholderPanels[i];
        PpPanel back;
        PpItem items[kPpMaxItems];
        ch_resource res = { { 'C', 'p', 'P', 'D' }, 128, NULL, 0 };
        char member[32];
        uint32_t len = pp_serialize(p, cppd, sizeof cppd);

        if (!len || !pp_parse(cppd, len, &back, items, kPpMaxItems))
            ch_die("%s: not a valid panel description", p->name);
        ch_buf_put(&all, cppd, len);
        res.data = cppd;
        res.len = len;
        placeholder_member_name(p->name, member);
        ch_cfmapp_rsrc_with(member, 0, PLACEHOLDER_SIZE_KB, 0x58E0u, &res, 1, &rsrc[i]);
    }
    ch_sha256_hex(all.p, all.len, sha);
    ch_buf_free(&all);
    if (strcmp(sha, PLACEHOLDER_CPPD_SHA256) != 0)
        ch_die("the placeholder panel descriptions do not match their pinned hash (%.16s...)",
               PLACEHOLDER_CPPD_SHA256);

    system = ch_hcopy_child_folder(ct, 2, "Mac OS Folder");
    if (system == 0)
        ch_die("the disk has no \"Mac OS Folder\"");
    folder = ch_hcopy_child_folder(ct, system, "Control Panels");
    for (i = 0; folder != 0 && i < kPlaceholderPanelCount; i++)
        if (ch_hcopy_has_child(ct, folder, kPlaceholderPanels[i].name))
            ch_die("\"%s\" is already on the disk; refusing to install the placeholder panels",
                   kPlaceholderPanels[i].name);

    /* room: the forks in whole allocation blocks, and a free catalog node for every record */
    block = ch_rd32(work->p + v->hfs_base + 1024 + 20);
    free_blocks = ch_rd16(work->p + v->hfs_base + 1024 + 34);
    if (block == 0)
        ch_die("bad volume allocation block size");
    for (i = 0; i < kPlaceholderPanelCount; i++)
        need += (uint32_t)((pef.len + block - 1) / block + (rsrc[i].len + block - 1) / block);
    if (need > free_blocks || ct->len < 512 || ch_rd32(ct->p + 40) < (uint32_t)kPlaceholderPanelCount + ch_rd16(ct->p + 14))
        ch_die("the disk has no room for the placeholder panels (%u allocation blocks)", (unsigned)need);

    rec = ch_hcopy_folder_record(ct, system);
    cr_dat = ch_rd32(ct->p + rec + 10);
    md_dat = ch_rd32(ct->p + rec + 14);
    if (folder == 0)
        folder = ch_hcopy_add_folder(work, v, system, "Control Panels", cr_dat, md_dat);
    for (i = 0; i < kPlaceholderPanelCount; i++) {
        const PpPanel *p = &kPlaceholderPanels[i];
        const char creator[5] = { (char)(p->creator >> 24), (char)(p->creator >> 16), (char)(p->creator >> 8),
                                  (char)p->creator, 0 };

        add_program_file(work, v, folder, p->name, "APPL", creator, &pef, &rsrc[i], cr_dat, md_dat);
        ch_buf_free(&rsrc[i]);
    }
    ch_buf_free(&pef);
}

/* ------------------------------------------------------------------ small_panels_install.
 * Eleven control panels that work, in whole or in part (owner approval 2026-12-23; "Appearance" and "Map"
 * 2026-12-24), each its own program in "Control Panels" beside the 23 placeholders, none of which has one of
 * these names. What "Control Panels Startup" sets
 * again for them is in that program, which sounds_monitors_install has already put in "Extensions". */
#define SMALL_PANEL_COUNT 11

static const ch_own_program small_panel_programs[SMALL_PANEL_COUNT] = {
    { "Control Panels", "Extensions Manager", "APPL", "ExtensionsManager.pef",
      "b16f4b3ef0644f8171951a51bdac9d7c2fee746e53ffef3259433316f33255c0", 384, 0x58E0u, "CpXM" },
    { "Control Panels", "Mouse", "APPL", "MousePanel.pef",
      "5429012b610528fa95145394431f416a5f9648e53cef1e2ff92769c3fd6871e8", 384, 0x58E0u, "CpMs" },
    { "Control Panels", "General Controls", "APPL", "GeneralControls.pef",
      "4e7a7888be75d2b6c1ee96b56762c7262d80d7c289a1bb70306315fa224d4dea", 384, 0x58E0u, "CpGC" },
    { "Control Panels", "Launcher", "APPL", "LauncherPanel.pef",
      "963a2920b0ceb271b9c2b9052ca8d9cbce3996f95f0fdd04793df7790fcbe9c5", 384, 0x58E0u, "CpLn" },
    { "Control Panels", "ColorSync", "APPL", "ColorSyncPanel.pef",
      "706a49a3c849894ec5ee91210aec5aab082575e9d7fa30b18b884a3984a5b3d7", 384, 0x58E0u, "CpCy" },
    { "Control Panels", "Date & Time", "APPL", "DateTimePanel.pef",
      "a7b462a17f4ba82bf90b5f7211d684bc229cdfcb1ef1e29ebcb502d0db825a06", 384, 0x58E0u, "CpDT" },
    { "Control Panels", "Keyboard", "APPL", "KeyboardPanel.pef",
      "a7a30c0c44615e9fd0d6c3c364d54b9c80b2915cedb1475efa0e2f832e59a544", 384, 0x58E0u, "CpKb" },
    { "Control Panels", "Memory", "APPL", "MemoryPanel.pef",
      "e87b54aa87328db8cb488a6d184c32810d6c74f85fe7ec97db15c52e967e551c", 384, 0x58E0u, "CpMm" },
    { "Control Panels", "File Synchronization", "APPL", "FileSyncPanel.pef",
      "b8ed586279d526c6f85caa08eeae89be1f1a3d183239dd3d114c497f88bde317", 384, 0x58E0u, "CpSy" },
    { "Control Panels", "Appearance", "APPL", "AppearancePanel.pef",
      "c2d5e0b58d6a7f6e3ef8c9eb8889fb2cfa3fffed4130cc712ede7bd8a35eb0b5", 384, 0x58E0u, "CpAp" },
    { "Control Panels", "Map", "APPL", "MapPanel.pef",
      "85bea7cdce3289e48f3f4392ad7ed94a33449a4a92d2ca1bef3e8c0e3af2ce15", 384, 0x58E0u, "CpMp" },
};

static void apply_small_panels_install(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                       const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    uint32_t system, folder, block, free_blocks, need = 0;
    int i;

    (void)files;
    (void)n_files;
    system = ch_hcopy_child_folder(ct, 2, "Mac OS Folder");
    folder = system != 0 ? ch_hcopy_child_folder(ct, system, "Control Panels") : 0;
    for (i = 0; folder != 0 && i < SMALL_PANEL_COUNT; i++) /* all names checked before the first write */
        if (ch_hcopy_has_child(ct, folder, small_panel_programs[i].name))
            ch_die("\"%s\" is already on the disk; refusing to install the control panels",
                   small_panel_programs[i].name);

    /* room: the forks in whole allocation blocks, and a free catalog node for every record */
    block = ch_rd32(work->p + v->hfs_base + 1024 + 20);
    free_blocks = ch_rd16(work->p + v->hfs_base + 1024 + 34);
    if (block == 0)
        ch_die("bad volume allocation block size");
    for (i = 0; i < SMALL_PANEL_COUNT; i++) {
        const ch_own_program *prog = &small_panel_programs[i];
        ch_buf pef, rsrc;

        read_own_pef(in, prog->pef, prog->pef_sha, &pef); /* every program is checked here too */
        ch_cfmapp_rsrc(prog->name, 0, prog->size_kb, prog->size_flags, &rsrc);
        need += (uint32_t)((pef.len + block - 1) / block + (rsrc.len + block - 1) / block);
        ch_buf_free(&pef);
        ch_buf_free(&rsrc);
    }
    if (need > free_blocks || ct->len < 512 || ch_rd32(ct->p + 40) < (uint32_t)SMALL_PANEL_COUNT + ch_rd16(ct->p + 14))
        ch_die("the disk has no room for the control panels (%u allocation blocks)", (unsigned)need);
    install_own_programs(work, v, in, ct, small_panel_programs, SMALL_PANEL_COUNT);
}

/* ------------------------------------------------------------- apple_menu_control_panels_alias (B4, the panels).
 * The Apple menu gets a "Control Panels" entry: an alias to the Control Panels folder in Apple Menu Items, a
 * file of type 'drop', creator 'MACS', with one 'alis' resource (record version 2), laid out as the alias the
 * Copland Finder made for that folder. Names, IDs and dates come from the image being patched. An item of that
 * name already in Apple Menu Items stays as it is. */

#define AM_ALIAS_NAME "Control Panels"
#define AM_FINDER_FLAGS 0x8100u /* isAlias, hasBeenInited */
#define AM_RECORD_MAX 320

static size_t am_tag(uint8_t *p, uint16_t tag, const void *data, size_t len)
{
    ch_wr16(p, tag);
    ch_wr16(p + 2, (uint16_t)len);
    if (len != 0)
        memcpy(p + 4, data, len);
    return 4 + len + (len & 1);
}

/* The alias record for the folder target_id (named AM_ALIAS_NAME, created target_date) in the folder parent_id,
 * named parent, of the volume whose name and creation date the MDB m holds. Returns the record's length; rec
 * holds AM_RECORD_MAX zero bytes. */
static size_t am_alias_record(uint8_t *rec, const uint8_t *m, const char *parent, uint32_t parent_id,
                              uint32_t target_id, uint32_t target_date)
{
    uint8_t id[4];
    char path[96];
    size_t vlen = m[36], flen = strlen(AM_ALIAS_NAME), plen = strlen(parent), n, len;

    if (vlen == 0 || vlen > 27 || plen > 31)
        ch_die("the disk has no usable volume name");
    ch_wr16(rec + 6, 2); /* version */
    ch_wr16(rec + 8, 1); /* the target is a folder */
    memcpy(rec + 10, m + 36, 1 + vlen);
    memcpy(rec + 38, m + 2, 4); /* drCrDate */
    ch_wr16(rec + 42, 0x4244);  /* HFS */
    ch_wr32(rec + 46, parent_id);
    rec[50] = (uint8_t)flen;
    memcpy(rec + 51, AM_ALIAS_NAME, flen);
    ch_wr32(rec + 114, target_id);
    ch_wr32(rec + 118, target_date);
    ch_wr16(rec + 130, 1); /* nlvlFrom */
    ch_wr16(rec + 132, 1); /* nlvlTo */
    len = 150;
    len += am_tag(rec + len, 0, parent, plen);
    ch_wr32(id, parent_id);
    len += am_tag(rec + len, 1, id, sizeof id);
    memcpy(path, m + 37, vlen);
    n = vlen + (size_t)snprintf(path + vlen, sizeof path - vlen, ":%s:%s", parent, AM_ALIAS_NAME);
    len += am_tag(rec + len, 2, path, n);
    len += am_tag(rec + len, 0xFFFFu, NULL, 0);
    ch_wr16(rec + 4, (uint16_t)len);
    return len;
}

static void apply_apple_menu_control_panels_alias(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                  const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    uint32_t system, panels, menu, block, free_blocks, md_dat;
    uint8_t record[AM_RECORD_MAX];
    ch_resource res;
    ch_buf rsrc;
    ch_hcopy_file f;
    size_t rec;

    (void)in;
    (void)files;
    (void)n_files;
    system = ch_hcopy_child_folder(ct, 2, "Mac OS Folder");
    menu = system != 0 ? ch_hcopy_child_folder(ct, system, "Apple Menu Items") : 0;
    if (menu == 0)
        ch_die("the disk has no \"Apple Menu Items\" folder");
    if (ch_hcopy_has_child(ct, menu, AM_ALIAS_NAME))
        return;
    panels = ch_hcopy_child_folder(ct, system, "Control Panels");
    if (panels == 0)
        ch_die("the disk has no \"Control Panels\" folder");

    memset(record, 0, sizeof record);
    rec = ch_hcopy_folder_record(ct, panels);
    memcpy(res.type, "alis", 4);
    res.id = 0;
    res.data = record;
    res.len = am_alias_record(record, work->p + v->hfs_base + 1024, "Mac OS Folder", system, panels,
                              ch_rd32(ct->p + rec + 10));
    ch_buf_init(&rsrc);
    ch_rsrc_build(&res, 1, &rsrc);

    block = ch_rd32(work->p + v->hfs_base + 1024 + 20);
    free_blocks = ch_rd16(work->p + v->hfs_base + 1024 + 34);
    if (block == 0)
        ch_die("bad volume allocation block size");
    if ((rsrc.len + block - 1) / block > free_blocks || ct->len < 512 || ch_rd32(ct->p + 40) < 1u + ch_rd16(ct->p + 14))
        ch_die("the disk has no room for the \"Control Panels\" alias");

    rec = ch_hcopy_folder_record(ct, system);
    md_dat = ch_rd32(ct->p + rec + 14);
    memset(&f, 0, sizeof f);
    f.folder_id = menu;
    f.name = AM_ALIAS_NAME;
    f.type = (const uint8_t *)"drop";
    f.creator = (const uint8_t *)"MACS";
    f.data = record; /* data_len 0: an alias has no data fork */
    f.rsrc = rsrc.p;
    f.rsrc_len = rsrc.len;
    f.cr_dat = md_dat;
    f.md_dat = md_dat;
    f.finder_flags = AM_FINDER_FLAGS;
    f.label = AM_ALIAS_NAME;
    ch_hcopy_add_file(work, v, &f);
    ch_buf_free(&rsrc);
}

/* ------------------------------------------------------------------ hfsfs_gone_disk_unmount (B4 2.10).
 * A mounted volume whose disk has been taken away can be put away only while nothing is unwritten: VolumeUnmount
 * flushes first and gives up on the error for ever. DEVIATION from D11E4: VolumeUnmount asks the store for its
 * information (code+0xD920); the disk server answers 0x6CF10002 there for a store that is gone, and only then.
 * For such a volume, and only while VolumeUnmount runs for it, HFSWriteBlockSGProc returns 0 without writing, so
 * that the flushes succeed, the cache empties itself by its own code and the volume goes. What was not written is
 * lost with the disk. The volume is kept in one of four new data words; every exit of VolumeUnmount (code+0xDD24)
 * frees its word. The store is written nowhere else in this file system but in that routine, WriteMDBRaw (mounting
 * only) and the asynchronous routine, which the unmount's flushes do not use. It applies before or after
 * hfsfs_busy_unmount_mark (F-54), whose branch at the write routine's entry it keeps. */
#define HFSGD_IN_SHA256 "af786f5470512f48afb19b81567dd6ec3a8c4e41571e7612dd9e2ba6888ff6dc"
#define HFSGD_IN_MARKED_SHA256 "104437786d44c99986e89fb6867e344f27f2493d6271b1ae86e9e05bcaedf534" /* after F-54 */
#define HFSGD_OUT_SHA256 "667b4cd403ae9a9fa4bd9dc2f4ef2a8d02076d6fca916a62e83dd3ff7c26b175"
#define HFSGD_OUT_MARKED_SHA256 "25a51d760eaa19c875266bdf80ba569103ef1928f6d5808964c3d76e107c4951"
#define HFSGD_ASK_SITE 0xD920u    /* lwz r4,68(r1): the volume is at 68(r1), its connection at 72(r1) */
#define HFSGD_EXIT_SITE 0xDD24u   /* addi r1,r1,96: the one way out of VolumeUnmount */
#define HFSGD_WRITE_PROC 0x1C48Cu /* HFSWriteBlockSGProc */
#define HFSGD_GET_INFO 0x221E4u   /* glue BSStoreConnGetInfo */
#define HFSGD_TOC 0x270u
#define HFSGD_SLOTS 4u
#define HFSGD_WORDS 47u

/* The three routines at code offset `base`; `slots` = the data words relative to r2; `first` = the word now at the
 * write routine's entry. */
static void hfsgd_code(uint32_t base, uint32_t slots, uint32_t first, uint32_t w[HFSGD_WORDS], uint32_t entry[3])
{
    static const uint32_t ask[22] = {
        0x9421FDA0u,  /* stwu r1,-0x260(r1) */
        0x806102A8u,  /* lwz r3,72+0x260(r1): the store connection */
        0x38810040u,  /* addi r4,r1,0x40: room for the 0x208 bytes of the answer */
        0u,           /* bl BSStoreConnGetInfo */
        0x80410014u,  /* lwz r2,20(r1) */
        0x3D83930Fu,  /* addis r12,r3,-0x6CF1 */
        0x280C0002u,  /* cmplwi r12,2: 0x6CF10002 */
        0x40820030u,  /* bne out */
        0x80A102A4u,  /* lwz r5,68+0x260(r1): the volume */
        0x39620000u,  /* addi r11,r2,slots */
        0x38000004u,  /* li r0,4 */
        0x7C0903A6u,  /* mtctr r0 */
        0x818B0000u,  /* loop: lwz r12,0(r11) */
        0x2C0C0000u,  /* cmpwi r12,0 */
        0x41820010u,  /* beq free */
        0x396B0004u,  /* addi r11,r11,4 */
        0x4200FFF0u,  /* bdnz loop */
        0x48000008u,  /* b out: no word free, the volume stays as D11E4 leaves it */
        0x90AB0000u,  /* free: stw r5,0(r11) */
        0x38210260u,  /* out: addi r1,r1,0x260 */
        0x80810044u,  /* lwz r4,68(r1), the replaced word */
        0u            /* b back */
    };
    static const uint32_t leave[13] = {
        0x80810044u,  /* lwz r4,68(r1): the volume */
        0x39620000u,  /* addi r11,r2,slots */
        0x38000004u, 0x7C0903A6u,
        0x818B0000u,  /* loop: lwz r12,0(r11) */
        0x7C0C2040u,  /* cmplw r12,r4 */
        0x4082000Cu,  /* bne next */
        0x38000000u, 0x900B0000u,  /* li r0,0; stw r0,0(r11) */
        0x396B0004u,  /* next: addi r11,r11,4 */
        0x4200FFE8u,  /* bdnz loop */
        0x38210060u,  /* addi r1,r1,96, the replaced word; r3 is still the result */
        0u            /* b back */
    };
    static const uint32_t guard[12] = {
        0x39620000u,  /* addi r11,r2,slots */
        0x39800004u, 0x7D8903A6u,  /* li r12,4; mtctr r12 */
        0x818B0000u,  /* loop: lwz r12,0(r11) */
        0x7C0C1840u,  /* cmplw r12,r3 */
        0x41820014u,  /* beq gone */
        0x396B0004u, 0x4200FFF0u,
        0x7C0802A6u,  /* mflr r0, the replaced word (or the branch that was there) */
        0u,           /* b on */
        0x38600000u,  /* gone: li r3,0 */
        0x4E800020u   /* blr */
    };

    entry[0] = base;
    entry[1] = base + 4u * 22u;
    entry[2] = entry[1] + 4u * 13u;
    memcpy(w, ask, sizeof ask);
    memcpy(w + 22, leave, sizeof leave);
    memcpy(w + 35, guard, sizeof guard);
    w[3] = ch_ppc_branch(base + 12u, HFSGD_GET_INFO, 1);
    w[9] |= slots;
    w[21] = ch_ppc_branch(base + 84u, HFSGD_ASK_SITE + 4u, 0);
    w[23] |= slots;
    w[34] = ch_ppc_branch(entry[1] + 48u, HFSGD_EXIT_SITE + 4u, 0);
    w[35] |= slots;
    if (first == 0x7C0802A6u) {
        w[44] = ch_ppc_branch(entry[2] + 36u, HFSGD_WRITE_PROC + 4u, 0);
    } else {
        uint32_t d = first & 0x03FFFFFCu;
        if ((d & 0x02000000u) != 0)
            d |= 0xFC000000u;
        w[43] = ch_ppc_branch(entry[2] + 32u, HFSGD_WRITE_PROC + d, 0);
        w[44] = 0x60000000u; /* not reached */
    }
}

static void hfsgd_patch(ch_buf *fork, const char *sha_in, const char *sha_out, int marked)
{
    static const uint32_t site[3] = { HFSGD_ASK_SITE, HFSGD_EXIT_SITE, HFSGD_WRITE_PROC };
    ch_buf grown, data, zeros;
    uint32_t w[HFSGD_WORDS], entry[3], code_off, stub, slot, first, k;
    char sha[65];

    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("HFSFileSystem is not the known input; refusing the gone-disk unmount (sha256 %s)", sha);
    code_off = ch_rd32(fork->p + 40 + 20);
    for (k = 0; k < 3u; k++)
        if ((size_t)code_off + site[k] + 4u > fork->len)
            ch_die("unexpected HFSFileSystem bytes; refusing the gone-disk unmount");
    first = ch_rd32(fork->p + code_off + HFSGD_WRITE_PROC);
    if (ch_rd32(fork->p + code_off + HFSGD_ASK_SITE) != 0x80810044u ||
        ch_rd32(fork->p + code_off + HFSGD_EXIT_SITE) != 0x38210060u ||
        (marked ? (first & 0xFC000003u) != 0x48000000u : first != 0x7C0802A6u))
        ch_die("unexpected HFSFileSystem bytes; refusing the gone-disk unmount");
    ch_buf_init(&zeros);
    ch_buf_zero(&zeros, 4u * HFSGD_WORDS);
    ch_pef_grow_code_section(fork->p, fork->len, zeros.p, zeros.len, &grown, &stub);
    ch_buf_free(&zeros);
    pef_grow_data_zero_fill(grown.p, grown.len, 4u * HFSGD_SLOTS, &data, &slot);
    ch_buf_free(&grown);
    if (slot < HFSGD_TOC || slot - HFSGD_TOC >= 0x8000u - 4u * HFSGD_SLOTS)
        ch_die("HFSFileSystem data words are out of the TOC's reach");
    hfsgd_code(stub, slot - HFSGD_TOC, first, w, entry);
    code_off = ch_rd32(data.p + 40 + 20);
    if ((size_t)code_off + stub + 4u * HFSGD_WORDS > data.len)
        ch_die("HFSFileSystem code runs past the end of the grown file");
    for (k = 0; k < HFSGD_WORDS; k++)
        ch_wr32(data.p + code_off + stub + 4u * k, w[k]);
    for (k = 0; k < 3u; k++)
        ch_wr32(data.p + code_off + site[k], ch_ppc_branch(site[k], entry[k], 0));
    ch_buf_free(fork);
    *fork = data;
    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_out) != 0)
        ch_die("HFSFileSystem after the gone-disk unmount is not the expected bytes (sha256 %s)", sha);
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_hfs_gone_disk(ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                   int marked)
{
    hfsgd_patch(fork, sha_in_override ? sha_in_override : (marked ? HFSGD_IN_MARKED_SHA256 : HFSGD_IN_SHA256),
                sha_out_override ? sha_out_override : (marked ? HFSGD_OUT_MARKED_SHA256 : HFSGD_OUT_SHA256), marked);
}
#endif

static void apply_hfsfs_gone_disk_unmount(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                          const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, HFSFS_PATH);
    ch_buf fork;
    char sha[65];
    int marked;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    ch_sha256_hex(fork.p, fork.len, sha);
    marked = strcmp(sha, HFSGD_IN_MARKED_SHA256) == 0;
    hfsgd_patch(&fork, marked ? HFSGD_IN_MARKED_SHA256 : HFSGD_IN_SHA256,
                marked ? HFSGD_OUT_MARKED_SHA256 : HFSGD_OUT_SHA256, marked);
    install_d_fork(work, v, ent, "HFSFileSystem", &fork, ct);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ fscommon_failed_read_releases (B4 2.10).
 * A block the cache could not read stays held for ever in D11E4: GetBlkAndDoIO releases it only for eofErr
 * (code+0xCDA8), SatisfyRead (mapped files) not at all (code+0xC944). The fork's cache block can then never be
 * deleted: the close answers 0xF5000401 after it has given up its path, every later close 0xF5000402, and the
 * volume stays "in use" - seen with a disk that was taken away. DEVIATION from D11E4: after any failed read the
 * block is released as D11E4 releases it for eofErr (DoBlockRelease, flags 4: not valid, thrown away) and the
 * same error is returned. DoBlockRelease comes back with the buffer's lock HELD (it gives it up and takes it
 * again); the routine's own way out gives it up, as after D11E4's own calls, so the "locked" byte at 68(r1) stays
 * as it is. A first form cleared it: the lock was never given up and the next user of that buffer header waited
 * for ever, with the whole cooperative process (seen: a disk pulled right after it was mounted). Nothing changes
 * while reads succeed; no write is touched. */
#define FSRR_IN_SHA256 EOFGROW_OUT_SHA256
#define FSRR_OUT_SHA256 "1c295c0ff107d76d4adc517ba67035d4aa6974966ace49cd3a50cdfddd86116f"
#define FSRR_GETBLK_SITE 0xCDCCu   /* b 0xCE1C: GetBlkAndDoIO's way out after an error */
#define FSRR_SATISFY_SITE 0xC944u  /* b 0xC9E0: SatisfyRead's way out after an error that is not eofErr */
#define FSRR_RELEASE 0xF27Cu       /* DoBlockRelease */
#define FSRR_WORDS 15u

static void fsrr_patch(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    static const uint32_t getblk[10] = {
        0x80810068u,  /* lwz r4,104(r1): the read's error */
        0x38A0FFD8u, 0x3CA5F501u,  /* r5 = eofErr */
        0x7C042800u,  /* cmpw r4,r5 */
        0x41820014u,  /* beq out: D11E4 has released it already */
        0x806100C8u,  /* lwz r3,200(r1) */
        0x8081006Cu,  /* lwz r4,108(r1): the buffer */
        0x38A00004u,  /* li r5,4 */
        0u,           /* bl DoBlockRelease */
        0u            /* out: b 0xCE1C, which gives up the buffer's lock */
    };
    static const uint32_t satisfy[5] = {
        0x80610084u,  /* lwz r3,132(r1) */
        0x80810088u,  /* lwz r4,136(r1): the buffer */
        0x38A00004u,  /* li r5,4 */
        0u,           /* bl DoBlockRelease */
        0u            /* b 0xC9E0, which gives up the buffer's lock */
    };
    ch_buf grown, zeros;
    uint32_t w[FSRR_WORDS], code_off, stub, k;
    char sha[65];

    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("FSCommon is not the known input; refusing the failed-read release (sha256 %s)", sha);
    code_off = ch_rd32(fork->p + 40 + 20);
    if ((size_t)code_off + FSRR_GETBLK_SITE + 4u > fork->len ||
        ch_rd32(fork->p + code_off + FSRR_GETBLK_SITE) != 0x48000050u ||
        ch_rd32(fork->p + code_off + FSRR_SATISFY_SITE) != 0x4800009Cu)
        ch_die("unexpected FSCommon bytes; refusing the failed-read release");
    ch_buf_init(&zeros);
    ch_buf_zero(&zeros, 4u * FSRR_WORDS);
    ch_pef_grow_code_section(fork->p, fork->len, zeros.p, zeros.len, &grown, &stub);
    ch_buf_free(&zeros);
    memcpy(w, getblk, sizeof getblk);
    memcpy(w + 10, satisfy, sizeof satisfy);
    w[8] = ch_ppc_branch(stub + 32u, FSRR_RELEASE, 1);
    w[9] = ch_ppc_branch(stub + 36u, 0xCE1Cu, 0);
    w[13] = ch_ppc_branch(stub + 52u, FSRR_RELEASE, 1);
    w[14] = ch_ppc_branch(stub + 56u, 0xC9E0u, 0);
    code_off = ch_rd32(grown.p + 40 + 20);
    if ((size_t)code_off + stub + 4u * FSRR_WORDS > grown.len)
        ch_die("FSCommon code runs past the end of the grown file");
    for (k = 0; k < FSRR_WORDS; k++)
        ch_wr32(grown.p + code_off + stub + 4u * k, w[k]);
    ch_wr32(grown.p + code_off + FSRR_GETBLK_SITE, ch_ppc_branch(FSRR_GETBLK_SITE, stub, 0));
    ch_wr32(grown.p + code_off + FSRR_SATISFY_SITE, ch_ppc_branch(FSRR_SATISFY_SITE, stub + 40u, 0));
    ch_buf_free(fork);
    *fork = grown;
    if (sha_out) {
        ch_sha256_hex(fork->p, fork->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("FSCommon after the failed-read release is not the expected bytes (sha256 %s)", sha);
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_fs_read_release(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    fsrr_patch(fork, sha_in_override ? sha_in_override : FSRR_IN_SHA256,
               sha_out_override ? sha_out_override : FSRR_OUT_SHA256);
}
#endif

static void apply_fscommon_failed_read_releases(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, FSCOMMON_PATH);
    ch_buf fork;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    fsrr_patch(&fork, FSRR_IN_SHA256, FSRR_OUT_SHA256);
    install_d_fork(work, v, ent, "FSCommon", &fork, ct);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ hfsfs_gone_disk_close (B4 2.10).
 * StreamClose and MappedFileCloseCommon flush the file first and give up on an error, so a changed file of a disk
 * that is gone can never be closed. DEVIATION from D11E4: when that flush fails AND the store answers 0x6CF10002
 * to BSStoreConnGetInfo (it is gone; a disk that is there never answers that), the volume is noted in one of the
 * four words of hfsfs_gone_disk_unmount - so its writes are answered 0 without writing - the flush is run again,
 * the word is freed, and the close goes on. At the way out the close returns the FIRST error. Otherwise, and for
 * every disk that is there, the flush's result is what D11E4 returns. Runs after hfsfs_gone_disk_unmount. */
#define HFSGC_IN_SHA256 HFSGD_OUT_SHA256
#define HFSGC_IN_MARKED_SHA256 HFSGD_OUT_MARKED_SHA256
#define HFSGC_OUT_SHA256 "a8b131f8d44c7a0fd953452f975b7e26f609753cb4ef4462e9be47a6f0f49bd9"
#define HFSGC_OUT_MARKED_SHA256 "0d4af9fa62d7849adffc572849453276a1b99a3f5fdc76f271649aabd4aebdcc"
#define HFSGC_STREAM_FLUSH 0x8598u  /* bl FlushPath in StreamClose */
#define HFSGC_STREAM_EXIT 0x88F8u   /* addi r1,r1,96; the path is at 64(r1) */
#define HFSGC_MAPPED_FLUSH 0xFA8u   /* bl FlushPath in MappedFileCloseCommon */
#define HFSGC_MAPPED_EXIT 0x1314u   /* addi r1,r1,80; the path is at 104(r1) */
#define HFSGC_FLUSH_PATH 0x1D5C8u
#define HFSGC_PENDING 4u            /* {path, first error} */
#define HFSGC_WORDS 90u

static void hfsgc_code(uint32_t base, uint32_t slots, uint32_t pend, uint32_t w[HFSGC_WORDS])
{
    static const uint32_t flush[60] = {
        0x7C0802A6u, 0x90010008u, 0x9421FD80u,  /* mflr r0; stw r0,8(r1); stwu r1,-0x280(r1) */
        0x90610250u,  /* stw r3,0x250(r1): the path */
        0u,           /* 4: bl FlushPath */
        0x2C030000u,  /* cmpwi r3,0 */
        0x418200C8u,  /* 6: beq out */
        0x90610254u,  /* stw r3,0x254(r1): the first error */
        0x80810250u, 0x80A40040u,  /* lwz r4,path; lwz r5,64(r4): the volume */
        0x80650074u,  /* lwz r3,116(r5): its store connection */
        0x38810040u,  /* addi r4,r1,0x40: room for the 0x208 bytes of the answer */
        0u,           /* 12: bl BSStoreConnGetInfo */
        0x80410014u,
        0x3D83930Fu, 0x280C0002u,  /* 0x6CF10002: gone */
        0x4082009Cu,  /* 16: bne fail */
        0x39620000u,  /* addi r11,r2,slots */
        0x38000004u, 0x7C0903A6u,
        0x818B0000u, 0x2C0C0000u,  /* 20: a free word */
        0x41820010u,  /* 22: beq 26 */
        0x396B0004u, 0x4200FFF0u,
        0x48000078u,  /* 25: b fail */
        0x91610258u,  /* stw r11,0x258(r1) */
        0x39620000u,  /* addi r11,r2,pend */
        0x38000004u, 0x7C0903A6u,
        0x818B0000u, 0x2C0C0000u,  /* 30: a free pair */
        0x41820010u,  /* 32: beq 36 */
        0x396B0008u, 0x4200FFF0u,
        0x48000050u,  /* 35: b fail */
        0x9161025Cu,  /* stw r11,0x25c(r1) */
        0x80810250u, 0x80A40040u,
        0x81610258u, 0x90AB0000u,  /* note the volume */
        0x80610250u,
        0u,           /* 42: bl FlushPath */
        0x81610258u, 0x38000000u, 0x900B0000u,  /* free the word */
        0x2C030000u,
        0x40820020u,  /* 47: bne fail */
        0x8161025Cu, 0x80810250u, 0x908B0000u,  /* keep {path, first error} */
        0x80810254u, 0x908B0004u,
        0x38600000u,  /* li r3,0: the close goes on */
        0x48000008u,  /* 54: b out */
        0x80610254u,  /* 55 fail: the first error, as D11E4 */
        0x38210280u, 0x80010008u, 0x7C0803A6u, 0x4E800020u  /* 56 out */
    };
    static const uint32_t leave[15] = {
        0x80810000u,  /* lwz r4,<path>(r1) */
        0x39620000u,  /* addi r11,r2,pend */
        0x38000004u, 0x7C0903A6u,
        0x818B0000u, 0x7C0C2040u,  /* 4: lwz r12,0(r11); cmplw r12,r4 */
        0x40820014u,  /* 6: bne 11 */
        0x806B0004u,  /* lwz r3,4(r11): the first error */
        0x38000000u, 0x900B0000u,
        0x4800000Cu,  /* 10: b 13 */
        0x396B0008u, 0x4200FFE0u,  /* 11: next */
        0x38210000u,  /* 13: addi r1,r1,<frame> */
        0u            /* b back */
    };
    uint32_t k;

    memcpy(w, flush, sizeof flush);
    w[4] = ch_ppc_branch(base + 16u, HFSGC_FLUSH_PATH, 1);
    w[12] = ch_ppc_branch(base + 48u, HFSGD_GET_INFO, 1);
    w[17] |= slots;
    w[27] |= pend;
    w[42] = ch_ppc_branch(base + 168u, HFSGC_FLUSH_PATH, 1);
    for (k = 0; k < 2u; k++) {
        uint32_t *x = w + 60u + 15u * k;
        memcpy(x, leave, sizeof leave);
        x[0] |= k ? 104u : 64u;
        x[1] |= pend;
        x[13] |= k ? 80u : 96u;
        x[14] = ch_ppc_branch(base + 4u * (60u + 15u * k + 14u),
                              (k ? HFSGC_MAPPED_EXIT : HFSGC_STREAM_EXIT) + 4u, 0);
    }
}

static void hfsgc_patch(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    ch_buf grown, data, zeros;
    uint32_t w[HFSGC_WORDS], code_off, stub, slot, ask, slots, d;
    static const uint32_t site[4] = { HFSGC_STREAM_FLUSH, HFSGC_MAPPED_FLUSH, HFSGC_STREAM_EXIT, HFSGC_MAPPED_EXIT };
    uint32_t k;
    char sha[65];

    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("HFSFileSystem is not the known input; refusing the gone-disk close (sha256 %s)", sha);
    code_off = ch_rd32(fork->p + 40 + 20);
    if ((size_t)code_off + HFSGD_EXIT_SITE + 4u > fork->len ||
        ch_rd32(fork->p + code_off + HFSGC_STREAM_FLUSH) != ch_ppc_branch(HFSGC_STREAM_FLUSH, HFSGC_FLUSH_PATH, 1) ||
        ch_rd32(fork->p + code_off + HFSGC_MAPPED_FLUSH) != ch_ppc_branch(HFSGC_MAPPED_FLUSH, HFSGC_FLUSH_PATH, 1) ||
        ch_rd32(fork->p + code_off + HFSGC_STREAM_EXIT) != 0x38210060u ||
        ch_rd32(fork->p + code_off + HFSGC_MAPPED_EXIT) != 0x38210050u)
        ch_die("unexpected HFSFileSystem bytes; refusing the gone-disk close");
    /* the unmount operation's four words: the addi in the code its VolumeUnmount branch goes to */
    d = ch_rd32(fork->p + code_off + HFSGD_ASK_SITE) & 0x03FFFFFCu;
    ask = HFSGD_ASK_SITE + d;
    if ((size_t)code_off + ask + 40u > fork->len ||
        (ch_rd32(fork->p + code_off + ask + 36u) & 0xFFFF0000u) != 0x39620000u)
        ch_die("HFSFileSystem has no gone-disk unmount; refusing the gone-disk close");
    slots = ch_rd32(fork->p + code_off + ask + 36u) & 0xFFFFu;
    ch_buf_init(&zeros);
    ch_buf_zero(&zeros, 4u * HFSGC_WORDS);
    ch_pef_grow_code_section(fork->p, fork->len, zeros.p, zeros.len, &grown, &stub);
    ch_buf_free(&zeros);
    pef_grow_data_zero_fill(grown.p, grown.len, 8u * HFSGC_PENDING, &data, &slot);
    ch_buf_free(&grown);
    if (slot < HFSGD_TOC || slot - HFSGD_TOC >= 0x8000u - 8u * HFSGC_PENDING)
        ch_die("HFSFileSystem data words are out of the TOC's reach");
    hfsgc_code(stub, slots, slot - HFSGD_TOC, w);
    code_off = ch_rd32(data.p + 40 + 20);
    if ((size_t)code_off + stub + 4u * HFSGC_WORDS > data.len)
        ch_die("HFSFileSystem code runs past the end of the grown file");
    for (k = 0; k < HFSGC_WORDS; k++)
        ch_wr32(data.p + code_off + stub + 4u * k, w[k]);
    for (k = 0; k < 4u; k++)
        ch_wr32(data.p + code_off + site[k],
                ch_ppc_branch(site[k], k < 2u ? stub : stub + 4u * (60u + 15u * (k - 2u)), k < 2u));
    ch_buf_free(fork);
    *fork = data;
    if (sha_out) {
        ch_sha256_hex(fork->p, fork->len, sha);
        if (strcmp(sha, sha_out) != 0)
            ch_die("HFSFileSystem after the gone-disk close is not the expected bytes (sha256 %s)", sha);
    }
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_hfs_gone_close(ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                    int marked)
{
    hfsgc_patch(fork, sha_in_override ? sha_in_override : marked ? HFSGC_IN_MARKED_SHA256 : HFSGC_IN_SHA256,
                sha_out_override ? sha_out_override : marked ? HFSGC_OUT_MARKED_SHA256 : HFSGC_OUT_SHA256);
}
#endif

static void apply_hfsfs_gone_disk_close(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                        const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, HFSFS_PATH);
    ch_buf fork;
    char sha[65];
    int marked;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    ch_sha256_hex(fork.p, fork.len, sha);
    marked = strcmp(sha, HFSGC_IN_MARKED_SHA256) == 0;
    hfsgc_patch(&fork, marked ? HFSGC_IN_MARKED_SHA256 : HFSGC_IN_SHA256,
                marked ? HFSGC_OUT_MARKED_SHA256 : HFSGC_OUT_SHA256);
    install_d_fork(work, v, ent, "HFSFileSystem", &fork, ct);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ hfsfs_exchange_drops_cache (F-76).
 * ObjectExchange swaps the contents of two files in their catalog records and keeps their file numbers. The disk
 * cache keys a block by the file number, and keeps the blocks of a closed fork; SwapForkControlBlockLists throws
 * away only what the forks that are open now have in their queue. Readers got the other content's old blocks, and
 * a write into one of them put old bytes on the disk.
 * DEVIATIONS from D11E4:
 * 1. Before the catalog records are read, for both files and both forks: take the fork's control block (the open
 *    one, or one made from the catalog record), write its lengths and dirty blocks, and drop every cached block up
 *    to its physical length, rounded up to the cache block. A failure here ends the call; nothing is swapped. Only
 *    property version 2 is walked: every fork control block of the File Manager carries it. The volume write lock,
 *    taken before and held to the end, keeps new opens and mappings out; a fork that is open now is trashed again
 *    by SwapForkControlBlockLists, under the object locks.
 * 2. SwapForkControlBlockLists writes an open fork's lengths into the record that describes its content AFTER the
 *    swap (D11E4: into the record it left, which gave that file the other file's blocks).
 * 3. The second catalog write fails: the first record is written back (D11E4 leaves both files with the same
 *    blocks).
 * The input pin is over the two functions, not the whole fork, so this operation does not depend on other
 * HFSFileSystem operations before it. One word of ObjectExchange is left out of the pin: the call that
 * hfsfs_paging_limit_protect (B4 X4, not merged yet) puts at code+0x62FC for its folder protection. */
#define HFSXD_REGION 0x5B74u           /* SwapForkControlBlockLists .. end of ObjectExchange */
#define HFSXD_REGION_END 0x6618u
#define HFSXD_REGION_SHA256 "e6b5105eec6de584e68f48d0075febe81cafb8d57da4cef5eb2e0047170cc3ea"
#define HFSXD_SWAP_A 0x5C08u           /* lwz r4,<object A> before FlushForkFileCB, first loop */
#define HFSXD_SWAP_B 0x5D54u           /* the same in the second loop, object B */
#define HFSXD_ENTRY 0x62ACu            /* lwz r3,<object A>: volume write lock held, no object lock yet */
#define HFSXD_OTHERS 0x62FCu           /* lwz r6,<object A>, or the folder protection's call */
#define HFSXD_OTHERS_WAS 0x80C10048u
#define HFSXD_SECOND 0x6514u           /* b <error exit> after the second CatalogReplaceRecord failed */
#define HFSXD_EXIT 0x65B8u
#define HFSXD_UNDO_AT 0x174u           /* the second entry of the new code */
#define HFSXD_GRAB 0xAFF0u             /* GrabOpenCBs */
#define HFSXD_CLEAN_UP 0xB1A8u         /* CleanUpOpenCBs */
#define HFSXD_CAT_SEARCH 0x114C8u      /* CatalogSearchRecord */
#define HFSXD_CAT_REPLACE 0x109A4u     /* CatalogReplaceRecord */
#define HFSXD_INIT_FORK 0x1E098u       /* InitForkCB */
#define HFSXD_FLUSH_FORK_CB 0x1D6F0u   /* FlushForkFileCB */
#define HFSXD_CACHE_TRASH 0x219D4u     /* glue: CacheTrashRange */
#define HFSXD_CACHE_OPEN 0x21D64u      /* glue: CacheOpenFork */
#define HFSXD_CACHE_FLUSH 0x21F14u     /* glue: CacheFlushFork */
#define HFSXD_WORDS 98u

/* the two calls of CatalogReplaceRecord that hfsfs_exchange_moves_extents (F-77) redirects */
#define HFSXE_FIRST_SITE 0x64D4u
#define HFSXE_SECOND_SITE 0x64FCu
#define HFSXE_FIRST_WAS 0x4800A4D1u
#define HFSXE_SECOND_WAS 0x4800A4A9u

static void hfsxd_code(uint32_t base, uint32_t w[HFSXD_WORDS])
{
    static const uint32_t code[HFSXD_WORDS] = {
        0x7C0802A6u, 0x90010008u, 0x9421FED0u, 0x38600000u, 0x90610058u, 0x80810058u,
        0x70800002u, 0x80A10178u, 0x41820008u, 0x80A1017Cu, 0x90A10054u, 0x3CC00002u,
        0x548707FEu, 0x38E70001u, 0x7CC63B78u, 0x90C10068u, 0x38E00000u, 0x90E1006Cu,
        0x7CA32B78u, 0x38810068u, 0x38A10060u, 0x38C10064u, 0, 0x2C030000u,
        0x40820108u, 0x88010064u, 0x2C000000u, 0x40820060u, 0x80A10054u, 0x80C50028u,
        0x38810070u, 0x38E0003Au, 0x34E7FFFEu, 0x7D063A2Eu, 0x7D043B2Eu, 0x4082FFF4u,
        0x80610174u, 0x38A100B0u, 0, 0x2C030000u, 0x40820080u, 0x80610060u,
        0x388100B0u, 0, 0x80610060u, 0x38800048u, 0, 0x80410014u,
        0x2C030000u, 0x4082005Cu, 0x4800001Cu, 0x80610060u, 0x80810054u, 0x38A00000u,
        0, 0x2C030000u, 0x40820040u, 0x80610060u, 0, 0x80410014u,
        0x2C030000u, 0x4082002Cu, 0x80610060u, 0x80C30058u, 0x80E30060u, 0x80E70008u,
        0x7CC63A14u, 0x38C6FFFFu, 0x38800000u, 0x38A00000u, 0, 0x80410014u,
        0x9061005Cu, 0x80610060u, 0x80810054u, 0x88A10064u, 0, 0x8061005Cu,
        0x2C030000u, 0x4082002Cu, 0x80810058u, 0x38840001u, 0x90810058u, 0x2C040004u,
        0x4180FEC4u, 0x38210130u, 0x80010008u, 0x7C0803A6u, 0x80610048u, 0x4E800020u,
        0x38210130u, 0x90610050u, 0, 0x80610044u, 0x38810058u, 0x38A101ACu,
        0, 0,
    };
    static const struct { uint32_t at, to; int link; } call[11] = {
        { 0x058u, HFSXD_GRAB, 1 },
        { 0x098u, HFSXD_CAT_SEARCH, 1 },
        { 0x0ACu, HFSXD_INIT_FORK, 1 },
        { 0x0B8u, HFSXD_CACHE_OPEN, 1 },
        { 0x0D8u, HFSXD_FLUSH_FORK_CB, 1 },
        { 0x0E8u, HFSXD_CACHE_FLUSH, 1 },
        { 0x118u, HFSXD_CACHE_TRASH, 1 },
        { 0x130u, HFSXD_CLEAN_UP, 1 },
        { 0x170u, HFSXD_EXIT, 0 },
        { 0x180u, HFSXD_CAT_REPLACE, 1 },
        { 0x184u, HFSXD_EXIT, 0 },
    };
    uint32_t k;

    memcpy(w, code, sizeof code);
    for (k = 0; k < 11u; k++)
        w[call[k].at / 4u] = ch_ppc_branch(base + call[k].at, call[k].to, call[k].link);
}

static void hfsxd_patch(ch_buf *fork, const char *region_sha)
{
    static const uint32_t site[4] = { HFSXD_SWAP_A, HFSXD_SWAP_B, HFSXD_ENTRY, HFSXD_SECOND };
    static const uint32_t was[4] = { 0x80810078u, 0x8081007Cu, 0x80610048u, 0x480000A4u };
    static const uint32_t other[3] = { HFSXD_OTHERS, HFSXE_FIRST_SITE, HFSXE_SECOND_SITE };
    static const uint32_t other_was[3] = { HFSXD_OTHERS_WAS, HFSXE_FIRST_WAS, HFSXE_SECOND_WAS };
    uint32_t now[4] = { 0x8081007Cu, 0x80810078u, 0, 0 };
    ch_buf grown, zeros, region;
    uint32_t w[HFSXD_WORDS], code_off, stub = 0, word, d, k;
    char sha[65];
    int done = 0;

    code_off = ch_rd32(fork->p + 40 + 20);
    if ((size_t)code_off + HFSXD_CACHE_FLUSH + 4u > fork->len)
        ch_die("HFSFileSystem is too short; refusing the exchange operation");
    /* Already applied: the entry is a call to the new code. */
    word = ch_rd32(fork->p + code_off + HFSXD_ENTRY);
    if (word >> 26 == 18u && (word & 3u) == 1u) {
        stub = (HFSXD_ENTRY + (word & 0x03FFFFFCu)) & 0x03FFFFFFu;
        hfsxd_code(stub, w);
        done = (stub & 3u) == 0 && (size_t)code_off + stub + 4u * HFSXD_WORDS <= fork->len;
        for (k = 0; done && k < HFSXD_WORDS; k++)
            done = ch_rd32(fork->p + code_off + stub + 4u * k) == w[k];
        if (!done)
            ch_die("HFSFileSystem calls something else at the exchange; refusing");
        now[2] = word;
        now[3] = ch_ppc_branch(HFSXD_SECOND, stub + HFSXD_UNDO_AT, 0);
    }
    ch_buf_init(&region);
    ch_buf_put(&region, fork->p + code_off + HFSXD_REGION, HFSXD_REGION_END - HFSXD_REGION);
    for (k = 0; k < 4u; k++) {
        if (ch_rd32(fork->p + code_off + site[k]) != (done ? now[k] : was[k]))
            ch_die("HFSFileSystem differs at code+0x%lX; refusing the exchange operation", (unsigned long)site[k]);
        ch_wr32(region.p + site[k] - HFSXD_REGION, was[k]);
    }
    for (k = 0; k < 3u; k++) { /* calls that later operations put in: not part of this pin */
        word = ch_rd32(fork->p + code_off + other[k]);
        if (word >> 26 == 18u && (word & 3u) == 1u)
            ch_wr32(region.p + other[k] - HFSXD_REGION, other_was[k]);
    }
    ch_sha256_hex(region.p, region.len, sha);
    ch_buf_free(&region);
    if (strcmp(sha, region_sha) != 0)
        ch_die("HFSFileSystem's exchange code is not the known input (sha256 %s); refusing", sha);
    if (done)
        return;

    ch_buf_init(&grown);
    ch_buf_init(&zeros);
    ch_buf_zero(&zeros, 4u * HFSXD_WORDS);
    ch_pef_grow_code_section(fork->p, fork->len, zeros.p, zeros.len, &grown, &stub);
    hfsxd_code(stub, w);
    for (k = 0; k < HFSXD_WORDS; k++)
        ch_wr32(grown.p + code_off + stub + 4u * k, w[k]);
    d = code_off;
    ch_wr32(grown.p + d + HFSXD_SWAP_A, now[0]);
    ch_wr32(grown.p + d + HFSXD_SWAP_B, now[1]);
    ch_wr32(grown.p + d + HFSXD_ENTRY, ch_ppc_branch(HFSXD_ENTRY, stub, 1));
    ch_wr32(grown.p + d + HFSXD_SECOND, ch_ppc_branch(HFSXD_SECOND, stub + HFSXD_UNDO_AT, 0));
    ch_buf_free(fork);
    *fork = grown;
    ch_buf_free(&zeros);
}

#ifdef GOLDENPATCH_RSRC_TEST
/* For test_goldenpatch_hfs_exchange: the operation on a data fork. */
void ch_stage4b_test_hfs_exchange(ch_buf *fork)
{
    hfsxd_patch(fork, HFSXD_REGION_SHA256);
}
#endif

static void apply_hfsfs_exchange_drops_cache(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                             const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, HFSFS_PATH);
    ch_hfs_file grown = *ent; /* the new code may not fit in the fork's allocation blocks */
    ch_buf fork;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    hfsxd_patch(&fork, HFSXD_REGION_SHA256);
    grow_data_fork(work, v, &grown, fork.len, ct);
    install_d_fork(work, v, &grown, "HFSFileSystem", &fork, ct);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ hfsfs_exchange_moves_extents (F-77).
 * ObjectExchange swaps the three extents each catalog record holds and nothing else. The further extents of a fork
 * are records of the extents file, keyed by file number, and stayed where they were: each file kept its own tail
 * behind the other's first three extents (seen live: SearchBTreeExtents stops the guest, hfscheck finds forks
 * longer than their extents and orphaned records). DEVIATION from D11E4: the records move with the contents. The
 * new code is compiled from ppc/hfs_exchange_extents.c (which gives the order of the steps and what a failure puts
 * back) and called in place of the two catalog writes; it flushes the extents file with D11E4's FlushExtents and then the catalog
 * file as the volume flush does.
 * Power cut between two writes reaching the disk (there is no journal; D11E4 is in the same position between its
 * two catalog writes): every extent list of both files is still in the extents file or in a catalog record until
 * the last step, except between the two replacements of step 2. */
#include "hfs_exchange_extents.h"

#define HFSXE_GLUE_SHA256 "6fc908c69f025af3da1aa53aac9b4ea90b57467b5eb8e973a9a364a6b8fc94b5"

/* FlushExtents(volume), pinned whole */
#define HFSXE_FLUSH_EXTENTS 0x1BEE0u
#define HFSXE_FLUSH_EXTENTS_END 0x1BF24u
/* SysBTreeFlush(control block) and the SysPathFlush it calls, which takes and releases the file's lock */
#define HFSXE_SYS_FLUSH 0x1FDC8u
#define HFSXE_SYS_FLUSH_END 0x1FF50u
#define HFSXE_SYS_FLUSH_SHA256 "a513d31ace7c4f83840242dd25cdfe521c86d0ad9493ff2a37dbd641da9eda30"
#define HFSXE_FLUSH_SHA256 "98cb8faf58c8255f53f5b13dd45a8acbf597d35d6d484202f89b11a7252a2d0a"

static const struct { uint32_t at, to; } hfsxe_call[] = {
    { HFSXE_AT_CALL_V_SEARCH, 0x21DACu },      /* glue: BTSearchRecord */
    { HFSXE_AT_CALL_V_ITERATE, 0x21D4Cu },     /* glue: BTIterateRecord */
    { HFSXE_AT_CALL_V_INSERT, 0x21E24u },      /* glue: BTInsertRecord */
    { HFSXE_AT_CALL_V_REPLACE, 0x21F8Cu },     /* glue: BTReplaceRecord */
    { HFSXE_AT_CALL_V_DELETE, 0x21ECCu },      /* glue: BTDeleteRecord */
    { HFSXE_AT_CALL_V_INFORMATION, 0x21AACu }, /* glue: BTGetInformation */
    { HFSXE_AT_CALL_V_FREE, 0x21A94u },        /* glue: PoolDeallocate */
    { HFSXE_AT_CALL_V_ALLOCATE, 0x21B0Cu },    /* glue: PoolAllocate */
    { HFSXE_AT_CALL_V_CATALOG_SEARCH, HFSXD_CAT_SEARCH },
    { HFSXE_AT_CALL_V_CATALOG_REPLACE, HFSXD_CAT_REPLACE },
    { HFSXE_AT_CALL_V_FLUSH_EXTENTS, HFSXE_FLUSH_EXTENTS },
    { HFSXE_AT_CALL_V_FLUSH_SYSTEM_FILE, HFSXE_SYS_FLUSH },
};
#define HFSXE_CALLS (sizeof hfsxe_call / sizeof hfsxe_call[0])
#define HFSXE_GLUE_WORDS 6u
#define HFSXE_GLUES 8u /* the first HFSXE_GLUES entries of hfsxe_call are glue */

/* two of D11E4's uses of the TOC word that holds the fragment's pool, which v_allocate reads (14032(r2)) */
#define HFSXE_POOL_SET 0x1F4u      /* addi r4,r2,14032 */
#define HFSXE_POOL_USE 0x2440u     /* addi r6,r2,14032 */

static void hfsxe_code(uint32_t base, uint32_t w[HFSXE_WORDS])
{
    size_t k;
    memcpy(w, hfsxe_words, sizeof hfsxe_words);
    for (k = 0; k < HFSXE_CALLS; k++)
        w[hfsxe_call[k].at / 4u] = ch_ppc_branch(base + hfsxe_call[k].at, hfsxe_call[k].to, 1);
}

static void hfsxe_patch(ch_buf *fork, const char *region_sha, const char *glue_sha)
{
    static const uint32_t site[2] = { HFSXE_FIRST_SITE, HFSXE_SECOND_SITE };
    static const uint32_t was[2] = { HFSXE_FIRST_WAS, HFSXE_SECOND_WAS };
    static const uint32_t entry[2] = { HFSXE_AT_HFSXE_FIRST, HFSXE_AT_HFSXE_SECOND };
    /* every word of the region that this or another operation changes, as D11E4 has it */
    static const uint32_t changed[7][2] = {
        { HFSXD_SWAP_A, 0x80810078u }, { HFSXD_SWAP_B, 0x8081007Cu }, { HFSXD_ENTRY, 0x80610048u },
        { HFSXD_SECOND, 0x480000A4u }, { HFSXD_OTHERS, HFSXD_OTHERS_WAS },
        { HFSXE_FIRST_SITE, HFSXE_FIRST_WAS }, { HFSXE_SECOND_SITE, HFSXE_SECOND_WAS },
    };
    ch_buf grown, zeros, region, glue;
    uint32_t w[HFSXE_WORDS], code_off, at = 0, word, k;
    char sha[65];
    int done = 0;

    code_off = ch_rd32(fork->p + 40 + 20);
    if ((size_t)code_off + HFSXD_CACHE_FLUSH + 4u * HFSXE_GLUE_WORDS > fork->len)
        ch_die("HFSFileSystem is too short; refusing the extents operation");
    ch_buf_init(&glue);
    for (k = 0; k < HFSXE_GLUES; k++)
        ch_buf_put(&glue, fork->p + code_off + hfsxe_call[k].to, 4u * HFSXE_GLUE_WORDS);
    ch_sha256_hex(glue.p, glue.len, sha);
    ch_buf_free(&glue);
    if (strcmp(sha, glue_sha) != 0)
        ch_die("HFSFileSystem's glue is not the known input (sha256 %s); refusing", sha);
    ch_sha256_hex(fork->p + code_off + HFSXE_FLUSH_EXTENTS, HFSXE_FLUSH_EXTENTS_END - HFSXE_FLUSH_EXTENTS, sha);
    if (strcmp(sha, HFSXE_FLUSH_SHA256) != 0)
        ch_die("HFSFileSystem's FlushExtents is not the known input (sha256 %s); refusing", sha);
    ch_sha256_hex(fork->p + code_off + HFSXE_SYS_FLUSH, HFSXE_SYS_FLUSH_END - HFSXE_SYS_FLUSH, sha);
    if (strcmp(sha, HFSXE_SYS_FLUSH_SHA256) != 0)
        ch_die("HFSFileSystem's SysBTreeFlush is not the known input (sha256 %s); refusing", sha);
    if (ch_rd32(fork->p + code_off + HFSXE_POOL_SET) != 0x388236D0u ||
        ch_rd32(fork->p + code_off + HFSXE_POOL_USE) != 0x38C236D0u)
        ch_die("HFSFileSystem's memory pool is not where the new code takes it from; refusing");
    ch_buf_init(&region);
    ch_buf_put(&region, fork->p + code_off + HFSXD_REGION, HFSXD_REGION_END - HFSXD_REGION);
    for (k = 0; k < 7u; k++)
        ch_wr32(region.p + changed[k][0] - HFSXD_REGION, changed[k][1]);
    ch_sha256_hex(region.p, region.len, sha);
    ch_buf_free(&region);
    if (strcmp(sha, region_sha) != 0)
        ch_die("HFSFileSystem's exchange code is not the known input (sha256 %s); refusing", sha);

    word = ch_rd32(fork->p + code_off + HFSXE_FIRST_SITE);
    if (word != HFSXE_FIRST_WAS) { /* already applied: both calls go into one copy of the new code */
        if (word >> 26 == 18u && (word & 3u) == 1u) {
            at = ((HFSXE_FIRST_SITE + (word & 0x03FFFFFCu)) & 0x03FFFFFFu) - HFSXE_AT_HFSXE_FIRST;
            done = (at & 3u) == 0 && (size_t)code_off + at + 4u * HFSXE_WORDS <= fork->len &&
                   ch_rd32(fork->p + code_off + HFSXE_SECOND_SITE) ==
                       ch_ppc_branch(HFSXE_SECOND_SITE, at + HFSXE_AT_HFSXE_SECOND, 1);
        }
        if (done) {
            hfsxe_code(at, w);
            for (k = 0; done && k < HFSXE_WORDS; k++)
                done = ch_rd32(fork->p + code_off + at + 4u * k) == w[k];
        }
        if (!done)
            ch_die("HFSFileSystem writes the exchanged records some other way; refusing");
        return;
    }
    if (ch_rd32(fork->p + code_off + HFSXE_SECOND_SITE) != HFSXE_SECOND_WAS)
        ch_die("HFSFileSystem differs at code+0x%lX; refusing", (unsigned long)HFSXE_SECOND_SITE);

    ch_buf_init(&grown);
    ch_buf_init(&zeros);
    ch_buf_zero(&zeros, 4u * HFSXE_WORDS);
    ch_pef_grow_code_section(fork->p, fork->len, zeros.p, zeros.len, &grown, &at);
    hfsxe_code(at, w);
    for (k = 0; k < HFSXE_WORDS; k++)
        ch_wr32(grown.p + code_off + at + 4u * k, w[k]);
    for (k = 0; k < 2u; k++) {
        if (ch_rd32(grown.p + code_off + site[k]) != was[k])
            ch_die("HFSFileSystem differs at code+0x%lX; refusing", (unsigned long)site[k]);
        ch_wr32(grown.p + code_off + site[k], ch_ppc_branch(site[k], at + entry[k], 1));
    }
    ch_buf_free(fork);
    *fork = grown;
    ch_buf_free(&zeros);
}

#ifdef GOLDENPATCH_RSRC_TEST
/* For test_goldenpatch_hfs_extents: the operation on a data fork. */
void ch_stage4b_test_hfs_extents(ch_buf *fork)
{
    hfsxe_patch(fork, HFSXD_REGION_SHA256, HFSXE_GLUE_SHA256);
}
#endif

static void apply_hfsfs_exchange_moves_extents(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                               const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, HFSFS_PATH);
    ch_hfs_file grown = *ent; /* the new code may not fit in the fork's allocation blocks */
    ch_buf fork;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    hfsxe_patch(&fork, HFSXD_REGION_SHA256, HFSXE_GLUE_SHA256);
    grow_data_fork(work, v, &grown, fork.len, ct);
    install_d_fork(work, v, &grown, "HFSFileSystem", &fork, ct);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ inputdevices_removed_ends_plugin (B4 2.10).
 * What InputDevicesServer does when an input device is taken away. D11E4 holds the server's read lock around a whole
 * request, also while a plug-in's GetEvents waits for input; "added" and "removed" take the write lock and so waited
 * for input from some other device - a machine whose keyboard and mouse are all added later would never get them.
 * DEVIATIONS from D11E4:
 * 1. A plug-in is called without the lock. The record grows from 360 to 368 bytes: the plug-in's connection (+360,
 *    the set-up task keeps it only in a temporary array) and at +364 a word with the number of calls in the plug-in
 *    and, in its top bit, "removed". DoGetEvents counts itself in under the read lock, releases it, calls the plug-in,
 *    takes the lock again and counts itself out. The word is changed with lwarx/stwcx. only.
 * 2. The record goes on the list under the write lock (D11E4: with no lock, so two devices added at once could lose
 *    one, and a request could walk the list while it changed).
 * 3. The removal looks for the record by the device's node (record+0x130), which is what the notification carries,
 *    as for "added". D11E4 compares it with the server's own registry entry (record+4) and so never finds one.
 * 4. The write lock is released also when no record is found (D11E4 keeps it for ever).
 * 5. After the record is off the list and the lock is free: the plug-in's Terminate, then "removed" is set. Whoever
 *    then finds no call in the plug-in - the removal, or else the last call to come back - runs DFMUnloadPlugin,
 *    deletes the server's registry entry for the device (its name comes from the record's address, so a later record
 *    at the same address could not be named) and frees the record, once.
 * What this asks of a plug-in for a removable device: Terminate may be called while GetEvents is waiting, and it
 * must end that wait; until the wait ends the plug-in stays loaded and its record allocated.
 * 6. The instruction after DoGetEvents' call of the plug-in, "lwz r2,20(r1)", becomes a nop. It took back the
 *    TOC that the pointer glue had saved in DoGetEvents' own frame; the new routine calls the plug-in from a frame
 *    of its own and comes back with the server's TOC already in r2. Left in, it loaded whatever was in the frame,
 *    and the accept task faulted on its next use of r2.
 * The file may not grow beyond its 12288 B allocation, so 46 of the 139 words are written over the end of D11E4's
 * removal (code+0x12AC to +0x1363), which nothing else reaches; the other 93 are appended. */
#define INDEV_PATH ":Hardware Support:InputDevicesServer"
#define INDEV_IN_SHA256 "4a193c03e67c1f8b5a76a881e05ee1d124682c462acd44f5ecbc699a75c627f9"
#define INDEV_OUT_SHA256 "ea0c77f49df7c01bb21784696af939fe70b0cc1a07396db8d9d850ce1d65f590"
#define INDEV_TOC 0xCCu /* r2 in this fragment: the second word of its main's transition vector */
#define INDEV_WORDS 139u
#define INDEV_APPENDED 93u /* words added to the code section */
#define INDEV_OVER 0x12ACu /* the dead end of D11E4's removal, which takes the other 46 */
#define INDEV_SITES 7u
#define INDEV_AFTER_CALL 0x60000000u /* nop, deviation 6 */

static const uint32_t indev_at[INDEV_SITES] = { 0x634u, 0x86Cu, 0xFB4u, 0x1250u, 0x129Cu, 0xFB8u, 0x12ACu };
static const uint32_t indev_before[INDEV_SITES] = {
    0x38800168u, /* li r4,360: the new record's size */
    0x806100ACu, /* lwz r3,172(r1): the record, before AddDeviceToDeviceList (the bl at +0x870) */
    0x48001035u, /* bl ptrgl: DoGetEvents' call of the plug-in */
    0x4BFFF7A9u, /* bl FindDeviceByRegEntryRef, in the removal */
    0x480000CCu, /* b out: no record found */
    0x80410014u, /* lwz r2,20(r1), after the call of the plug-in */
    0x8082FF80u  /* lwz r4,-128(r2): the record is off the list */
};

/* The new routines: word i of w[] belongs at code offset at[i] - appended at `base`, or written over the dead end
 * of the removal. `slot` = RegistryEntryDelete's pointer relative to r2. entry[]: 0 set-up (b), 1 find (bl),
 * 2 no record (b), 3 record off the list (at INDEV_OVER, where D11E4 goes on by itself), 4 call of the plug-in
 * (bl). */
static void indev_code(uint32_t base, uint32_t slot, uint32_t w[INDEV_WORDS], uint32_t at[INDEV_WORDS],
                       uint32_t entry[5])
{
    static const uint32_t code[INDEV_WORDS] = {
        0x806100ACu, 0x80A10050u, 0x80C100A8u, 0x54C6103Au, 0x7CC5302Eu, 0x90C30168u,
        0x8062FFDCu, 0x00000000u, 0x80410014u, 0x806100ACu, 0x00000000u, 0x8062FFDCu,
        0x00000000u, 0x80410014u, 0x00000000u, 0x7C0802A6u, 0x90010008u, 0x9421FFB0u,
        0x9061003Cu, 0x90810040u, 0x8062FFBCu, 0x80630000u, 0x2C030000u, 0x4182003Cu,
        0x90610038u, 0x38630130u, 0x8081003Cu, 0x00000000u, 0x80410014u, 0x2C030000u,
        0x80610038u, 0x4082000Cu, 0x80630000u, 0x4BFFFFD4u, 0x80810040u, 0x90640000u,
        0x38600000u, 0x48000008u, 0x3860FFCEu, 0x38210050u, 0x80010008u, 0x7C0803A6u,
        0x4E800020u, 0x8062FFDCu, 0x00000000u, 0x80410014u, 0x00000000u, 0x8062FFDCu,
        0x00000000u, 0x80410014u, 0x90610038u, 0x8081003Cu, 0x80A40158u, 0x2C050000u,
        0x41820010u, 0x7CAC2B78u, 0x00000000u, 0x80410014u, 0x8061003Cu, 0x3963016Cu,
        0x7D805828u, 0x65808000u, 0x7C00592Du, 0x40A2FFF4u, 0x2C0C0000u, 0x40820008u,
        0x480000C1u, 0x00000000u, 0x7C0802A6u, 0x90010008u, 0x9421FF80u, 0x90610040u,
        0x90810044u, 0x90A10048u, 0x90C1004Cu, 0x90E10050u, 0x91810054u, 0x806100B8u,
        0x90610058u, 0x3963016Cu, 0x7D805828u, 0x398C0001u, 0x7D80592Du, 0x40A2FFF4u,
        0x8062FFDCu, 0x00000000u, 0x80410014u, 0x80610040u, 0x80810044u, 0x80A10048u,
        0x80C1004Cu, 0x80E10050u, 0x81810054u, 0x00000000u, 0x80410014u, 0x9061005Cu,
        0x8062FFDCu, 0x00000000u, 0x80410014u, 0x80610058u, 0x3963016Cu, 0x7D805828u,
        0x398CFFFFu, 0x7D80592Du, 0x40A2FFF4u, 0x3D8C8000u, 0x2C0C0000u, 0x40820008u,
        0x48000019u, 0x8061005Cu, 0x38210080u, 0x80010008u, 0x7C0803A6u, 0x4E800020u,
        0x7C0802A6u, 0x90010008u, 0x9421FFB0u, 0x9061003Cu, 0x80830168u, 0x2C040000u,
        0x41820010u, 0x38630168u, 0x00000000u, 0x80410014u, 0x8061003Cu, 0x38630004u,
        0x81820000u, 0x00000000u, 0x80410014u, 0x8062FF80u, 0x80630000u, 0x38A1003Cu,
        0x38800170u, 0x00000000u, 0x80410014u, 0x38210050u, 0x80010008u, 0x7C0803A6u,
        0x4E800020u,
    };
    /* the branches out of the appended code: word, target, 1 = bl */
    static const uint16_t out[][3] = {
        { 7, 0x1F88, 1 },   /* BeginWriteLockedSection */
        { 10, 0x0000, 1 },  /* AddDeviceToDeviceList */
        { 12, 0x1FA0, 1 },  /* EndWriteLockedSection */
        { 14, 0x0874, 0 },  /* back into the set-up */
        { 27, 0x1EB0, 1 },  /* RegEntryRefIsEqual */
        { 44, 0x1FA0, 1 },
        { 46, 0x1368, 0 },  /* the removal's epilogue */
        { 48, 0x1FA0, 1 },
        { 56, 0x1FE8, 1 },  /* ptrgl: Terminate */
        { 67, 0x1368, 0 },
        { 85, 0x1E50, 1 },  /* EndReadLockedSection */
        { 93, 0x1FE8, 1 },  /* ptrgl: GetEvents */
        { 97, 0x1DD8, 1 },  /* BeginReadLockedSection */
        { 122, 0x1F58, 1 }, /* DFMUnloadPlugin */
        { 127, 0x1FE8, 1 }, /* ptrgl: RegistryEntryDelete */
        { 133, 0x1FB8, 1 }  /* MemDisposeFixed */
    };
    size_t k;

    /* words 0..46 are appended, 47..67 (the removal) go over the dead end, 68..113 (the call) are appended,
     * 114..138 (the teardown) follow the removal */
    for (k = 0; k < INDEV_WORDS; k++)
        at[k] = k < 47u ? base + 4u * (uint32_t)k
                : k < 68u ? INDEV_OVER + 4u * (uint32_t)(k - 47u)
                : k < 114u ? base + 4u * (uint32_t)(k - 21u)
                           : INDEV_OVER + 4u * (uint32_t)(k - 93u);
    memcpy(w, code, sizeof code);
    entry[0] = at[0];
    entry[1] = at[15];
    entry[2] = at[43];
    entry[3] = at[47];
    entry[4] = at[68];
    for (k = 0; k < sizeof out / sizeof out[0]; k++)
        w[out[k][0]] = ch_ppc_branch(at[out[k][0]], out[k][1], out[k][2]);
    w[66] = ch_ppc_branch(at[66], at[114], 1);   /* bl teardown, from the removal */
    w[108] = ch_ppc_branch(at[108], at[114], 1); /* and from the last call to come back */
    w[126] |= slot;
}

static void indev_patch(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    ch_buf relaid, imported, zeros, grown;
    uint32_t w[INDEV_WORDS], at[INDEV_WORDS], entry[5], to[INDEV_SITES - 1u], code_off, stub, slot = 0, k;
    char sha[65];

    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_in) != 0)
        ch_die("InputDevicesServer is not the known input; refusing the removal patch (sha256 %s)", sha);
    code_off = ch_rd32(fork->p + 40 + 20);
    for (k = 0; k < INDEV_SITES; k++)
        if ((size_t)code_off + indev_at[k] + 4u > fork->len ||
            ch_rd32(fork->p + code_off + indev_at[k]) != indev_before[k])
            ch_die("unexpected InputDevicesServer bytes; refusing the removal patch");
    ch_pef_loader_last(fork->p, fork->len, &relaid);
    ch_pef_append_import(relaid.p, relaid.len, "NameRegistryLib", "RegistryEntryDelete", CH_PEF_TVECT_SYMBOL, 0,
                         &imported, &slot, NULL);
    ch_buf_free(&relaid);
    ch_buf_init(&zeros);
    ch_buf_zero(&zeros, 4u * INDEV_APPENDED);
    ch_pef_grow_code_section(imported.p, imported.len, zeros.p, zeros.len, &grown, &stub);
    ch_buf_free(&zeros);
    ch_buf_free(&imported);
    if (slot < INDEV_TOC || slot - INDEV_TOC >= 0x8000u)
        ch_die("InputDevicesServer: the new import is out of the TOC's reach");
    indev_code(stub, slot - INDEV_TOC, w, at, entry);
    code_off = ch_rd32(grown.p + 40 + 20);
    if ((size_t)code_off + stub + 4u * INDEV_APPENDED > grown.len)
        ch_die("InputDevicesServer code runs past the end of the grown file");
    for (k = 0; k < INDEV_WORDS; k++)
        ch_wr32(grown.p + code_off + at[k], w[k]);
    to[0] = 0x38800170u; /* li r4,368 */
    to[1] = ch_ppc_branch(indev_at[1], entry[0], 0);
    to[2] = ch_ppc_branch(indev_at[2], entry[4], 1);
    to[3] = ch_ppc_branch(indev_at[3], entry[1], 1);
    to[4] = ch_ppc_branch(indev_at[4], entry[2], 0);
    to[5] = INDEV_AFTER_CALL;
    /* the last site, INDEV_OVER, has its new words already */
    for (k = 0; k < INDEV_SITES - 1u; k++)
        ch_wr32(grown.p + code_off + indev_at[k], to[k]);
    ch_buf_free(fork);
    *fork = grown;
    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_out) != 0)
        ch_die("InputDevicesServer after the removal patch is not the expected bytes (sha256 %s)", sha);
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_indev_removed(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    indev_patch(fork, sha_in_override ? sha_in_override : INDEV_IN_SHA256,
                sha_out_override ? sha_out_override : INDEV_OUT_SHA256);
}
#endif

#ifdef GOLDENPATCH_RSRC_TEST
uint32_t ch_stage4b_test_indev_after_call(void) { return INDEV_AFTER_CALL; }
/* the appended words alone, for the behaviour tests (no file needed) */
void ch_stage4b_test_indev_code(uint32_t base, uint32_t slot, uint32_t w[139], uint32_t at[139], uint32_t entry[5])
{
    indev_code(base, slot, w, at, entry);
}
#endif

static void apply_inputdevices_removed_ends_plugin(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                                   const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, INDEV_PATH);
    ch_buf fork;

    (void)in;
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &fork);
    indev_patch(&fork, INDEV_IN_SHA256, INDEV_OUT_SHA256);
    install_d_fork(work, v, ent, "InputDevicesServer", &fork, ct);
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ old_monitors_panel_remove.
 * Apple's Monitors panel ("MonitorsCP.ppc" in "Mac OS 8 Applications") is retired: "Sounds & Monitors" does what it
 * did (owner, 2026-12-23 and 12-24; the start-up screen choice is left out). No file of the image names or opens it
 * (searched 2026-12-24). It is removed only when both forks are exactly D11E4's; anything else is left, and said. */
#define OLD_PANEL_NAME "MonitorsCP.ppc"
#define OLD_PANEL_FOLDER "Mac OS 8 Applications"
#define OLD_PANEL_DATA_SHA256 "62368b3e6ceb08910bd15c6dd829ffc8045d998e57307b5708a6afceac94ed3a"
#define OLD_PANEL_RSRC_SHA256 "34fa6efadc4622a2329ffc9c7ca95964b6e63c0d2c0817503f5a824eb12c79c6"

/* 1 if the fork (three extents, len bytes) has this SHA-256. A fork that its extents do not hold has not. */
static int old_panel_fork_is(const ch_buf *work, const ch_hfs *v, const uint16_t ext[6], uint32_t len, uint32_t held_len,
                   const char *sha)
{
    uint64_t held = (uint64_t)ext[1] + ext[3] + ext[5];
    ch_buf fork;
    char got[65];

    if (len > held_len || held * v->dr_al_blk_siz != held_len)
        return 0;
    ch_buf_init(&fork);
    ch_hfs_read_fork_buf(v, work, ext, len, &fork);
    ch_sha256_hex(fork.p, fork.len, got);
    ch_buf_free(&fork);
    return strcmp(got, sha) == 0;
}

static void apply_old_monitors_panel_remove(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                            const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    uint32_t system, panels, folder;
    size_t i;

    (void)in;
    system = ch_hcopy_child_folder(ct, 2, "Mac OS Folder");
    panels = system != 0 ? ch_hcopy_child_folder(ct, system, "Control Panels") : 0;
    if (panels == 0 || !ch_hcopy_has_child(ct, panels, PANEL_NAME))
        ch_die("\"%s\" is not on the disk; refusing to remove Apple's Monitors panel", PANEL_NAME);
    folder = ch_hcopy_child_folder(ct, 2, OLD_PANEL_FOLDER);
    for (i = 0; folder != 0 && i < n_files; i++) {
        const ch_hfs_file *f = &files[i];

        if (f->par_id != folder || strcmp(f->name, OLD_PANEL_NAME) != 0)
            continue;
        if (!old_panel_fork_is(work, v, f->d_exts, f->d_lg_len, f->d_py_len, OLD_PANEL_DATA_SHA256) ||
            !old_panel_fork_is(work, v, f->r_exts, f->r_lg_len, f->r_py_len, OLD_PANEL_RSRC_SHA256)) {
            fprintf(stderr, "note: \"%s\" is not the known file; it is left on the disk\n", OLD_PANEL_NAME);
            return;
        }
        ch_hcopy_delete_file(work, v, ct, f);
        return;
    }
    fprintf(stderr, "note: \"%s\" is not on the disk; nothing to remove\n", OLD_PANEL_NAME);
}

/* ------------------------------------------------------------------ usb_family_install
 * The project's USB family (source/copland/drivers/usb), added as six new files; nothing of D11E4 changes.
 * Types and folders are the ones D11E4 gives its own: a family (USBServer) is 'expt' and a plug-in 'ndrv' in
 * "Hardware Support", a library 'maxb' in "System Libraries", creator 'maxx'. Each gets the 'cfrg' of a shared
 * library. A Mac without a card pays the reading of these files' descriptions and nothing else: the family's
 * load option (2) leaves it out of DriverFamilyMatching's automatic start, and no node has a plug-in's names, so
 * neither the server nor a class driver is loaded. The same holds on the Power Mac 7100 (no PCI), whose image is
 * made from the pm7500 one: the files stay there and are never used. The test program USBTest is not installed,
 * and neither is anything of the older B2S_Drivers. */
typedef struct {
    const char *folder;  /* in "Mac OS Folder" */
    const char *name;
    const char *type;
    const char *pef;
    const char *pef_sha;
} ch_usb_file;

#define USB_FILES 6
static const ch_usb_file usb_files[USB_FILES] = {
    { "Hardware Support", "USBOHCIPlugIn", "ndrv", "USBOHCIPlugIn.pef",
      "e421affa5278ad37878e826d2706242e84ba327789a5d648a8097c13892e89af" },
    { "Hardware Support", "USBServer", "expt", "USBServer.pef",
      "d25fd090433232de1efebde4fcded20e7571320e8d3a268f6a2dc10ae62746ce" },
    { "Hardware Support", "USBStorage", "ndrv", "USBStorage.pef",
      "4745a54f3f31cde56f3aacb515c0c254a2cdbae836a682679954259a3fc4dac7" },
    { "Hardware Support", "USBKeyboard", "ndrv", "USBKeyboard.pef",
      "c9152e8ac29cfe651277a155f61348c2d29c452c531094ae4893f698c4c1f0cd" },
    { "Hardware Support", "USBMouse", "ndrv", "USBMouse.pef",
      "fd55e975c84eeb58a0ae47b812530fb45db5108bc71c6334dd1c1ad3cec5418c" },
    { "System Libraries", "USBLib", "maxb", "USBLib.pef",
      "8c9a53c1921a1599c4be4d5db3cbdd246ef6da408d57985ccb7e1846d795ff02" },
};

static void apply_usb_family_install(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                     const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    ch_buf pef[USB_FILES];
    uint32_t folder[USB_FILES], system, cr_dat, md_dat;
    size_t rec, i;

    (void)files;
    (void)n_files;
    system = ch_hcopy_child_folder(ct, 2, "Mac OS Folder");
    if (system == 0)
        ch_die("the disk has no \"Mac OS Folder\"");
    rec = ch_hcopy_folder_record(ct, system);
    cr_dat = ch_rd32(ct->p + rec + 10);
    md_dat = ch_rd32(ct->p + rec + 14);
    for (i = 0; i < USB_FILES; i++) { /* everything is checked before the first write */
        folder[i] = ch_hcopy_child_folder(ct, system, usb_files[i].folder);
        if (folder[i] == 0)
            ch_die("the disk has no \"%s\"", usb_files[i].folder);
        if (ch_hcopy_has_child(ct, folder[i], usb_files[i].name))
            ch_die("\"%s\" is already on the disk; refusing to install the USB family again", usb_files[i].name);
        read_own_pef(in, usb_files[i].pef, usb_files[i].pef_sha, &pef[i]);
    }
    for (i = 0; i < USB_FILES; i++) {
        ch_buf rsrc;

        ch_cfmapp_rsrc(usb_files[i].name, 1, 0, 0, &rsrc);
        add_program_file(work, v, folder[i], usb_files[i].name, usb_files[i].type, "maxx", &pef[i], &rsrc, cr_dat,
                         md_dat);
        ch_buf_free(&rsrc);
        ch_buf_free(&pef[i]);
    }
}

/* ------------------------------------------------------------------ palettes_unlock_ctable (F-74).
 * Palettes, ActivatePaletteCore: HLock on the device's color table (code+0x4778). When the palette's cached seed
 * is the table's and flag 0x2000 is clear, code+0x47C4 `b 0x49A8` skips the HUnlock at code+0x499C..0x49A4, so the
 * table stays locked and QuickDraw cannot enlarge it later (screen scrambled after 16 or 4 colors back to 256).
 * The branch now goes to code+0x499C. There r3 is loaded from 124(r1) (the table handle, stored before the
 * HLock) and r2 is the library's TOC (restored after the HLock; no call since). Same size, no catalog edit.
 * DEVIATION from D11E4. */
#define PALETTES_PATH ":System Libraries:Palettes"
#define PALETTES_IN_SHA256 "2f9ac20ed98456a2946d6cef42462b7e4c33985ca7913da158f00d49462c59fb"
#define PALETTES_OUT_SHA256 "0dd9e5b1560c872d88fa0b55e444f60d962e0e1ead4bf355e1333f3c7c6ae61b" /* the exact result */

static const uint8_t palettes_unlock_old[4] = { 0x48, 0x00, 0x01, 0xE4 }; /* b +0x1E4 (0x49A8) */
static const uint8_t palettes_unlock_new[4] = { 0x48, 0x00, 0x01, 0xD8 }; /* b +0x1D8 (0x499C) */

/* Patch the Palettes data fork *fork in place; dies on any other bytes, and on any other result. */
static void palettes_unlock_fork(ch_buf *fork, const char *sha_in, const char *sha_out)
{
    static const ch_site_patch ps[1] = { { 0x47C4u, palettes_unlock_old, palettes_unlock_new, 4 } };
    static const char *const sha_msg = "Palettes is not the known D11E4 original; refusing the patch";
    char sha[65];

    if (fork->len < 64)
        ch_die("%s", sha_msg);
    patch_sites_in_fork(fork, sha_in, sha_msg, "unexpected Palettes bytes at code+0x%x", ps, 1);
    ch_sha256_hex(fork->p, fork->len, sha);
    if (strcmp(sha, sha_out) != 0)
        ch_die("the Palettes result is not the expected bytes");
}

#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_palettes_unlock(ch_buf *fork, const char *sha_in_override, const char *sha_out_override)
{
    palettes_unlock_fork(fork, sha_in_override ? sha_in_override : PALETTES_IN_SHA256,
                         sha_out_override ? sha_out_override : PALETTES_OUT_SHA256);
}
#endif

static void apply_palettes_unlock_ctable(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in,
                                         const ch_hfs_file *files, size_t n_files, ch_buf *ct)
{
    const ch_hfs_file *ent = ch_hfs_find(files, n_files, PALETTES_PATH);
    ch_buf old;

    (void)in;
    (void)ct; /* same size: no catalog edit */
    ch_hfs_read_fork_buf(v, work, ent->d_exts, ent->d_lg_len, &old);
    palettes_unlock_fork(&old, PALETTES_IN_SHA256, PALETTES_OUT_SHA256);
    pad_to_physical(&old, ent->d_py_len, PALETTES_PATH);
    ch_hfs_write_fork(v, work, ent->d_exts, old.p, old.len);
    ch_buf_free(&old);
}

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
    { "aelib_coercion_fix", 0, apply_aelib_coercion_fix },
    { "mixedmode_zero_fill", 0, apply_mixedmode_zero_fill },
    { "textcommon_nil_out_guard", 0, apply_textcommon_nil_out_guard },
    { "menus_nil_out_guard", 0, apply_menus_nil_out_guard },
    { "menus_mdef0_menuproc", 0, apply_menus_mdef0_menuproc },
    { "menus_divider_leading_hyphen", 0, apply_menus_divider_leading_hyphen },
    { "memory_handle_check", 0, apply_memory_handle_check },
    { "patchesserver_nil_guard", 0, apply_patchesserver_nil_guard },
    { "patches_trap_hook", 0, apply_patches_trap_hook },
    { "qtdil_weak_import", 0, apply_qtdil_weak_import },
    { "dialogs_classic_focus", 0, apply_dialogs_classic_focus },
    { "quickdraw_gqg_guard", 0, apply_quickdraw_gqg_guard },
    { "navigation_default_location", 0, apply_navigation_default_location },
    { "navigation_putname_select", 0, apply_navigation_putname_select },
    { "fscommon_trash_closed_buffers", 0, apply_fscommon_trash_closed_buffers },
    { "fontobjects_keep_family_set", 0, apply_fontobjects_keep_family_set },
    { "interrupt_wrappers_full_context", 0, apply_interrupt_wrappers_full_context },
    { "inputdevices_name_from_record", 0, apply_inputdevices_name_from_record },
    { "devices_refnum0_badunit", 0, apply_devices_refnum0_badunit },
    { "devices_dctl_range", 0, apply_devices_dctl_range },
    { "coreresources_lang_check", 0, apply_coreresources_lang_check },
    { "fontobjects_fond_style_check", 0, apply_fontobjects_fond_style_check },
    { "chooser_no_appletalk", 0, apply_chooser_no_appletalk },
    { "aedatamodel_desc_check", 0, apply_aedatamodel_desc_check },
    { "finder_about_enable", 0, apply_finder_about_enable },
    { "coremenu_nilport_wmgr", 0, apply_coremenu_nilport_wmgr },
    { "interfacelib_newgestaltvalue", 0, apply_interfacelib_newgestaltvalue },
    { "draglib_tegethiliteregion", 0, apply_draglib_tegethiliteregion },
    { "soundbundle_queue_full_interrupts", 0, apply_soundbundle_queue_full_interrupts },
    { "menus_showmenu_once", 0, apply_menus_showmenu_once },
    { "commtoolbox_c_order_glue", 0, apply_commtoolbox_c_order_glue },
    { "memory_purge_debugger_and_memazerr", 0, apply_memory_purge_debugger_and_memazerr },
    { "files_getdiraccess_quiet_refusal", 0, apply_files_getdiraccess_quiet_refusal },
    { "fscommon_mapped_eof_growth", 0, apply_fscommon_mapped_eof_growth },
    { "coreresources_exact_length", 0, apply_coreresources_exact_length },
    { "appleeventslib_null_target", 0, apply_appleeventslib_null_target },
    { "coreresources_map_body_check", 0, apply_coreresources_map_body_check },
    { "fontobjects_directory_check", 0, apply_fontobjects_directory_check },
    { "patches_unimplemented_trap_set", 0, apply_patches_unimplemented_trap_set },
    { "lowmem_hwcfgflags", 0, apply_lowmem_hwcfgflags },
    { "appleeventslib_handler_result_sign", 0, apply_appleeventslib_handler_result_sign },
    { "emulator_ostrap_spelling_retry", 0, apply_emulator_ostrap_spelling_retry },
    { "patches_shared_record_copy", 0, apply_patches_shared_record_copy },
    { "windows_context_layer_type", 0, apply_windows_context_layer_type },
    { "windows_float_wdef_class", 0, apply_windows_float_wdef_class },
    { "resources_rejoin_chain_priority", 0, apply_resources_rejoin_chain_priority },
    { "privateinterfacelib_fragregisterfilelibs", 0, apply_privateinterfacelib_fragregisterfilelibs },
    { "appleeventslib_desc_info_owner", 0, apply_appleeventslib_desc_info_owner },
    { "resources_decompress_limits", 0, apply_resources_decompress_limits },
    { "finder_keep_start_folder", 0, apply_finder_keep_start_folder },
    { "fbufati_setsyncs_crtc", 0, apply_fbufati_setsyncs_crtc },
    { "menus_item_title_release", 0, apply_menus_item_title_release },
    { "gx_reset_public_entry_depth", 0, apply_gx_reset_public_entry_depth },
    { "nvram_heathrow_direct", 0, apply_nvram_heathrow_direct },
    { "files_async_record_release", 0, apply_files_async_record_release },
    { "displays_apply_saved_prefs", 0, apply_displays_apply_saved_prefs },
    { "quickdrawtext_narrow_glyphs", 0, apply_quickdrawtext_narrow_glyphs },
    { "theme_bw_picture_lists", 0, apply_theme_bw_picture_lists },
    { "appearancebundle_frame_rings", 0, apply_appearancebundle_frame_rings },
    { "systemprocess_one_finder", 0, apply_systemprocess_one_finder },
    { "power_family_install", 0, apply_power_family_install },
    { "sound_output_install", 0, apply_sound_output_install },
    { "sound_family_output_info", 0, apply_sound_family_output_info },
    { "sound_component_volume", 0, apply_sound_component_volume },
    /* system_menus_add (B4 difference C) is DEFERRED by the owner, 2026-12-20 ("Defer, keep it built"):
     * its HyperCard dialog path (AddColor dialogs, Color Tools stack) is not yet tested, so the golden
     * build does not run it. The function apply_system_menus_add and its unit-test hook
     * ch_stage4b_test_system_menus stay built; re-enable by restoring the line
     *   { "system_menus_add", 0, apply_system_menus_add },
     * between coremenu_nilport_wmgr and kernelcore_evnt_max. */
    { "kernelcore_evnt_max", 0, apply_kernelcore_evnt_max },
    { "kernelcore_msg_timer_cancel", 0, apply_kernelcore_msg_timer_cancel },
    { "early_pool_for_ceiling", 0, apply_early_pool_for_ceiling },
    { "gestalt_hardware_hook", 0, apply_gestalt_hardware_hook },
    { "block_storage_server", 0, apply_block_storage_server },
    { "add_vectors_file", 0, apply_add_vectors_file },
    { "add_gestalt_library", 0, apply_add_gestalt_library },
    { "add_keepsake", 0, apply_add_keepsake },
    { "sounds_monitors_install", 0, apply_sounds_monitors_install },
    { "quickdraw_clip_row_end", 0, apply_quickdraw_clip_row_end },
    { "quickdraw_16to32_left_out_dots", 0, apply_quickdraw_16to32_left_out_dots },
    { "shutdown_helper_install", 0, apply_shutdown_helper_install },
    { "finder_shutdown_asks", 0, apply_finder_shutdown_asks },
    { "disk_rest", 0, apply_disk_rest },
    { "files_allocate_count", 0, apply_files_allocate_count },
    { "components_connection_list", 0, apply_components_connection_list },
    { "components_moved_table", 0, apply_components_moved_table },
    { "components_moved_instances", 0, apply_components_moved_instances },
    { "sound_shared_output", 0, apply_sound_shared_output },
    { "sound_output_rate", 0, apply_sound_output_rate },
    { "sound_input_install", 0, apply_sound_input_install },
    { "sleep_helper_install", 0, apply_sleep_helper_install },
    { "finder_sleep_item", 0, apply_finder_sleep_item },
    { "energy_install", 0, apply_energy_install },
    { "hfsfs_busy_unmount_mark", 0, apply_hfsfs_busy_unmount_mark },
    { "lists_missing_cell_length", 0, apply_lists_missing_cell_length },
    { "resources_map_changed", 0, apply_resources_map_changed },
    { "coreresources_tree_links", 0, apply_coreresources_tree_links },
    { "resources_renamed_lookup", 0, apply_resources_renamed_lookup },
    { "lists_last_click_glue", 0, apply_lists_last_click_glue },
    { "intermediatelibs_struct_results", 0, apply_intermediatelibs_struct_results },
    { "quicktime_library_install", 0, apply_quicktime_library_install },
    { "psmotherboard_gc_bat_supervisor", 1, apply_psmotherboard_gc_bat_supervisor },
    { "placeholder_panels_install", 0, apply_placeholder_panels_install },
    { "small_panels_install", 0, apply_small_panels_install },
    { "apple_menu_control_panels_alias", 0, apply_apple_menu_control_panels_alias },
    { "aedatamodel_list_coercion", 0, apply_aedatamodel_list_coercion },
    { "finder_resolve_alias_tokens", 0, apply_finder_resolve_alias_tokens },
    { "finder_apple_menu_doc_to_finder", 0, apply_finder_apple_menu_doc_to_finder },
    { "finder_apple_menu_folder_alias_submenu", 0, apply_finder_apple_menu_folder_alias_submenu },
    { "hfsfs_gone_disk_unmount", 0, apply_hfsfs_gone_disk_unmount },
    { "inputdevices_removed_ends_plugin", 0, apply_inputdevices_removed_ends_plugin },
    { "fscommon_failed_read_releases", 0, apply_fscommon_failed_read_releases },
    { "hfsfs_gone_disk_close", 0, apply_hfsfs_gone_disk_close },
    { "hfsfs_exchange_drops_cache", 0, apply_hfsfs_exchange_drops_cache },
    { "hfsfs_exchange_moves_extents", 0, apply_hfsfs_exchange_moves_extents },
    { "themes_default_menu_scroll_arrows", 0, apply_themes_default_menu_scroll_arrows },
    { "old_monitors_panel_remove", 0, apply_old_monitors_panel_remove },
    { "usb_family_install", 0, apply_usb_family_install },
    { "palettes_unlock_ctable", 0, apply_palettes_unlock_ctable },
    { "start_library_install", 0, apply_start_library_install },
    { "shutdown_warning_install", 0, apply_shutdown_warning_install },
    { "navigation_documents_folder", 0, apply_navigation_documents_folder },
    { "nvram_server_read_reply", 0, apply_nvram_server_read_reply },
    { "gx_window_clip_follows_visrgn", 0, apply_gx_window_clip_follows_visrgn },
};
static const size_t ch_stage4b_ops_n = sizeof ch_stage4b_ops / sizeof ch_stage4b_ops[0];

/* Single dispatch loop shared by the production path (ch_stage4b_apply) and the moved-file test
 * hook, so the test exercises the real op dispatch instead of a copy (Claude ruling 2026-12-14
 * 19:05). Runs the ported stage-4b+ ops in reference order. Returns 1 if it stopped early at a
 * not-yet-ported op (that op is NOT run), 0 if every applicable op ran. *op advances by one per op
 * actually run. print_sha: 1 emits the per-op "OP nn name sha256" checkpoint line (production);
 * 0 produces no output (test hook). */
#ifdef GOLDENPATCH_RSRC_TEST
void ch_stage4b_test_run_op(const char *name, ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in)
{
    size_t i, n_files;
    ch_buf ct;
    ch_hfs_file *files = NULL;

    for (i = 0; i < ch_stage4b_ops_n && strcmp(ch_stage4b_ops[i].name, name) != 0; i++)
        ;
    if (i == ch_stage4b_ops_n)
        ch_die("no operation %s", name);
    ch_buf_init(&ct);
    ch_hfs_read_fork_buf(v, work, v->ct_exts, v->ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    ch_stage4b_ops[i].fn(work, v, in, files, n_files, &ct);
    ch_hfs_free_catalog(files, n_files);
    ch_buf_free(&ct);
}
#endif

static int stage4b_run(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in, int *op, int print_sha)
{
    size_t i;
    char sha[65];
    (void)apply_system_menus_add; /* deferred op (see the table): kept referenced, not run */
    for (i = 0; i < ch_stage4b_ops_n; i++) {
        const ch_stage4b_op *o = &ch_stage4b_ops[i];
        ch_buf ct;
        ch_hfs_file *files = NULL;
        size_t n_files;
        if (o->gossamer_only && !in->gossamer)
            continue; /* gated op: no checkpoint line when it does not apply */
        if (in->end_user && o->fn == apply_early_pool_for_ceiling && in->ram_ceiling_mb <= 256)
            continue; /* frozen `if ceiling > 256`: only end-user builds go below the default */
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

/* The files ops 48-50 add (paths as ch_hfs_find resolves them), for the moved-file comparison. */
const char *const ch_stage4b_test_added_files[] = {
    ":System Libraries:68kEnvironment:" BLUE_BOX_VECTORS_LIB,
    ":System Libraries:" GESTALT_HARDWARE_LIB,
    ":Mac OS Folder:Preferences:ColorSync\xE2\x84\xA2 Profiles:" KEEPSAKE_NAME,
    ":Mac OS Folder:Control Panels:" PANEL_NAME,
    ":Mac OS Folder:Extensions:" PANEL_STARTUP_NAME,
    ":Mac OS Folder:Control Panels:" ENERGY_NAME,
    ":Mac OS Folder:" SHUTDOWN_HELPER_NAME,
    ":Mac OS Folder:" RESTART_HELPER_NAME,
    ":Mac OS Folder:" SLEEP_HELPER_NAME,
    ":Mac OS Folder:" SHUTDOWN_WARNING_NAME,
    /* placeholder_panels_install, in the table's order */
    ":Mac OS Folder:Control Panels:File Sharing",
    ":Mac OS Folder:Control Panels:Apple Menu Options",
    ":Mac OS Folder:Control Panels:CloseView",
    ":Mac OS Folder:Control Panels:Control Strip",
    ":Mac OS Folder:Control Panels:Easy Access",
    ":Mac OS Folder:Control Panels:File Exchange",
    ":Mac OS Folder:Control Panels:FontSync",
    ":Mac OS Folder:Control Panels:Internet",
    ":Mac OS Folder:Control Panels:Keychain Access",
    ":Mac OS Folder:Control Panels:Location Manager",
    ":Mac OS Folder:Control Panels:Multiple Users",
    ":Mac OS Folder:Control Panels:Numbers",
    ":Mac OS Folder:Control Panels:Software Update",
    ":Mac OS Folder:Control Panels:Startup Disk",
    ":Mac OS Folder:Control Panels:TCP/IP",
    ":Mac OS Folder:Control Panels:Text",
    ":Mac OS Folder:Control Panels:USB Printer Sharing",
    ":Mac OS Folder:Control Panels:Speech",
    ":Mac OS Folder:Control Panels:QuickTime\xE2\x84\xA2 Settings",
    ":Mac OS Folder:Control Panels:Modem",
    ":Mac OS Folder:Control Panels:Remote Access",
    ":Mac OS Folder:Control Panels:DialAssist",
    ":Mac OS Folder:Control Panels:Web Sharing",
    /* small_panels_install */
    ":Mac OS Folder:Control Panels:Extensions Manager",
    ":Mac OS Folder:Control Panels:Mouse",
    ":Mac OS Folder:Control Panels:General Controls",
    ":Mac OS Folder:Control Panels:Launcher",
    ":Mac OS Folder:Control Panels:ColorSync",
    ":Mac OS Folder:Control Panels:Date & Time",
    ":Mac OS Folder:Control Panels:Keyboard",
    ":Mac OS Folder:Control Panels:Memory",
    ":Mac OS Folder:Control Panels:File Synchronization",
    ":Mac OS Folder:Control Panels:Appearance",
    ":Mac OS Folder:Control Panels:Map",
    /* apple_menu_control_panels_alias */
    ":Mac OS Folder:Apple Menu Items:Control Panels",
    /* usb_family_install */
    ":Mac OS Folder:Hardware Support:USBOHCIPlugIn",
    ":Mac OS Folder:Hardware Support:USBServer",
    ":Mac OS Folder:Hardware Support:USBStorage",
    ":Mac OS Folder:Hardware Support:USBKeyboard",
    ":Mac OS Folder:Hardware Support:USBMouse",
    ":Mac OS Folder:System Libraries:USBLib",
};
const size_t ch_stage4b_test_n_added_files =
    sizeof ch_stage4b_test_added_files / sizeof ch_stage4b_test_added_files[0];
#endif /* GOLDENPATCH_MOVED_TEST */
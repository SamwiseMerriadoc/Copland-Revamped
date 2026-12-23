/*
 * test_goldenpatch_partial_cleanup.c — .partial-survival CTest for goldenpatch's staging copy.
 *
 * Claude 2026-12-15 08:50 item 4: goldenpatch stages its geometry copy as <dst>.partial next to
 * the output image (portability batch: no /tmp, no getpid) and must remove it on EVERY exit path.
 * Until ops 48-50 were ported the fail-loud "not yet ported" stop exercised the die path; with the
 * full op list ported (Claude 2026-12-15) the test runs two cases instead:
 *
 *  1. success: the real goldenpatch (pm mode) on the real B2 asset must exit 0, print every
 *     numbered op (58 "OP " lines), write the output image, leave no .partial, and end with the
 *     pinned pm7500 golden hash on its FINAL line (the frozen Python's output up to 2026-12-16, ADR-0009 Phase 3:
 *     this is also the end-to-end equivalence check on every `make check`);
 *  2. die after staging: the same run on a copy of the asset with one byte of ProcessServer's data
 *     fork flipped must die at the ProcessServer hash guard (stage 4b, after the .partial is
 *     written and before the output image is), print at least one "OP " line (so the absence of a
 *     .partial is not a vacuous pass), and leave neither <dst>.partial nor <dst>.
 *
 * argv: [1] goldenpatch exe  [2] B2 source asset  [3] work dir (build tree)  [4] PEF config dir.
 * Portable C99: _popen/_pclose on Windows. Needs the B2 source asset (assets/ is .gitignore'd),
 * so CTest registers it only when the asset exists. The corrupted copy (126 MB) is written to the
 * work dir in the build tree, never /tmp, and removed at the end.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
# define gp_popen(cmd, mode)  _popen(cmd, mode)
# define gp_pclose(f)         _pclose(f)
#else
# define gp_popen(cmd, mode)  popen(cmd, mode)
# define gp_pclose(f)         pclose(f)
#endif

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"

/* The pm7500 golden hash, re-pinned at the B4 batch-2a promotion (2026-12-19): three library
 * fixes the frozen Python never had (F-31 devices_dctl_range, F-33 coreresources_lang_check,
 * F-34 fontobjects_fond_style_check) make 53 numbered ops and the promoted golden 86635e03…;
 * full CST PASS on pm7500, pmg3dt and pm7100. Before: 96f4614d… / 52 ops (batch 1, the same
 * evening, kept as *.pre_b4b2a.img); 02ecfbb1… / 50 ops (FBB-12 promotion, 2026-12-16; frozen
 * b2s_golden_patcher.py output, kept as *.pre_b4b1.img). */
/* 2026-12-20: F-30 chooser_no_appletalk is op 54 (pin c7ab1b36…); the Finder menu title Piedmont -> Appalachia (B4 codename) then moved it to faa712fc…. The promotion is
 * pending (the golden on disk is still 86635e03… until the full CST x3 pass).
 * 2026-12-20: op 55 catalog_clear_start_blocks (filStBlk/filRStBlk cleared in every catalog file
 * record, the last step) moves the FINAL hash from faa712fc… to c08bf850….
 * 2026-12-20: aedatamodel_desc_check (F-32, after chooser_no_appletalk; 56 numbered ops in all)
 * moves it from c08bf850… to 5d17c0be…; promotion pending the full CST x3.
 * 2026-12-20: finder_about_enable, coremenu_nilport_wmgr and system_menus_add (B4 batch 2: About item,
 * HyperCard nil port and System menus, after aedatamodel_desc_check; 59 numbered ops) move it from
 * 5d17c0be… to b80a1fce…; promotion pending the full CST x3.
 * 2026-12-20: the canonical 68kExceptionVectors.pef moves to FBB-13 (aab5f07d…, 23,712 B) and the
 * FINAL hash from b80a1fce… to 90d2c54b… (59 ops unchanged); promotion pending the full CST x3.
 * 2026-12-20: F-32 widened to 8 guard sites (aedatamodel_desc_check, sites C1..C6; 59 ops unchanged):
 * 90d2c54b… to eb1181b7…; promotion pending the full CST x3.
 * 2026-12-20 (later): site C7 (AEConvertDescToAppleEvent, the target descriptor; sweep after the eight-site run):
 * eb1181b7… to 1e6d1424…; promotion pending the full CST x3.
 * 2026-12-20 (owner "Defer, keep it built"): system_menus_add left out of the golden build (58 ops); FINAL hash 1e6d1424… to the value below; promotion pending the full CST x3.
 * 2026-12-20 19:57: PROMOTED after full CST x3 and WS-R x3; the golden on disk is now this value (the
 * previous golden 86635e03… is kept as *.pre_b4b2.img).
 * 2026-12-20: batch 3 Part A (interfacelib_newgestaltvalue, draglib_tegethiliteregion; 60 numbered ops) moves the
 * FINAL hash from 76b242e7… to the value below; promotion pending the full CST x3 (the golden on disk is still
 * 76b242e7…).
 * 2026-12-20: batch 3 Part B, BlockStorageServer 12 site fixes (canonical 6432923d…, 37,280 B): FINAL hash from
 * a3c94db3… to c0bba668….
 * 2026-12-20: FBB-18 menus_divider_leading_hyphen (owner fix A; Menus item text beginning with a hyphen is a divider,
 * 61 numbered ops): FINAL hash from c0bba668… to the value below; promotion pending the full CST x3.
 * 2026-12-21 03:23: PROMOTED after full CST x3 and WS-R x3; the golden on disk is now this value (the
 * previous golden 76b242e7… is kept as *.pre_b4b3.img).
 * 2026-12-21: FBB-16/17/15 (soundbundle_queue_full_interrupts, menus_showmenu_once, commtoolbox_c_order_glue; 64 numbered
 * ops): FINAL hash from 78069901… to the value below (as the test run produced it on the scratch image); the golden
 * was promoted to this value on 2026-12-21 (B4 batch 4) after CST x3 + WS-R x3.
 * 2026-12-21: batch 5, FBB-19 fix C + memAZErr -113 (memory_purge_debugger_and_memazerr; 65 numbered ops):
 * FINAL hash from 460e1f16… (batch 4, the golden on disk) to the value below (as the test run produced it on the
 * scratch image); the golden was promoted to this value on 2026-12-21 20:36 (B4 batch 5) after CST x3 + WS-R x3
 * (the previous golden 460e1f16… is kept as *.pre_b4b5.img).
 * 2026-12-21: F-39 (files_getdiraccess_enable; 66 numbered ops): FINAL hash from 1a2dc286… (batch 5, the golden on disk) to the value below (as the test run produced it on the
 * scratch image); the golden was promoted to this value on 2026-12-21 23:31 (B4 batch 6) after CST x3 + WS-R x3
 * (the previous golden 1a2dc286… is kept as *.pre_b4b6.img).
 * 2026-12-21: batch 7, FBB-20 (fscommon_mapped_eof_growth, coreresources_exact_length) and F-40
 * (appleeventslib_null_target; 69 numbered ops): FINAL hash from 6c128f5b… (batch 6, the golden on disk) to the value
 * below (as goldenpatch produced it on a scratch image); the golden was promoted to this value on 2026-12-22 02:19
 * (B4 batch 7) after the gate (the previous golden 6c128f5b… is kept as *.pre_b4b7.img).
 * 2026-12-22: batch 8, F-35/F-36 (coreresources_map_body_check), F-37 (fontobjects_directory_check) and FBB-14
 * (patches_unimplemented_trap_set) and lowmem_hwcfgflags (73 numbered ops): FINAL hash from 6f0e4e59… (batch 7) to the
 * value below (as goldenpatch produced it on a scratch image); promoted 2026-12-22 (B4 batch 8).
 * 2026-12-22 (B4 batch 9): appleeventslib_handler_result_sign (74 numbered ops): FINAL hash from 21bbbf5e… to the
 * value below (as goldenpatch produced it on a scratch image); promoted 2026-12-22 08:00 (B4 batch 9).
 * 2026-12-22 (B4 batch 10): FBB-22 (_OSDispatch descriptor in 68kExceptionVectors), FBB-23
 * (emulator_ostrap_spelling_retry) and F-39 decision A (files_getdiraccess_quiet_refusal replaces the op of batch 6),
 * with patches_shared_record_copy (FBB-22; 76 numbered ops): FINAL hash from e90a158b… (B4 batch 9) to the value below (as goldenpatch produced it on a
 * scratch image); promoted 2026-12-22 13:20 (B4 batch 10).
 * 2026-12-22 (B4 batch 11): windows_context_layer_type (F-41), windows_float_wdef_class (F-45),
 * resources_rejoin_chain_priority (F-42), privateinterfacelib_fragregisterfilelibs (F-43) and
 * appleeventslib_desc_info_owner (F-44 step 1), resources_decompress_limits (F-38) and
 * finder_keep_start_folder, F-46 (83 numbered ops):
 * FINAL hash from 93b7166b… (B4 batch 10) to the value below (as goldenpatch produced it on a scratch image);
 * promoted 2026-12-22 17:04 (B4 batch 11).
 * 2026-12-22: fbufati_setsyncs_crtc, menus_item_title_release, gx_reset_public_entry_depth, nvram_heathrow_direct, files_async_record_release, displays_apply_saved_prefs, quickdrawtext_narrow_glyphs, theme_bw_picture_lists and appearancebundle_frame_rings (92 numbered ops): FINAL hash from 6bf1206f…
 * (B4 batch 11) to 32cc5657… (as goldenpatch produced it on a scratch image).
 * 2026-12-22: sound_family_output_info and sound_component_volume (94 numbered ops): FINAL hash from
 * 32cc5657… to 8aa92205… (B4 batch 12 merge).
 * 2026-12-22: power_family_install, sound_output_install and sounds_monitors_install (97 numbered ops): FINAL
 * hash from 8aa92205… to a65f04e1….
 * 2026-12-22: systemprocess_one_finder, F-55 (98 numbered ops): FINAL hash from a65f04e1… to the value below; not
 * yet promoted.
 * 2026-12-22: quickdraw_clip_row_end, F-59 (99 numbered ops): FINAL hash from c8dacc91… to the value below; not
 * yet promoted.
 * 2026-12-23: shutdown_helper_install and finder_shutdown_asks, F-58 (101 numbered ops): FINAL hash from 329aec5d…
 * to 376a97f8…; a candidate, not yet tried on a machine.
 * 2026-12-23: quickdraw_16to32_left_out_dots, no failure number yet (102 numbered ops): FINAL hash from 376a97f8…
 * to cd64008d…; not yet promoted.
 * 2026-12-23: ShutdownHelper.pef puts 'inte' = 'alwi' on its Apple events, F-58 (102 numbered ops, unchanged):
 * FINAL hash from cd64008d… to c242710d…; a candidate, not yet promoted.
 * 2026-12-23: ShutdownHelper.pef waits without a time limit for a program that takes high-level events and has been
 * in front, F-58 (102 numbered ops, unchanged): FINAL hash from c242710d… to the value below, promoted
 * 2026-12-23 09:18 (B4 batch 13). */
#define PM7500_GOLDEN_SHA256 "f9d2fe16625e594729c06b9efde2c23cb107cf190bed763a67b4efc2697234d7"
#define PM7500_OPS 102

static int file_exists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fclose(f);
    return 1;
}

/* Run goldenpatch on src -> out; returns its exit status, counts OP lines and keeps the FINAL hash. */
static int run_goldenpatch(const char *exe, const char *src, const char *out, const char *pefdir,
                           int *op_lines, char final_sha[65])
{
    char cmd[4096], line[512];
    FILE *p;
    *op_lines = 0;
    final_sha[0] = 0;
    snprintf(cmd, sizeof cmd,
             "\"%s\" --src \"%s\" --out \"%s\" --finder-menu-title Appalachia --classic-compat "
             "--blue-box-68k-vectors \"%s/68kExceptionVectors.pef\" "
             "--gestalt-hardware \"%s/GestaltHardware.pef\" "
             "--block-storage-server \"%s/BlockStorageServer.pef\" --system-files \"%s\"",
             exe, src, out, pefdir, pefdir, pefdir, pefdir);
    /* stdout is captured (the OP lines); stderr flows through to the CTest log. */
    p = gp_popen(cmd, "r");
    if (!p) {
        fprintf(stderr, "FAIL: cannot run goldenpatch: %s\n", cmd);
        exit(2);
    }
    while (fgets(line, sizeof line, p) != NULL) {
        if (strncmp(line, "OP ", 3) == 0)
            (*op_lines)++;
        else if (strncmp(line, "FINAL ", 6) == 0 && strlen(line) >= 6 + 64) {
            memcpy(final_sha, line + 6, 64);
            final_sha[64] = 0;
        }
    }
    return gp_pclose(p);
}

/* Copy the asset to dst with one byte of ProcessServer's data fork flipped. */
static void write_corrupt_copy(const char *asset, const char *dst)
{
    ch_hfs v;
    ch_hfs_file *files = NULL;
    size_t n;
    const ch_hfs_file *ps;
    ch_buf img;
    uint64_t at;
    ch_hfs_open(asset, &v);
    n = ch_hfs_catalog(&v, &files);
    ps = ch_hfs_find(files, n, ":Server Libraries:ProcessServer");
    if (ps->d_exts[1] == 0 || ps->d_lg_len <= 64)
        ch_die("ProcessServer has no data fork to corrupt");
    at = v.ab_base + (uint64_t)ps->d_exts[0] * v.dr_al_blk_siz + 64;
    ch_hfs_free_catalog(files, n);
    ch_hfs_close(&v);
    if (ch_read_file(asset, &img) != 0)
        ch_die("cannot read %s", asset);
    if (at >= img.len)
        ch_die("ProcessServer data fork is past the end of the asset");
    img.p[at] ^= 0xFF;
    if (ch_write_file(dst, img.p, img.len) != 0)
        ch_die("cannot write %s", dst);
    ch_buf_free(&img);
}

int main(int argc, char **argv)
{
    const char *exe, *asset, *workdir, *pefdir;
    char *out_img, *partial, *bad_src, final_sha[65];
    int rc, op_lines, failures = 0;

    ch_set_progname("test_goldenpatch_partial_cleanup");
    if (argc != 5) {
        fprintf(stderr,
                "usage: %s <goldenpatch exe> <B2 asset> <work dir> <PEF config dir>\n", argv[0]);
        return 2;
    }
    exe = argv[1];
    asset = argv[2];
    workdir = argv[3];
    pefdir = argv[4];

    if (ch_mkdirs(workdir) != 0) {
        fprintf(stderr, "FAIL: cannot create work dir: %s\n", workdir);
        return 2;
    }
    out_img = ch_path_join(workdir, "golden.img");
    partial = ch_path_join(workdir, "golden.img.partial");
    bad_src = ch_path_join(workdir, "source_processserver_flipped.img");
    /* Clear any residue from a previous run so the assertions below cannot pass on stale state. */
    remove(out_img);
    remove(partial);
    remove(bad_src);

    /* case 1: success */
    rc = run_goldenpatch(exe, asset, out_img, pefdir, &op_lines, final_sha);
    if (rc != 0) {
        fprintf(stderr, "FAIL: success run exited %d\n", rc);
        failures++;
    }
    if (op_lines != PM7500_OPS) {
        fprintf(stderr, "FAIL: success run printed %d OP lines, expected %d\n", op_lines, PM7500_OPS);
        failures++;
    }
    if (strcmp(final_sha, PM7500_GOLDEN_SHA256) != 0) {
        fprintf(stderr, "FAIL: FINAL %s != pinned golden %s\n", final_sha[0] ? final_sha : "(none)",
                PM7500_GOLDEN_SHA256);
        failures++;
    }
    if (!file_exists(out_img)) {
        fprintf(stderr, "FAIL: success run wrote no output image: %s\n", out_img);
        failures++;
    }
    if (file_exists(partial)) {
        fprintf(stderr, "FAIL: staging copy survived the success run: %s\n", partial);
        failures++;
    }
    if (!failures)
        printf("PASS (success): exit 0, %d OP lines, FINAL = pinned golden, output written, no .partial\n",
               op_lines);
    remove(out_img);
    remove(partial);

    /* case 2: die after staging */
    write_corrupt_copy(asset, bad_src);
    {
        int before = failures;
        rc = run_goldenpatch(exe, bad_src, out_img, pefdir, &op_lines, final_sha);
        if (rc == 0) {
            fprintf(stderr, "FAIL: corrupted-source run exited 0; the ProcessServer guard did not stop it\n");
            failures++;
        }
        if (op_lines == 0) {
            fprintf(stderr, "FAIL: no OP lines on stdout; the run never reached the ops, so the "
                            "no-.partial assertions below would be vacuous\n");
            failures++;
        }
        if (file_exists(partial)) {
            fprintf(stderr, "FAIL: staging copy survived the die path: %s\n", partial);
            failures++;
        }
        if (file_exists(out_img)) {
            fprintf(stderr, "FAIL: output image written despite the die path: %s\n", out_img);
            failures++;
        }
        if (failures == before)
            printf("PASS (die after staging): rc %d, %d OP lines, no %s and no %s\n", rc, op_lines,
                   partial, out_img);
    }

    if (failures)
        printf("FAILED: %d assertion(s)\n", failures);

    remove(out_img);
    remove(partial);
    remove(bad_src);
    free(out_img);
    free(partial);
    free(bad_src);
    return failures ? 1 : 0;
}

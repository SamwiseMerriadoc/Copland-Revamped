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
 * argv: [1] goldenpatch exe  [2] B2 source asset  [3] work dir (build tree)  [4] PEF config dir
 *       [5] D11E4's "Optional Pieces/QuickTimeLib" (--quicktime-library).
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
 * 2026-12-23: quickdraw_16to32_left_out_dots, F-61 (102 numbered ops): FINAL hash from 376a97f8…
 * to cd64008d….
 * 2026-12-23: ShutdownHelper.pef puts 'inte' = 'alwi' on its Apple events, F-58 (102 numbered ops, unchanged):
 * FINAL hash from cd64008d… to c242710d…; a candidate, not yet promoted.
 * 2026-12-23: ShutdownHelper.pef waits without a time limit for a program that takes high-level events and has been
 * in front, F-58 (102 numbered ops, unchanged): FINAL hash from c242710d… to f9d2fe16…, promoted
 * 2026-12-23 09:18 (B4 batch 13).
 * 2026-12-23: disk_rest, B4 batch 14, with the PowerServer that goes with it (103 numbered ops): FINAL hash from
 * f9d2fe16… to the value below; not yet promoted.
 * 2026-12-23: BSDiskRest.pef answers a flush for a resting disk without waking it (103 numbered ops, unchanged):
 * FINAL hash from 1f2a54fe… to the value below; not yet promoted.
 * 2026-12-23: BSDiskRest.pef takes a flush out of the disk's usage count and waits out a stop before it answers
 * one (103 numbered ops, unchanged): FINAL hash from 1d12bb06… to the value below; not yet promoted.
 * 2026-12-23: files_allocate_count, Allocate slack count (104 numbered ops): FINAL hash from 06aa747e… to the
 * value below; not yet promoted.
 * 2026-12-23: components_connection_list and sound_shared_output (106 numbered ops): FINAL hash from d90bf4d3…
 * to the value below; not yet promoted.
 * 2026-12-23: PowerServer.pef gained light sleep (106 numbered ops, unchanged): FINAL hash from cd340733… to the
 * value below; not yet promoted.
 * 2026-12-23: sleep_helper_install and finder_sleep_item, B4 batch 14 (108 numbered ops): FINAL hash from
 * 2048d641… to a9d93a78….
 * 2026-12-23: energy_install, with "Control Panels Startup" in place of "Sounds & Monitors Startup" (109 numbered
 * ops): FINAL hash to the value below; a candidate, not yet promoted.
 * 2026-12-23: finder_sleep_item moved to the menu item's command 'lkws' (109 numbered ops, unchanged): FINAL hash
 * from 92db19b8… to the value below; a candidate, not yet promoted.
 * 2026-12-23: Power.pef and PowerServer.pef, a request that never returned (109 numbered ops, unchanged): FINAL
 * hash from 90e44c43… to the value below; a candidate, not yet promoted.
 * 2026-12-23: sound_shared_output also loads the converters and leaves resource files alone (109 numbered ops,
 * unchanged): FINAL hash from fe757ed5… to the value below; a candidate, not yet promoted.
 * 2026-12-23: sound_output_rate, 44.1 kHz output, with the sound driver, panel and start-up program that go with
 * it (110 numbered ops): FINAL hash from 01bfc58a… to 487c4f9b…; a candidate, not yet promoted.
 * 2026-12-23: batch 13's last ShutdownHelper.pef under all of these, and BlockStorageServer.pef, plug and play
 * slices 1 and 2 (a device that goes away; 110 numbered ops, unchanged): FINAL hash to the value below (gossamer 0b5ae23a…, pm7100 6a9ba4d5…); a
 * candidate, not yet promoted.
 * 2026-12-23: ControlPanelsStartup.pef sets the Energy starting times (110 numbered ops, unchanged): FINAL hash
 * from 928bfb5d… to the value below; a candidate, not yet promoted.
 * 2026-12-23: Energy.pef starts a ticked box at a fresh Copland's time (110 numbered ops, unchanged): FINAL hash from
 * a4e8d9a7… to the value below; a candidate, not yet promoted.
 * 2026-12-23: sound_output_rate reaches the shared output and keeps unknown selectors from the mixer (110 numbered
 * ops, unchanged): FINAL hash from d7b82294… to the value below.
 * 2026-12-23: hfsfs_busy_unmount_mark, F-54 (111 numbered ops): FINAL hash from 15f1f993… to 52aaec98….
 * 2026-12-23: lists_missing_cell_length, F-67 (112 numbered ops): FINAL hash from 52aaec98… to 502c0192….
 * 2026-12-23: resources_map_changed, F-66 (113 numbered ops): FINAL hash from 502c0192… to 881e494f….
 * 2026-12-23: coreresources_tree_links and resources_renamed_lookup, F-68 (two more ops).
 * 2026-12-23: ShutdownHelper.pef, Cancel ends Shut Down and Restart, and skips windows whose program cannot be
 * read (op count unchanged).
 * 2026-12-23: lists_last_click_glue and intermediatelibs_struct_results, FBB-24 (two more ops).
 * 2026-12-23: batches 14 and 15 merged: FINAL hash a54908ed….
 * 2026-12-23: 68kExceptionVectors.pef leaves a current port that lies in a quitting program's released stack
 * (FBB-11 addendum; op count unchanged): FINAL hash from a54908ed… to f5bff485….
 * 2026-12-23: quicktime_library_install and the 68kExceptionVectors that leaves the QuickTime traps alone, item L14
 * (one more op): FINAL hash from f5bff485… to the value below; a candidate, not yet promoted.
 * 2026-12-23: placeholder_panels_install, the 23 placeholder control panels (one more op).
 * 2026-12-23: aedatamodel_list_coercion (one more op; 120 OP lines): B4 batch 16 candidate, not yet promoted.
 * 2026-12-24: finder_resolve_alias_tokens, F-70 (one more op; 121 OP lines): FINAL hash from 0cea8d77… to the value below (gossamer 74c5c365…, pm7100 7491de33…); a candidate,
 * not yet promoted.
 * 2026-12-24: batch 16 candidate with F-70's finder_resolve_alias_tokens, plug and play slice 3 (four ops) and
 * sound recording (sound_input_install): 126 OP lines; not yet promoted.
 * 2026-12-24: finder_apple_menu_doc_to_finder (one more op; 127 OP lines): the value below; not yet promoted.
 * 2026-12-24: B4 batch 16 promoted (05:17).
 * 2026-12-24: SoundsMonitors.pef of the "Arrange" page candidate (same 127 ops as batch 16),
 * not promoted. The goldens in assets/ keep the batch 16 hash until then.
 * 2026-12-24: SoundsMonitors.pef with the level meter repair (same 127 ops as batch 16): the value below;
 * not promoted.
 * 2026-12-24: small_panels_install, the nine control panels, and their ControlPanelsStartup.pef (one more op;
 * 128 OP lines): the value below; not promoted.
 * 2026-12-24: B4 batch 17 promoted (10:58).
 * 2026-12-24: kernelcore_msg_timer_cancel, failure F-71 (one more op; 129 OP lines).
 * 2026-12-24: SoundInput.pef with the recording window of SndRecord and SndRecordToFile (no more ops).
 * 2026-12-24: apple_menu_control_panels_alias, the "Control Panels" entry of the Apple menu (one more op; 130 OP lines).
 * 2026-12-24: finder_apple_menu_folder_alias_submenu, a folder alias in Apple Menu Items is a submenu (one more op; 131 OP lines).
 * 2026-12-24: SoundsMonitors.pef without the start-up screen pop-up (no more ops).
 * 2026-12-24: themes_default_menu_scroll_arrows, the scroll arrow of a long menu in "Default Theme" (one more op; 132 OP lines).
 * 2026-12-24: appmenu_options_install and finder_recent_items, Recent Items and "Apple Menu Options" (two more ops;
 *             135 OP lines).
 * 2026-12-24: old_monitors_panel_remove, Apple's retired Monitors panel off the disk (one more op; 133 OP lines): the value
 * of batch 18 then.
 * 2026-12-24: SoundInput.pef writes a recording into a file with PBWriteAsync from a buffer (no more ops): the value
 * then, the golden of B4 batch 18, promoted 2026-12-24 (18:06).
 * 2026-12-24: B4 batch 19, nine more ops (142 OP lines): usb_family_install, palettes_unlock_ctable (F-74),
 * start_library_install, shutdown_warning_install, navigation_documents_folder, nvram_server_read_reply and
 * gx_window_clip_follows_visrgn (F-72),
 * components_moved_table and components_moved_instances (F-75), with the new ControlPanelsStartup.pef, ShutdownHelper.pef and SoundInput.pef:
 * (a first value, before the two exchange operations).
 * 2026-12-25: batch 19 with hfsfs_exchange_drops_cache (F-76), hfsfs_exchange_moves_extents (F-77) and the new
 * FileSyncPanel.pef (144 OP lines): the value below; not promoted.
 * 2026-12-25: B4 batch 20 (batch 19 with F-73, F-78, the F-77 follow-up and the batch 20 settings work; 172 OP
 * lines); then the fourteen control-panel PEFs that follow the theme (B4 list 2.18; no more ops): the value
 * below; not promoted. Then "Sounds & Monitors", "Energy" and the placeholder panels answer the quit event
 * (no more ops); then "Memory" with the restart note (no more ops); then theming_studio_install (173 OP
 * lines) and the new QuickTimePanel.pef and ControlStripDisplay.pef; then the review repairs (RAM disk server and
 * library, the mail account, held Return in Theming Studio; no more ops): the value below; not promoted.
 * 2026-12-25: with appleevents_resend_keeps_reply (174 OP lines) and the Control Strip helper Display Manager
 * aware (F-81): the value below, the golden of B4 batch 20.
 * F-82: synchronization_waiter_leave makes 175 OP lines.
 * Then numbers_panel_install and euro_fonts_install (177 OP lines).
 * Then pc_volumes_install with the new BSPCPar.pef (178 OP lines).
 * Then system_machine_names (179 OP lines), before euro_fonts_install.
 * Then viewer_install (180 OP lines).
 * The assembled batch 21 candidate (all parts, TM-2 and "Revamped Copper" last; 182 OP lines), not promoted: the
 * value below (fc3cf03f…).
 * With the review repair of BSPCVolStore.pef (requests wait while the volume is mounted), still 182 OP lines.
 * Then panel_icons_install (B4 batch 21, last op; 183 OP lines): the custom icons (ID -16455) that a contributor redrew for
 * seven control panels, and the PlaceholderPanels program that draws that icon in its window (the 14,096-byte build).
 * The five panel programs Appearance, Control Strip, Extensions Manager, Keyboard and Apple Menu Options draw that icon
 * in their header too (own resource fork, ID -16455; the drawing stays without it). The value below is the FINAL hash
 * of the full run on 2026-12-26; not promoted (de253cef... had an Apple Menu Options program that never loaded the icon, c2491913... was without the five programs, 6a686c6d... had the
 * operation with the old placeholder program). */
/* The TCP/IP panel (placeholder, creator CpTC) gets its icon too, from the eighth picture by a contributor (183 OP lines
 * still: one more row of panel_icons_install). FINAL hash of the full run on 2026-12-26 (was 1dbfe0c7... with seven). */
/* Then finder_about_layout (B4 batch 21, last op; 184 OP lines): the new text and the taller top part of the About
 * This Macintosh window (the Finder's two 'fvew' views). FINAL hash of the full run on 2026-12-26 (was e9c0feb1... without it). */
/* Five more panels get their icons (Date & Time, DialAssist, File Sharing, File Synchronization, Speech: pictures by a
 * contributor, 184 OP lines still; the two own panels draw it in their header too). FINAL hash of the full run WITHOUT
 * --file-exchange-icon (the committed drawing for File Exchange) on 2026-12-26; was 25b9469e... without them.
 * Then finder_dead_port_restore (failure F-83; one more op, 185 OP lines): 12c26ea5..., the golden of B4 batch 21.
 * 2026-12-31: finder_about_layout without a credits line (contributor's wish; the credits table has
 * no entry, so the top part of the window grows by 29 dots, not 30; no more ops, 185 OP lines): ea4e6a11..., not promoted.
 * 2026-12-31, B4 batch 22: the network group after finder_about_layout (network_install_preflight,
 * network_libraries_install, opentransport_configurator_name, inputdevices_timing_hook_install,
 * control_panels_startup_network_install, third_party_notices_install, ethernet_pci_reopen (F-80), tcpip_panel_install;
 * eight more ops) and kernelcore_stack_pop_atomic (one more op), 194 OP lines: the value below, the FINAL hash of a run of
 * this test on the merged tree; not promoted.
 * Then page_allocator_rebuild and the Date & Time panel with its time zone (one more op, 195 OP lines);
 * then the Map panel and PageAllocator review fixes.
 * usb_family_install also installs USBPrinterLib (no more ops). */
#define PM7500_GOLDEN_SHA256 "f90657ac0a86f9876ec4afbab82728d5533d077882abd48765d7352d13f8c9a6"
#define PM7500_OPS 195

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
                           const char *qtlib, int *op_lines, char final_sha[65])
{
    char cmd[4096], line[512];
    FILE *p;
    *op_lines = 0;
    final_sha[0] = 0;
    snprintf(cmd, sizeof cmd,
             "\"%s\" --src \"%s\" --out \"%s\" --finder-menu-title Appalachia --classic-compat "
             "--blue-box-68k-vectors \"%s/68kExceptionVectors.pef\" "
             "--gestalt-hardware \"%s/GestaltHardware.pef\" "
             "--block-storage-server \"%s/BlockStorageServer.pef\" --system-files \"%s\" "
             "--quicktime-library \"%s\"",
             exe, src, out, pefdir, pefdir, pefdir, pefdir, qtlib);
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
    const char *exe, *asset, *workdir, *pefdir, *qtlib;
    char *out_img, *partial, *bad_src, final_sha[65];
    int rc, op_lines, failures = 0;

    ch_set_progname("test_goldenpatch_partial_cleanup");
    if (argc != 6) {
        fprintf(stderr,
                "usage: %s <goldenpatch exe> <B2 asset> <work dir> <PEF config dir> <QuickTimeLib>\n", argv[0]);
        return 2;
    }
    exe = argv[1];
    asset = argv[2];
    workdir = argv[3];
    pefdir = argv[4];
    qtlib = argv[5];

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
    rc = run_goldenpatch(exe, asset, out_img, pefdir, qtlib, &op_lines, final_sha);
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
        rc = run_goldenpatch(exe, bad_src, out_img, pefdir, qtlib, &op_lines, final_sha);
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

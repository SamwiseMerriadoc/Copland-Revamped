/*
 * stage4b_test.h — test-only forwarding hooks for the goldenpatch resource-fork guards.
 *
 * Claude ruling 2026-12-14 15:35 (malformed-fork CTest): rsrc_parse / rename_menu_title are
 * static in stage4b.c, and the guards must be exercised as the production code runs them — the
 * functions are NOT copied into the test. These hooks forward a hand-built fork to the real
 * parser. They are defined in stage4b.c only under -DGOLDENPATCH_RSRC_TEST (the test target) and
 * are never compiled into goldenpatch itself.
 *
 * Every bounds guard reached through these hooks calls ch_die, i.e. prints the frozen message and
 * exit(1); a well-formed fork returns normally. tests/unit/test_goldenpatch_rsrc_guard.c runs one
 * case per child process so an exit(1) cannot take the test runner down with it.
 */
#ifndef COPLANDHOST_STAGE4B_TEST_H
#define COPLANDHOST_STAGE4B_TEST_H

#include <stddef.h>
#include <stdint.h>

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "stage4b.h"

/* Parse a classic resource fork exactly as stage 4b does. ch_die (exit 1) on any bounds
 * violation: header past end (:104), type list (:111), type entry (:117), resource entry (:125),
 * data length prefix (:136). */
void ch_stage4b_test_rsrc_parse(const uint8_t *rsrc, size_t rlen);

/* Run the finder-menu-title rename exactly as stage 4b does. ch_die (exit 1) on any bounds
 * violation, including the payload-range check (:277) and the output-too-large check (:353). */
void ch_stage4b_test_rename_menu_title(const uint8_t *rsrc, size_t rlen, const uint8_t *old_ps,
                                       size_t old_ps_len, const uint8_t *new_ps, size_t new_ps_len);

/* Pad a buffer of content_len bytes to a fork's physical length exactly as stage 4b does; returns the
 * padded length. ch_die (exit 1) when the content is longer than the allocation (review A1-12). */
size_t ch_stage4b_test_pad_to_physical(size_t content_len, size_t physical);

/* F-30: run the Chooser two-site patch on a synthetic fork held in fork (code section 0 offset read
 * from the PEF header at +60). sha_override NULL uses the real D11E4 Chooser SHA-256; otherwise the
 * given hex string stands in for it. ch_die (exit 1) on a wrong hash or wrong site bytes; on success
 * the fork is patched in place. Defined with the other GOLDENPATCH_RSRC_TEST hooks. */
void ch_stage4b_test_chooser_patch(ch_buf *fork, const char *sha_override);

/* F-32: run the AEDataModel transform (guards + Kernel:CheckUserAccess import + appended stub) on a
 * synthetic fork. sha_override NULL uses the real D11E4 AEDataModel SHA-256. max_len is the physical
 * length the grown fork must fit in. ch_die (exit 1) on a wrong hash, wrong site bytes or a fork that
 * does not fit; on success *out holds the new container. Defined with the GOLDENPATCH_RSRC_TEST
 * hooks. */
void ch_stage4b_test_aedatamodel_patch(const ch_buf *fork, const char *sha_override, size_t max_len,
                                       ch_buf *out);

/* finder_about_enable: the Finder About-item enable patch (one byte, plus guard words around it) on a
 * synthetic fork whose section-0 container offset is read from the PEF header at +60. sha_override
 * NULL uses the real golden-path Finder SHA-256. ch_die (exit 1) on a wrong hash or wrong bytes. */
void ch_stage4b_test_finder_about_patch(ch_buf *fork, const char *sha_override);

/* coremenu_nilport_wmgr: the CoreMenu transform (nil-port stub + LowMem:LMGetWMgrPort import) on a
 * synthetic fork. sha_override NULL uses the real D11E4 CoreMenu SHA-256; max_len is the physical
 * length the grown fork must fit in. ch_die on a wrong hash, wrong bytes or a fork that does not fit;
 * on success *out holds the new container. */
void ch_stage4b_test_coremenu_patch(const ch_buf *fork, const char *sha_override, size_t max_len,
                                    ch_buf *out);

/* interfacelib_newgestaltvalue / draglib_tegethiliteregion (batch 3 Part A): the transforms on a
 * synthetic loader-only fork (InterfaceLib: the whole fork; DragLib: the cfrg member's bytes).
 * sha_override NULL uses the real D11E4 SHA-256; max_len is the physical length the grown fork or
 * member must fit in. ch_die on a wrong hash, an unexpected layout or a result that does not fit;
 * on success *out holds the new container. */
void ch_stage4b_test_interfacelib_patch(const ch_buf *fork, const char *sha_override, size_t max_len,
                                        ch_buf *out);
void ch_stage4b_test_draglib_patch(const ch_buf *member, const char *sha_override, size_t max_len,
                                   ch_buf *out);

/* menus_divider_leading_hyphen (FBB-18): the transform on a synthetic fork holding a Menus-like PEF
 * member at [m_off, m_off+m_len). sha_override NULL uses the real pinned SHA-256 (of the whole fork).
 * ch_die on a wrong hash or when one of the four sites does not hold the expected words; on success
 * *out holds the patched fork (same length, exactly the four 8-byte windows changed). */
void ch_stage4b_test_menus_divider_patch(const ch_buf *fork, size_t m_off, size_t m_len,
                                         const char *sha_override, ch_buf *out);

/* soundbundle_queue_full_interrupts (FBB-16): the transform on a synthetic SoundBundle data fork (a PEF
 * whose section 0 holds the two 8-byte windows at code+0x72CC and code+0x7368), patched IN PLACE.
 * The overrides replace the pinned input and output SHA-256 (NULL = the real ones). ch_die on a wrong
 * input hash, wrong bytes at either window, or a result whose hash is not the expected one. */
void ch_stage4b_test_soundbundle_queue_patch(ch_buf *fork, const char *sha_in_override,
                                             const char *sha_out_override);

/* menus_showmenu_once (FBB-17): the transform on a synthetic fork holding a Menus-like PEF member at
 * [m_off, m_off+m_len); same shape as ch_stage4b_test_menus_divider_patch, with the input and output
 * hashes overridable (NULL = the real ones). *out holds the patched fork (same length, exactly the
 * 17 words at code+0xE7C0 changed). */
void ch_stage4b_test_menus_showmenu_patch(const ch_buf *fork, size_t m_off, size_t m_len,
                                          const char *sha_in_override, const char *sha_out_override,
                                          ch_buf *out);

/* commtoolbox_c_order_glue (FBB-15): (1) the recipe on an unpacked section image (old_len >= 0x200
 * bytes; *out receives the 0x200-byte new image); (2) the same through a synthetic PEF (section 1 =
 * last, pattern-initialized, unpacked 0x200 B): *out receives the re-packed PEF. sha_*_override
 * NULL = the real pinned hashes. ch_die on a wrong hash or a short image. */
void ch_stage4b_test_commtoolbox_image(const uint8_t *old, size_t old_len, const char *sha_in_override,
                                       const char *sha_out_override, ch_buf *out);
void ch_stage4b_test_commtoolbox_pef(const uint8_t *pef, size_t len, const char *sha_pef_in,
                                     const char *sha_img_in, const char *sha_img_out, ch_buf *out);

/* memory_purge_debugger_and_memazerr (FBB-19 fix C + memAZErr): the transform on a synthetic Memory data
 * fork (a PEF whose section 0 holds the five anchor words and the two 27-word blocks), patched IN
 * PLACE. The overrides replace the pinned input and output SHA-256 (NULL = the real ones). ch_die on a
 * wrong input hash, a wrong anchor word, or a result whose hash is not the expected one. */
void ch_stage4b_test_memory_purge_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* files_getdiraccess_quiet_refusal (F-39): the transform on a synthetic Files data fork (a PEF whose section 0 holds
 * the ten context words of each of the two branches), patched IN PLACE. The overrides replace the pinned input and
 * output SHA-256 (NULL = the real ones). ch_die on a wrong input hash, a wrong context word, or a result whose hash
 * is not the expected one. */
void ch_stage4b_test_files_getdiraccess_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* fscommon_mapped_eof_growth (FBB-20 part 1): the transform on a synthetic FSCommon data fork (a PEF whose
 * section 0 holds the nine old words at code+0xA600), patched IN PLACE. The overrides replace the pinned
 * input and output SHA-256 (NULL = the real ones). ch_die on a wrong input hash, wrong words, or a result
 * whose hash is not the expected one. */
void ch_stage4b_test_fscommon_eof_growth_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* coreresources_exact_length (FBB-20 part 2): the transform on a synthetic CoreResources data fork whose
 * cfrg member 0 is [0, m_len); *out receives the grown fork. The overrides replace the pinned input and
 * output SHA-256 (NULL = the real ones). ch_die on a wrong input hash, a wrong old word, or a result whose
 * hash is not the expected one. */
void ch_stage4b_test_coreres_exact_length_patch(const ch_buf *fork, size_t m_len, const char *sha_in_override,
                                                const char *sha_out_override, ch_buf *out);

/* appleeventslib_null_target (F-40): the transform on a synthetic AppleEventsLib data fork (a PEF whose
 * section 0 holds the 32 old words at code+0x4EE8), patched IN PLACE. The overrides replace the pinned
 * input and output SHA-256 (NULL = the real ones). ch_die on a wrong input hash, a wrong old word, or a
 * result whose hash is not the expected one. */
void ch_stage4b_test_aelib_null_target_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* coreresources_map_body_check (F-35, F-36): the transform on a synthetic CoreResources data fork whose cfrg
 * member 0 is [0, m_len); *out receives the grown fork. The overrides replace the pinned input and output
 * SHA-256 (NULL = the real ones). ch_die on a wrong input hash, a wrong old word, or a result whose hash is not
 * the expected one. */
void ch_stage4b_test_coreres_map_body_patch(const ch_buf *fork, size_t m_len, const char *sha_in_override,
                                            const char *sha_out_override, ch_buf *out);

/* The appended map_body_ok routine as the op writes it (PowerPC words; *n receives their number), so the test
 * can run exactly those words against its C twin. */
const uint32_t *ch_stage4b_test_map_body_words(size_t *n);

/* fontobjects_directory_check (F-37): the transform on a synthetic FontObjectsBundle data fork, patched IN
 * PLACE. The overrides replace the pinned input and output SHA-256 (NULL = the real ones). ch_die on a wrong
 * input hash, a wrong old word, or a result whose hash is not the expected one. */
void ch_stage4b_test_fontobjects_directory_patch(ch_buf *fork, const char *sha_in_override,
                                                 const char *sha_out_override);

/* patches_unimplemented_trap_set (FBB-14): the transform on a synthetic Patches data fork (a PEF whose section 0
 * holds the 13 old words), patched IN PLACE. The overrides replace the pinned input and output SHA-256 (NULL =
 * the real ones). ch_die on a wrong input hash, a wrong old word, or a result whose hash is not the expected one. */
void ch_stage4b_test_patches_trap_set_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* B4 batch 11 (F-41, F-45, F-42, F-44 step 1): each transform on a data fork holding the op's old words in
 * section 0, patched IN PLACE. The overrides replace the pinned input and output SHA-256 (NULL = the real ones).
 * ch_die on a wrong input hash, a wrong old word, or a result whose hash is not the expected one. */
void ch_stage4b_test_context_layer_type_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
void ch_stage4b_test_float_wdef_class_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
void ch_stage4b_test_rejoin_chain_priority_patch(ch_buf *fork, const char *sha_in_override,
                                                 const char *sha_out_override);
void ch_stage4b_test_desc_info_owner_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* resources_decompress_limits (F-38): writes the two hook words and the two code areas into a data fork that
 * holds the old words; the overrides and ch_die cases are as above. */
void ch_stage4b_test_decompress_limits_patch(ch_buf *fork, const char *sha_in_override,
                                             const char *sha_out_override);
/* finder_keep_start_folder (F-46): 25 words of section 0; arguments as the batch 11 hooks above. */
void ch_stage4b_test_start_folder_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* fbufati_setsyncs_crtc: 15 words of section 0; arguments as the batch 11 hooks above. */
void ch_stage4b_test_fbufati_setsyncs_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* menus_item_title_release: the transform on a data fork holding a Menus-like PEF member at [m_off, m_off+m_len);
 * *out receives the patched copy. NULL overrides = the real pins. ch_die on a wrong hash or word. */
void ch_stage4b_test_menus_item_title_patch(const ch_buf *fork, size_t m_off, size_t m_len,
                                            const char *sha_in_override, const char *sha_out_override, ch_buf *out);
/* gx_reset_public_entry_depth: 10 words of section 0; arguments as the batch 11 hooks above. */
void ch_stage4b_test_gx_reset_entry_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* opentransport_stream_close_byte (F-78): the OpenTransportLib data fork in place; NULL overrides = the real pins. */
void ch_stage4b_test_stream_close_byte_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* opentransport_configurator_name: the OpenTransportLib data fork in place (input = F-78 output); NULL overrides = the real pins. */
void ch_stage4b_test_configurator_name_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* The volume check: OpenTransportLib once, OTNetConfiguratorLib once and of type shlb; dies otherwise. */
void ch_stage4b_test_configurator_name_volume(const ch_hfs_file *files, size_t n_files, const ch_buf *ct);

/* gx_window_clip_follows_visrgn on a data fork */
void ch_stage4b_test_gx_window_clip_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
void ch_stage4b_test_gx_window_clip_code(uint32_t w[124]);
/* appleevents_resend_keeps_reply on a data fork */
void ch_stage4b_test_appleevents_resend_patch(ch_buf *fork, const char *sha_in_override,
                                              const char *sha_out_override);
/* synchronization_waiter_leave on a data fork; the words of the two appended routines for a code offset */
void ch_stage4b_test_synchronization_waiter_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
const uint32_t *ch_stage4b_test_synchronization_words(uint32_t *n_words, uint32_t *n_sites, const uint32_t (**sites)[4]);
/* nvram_heathrow_direct: 15 words of section 0; arguments as the batch 11 hooks above. */
void ch_stage4b_test_nvram_heathrow_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* files_async_record_release: 171 words of section 0; arguments as the batch 11 hooks above. */
void ch_stage4b_test_files_async_record_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* files_allocate_count: two words of Files after files_async_record_release; a fork that already has them is
 * left as it is. */
void ch_stage4b_test_files_allocate_count_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
void ch_stage4b_test_lists_cell_length_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* psmotherboard_gc_bat_supervisor: one word of the G3's PSMotherboard after gossamer_identity; a second run is
 * refused. */
void ch_stage4b_test_gc_bat_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* lists_last_click_glue: one word of Lists; a fork that already has it is left as it is. */
void ch_stage4b_test_lists_last_click_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* aedatamodel_list_coercion: the F-32 output of AEDataModel; NULL overrides = the real pins; a fork that already is
 * the result is returned unchanged. */
void ch_stage4b_test_aedatamodel_list_patch(const ch_buf *fork, const char *in_sha_override,
                                            const char *out_sha_override, size_t max_len, ch_buf *out);
/* intermediatelibs_struct_results: both forks of IntermediateLibsBundle. An empty data_out skips the check of
 * the result; forks that already are the result are left as they are. */
void ch_stage4b_test_struct_results_patch(ch_buf *data, ch_buf *rsrc, const char *data_in, const char *data_out,
                                          const char *rsrc_in, const char *rsrc_out);
/* components_connection_list: six words of Components; a fork that already has them is left as it is. */
void ch_stage4b_test_component_list_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* components_moved_table and components_moved_instances (F-75) on a copy of Components' data fork; NULL
 * overrides = the real pins; a fork that already is the result is left as it is. */
void ch_stage4b_test_components_moved_table_patch(ch_buf *fork, const char *sha_in_override,
                                                  const char *sha_out_override);
void ch_stage4b_test_components_moved_instances_patch(ch_buf *fork, const char *sha_in_override,
                                                      const char *sha_out_override);
/* sound_shared_output: both forks of SoundBundle, patched in place; forks that already have the patch are left
 * as they are. NULL overrides = the real pins. */
void ch_stage4b_test_sound_shared_patch(ch_buf *data, ch_buf *rsrc, const char *sha_in_override,
                                        const char *sha_out_override, const char *rsha_in_override,
                                        const char *rsha_out_override);
/* sound_output_rate on copies of SoundBundle's forks. */
void ch_stage4b_test_sound_rate_patch(ch_buf *data, ch_buf *rsrc, const char *sha_in_override,
                                      const char *sha_out_override, const char *rsha_in_override,
                                      const char *rsha_out_override);
/* displays_apply_saved_prefs: the transform on a data fork holding a DisplayLib-like PEF member at
 * [m_off, m_off+m_len); *out receives the patched copy. NULL overrides = the real pins. */
void ch_stage4b_test_displays_prefs_patch(const ch_buf *fork, size_t m_off, size_t m_len,
                                          const char *sha_in_override, const char *sha_out_override, ch_buf *out);
/* drawing below 256 colours (F-56, F-57): the three transforms; NULL overrides = the real pins. For the
 * theme patch `want` is the expected number of blank lists with overrides, z_theme picks the real pin set. */
void ch_stage4b_test_qdtext_patch(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                  ch_buf *out);
void ch_stage4b_test_theme_patch(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                 unsigned want, int z_theme, ch_buf *out);
void ch_stage4b_test_frame_patch(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                 ch_buf *out);
void ch_stage4b_test_startup_trial_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
void ch_stage4b_test_clip_row_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
void ch_stage4b_test_qd1632_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* hfsfs_busy_unmount_mark (F-54) on a copy of HFSFileSystem's data fork. */
void ch_stage4b_test_hfs_unmount_mark(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* hfsfs_exchange_drops_cache (F-76) on a copy of HFSFileSystem's data fork. */
void ch_stage4b_test_hfs_exchange(ch_buf *fork);
void ch_stage4b_test_hfs_extents(ch_buf *fork);
/* hfsfs_paging_limit_protect (B4 L19 + X4) on a copy of HFSFileSystem's data fork. */
void ch_stage4b_test_hfs_limits(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* ethernet_pci_reopen (F-80) on a copy of EthernetPCIBuiltIn's data fork (an op of the network group:
 * on the side branch since 2026-12-26, here since 2026-12-31). */
void ch_stage4b_test_ethernet_pci_reopen_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* fscommon_failed_read_releases / hfsfs_gone_disk_close on a copy of the file's data fork. */
void ch_stage4b_test_fs_read_release(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
void ch_stage4b_test_hfs_gone_close(ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                    int marked);
/* hfsfs_gone_disk_unmount on a copy of HFSFileSystem's data fork; marked = F-54 has been applied to it. */
void ch_stage4b_test_hfs_gone_disk(ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                   int marked);
/* inputdevices_removed_ends_plugin on a copy of InputDevicesServer's data fork (op 42 applied). */
void ch_stage4b_test_indev_removed(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* its 69 appended words at code offset `base`, with the four entry offsets (set-up, find, not found, gone). */
/* the word the operation leaves after DoGetEvents' call of the plug-in */
uint32_t ch_stage4b_test_indev_after_call(void);
void ch_stage4b_test_indev_code(uint32_t base, uint32_t slot, uint32_t w[139], uint32_t at[139],
                                uint32_t entry[5]);
/* inputdevices_getdata_check, filemanagercore_newstore_check and hfsfs_supports_request_bound on a copy of the
 * file's data fork; NULL overrides = the pins. */
void ch_stage4b_test_indev_getdata(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
void ch_stage4b_test_fmc_newstore(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
void ch_stage4b_test_hfs_supports_bound(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* finder_shutdown_asks (F-58): the Finder data fork with the new code appended. */
void ch_stage4b_test_finder_shutdown(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                     ch_buf *out);

/* finder_sleep_item on a copy of the Finder's data fork as finder_shutdown_asks leaves it (same arguments). */
void ch_stage4b_test_finder_sleep(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                  ch_buf *out);
/* finder_resolve_alias_tokens (F-70): the Finder's data fork after finder_sleep_item. NULL overrides = the pins. */
void ch_stage4b_test_finder_resolve(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                    ch_buf *out);
/* The four caves of finder_dead_port_restore (F-83) as code at `base`; at[] = the offset of mark, save31, save30
 * and restore. */
void ch_stage4b_test_finder_deadport_caves(uint32_t base, uint32_t at[4], ch_buf *out);

/* finder_dead_port_restore on one Finder data fork (the pins may be overridden). */
void ch_stage4b_test_finder_deadport(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                     ch_buf *out);

/* The six caves of finder_recent_items as code at `base`; glue[] = where AMONote, AMOTidy and AMOSubmenusOn are. */
void ch_stage4b_test_finder_recent_caves(uint32_t base, const uint32_t glue[3], uint32_t hook[6], ch_buf *out);

/* finder_recent_items on one Finder data fork (the pins may be overridden). */
void ch_stage4b_test_finder_recent(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                   ch_buf *out);
/* finder_apple_menu_folder_alias_submenu (F-70 family): the Finder fork through the op; empty override sha = skip that pin. */
void ch_stage4b_test_finder_fsub(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                 ch_buf *out);
/* themes_default_menu_scroll_arrows: "Default Theme"'s resource fork through the op. sha_in NULL = the real pins; else
 * sha_in/sha_out are the test fork's own hashes and sha_layo (NULL or two strings) pin its old 'layo' 0x100/0x101. */
void ch_stage4b_test_theme_arrows(const ch_buf *fork, const char *sha_in, const char *sha_out, const char *const *sha_layo,
                                  size_t room, ch_buf *out);
/* finder_apple_menu_doc_to_finder (F-70): one word; sha_override as for the About patch. */
void ch_stage4b_test_finder_apmenu_patch(ch_buf *fork, const char *sha_override);
/* privateinterfacelib_fragregisterfilelibs (F-43): adds the re-export to the loader-only fork; max_len = the fork's
 * allocation. ch_die on a wrong hash, a result that is not the expected one, or too little room. */
void ch_stage4b_test_privateif_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                     size_t max_len);

/* patches_shared_record_copy (FBB-22): the transform on a Patches data fork holding its 11 old words, patched
 * IN PLACE. The overrides replace the pinned input and output SHA-256 (NULL = the real ones). ch_die on a wrong
 * input hash, a wrong old word, or a result whose hash is not the expected one. */
void ch_stage4b_test_patches_shared_record_patch(ch_buf *fork, const char *sha_in_override,
                                                 const char *sha_out_override);

/* lowmem_hwcfgflags (FBB-14): the transform on a synthetic LowMem data fork (a PEF whose section 0 holds the five
 * old words), patched IN PLACE. The overrides replace the pinned input and output SHA-256 (NULL = the real ones).
 * ch_die on a wrong input hash, a wrong old word, or a result whose hash is not the expected one. */
void ch_stage4b_test_lowmem_hwcfg_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* appleeventslib_handler_result_sign (FBB-21): the transform on a synthetic AppleEventsLib data fork (a PEF whose
 * section 0 holds the two old words), patched IN PLACE. The overrides replace the pinned input and output SHA-256
 * (NULL = the real ones). ch_die on a wrong input hash, a wrong old word, or a result whose hash is not the
 * expected one. */
void ch_stage4b_test_aelib_result_sign_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* emulator_ostrap_spelling_retry (FBB-23): the transform on a synthetic Emulator data fork (5,872 bytes,
 * a PEF holding the two section headers and the context words). The buffer grows by 0x70 bytes. The overrides
 * replace the pinned input and output SHA-256 (NULL = the real ones). ch_die on a wrong length or input hash, a
 * wrong section header or context word, or a result whose hash is not the expected one. */
void ch_stage4b_test_emulator_spelling_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* system_menus_add: add MENU -16473/-16472/-16471 to a synthetic System resource fork of logical
 * length rlen (the output has the same length). sha_override NULL uses the real System fork SHA-256.
 * ch_die on a wrong hash, an unexpected layout, existing MENU resources or growth beyond the slack. */
void ch_stage4b_test_system_menus(const uint8_t *rsrc, size_t rlen, const char *sha_override,
                                  ch_buf *out);

/* system_machine_names (B4, 2026-12-25): the machine-name list (510 items) written as a new STR# -16395 into a
 * synthetic System resource fork of logical length rlen (the output has the same length, or is longer when the
 * map ends the fork). sha_override NULL
 * uses the real System fork SHA-256. ch_die on a wrong hash, a missing or doubled STR# -16395, an STR# -16395
 * that is not the known one-item list (or already is the new one), an unexpected layout or too little slack. */
void ch_stage4b_test_system_machine_names(const uint8_t *rsrc, size_t rlen, const char *sha_override,
                                          ch_buf *out);

/* finder_about_layout (B4 batch 21): the new text of the About This Macintosh window, written into the views 'fvew' 4000
 * and 4001 of a synthetic Finder resource fork (logical length rlen; the output is longer when the two new blocks do
 * not fit the slack). stage = the stage name (the Finder menu title); names/whats/n = the credits table (names NULL =
 * the real table); shas = the SHA-256 of 'fvew' 4000, 4001, 4020 and 4021 before (NULL or a NULL entry = the real pin). ch_die on a missing or
 * doubled view, a view that is not the known one (or already changed), an unexpected layout, a stage name or table
 * line that does not fit. */
void ch_stage4b_test_about_layout(const uint8_t *rsrc, size_t rlen, const char *stage, const char *const *names,
                                  const char *const *whats, size_t n, const char *const *shas, ch_buf *out);

/* Apply every ported stage-4b+ op in reference order, but RETURN at the first not-yet-ported op
 * instead of ch_die-ing, so a test can drive the full ported chain on an image whose target files
 * have been relocated. Gated ops (CH_GATE_*) are skipped exactly as ch_stage4b_apply does.
 * *op is the running op counter: the caller seeds it with the reference number reached before
 * stage 4b (pm7500 = 15, gossamer = 27), it advances by one per op actually run, and the return
 * value is that final op number, so the moved-file CTest can assert the whole ported prefix ran
 * (50 / 63) instead of passing on a silent zero-op no-op (Claude ruling 2026-12-14 21:05).
 * Defined in stage4b.c only under -DGOLDENPATCH_MOVED_TEST (the moved-file CTest target) and never
 * compiled into goldenpatch itself. Claude ruling 2026-12-14 17:05, moved-file CTest. */
int ch_stage4b_test_apply_ported(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in, int *op);

/* The files the post-write adds (ops 48-50) create, as catalog path suffixes, so the moved-file
 * CTest can compare them between its baseline and relocated runs. Same build condition. */
extern const char *const ch_stage4b_test_added_files[];
extern const size_t ch_stage4b_test_n_added_files;
extern const size_t ch_stage4b_test_n_added_not_gossamer; /* the last n of them: the network group's, none on the Beige G3 */

/* sound_family_output_info: the transform on a synthetic SoundFamily data fork, patched IN PLACE; overrides as
 * above. */
void ch_stage4b_test_sound_family_patch(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* sound_component_volume: the transform on a SoundBundle data fork, written to *out, and on its resource fork
 * (the cfrg numbers, in place); overrides as above. */
void ch_stage4b_test_sound_component_patch(const ch_buf *fork, ch_buf *rsrc, const char *sha_in_override,
                                           const char *sha_out_override, ch_buf *out);

/* systemprocess_one_finder (F-55): the SystemProcess data fork to *out; NULL overrides = the real pins. */
void ch_stage4b_test_one_finder_patch(const ch_buf *fork, const char *sha_in_override, const char *sha_out_override,
                                      ch_buf *out);

/* kernelcore_msg_timer_cancel (failure F-71): the three-site KernelCore patch on a synthetic fork whose
 * section-0 container offset is read from the PEF header at +60. NULL overrides = the real input and
 * output SHA-256. ch_die (exit 1) on a wrong hash, wrong bytes at any site, or a result with another hash;
 * nothing is written unless every site matches. */
void ch_stage4b_test_kcore_timer(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* kernelcore_stack_pop_atomic: the 120-byte routine of KernelCore on such a fork; overrides and refusals as above. */
void ch_stage4b_test_kcore_pop(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* palettes_unlock_ctable (F-74): the one-word Palettes patch; NULL overrides = the real input
 * and output SHA-256. ch_die (exit 1) on a wrong hash, wrong bytes at the site, or a result with another hash. */
void ch_stage4b_test_palettes_unlock(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* The network group's input pins for a made-up volume (NULL = keep the real one); see net_pins in stage4b.c. */
void ch_stage4b_test_network_pins(const char *eth_in, const char *eth_out, const char *otlib_in,
                                  const char *otlib_out, const char *input_in, const char *startup_in);

/* The forks of the old "TCP/IP" file on a made-up volume (the placeholder panel; with_icons: after panel_icons_install),
 * as tcpip_panel_install expects them. *data and *rsrc are made here; the caller frees them. */
void ch_stage4b_test_tcpip_placeholder(const ch_stage4b_inputs *in, int with_icons, ch_buf *data, ch_buf *rsrc);

/* Run one operation of the table by name on the image in *work, as the apply loop does. */
void ch_stage4b_test_run_op(const char *name, ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in);

/* resources_map_changed (F-66): the Resources data fork in place; NULL overrides = the real pins. */
void ch_stage4b_test_map_changed(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* coreresources_tree_links (F-68): the CoreResources data fork in place; NULL overrides = the real pins. */
void ch_stage4b_test_tree_links(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* resources_renamed_lookup (F-68): the Resources data fork in place; NULL overrides = the real pins. */
void ch_stage4b_test_renamed_lookup(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* The enlargement of a data fork's allocation, on *work, *ent and the catalog fork *ct. */
void ch_stage4b_test_grow_data_fork(ch_buf *work, const ch_hfs *v, ch_hfs_file *ent, size_t len, ch_buf *ct);

/* quicktime_library_install (item L14). qt_read: the two forks at path and path.rsrc, checked against the given
 * hashes (path NULL: the option is missing). qt_build: the new data fork and cfrg numbers, in place. qt_install:
 * both forks of ent replaced, after it was checked to be the placeholder with these hashes. */
void ch_stage4b_test_qt_read(const char *path, const char *data_sha, const char *rsrc_sha, ch_buf *data,
                             ch_buf *rsrc);
void ch_stage4b_test_qt_build(ch_buf *data, ch_buf *rsrc);
void ch_stage4b_test_qt_install(ch_buf *work, ch_hfs *v, const ch_hfs_file *ent, const char *data_sha,
                                const char *rsrc_sha, const ch_buf *data, const ch_buf *rsrc, ch_buf *ct);


/* sound_input_install: SoundBundle's two forks; NULL takes the pinned hash. */
void ch_stage4b_test_sound_input_patch(ch_buf *data, ch_buf *rsrc, const char *sha_in_override,
                                       const char *sha_out_override, const char *rsha_in_override,
                                       const char *rsha_out_override);

/* navigation_documents_folder: the wrapper as the op appends it at code offset `base`; `d8_body` is where it goes
 * when the setting is off. */
void ch_stage4b_test_navigation_documents(uint32_t base, uint32_t d8_body, ch_buf *out);

/* fsdispatch_trailer_guard / _array_guard / _area_guard (which 0, 1, 2) on an FSDispatch data fork; NULL takes the
 * pinned hash, an empty sha_out_override leaves the result unchecked. *out is initialised here. */
void ch_stage4b_test_fsd_guard(const ch_buf *fork, int which, const char *sha_in_override,
                               const char *sha_out_override, ch_buf *out);
/* processserver_request_checks on a copy of ProcessServer's data fork (obit_interaction already applied). */
void ch_stage4b_test_processserver_checks(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* nameregistry_message_sizes: the NameRegistryServer data fork in place; NULL overrides = the real pins. */
void ch_stage4b_test_nreg(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
void ch_stage4b_test_nreg_code(uint32_t at, uint8_t out[108]);
/* The server operations of F-73 on a copy of the server's data fork; which: 0 eppcserver_request_checks,
 * 1 adbserver_request_size, 2 eppcserver_hostproof_repairs, 3 adbserver_hostproof_repairs (2 and 3 take the file
 * that 0 and 1 leave). NULL overrides = the real pins. */
void ch_stage4b_test_srv_patch(unsigned which, ch_buf *fork, const char *sha_in_override,
                               const char *sha_out_override);
/* the appended words alone, for a code offset base: returns their number; entry[i] is where site i branches */
uint32_t ch_stage4b_test_srv_code(unsigned which, uint32_t base, uint32_t *words, uint32_t *entry);

/* nvram_server_request_checks and devicemanager_request_checks on a copy of the file's data fork; NULL overrides =
 * the pins. */
void ch_stage4b_test_nvram_checks(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
void ch_stage4b_test_dm_checks(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);
/* soundfamily_request_checks on a copy of SoundFamily's data fork (sound_family_output_info already applied). */
void ch_stage4b_test_soundfamily_checks(ch_buf *fork, const char *sha_in_override, const char *sha_out_override);

/* The F-73 request checks on a copy of a server's data fork: 0 FrameBufferServer, 1 its host-only part (on the
 * output of 0), 2 NotificationServer, 3 its host-only part; NULL overrides = the real pins, "*" as the output
 * pin = not checked (made-up forks). */
void ch_stage4b_test_srvq(ch_buf *fork, int which, const char *sha_in_override, const char *sha_out_override);

/* F-73, SimpleSerialServer and SCSIServer: which = 0 serial, 1 SCSI, 2 serial held, 3 SCSI held, on the server's
 * data fork. NULL takes the pinned pairs; an empty sha_out_override leaves the result unchecked. */
void ch_stage4b_test_r4(ch_buf *fork, int which, const char *sha_in_override, const char *sha_out_override);
/* The appended words of patch `which` at code offset `at`, and its sites with their old and new words. */
size_t ch_stage4b_test_r4_words(int which, uint32_t at, uint32_t *words, uint32_t site_off[6], uint32_t site_old[6],
                                uint32_t site_new[6], size_t *n_sites);

#endif /* COPLANDHOST_STAGE4B_TEST_H */
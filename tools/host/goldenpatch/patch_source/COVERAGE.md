# Coverage: every operation of goldenpatch and where its source is

One row for each operation, in the order the patcher runs them (an operation that only adds a plain data file may
be left out). The files changed and the kind were read from a run of the patcher (the release options, with
`--gossamer`) that compared every file before and after each operation, and from each operation's function.
The network group (`network_install_preflight` to `tcpip_panel_install`) does not run with `--gossamer`; its rows
are from the operations' functions.

Kinds:
- **code**: instructions are changed or added in a file that was already there.
- **our program installed**: a program or library built from this repository is added, or replaces Apple's file.
- **data or resources**: no instructions change.

'Where the source is': `.S` files are in this folder; `../` means `tools/host/goldenpatch`; `source/` and
`config/` are from the top of the repository.

| operation | file changed on the disk | kind | where the source is |
|---|---|---|---|
| staging_copy | the whole image (copied) | data or resources | no code; done by `../goldenpatch.c` and the libraries it calls (`tools/host/libcoplandhost`) |
| prepatch_f11 | `:Mac OS Folder:Mac OS Loader` | code | `SMALL_PATCHES.md` (1 row) |
| prepatch_f12 | `:Mac OS Folder:Hardware Support:SCSIMeshPlugin` | code | `SMALL_PATCHES.md` (1 row) |
| prepatch_f13a | `:Mac OS Folder:Hardware Support:SCSIServer` | code | `SMALL_PATCHES.md` (1 row) |
| prepatch_f13b_1 | `:Mac OS Folder:Hardware Support:PCIBanditPlugin` | code | `SMALL_PATCHES.md` (1 row) |
| prepatch_f13b_2 | `:Mac OS Folder:Hardware Support:PCIBanditPlugin` | code | `SMALL_PATCHES.md` (1 row) |
| prepatch_f13b_3 | `:Mac OS Folder:Hardware Support:PCIBanditPlugin` | code | `SMALL_PATCHES.md` (1 row) |
| prepatch_f13b_4 | `:Mac OS Folder:Hardware Support:PCIBanditPlugin` | code | `SMALL_PATCHES.md` (1 row) |
| prepatch_f15a | `:Mac OS Folder:Hardware Support:PSMotherboard` | code | `SMALL_PATCHES.md` (1 row) |
| prepatch_f20 | `:Mac OS Folder:System Libraries:68kEnvironment:Emulator` | code | `SMALL_PATCHES.md` (1 row) |
| prepatch_f21 | `:Mac OS Folder:Hardware Support:PSMotherboard` | code | `SMALL_PATCHES.md` (1 row) |
| prepatch_f22_1 | `:Mac OS Folder:Hardware Support:PSMotherboard` | code | `SMALL_PATCHES.md` (1 row) |
| prepatch_f22_2 | `:Mac OS Folder:Hardware Support:PSMotherboard` | code | `prepatch_f22_2.S` |
| expand | the volume (made larger, files moved) | data or resources | no code; done by `../goldenpatch.c` and the libraries it calls (`tools/host/libcoplandhost`) |
| b2s_Timer | `:Mac OS Folder:System Libraries:Timer` | code | `SMALL_PATCHES.md` (1 row) |
| b2s_OpenTptATalk | `:Mac OS Folder:System Libraries:OpenTptAppleTalkLib` | code | `SMALL_PATCHES.md` (1 row) |
| b2s_MemAllocatorGlobals | `:Mac OS Folder:System Libraries:MemAllocatorGlobals` | data or resources | no code; done by `../golden_b2s.c` and `../b2s_apply.c` |
| b2s_MemAllocators | `:Mac OS Folder:System Libraries:MemAllocators` | code | `SMALL_PATCHES.md` (1 row) |
| b2s_Quickdraw_F01 | `:Mac OS Folder:System Libraries:Quickdraw` | code | `SMALL_PATCHES.md` (1 row) |
| b2s_Quickdraw_F24q | `:Mac OS Folder:System Libraries:Quickdraw` | code | `SMALL_PATCHES.md` (1 row) |
| b2s_Finder | `:Mac OS Folder:Finder` | code | `b2s_Finder.S`; `SMALL_PATCHES.md` (3 rows) |
| b2s_Windows_F04 | `:Mac OS Folder:System Libraries:Windows:Windows` | code | `SMALL_PATCHES.md` (3 rows) |
| b2s_IconServer | `:Mac OS Folder:System Libraries:IconServer` | code | `SMALL_PATCHES.md` (1 row) |
| b2s_Navigation | `:Mac OS Folder:System Libraries:Navigation` | code | `SMALL_PATCHES.md` (1 row) |
| b2s_Dialogs | `:Mac OS Folder:System Libraries:Dialogs` | code | `SMALL_PATCHES.md` (1 row) |
| b2s_Windows_F23a | `:Mac OS Folder:System Libraries:Windows:Windows` | code | `b2s_Windows_F23a.S` |
| b2s_Windows_F23b | `:Mac OS Folder:System Libraries:Windows:Windows` | code | `SMALL_PATCHES.md` (1 row) |
| gossamer_identity | `:Mac OS Folder:Hardware Support:PSMotherboard` | code | `gossamer_identity.S`; `SMALL_PATCHES.md` (1 row) |
| finder_menu_title | `:Mac OS Folder:Finder` | data or resources | no code; done by `apply_finder_menu_title()` in `../stage4b.c` |
| blue_box_vectors | `:Mac OS Folder:System Libraries:68kEnvironment:68kEnvironment` | data or resources | no code; done by `apply_blue_box_vectors()` in `../stage4b.c` |
| obit_interaction | `:Mac OS Folder:Server Libraries:ProcessServer` | code | `obit_interaction.S` |
| hilists_menuproc_guard | `:Mac OS Folder:System Libraries:HIPanelsBundle:HILists` | code | `SMALL_PATCHES.md` (5 rows) |
| files_zero_write | `:Mac OS Folder:System Libraries:Files` | code | `files_zero_write.S`; `SMALL_PATCHES.md` (1 row) |
| hfsfs_mapped_append | `:Mac OS Folder:System Libraries:HFSFileSystem` | code | `hfsfs_mapped_append.S`; `SMALL_PATCHES.md` (4 rows) |
| processes_exit_hook | `:Mac OS Folder:System Libraries:Processes` | code | `SMALL_PATCHES.md` (1 row); beside the words in `../stage4b.c`: apply_processes_exit_hook() |
| resources_term_close | `:Mac OS Folder:System Libraries:Resources` | code | `SMALL_PATCHES.md` (1 row) |
| resources_shadow_map | `:Mac OS Folder:System Libraries:Resources` | code | `resources_shadow_map.S` |
| windows_dead_stack_windows | `:Mac OS Folder:System Libraries:Windows:Windows` | code | `windows_dead_stack_windows.S`; `SMALL_PATCHES.md` (1 row) |
| aelib_coercion_fix | `:Mac OS Folder:System Libraries:AppleEventsBundle:AppleEventsLib` | code | `SMALL_PATCHES.md` (1 row) |
| mixedmode_zero_fill | `:Mac OS Folder:System Libraries:68kEnvironment:MixedMode` | data or resources | no code; done by `apply_mixedmode_zero_fill()` in `../stage4b.c` |
| textcommon_nil_out_guard | `:Mac OS Folder:System Libraries:TextCommon` | code | `textcommon_nil_out_guard.S`; `SMALL_PATCHES.md` (1 row) |
| menus_nil_out_guard | `:Mac OS Folder:System Libraries:MenusBundle` | code | `menus_nil_out_guard.S`; `SMALL_PATCHES.md` (1 row) |
| menus_mdef0_menuproc | `:Mac OS Folder:System Libraries:MenusBundle` | code | `SMALL_PATCHES.md` (2 rows); beside the words in `../stage4b.c`: menus_newmenu_stub() |
| menus_divider_leading_hyphen | `:Mac OS Folder:System Libraries:MenusBundle` | code | `SMALL_PATCHES.md` (4 rows) |
| memory_handle_check | `:Mac OS Folder:System Libraries:Memory` | code | `memory_handle_check.S`; `SMALL_PATCHES.md` (2 rows); beside the words in `../stage4b.c`: memory_site_stub() (the 8-word stub of each site) |
| patchesserver_nil_guard | `:Mac OS Folder:System Libraries:PatchesServer` | code | `patchesserver_nil_guard.S` |
| patches_trap_hook | `:Mac OS Folder:System Libraries:RuntimeBundle:Patches` | code | `SMALL_PATCHES.md` (1 row); beside the words in `../stage4b.c`: apply_patches_trap_hook() |
| qtdil_weak_import | `:Mac OS Folder:System Libraries:68kEnvironment:IntermediateLibsBundle` | data or resources | no code; done by `apply_qtdil_weak_import()` in `../stage4b.c` |
| dialogs_classic_focus | `:Mac OS Folder:System Libraries:Dialogs` | code | `SMALL_PATCHES.md` (2 rows); beside the words in `../stage4b.c`: dialogs_keysel_stub() |
| quickdraw_gqg_guard | `:Mac OS Folder:System Libraries:Quickdraw` | code | `quickdraw_gqg_guard.S`; `SMALL_PATCHES.md` (1 row) |
| navigation_default_location | `:Mac OS Folder:System Libraries:Navigation` | code | `navigation_default_location.S`; `SMALL_PATCHES.md` (1 row) |
| navigation_putname_select | `:Mac OS Folder:System Libraries:Navigation` | code | `navigation_putname_select.S`; `SMALL_PATCHES.md` (1 row) |
| fscommon_trash_closed_buffers | `:Mac OS Folder:System Libraries:FSCommon` | code | `SMALL_PATCHES.md` (1 row) |
| fontobjects_keep_family_set | `:Mac OS Folder:System Libraries:FontObjectsBundle` | code | `SMALL_PATCHES.md` (1 row) |
| interrupt_wrappers_full_context | `:Mac OS Folder:System Libraries:Retrace`, `:Mac OS Folder:System Libraries:SoundBundle` | code | `SMALL_PATCHES.md` (2 rows) |
| inputdevices_name_from_record | `:Mac OS Folder:Hardware Support:InputDevicesServer` | code | `SMALL_PATCHES.md` (1 row) |
| devices_refnum0_badunit | `:Mac OS Folder:System Libraries:Devices` | code | `devices_refnum0_badunit.S` |
| devices_dctl_range | `:Mac OS Folder:System Libraries:Devices` | code | `SMALL_PATCHES.md` (1 row) |
| coreresources_lang_check | `:Mac OS Folder:System Libraries:CoreResources` | code | `SMALL_PATCHES.md` (1 row); beside the words in `../stage4b.c`: coreres_lang_stub() |
| fontobjects_fond_style_check | `:Mac OS Folder:System Libraries:FontObjectsBundle` | code | `SMALL_PATCHES.md` (2 rows); beside the words in `../stage4b.c`: fontobj_style_stub() and apply_fontobjects_fond_style_check() |
| chooser_no_appletalk | `:Mac OS Folder:Apple Menu Items:Chooser` | code | `SMALL_PATCHES.md` (2 rows) |
| aedatamodel_desc_check | `:Mac OS Folder:System Libraries:AEDataModel` | code | `aedatamodel_desc_check.S`; `SMALL_PATCHES.md` (1 row) |
| finder_about_enable | `:Mac OS Folder:Finder` | code | `SMALL_PATCHES.md` (1 row) |
| coremenu_nilport_wmgr | `:Mac OS Folder:System Libraries:CoreMenusAndControls:CoreMenu` | code | `SMALL_PATCHES.md` (1 row); beside the words in `../stage4b.c`: coremenu_stub() |
| interfacelib_newgestaltvalue | `:Mac OS Folder:System Libraries:RuntimeBundle:InterfaceLib` | data or resources | no code; done by `apply_interfacelib_newgestaltvalue()` in `../stage4b.c` |
| draglib_tegethiliteregion | `:Mac OS Folder:System Libraries:Drag` | data or resources | no code; done by `apply_draglib_tegethiliteregion()` in `../stage4b.c` |
| soundbundle_queue_full_interrupts | `:Mac OS Folder:System Libraries:SoundBundle` | code | `SMALL_PATCHES.md` (1 row) |
| menus_showmenu_once | `:Mac OS Folder:System Libraries:MenusBundle` | code | `menus_showmenu_once.S` |
| commtoolbox_c_order_glue | `:Mac OS Folder:System Libraries:CommToolbox` | code | beside the words in `../stage4b.c`: commtoolbox_fix[] (13 branch distances in Apple's 68K glue; no new instructions) |
| memory_purge_debugger_and_memazerr | `:Mac OS Folder:System Libraries:Memory` | code | `memory_purge_debugger_and_memazerr.S`; `SMALL_PATCHES.md` (1 row) |
| files_getdiraccess_quiet_refusal | `:Mac OS Folder:System Libraries:Files` | code | `SMALL_PATCHES.md` (1 row) |
| fscommon_mapped_eof_growth | `:Mac OS Folder:System Libraries:FSCommon` | code | `fscommon_mapped_eof_growth.S` |
| coreresources_exact_length | `:Mac OS Folder:System Libraries:CoreResources` | code | `coreresources_exact_length.S`; `SMALL_PATCHES.md` (1 row) |
| appleeventslib_null_target | `:Mac OS Folder:System Libraries:AppleEventsBundle:AppleEventsLib` | code | beside the words in `../stage4b.c`: window_new[] in aelib_null_target_fork() |
| coreresources_map_body_check | `:Mac OS Folder:System Libraries:CoreResources` | code | `coreresources_map_body_check.S`; `SMALL_PATCHES.md` (2 rows) |
| fontobjects_directory_check | `:Mac OS Folder:System Libraries:FontObjectsBundle` | code | `fontobjects_directory_check.S` |
| patches_unimplemented_trap_set | `:Mac OS Folder:System Libraries:RuntimeBundle:Patches` | code | `SMALL_PATCHES.md` (13 rows) |
| lowmem_hwcfgflags | `:Mac OS Folder:System Libraries:LowMem` | code | beside the words in `../stage4b.c`: hwcfg_new[] |
| appleeventslib_handler_result_sign | `:Mac OS Folder:System Libraries:AppleEventsBundle:AppleEventsLib` | code | `SMALL_PATCHES.md` (2 rows) |
| emulator_ostrap_spelling_retry | `:Mac OS Folder:System Libraries:68kEnvironment:Emulator` | code | `emulator_ostrap_spelling_retry.S`; `SMALL_PATCHES.md` (2 rows) |
| patches_shared_record_copy | `:Mac OS Folder:System Libraries:RuntimeBundle:Patches` | code | `SMALL_PATCHES.md` (11 rows) |
| windows_context_layer_type | `:Mac OS Folder:System Libraries:Windows:Windows` | code | `SMALL_PATCHES.md` (1 row) |
| windows_float_wdef_class | `:Mac OS Folder:System Libraries:Windows:Windows` | code | `windows_float_wdef_class.S` |
| resources_rejoin_chain_priority | `:Mac OS Folder:System Libraries:Resources` | code | `resources_rejoin_chain_priority.S` |
| privateinterfacelib_fragregisterfilelibs | `:Mac OS Folder:System Libraries:RuntimeBundle:PrivateInterfaceLib` | data or resources | no code; done by `apply_privateinterfacelib_fragregisterfilelibs()` in `../stage4b.c` |
| appleeventslib_desc_info_owner | `:Mac OS Folder:System Libraries:AppleEventsBundle:AppleEventsLib` | code | `appleeventslib_desc_info_owner.S` |
| resources_decompress_limits | `:Mac OS Folder:System Libraries:Resources` | code | `source/copland/system/resource_decompress_limits.c` and `config/pef/resource_decompress_limits.ld` (the code written over the two decompressors); `SMALL_PATCHES.md` (4 rows) |
| finder_keep_start_folder | `:Mac OS Folder:Finder` | code | `SMALL_PATCHES.md` (9 rows) |
| fbufati_setsyncs_crtc | `:Mac OS Folder:Hardware Support:FBufATIPlugin` | code | `fbufati_setsyncs_crtc.S` |
| menus_item_title_release | `:Mac OS Folder:System Libraries:MenusBundle` | code | `menus_item_title_release.S` |
| gx_reset_public_entry_depth | `:Mac OS Folder:System Libraries:GXCoreGraphics` | code | `gx_reset_public_entry_depth.S` |
| nvram_heathrow_direct | `:Mac OS Folder:Hardware Support:NVRAMCudaPluginGrC` | code | `nvram_heathrow_direct.S` |
| files_async_record_release | `:Mac OS Folder:System Libraries:Files` | code | `files_async_record_release.S` |
| displays_apply_saved_prefs | `:Mac OS Folder:System Libraries:Displays` | code | `SMALL_PATCHES.md` (1 row) |
| quickdrawtext_narrow_glyphs | `:Mac OS Folder:System Libraries:QuickdrawText` | code | `quickdrawtext_narrow_glyphs.S` |
| theme_bw_picture_lists | `:Mac OS Folder:Themes:Default Theme`, `:Mac OS Folder:Themes:Z Theme` | data or resources | no code; done by `apply_theme_bw_picture_lists()` in `../stage4b.c` |
| appearancebundle_frame_rings | `:Mac OS Folder:System Libraries:AppearanceBundle` | code | `appearancebundle_frame_rings.S` |
| systemprocess_one_finder | `:Mac OS Folder:System Libraries:SystemProcess` | code | `systemprocess_one_finder.S` |
| power_family_install | `:Mac OS Folder:System Libraries:InputDevices`, `:Mac OS Folder:System Libraries:Power`, `:Mac OS Folder:Hardware Support:PowerServer` | our programs installed | `InputDevices`: `source/copland/system/input_devices_library.c`; `Power`: `source/copland/system/power_library.c`; `PowerServer`: `source/copland/system/power_server.c` |
| sound_output_install | `:Mac OS Folder:System Libraries:SoundFPI`, `:Mac OS Folder:Hardware Support:AwacsGCPlugIn` | our programs installed | `SoundFPI`: `source/copland/system/sound_family_interface.c`; `AwacsGCPlugIn`: `source/copland/drivers/awacs_plugin.c` |
| sound_family_output_info | `:Mac OS Folder:Hardware Support:SoundFamily` | code | `sound_family_output_info.S` |
| sound_component_volume | `:Mac OS Folder:System Libraries:SoundBundle` | code | `sound_component_volume.S`; `SMALL_PATCHES.md` (5 rows) |
| kernelcore_evnt_max | `:Mac OS Folder:System Libraries:KernelCore` | code | `SMALL_PATCHES.md` (1 row) |
| kernelcore_msg_timer_cancel | `:Mac OS Folder:System Libraries:KernelCore` | code | `kernelcore_msg_timer_cancel.S` |
| kernelcore_stack_pop_atomic | `:Mac OS Folder:System Libraries:KernelCore` | code | `kernelcore_stack_pop_atomic.S` |
| early_pool_for_ceiling | `:Mac OS Folder:System Libraries:MemAllocatorGlobals`, `:Mac OS Folder:System Libraries:MemAllocators` | code | `SMALL_PATCHES.md` (2 rows) |
| gestalt_hardware_hook | `:Mac OS Folder:System Libraries:Gestalt` | code | `SMALL_PATCHES.md` (1 row); beside the words in `../stage4b.c`: apply_gestalt_hardware_hook() |
| block_storage_server | `:Mac OS Folder:Hardware Support:BlockStorageServer` | our program installed | `BlockStorageServer`: `source/copland/drivers/block_storage_server_d11e4.c` |
| add_vectors_file | `:Mac OS Folder:System Libraries:68kEnvironment:68kExceptionVectors` | our program installed | `68kExceptionVectors`: `source/copland/system/blue_box_68k_exception_vectors.c` |
| add_gestalt_library | `:Mac OS Folder:System Libraries:GestaltHardware` | our program installed | `GestaltHardware`: `source/copland/system/gestalt_hardware.c` |
| sounds_monitors_install | `:Mac OS Folder:Extensions:Control Panels Startup`, `:Mac OS Folder:Control Panels:Sounds & Monitors` | our programs installed | `ControlPanelsStartup`: `source/copland/system/control_panels_startup.c`; `SoundsMonitors`: `source/copland/system/sounds_monitors.c` |
| quickdraw_clip_row_end | `:Mac OS Folder:System Libraries:Quickdraw` | code | `quickdraw_clip_row_end.S` |
| quickdraw_16to32_left_out_dots | `:Mac OS Folder:System Libraries:Quickdraw` | code | `SMALL_PATCHES.md` (1 row) |
| shutdown_helper_install | `:Mac OS Folder:Shut Down Helper`, `:Mac OS Folder:Restart Helper` | our program installed | `ShutdownHelper`: `source/copland/system/shutdown_helper.c` |
| finder_shutdown_asks | `:Mac OS Folder:Finder` | code | `finder_shutdown_asks.S`; `SMALL_PATCHES.md` (1 row) |
| disk_rest | `:Mac OS Folder:System Libraries:BSSCSIDiskApple`, `:Mac OS Folder:Hardware Support:BSSCSIDisk` | our program installed | `BSDiskRest`: `source/copland/drivers/bs_disk_rest.c` |
| files_allocate_count | `:Mac OS Folder:System Libraries:Files` | code | `SMALL_PATCHES.md` (2 rows) |
| components_connection_list | `:Mac OS Folder:System Libraries:Components` | code | `SMALL_PATCHES.md` (5 rows) |
| components_moved_table | `:Mac OS Folder:System Libraries:Components` | code | `components_moved_table.S` |
| components_moved_instances | `:Mac OS Folder:System Libraries:Components` | code | `components_moved_instances.S` |
| sound_shared_output | `:Mac OS Folder:System Libraries:SoundBundle` | code | `sound_shared_output.S`; `SMALL_PATCHES.md` (5 rows) |
| sound_output_rate | `:Mac OS Folder:System Libraries:SoundBundle` | code | `sound_output_rate.S`; `SMALL_PATCHES.md` (3 rows) |
| sound_input_install | `:Mac OS Folder:System Libraries:SoundBundle`, `:Mac OS Folder:System Libraries:SoundInput` | code + our program installed | `sound_input_install.S`; `SMALL_PATCHES.md` (2 rows); `SoundInput`: `source/copland/system/sound_input_copland.c`, `source/copland/system/sound_input_core.c`, `source/copland/system/sound_recorder.c`, `source/copland/system/sound_recorder_mac.c` |
| sleep_helper_install | `:Mac OS Folder:Sleep Helper` | our program installed | `SleepHelper`: `source/copland/system/sleep_helper.c` |
| finder_sleep_item | `:Mac OS Folder:Finder` | code | `SMALL_PATCHES.md` (3 rows); beside the words in `../stage4b.c`: finder_sleep_code() |
| energy_install | `:Mac OS Folder:Control Panels:Energy` | our program installed | `Energy`: `source/copland/system/energy.c` |
| hfsfs_busy_unmount_mark | `:Mac OS Folder:System Libraries:HFSFileSystem` | code | `hfsfs_busy_unmount_mark.S`; `SMALL_PATCHES.md` (3 rows) |
| lists_missing_cell_length | `:Mac OS Folder:System Libraries:Lists` | code | `SMALL_PATCHES.md` (1 row) |
| resources_map_changed | `:Mac OS Folder:System Libraries:Resources` | code | `resources_map_changed.S`; `SMALL_PATCHES.md` (10 rows) |
| coreresources_tree_links | `:Mac OS Folder:System Libraries:CoreResources` | code | `SMALL_PATCHES.md` (3 rows) |
| resources_renamed_lookup | `:Mac OS Folder:System Libraries:Resources` | code | `resources_renamed_lookup.S`; `SMALL_PATCHES.md` (10 rows) |
| lists_last_click_glue | `:Mac OS Folder:System Libraries:Lists` | code | `SMALL_PATCHES.md` (1 row) |
| intermediatelibs_struct_results | `:Mac OS Folder:System Libraries:68kEnvironment:IntermediateLibsBundle` | code | beside the words in `../stage4b.c`: find_script_run_glue[] |
| quicktime_library_install | `:Mac OS Folder:System Libraries:QuickTimeLib` | data or resources | no code of ours and none patched: Apple's complete QuickTimeLib from the user's own release is put in place; `apply_quicktime_library_install()` in `../stage4b.c` edits data and resources only |
| psmotherboard_gc_bat_supervisor | `:Mac OS Folder:Hardware Support:PSMotherboard` | code | `SMALL_PATCHES.md` (1 row) |
| placeholder_panels_install | `:Mac OS Folder:Control Panels:` Apple Menu Options, Speech, Startup Disk, TCP/IP, File Exchange, File Sharing, CloseView, Control Strip, DialAssist, Easy Access, FontSync, Internet, Keychain Access, Location Manager, Modem, Multiple Users, Numbers, QuickTime™ Settings, Remote Access, Text, USB Printer Sharing, Web Sharing, Software Update | our program installed | `PlaceholderPanels`: `source/copland/system/placeholder_panels.c` |
| small_panels_install | `:Mac OS Folder:Control Panels:` Appearance, Extensions Manager, ColorSync, Date & Time, General Controls, Keyboard, Map, Memory, Launcher, Mouse, File Synchronization | our programs installed | `AppearancePanel`: `source/copland/system/appearance_panel.c`; `ExtensionsManager`: `source/copland/system/extensions_manager.c`; `ColorSyncPanel`: `source/copland/system/colorsync_panel.c`; `DateTimePanel`: `source/copland/system/date_time_panel.c`; `GeneralControls`: `source/copland/system/general_controls.c`; `KeyboardPanel`: `source/copland/system/keyboard_panel.c`; `MapPanel`: `source/copland/system/map_panel.c`; `MemoryPanel`: `source/copland/system/memory_panel.c`; `LauncherPanel`: `source/copland/system/launcher_panel.c`; `MousePanel`: `source/copland/system/mouse_panel.c`; `FileSyncPanel`: `source/copland/system/file_sync_panel.c` |
| apple_menu_control_panels_alias | `:Mac OS Folder:Apple Menu Items:Control Panels` | data or resources | no code; done by `apply_apple_menu_control_panels_alias()` in `../stage4b.c` |
| aedatamodel_list_coercion | `:Mac OS Folder:System Libraries:AEDataModel` | code | `SMALL_PATCHES.md` (3 rows); beside the words in `../stage4b.c`: aedml_words[] |
| finder_resolve_alias_tokens | `:Mac OS Folder:Finder` | code | `SMALL_PATCHES.md` (1 row); beside the words in `../stage4b.c`: finder_resolve_code() |
| finder_apple_menu_doc_to_finder | `:Mac OS Folder:Finder` | code | `SMALL_PATCHES.md` (1 row) |
| finder_apple_menu_folder_alias_submenu | `:Mac OS Folder:Finder` | code | `SMALL_PATCHES.md` (1 row); beside the words in `../stage4b.c`: finder_fsub_code() |
| hfsfs_gone_disk_unmount | `:Mac OS Folder:System Libraries:HFSFileSystem` | code | `hfsfs_gone_disk_unmount.S`; `SMALL_PATCHES.md` (1 row) |
| inputdevices_removed_ends_plugin | `:Mac OS Folder:Hardware Support:InputDevicesServer` | code | `inputdevices_removed_ends_plugin.S`; `SMALL_PATCHES.md` (3 rows) |
| fscommon_failed_read_releases | `:Mac OS Folder:System Libraries:FSCommon` | code | `fscommon_failed_read_releases.S`; `SMALL_PATCHES.md` (1 row) |
| hfsfs_gone_disk_close | `:Mac OS Folder:System Libraries:HFSFileSystem` | code | `hfsfs_gone_disk_close.S`; `SMALL_PATCHES.md` (1 row) |
| hfsfs_supports_request_bound | `:Mac OS Folder:System Libraries:HFSFileSystem` | code | `SMALL_PATCHES.md` (1 row) |
| hfsfs_paging_limit_protect | `:Mac OS Folder:System Libraries:HFSFileSystem` | code | `hfsfs_paging_limit_protect.S`; `SMALL_PATCHES.md` (8 rows) |
| hfsfs_exchange_drops_cache | `:Mac OS Folder:System Libraries:HFSFileSystem` | code | `hfsfs_exchange_drops_cache.S`; `SMALL_PATCHES.md` (3 rows) |
| hfsfs_exchange_moves_extents | `:Mac OS Folder:System Libraries:HFSFileSystem` | code | `../ppc/hfs_exchange_extents.c` and `../ppc/veneers.S` (the appended code); `SMALL_PATCHES.md` (1 row) |
| themes_default_menu_scroll_arrows | `:Mac OS Folder:Themes:Default Theme` | data or resources | no code; done by `apply_themes_default_menu_scroll_arrows()` in `../stage4b.c` |
| old_monitors_panel_remove | `:Mac OS 8 Applications:MonitorsCP.ppc` | data or resources | no code; done by `apply_old_monitors_panel_remove()` in `../stage4b.c` |
| usb_family_install | `:Mac OS Folder:System Libraries:USBLib`, `:Mac OS Folder:Hardware Support:USBOHCIPlugIn`, `:Mac OS Folder:Hardware Support:USBServer`, `:Mac OS Folder:Hardware Support:USBStorage`, `:Mac OS Folder:Hardware Support:USBKeyboard`, `:Mac OS Folder:Hardware Support:USBMouse`, `:Mac OS Folder:System Libraries:USBPrinterLib` | our programs installed | `USBLib`: `source/copland/drivers/usb/usb_lib.c`, `source/copland/drivers/usb/usb_lib_d11e4.c`; `USBOHCIPlugIn`: `source/copland/drivers/usb/usb_ohci_d11e4.c`, `source/copland/drivers/usb/ohci_core.c`, `source/copland/drivers/usb/usb_ohci_table.c`; `USBServer`: `source/copland/drivers/usb/usb_server_d11e4.c`, `source/copland/drivers/usb/usb_server.c`, `source/copland/drivers/usb/usb_core.c`, `source/copland/drivers/usb/usb_proxy.c`; `USBStorage`: `source/copland/drivers/usb/usb_msc_d11e4.c`, `source/copland/drivers/usb/usb_msc.c`; `USBKeyboard`: `source/copland/drivers/usb/usb_hid_d11e4.c`, `source/copland/drivers/usb/usb_hid.c`; `USBMouse`: `source/copland/drivers/usb/usb_hid_d11e4.c`, `source/copland/drivers/usb/usb_hid.c`; `USBPrinterLib`: `source/copland/drivers/usb/usb_printer.c` |
| palettes_unlock_ctable | `:Mac OS Folder:System Libraries:Palettes` | code | `SMALL_PATCHES.md` (1 row) |
| start_library_install | `:Mac OS Folder:System Libraries:Start` | our program installed | `Start`: `source/copland/system/start_library.c` |
| shutdown_warning_install | `:Mac OS Folder:Shut Down Warning` | our program installed | `ShutdownWarning`: `source/copland/system/shutdown_warning.c` |
| navigation_documents_folder | `:Mac OS Folder:System Libraries:Navigation` | code | `navigation_documents_folder.S`; `SMALL_PATCHES.md` (1 row) |
| nvram_server_read_reply | `:Mac OS Folder:Hardware Support:NVRAMServer` | code | `SMALL_PATCHES.md` (7 rows) |
| gx_window_clip_follows_visrgn | `:Mac OS Folder:System Libraries:GXCoreGraphics` | code | `gx_window_clip_follows_visrgn.S`; `SMALL_PATCHES.md` (1 row) |
| appleevents_resend_keeps_reply | `:Mac OS Folder:System Libraries:AppleEventsBundle:AppleEventsPreemptive` | code | `appleevents_resend_keeps_reply.S`; `SMALL_PATCHES.md` (1 row) |
| synchronization_waiter_leave | `:Mac OS Folder:System Libraries:Synchronization` | code | `synchronization_waiter_leave.S`; `SMALL_PATCHES.md` (10 rows) |
| opentransport_stream_close_byte | `:Mac OS Folder:System Libraries:OpenTransportLib` | code | `opentransport_stream_close_byte.S`; `SMALL_PATCHES.md` (1 row) |
| fsdispatch_trailer_guard | `:Mac OS Folder:System Libraries:FSDispatch` | code | `SMALL_PATCHES.md` (1 row); beside the words in `../stage4b.c`: fsd_guard_pef() |
| fsdispatch_array_guard | `:Mac OS Folder:System Libraries:FSDispatch` | code | `SMALL_PATCHES.md` (1 row); beside the words in `../stage4b.c`: fsd_guard_pef() and fsd_array_stub() |
| fsdispatch_area_guard | `:Mac OS Folder:System Libraries:FSDispatch` | code | `SMALL_PATCHES.md` (1 row); beside the words in `../stage4b.c`: the area branch of fsd_guard_pef() |
| inputdevices_getdata_check | `:Mac OS Folder:Hardware Support:InputDevicesServer` | code | `SMALL_PATCHES.md` (1 row); beside the words in `../stage4b.c`: indevchk_words[] |
| filemanagercore_newstore_check | `:Mac OS Folder:System Libraries:FileManagerCore` | code | `SMALL_PATCHES.md` (1 row); beside the words in `../stage4b.c`: fmcchk_words[] |
| processserver_request_checks | `:Mac OS Folder:Server Libraries:ProcessServer` | code | `processserver_request_checks.S`; `SMALL_PATCHES.md` (10 rows) |
| nameregistry_message_sizes | `:Mac OS Folder:System Libraries:NameRegistryServer` | code | `nameregistry_message_sizes.S` |
| nvram_server_request_checks | `:Mac OS Folder:Hardware Support:NVRAMServer` | code | `nvram_server_request_checks.S`; `SMALL_PATCHES.md` (13 rows) |
| devicemanager_request_checks | `:Mac OS Folder:Hardware Support:DeviceManagerServer` | code | `devicemanager_request_checks.S`; `SMALL_PATCHES.md` (13 rows) |
| soundfamily_request_checks | `:Mac OS Folder:Hardware Support:SoundFamily` | code | `soundfamily_request_checks.S`; `SMALL_PATCHES.md` (6 rows) |
| framebufferserver_request_checks | `:Mac OS Folder:Hardware Support:FrameBufferServer` | code | `framebufferserver_request_checks.S`; `SMALL_PATCHES.md` (7 rows) |
| notificationserver_request_checks | `:Mac OS Folder:Extensions:NotificationServer` | code | `notificationserver_request_checks.S`; `SMALL_PATCHES.md` (3 rows) |
| eppcserver_request_checks | `:Mac OS Folder:Server Libraries:EPPCServer` | code | `eppcserver_request_checks.S`; `SMALL_PATCHES.md` (1 row) |
| adbserver_request_size | `:Mac OS Folder:Hardware Support:ADBServer` | code | `adbserver_request_size.S`; `SMALL_PATCHES.md` (1 row) |
| simpleserial_request_checks | `:Mac OS Folder:Server Libraries:SimpleSerialServer` | code | `simpleserial_request_checks.S`; `SMALL_PATCHES.md` (3 rows) |
| scsiserver_request_checks | `:Mac OS Folder:Hardware Support:SCSIServer` | code | `scsiserver_request_checks.S`; `SMALL_PATCHES.md` (2 rows) |
| inputdevadbmouse_flat_gain | `:Mac OS Folder:Hardware Support:InputDevADBMouse` | code | `SMALL_PATCHES.md` (1 row) |
| input_family_install | `:Mac OS Folder:System Libraries:CursorDevices`, `:Mac OS Folder:Preferences:Keyboard Preferences`, `:Mac OS Folder:Control Panels:Easy Access` | our programs installed | `EasyAccessPanel`: `source/copland/system/easy_access_panel.c`; `CursorDevices`: `source/copland/system/cursor_devices_library.c` |
| b20_library_panels_install | `:Mac OS Folder:System Libraries:InternetConfig`, `:Mac OS Folder:Control Panels:Internet`, `:Mac OS Folder:Control Panels:QuickTime™ Settings`, `:Mac OS Folder:Control Panels:FontSync` | our programs installed | `InternetConfig`: `source/copland/system/internet_config.c`; `InternetPanel`: `source/copland/system/internet_panel.c`; `QuickTimePanel`: `source/copland/system/quicktime_panel.c`; `FontSyncPanel`: `source/copland/system/fontsync_panel.c` |
| control_strip_library_install | `:Mac OS Folder:System Libraries:ControlStrip` | our program installed | `ControlStrip`: `source/copland/system/control_strip_library.c` |
| control_strip_install | `:Mac OS Folder:Extensions:Control Strip Extension`, `:Mac OS Folder:Control Panels:Control Strip`, `:Mac OS Folder:Control Strip Modules:Monitor Depth`, `:Mac OS Folder:Control Strip Modules:Sound Volume` | our programs installed | `ControlStripHelper`: `source/copland/system/control_strip_helper.c`; `ControlStripPanel`: `source/copland/system/control_strip_panel.c`; `ControlStripDisplay`: `source/copland/system/control_strip_module_display.c`; `ControlStripSound`: `source/copland/system/control_strip_module_sound.c` |
| appmenu_options_install | `:Mac OS Folder:System Libraries:AppleMenuOptions`, `:Mac OS Folder:Control Panels:Apple Menu Options` | our programs installed | `AppleMenuOptions`: `source/copland/system/apple_menu_options.c`; `AppleMenuOptionsPanel`: `source/copland/system/apple_menu_options_panel.c` |
| finder_recent_items | `:Mac OS Folder:Finder` | code | `finder_recent_items.S`; `SMALL_PATCHES.md` (6 rows) |
| finder_dead_port_restore | `:Mac OS Folder:Finder` | code | `SMALL_PATCHES.md` (5 rows); beside the words in `../stage4b.c`: finder_deadport_caves() and finder_deadport_save() |
| block_storage_extras_install | `:Mac OS Folder:System Libraries:RAMDisk`, `:Mac OS Folder:Hardware Support:BSPCPar`, `:Mac OS Folder:Hardware Support:BSPCSubStore`, `:Mac OS Folder:Hardware Support:RAMDiskServer`, `:Mac OS Folder:Hardware Support:BSRAMDisk` | our programs installed | `RAMDisk`: `source/copland/system/ramdisk_library.c`; `BSPCPar`: `source/copland/drivers/bs_pc_par.c`; `BSPCSubStore`: `source/copland/drivers/bs_pc_substore.c`; `RAMDiskServer`: `source/copland/system/ramdisk_server.c`; `BSRAMDisk`: `source/copland/drivers/bs_ram_disk.c` |
| startup_disk_panel_install | `:Mac OS Folder:Control Panels:Startup Disk` | our program installed | `StartupDiskPanel`: `source/copland/system/startup_disk_panel.c` |
| theming_studio_install | `:Mac OS 8 Applications:Theming Studio` | our program installed | `ThemingStudio`: `source/copland/system/theming_studio.c` |
| viewer_install | `:Desktop`, `:Mac OS 8 Applications:Viewer` | our program installed | `Viewer`: `source/copland/system/viewer.c` |
| numbers_panel_install | `:Mac OS Folder:Control Panels:Numbers` | our program installed | `NumbersPanel`: `source/copland/system/numbers_panel.c` |
| system_machine_names | `:Mac OS Folder:System` | data or resources | no code; done by `apply_system_machine_names()` in `../stage4b.c` |
| euro_fonts_install | `:Mac OS Folder:Fonts:` Chicago, Courier, Geneva, Helvetica, Monaco, New York, Palatino, Times, Truth; `:Mac OS Folder:` System | data or resources | no code; done by `apply_euro_fonts_install()` in `../stage4b.c`, and `../euro_fonts.c` |
| pc_volumes_install | `:Mac OS Folder:Hardware Support:BSPCVolPar`, `:Mac OS Folder:Hardware Support:BSPCVolStore` | our programs installed | `BSPCVolPar`: `source/copland/drivers/bs_pcvol_par.c`; `BSPCVolStore`: `source/copland/drivers/bs_pcvol.c`, `source/copland/pcdisk/*.c` |
| appearance_startup_trial | `:Mac OS Folder:System Libraries:AppearanceBundle` | code | `appearance_startup_trial.S` |
| revamped_copper_install | `:Mac OS Folder:Themes:Revamped Copper` | data or resources | no code; done by `apply_revamped_copper_install()` in `../stage4b.c` |
| panel_icons_install | `:Mac OS Folder:Control Panels:` Appearance, Apple Menu Options, Speech, TCP/IP, Extensions Manager, File Exchange, Control Strip, Date & Time, Keyboard, Keychain Access, DialAssist, File Sharing, File Synchronization | data or resources | no code; done by `apply_panel_icons_install()` in `../stage4b.c` |
| finder_about_layout | `:Mac OS Folder:Finder` | data or resources | no code; done by `apply_finder_about_layout()` in `../stage4b.c` |
| page_allocator_rebuild | `:Mac OS Folder:System Libraries:PageAllocator` | our program installed | `PageAllocator`: `source/copland/kernel/page_allocator.c` |
| network_install_preflight | none (it checks and writes nothing) | data or resources | no code; done by `apply_network_install_preflight()` in `../stage4b.c` |
| network_libraries_install | `:Mac OS Folder:System Libraries:` OTNetConfiguratorLib, OTNetStackLib, OTInetClientLib, OTModl$tcp, OTModl$udp, OTModl$rawip, OTModl$dnr; `:Mac OS Folder:TCP/IP Holder` | our programs installed | in `source/copland/net/`: `OTNetConfiguratorLib`: `otmod/net_configurator.c`; `OTNetStackLib`: `otmod/otmod_core.c`, `otmod/otmod_os_ot.c`, `otmod/otmod_libc.c`, `stack/*.c`, `tpi/*.c`, `dlpi/*.c`, `port/*.c`, and `third_party/lwip/` with its patches; `OTModl$...`: `otmod/otmod_mod.c`; `OTInetClientLib`: `otmod/inetclient.c`, `otmod/otinetclient.c`; `TCPIPHolder`: `otmod/tcpip_holder.c` |
| opentransport_configurator_name | `:Mac OS Folder:System Libraries:OpenTransportLib` | data or resources | no code; one library name in the data fork, done by `apply_opentransport_configurator_name()` in `../stage4b.c` |
| inputdevices_timing_hook_install | `:Mac OS Folder:System Libraries:InputDevices` | our program installed | `InputDevices`: `source/copland/system/input_devices_library.c` |
| control_panels_startup_network_install | `:Mac OS Folder:Extensions:Control Panels Startup` | our program installed | `ControlPanelsStartup`: `source/copland/system/control_panels_startup.c` |
| third_party_notices_install | `:Mac OS Folder:Third-Party Notices` | data or resources | no code; the text is `config/notices/third_party_notices.txt` |
| ethernet_pci_reopen | `:Mac OS Folder:Hardware Support:EthernetPCIBuiltIn` | code | `ethernet_pci_reopen.S` |
| tcpip_panel_install | `:Mac OS Folder:Control Panels:TCP/IP` | our program installed | `TCPIPPanel`: `source/copland/system/tcpip_panel.c` |
| catalog_clear_start_blocks | the catalog of the volume | data or resources | no code; done by `../goldenpatch.c` and the libraries it calls (`tools/host/libcoplandhost`) |

## Not run by the patcher

| what | why it is not run | where the source is |
|---|---|---|
| `system_menus_add` | commented out of the operation table | `../stage4b.c` |
| `simpleserial_held_checks` | commented out of the operation table | `simpleserial_held_checks.S` |
| `scsiserver_held_checks` | commented out of the operation table | `scsiserver_held_checks.S` |
| `eppcserver_hostproof_repairs`, `adbserver_hostproof_repairs` | for host tests only | the `.S` files of the same names |
| `framebufferserver_request_checks_host_only`, `notificationserver_request_checks_host_only` | for host tests only | the `.S` files of the same names and `SMALL_PATCHES.md` |
| `b2s_MacOSLoader` | only with `--perm-pool-2mb`, which the release builds do not use | `SMALL_PATCHES.md` |
| `pdm_input_patch` | `../pdm_input_patch.c` is not called by goldenpatch, only by its unit test | `pdm_input_patch.S` |

Outside goldenpatch, and not listed here:

- The Power Macintosh 7100 disk gets a disk driver partition, two `System` resources, the loader's boot
  settings, a two-byte boot block change, a partition map value and the 1 MB + 1 MB early pool. The source is
  [`tools/host/pm7100disk`](../../pm7100disk/README.md).
- The tool that makes the end-user images, [`tools/host/enduserpatch`](../../enduserpatch/enduserpatch.c), also
  replaces 13 debugger trap words with `nop`.

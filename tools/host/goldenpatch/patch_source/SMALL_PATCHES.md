# Patches of one or two instructions

The patches of `goldenpatch` that are too small for an assembly file of their own: mostly the one instruction
that sends Apple's code to our code, or that changes a value or a branch. The longer code has its own `.S` file
in this folder. `COVERAGE.md` lists every operation and says where its source is.

- Offsets are in the code section of the file's code fragment, unless the row says otherwise.
- `<angle brackets>` name a piece of our appended code; it starts at the old end of the code section.
- The instructions are written for reading. The bytes the patcher writes are in `../stage4b.c`,
  `../golden_b2s.c` and `../golden_prepatches.c`; those files decide if the two ever differ.
- Apple's original instructions are not written here.

## The patches, in the order the patcher applies them

| operation | file on the disk | code offset | new instruction | what it does |
|---|---|---|---|---|
| prepatch_f11 | :Mac OS Folder:Mac OS Loader | fork offset 0x63BB (one byte) (image 0x3EC7B8) | li r8,0 | readKeyMap |
| prepatch_f12 | :Mac OS Folder:Hardware Support:SCSIMeshPlugin | 0x2298 (image 0x2265CF8) | b .+0x78 | ID check |
| prepatch_f13a | :Mac OS Folder:Hardware Support:SCSIServer | 0x55B8 (image 0x228CB08) | b .+0x24 | DFMRemovePlugIns: ble made unconditional |
| prepatch_f13b_1 | :Mac OS Folder:Hardware Support:PCIBanditPlugin | 0x0F00 (image 0x2235020) | b .+0x6F4 | Type 0 goes to the Mechanism #1 path |
| prepatch_f13b_2 | :Mac OS Folder:Hardware Support:PCIBanditPlugin | 0x1618 (image 0x2235738) | oris r5,r5,0x8000 | Mechanism #1 enable bit |
| prepatch_f13b_3 | :Mac OS Folder:Hardware Support:PCIBanditPlugin | 0x1668 (image 0x2235788) | addis r9,r9,0x0CC0 | CfgAddr 0xFEC00000 |
| prepatch_f13b_4 | :Mac OS Folder:Hardware Support:PCIBanditPlugin | 0x1684 (image 0x22357A4) | addis r12,r12,0x0CE0 | CfgData 0xFEE00000 |
| prepatch_f15a | :Mac OS Folder:Hardware Support:PSMotherboard | 0x421C (image 0x224EBDC) | addi r4,r1,0x50 | mesh interrupt service uses Heathrow IRQ 0x0C |
| prepatch_f20 | :Mac OS Folder:System Libraries:68kEnvironment:Emulator | 0x016C (image 0x1FDD03C) | addi r6,r6,40 | Init68KEmulator +40 instead of +16 |
| prepatch_f21 | :Mac OS Folder:Hardware Support:PSMotherboard | 0x60D8 (image 0x2250A98) | b .+0x30 | skips the missing /platinum node |
| prepatch_f22_1 | :Mac OS Folder:Hardware Support:PSMotherboard | 0x47C4 (image 0x224F184) | b 0x60DC | into the DBAT3 code |
| b2s_Timer (BASE-TimeManager-323) | :Mac OS Folder:System Libraries:Timer | 0x09FC | b .+0x11C | replaced unconditionally by a forward branch (reason not recorded) |
| b2s_OpenTptATalk | :Mac OS Folder:System Libraries:OpenTptAppleTalkLib | 0x28B0 (member 6 of the file) | nop | a call in TeardownATConfig is removed |
| b2s_MemAllocators | :Mac OS Folder:System Libraries:MemAllocators | 0x0908, 0x440C, 0x442C, 0x44C8, 0x44E8 | lis rX,0x10 | chunk bound 1 MB instead of 256 KB (b2s_apply.c) |
| b2s_Quickdraw_F01 | :Mac OS Folder:System Libraries:Quickdraw | 0x26C40 | beq .+0x2FC | F-01, _eDisposePixPat: the branch goes further on |
| b2s_Quickdraw_F24q | :Mac OS Folder:System Libraries:Quickdraw | 0x5F5BC, 0x5F5CC | nop (2 places) | InitializeCursors: two stores through a null pointer removed |
| b2s_Finder (B2-Finder-Copy-1463) | :Mac OS Folder:Finder | 0x2420 (the first of the ten places) | b .+0x14 | an assert is always skipped |
| b2s_Finder (B2-Finder-List.cp:194, 319, 403, 426, 653, 918; FSObject.cp:2768, 2775, 2779) | :Mac OS Folder:Finder | 0x2888, 0x2B1C, 0x2CB8, 0x3524, 0x3904, 0x73FA4, 0x7401C, 0x74044, 0xB5704 | b .+0x14 | the named assert is always skipped (9 places) |
| b2s_Finder (B2-Finder-'List_has_loops') | :Mac OS Folder:Finder | 0x34B8 | b .+0x10 | that assert is always skipped |
| b2s_Windows_F04 (F-04a-null-neg1) | :Mac OS Folder:System Libraries:Windows:Windows | 0x1D3AC, 0x1D3BC | beq .+0x80 ; beq cr1,.+0x70 | invalid WindowRef (null or -1) branches |
| b2s_Windows_F04 (F-04a) | :Mac OS Folder:System Libraries:Windows:Windows | 0x1D410 | bne .+0x1C | F-04, new branch condition |
| b2s_Windows_F04 (F-04b) | :Mac OS Folder:System Libraries:Windows:Windows | 0x521C | beq .+0x3C | F-04, new branch condition |
| b2s_IconServer | :Mac OS Folder:System Libraries:IconServer | 0x8DA4 | b .+0x3C | F-05, assert skipped |
| b2s_Navigation | :Mac OS Folder:System Libraries:Navigation | 0x52A84 | b .+0x3C | F-05, assert skipped |
| b2s_Dialogs (F-06) | :Mac OS Folder:System Libraries:Dialogs | 0x2230 | b .+0x38 | F-06, assert skipped |
| b2s_Windows_F23b (4 places) | :Mac OS Folder:System Libraries:Windows:Windows | 0x11DEC, 0x11E64, 0x12D20, 0x12D98 | li r5,0x6E63 ; addis r5,r5,0x7267 | asks for 'rgnc', the type the sender put |
| gossamer_identity | :Mac OS Folder:Hardware Support:PSMotherboard | 0x6CEC | b <appended stub> | box number chosen by the stub (AAPL,Gossamer = 4, else 0) |
| hilists_menuproc_guard | :Mac OS Folder:System Libraries:HIPanelsBundle:HILists | 0xB300 | bl <appended stub> | GetResInfo skipped for a nil menuProc |
| hilists_menuproc_guard | :Mac OS Folder:System Libraries:HIPanelsBundle:HILists | 0xBEDC | stw r2,20(r1) | appended: keep the TOC pointer |
| hilists_menuproc_guard | :Mac OS Folder:System Libraries:HIPanelsBundle:HILists | 0xBEE0 | cmpwi r3,0 | appended: is menuProc nil? |
| hilists_menuproc_guard | :Mac OS Folder:System Libraries:HIPanelsBundle:HILists | 0xBEE4 | beqlr- | appended: nil, so return without calling GetResInfo |
| hilists_menuproc_guard | :Mac OS Folder:System Libraries:HIPanelsBundle:HILists | 0xBEE8 | b 0xbdc0 | appended: go on to HILists' GetResInfo glue |
| files_zero_write | :Mac OS Folder:System Libraries:Files | 0x13420 | bl <appended stub> | a 0-byte write is answered with noErr |
| hfsfs_mapped_append | :Mac OS Folder:System Libraries:HFSFileSystem | 0x0E10 | bl <stub P1> | also remembers the mapped fork's EOF |
| hfsfs_mapped_append | :Mac OS Folder:System Libraries:HFSFileSystem | 0xB2D4 | b <stub P2> | a mapped path does not conflict with a non-mapped open |
| hfsfs_mapped_append | :Mac OS Folder:System Libraries:HFSFileSystem | 0x91D4 | bl <stub P3> | refuses a write into a mapped range |
| hfsfs_mapped_append | :Mac OS Folder:System Libraries:HFSFileSystem | 0xC0E4 | bl <stub P4> | refuses an EOF below a mapped range |
| processes_exit_hook | :Mac OS Folder:System Libraries:Processes | 0x12A4 | b <appended stub> | calls the exit hook before ExitToShell |
| resources_term_close | :Mac OS Folder:System Libraries:Resources | 0x9B5C | bl 0xA470 | RsrcFile_Close (not DisposeFile) at termination |
| windows_dead_stack_windows | :Mac OS Folder:System Libraries:Windows:Windows | 0x09F8, 0x36AC, 0x31B4, 0x59E0, 0x59F4, 0x5958 | b <its appended stub> | skips a window whose port is in the dead stack range |
| aelib_coercion_fix | :Mac OS Folder:System Libraries:AppleEventsBundle:AppleEventsLib | 0x5C00 | bne cr1,0x5C40 | an existing non-stub coercion entry is replaced, not written through |
| textcommon_nil_out_guard | :Mac OS Folder:System Libraries:TextCommon | 0x208 | b <appended stub> | NIL output pointers go to scratch words |
| menus_nil_out_guard | :Mac OS Folder:System Libraries:MenusBundle (Menus) | 0xF1E0 | b <appended stub> | the same for PtInMenus |
| menus_mdef0_menuproc | :Mac OS Folder:System Libraries:MenusBundle (Menus) | 0x13208 | beq 0x132A4 | an MDEF 0 menu also gets InstallMenuDefinitions |
| menus_mdef0_menuproc | :Mac OS Folder:System Libraries:MenusBundle (Menus) | 0x12FC4 | bl <appended stub> | NewMenu sets menuProc |
| menus_divider_leading_hyphen | :Mac OS Folder:System Libraries:MenusBundle (Menus) | 0x1AD0 | lbz r4,1(r3) / cmpwi r4,0x2D | first character "-" makes a divider (item kind) |
| menus_divider_leading_hyphen | :Mac OS Folder:System Libraries:MenusBundle (Menus) | 0x3E9C | lbz r4,1(r3) / cmpwi r4,0x2D | same test: item disabled |
| menus_divider_leading_hyphen | :Mac OS Folder:System Libraries:MenusBundle (Menus) | 0x55EC | lbz r5,1(r4) / cmpwi r5,0x2D | same test: GetMenuItemType returns 'dvdr' |
| menus_divider_leading_hyphen | :Mac OS Folder:System Libraries:MenusBundle (Menus) | 0x6578 | lbz r8,21(r6) / cmpwi cr1,r8,0x2D | same test: inserted item disabled |
| memory_handle_check | :Mac OS Folder:System Libraries:Memory | 0x12E8, 0x1554, 0x17F4, 0x1B60, 0x2010, 0x38D4, 0x3AB4, 0x3D34, 0x3F70, 0x45D0, 0x478C, 0x4930 | bl <appended checked lookup> | the handle is checked before GetHandleHeap |
| memory_handle_check | :Mac OS Folder:System Libraries:Memory | each site above + 8 | b <that site's appended stub> | a fake handle leaves with noErr |
| patches_trap_hook | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13D8 | b <appended stub> | calls the trap hook after NormalizedSetTrapAddress |
| dialogs_classic_focus | :Mac OS Folder:System Libraries:Dialogs | 0xA68 | b <appended stub> | 7.5.5 focus rule for classic item types |
| dialogs_classic_focus | :Mac OS Folder:System Libraries:Dialogs | 0x2DC | nop | SetDialogKeyboardFocusItem no longer skips an unchanged item |
| quickdraw_gqg_guard | :Mac OS Folder:System Libraries:Quickdraw | 0xAB30 | b <appended guard> | GetQDGlobals survives a bad A5 |
| navigation_default_location | :Mac OS Folder:System Libraries:Navigation | 0x41A44 | b <appended body> | start folder from SFSaveDisk/CurDirStore |
| navigation_putname_select | :Mac OS Folder:System Libraries:Navigation | 0x24078 | bl <appended stub> | the default file name is selected |
| fscommon_trash_closed_buffers | :Mac OS Folder:System Libraries:FSCommon | 0x17600 | b 0x1760C | stale buffers of a closed file are trashed too |
| fontobjects_keep_family_set | :Mac OS Folder:System Libraries:FontObjectsBundle | 0x8B54 | nop / nop | the replaced family record is not freed |
| interrupt_wrappers_full_context | :Mac OS Folder:System Libraries:SoundBundle | 0xE9CC, 0xE9EC | li r3,-1 | all 17 emulator registers saved and restored |
| interrupt_wrappers_full_context | :Mac OS Folder:System Libraries:Retrace | 0xC0C, 0xC3C | li r3,-1 | the same |
| inputdevices_name_from_record | :Mac OS Folder:Hardware Support:InputDevicesServer | 0x6EC | lwz r5,0xAC(r1) / rlwinm r5,r5,29,8,31 | device name from its record address |
| devices_dctl_range | :Mac OS Folder:System Libraries:Devices | 0x1470 | cmplw r4,r3 | a negative unit index fails the bound |
| coreresources_lang_check | :Mac OS Folder:System Libraries:CoreResources | 0xB48C | b <appended stub> | bounds check of each 'lang' resource |
| fontobjects_fond_style_check | :Mac OS Folder:System Libraries:FontObjectsBundle | 0x86F4 | b <appended stub> | checks the FOND style table |
| fontobjects_fond_style_check | :Mac OS Folder:System Libraries:FontObjectsBundle | 0x8714 | b 0x8788 | the FOND copy is no longer freed on success |
| chooser_no_appletalk | :Mac OS Folder:Apple Menu Items:Chooser | 0xAB90 | nop | a failed zone scan gives an empty list |
| chooser_no_appletalk | :Mac OS Folder:Apple Menu Items:Chooser | 0x2E0 | li r31,0 | a failed NBP mapper open gives an empty list |
| aedatamodel_desc_check | :Mac OS Folder:System Libraries:AEDataModel | 0xDC84, 0xDB68, 0x78B8, 0x7784, 0x6608, 0x4EC4, 0x508C, 0xBF9C, 0x43B0 | b <its appended stub> | descriptor is checked first |
| finder_about_enable | :Mac OS Folder:Finder | 0x14AB68 | li r5,0xFF | About This Macintosh is drawn enabled |
| coremenu_nilport_wmgr | :Mac OS Folder:System Libraries:CoreMenusAndControls:CoreMenu | 0x494 | b <appended stub> | a nil port measures in the Window Manager port |
| soundbundle_queue_full_interrupts | :Mac OS Folder:System Libraries:SoundBundle | 0x72CC | bl 0x1D188 / lwz r2,20(r1) | queue-full path re-enables cooperative interrupts |
| memory_purge_debugger_and_memazerr | :Mac OS Folder:System Libraries:Memory | 0xFAA8 | li r11,0 | PurgeAndMakeAlignedSpace no longer calls Debugger |
| files_getdiraccess_quiet_refusal | :Mac OS Folder:System Libraries:Files | 0xB610, 0xB710 | b +0x10 | PBHGetDirAccess returns -50 without DebugStr |
| coreresources_exact_length | :Mac OS Folder:System Libraries:CoreResources | 0x17068 | b <appended stub> | grows the fork to the container's length |
| coreresources_map_body_check | :Mac OS Folder:System Libraries:CoreResources | 0x16EC0 | b <stubV> | walks the map after the header checks |
| coreresources_map_body_check | :Mac OS Folder:System Libraries:CoreResources | 0x24F58 | b <stubL> | walks the map inside a 'lang' resource |
| patches_unimplemented_trap_set | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x1294 | bgt 0x134C | unknown kind asserts |
| patches_unimplemented_trap_set | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x133C | lwz r3,68(r1) | load the entry kind |
| patches_unimplemented_trap_set | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x1340 | cmpwi r3,3 | kind 3 = unimplemented trap |
| patches_unimplemented_trap_set | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x1344 | bne 0x134C | other kinds still assert |
| patches_unimplemented_trap_set | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x1348 | b 0x1394 | go to the reused block |
| patches_unimplemented_trap_set | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x1394 | lwz r4,64(r1) | the trap's routine descriptor |
| patches_unimplemented_trap_set | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x1398 | li r5,0 | zero to store |
| patches_unimplemented_trap_set | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x139C | stw r5,12(r4) | procInfo = 0 |
| patches_unimplemented_trap_set | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13A0 | stb r5,17(r4) | ISA = 68K |
| patches_unimplemented_trap_set | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13A4 | lhz r6,18(r4) | routine flags |
| patches_unimplemented_trap_set | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13A8 | andi. r6,r6,0xFFDF | clear "procDescriptor is an index" |
| patches_unimplemented_trap_set | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13AC | sth r6,18(r4) | store the flags |
| patches_unimplemented_trap_set | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13B0 | b 0x1310 | Apple's normal path stores the handler |
| appleeventslib_handler_result_sign | :Mac OS Folder:System Libraries:AppleEventsBundle:AppleEventsLib | 0x1538 | lha r3,78(r1) | handler result sign-extended |
| appleeventslib_handler_result_sign | :Mac OS Folder:System Libraries:AppleEventsBundle:AppleEventsLib | 0x5B18 | lha r3,74(r1) | same for coercion handlers |
| emulator_ostrap_spelling_retry | :Mac OS Folder:System Libraries:68kEnvironment:Emulator | 0x116C | b 0x13E0 | unknown trap spelling goes to the retry routine |
| emulator_ostrap_spelling_retry | :Mac OS Folder:System Libraries:68kEnvironment:Emulator | 0x116C | b 0x13e0 | Branches to the appended trap-spelling routine (its words are spell_routine[], outside this range). |
| patches_shared_record_copy | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x07B4 | lwz r5,80(r1) | the record index |
| patches_shared_record_copy | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x07B8 | bl 0x13B4 | through the added test |
| patches_shared_record_copy | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13B4 | lwz r4,136(r1) | the TrapSpec |
| patches_shared_record_copy | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13B8 | lwz r4,4(r4) | its routine descriptor |
| patches_shared_record_copy | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13BC | mulli r5,r5,20 | record offset |
| patches_shared_record_copy | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13C0 | add r5,r5,r4 | record address |
| patches_shared_record_copy | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13C4 | lbz r5,16(r5) | record's reserved1 mark |
| patches_shared_record_copy | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13C8 | cmpwi r5,0 | marked? |
| patches_shared_record_copy | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13CC | beq 0x2050 | unmarked: Apple's own test |
| patches_shared_record_copy | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13D0 | li r3,1 | marked: copy, do not patch |
| patches_shared_record_copy | :Mac OS Folder:System Libraries:RuntimeBundle:Patches | 0x13D4 | blr | return |
| windows_context_layer_type (F-41) | :Mac OS Folder:System Libraries:Windows:Windows | 0xC58 | b 0xc5c | A program of any file type that loads Windows gets a window layer (the line-698 assert is passed by). Here: b +4, into the layer block |
| resources_decompress_limits (F-38) | :Mac OS Folder:System Libraries:Resources | 0x61A4 | bl 0x11008 | Bounded resource decompressors: two calls go through checking stubs, two old routines get new code (that code comes from resource_decompress_limits.c, not from this table). |
| resources_decompress_limits (F-38) | :Mac OS Folder:System Libraries:Resources | 0x65F4 | bl 0x10fd4 | part of the above |
| resources_decompress_limits (F-38) | :Mac OS Folder:System Libraries:Resources | 0xFD08 | lwz r7,0(r1) | part of the above |
| resources_decompress_limits (F-38) | :Mac OS Folder:System Libraries:Resources | 0x10BB8 | lwz r7,0(r1) | part of the above |
| finder_keep_start_folder (F-46) | :Mac OS Folder:Finder | 0x498BC | mr. r30,r3 | mr. r30,r3 |
| finder_keep_start_folder (F-46) | :Mac OS Folder:Finder | 0x498C4 | cmpwi r29,0 | version 0? |
| finder_keep_start_folder (F-46) | :Mac OS Folder:Finder | 0x498C8 | bne 0x498e0 | no: the original checks |
| finder_keep_start_folder (F-46) | :Mac OS Folder:Finder | 0x498D0 | li r4,1 | r4 = 1 |
| finder_keep_start_folder (F-46) | :Mac OS Folder:Finder | 0x498D8 | cmpw r3,r30 | the same folder? |
| finder_keep_start_folder (F-46) | :Mac OS Folder:Finder | 0x498F4 | clrlwi. r0,r3,24 | clrlwi. |
| finder_keep_start_folder (F-46) | :Mac OS Folder:Finder | 0x4990C | clrlwi. r0,r3,24 | clrlwi. |
| finder_keep_start_folder (F-46) | :Mac OS Folder:Finder | 0x49918 | nop | spare |
| displays_apply_saved_prefs (F-53) | :Mac OS Folder:System Libraries:Displays | 0xCEC | li r7,0 | Saved display settings are applied at start. |
| sound_component_volume | :Mac OS Folder:System Libraries:SoundBundle | 0xE33C | b s1 (appended stub) | 'hvol'/'hmut': read the volume. |
| sound_component_volume | :Mac OS Folder:System Libraries:SoundBundle | 0xE340 | b s4 (appended stub) | 'hvol'/'hmut': near target: set the mute. |
| sound_component_volume | :Mac OS Folder:System Libraries:SoundBundle | 0xE3C4 | b s2 (appended stub) | 'hvol'/'hmut': read the mute. |
| sound_component_volume | :Mac OS Folder:System Libraries:SoundBundle | 0xE73C | b s3 (appended stub) | 'hvol'/'hmut': set the volume. |
| sound_component_volume | :Mac OS Folder:System Libraries:SoundBundle | 0xE49C | beq 0xe340 | 'hmut' set case goes to the near branch at +0xE340. |
| kernelcore_evnt_max (F-29) | :Mac OS Folder:System Libraries:KernelCore | 0xB594 | lis r4,2 | 'EVNT' ID category maximum 131,072 instead of 32,767. |
| early_pool_for_ceiling (F-28) | :Mac OS Folder:System Libraries:MemAllocators | 0x440C | lis r6,16*N | N = resident big-block pool MB for the RAM ceiling (1..4). |
| early_pool_for_ceiling (F-28) | :Mac OS Folder:System Libraries:MemAllocators | 0x442C | lis r10,16*N | N = resident page pool MB for the RAM ceiling. |
| gestalt_hardware_hook (D12) | :Mac OS Folder:System Libraries:Gestalt | 0x1CD8 | b stub (appended code) | Entry of InstallOrphanSelectors goes to the hardware-value stub. |
| quickdraw_16to32_left_out_dots (F-61) | :Mac OS Folder:System Libraries:Quickdraw | 0x56630 | mr r3,r4 | Dots left out by the clip mask stay unchanged in 16-to-32-bit copies. Here: mr r3,r4 |
| finder_shutdown_asks | :Mac OS Folder:Finder | 0x32680 | bl appended code | The shut down call goes to the appended code (la_w builder). |
| files_allocate_count (F-64) | :Mac OS Folder:System Libraries:Files | 0x14104 | stw r4,140(r1) | Allocate and AllocContig report the right count when the last block is not full. Here: stw r4,140(r1) |
| files_allocate_count (F-64) | :Mac OS Folder:System Libraries:Files | 0x14108 | lwz r8,8(r5) | lwz r8,8(r5) |
| components_connection_list (F-63) | :Mac OS Folder:System Libraries:Components | 0x233C | beq cr1,0x2350 | beq cr1,0x2350 |
| components_connection_list (F-63) | :Mac OS Folder:System Libraries:Components | 0x2348 | stw r4,20(r3) | stw r4,20(r3) |
| components_connection_list (F-63) | :Mac OS Folder:System Libraries:Components | 0x2350 | stw r3,80(r10) | stw r3,80(r10) (empty list) |
| components_connection_list (F-63) | :Mac OS Folder:System Libraries:Components | 0x2354 | nop | nop |
| sound_shared_output (F-62) | :Mac OS Folder:System Libraries:SoundBundle, resource 'nift' -16561 | 0x1EF4 (0x2314 in the resource) | lwz r4,1684(r3) | The volume table area is made once for all 20 sounds of the mixer. |
| sound_shared_output (F-62) | :Mac OS Folder:System Libraries:SoundBundle, resource 'nift' -16561 | 0x1F00 (0x2320 in the resource) | li r3,0 | part of the above |
| sound_shared_output (F-62) | :Mac OS Folder:System Libraries:SoundBundle, resource 'nift' -16561 | 0x1F04 (0x2324 in the resource) | b 0x2108 (0x2528 in the resource) | part of the above |
| sound_shared_output (F-62) | :Mac OS Folder:System Libraries:SoundBundle, resource 'nift' -16561 | 0x1F5C (0x237C in the resource) | li r3,19 | part of the above |
| sound_shared_output (F-62) | :Mac OS Folder:System Libraries:SoundBundle, resource 'nift' -16561 | 0x2040 (0x2460 in the resource) | li r8,19 | part of the above |
| sound_output_rate | :Mac OS Folder:System Libraries:SoundBundle | 0xE5B8 | b 0x1d470 | 'srat' first asks the chip (appended code). |
| sound_output_rate | :Mac OS Folder:System Libraries:SoundBundle | 0xE750 | b 0x1d4d8 | Unknown selector for source 0 gives -205 (appended guard). |
| sound_input_install | :Mac OS Folder:System Libraries:SoundBundle | 22 shells (offsets in sb_input_shell[]) | li r11,4+4*i; li r0,err; b shared (appended code) | Each SPB/Snd input call goes to the shared shell with its table offset and the answer without the library. |
| sound_input_install | :Mac OS Folder:System Libraries:SoundBundle | 0xF258 | bl announce (appended code) | The InitSoundMgr call goes through the routine that also announces to SoundInput. |
| finder_sleep_item | :Mac OS Folder:Finder | 0x31C7C | beq 0x31e1c | SetupMenu: 'lkws' beq retargeted. |
| finder_sleep_item | :Mac OS Folder:Finder | 0x31FE0 | beq 0x32568 | Command: 'lkws' beq retargeted. |
| finder_sleep_item | :Mac OS Folder:Finder | 0x32568, 0x3256C | bl appended code; b FINDER_SLEEP_DONE | The command runs the appended sleep code. |
| hfsfs_busy_unmount_mark | :Mac OS Folder:System Libraries:HFSFileSystem | 0xDAB8 | b busy_exit | the busy exit writes the clean mark first |
| hfsfs_busy_unmount_mark | :Mac OS Folder:System Libraries:HFSFileSystem | 0x1C48C | b guard_sg | take the mark off before a block write |
| hfsfs_busy_unmount_mark | :Mac OS Folder:System Libraries:HFSFileSystem | 0x1C5A0 | b guard_async | same, asynchronous write |
| lists_missing_cell_length (F-67) | :Mac OS Folder:System Libraries:Lists | 0x2368 | nop | LGetCell leaves *dataLen alone for a cell that does not exist, as System 7.5.5 does. Here: nop |
| resources_map_changed | :Mac OS Folder:System Libraries:Resources | 0x1E30 | bl changed_resource | ChangedResource marks the map |
| resources_map_changed | :Mac OS Folder:System Libraries:Resources | 0x1490 | bl set_attributes | SetResAttributes marks the map |
| resources_map_changed | :Mac OS Folder:System Libraries:Resources | 0x1F08 | bl set_info | SetResInfo marks the map |
| resources_map_changed | :Mac OS Folder:System Libraries:Resources | 0x1D64 | bl add_resource | AddResource marks the map |
| resources_map_changed | :Mac OS Folder:System Libraries:Resources | 0x1FF0 | bl remove_resource | RemoveResource marks the map |
| resources_map_changed | :Mac OS Folder:System Libraries:Resources | 0xA410 | bl update_set_attributes | 0x60 kept out of the container |
| resources_map_changed | :Mac OS Folder:System Libraries:Resources | 0xA434 | bl update_written | clears the mark after a good update |
| resources_map_changed | :Mac OS Folder:System Libraries:Resources | 0xA78C | bl new_file | masks the mark on load |
| resources_map_changed | :Mac OS Folder:System Libraries:Resources | 0x292C | bl close_file | CloseResFile updates only a changed map |
| resources_map_changed | :Mac OS Folder:System Libraries:Resources | 0x99B8 | bl term_normal | end of program updates only a changed map |
| coreresources_tree_links | :Mac OS Folder:System Libraries:CoreResources | 0x12AA4 | b 0x12C84 | goes to the start of Delete's common exit |
| coreresources_tree_links | :Mac OS Folder:System Libraries:CoreResources | 0x12B84 | b 0x12C84 | same, second branch |
| coreresources_tree_links | :Mac OS Folder:System Libraries:CoreResources | 0x12C88..0x12C90 | li r0,0 ; stw r0,4(r3) ; stw r0,8(r3) | clears the deleted node's left and right links (three words) |
| resources_renamed_lookup | :Mac OS Folder:System Libraries:Resources | 0x7858 | li r6,44 | entry allocated with 44 bytes (was 36) |
| resources_renamed_lookup | :Mac OS Folder:System Libraries:Resources | 0x7A80 | li r6,44 | entry disposed with 44 bytes |
| resources_renamed_lookup | :Mac OS Folder:System Libraries:Resources | 0x78DC | bl init_entry | clears the new entry fields |
| resources_renamed_lookup | :Mac OS Folder:System Libraries:Resources | 0x4FBC | bl set_info | SetInfo remembers the container's ID |
| resources_renamed_lookup | :Mac OS Folder:System Libraries:Resources | 0x4CE0 | bl move_ids | update gives renamed resources their IDs first |
| resources_renamed_lookup | :Mac OS Folder:System Libraries:Resources | 0xA3FC | bl move_error | an error of the move is the update's result |
| resources_renamed_lookup | :Mac OS Folder:System Libraries:Resources | 0x5F14, 0x886C, 0x8FC0, 0x9020 | bl lookup_r6 | lookup with the ID the container has (entry in r6); one word at each offset |
| resources_renamed_lookup | :Mac OS Folder:System Libraries:Resources | 0x5334, 0x57FC | bl lookup_r7 | lookup with the ID the container has (entry in r7); one word at each offset |
| resources_renamed_lookup | :Mac OS Folder:System Libraries:Resources | 0x50EC, 0x56C8, 0x5934 | bl lookup_r8 | lookup with the ID the container has (entry in r8); one word at each offset |
| resources_renamed_lookup | :Mac OS Folder:System Libraries:Resources | 0x5BD8, 0x8CB4 | bl lookup_r9 | lookup with the ID the container has (entry in r9); one word at each offset |
| lists_last_click_glue (FBB-24) | :Mac OS Folder:System Libraries:Lists | 0x7B6C | lwz r3,64(r1) | LLastClick_TrapTableGlue returns the stored Cell unchanged. Here: lwz r3,64(r1) |
| psmotherboard_gc_bat_supervisor | :Mac OS Folder:Hardware Support:PSMotherboard | 0x60F0 | ori r3,r3,6 | DBAT3 without user-mode access (F-69) |
| aedatamodel_list_coercion | :Mac OS Folder:System Libraries:AEDataModel | 0x181C | b <cave 1> | raw data to 'list' becomes a one-item list |
| aedatamodel_list_coercion | :Mac OS Folder:System Libraries:AEDataModel | 0x3848 | b 0x3F4C | a record coerces to a list of one item |
| aedatamodel_list_coercion | :Mac OS Folder:System Libraries:AEDataModel | 0x7B8 | b <cave 2> | a 'null' source returns -1700 |
| finder_resolve_alias_tokens | :Mac OS Folder:Finder | 0x10E38 | b appended code | Entry goes to the appended Resolve code. |
| finder_apple_menu_doc_to_finder (F-70) | :Mac OS Folder:Finder | 0x14C4C0 | beq 0x14c4e4 | A document whose program is unknown is sent to the Finder, not dropped. |
| finder_apple_menu_folder_alias_submenu | :Mac OS Folder:Finder | 0x14C2DC | b appended code | Hook into the appended folder-alias code. |
| hfsfs_gone_disk_unmount | :Mac OS Folder:System Libraries:HFSFileSystem | 0xD920 / 0xDD24 / 0x1C48C | b ask / b leave / b guard | into hfsfs_gone_disk_unmount.S |
| inputdevices_removed_ends_plugin | :Mac OS Folder:Hardware Support:InputDevicesServer | 0x634 | li r4,368 | the device record grows by 8 bytes |
| inputdevices_removed_ends_plugin | :Mac OS Folder:Hardware Support:InputDevicesServer | 0xFB8 | nop | the saved TOC is no longer reloaded after the plug-in call |
| inputdevices_removed_ends_plugin | :Mac OS Folder:Hardware Support:InputDevicesServer | 0x86C / 0xFB4 / 0x1250 / 0x129C | b set_up / bl call_plugin / bl find / b no_record | into the new code (0x12AC is part of the .S) |
| fscommon_failed_read_releases | :Mac OS Folder:System Libraries:FSCommon | 0xCDCC / 0xC944 | b release_getblk / b release_satisfy | into fscommon_failed_read_releases.S |
| hfsfs_gone_disk_close | :Mac OS Folder:System Libraries:HFSFileSystem | 0x8598, 0xFA8 / 0x88F8, 0x1314 | bl flush_gone / b close_exit | into hfsfs_gone_disk_close.S |
| hfsfs_supports_request_bound | :Mac OS Folder:System Libraries:HFSFileSystem | 0x3E8 | li r9,7 | request classes 7..255 are refused |
| hfsfs_paging_limit_protect | :Mac OS Folder:System Libraries:HFSFileSystem | 0x1A3F4 | b fork_extend | paging-file limit on ForkExtend |
| hfsfs_paging_limit_protect | :Mac OS Folder:System Libraries:HFSFileSystem | 0x1B4D4 | b fork_truncate | counts truncation |
| hfsfs_paging_limit_protect | :Mac OS Folder:System Libraries:HFSFileSystem | 0x1908 | bl scratch_delete | counts deletion of a scratch file |
| hfsfs_paging_limit_protect | :Mac OS Folder:System Libraries:HFSFileSystem | 0x150C | bl scratch_open | reads the limit |
| hfsfs_paging_limit_protect | :Mac OS Folder:System Libraries:HFSFileSystem | 0x4DBC | bl object_delete | protected folders: delete |
| hfsfs_paging_limit_protect | :Mac OS Folder:System Libraries:HFSFileSystem | 0x5280 | bl object_move | protected folders: move |
| hfsfs_paging_limit_protect | :Mac OS Folder:System Libraries:HFSFileSystem | 0x62FC | bl object_exchange | protected folders: exchange |
| hfsfs_paging_limit_protect | :Mac OS Folder:System Libraries:HFSFileSystem | 0x7A48 | bl set_properties | protected folders: rename |
| hfsfs_exchange_drops_cache | :Mac OS Folder:System Libraries:HFSFileSystem | 0x5C08 | lwz r4,124(r1) | exchanged with 0x5D54: lengths go to the record that describes the content after the swap |
| hfsfs_exchange_drops_cache | :Mac OS Folder:System Libraries:HFSFileSystem | 0x5D54 | lwz r4,120(r1) | the other half |
| hfsfs_exchange_drops_cache | :Mac OS Folder:System Libraries:HFSFileSystem | 0x62AC / 0x6514 | bl drop_cache / b undo_first | into hfsfs_exchange_drops_cache.S |
| hfsfs_exchange_moves_extents | :Mac OS Folder:System Libraries:HFSFileSystem | 0x64D4 / 0x64FC | bl hfsxe_first / bl hfsxe_second | into the compiled C (ppc/hfs_exchange_extents.c) |
| palettes_unlock_ctable | :Mac OS Folder:System Libraries:Palettes | 0x47C4 | b 0x499C | goes through the HUnlock of the color table (F-74) |
| navigation_documents_folder | :Mac OS Folder:System Libraries:Navigation | 0x41A44 | b appended code | GetDefaultLocation goes to the Documents folder wrapper. |
| gx_window_clip_follows_visrgn | :Mac OS Folder:System Libraries:GXCoreGraphics | 0xBC460 | bl 0xFA348 | GXDrawShape calls the clip check, which carries out the replaced load |
| appleevents_resend_keeps_reply | :Mac OS Folder:System Libraries:AppleEventsBundle:AppleEventsPreemptive | 0x7F88 | b 0xA254 | to the appended test: a send that waits for a reply keeps repq and timo |
| synchronization_waiter_leave | :Mac OS Folder:System Libraries:Synchronization | 0xA0C | b 0x2520 | write wait returned |
| synchronization_waiter_leave | :Mac OS Folder:System Libraries:Synchronization | 0xF50 | b 0x2620 | read wait returned with an error |
| synchronization_waiter_leave | :Mac OS Folder:System Libraries:Synchronization | 0x9E0 | b 0x2688 | write wait bounded to 1000 ms |
| synchronization_waiter_leave | :Mac OS Folder:System Libraries:Synchronization | 0xA64 | b 0x2690 | write waiter count-out, never below zero |
| synchronization_waiter_leave | :Mac OS Folder:System Libraries:Synchronization | 0xE74 | b 0x26A4 | read pass counter set to zero |
| synchronization_waiter_leave | :Mac OS Folder:System Libraries:Synchronization | 0xF24 | b 0x26B4 | read wait bounded to 1000 ms |
| synchronization_waiter_leave | :Mac OS Folder:System Libraries:Synchronization | 0xEB8 | bne cr6,0x26BC | gate: stale writer count handling |
| synchronization_waiter_leave | :Mac OS Folder:System Libraries:Synchronization | 0xF84 | b 0x26E4 | read waiter count-out and pass count |
| synchronization_waiter_leave | :Mac OS Folder:System Libraries:Synchronization | 0xECC | b 0x270C | reader took the lock: wake one more reader |
| synchronization_waiter_leave | :Mac OS Folder:System Libraries:Synchronization | 0x96C | b 0x275C | no SetTaskPriority on writer ID 0 |
| opentransport_stream_close_byte | :Mac OS Folder:System Libraries:OpenTransportLib | 0x276C | sth r8,24(r7) | clears TSTREAM byte +24 and sets byte +25 (F-78); was a byte store |
| fsdispatch_trailer_guard | :Mac OS Folder:System Libraries:FSDispatch | 0x4DFC | b stub | into the trailer check |
| fsdispatch_array_guard | :Mac OS Folder:System Libraries:FSDispatch | 0x70C, 0x6370, 0x68A0, 0x69B0, 0x6C38 | b stub (each replaces mflr r0) | into the array check |
| fsdispatch_area_guard | :Mac OS Folder:System Libraries:FSDispatch | 0x5C90, 0x6188, 0x65C4, 0x6600, 0x6830, 0x6B9C | b stub (each replaces a mullw) | into the overflow checks |
| inputdevices_getdata_check | :Mac OS Folder:Hardware Support:InputDevicesServer | 0xC28 / 0x10DC | b check / bl check_message | into indevchk_words[] (words 0 / 10) |
| filemanagercore_newstore_check | :Mac OS Folder:System Libraries:FileManagerCore | 0xBC4 / 0xBD8 | b retry / b check_size | into fmcchk_words[] (words 0 / 2) |
| processserver_request_checks | :Mac OS Folder:Server Libraries:ProcessServer | 0x0CD4 | b <entry[0]> | body size against the selector table |
| processserver_request_checks | :Mac OS Folder:Server Libraries:ProcessServer | 0x5EA8 | b <entry[1..3]> | second dispatcher size check |
| processserver_request_checks | :Mac OS Folder:Server Libraries:ProcessServer | 0x5EE0 | b <entry[1..3]> | second dispatcher size check |
| processserver_request_checks | :Mac OS Folder:Server Libraries:ProcessServer | 0x5F30 | b <entry[1..3]> | second dispatcher size check |
| processserver_request_checks | :Mac OS Folder:Server Libraries:ProcessServer | 0x5AB8 | b <entry[4]> | selector 19: copy length capped at 0x138 |
| processserver_request_checks | :Mac OS Folder:Server Libraries:ProcessServer | 0x6888 | b 0x68EC | selector 20, nil entry |
| processserver_request_checks | :Mac OS Folder:Server Libraries:ProcessServer | 0x4230 | b 0x42A8 | selector 11, hint above 17 left out |
| processserver_request_checks | :Mac OS Folder:Server Libraries:ProcessServer | 0x4308 | b 0x4440 | cancel path, hint out of range left out |
| processserver_request_checks | :Mac OS Folder:Server Libraries:ProcessServer | 0x6BB4 | b <entry[8]> | selector 21: only a stopped process |
| processserver_request_checks | :Mac OS Folder:Server Libraries:ProcessServer | 0x1554 | b <entry[9]> | reply size 0 for a null buffer |
| nvram_server_request_checks | :Mac OS Folder:Hardware Support:NVRAMServer | 0x1104 | b 0x2440 | selector/size check |
| nvram_server_request_checks | :Mac OS Folder:Hardware Support:NVRAMServer | 0x1198 | b 0x2474 | copy-read range check |
| nvram_server_request_checks | :Mac OS Folder:Hardware Support:NVRAMServer | 0x11C8 | lwz r5,88(r1) | load the checked count |
| nvram_server_request_checks | :Mac OS Folder:Hardware Support:NVRAMServer | 0x11E4 | lwz r10,84(r1) | load the checked offset |
| nvram_server_request_checks | :Mac OS Folder:Hardware Support:NVRAMServer | 0x1270 | b 0x24FC | range check, first path |
| nvram_server_request_checks | :Mac OS Folder:Hardware Support:NVRAMServer | 0x12B0 | b 0x255C | out-of-memory exit frees its blocks |
| nvram_server_request_checks | :Mac OS Folder:Hardware Support:NVRAMServer | 0x12C4 | lwz r5,88(r1) | load the checked count |
| nvram_server_request_checks | :Mac OS Folder:Hardware Support:NVRAMServer | 0x12E4 | b 0x2524 | keep checked offset and count in the task's copy |
| nvram_server_request_checks | :Mac OS Folder:Hardware Support:NVRAMServer | 0x13E0 | b 0x2510 | range check, second path |
| nvram_server_request_checks | :Mac OS Folder:Hardware Support:NVRAMServer | 0x1454 | b 0x258C | out-of-memory exit frees its blocks |
| nvram_server_request_checks | :Mac OS Folder:Hardware Support:NVRAMServer | 0x14A4 | b 0x258C | out-of-memory exit frees its blocks |
| nvram_server_request_checks | :Mac OS Folder:Hardware Support:NVRAMServer | 0x14B8 | b 0x2540 | keep checked offset and count in the task's copy |
| nvram_server_request_checks | :Mac OS Folder:Hardware Support:NVRAMServer | 0x1718 | b 0x1814 | refused selector 3 still reaches the two PoolDeallocate calls |
| devicemanager_request_checks | :Mac OS Folder:Hardware Support:DeviceManagerServer | 0x0864 | b 0x82D0 | plug-in index and driver check |
| devicemanager_request_checks | :Mac OS Folder:Hardware Support:DeviceManagerServer | 0x0CD4 | bl 0x8224 | driver request size check |
| devicemanager_request_checks | :Mac OS Folder:Hardware Support:DeviceManagerServer | 0x0CE4 | bl 0x8240 | type 256 size check |
| devicemanager_request_checks | :Mac OS Folder:Hardware Support:DeviceManagerServer | 0x1404 | bl 0x836C | reply, resent as -50 without data if not taken |
| devicemanager_request_checks | :Mac OS Folder:Hardware Support:DeviceManagerServer | 0x150C | bl 0x836C | reply, resent as -50 without data if not taken |
| devicemanager_request_checks | :Mac OS Folder:Hardware Support:DeviceManagerServer | 0x1ED0 | b 0x8270 | admin message size check |
| devicemanager_request_checks | :Mac OS Folder:Hardware Support:DeviceManagerServer | 0x4008 | bl 0x836C | reply, resent as -50 without data if not taken |
| devicemanager_request_checks | :Mac OS Folder:Hardware Support:DeviceManagerServer | 0x4090 | b 0x8294 | driver-library request size check |
| devicemanager_request_checks | :Mac OS Folder:Hardware Support:DeviceManagerServer | 0x4E50 | blt cr1,0x4E5C | driver information by index takes 0..63, not 64 |
| devicemanager_request_checks | :Mac OS Folder:Hardware Support:DeviceManagerServer | 0x4E74 | b 0x8354 | driver information needs a driver |
| devicemanager_request_checks | :Mac OS Folder:Hardware Support:DeviceManagerServer | 0x52A4 | b 0x830C | entry must have a driver |
| devicemanager_request_checks | :Mac OS Folder:Hardware Support:DeviceManagerServer | 0x5428 | b 0x8324 | entry must have a driver |
| devicemanager_request_checks | :Mac OS Folder:Hardware Support:DeviceManagerServer | 0x5670 | b 0x833C | entry must have a driver |
| soundfamily_request_checks | :Mac OS Folder:Hardware Support:SoundFamily | 0x1814 | b <entry[0]> | request on the family port |
| soundfamily_request_checks | :Mac OS Folder:Hardware Support:SoundFamily | 0x09A8 | b <entry[1]> | request on the assembler port |
| soundfamily_request_checks | :Mac OS Folder:Hardware Support:SoundFamily | 0x09F8 | b <entry[2]> | remove generator: object must be one |
| soundfamily_request_checks | :Mac OS Folder:Hardware Support:SoundFamily | 0x0684 | b <entry[3]> | fix the next node predecessor after unlink |
| soundfamily_request_checks | :Mac OS Folder:Hardware Support:SoundFamily | 0x04D0 | b <entry[4]> | use the length that was mapped, at most 0x1000 |
| soundfamily_request_checks | :Mac OS Folder:Hardware Support:SoundFamily | 0x048C | b <entry[5]> | read the write length once and keep it |
| framebufferserver_request_checks | :Mac OS Folder:Hardware Support:FrameBufferServer | 0x230 | b <check_class0> | class 0 block size |
| framebufferserver_request_checks | :Mac OS Folder:Hardware Support:FrameBufferServer | 0x454 | b <check_op_size> | class 1 op size |
| framebufferserver_request_checks | :Mac OS Folder:Hardware Support:FrameBufferServer | 0x4C0 | li r4,-50 | no contents: status -50 |
| framebufferserver_request_checks | :Mac OS Folder:Hardware Support:FrameBufferServer | 0x4C4 | stw r4,60(r1) | store it |
| framebufferserver_request_checks | :Mac OS Folder:Hardware Support:FrameBufferServer | 0x4C8 | b 0x974 | to the reply (was a DebugStr call) |
| framebufferserver_request_checks | :Mac OS Folder:Hardware Support:FrameBufferServer | 0x7F0 | b 0x974 | op out of range: the caller replies once |
| framebufferserver_request_checks | :Mac OS Folder:Hardware Support:FrameBufferServer | 0x4F3C | b <check_port_request> | server port request size |
| notificationserver_request_checks | :Mac OS Folder:Extensions:NotificationServer | 0x754 | b <answer_unknown> | unknown selector answered |
| notificationserver_request_checks | :Mac OS Folder:Extensions:NotificationServer | 0x768 | b <answer_unknown> | unknown selector answered |
| notificationserver_request_checks | :Mac OS Folder:Extensions:NotificationServer | 0x105C | b <answer_no_match> | unlock and answer |
| eppcserver_request_checks | :Mac OS Folder:Server Libraries:EPPCServer | 0x4D8 | b <stub> | message size check |
| adbserver_request_size | :Mac OS Folder:Hardware Support:ADBServer | 0x1EE0 | b <stub> | request size check |
| simpleserial_request_checks | :Mac OS Folder:Server Libraries:SimpleSerialServer | 0x4CC | b check_size | branch to the appended size check |
| simpleserial_request_checks | :Mac OS Folder:Server Libraries:SimpleSerialServer | 0x554 | b check_channel | branch to the channel check |
| simpleserial_request_checks | :Mac OS Folder:Server Libraries:SimpleSerialServer | 0x5DC | b check_flag | branch to the "is open" flag check |
| scsiserver_request_checks | :Mac OS Folder:Hardware Support:SCSIServer | 0x2A4 | b check_size | branch to the size check |
| scsiserver_request_checks | :Mac OS Folder:Hardware Support:SCSIServer | 0xD48 | b check_close | branch to the CloseConnection check |
| inputdevadbmouse_flat_gain | :Mac OS Folder:Hardware Support:InputDevADBMouse | 0x554 | lis r8,0x7FFF | switches the plug-in's own pointer speed-up off |
| finder_recent_items | :Mac OS Folder:Finder | 0x29CC4 | b launched | note a launched program |
| finder_recent_items | :Mac OS Folder:Finder | 0x299F0 | b sent_to_running | note documents sent to a running program |
| finder_recent_items | :Mac OS Folder:Finder | 0x14BA78 | b apple_menu_program | note an Apple menu launch |
| finder_recent_items | :Mac OS Folder:Finder | 0x14BD0C | b apple_menu_documents | note an Apple menu launch with documents |
| finder_recent_items | :Mac OS Folder:Finder | 0x14AF1C | b preflight | tidy and re-read the menu folder |
| finder_recent_items | :Mac OS Folder:Finder | 0x14ACC0 | b folder_item | submenu only when switched on |
| finder_dead_port_restore | :Mac OS Folder:Finder | 0xD2DA8 | bl mark | mark saved ports of a window being destroyed |
| finder_dead_port_restore | :Mac OS Folder:Finder | 0xD3A78 | bl save31 | CloseWindowCommon: note the saved port |
| finder_dead_port_restore | :Mac OS Folder:Finder | 0xD3B74 | bl restore | restore only a port that still exists |
| finder_dead_port_restore | :Mac OS Folder:Finder | 0xA1D3C | bl save30 | DispatchCommand: note the saved port |
| finder_dead_port_restore | :Mac OS Folder:Finder | 0xA1E8C | bl restore | restore only a port that still exists |

## Apple's own instructions, moved or repeated

Nothing new is written in these places; the words are described by where they come from. Word n is the 4 bytes
at start + 4n. A moved branch-and-link keeps its target; its distance is recomputed for the new address.

| operation | file on the disk | code offset | what happens there |
|---|---|---|---|
| finder_keep_start_folder | :Mac OS Folder:Finder | 0x498B8, 0x498C0, 0x498CC, 0x498D4, 0x498DC..0x498F0, 0x498F8..0x49908, 0x49910..0x49914 | Apple's own instructions are moved (branches re-aimed) around our words, which have their own rows above |
| components_connection_list | :Mac OS Folder:System Libraries:Components | 0x2338, 0x234C | Apple's own instructions are moved around our words, which have their own rows above |
| sound_output_rate | :Mac OS Folder:System Libraries:SoundBundle | 0x8C14..0x8CC4 | Apple's own instructions are moved or re-aimed; our code is in sound_output_rate.S |
| nvram_server_read_reply | :Mac OS Folder:Hardware Support:NVRAMServer | 0x1930, 26 words rewritten in place (to 0x1997) | new words 0-2, ours: `li r5,0` ; `cmpwi r3,0` ; `beq +8`. status is 0 for a good read (with new words 3-4: else -19, stored) |
| nvram_server_read_reply | :Mac OS Folder:Hardware Support:NVRAMServer | 0x193C-0x1944 (new 3-5) | new 3-4 = old 4-5; new 5 = old 0. store the status, then the read's result |
| nvram_server_read_reply | :Mac OS Folder:Hardware Support:NVRAMServer | 0x1948-0x194C (new 6-7) | new 6-7 = old 17-18. first half of the ReplyToMessage arguments |
| nvram_server_read_reply | :Mac OS Folder:Hardware Support:NVRAMServer | 0x1950-0x1954 (new 8-9) | new 8 = old 19 with its destination register changed from r5 to r7; new 9 = old 20 with its base register changed from r5 to r7. r7 instead of r5 holds the message block |
| nvram_server_read_reply | :Mac OS Folder:Hardware Support:NVRAMServer | 0x1958-0x1968 (new 10-14) | new 10-14 = old 21-25; the branch-and-link (old 23, now at 0x1960) still reaches code+0x2264. rest of the arguments, ReplyToMessage, TOC reload, store its result: now before anything is freed |
| nvram_server_read_reply | :Mac OS Folder:Hardware Support:NVRAMServer | 0x196C-0x1994 (new 15-25) | new 15-25 = old 6-16; branch-and-links: old 7 (now 0x1970) and old 10 (now 0x197C) still reach code+0x23E4, old 15 (now 0x1990) still reaches code+0x21A4. the two PoolDeallocate calls and EndReadLockedSection, after the reply |
| nvram_server_read_reply | :Mac OS Folder:Hardware Support:NVRAMServer | (old words dropped) | old 1-3 are not used; old 19-20 are replaced by new 8-9. old 1-3 reloaded and tested the result; new 0-2 do that before the stores |

## In the source, but not applied by goldenpatch

The patcher does not run these (commented out of the operation table, an extra check for tests on the host, or
the option `--perm-pool-2mb`, which the release builds do not use). They are listed so the source is complete.

| operation | file on the disk | code offset | new instruction | what it does |
|---|---|---|---|---|
| b2s_MacOSLoader (only --perm-pool-2mb) | Mac OS Loader | not recorded | lis r4,0x20 (twice), lis r8,0x20 | permanent pool 2 MB instead of 64 KB (Init) |
| b2s_MacOSLoader (only --perm-pool-2mb) | Mac OS Loader | not recorded | lis r4,0x20 ; lis r5,0x20 | same for NewSysPool |
| framebufferserver_request_checks_host_only | FrameBufferServer | 0x810 | b <check_entries> | SetEntries size |
| framebufferserver_request_checks_host_only | FrameBufferServer | 0x50DC | b <touch_device_records> | probe the output before the list lock |
| framebufferserver_request_checks_host_only | FrameBufferServer | 0x5270 | b <touch_frame_buffers> | probe the output before the list lock |
| notificationserver_request_checks_host_only | NotificationServer | 0x96C | b <answer_no_memory> | reply -108 |
| notificationserver_request_checks_host_only | NotificationServer | 0x9FC | b <answer_no_memory> | reply -108 |
| notificationserver_request_checks_host_only | NotificationServer | 0xD40 | b <answer_no_memory> | reply -108 |
| notificationserver_request_checks_host_only | NotificationServer | 0xDD0 | b <answer_no_memory> | reply -108 |
| notificationserver_request_checks_host_only | NotificationServer | 0x970 | b <check_not_empty> | size 0 or null: -50 |
| notificationserver_request_checks_host_only | NotificationServer | 0xCC8 | b <answer_no_queue> | reply -1 |
| notificationserver_request_checks_host_only | NotificationServer | 0xE90 | b <answer_notify_status> | reply with the call status |
| notificationserver_request_checks_host_only | NotificationServer | 0xF8C | b <check_reply_size> | short reply data: -50 |
| notificationserver_request_checks_host_only | NotificationServer | 0x1F3C | b <ns_free_remove_w> | free the copy after a remove |
| notificationserver_request_checks_host_only | NotificationServer | 0x21D8 | b <ns_free_early_w> | free the copy on an early failure |
| notificationserver_request_checks_host_only | NotificationServer | 0x2240 | b <ns_free_early_w> | free the copy on an early failure |
| notificationserver_request_checks_host_only | NotificationServer | 0x303C | bne 0x30F0 | remove of the wrong size leaves before the second word is read |
| notificationserver_request_checks_host_only | NotificationServer | 0x3148 | bne 0x31E4 | the same for a timer's completion |
| simpleserial_held_checks (host tests only) | SimpleSerialServer | 0x818 | b check_buffer | branch to the SendBytes buffer check |
| simpleserial_held_checks (host tests only) | SimpleSerialServer | 0x5EC | b unlock | branch to the corrected lock give-back |
| simpleserial_held_checks (host tests only) | SimpleSerialServer | 0x5E0 | b check_status | branch to the open-status check |
| scsiserver_held_checks (host tests only) | SCSIServer | 0x3B14 | b check_length | branch to the transfer-length check |
| scsiserver_held_checks (host tests only) | SCSIServer | 0xE5C | b check_target | branch to the target-ID check |
| scsiserver_held_checks (host tests only) | SCSIServer | 0xFD0 | b no_request_record | branch: no request record |
| scsiserver_held_checks (host tests only) | SCSIServer | 0xA90 | li r3,-108 | OpenConnection answers memFullErr when no record could be had |
| scsiserver_held_checks (host tests only) | SCSIServer | 0x1A60 | bl zero_if_there | clear the record only if there is one |
| adbserver_hostproof_repairs | ADBServer | 0xE4C | b <stub> | failed CreateEventGroup is answered |
| eppcserver_hostproof_repairs | EPPCServer | 0xF8C, 0x1084, 0x121C, 0x12E8, 0x13C8 | b <stub> | string length above 32 is "not equal" |
| eppcserver_hostproof_repairs | EPPCServer | 0xA24 | b <stub> | death notification: record must still be in the list |
| eppcserver_hostproof_repairs | EPPCServer | 0x810, 0x8E8, 0x940 | b <stub> | selector 1 failures free and reply |

Moved words of the operations that are not run:

| operation | file | code offset | what happens there |
|---|---|---|---|
| notificationserver_request_checks_host_only (ns_free_early_w, site 0x21D8) | NotificationServer | appended routine, 11 words | words 0-9 = the 10 words at code+0x2244..0x2268, unchanged, except that word 8 (the branch-and-link from code+0x2264) is re-aimed from its new address at the same routine, code+0x4DF4; word 10, ours: `b code+0x2568`. free the copy on an early failure; the site becomes `b` to this routine |
| notificationserver_request_checks_host_only (ns_free_early_w, site 0x2240) | NotificationServer | appended routine, 11 words (second copy) | as above; word 10, ours: `b code+0x2540`. the same for the other early failure |
| notificationserver_request_checks_host_only (ns_free_remove_w, site 0x1F3C) | NotificationServer | appended routine, 11 words | as above, and in word 2 (copied from code+0x224C) the r1 stack offset changes from 120 (0x78) to 56 (0x38), where the removed record's pointer is; word 10, ours: `b code+0x1F90`. free the record's copy after a remove |

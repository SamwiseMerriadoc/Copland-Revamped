cmake_minimum_required(VERSION 3.21)
project(copland_os VERSION 0.2.6 LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(COPLAND_BUILD_TESTS "Build host unit tests" ON)
option(COPLAND_ENABLE_WERROR "Treat compiler warnings as errors" ON)

if(MSVC)
    add_compile_options(/W4)
    if(COPLAND_ENABLE_WERROR)
        add_compile_options(/WX)
    endif()
else()
    add_compile_options(-Wall -Wextra)
    if(COPLAND_ENABLE_WERROR)
        add_compile_options(-Werror)
    endif()
endif()

# Host-portable Copland kernel diagnostics library (non-blocking ring buffer)
add_library(copland_local_diag STATIC
    source/copland/kernel/copland_local_diag.c
)
target_include_directories(copland_local_diag PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include/copland
)

# Host-portable Beta B2-S modular I/O drivers (MACE, USB, Flash FTL)
add_library(copland_b2s_drivers STATIC
    source/copland/drivers/b2s_drivers.c
)
target_include_directories(copland_b2s_drivers PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include/copland
)

# Host-portable Copland DeviceManagerServer library. (The host BlockStorageServer model was retired
# 2026-12-06; BlockStorageServer is the PowerPC-only D11E4 rebuild, built by the Makefile PEF rules.)
add_library(copland_device_manager_server STATIC
    source/copland/drivers/device_manager_server.c
)
target_include_directories(copland_device_manager_server PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include/copland
)
target_compile_definitions(copland_device_manager_server PRIVATE
    TheFamilyDescription=DeviceManager_TheFamilyDescription
)

# Host C99 tools (ADR-0009): libcoplandhost and the ports of the Python toolchain (elf2pef, ...).
add_subdirectory(tools/host)

if(COPLAND_BUILD_TESTS)
    enable_testing()
    add_executable(test_local_diag_host
        tests/unit/test_local_diag_host.c
    )
    target_link_libraries(test_local_diag_host PRIVATE copland_local_diag)
    # The net_* tests run sh, make, cc and unshare: POSIX only, like the other sh-based tests (not registered on Windows).
    if(NOT WIN32)
        # Round 8/9 host tests of the Open Transport module, the DLPI client, the TCP/UDP partner and the join (all C99, no network: the last two run in `unshare -rn` and are skipped, exit 77, where that is not allowed)
        add_test(NAME net_otmod_host COMMAND sh -c "make -C ${CMAKE_SOURCE_DIR}/tests/net/otmod check")
        add_test(NAME net_ethlink_host COMMAND sh -c "make -C ${CMAKE_SOURCE_DIR}/tests/net/ethlink check")
        add_test(NAME net_dlpi_host COMMAND sh -c "make -C ${CMAKE_SOURCE_DIR}/tests/net/dlpi check")
        add_test(NAME net_inet_host COMMAND sh -c "make -C ${CMAKE_SOURCE_DIR}/tests/net/inet check")
        add_test(NAME net_partner_selftest COMMAND sh -c "unshare -rn true 2>/dev/null || exit 77; make -C ${CMAKE_SOURCE_DIR}/tests/net/stack partner")
        add_test(NAME net_join_host COMMAND sh -c "unshare -rn true 2>/dev/null || exit 77; make -C ${CMAKE_SOURCE_DIR}/tests/net/stack join")
        set_tests_properties(net_partner_selftest net_join_host PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
        # The network files goldenpatch installs are the shipping builds (2026-12-26): no debugger text in the stored files
        # (always checked), nor in the built ones (exit 77 = SKIPPED, said loudly, where they are not built), and the text of
        # THIRD_PARTY_NOTICES.md is the notice file's.
        add_test(NAME net_shipping_pefs_stored COMMAND sh ${CMAKE_SOURCE_DIR}/tests/net/wire/check_shipping_pefs.sh --stored ${CMAKE_SOURCE_DIR})
        add_test(NAME net_shipping_pefs_built COMMAND sh ${CMAKE_SOURCE_DIR}/tests/net/wire/check_shipping_pefs.sh --built ${CMAKE_SOURCE_DIR})
        # the stored Shut Down Helper holds the step that asks the network holder to quit last (quit_holder): found by the creator 'TCPh' as an immediate pair in the code, not by a debug string
        add_test(NAME net_shutdown_helper_holder COMMAND sh ${CMAKE_SOURCE_DIR}/tests/net/wire/check_shutdown_helper_holder.sh ${CMAKE_SOURCE_DIR})
        # the result reporting of the network test programs is in no shipping file or source, and the pinned network PEFs are unchanged
        add_test(NAME net_no_nr_report_in_shipping COMMAND sh -c "sh ${CMAKE_SOURCE_DIR}/tests/net/wire/check_no_nr_report_in_shipping.sh --self-test && sh ${CMAKE_SOURCE_DIR}/tests/net/wire/check_no_nr_report_in_shipping.sh ${CMAKE_SOURCE_DIR}")
        add_test(NAME net_third_party_notices COMMAND sh ${CMAKE_SOURCE_DIR}/tests/net/wire/check_shipping_pefs.sh --notices ${CMAKE_SOURCE_DIR})
        # The notice text names every copyright line and licence wording of the lwIP files that go into the build: against the stored
        # list (config/notices/lwip_used_files.txt) always; the list against the .d files of `make net-ship` where they are there (77 = SKIPPED, loud).
        add_test(NAME net_lwip_notice_stored COMMAND sh ${CMAKE_SOURCE_DIR}/tests/net/wire/check_lwip_notice.sh --stored ${CMAKE_SOURCE_DIR})
        add_test(NAME net_lwip_notice_built COMMAND sh ${CMAKE_SOURCE_DIR}/tests/net/wire/check_lwip_notice.sh --built ${CMAKE_SOURCE_DIR})
        set_tests_properties(net_shipping_pefs_built net_lwip_notice_built PROPERTIES SKIP_RETURN_CODE 77)
        # tests/net/stack builds into one build directory: the stack, partner and join tests must not compile there at the same time (ctest -j)
        add_test(NAME net_stack_host COMMAND sh -c "make -C ${CMAKE_SOURCE_DIR}/tests/net/stack run")
        add_test(NAME net_tpi_host COMMAND sh -c "make -C ${CMAKE_SOURCE_DIR}/tests/net/tpi run")
        add_test(NAME net_panel_host COMMAND sh -c "make -C ${CMAKE_SOURCE_DIR}/tests/net/panel check")
        add_test(NAME net_drvpatch_host COMMAND sh -c "make -C ${CMAKE_SOURCE_DIR}/tests/net/drvpatch check")
        set_tests_properties(net_partner_selftest net_join_host net_stack_host PROPERTIES RESOURCE_LOCK net_stack_build)
        set_tests_properties(net_stack_host net_tpi_host net_panel_host net_drvpatch_host PROPERTIES TIMEOUT 900)
        foreach(wire_check holder_events holder_tvect nolog harness)
            add_test(NAME net_wire_${wire_check} COMMAND sh ${CMAKE_SOURCE_DIR}/tests/net/wire/check_${wire_check}.sh ${CMAKE_SOURCE_DIR})
        endforeach()
        set_tests_properties(net_otmod_host net_dlpi_host net_inet_host PROPERTIES TIMEOUT 900)
        add_test(NAME net_wire_source_af_unix_only COMMAND sh ${CMAKE_SOURCE_DIR}/tests/net/wire/check_source.sh ${CMAKE_SOURCE_DIR})
    endif()
    add_test(NAME unit_local_diag_host COMMAND test_local_diag_host)

    add_executable(test_b2s_drivers_host
        tests/unit/test_b2s_drivers_host.c
    )
    target_link_libraries(test_b2s_drivers_host PRIVATE copland_b2s_drivers)
    add_test(NAME unit_b2s_drivers_host COMMAND test_b2s_drivers_host)

    # PageAllocator (D11E4 reconstruction) compiled as is on the host with its kernel imports stubbed.
    # Linux only: it uses mmap(MAP_32BIT), and the Windows MSVC CI build must not compile the allocator.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(test_page_allocator_host
            tests/unit/test_page_allocator_host.c
            source/copland/kernel/page_allocator.c
        )
        target_include_directories(test_page_allocator_host PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include/copland
        )
        add_test(NAME unit_page_allocator_host
                 COMMAND test_page_allocator_host ${CMAKE_CURRENT_SOURCE_DIR}/config/pef/canonical/PageAllocator.pef)
    endif()

    add_executable(test_usb_storage_os_integration
        tests/unit/test_usb_storage_os_integration.c
    )
    target_link_libraries(test_usb_storage_os_integration PRIVATE
        copland_b2s_drivers
        copland_device_manager_server
        copland_local_diag
    )
    add_test(NAME integration_usb_storage_os COMMAND test_usb_storage_os_integration)

    # Power management: the library and PowerServer, compiled as they are against a fake kernel.
    foreach(part library server)
        add_executable(test_power_${part}_host tests/unit/test_power_${part}_host.c)
        target_include_directories(test_power_${part}_host PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include/copland
        )
        add_test(NAME unit_power_${part}_host COMMAND test_power_${part}_host)
    endforeach()

    add_executable(test_disk_rest_host tests/unit/test_disk_rest_host.c)
    target_include_directories(test_disk_rest_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    add_test(NAME unit_disk_rest_host COMMAND test_disk_rest_host)

    # BlockStorageServer, compiled as it is against a fake kernel and a made-up plug-in.
    add_executable(test_block_storage_server_host tests/unit/test_block_storage_server_host.c)
    target_include_directories(test_block_storage_server_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    add_test(NAME unit_block_storage_server_host COMMAND test_block_storage_server_host)
    # B4 F4: PC disks (BSPCPar, BSPCSubStore) and the RAM disk (formatter, BSRAMDisk, library "RAMDisk").
    add_executable(test_pc_disk_host tests/unit/test_pc_disk_host.c)
    target_include_directories(test_pc_disk_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    target_link_libraries(test_pc_disk_host PRIVATE coplandhost)
    add_test(NAME unit_pc_disk_host COMMAND test_pc_disk_host ${CMAKE_CURRENT_SOURCE_DIR}/config/pef/canonical)
    # The Block Storage side of it (BSPCPar's volume mark, BSPCVolPar, BSPCVolStore) against a made-up Block
    # Storage and kernel. Asset-free; the imports are checked when the PEFs are committed as canonical.
    add_executable(test_pc_volume_plugin_host tests/unit/test_pc_volume_plugin_host.c)
    target_include_directories(test_pc_volume_plugin_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    target_link_libraries(test_pc_volume_plugin_host PRIVATE copland_pc_volume coplandhost)
    # The import audit of the three canonical fragments: none may import a write to the medium.
    add_test(NAME unit_pc_volume_plugin_host
             COMMAND test_pc_volume_plugin_host ${CMAKE_CURRENT_SOURCE_DIR}/config/pef/canonical)
    # B4: reading PC disks and CDs. FAT and ISO 9660 images made by the test, the synthesized HFS volume read
    # back with libcoplandhost and checked with its checker; damaged and random-damaged images. Asset-free.
    add_test(NAME unit_pc_tools_create_new
             COMMAND ${CMAKE_COMMAND} -DMKPCDISK=$<TARGET_FILE:mkpcdisk> -DPCVDUMP=$<TARGET_FILE:pcvdump>
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/create_new_work
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_create_new.cmake)
    add_executable(test_pc_volume_host tests/unit/test_pc_volume_host.c)
    target_link_libraries(test_pc_volume_host PRIVATE copland_pc_volume coplandhost)
    add_test(NAME unit_pc_volume_host COMMAND test_pc_volume_host)
    set_tests_properties(unit_pc_volume_host PROPERTIES TIMEOUT 600)
    # The same volumes, byte for byte, from a big-endian build: digests of the native program and of a
    # freestanding PowerPC one (under qemu-ppc) must be equal.
    add_executable(pc_volume_digest tests/unit/test_pc_volume_digest.c)
    target_link_libraries(pc_volume_digest PRIVATE copland_pc_volume)
    if(MSVC)
        target_compile_definitions(pc_volume_digest PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
    add_test(NAME unit_pc_volume_digest COMMAND pc_volume_digest)
    find_program(COPLAND_PPC_CC NAMES powerpc-linux-gnu-gcc powerpc64-linux-gnu-gcc)
    find_program(COPLAND_QEMU_PPC NAMES qemu-ppc-static qemu-ppc)
    if(COPLAND_PPC_CC AND COPLAND_QEMU_PPC)
        set(pcv_ppc ${CMAKE_CURRENT_BINARY_DIR}/test_pc_volume_digest_ppc)
        file(GLOB pcv_sources ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/pcdisk/*.c)
        file(GLOB pcv_headers ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/pcdisk/*.h
             ${CMAKE_CURRENT_SOURCE_DIR}/tools/host/mkpcdisk/pcfs_*.h)
        add_custom_command(
            OUTPUT ${pcv_ppc}
            COMMAND ${COPLAND_PPC_CC} -m32 -mbig-endian -mcpu=601 -msoft-float -msdata=none -ffreestanding
                    -fno-pic -fno-tree-loop-distribute-patterns -O2 -std=c99 -Wall -Wextra -Werror
                    -DUSB_TEST_BARE -nostdlib -static -I${CMAKE_CURRENT_SOURCE_DIR}/include/copland
                    ${pcv_sources} ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_pc_volume_digest.c -o ${pcv_ppc}
            DEPENDS ${pcv_sources} ${pcv_headers} tests/unit/test_pc_volume_digest.c tests/unit/usb_test_bare.h
                    tests/unit/pc_volume_test_dev.h include/copland/pc_volume.h include/copland/hfs_name_order.h
            VERBATIM)
        add_custom_target(test_pc_volume_digest_ppc_bin ALL DEPENDS ${pcv_ppc})
        add_test(NAME unit_pc_volume_ppc_bigendian
                 COMMAND ${CMAKE_COMMAND} -DNATIVE=$<TARGET_FILE:pc_volume_digest> -DQEMU=${COPLAND_QEMU_PPC}
                         -DPPC=${pcv_ppc} -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/pc_volume_compare.cmake)
        set_tests_properties(unit_pc_volume_ppc_bigendian PROPERTIES TIMEOUT 600)
    else()
        message(STATUS "SKIP: the big-endian PC disk test needs a PowerPC cross compiler and qemu-ppc")
    endif()
    # Extra checks against other people's tools (mkfs.vfat, mtools, genisoimage, hfsutils) where they are
    # installed; never a requirement.
    if(NOT WIN32)
        add_test(NAME unit_pc_volume_external
                 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_pc_volume_external.sh
                         $<TARGET_FILE:pcvdump> ${CMAKE_CURRENT_BINARY_DIR}/pc_volume_external)
        set_tests_properties(unit_pc_volume_external PROPERTIES SKIP_RETURN_CODE 77)
    endif()

    add_executable(test_ramdisk_library_host tests/unit/test_ramdisk_library_host.c
                   source/copland/system/ramdisk_server.c)
    target_include_directories(test_ramdisk_library_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    target_compile_definitions(test_ramdisk_library_host PRIVATE
                               RD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME unit_ramdisk_library_host COMMAND test_ramdisk_library_host)
    add_executable(test_ramdisk_host tests/unit/test_ramdisk_host.c)
    target_include_directories(test_ramdisk_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    target_link_libraries(test_ramdisk_host PRIVATE coplandhost)
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/ramdisk_volumes)
    add_test(NAME unit_ramdisk_host COMMAND test_ramdisk_host ${CMAKE_CURRENT_BINARY_DIR}/ramdisk_volumes)
    set_tests_properties(unit_ramdisk_host PROPERTIES FIXTURES_SETUP ramdisk_volumes)
    foreach(rd_mb 1 2 4 8 9 16 32 64)
        add_test(NAME unit_ramdisk_hfscheck_${rd_mb}mb
                 COMMAND hfscheck ${CMAKE_CURRENT_BINARY_DIR}/ramdisk_volumes/rd${rd_mb}.img)
        set_tests_properties(unit_ramdisk_hfscheck_${rd_mb}mb PROPERTIES FIXTURES_REQUIRED ramdisk_volumes)
    endforeach()

    # USB core: the OpenHCI controller core and the bus logic, compiled as they are against a model card
    # written for the test (tests/unit/usb_test_model.h). Asset-free. Where a PowerPC cross compiler and
    # qemu-ppc are present the same test also runs freestanding as PowerPC code, the big-endian case.
    set(usb_sources
        ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/drivers/usb/ohci_core.c
        ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/drivers/usb/usb_core.c)
    set(usb_includes
        ${CMAKE_CURRENT_SOURCE_DIR}/include/copland
        ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/drivers/usb)
    add_executable(test_usb_host tests/unit/test_usb_host.c ${usb_sources})
    target_include_directories(test_usb_host PRIVATE ${usb_includes})
    add_test(NAME unit_usb_host COMMAND test_usb_host)
    set_tests_properties(unit_usb_host PROPERTIES TIMEOUT 120)
    # The whole path above the card: USBLib, the messages, USBServer, the plug-in boundary.
    set(usb_server_sources
        ${usb_sources}
        ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/drivers/usb/usb_proxy.c
        ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/drivers/usb/usb_server.c
        ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/drivers/usb/usb_lib.c
        ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/drivers/usb/usb_ohci_table.c)
    add_executable(test_usb_msc tests/unit/test_usb_msc.c source/copland/drivers/usb/usb_msc.c)
    target_include_directories(test_usb_msc PRIVATE ${usb_includes})
    add_test(NAME unit_usb_msc COMMAND test_usb_msc)
    add_executable(test_usb_msc_plugin tests/unit/test_usb_msc_plugin.c)
    target_include_directories(test_usb_msc_plugin PRIVATE ${usb_includes} source/copland/drivers/usb)
    add_test(NAME unit_usb_msc_plugin COMMAND test_usb_msc_plugin)
    add_executable(test_usb_msc_stop tests/unit/test_usb_msc_stop.c source/copland/drivers/usb/usb_msc.c)
    target_include_directories(test_usb_msc_stop PRIVATE ${usb_includes} source/copland/drivers/usb)
    add_test(NAME unit_usb_msc_stop COMMAND test_usb_msc_stop)
    add_executable(test_usb_hid tests/unit/test_usb_hid.c source/copland/drivers/usb/usb_hid.c)
    target_include_directories(test_usb_hid PRIVATE ${usb_includes})
    add_test(NAME unit_usb_hid COMMAND test_usb_hid)
    add_executable(test_usb_hid_plugin tests/unit/test_usb_hid_plugin.c source/copland/drivers/usb/usb_hid.c)
    target_include_directories(test_usb_hid_plugin PRIVATE ${usb_includes} source/copland/drivers/usb)
    add_test(NAME unit_usb_hid_plugin COMMAND test_usb_hid_plugin)
    add_executable(test_usb_printer tests/unit/test_usb_printer.c source/copland/drivers/usb/usb_printer.c)
    target_include_directories(test_usb_printer PRIVATE ${usb_includes})
    add_test(NAME unit_usb_printer COMMAND test_usb_printer)
    add_executable(test_usb_mailbox tests/unit/test_usb_mailbox.c)
    target_include_directories(test_usb_mailbox PRIVATE ${usb_includes})
    add_test(NAME unit_usb_mailbox COMMAND test_usb_mailbox)
    add_executable(test_usb_server tests/unit/test_usb_server.c ${usb_server_sources})
    target_include_directories(test_usb_server PRIVATE ${usb_includes})
    target_compile_definitions(test_usb_server PRIVATE USB_HOST)
    add_test(NAME unit_usb_server COMMAND test_usb_server)
    set_tests_properties(unit_usb_server PROPERTIES TIMEOUT 300)
    find_program(COPLAND_PPC_CC NAMES powerpc-linux-gnu-gcc powerpc64-linux-gnu-gcc)
    find_program(COPLAND_QEMU_PPC NAMES qemu-ppc-static qemu-ppc)
    if(COPLAND_PPC_CC AND COPLAND_QEMU_PPC)
        file(GLOB usb_headers ${CMAKE_CURRENT_SOURCE_DIR}/include/copland/usb*.h
             ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/drivers/usb/*.h)
        set(usb_drivers ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/drivers/usb)
        foreach(usb_test host server msc msc_plugin msc_stop hid hid_plugin printer mailbox)
            set(usb_ppc ${CMAKE_CURRENT_BINARY_DIR}/test_usb_${usb_test}_ppc)
            set(usb_ppc_name unit_usb_${usb_test}_ppc_bigendian)
            set(usb_ppc_defines)
            set(usb_ppc_sources)
            if(usb_test STREQUAL "host")
                set(usb_ppc ${CMAKE_CURRENT_BINARY_DIR}/test_usb_ppc)
                set(usb_ppc_name unit_usb_ppc_bigendian)
                set(usb_ppc_sources ${usb_sources})
            elseif(usb_test STREQUAL "server")
                set(usb_ppc_sources ${usb_server_sources})
                set(usb_ppc_defines -DUSB_HOST)
            elseif(usb_test MATCHES "^msc(_stop)?$")
                set(usb_ppc_sources ${usb_drivers}/usb_msc.c)
            elseif(usb_test MATCHES "^hid")
                set(usb_ppc_sources ${usb_drivers}/usb_hid.c)
            elseif(usb_test STREQUAL "printer")
                set(usb_ppc_sources ${usb_drivers}/usb_printer.c)
            endif()
            if(usb_test MATCHES "plugin")
                # the plug-ins are included by their tests
                file(GLOB usb_plugins ${usb_drivers}/*_d11e4.c)
            else()
                set(usb_plugins)
            endif()
            add_custom_command(
                OUTPUT ${usb_ppc}
                COMMAND ${COPLAND_PPC_CC} -m32 -mbig-endian -mcpu=601 -msoft-float -msdata=none -ffreestanding
                        -fno-pic -fno-tree-loop-distribute-patterns -O2 -std=c99 -Wall -Wextra -Werror
                        -DUSB_TEST_BARE ${usb_ppc_defines} -nostdlib -static
                        -I${CMAKE_CURRENT_SOURCE_DIR}/include/copland
                        -I${CMAKE_CURRENT_SOURCE_DIR}/source/copland/drivers/usb
                        ${usb_ppc_sources} ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_usb_${usb_test}.c
                        -o ${usb_ppc}
                DEPENDS ${usb_ppc_sources} ${usb_plugins} tests/unit/test_usb_${usb_test}.c tests/unit/usb_test_model.h
                        tests/unit/usb_test_bare.h ${usb_headers}
                VERBATIM)
            add_custom_target(test_usb_${usb_test}_ppc_bin ALL DEPENDS ${usb_ppc})
            add_test(NAME ${usb_ppc_name} COMMAND ${COPLAND_QEMU_PPC} ${usb_ppc})
            set_tests_properties(${usb_ppc_name} PROPERTIES TIMEOUT 300)
        endforeach()
    else()
        message(STATUS "SKIP: the big-endian USB tests need a PowerPC cross compiler and qemu-ppc")
    endif()

    # InputDevices library, compiled as it is against a fake kernel.
    add_executable(test_input_devices_library_host tests/unit/test_input_devices_library_host.c)
    target_include_directories(test_input_devices_library_host PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include/copland
    )
    add_test(NAME unit_input_devices_library_host COMMAND test_input_devices_library_host)
    # What that library does to the records, the input settings and their preferences. Asset-free.
    add_executable(test_input_filter_host tests/unit/test_input_filter_host.c)
    target_include_directories(test_input_filter_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    add_test(NAME unit_input_filter_host COMMAND test_input_filter_host)
    # CursorDevices library, compiled as it is against a fake registry and cursor. Asset-free.
    add_executable(test_cursor_devices_host tests/unit/test_cursor_devices_host.c)
    target_include_directories(test_cursor_devices_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    add_test(NAME unit_cursor_devices_host COMMAND test_cursor_devices_host)
    add_executable(test_easy_access_panel_host tests/unit/test_easy_access_panel_host.c)
    target_include_directories(test_easy_access_panel_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    add_test(NAME unit_easy_access_panel_host COMMAND test_easy_access_panel_host)

    add_executable(test_coplandhost tests/unit/test_coplandhost.c)
    target_link_libraries(test_coplandhost PRIVATE coplandhost)
    add_test(NAME unit_coplandhost COMMAND test_coplandhost)

    # Synthetic-ELF cases of tests/unit/test_elf2pef_cfm_abi.py, run against the C99 elf2pef (ADR-0009 Phase 2)
    add_executable(test_elf2pef_synthetic tests/unit/test_elf2pef_synthetic.c)
    target_link_libraries(test_elf2pef_synthetic PRIVATE coplandhost)
    add_test(NAME unit_elf2pef_synthetic
             COMMAND test_elf2pef_synthetic $<TARGET_FILE:elf2pef> ${CMAKE_CURRENT_BINARY_DIR}/elf2pef_synthetic)

    # Read-only APM/HFS layer on the synthetic image of tests/unit/test_binary_tools_fixture.py (ADR-0009 Phase 3)
    add_executable(test_hfs_reader tests/unit/test_hfs_reader.c)
    target_link_libraries(test_hfs_reader PRIVATE coplandhost)
    add_test(NAME unit_hfs_reader COMMAND test_hfs_reader ${CMAKE_CURRENT_BINARY_DIR}/hfs_reader)

    # In-place HFS write primitives (ports of write_fork / _align_btree_to_alblk, ADR-0009 Phase 3)
    add_executable(test_hfs_writer tests/unit/test_hfs_writer.c)
    target_link_libraries(test_hfs_writer PRIVATE coplandhost)
    add_test(NAME unit_hfs_writer COMMAND test_hfs_writer ${CMAKE_CURRENT_BINARY_DIR}/hfs_writer)

    # Catalog clean-up step (owner-approved 2026-12-20): ch_hfs_clear_start_blocks and goldenpatch
    # --clear-start-blocks on a synthetic volume; every byte but the filStBlk/filRStBlk of file
    # records is compared. Asset-free (Rule 17).
    add_executable(test_hfs_clear_start_blocks tests/unit/test_hfs_clear_start_blocks.c)
    target_link_libraries(test_hfs_clear_start_blocks PRIVATE coplandhost)
    add_test(NAME unit_hfs_clear_start_blocks
             COMMAND test_hfs_clear_start_blocks ${CMAKE_CURRENT_BINARY_DIR}/hfs_clear_start_blocks
                     $<TARGET_FILE:goldenpatch>)

    # Read-only HFS consistency check (play-mode disk check, 2026-12-21): synthetic volume, clean and
    # one test per damage (asset-free, Rule 17); the golden part is registered below when the local
    # images exist.
    add_executable(test_hfs_check tests/unit/test_hfs_check.c)
    target_link_libraries(test_hfs_check PRIVATE coplandhost)
    add_test(NAME unit_hfs_check COMMAND test_hfs_check)

    # HFS volume expansion (port of expand_hfs_volume, ADR-0009 Phase 3 G1): synthetic 64 KiB
    # fixture expanded to 1 MiB with 4096 B blocks; geometry, VBM, MDB/AltMDB and fork round trip.
    add_executable(test_hfs_expand tests/unit/test_hfs_expand.c)
    target_link_libraries(test_hfs_expand PRIVATE coplandhost)
    add_test(NAME unit_hfs_expand COMMAND test_hfs_expand ${CMAKE_CURRENT_BINARY_DIR}/hfs_expand)

    # CTest port of the hfs_inject_pef.py half of tests/unit/test_binary_tools_fixture.py
    # (ADR-0009 Phase 3, ruling Q3): same synthetic 64 KiB image, Rule-15 refusals, non-
    # destructive injection (dlen 112 -> 256, zero-padded data fork, cfrg untouched),
    # oversize/non-PEF refusals, --in-place mode, unknown-target death.
    add_executable(test_hfsinject_fixture tests/unit/test_hfsinject_fixture.c)
    target_link_libraries(test_hfsinject_fixture PRIVATE coplandhost)
    add_test(NAME unit_hfsinject_fixture
             COMMAND test_hfsinject_fixture $<TARGET_FILE:hfsinject> ${CMAKE_CURRENT_BINARY_DIR}/hfsinject_fixture)

    # ISO suite (B4 isolation proof, 2026-12-23): the suite's pure logic and report on synthetic data
    # (asset-free, Rule 17); isoreport reads a run's log. The guest half is tests/iso_suite/build_guest.sh.
    add_library(iso_suite_host STATIC tests/iso_suite/guest/iso_core.c tests/iso_suite/guest/iso_srvcore.c
        tests/iso_suite/host/isoreport.c)
    target_include_directories(iso_suite_host PUBLIC tests/iso_suite/guest tests/iso_suite/host)
    target_link_libraries(iso_suite_host PUBLIC coplandhost)
    if(MSVC)
        target_compile_definitions(iso_suite_host PUBLIC _CRT_SECURE_NO_WARNINGS)
    endif()
    add_executable(isoreport tests/iso_suite/host/isoreport_main.c)
    target_link_libraries(isoreport PRIVATE iso_suite_host)
    add_executable(test_iso tests/iso_suite/host/test_iso.c)
    target_link_libraries(test_iso PRIVATE iso_suite_host)
    add_test(NAME unit_iso_suite COMMAND test_iso)

    # mkcfmapp --size-flags (2026-12-18, the background-only Debugger Switch 'appe'): asset-free,
    # synthetic PEF; default flags unchanged, 0x1480 applied, bad values refused.
    add_executable(test_mkcfmapp_flags tests/unit/test_mkcfmapp_flags.c)
    target_link_libraries(test_mkcfmapp_flags PRIVATE coplandhost)
    add_test(NAME unit_mkcfmapp_flags
             COMMAND test_mkcfmapp_flags $<TARGET_FILE:mkcfmapp> ${CMAKE_CURRENT_BINARY_DIR}/mkcfmapp_flags_test)

    # cstverdict (ADR-0009 Phase 4, first `cstd` slice, 2026-12-19): asset-free; run_cst.py's classify,
    # RESULT_RE and verdict, with test_cst_host.py's cases.
    add_executable(test_cstverdict tests/unit/test_cstverdict.c)
    target_link_libraries(test_cstverdict PRIVATE coplandhost)
    add_test(NAME unit_cstverdict COMMAND test_cstverdict)

    # cmpverdict (ADR-0009 group E, 2026-12-23): asset-free; the comparison harness's scenario parser and
    # verdict rules.
    add_executable(test_cmpverdict tests/unit/test_cmpverdict.c)
    target_link_libraries(test_cmpverdict PRIVATE coplandhost)
    add_test(NAME unit_cmpverdict COMMAND test_cmpverdict)

    # wsscorpus (WSS step 0b, ADR-0012, 2026-12-20): asset-free; synthetic MacBinary II copies and
    # manifests (OK / SKIP / MISMATCH / BAD and every lint refusal) plus the resource-fork reader. The
    # second test lints the tracked manifest, so a malformed row fails `make check` and CI.
    add_executable(test_wsscorpus tests/unit/test_wsscorpus.c)
    target_link_libraries(test_wsscorpus PRIVATE coplandhost)
    add_test(NAME unit_wsscorpus
             COMMAND test_wsscorpus $<TARGET_FILE:wsscorpus> ${CMAKE_CURRENT_BINARY_DIR}/wsscorpus_test)
    add_test(NAME unit_wsscorpus_manifest
             COMMAND wsscorpus lint ${CMAKE_CURRENT_SOURCE_DIR}/tests/wss/corpus/manifest.tsv)
    # Developer kit (2026-12-23): the export index and the build command with its kit check; asset-free,
    # made-up names in synthetic PEF, ELF and HFS.
    add_executable(test_sdkindex tests/unit/test_sdkindex.c)
    target_link_libraries(test_sdkindex PRIVATE coplandhost)
    add_test(NAME unit_sdkindex COMMAND test_sdkindex $<TARGET_FILE:sdkindex> ${CMAKE_CURRENT_BINARY_DIR}/sdkindex_test)
    add_executable(test_sdkbuild tests/unit/test_sdkbuild.c)
    target_link_libraries(test_sdkbuild PRIVATE coplandhost)
    add_test(NAME unit_sdkbuild COMMAND test_sdkbuild $<TARGET_FILE:sdkbuild> ${CMAKE_CURRENT_BINARY_DIR}/sdkbuild_test)
    add_executable(test_sdkrules tests/unit/test_sdkrules.c)
    target_link_libraries(test_sdkrules PRIVATE coplandhost)
    add_test(NAME unit_sdkrules COMMAND test_sdkrules $<TARGET_FILE:sdkrules> ${CMAKE_CURRENT_BINARY_DIR}/sdkrules_test)
    add_executable(test_sdkheaders tests/unit/test_sdkheaders.c)
    target_link_libraries(test_sdkheaders PRIVATE coplandhost)
    add_test(NAME unit_sdkheaders
             COMMAND test_sdkheaders $<TARGET_FILE:sdkheaders> ${CMAKE_CURRENT_BINARY_DIR}/sdkheaders_test)
    add_executable(test_sdkworker tests/unit/test_sdkworker.c)
    add_test(NAME unit_sdkworker COMMAND test_sdkworker)

    # WS-L link closure (WSS step 0c, 2026-12-20): asset-free; synthetic PEF fragments and 'cfrg'
    # resources, the "system" a host folder (--system). Also the cfrg, PEF linkage and folder readers.
    add_executable(test_wslinks tests/unit/test_wslinks.c)
    target_link_libraries(test_wslinks PRIVATE coplandhost)
    add_test(NAME unit_wslinks
             COMMAND test_wslinks $<TARGET_FILE:wsscorpus> ${CMAKE_CURRENT_BINARY_DIR}/wslinks_test)
    # wsscorpus scan on the golden (plan item C1): registered only when the pm7500 golden and the corpus
    # copies exist (assets/ is .gitignore'd); Internet Explorer stops at OTExitPatchPriv, SoundApp loads.
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img AND
       IS_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/assets/corpus)
        add_test(NAME unit_wsscan_golden
                 COMMAND test_wslinks $<TARGET_FILE:wsscorpus> ${CMAKE_CURRENT_BINARY_DIR}/wsscan_golden_test
                         ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img
                         ${CMAKE_CURRENT_SOURCE_DIR}/assets/corpus)
    endif()
    # WS-R (2026-12-20): asset-free; the generated case files (hashes, where each case's damage sits,
    # the F-33 check boundary, determinism, --exclude, the guest list) and the verdict on synthetic
    # cst_report.json files.
    add_executable(test_wssrsrc tests/unit/test_wssrsrc.c)
    target_link_libraries(test_wssrsrc PRIVATE coplandhost)
    add_test(NAME unit_wssrsrc
             COMMAND test_wssrsrc $<TARGET_FILE:wssrsrc> ${CMAKE_CURRENT_BINARY_DIR}/wssrsrc_test)
    # QuickTime check (2026-12-23): asset-free; an independent decoder of the generated movies, the period
    # encoders' rules, determinism and the verdict on synthetic cst_report.json files.
    add_executable(test_qtmovies tests/unit/test_qtmovies.c)
    target_link_libraries(test_qtmovies PRIVATE coplandhost)
    add_test(NAME unit_qtmovies
             COMMAND test_qtmovies $<TARGET_FILE:qtmovies> ${CMAKE_CURRENT_BINARY_DIR}/qtmovies_test)

    # PEF loader-word encoders (code review A1-13, 2026-12-19): asset-free; fields refuse instead of
    # truncating.
    add_executable(test_pef_encoders tests/unit/test_pef_encoders.c)
    target_link_libraries(test_pef_encoders PRIVATE coplandhost)
    add_test(NAME unit_pef_encoders COMMAND test_pef_encoders)

    # ch_pef_add_reexport / ch_pef_loader_only_rebuild (B4 batch 3 Part A, 2026-12-20): asset-free,
    # synthetic loader-only PEFs; positive run plus four refusals matched by their ch_die message.
    add_executable(test_pef_reexport tests/unit/test_pef_reexport.c)
    target_link_libraries(test_pef_reexport PRIVATE coplandhost)
    add_test(NAME unit_pef_reexport COMMAND test_pef_reexport)
    foreach(pr_case dup:already\ exported relocs:with\ relocations unordered:slot-grouped nonascii:must\ be\ ASCII)
        string(REPLACE ":" ";" pr_parts "${pr_case}")
        list(GET pr_parts 0 pr_name)
        list(GET pr_parts 1 pr_msg)
        add_test(NAME unit_pef_reexport_refuse_${pr_name}
                 COMMAND test_pef_reexport --child ${pr_name})
        set_tests_properties(unit_pef_reexport_refuse_${pr_name} PROPERTIES
                             PASS_REGULAR_EXPRESSION "${pr_msg}")
    endforeach()

    # The seven own control panel programs draw the custom icon in their window header (B4 batch 21): each must import the
    # calls that do it (asset-free; reads config/pef/canonical/*.pef with pefdump).
    add_test(NAME unit_pef_panel_icon_imports
             COMMAND ${CMAKE_COMMAND} -DPEFDUMP=$<TARGET_FILE:pefdump> -DDIR=${CMAKE_CURRENT_SOURCE_DIR}/config/pef/canonical
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/check_pef_icon_imports.cmake)

    # stub2h (68K toolchain Phase 2, B4, 2026-12-19): asset-free; synthetic gPack7Stub words, the exact
    # header text, two-dimensional output and the refusals.
    add_executable(test_stub2h tests/unit/test_stub2h.c)
    add_test(NAME unit_stub2h
             COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/stub2h_test)
    set_tests_properties(unit_stub2h PROPERTIES FIXTURES_SETUP stub2h_dir)
    add_test(NAME unit_stub2h_run
             COMMAND test_stub2h $<TARGET_FILE:stub2h> ${CMAKE_CURRENT_BINARY_DIR}/stub2h_test)
    set_tests_properties(unit_stub2h_run PROPERTIES FIXTURES_REQUIRED stub2h_dir)

    # The bounded resource decompressors (F-38, 2026-12-22): the PowerPC code's own C source, built for the host.
    # Synthetic streams only.
    add_executable(test_resource_decompress_limits tests/unit/test_resource_decompress_limits.c
                   source/copland/system/resource_decompress_limits.c)
    target_include_directories(test_resource_decompress_limits PRIVATE include/copland)
    add_test(NAME unit_resource_decompress_limits COMMAND test_resource_decompress_limits)

    # "Sounds & Monitors" control panel: its pure logic (volume steps, mode list, 15-second rule,
    # preferences text), built for the host. Asset-free.
    add_executable(test_sounds_monitors_host tests/unit/test_sounds_monitors_host.c)
    add_test(NAME unit_sounds_monitors_host COMMAND test_sounds_monitors_host)
    # Two or more monitors in "Sounds & Monitors": snapping, the menu bar, undo. Asset-free.
    add_executable(test_monitor_arrange_host tests/unit/test_monitor_arrange_host.c)
    add_test(NAME unit_monitor_arrange_host COMMAND test_monitor_arrange_host)
    add_executable(test_sm_extras_host tests/unit/test_sm_extras_host.c)
    add_test(NAME unit_sm_extras_host COMMAND test_sm_extras_host)
    # "Energy" control panel and "Control Panels Startup": stops, limits, preferences and the check of the Power
    # library, also on the canonical Power.pef. Asset-free.
    add_executable(test_energy_host tests/unit/test_energy_host.c)
    add_test(NAME unit_energy_host
             COMMAND test_energy_host ${CMAKE_CURRENT_SOURCE_DIR}/config/pef/canonical/Power.pef)
    # Placeholder control panels: the table they are drawn from (creators, strings, layout, disclaimer). Asset-free.
    add_executable(test_placeholder_panels_host tests/unit/test_placeholder_panels_host.c)
    add_test(NAME unit_placeholder_panels_host COMMAND test_placeholder_panels_host)
    # "Apple Menu Options" and Recent Items: preferences, counts, entry names, the typed number. Asset-free.
    add_executable(test_apple_menu_options_logic tests/unit/test_apple_menu_options_logic.c)
    target_include_directories(test_apple_menu_options_logic PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland
                               ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/system)
    add_test(NAME unit_apple_menu_options_logic COMMAND test_apple_menu_options_logic)
    # Extensions Manager: kinds, required items, the merged list of the two folders, scrolling, sizes, the order
    # of the restart tries. Asset-free.
    add_executable(test_extensions_manager_host tests/unit/test_extensions_manager_host.c)
    add_test(NAME unit_extensions_manager_host COMMAND test_extensions_manager_host)
    # Mouse and General Controls: values and radio buttons, preferences text, disclaimers, hit testing. Asset-free.
    add_executable(test_mouse_panel_host tests/unit/test_mouse_panel_host.c)
    add_test(NAME unit_mouse_panel_host COMMAND test_mouse_panel_host)
    add_executable(test_folder_protection_host tests/unit/test_folder_protection_host.c)
    add_test(NAME unit_folder_protection_host COMMAND test_folder_protection_host)
    add_executable(test_paging_limit_host tests/unit/test_paging_limit_host.c)
    add_test(NAME unit_paging_limit_host COMMAND test_paging_limit_host)
    add_executable(test_menu_clock_host tests/unit/test_menu_clock_host.c)
    add_test(NAME unit_menu_clock_host COMMAND test_menu_clock_host)
    # Power cut: every prefix of every TCP/IP Preferences file tc_format writes (and of the Shut Down files) means the full file or off.
    add_executable(test_tcpip_prefix_host tests/unit/test_tcpip_prefix_host.c)
    add_test(NAME unit_tcpip_prefix_host COMMAND test_tcpip_prefix_host)
    # Power cut, second half: the new text followed by the tail of an older, longer text (every mix new[0..k) + old[k..) of two files); more than one connect= line, or a format=2 file without its right end= line, reads as off.
    add_executable(test_tcpip_torn_host tests/unit/test_tcpip_torn_host.c)
    add_test(NAME unit_tcpip_torn_host COMMAND test_tcpip_torn_host)
    add_executable(test_key_repeat_host tests/unit/test_key_repeat_host.c)
    add_test(NAME unit_key_repeat_host COMMAND test_key_repeat_host)
    target_include_directories(test_key_repeat_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    add_executable(test_general_controls_host tests/unit/test_general_controls_host.c)
    add_test(NAME unit_general_controls_host COMMAND test_general_controls_host)
    # What "Control Panels Startup" takes from the two panels' preferences files. Asset-free.
    add_executable(test_cp_startup_times_host tests/unit/test_cp_startup_times_host.c)
    add_test(NAME unit_cp_startup_times_host COMMAND test_cp_startup_times_host)
    # Launcher and ColorSync: order and cut names, the grid and its scrolling, the 'prof' filter. Asset-free.
    add_executable(test_launcher_panel_host tests/unit/test_launcher_panel_host.c)
    add_test(NAME unit_launcher_panel_host COMMAND test_launcher_panel_host)
    add_executable(test_colorsync_panel_host tests/unit/test_colorsync_panel_host.c)
    add_test(NAME unit_colorsync_panel_host COMMAND test_colorsync_panel_host)
    # Theming Studio: the recolouring core (mapping, refusals, truncation, damage; the image's own themes when the
    # golden is there, else skipped) and the program's names, layout and file sequence. Asset-free.
    add_executable(test_theme_recolor tests/unit/test_theme_recolor.c)
    target_link_libraries(test_theme_recolor PRIVATE coplandhost)
    if(NOT MSVC)
        target_link_libraries(test_theme_recolor PRIVATE m) # the floating point reference of the 256 colors
    endif()
    add_test(NAME unit_theme_recolor COMMAND test_theme_recolor
             ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img)
    # The theme checker: each fault and its reason, damage and truncation, and the image's themes as above.
    add_executable(test_theme_check tests/unit/test_theme_check.c)
    target_link_libraries(test_theme_check PRIVATE coplandhost)
    add_test(NAME unit_theme_check COMMAND test_theme_check
             ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img)
    # The shared theme file: round trip, line ends, refusals, truncation and damage. Asset-free.
    add_executable(test_theme_recipe tests/unit/test_theme_recipe.c)
    add_test(NAME unit_theme_recipe COMMAND test_theme_recipe)
    # The host tool: a shared theme file gives the bytes its options give; a damaged fork is refused; a base of
    # another sum only warns. On a synthetic theme, and on the image's "Default Theme" when the golden is there.
    add_executable(test_themingstudio_tool tests/unit/test_themingstudio_tool.c)
    target_link_libraries(test_themingstudio_tool PRIVATE coplandhost)
    add_test(NAME unit_themingstudio_tool
             COMMAND test_themingstudio_tool $<TARGET_FILE:themingstudio>
                     ${CMAKE_CURRENT_BINARY_DIR}/themingstudio_tool_test
                     ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img)
    add_executable(test_theming_studio_host tests/unit/test_theming_studio_host.c)
    add_test(NAME unit_theming_studio_host COMMAND test_theming_studio_host)
    # Viewer: text conversion and wrapping, the GIF decoder, the checks of pictures, sounds and movies, and mutated
    # files through every parser. Asset-free.
    add_executable(test_viewer_host tests/unit/test_viewer_host.c)
    add_test(NAME unit_viewer_host COMMAND test_viewer_host)
    # The Finder's "Desktop" file: the program entry and bundle viewer_install writes. Asset-free.
    add_executable(test_desktop_file_host tests/unit/test_desktop_file_host.c)
    target_link_libraries(test_desktop_file_host PRIVATE coplandhost)
    add_test(NAME unit_desktop_file_host COMMAND test_desktop_file_host)
    # Date & Time, Keyboard and Memory: the calendar, the megabytes, the greyed parts. Asset-free.
    add_executable(test_date_time_panel_host tests/unit/test_date_time_panel_host.c)
    add_test(NAME unit_date_time_panel_host COMMAND test_date_time_panel_host)
    # Menu bar clock and Control Strip: preferences, the clock's text, positions, hit testing, module order; and the
    # 22 library calls on a fake file system (GCC or Clang only: the panel kit's Toolbox types). Asset-free.
    add_executable(test_control_strip_logic tests/unit/test_control_strip_logic.c)
    add_test(NAME unit_control_strip_logic COMMAND test_control_strip_logic)
    add_executable(test_control_strip_open_panel tests/unit/test_control_strip_open_panel.c)
    add_test(NAME unit_control_strip_open_panel COMMAND test_control_strip_open_panel)
    if(NOT MSVC)
        add_executable(test_control_strip_calls tests/unit/test_control_strip_calls.c)
        target_compile_options(test_control_strip_calls PRIVATE -Wno-unused-function)
        add_test(NAME unit_control_strip_calls COMMAND test_control_strip_calls)
    endif()
    # Numbers: the formats, the preferences file, the bytes of 'itl0' and 'itl4', keys and the window. Asset-free.
    add_executable(test_euro_fonts_host tests/unit/test_euro_fonts_host.c tools/host/goldenpatch/euro_fonts.c)
    target_link_libraries(test_euro_fonts_host PRIVATE coplandhost)
    add_test(NAME unit_euro_fonts_host COMMAND test_euro_fonts_host)
    add_executable(test_numbers_panel_host tests/unit/test_numbers_panel_host.c)
    add_test(NAME unit_numbers_panel_host COMMAND test_numbers_panel_host)
    add_executable(test_keyboard_panel_host tests/unit/test_keyboard_panel_host.c)
    add_test(NAME unit_keyboard_panel_host COMMAND test_keyboard_panel_host)
    add_executable(test_memory_panel_host tests/unit/test_memory_panel_host.c)
    add_test(NAME unit_memory_panel_host COMMAND test_memory_panel_host)
    # InternetConfig (with its record file and the Internet panel's logic), FontSync and QuickTime Settings. Asset-free.
    add_executable(test_internet_config_host tests/unit/test_internet_config_host.c)
    add_test(NAME unit_internet_config_host COMMAND test_internet_config_host)
    add_executable(test_fontsync_host tests/unit/test_fontsync_host.c)
    add_test(NAME unit_fontsync_host COMMAND test_fontsync_host)
    add_executable(test_quicktime_panel_host tests/unit/test_quicktime_panel_host.c)
    add_test(NAME unit_quicktime_panel_host COMMAND test_quicktime_panel_host)
    # File Synchronization: the walk on a fake file system, paths, preferences, hit testing. Asset-free.
    add_executable(test_file_sync_panel_host tests/unit/test_file_sync_panel_host.c)
    add_test(NAME unit_file_sync_panel_host COMMAND test_file_sync_panel_host)
    # Appearance: the 'thme' filter, the current theme, the list and its scrolling. Asset-free.
    add_executable(test_appearance_panel_host tests/unit/test_appearance_panel_host.c)
    add_test(NAME unit_appearance_panel_host COMMAND test_appearance_panel_host)
    # Map: Fract and degrees, the zone, the pixels, Set; and the converter of its coastlines. Asset-free.
    add_executable(test_map_panel_host tests/unit/test_map_panel_host.c)
    add_test(NAME unit_map_panel_host COMMAND test_map_panel_host)
    add_executable(test_shp2coast tests/unit/test_shp2coast.c)
    add_test(NAME unit_shp2coast
             COMMAND test_shp2coast $<TARGET_FILE:shp2coast> ${CMAKE_CURRENT_BINARY_DIR}/shp2coast_test)
    # mkicon, the artists' icon converter: synthetic pictures, exact resource bytes, refusals. Asset-free.
    add_executable(test_mkicon_host tests/unit/test_mkicon_host.c)
    target_link_libraries(test_mkicon_host PRIVATE coplandhost)
    add_test(NAME unit_mkicon_host
             COMMAND test_mkicon_host $<TARGET_FILE:mkicon> ${CMAKE_CURRENT_BINARY_DIR}/mkicon_test)
    # mkicon's PNG reader, the derived 16 x 16 icons and --list; and the contributed pictures: their SHA-256,
    # the resources made from them, and that tools/host/goldenpatch/panel_icons_data.h (compiled into goldenpatch) is
    # what mkicon --list makes from them now. Asset-free.
    # About This Macintosh layout (B4 batch 21): pure layout rules + stage constants, asset-free
    add_executable(test_goldenpatch_about_layout tests/unit/test_goldenpatch_about_layout.c)
    add_test(NAME unit_goldenpatch_about_layout COMMAND test_goldenpatch_about_layout)
    # goldenpatch's patched machine code: the readable assembly in patch_source/ must give the bytes of the C
    # arrays. Needs the PowerPC and 68K cross binutils; without them it is skipped.
    if(UNIX)
        add_test(NAME unit_patch_source
                 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/host/goldenpatch/patch_source/check.sh)
        set_tests_properties(unit_patch_source PROPERTIES SKIP_RETURN_CODE 77)
    endif()
    add_executable(test_mkicon_png tests/unit/test_mkicon_png.c tools/host/mkicon/png_read.c)
    target_include_directories(test_mkicon_png PRIVATE tools/host/mkicon)
    target_link_libraries(test_mkicon_png PRIVATE coplandhost)
    add_dependencies(test_mkicon_png mkicon)
    add_test(NAME unit_mkicon_png
             COMMAND test_mkicon_png $<TARGET_FILE:mkicon> ${CMAKE_CURRENT_BINARY_DIR}/mkicon_png_test
                     ${CMAKE_CURRENT_SOURCE_DIR}/tools/host/goldenpatch/contributed_icons
                     ${CMAKE_CURRENT_SOURCE_DIR}/tools/host/goldenpatch/panel_icons_data.h)
    # Start library: parameter RAM and Open Firmware's "boot-device" against a fake NVRAM family. Asset-free.
    add_executable(test_start_library_host tests/unit/test_start_library_host.c)
    target_include_directories(test_start_library_host PRIVATE include/copland)
    add_test(NAME unit_start_library_host COMMAND test_start_library_host)
    # "Startup Disk": rows, start-up record, hit testing, disclaimers, the window. Asset-free.
    add_executable(test_startup_disk_panel_host tests/unit/test_startup_disk_panel_host.c)
    target_include_directories(test_startup_disk_panel_host PRIVATE include/copland)
    add_test(NAME unit_startup_disk_panel_host COMMAND test_startup_disk_panel_host)
    # "TCP/IP": what the panel shows, takes and writes, against a made-up network. Asset-free.
    add_executable(test_tcpip_panel_host tests/unit/test_tcpip_panel_host.c)
    target_include_directories(test_tcpip_panel_host PRIVATE include/copland)
    add_test(NAME unit_tcpip_panel_host COMMAND test_tcpip_panel_host)
    # What the panels call for time zone, shut-down warning and Documents folder. Asset-free.
    add_executable(test_panel_settings_host tests/unit/test_panel_settings_host.c)
    add_test(NAME unit_panel_settings_host COMMAND test_panel_settings_host)
    add_executable(test_shutdown_helper_host tests/unit/test_shutdown_helper_host.c)
    add_test(NAME unit_shutdown_helper_host COMMAND test_shutdown_helper_host)
    # NetBye (net54 test program, never shipped): the send/finish state machine of source/copland/net/otmod/netbye_logic.h. Asset-free.
    add_executable(test_netbye_host tests/unit/test_netbye_host.c)
    add_test(NAME unit_netbye_host COMMAND test_netbye_host)
    add_executable(test_finder_watch_host tests/unit/test_finder_watch_host.c)
    add_test(NAME unit_finder_watch_host COMMAND test_finder_watch_host)
    add_executable(test_sleep_helper_host tests/unit/test_sleep_helper_host.c)
    target_include_directories(test_sleep_helper_host PRIVATE include/copland)
    add_test(NAME unit_sleep_helper_host COMMAND test_sleep_helper_host)

    # _OSDispatch completed descriptor (FBB-22, 2026-12-22): InstallOSDispatchFrontEnd() and what it uses, compiled
    # from the library source against a fake trap table, with C models of both record searches. Asset-free.
    set(osd_dir ${CMAKE_CURRENT_BINARY_DIR}/osdispatch_test)
    set(osd_lib ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/system/blue_box_68k_exception_vectors.c)
    set(osd_extract ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/osdispatch_extract.cmake)
    add_custom_command(
        OUTPUT ${osd_dir}/osdispatch_install.inc
        COMMAND ${CMAKE_COMMAND} -E make_directory ${osd_dir}
        COMMAND ${CMAKE_COMMAND} -DSOURCE=${osd_lib} -DOUT=${osd_dir}/osdispatch_install.inc -P ${osd_extract}
        DEPENDS ${osd_lib} ${osd_extract}
        VERBATIM)
    add_executable(test_osdispatch tests/unit/test_osdispatch.c ${osd_dir}/osdispatch_install.inc)
    target_include_directories(test_osdispatch PRIVATE ${osd_dir})
    add_test(NAME unit_osdispatch COMMAND test_osdispatch)

    # R1's two ways out of a classic program (FBB-11 addendum, 2026-12-23): a current port in the released stack
    # is replaced before the first window walk. Compiled from the library source. Asset-free.
    set(r1x_dir ${CMAKE_CURRENT_BINARY_DIR}/r1_exit_test)
    set(r1x_extract ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/r1_exit_extract.cmake)
    add_custom_command(
        OUTPUT ${r1x_dir}/r1_exit.inc ${r1x_dir}/r1_leave_port.inc
        COMMAND ${CMAKE_COMMAND} -E make_directory ${r1x_dir}
        COMMAND ${CMAKE_COMMAND} -DSOURCE=${osd_lib} -DOUT_EXIT=${r1x_dir}/r1_exit.inc
                -DOUT_PORT=${r1x_dir}/r1_leave_port.inc -P ${r1x_extract}
        DEPENDS ${osd_lib} ${r1x_extract}
        VERBATIM)
    add_executable(test_r1_exit tests/unit/test_r1_exit.c ${r1x_dir}/r1_exit.inc ${r1x_dir}/r1_leave_port.inc)
    target_include_directories(test_r1_exit PRIVATE ${r1x_dir})
    add_test(NAME unit_r1_exit COMMAND test_r1_exit)

    # enduserpatch --no-debugger-traps (owner decision 2026-12-15, Study C option (b)): runs on the
    # local pm7500 B3 golden (read only) and checks the refusals, the 13-word patch, that nothing
    # outside the trap words changes, idempotency and the unknown-library refusal. assets/ is
    # .gitignore'd, so the test is registered only when the golden exists. The 256 MiB scratch
    # copies go in a build-tree directory, never /tmp.
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img)
        add_executable(test_enduserpatch tests/unit/test_enduserpatch.c)
        target_link_libraries(test_enduserpatch PRIVATE coplandhost)
        add_test(NAME unit_enduserpatch
                 COMMAND test_enduserpatch $<TARGET_FILE:enduserpatch>
                         ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img
                         ${CMAKE_CURRENT_BINARY_DIR}/enduserpatch_test)
    endif()

    # hfscheck on the three local goldens (read only): each must be clean.
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img AND
       EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_gossamer.img AND
       EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7100.img)
        add_test(NAME unit_hfs_check_goldens
                 COMMAND test_hfs_check
                         ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img
                         ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_gossamer.img
                         ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7100.img)
    else()
        list(APPEND COPLAND_HFSCHECK_SKIPPED unit_hfs_check_goldens)
    endif()

    # SHA-256 (FIPS 180-4) for the goldenpatch port (ADR-0009 Phase 3, Claude ruling 14:06 (a)):
    # known-answer vectors, plus a sha256sum-match check on the tracked pm7500 golden. assets/ is
    # .gitignore'd (local-only), so the golden-match test is registered only when the asset exists
    # at configure time; on this machine it runs against the tracked golden (d8eb9c92… = sha256sum, the pm7500
    # golden of B4 batch 22, promoted 2027-01-02); before it 12c26ea5…, kept as *.pre_b4b22.img, the golden of B4 batch 21, promoted 2026-12-29; before it 25b9469e…,
    # the pm7500 image of the assembled B4 batch 21 candidate with finder_about_layout (the About This Macintosh window; before it e9c0feb1…, without it), panel_icons_install, the placeholder program that
    # draws the custom icon and the five panel programs that do (header picture), not promoted; the check fails until that image is the golden in assets/); before it
    # de253cef…, the same with an Apple Menu Options program that did not load the icon; before it c2491913…, without the five panel programs; before that fc3cf03f…, without the icons (6a686c6d… had the
    # operation but still the old placeholder program);
    # before it 614148d1…, the pm7500 golden of B4 batch 20; before it 2ab0ba5c…, kept as *.pre_b4b20.img, the golden of B4 batch 19, promoted 2026-12-25 (USB family, F-72, F-74 to F-77, the
    # settings work, IMA 4:1 recording); before it 3ca09ba8…, kept as *.pre_b4b19.img, the golden of B4 batch 18 (the
    # Apple menu's "Control Panels" submenu and folder aliases as submenus, the scroll arrow
    # of long menus, "Appearance" and "Map", the recording window, F-71, 2026-12-24); the previous pins start with 252dffd0…, kept as
    # *.pre_b4b18.img, the golden of B4 batch 17 ("Sounds & Monitors" with monitor arrangement and sound input, nine control
    # panels, 2026-12-24), followed by dbe81e10…, kept as *.pre_b4b17.img, the golden of B4 batch 16 (QuickTime, sound recording, plug and play slice 3, placeholder panels, F-69,
    # F-70, 2026-12-24), followed by f5bff485…, the golden of B4 batches 14 and 15 (2026-12-23), kept
    # as *.pre_b4b16.img, followed by f9d2fe16…, the B4 batch-13 golden (F-58, F-59), kept as *.pre_b4b14.img, followed by c8dacc91…, the B4 batch-12 golden
    # (power, sound, F-48 to F-53 and F-55 to F-57, 2026-12-23), followed by 6bf1206f…, the B4 batch-11 golden of 2026-12-22 (F-41 to F-45, F-38 and F-46), kept as *.pre_b4b12.img,
    # followed by 93b7166b…, the B4 batch-10 golden of 2026-12-22 (FBB-22, FBB-23, F-39), followed by e90a158b…, the
    # B4 batch-9 golden of 2026-12-22 (FBB-21), kept as *.pre_b4b10.img, followed by 21bbbf5e…, the
    # B4 batch-8 golden of 2026-12-22 (F-35, F-36, F-37, FBB-14), followed by 6f0e4e59…, the
    # B4 batch-7 golden of 2026-12-22 (FBB-20, F-40), followed by 6c128f5b…, the
    # B4 batch-6 golden of 2026-12-21 (F-39), kept as *.pre_b4b7.img, followed by 1a2dc286…, the
    # B4 batch-5 golden of 2026-12-21 (FBB-19), kept as *.pre_b4b6.img, 460e1f16…, the
    # B4 batch-4 golden of 2026-12-21 (FBB-16/17/15), kept as *.pre_b4b5.img, followed by 78069901…, the
    # B4 batch-3 golden of 2026-12-21 (FBB-18, the BlockStorageServer review sites, NewGestaltValue and
    # TEGetHiliteRgn), kept as *.pre_b4b4.img, 76b242e7…, batch 2 of 2026-12-20, kept
    # as *.pre_b4b3.img, 86635e03…, batch 2a of 2026-12-19, kept as *.pre_b4b2.img, 96f4614d…,
    # batch 1, kept as *.pre_b4b2a.img, and 02ecfbb1…, the FBB-12 golden of 2026-12-16, kept as
    # *.pre_b4b1.img).
    add_executable(test_sha256 tests/unit/test_sha256.c)
    target_link_libraries(test_sha256 PRIVATE coplandhost)
    add_test(NAME unit_sha256 COMMAND test_sha256)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img)
        add_test(NAME unit_sha256_golden_match
                 COMMAND test_sha256
                         ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img
                         d8eb9c92e2719bf37390c2dc6fded8d04d00dc1dca2224c879ad1e864a8bd791)
    endif()

    # goldenpatch acceptance gate (ADR-0009 Phase 3): NOT REGISTERED YET. Stage 4b+ is not
    # yet ported (Claude review 2026-12-14 09:06 — the whole-image delta-table replay that
    # "passed" this gate on 2026-12-14 was rejected; the table files are deleted and the
    # evidence log renamed build/logs/goldenpatch_gate_20261214_REJECTED_delta.log).
    # Re-add the per-machine gate tests (B2 source asset + tracked golden SHA-256) when the
    # install-by-install port lands, together with a layout-shuffle check that can fail.

    # goldenpatch resource-fork bounds guards (Claude ruling 2026-12-14 15:35, malformed-fork
    # CTest): hand-built forks that trip exactly one guard each (header offset/length past end,
    # type list, type entry, resource entry, data length prefix, payload range, output too large)
    # must exit non-zero with the frozen "out of range" message and not crash; plus one positive
    # rename control. Child-process form (Claude 2026-12-15 08:50 item 4): one CTest per case,
    # `test_goldenpatch_rsrc_guard --child <case>`; the child captures its own stderr (tmpfile +
    # dup2) and an atexit handler verifies the frozen message and the absence of sanitizer/crash
    # output, then lets ch_die's exit(1) stand. CTest WILL_FAIL inverts the expected failure; a
    # crash is NOT inverted (a signal raises a CTest exception, which counts as FAILED even under
    # WILL_FAIL — verified 2026-12-15 with a throwaway two-test project), so a segfaulting guard
    # fails its test instead of passing. A guard that returns or prints the wrong message forces
    # exit(0), which counts as FAILED under WILL_FAIL. Portable C99 — no fork/pipe — so it builds
    # on Windows too, where stage4b.c is compiled as part of goldenpatch. Runs in the normal build
    # and in build/asan.
    # D11E4's complete QuickTimeLib (data fork; .rsrc beside it) for goldenpatch --quicktime-library. It is
    # Apple's and not in the repository: taken from -DCOPLAND_QUICKTIME_LIBRARY=PATH, or found in an unpacked
    # release beside the checkout that owns assets/. Tests that need it are registered only when it exists.
    set(COPLAND_QUICKTIME_LIBRARY "" CACHE FILEPATH "D11E4 Optional Pieces/QuickTimeLib (data fork)")
    set(GP_QUICKTIME_LIB "${COPLAND_QUICKTIME_LIBRARY}")
    if(NOT GP_QUICKTIME_LIB AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets")
        get_filename_component(GP_ASSETS_REAL "${CMAKE_CURRENT_SOURCE_DIR}/assets" REALPATH)
        file(GLOB GP_QUICKTIME_FOUND
             "${GP_ASSETS_REAL}/../../Apple Mac OS 8.0*/Copland D11E4/MacOS8_D11E4_ Folder/Mac OS 8 Runtime SW/Mac OS 8 D11E4 (Debug)/Optional Pieces/QuickTimeLib")
        if(GP_QUICKTIME_FOUND)
            list(GET GP_QUICKTIME_FOUND 0 GP_QUICKTIME_LIB)
        endif()
    endif()
    if(GP_QUICKTIME_LIB AND NOT EXISTS "${GP_QUICKTIME_LIB}")
        set(GP_QUICKTIME_LIB "")
    endif()

    add_executable(test_goldenpatch_rsrc_guard
                 tests/unit/test_goldenpatch_rsrc_guard.c
                 tools/host/goldenpatch/stage4b.c
                 tools/host/goldenpatch/euro_fonts.c
                 tools/host/goldenpatch/hfs_hcopy.c)
    target_compile_definitions(test_goldenpatch_rsrc_guard PRIVATE GOLDENPATCH_RSRC_TEST
        GOLDENPATCH_SOURCE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}"
        GOLDENPATCH_TEST_HFSCHECK="$<TARGET_FILE:hfscheck>"
        GOLDENPATCH_TEST_THEMINGSTUDIO="$<TARGET_FILE:themingstudio>")
    add_dependencies(test_goldenpatch_rsrc_guard hfscheck themingstudio)
    target_link_libraries(test_goldenpatch_rsrc_guard PRIVATE coplandhost)
    if(GP_QUICKTIME_LIB)
        target_compile_definitions(test_goldenpatch_rsrc_guard PRIVATE
            GOLDENPATCH_TEST_QUICKTIME_LIB="${GP_QUICKTIME_LIB}")
    endif()
    target_include_directories(test_goldenpatch_rsrc_guard PRIVATE "${RDL_GEN_DIR}")
    # goldenpatch hfsfs_paging_limit_protect (B4 L19 + X4): the appended words run against a synthetic volume.
    add_executable(test_goldenpatch_hfs_limits
                 tests/unit/test_goldenpatch_hfs_limits.c
                 tools/host/goldenpatch/stage4b.c
                 tools/host/goldenpatch/euro_fonts.c
                 tools/host/goldenpatch/hfs_hcopy.c)
    target_compile_definitions(test_goldenpatch_hfs_limits PRIVATE GOLDENPATCH_RSRC_TEST
        GOLDENPATCH_SOURCE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(test_goldenpatch_hfs_limits PRIVATE coplandhost)
    target_include_directories(test_goldenpatch_hfs_limits PRIVATE tools/host/goldenpatch "${RDL_GEN_DIR}")
    # goldenpatch panel_icons_install (B4 batch 21): the contributed control panel icons, on a synthetic volume. Asset-free;
    # the test starts a child process for each case (a refusal ends through ch_die).
    add_executable(test_goldenpatch_panel_icons
                 tests/unit/test_goldenpatch_panel_icons.c
                 tools/host/goldenpatch/stage4b.c
                 tools/host/goldenpatch/euro_fonts.c
                 tools/host/goldenpatch/hfs_hcopy.c)
    target_compile_definitions(test_goldenpatch_panel_icons PRIVATE GOLDENPATCH_RSRC_TEST
        GOLDENPATCH_SOURCE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(test_goldenpatch_panel_icons PRIVATE coplandhost)
    target_include_directories(test_goldenpatch_panel_icons PRIVATE tools/host/goldenpatch "${RDL_GEN_DIR}")
    add_test(NAME unit_goldenpatch_panel_icons
             COMMAND test_goldenpatch_panel_icons ${CMAKE_CURRENT_BINARY_DIR}/goldenpatch_panel_icons)
    foreach(gp_case patch_ok limit_rules protect_rules second_run wrong_hash wrong_result wrong_site wrong_context)
        add_test(NAME unit_goldenpatch_hfs_limits_${gp_case}
                 COMMAND test_goldenpatch_hfs_limits --child ${gp_case})
    endforeach()
    foreach(gp_case second_run wrong_hash wrong_result wrong_site wrong_context)
        set_tests_properties(unit_goldenpatch_hfs_limits_${gp_case} PROPERTIES WILL_FAIL TRUE)
    endforeach()

    # The network group (stage4b.c): a made-up volume, the stored files of config/pef/canonical. One case per run.
    add_executable(test_goldenpatch_network_install
                 tests/unit/test_goldenpatch_network_install.c
                 tools/host/goldenpatch/stage4b.c
                 tools/host/goldenpatch/euro_fonts.c
                 tools/host/goldenpatch/hfs_hcopy.c)
    target_compile_definitions(test_goldenpatch_network_install PRIVATE GOLDENPATCH_RSRC_TEST
        GOLDENPATCH_SOURCE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(test_goldenpatch_network_install PRIVATE coplandhost)
    target_include_directories(test_goldenpatch_network_install PRIVATE tools/host/goldenpatch "${RDL_GEN_DIR}")
    set(GP_NET_OK_CASES ok second_patches gossamer panel_no_icons)
    set(GP_NET_REFUSED_CASES second_group not_gossamer_reaches
        pef_missing_0 pef_missing_1 pef_missing_2 pef_missing_3 pef_missing_4 pef_missing_5 pef_missing_6
        pef_missing_7 pef_missing_8 pef_missing_9 pef_missing_10
        pef_wrong_0 pef_wrong_1 pef_wrong_2 pef_wrong_3 pef_wrong_4 pef_wrong_5 pef_wrong_6 pef_wrong_7
        pef_wrong_8 pef_wrong_9 pef_wrong_10
        libs_alone_wrong_7 libs_alone_missing_1 notice_missing notice_wrong
        no_otlib no_input no_startup no_eth wrong_otlib wrong_input wrong_startup wrong_eth
        exists_0 exists_1 exists_2 exists_3 exists_4 exists_5 exists_6 exists_7 exists_8
        no_room no_libs_folder hook_wrong startup_wrong
        panel_missing panel_other panel_rsrc panel_alone_other panel_alone_wrong_pef panel_twice)
    foreach(gp_case ${GP_NET_OK_CASES} ${GP_NET_REFUSED_CASES})
        add_test(NAME unit_goldenpatch_network_${gp_case}
                 COMMAND test_goldenpatch_network_install --child ${gp_case})
    endforeach()
    foreach(gp_case ${GP_NET_REFUSED_CASES})
        set_tests_properties(unit_goldenpatch_network_${gp_case} PROPERTIES WILL_FAIL TRUE)
    endforeach()

    set(GP_RSRC_GUARD_CASES
        104_header_past_end
        111_type_list
        117_type_entry
        125_resource_entry
        136_length_prefix
        277_payload_range
        353_output_too_large
        pad_beyond_allocation
        chooser_wrong_hash
        chooser_wrong_bytes
        aedm_wrong_hash
        aedm_wrong_bytes
        aedm_too_big
        aedml_wrong_hash
        aedml_wrong_wrapper
        aedml_wrong_null
        aedml_wrong_reco
        aedml_wrong_epilogue
        aedml_wrong_stub
        aedml_wrong_context
        aedml_wrong_length
        aedml_too_big
        aedml_wrong_result
        finder_about_wrong_hash
        finder_about_wrong_bytes
        finder_about_wrong_context
        coremenu_wrong_hash
        coremenu_wrong_bytes
        coremenu_too_big
        menusdiv_wrong_hash
        menusdiv_wrong_bytes
        menusdiv_wrong_first
        soundbundle_wrong_hash
        soundbundle_wrong_bytes
        soundbundle_wrong_ref
        soundbundle_wrong_result
        menusshow_wrong_hash
        menusshow_wrong_bytes
        menusshow_wrong_last
        menusshow_short_code
        menusshow_wrong_result
        mempurge_wrong_hash
        mempurge_wrong_bytes
        mempurge_wrong_last
        mempurge_wrong_first
        mempurge_wrong_result
        getdiraccess_wrong_hash
        getdiraccess_wrong_bytes
        getdiraccess_wrong_last
        getdiraccess_wrong_flag
        getdiraccess_wrong_tail
        getdiraccess_wrong_result
        eofgrow_wrong_hash
        eofgrow_wrong_bytes
        eofgrow_wrong_last
        eofgrow_wrong_result
        exactlen_wrong_hash
        exactlen_wrong_bytes
        exactlen_wrong_last
        exactlen_wrong_update
        exactlen_wrong_getlen
        exactlen_wrong_glue
        exactlen_wrong_attr_first
        exactlen_wrong_attr_last
        exactlen_wrong_result
        aenull_wrong_hash
        aenull_wrong_first
        aenull_wrong_last
        aenull_wrong_result
        ctb_image_wrong_hash
        ctb_image_short
        ctb_image_wrong_result
        ctb_pef_wrong_hash
        ctb_pef_not_pidata
        ctb_pef_wrong_image
        interfacelib_wrong_hash
        interfacelib_wrong_bytes
        interfacelib_too_big
        draglib_wrong_hash
        draglib_wrong_bytes
        draglib_too_big
        sysmenu_wrong_hash
        sysmenu_has_menu
        sysmenu_too_big
        sysname_wrong_hash
        sysname_wrong_str
        sysname_no_str
        sysname_two_str
        sysname_too_big
        sysname_already
        sysname_dirty_slack
        about_wrong_hash
        about_no_view
        about_two_views
        about_no_list
        about_list_inset_wrong
        about_already
        about_name_too_wide
        about_name_non_ascii
        about_empty_credit
        about_credit_too_wide
        about_credit_non_ascii
        about_nine_credits
        about_dirty_slack
        mapbody_wrong_hash
        mapbody_wrong_stwu
        mapbody_wrong_this
        mapbody_wrong_site
        mapbody_wrong_next
        mapbody_wrong_resume
        mapbody_wrong_lang
        mapbody_wrong_lang2
        mapbody_wrong_good
        mapbody_wrong_bad
        mapbody_wrong_result
        fontdir_wrong_hash
        fontdir_wrong_first
        fontdir_wrong_last
        fontdir_wrong_leave
        fontdir_wrong_glue
        fontdir_wrong_result
        ctxtype_wrong_hash
        ctxtype_wrong_first
        ctxtype_wrong_result
        ctxtype_twice
        floatcls_wrong_hash
        floatcls_wrong_first
        floatcls_wrong_last
        floatcls_wrong_result
        floatcls_twice
        rejoin_wrong_hash
        rejoin_wrong_first
        rejoin_wrong_last
        rejoin_wrong_result
        rejoin_twice
        aeown_wrong_hash
        aeown_wrong_first
        aeown_wrong_last
        aeown_wrong_result
        aeown_twice
        privateif_wrong_hash
        privateif_wrong_result
        privateif_too_big
        privateif_twice
        rdl_wrong_hash
        rdl_wrong_first
        rdl_wrong_last
        rdl_wrong_result
        f46_start_wrong_hash
        f46_start_wrong_first
        f46_start_wrong_last
        f46_start_wrong_result
        f46_start_twice
        qdtext_wrong_hash
        qdtext_wrong_first
        qdtext_wrong_end
        qdtext_wrong_after
        qdtext_wrong_result
        themebw_wrong_hash
        themebw_wrong_count
        themebw_compressed
        themebw_overrun
        themebw_short
        themebw_wrong_result
        themebw_twice themebw_data_tail
        tharrow_wrong_hash
        tharrow_wrong_layo
        tharrow_wrong_result
        tharrow_compressed
        tharrow_id_clash
        tharrow_tail_data
        tharrow_has_arrow
        tharrow_no_clut
        tharrow_tdat_clash
        tharrow_no_tdat
        tharrow_no_room tharrow_exact_no_room
        tharrow_twice
        trial_wrong_hash
        trial_wrong_first
        trial_wrong_last
        trial_wrong_result
        trial_twice
        framerings_wrong_hash
        framerings_wrong_first
        framerings_wrong_last
        framerings_wrong_result
        framerings_twice
        dispprefs_wrong_hash
        dispprefs_wrong_first
        dispprefs_wrong_site
        dispprefs_wrong_last
        dispprefs_short_code
        dispprefs_wrong_result
        dispprefs_twice
        asyncrec_wrong_hash
        asyncrec_wrong_first
        asyncrec_wrong_last
        asyncrec_wrong_result
        asyncrec_twice
        nvdirect_wrong_hash
        nvdirect_wrong_first
        nvdirect_wrong_last
        nvdirect_wrong_result
        nvdirect_twice
        sfoutput_wrong_hash
        sfoutput_wrong_first
        sfoutput_wrong_last
        sfoutput_wrong_result
        sfoutput_twice
        cliprow_wrong_hash
        cliprow_wrong_first
        cliprow_wrong_last
        cliprow_wrong_result
        cliprow_twice
        celllen_wrong_hash
        celllen_wrong_context
        celllen_wrong_store
        celllen_wrong_result
        lastclick_wrong_hash
        lastclick_wrong_context
        lastclick_wrong_word
        lastclick_wrong_result
        structres_wrong_hash
        structres_wrong_rsrc_hash
        structres_wrong_result
        structres_half
        structres_wrong_import
        structres_wrong_reloc
        indevchk_wrong_hash indevchk_wrong_word indevchk_wrong_result indevchk_second_run indevchk_wrong_size_site fmcchk_wrong_hash fmcchk_wrong_first fmcchk_wrong_last fmcchk_wrong_result fmcchk_second_run hfsbnd_wrong_hash hfsbnd_wrong_word hfsbnd_wrong_result hfsbnd_second_run
        nvrq_wrong_hash nvrq_wrong_first nvrq_wrong_last nvrq_wrong_result nvrq_second dmq_wrong_hash dmq_wrong_first dmq_wrong_last dmq_wrong_result dmq_second
        gcbat_wrong_hash
        gcbat_wrong_context
        gcbat_wrong_word
        gcbat_wrong_result
        gcbat_second_run
        fsd_wrong_hash
        fsd_trailer_wrong_word
        fsd_array_wrong_word
        fsd_area_wrong_word
        fsd_wrong_result fsd_bulk_wrong_word fsd_product_wrong_word
        fsd_second_run
        alcnt_wrong_hash
        alcnt_wrong_context
        alcnt_wrong_first
        alcnt_wrong_last
        alcnt_wrong_result
        ethpci_wrong_hash
        ethpci_wrong_context
        ethpci_wrong_first
        ethpci_wrong_last
        ethpci_wrong_result
        complist_wrong_hash
        complist_wrong_context
        complist_wrong_first
        complist_wrong_last
        complist_wrong_result
        compmoved_wrong_hash
        compmoved_wrong_first
        compmoved_wrong_last
        compmoved_wrong_result
        compinst_wrong_hash
        compinst_wrong_first
        compinst_wrong_last
        compinst_wrong_result
        sndshared_wrong_hash
        sndshared_wrong_rsrc_hash
        sndshared_wrong_result
        sndshared_wrong_rsrc_result
        sndshared_wrong_word
        sndshared_wrong_mixer
        sndshared_export_moved
        sndshared_has_term
        sndshared_wrong_first_site
        sndshared_wrong_last_site
        sndshared_wrong_room
        sndshared_half
        sndrate_wrong_hash
        sndrate_wrong_rsrc_hash
        sndrate_wrong_result
        sndrate_wrong_rsrc_result
        sndrate_wrong_site
        sndrate_wrong_glue
        sndrate_wrong_cfrg
        sndrate_wrong_open
        sndrate_wrong_default
        eppcsrv_wrong_hash
        eppcsrv_wrong_bytes
        eppcsrv_wrong_result
        adbsrv_wrong_hash
        adbsrv_wrong_bytes
        adbsrv_wrong_result
        eppchp_wrong_bytes
        adbhp_wrong_bytes
        psrv_twice
        psrv_wrong_hash
        psrv_wrong_result
        psrv_wrong_first_site
        psrv_wrong_last_site
        sfchk_twice
        sfchk_wrong_hash
        sfchk_wrong_result
        sfchk_wrong_first_site
        sfchk_wrong_last_site
        hfsum_twice
        hfsum_wrong_hash
        hfsum_wrong_result
        hfsum_wrong_busy
        hfsum_wrong_proc
        hfsum_wrong_async
        srvq_wrong_hash
        srvq_wrong_bytes
        nreg_wrong_hash
        nreg_wrong_bytes
        indev_wrong_hash
        indev_wrong_size
        indev_wrong_keep
        indev_wrong_find
        indev_wrong_none
        indev_wrong_gone
        indev_wrong_call
        indev_wrong_after
        hfsgd_twice
        hfsgd_wrong_hash
        hfsgd_wrong_result
        hfsgd_wrong_ask
        hfsgd_wrong_exit
        hfsgd_wrong_proc
        fsrr_wrong_hash
        fsrr_wrong_bytes
        hfsgc_wrong_hash
        hfsgc_wrong_bytes
        qd1632_wrong_hash
        qd1632_wrong_word
        qd1632_wrong_result
        qd1632_twice
        sbvolume_wrong_hash
        sbvolume_wrong_shape
        aeresend_wrong_hash
        aeresend_wrong_word
        aeresend_wrong_result
        synlock_wrong_hash
        synlock_wrong_word
        synlock_wrong_result
        gxclip_wrong_hash
        gxclip_wrong_word
        gxclip_wrong_result
        gxdepth_wrong_hash
        gxdepth_wrong_first
        gxdepth_wrong_last
        gxdepth_wrong_result
        gxdepth_twice
        setsyncs_wrong_hash
        setsyncs_wrong_first
        setsyncs_wrong_last
        setsyncs_wrong_result
        setsyncs_twice
        itemtitle_wrong_hash
        itemtitle_wrong_first
        itemtitle_wrong_last
        itemtitle_short_code
        itemtitle_wrong_result
        sharedrec_wrong_hash
        sharedrec_wrong_reload
        sharedrec_wrong_call
        sharedrec_wrong_block
        sharedrec_wrong_block_last
        sharedrec_wrong_result
        sharedrec_twice
        trapset_wrong_hash
        trapset_wrong_bgt
        trapset_wrong_kind
        trapset_wrong_kind_last
        trapset_wrong_block
        trapset_wrong_block_last
        trapset_wrong_result
        hwcfg_wrong_hash
        hwcfg_wrong_word1
        hwcfg_wrong_word2
        hwcfg_wrong_word3
        hwcfg_wrong_word4
        hwcfg_wrong_call
        hwcfg_wrong_result
        aesign_wrong_hash
        aesign_wrong_word1
        aesign_wrong_word2
        aesign_wrong_result
        spell_wrong_length
        spell_wrong_hash
        spell_wrong_header
        spell_wrong_data_off
        spell_wrong_first
        spell_wrong_error_path
        spell_wrong_site
        spell_wrong_result
        sbinput_wrong_hash
        kct_wrong_hash kct_wrong_recv kct_wrong_send kct_wrong_stub_last kct_wrong_stub_first
        kct_wrong_result kct_twice
        kcp_wrong_hash kcp_wrong_first kcp_wrong_last kcp_wrong_result
        palunlock_wrong_hash palunlock_wrong_word palunlock_wrong_result palunlock_twice
        stclose_wrong_hash stclose_wrong_context stclose_wrong_store stclose_wrong_result
        otname_wrong_size otname_wrong_hash otname_wrong_name otname_wrong_result otname_no_library
        otname_no_configurator otname_configurator_type otname_configurator_twice)
    list(APPEND GP_RSRC_GUARD_CASES qtl_built_twice qtl_wrong_layout qtl_no_import qtl_not_relayable
         qtl_no_rsrc qtl_bad_appledouble qtl_wrong_data qtl_wrong_rsrc qtl_no_file qtl_no_option
         qtl_wrong_placeholder qtl_wrong_placeholder_rsrc
         qtl_install_no_extent qtl_install_no_room)
    foreach(gp_case qtl_build_ok qtl_read_raw_ok qtl_read_appledouble_ok qtl_install_ok qtl_install_neighbour_ok)
        add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                 COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
    endforeach()
    if(GP_QUICKTIME_LIB AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b2_outer_banks.img")
        add_test(NAME unit_goldenpatch_rsrc_qtl_real_ok
                 COMMAND test_goldenpatch_rsrc_guard --child qtl_real_ok)
        add_test(NAME unit_goldenpatch_rsrc_qtl_real_twice
                 COMMAND test_goldenpatch_rsrc_guard --child qtl_real_twice)
        set_tests_properties(unit_goldenpatch_rsrc_qtl_real_twice PROPERTIES WILL_FAIL TRUE)
    endif()
    foreach(gp_case srvq_fbs_code srvq_ns_code srvq_fbs_real srvq_ns_real)
        add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                 COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
    endforeach()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/ghidra/bin/System_Libraries__NotificationServer.pef")
        add_test(NAME unit_goldenpatch_rsrc_srvq_real_twice
                 COMMAND test_goldenpatch_rsrc_guard --child srvq_real_twice)
        set_tests_properties(unit_goldenpatch_rsrc_srvq_real_twice PROPERTIES WILL_FAIL TRUE)
    endif()
    foreach(gp_case r4_serial_rules r4_serial_held_rules r4_scsi_rules r4_scsi_held_rules r4_serial_real
            r4_scsi_real)
        add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                 COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
    endforeach()
    foreach(gp_case r4_serial_wrong_hash r4_scsi_wrong_hash r4_serial_wrong_bytes r4_scsi_wrong_bytes
            r4_serial_held_wrong_bytes r4_scsi_held_wrong_bytes)
        add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                 COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
        set_tests_properties(unit_goldenpatch_rsrc_${gp_case} PROPERTIES WILL_FAIL TRUE)
    endforeach()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/ghidra/bin/Mac_OS_Folder__Hardware_Support__SCSIServer.pef")
        add_test(NAME unit_goldenpatch_rsrc_r4_scsi_real_twice
                 COMMAND test_goldenpatch_rsrc_guard --child r4_scsi_real_twice)
        set_tests_properties(unit_goldenpatch_rsrc_r4_scsi_real_twice PROPERTIES WILL_FAIL TRUE)
    endif()
    foreach(gp_case nreg_code nreg_real)
        add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                 COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
    endforeach()
    foreach(gp_case eppcsrv adbsrv)
        if(gp_case STREQUAL "eppcsrv")
            set(gp_file EPPCServer)
        else()
            set(gp_file ADBServer)
        endif()
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/srvhard_work/r4_ea/${gp_file}.pef")
            add_test(NAME unit_goldenpatch_rsrc_${gp_case}_twice
                     COMMAND test_goldenpatch_rsrc_guard --child ${gp_case}_twice)
            set_tests_properties(unit_goldenpatch_rsrc_${gp_case}_twice PROPERTIES WILL_FAIL TRUE)
        endif()
    endforeach()
    # a second run needs the real file (build/ghidra/bin, not in the repository)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/ghidra/bin/System_Libraries__NameRegistryServer.pef")
        add_test(NAME unit_goldenpatch_rsrc_nreg_real_twice
                 COMMAND test_goldenpatch_rsrc_guard --child nreg_real_twice)
        set_tests_properties(unit_goldenpatch_rsrc_nreg_real_twice PROPERTIES WILL_FAIL TRUE)
    endif()
    foreach(gp_case IN LISTS GP_RSRC_GUARD_CASES)
        add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                 COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
        set_tests_properties(unit_goldenpatch_rsrc_${gp_case} PROPERTIES WILL_FAIL TRUE)
    endforeach()
    # sound_component_volume refusals that need the scratch copies of SoundBundle's forks (not in the
    # repository): registered only where they exist, since a skipped case cannot "fail as expected".
    # a second run needs the real file (build/b12ops/InDev_in.data, not in the repository)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/b12ops/InDev_in.data")
        add_test(NAME unit_goldenpatch_rsrc_indev_real_twice
                 COMMAND test_goldenpatch_rsrc_guard --child indev_real_twice)
        set_tests_properties(unit_goldenpatch_rsrc_indev_real_twice PROPERTIES WILL_FAIL TRUE)
    endif()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/snd/SoundBundle.data")
        foreach(gp_case sbvolume_wrong_word sbvolume_wrong_cfrg sbvolume_wrong_result sbvolume_twice
                sbinput_wrong_shell sbinput_twice)
            add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                     COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
            set_tests_properties(unit_goldenpatch_rsrc_${gp_case} PROPERTIES WILL_FAIL TRUE)
        endforeach()
    endif()
    # The install operations on the B2 source disk (not in the repository): registered only where it exists.
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b2_outer_banks.img")
        foreach(gp_case pageinst_twice pageinst_wrong_pef powerinst_twice powerinst_no_dir powerinst_wrong_pef panelinst_twice panelinst_wrong_pef
                energyinst_twice energyinst_wrong_pef
                plinst_twice plinst_wrong_pef plinst_clash plinst_no_room
                smallinst_twice smallinst_wrong_pef smallinst_no_room
                amalias_no_room amalias_no_panels
                oldpanel_no_ours palunlock_real_twice b20inst_twice b20inst_wrong_pef b20inst_changed b20inst_no_placeholder cstrip_lib_twice cstrip_twice cstrip_lib_wrong_pef cstrip_wrong_pef cstrip_wrong_module cstrip_no_library cstrip_foreign_panel cstrip_no_room aminst_twice aminst_not_placeholder aminst_wrong_pef aminst_no_room aminst_no_panels numinst_twice numinst_wrong_pef numinst_no_placeholder
                        soundinst_unpatched sfoutput_without_soundfpi sbvolume_without_soundfpi
                        shutinst_twice shutinst_wrong_pef shutfnd_no_helper diskrest_no_power diskrest_unknown
                        diskrest_wrong_pef diskrest_no_dir diskrest_part diskrest_no_room
                        sleepinst_twice sleepinst_wrong_pef sleepfnd_no_helper
                        usbinst_twice usbinst_wrong_pef usbinst_no_dir
                        startinst_twice startinst_wrong_pef warninst_twice warninst_wrong_pef navdocs_unpatched
                        navdocs_twice nvreply_twice bsx_no_dir bsx_wrong_pef bsx_wrong_last_pef bsx_other_file bsx_part bsx_no_room bsx_startup pv_no_dir pv_wrong_pef pv_wrong_par_pef pv_missing pv_wrong_old pv_other_file pv_part pv_no_room pv_no_extras sdpanelinst_twice sdpanelinst_wrong_pef sdpanelinst_no_library tcpipinst_twice tcpipinst_wrong_pef runop_unknown themeinst_twice themeinst_wrong_pef themeinst_no_repair copper_twice copper_wrong_input copper_no_room viewerinst_twice viewerinst_wrong_pef viewerinst_damaged viewerinst_pieces viewerinst_full)
            add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                     COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
            set_tests_properties(unit_goldenpatch_rsrc_${gp_case} PROPERTIES WILL_FAIL TRUE)
        endforeach()
        foreach(gp_case pageinst_ok powerinst_ok panelinst_ok energyinst_ok plinst_ok smallinst_ok amalias_ok amalias_again amalias_user_folder oldpanel_ok oldpanel_twice oldpanel_changed palunlock_real_ok shutinst_ok usbinst_ok startinst_ok warninst_ok navdocs_real_ok navdocs_paths nvreply_real_ok sleepinst_ok diskrest_ok diskrest_twice b20inst_ok cstrip_ok cstrip_no_placeholders aminst_ok aminst_no_placeholder bsx_ok bsx_twice pv_ok pv_upgrade pv_twice sdpanelinst_ok tcpipinst_ok themeinst_ok copper_real_ok viewerinst_ok viewerinst_no_desktop viewerinst_user_no_desktop viewerinst_user_damaged viewerinst_user_pieces viewerinst_user_full numinst_ok)
            add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                     COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
        endforeach()
    endif()
    # qdtext_twice needs a scratch copy of QuickdrawText's data fork (not in the repository).
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/b12ops/QuickdrawText_pm7500.data")
        add_test(NAME unit_goldenpatch_rsrc_qdtext_twice
                 COMMAND test_goldenpatch_rsrc_guard --child qdtext_twice)
        set_tests_properties(unit_goldenpatch_rsrc_qdtext_twice PROPERTIES WILL_FAIL TRUE)
    endif()
    # The Finder shut-down refusals need scratch copies of the Finder's data fork (not in the repository).
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/b12ops/Finder_f58_in.data" AND
       EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/b12ops/Finder_f58_out.data")
        foreach(gp_case shutfnd_wrong_hash shutfnd_wrong_call shutfnd_wrong_result shutfnd_twice)
            add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                     COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
            set_tests_properties(unit_goldenpatch_rsrc_${gp_case} PROPERTIES WILL_FAIL TRUE)
        endforeach()
    endif()
    # The Finder Resolve refusals (F-70) need scratch copies of the Finder's data fork before and after.
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/x1r/Finder_sleep_out.data" AND
       EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/x1r/Finder_resolve.data")
        foreach(gp_case fres_wrong_hash fres_wrong_word fres_wrong_callee fres_wrong_result fres_twice
                         apmenu_wrong_hash apmenu_wrong_context apmenu_wrong_site
                         fsub_wrong_hash fsub_wrong_word fsub_wrong_callee fsub_wrong_result fsub_twice)
            add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                     COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
            set_tests_properties(unit_goldenpatch_rsrc_${gp_case} PROPERTIES WILL_FAIL TRUE)
        endforeach()
    endif()
    # finder_dead_port_restore (F-83): the caves are run asset-free; the rest needs the Finder's data fork after
    # finder_recent_items.
    add_test(NAME unit_goldenpatch_rsrc_deadport_caves COMMAND test_goldenpatch_rsrc_guard --child deadport_caves)
    add_test(NAME unit_goldenpatch_rsrc_deadport_edges COMMAND test_goldenpatch_rsrc_guard --child deadport_edges)
    add_test(NAME unit_goldenpatch_rsrc_deadport_real_ok COMMAND test_goldenpatch_rsrc_guard --child deadport_real_ok)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/x1r/Finder_recent_out.data")
        foreach(gp_case deadport_wrong_hash deadport_wrong_word deadport_wrong_context deadport_wrong_result
                         deadport_twice)
            add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                     COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
            set_tests_properties(unit_goldenpatch_rsrc_${gp_case} PROPERTIES WILL_FAIL TRUE)
        endforeach()
    endif()
    # finder_recent_items needs a scratch copy of the Finder's data fork after the folder alias submenu op.
    foreach(gp_case recent_caves_documents recent_caves_menu)
        add_test(NAME unit_goldenpatch_rsrc_${gp_case} COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
    endforeach()
    add_test(NAME unit_goldenpatch_rsrc_recent_real_ok COMMAND test_goldenpatch_rsrc_guard --child recent_real_ok)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/x1r/Finder_fsub_out.data")
        foreach(gp_case recent_wrong_hash recent_wrong_word recent_wrong_context recent_wrong_result recent_twice)
            add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                     COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
            set_tests_properties(unit_goldenpatch_rsrc_${gp_case} PROPERTIES WILL_FAIL TRUE)
        endforeach()
    endif()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/b12ops/Finder_f58_out.data" AND
       EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/b12ops/Finder_sleep_out.data")
        foreach(gp_case sleepfnd_wrong_hash sleepfnd_wrong_word sleepfnd_wrong_result sleepfnd_twice)
            add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                     COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
            set_tests_properties(unit_goldenpatch_rsrc_${gp_case} PROPERTIES WILL_FAIL TRUE)
        endforeach()
    endif()
    foreach(gp_case treelinks_twice treelinks_wrong_hash treelinks_wrong_result treelinks_wrong_first treelinks_wrong_last rsrcren_twice rsrcren_wrong_hash rsrcren_wrong_result rsrcren_wrong_size rsrcren_wrong_dispose rsrcren_wrong_init rsrcren_wrong_setinfo rsrcren_wrong_move rsrcren_wrong_err rsrcren_wrong_first rsrcren_wrong_last rsrcmap_twice rsrcmap_wrong_hash rsrcmap_wrong_result rsrcmap_wrong_changed rsrcmap_wrong_attrs rsrcmap_wrong_info rsrcmap_wrong_add rsrcmap_wrong_remove rsrcmap_wrong_setattr rsrcmap_wrong_updated rsrcmap_wrong_newfile rsrcmap_wrong_close rsrcmap_wrong_term growfork_no_room growfork_no_extent growfork_bad_layout)
        add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                 COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
        set_tests_properties(unit_goldenpatch_rsrc_${gp_case} PROPERTIES WILL_FAIL TRUE)
    endforeach()
    add_test(NAME unit_goldenpatch_rsrc_onefinder_wrong_hash
             COMMAND test_goldenpatch_rsrc_guard --child onefinder_wrong_hash)
    set_tests_properties(unit_goldenpatch_rsrc_onefinder_wrong_hash PROPERTIES WILL_FAIL TRUE)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/build/b12ops/SystemProcess.data")
        foreach(gp_case onefinder_wrong_word onefinder_twice)
            add_test(NAME unit_goldenpatch_rsrc_${gp_case}
                     COMMAND test_goldenpatch_rsrc_guard --child ${gp_case})
            set_tests_properties(unit_goldenpatch_rsrc_${gp_case} PROPERTIES WILL_FAIL TRUE)
        endforeach()
    endif()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img")
        add_test(NAME unit_goldenpatch_rsrc_diskrest_golden_ok
                 COMMAND test_goldenpatch_rsrc_guard --child diskrest_golden_ok)
    endif()
    add_test(NAME unit_goldenpatch_rsrc_onefinder_real_ok
             COMMAND test_goldenpatch_rsrc_guard --child onefinder_real_ok)
    add_test(NAME unit_goldenpatch_rsrc_positive_rename_ok
             COMMAND test_goldenpatch_rsrc_guard --child positive_rename_ok)
    add_test(NAME unit_goldenpatch_rsrc_pad_ok COMMAND test_goldenpatch_rsrc_guard --child pad_ok)
    # kernelcore_msg_timer_cancel: the real-file cases need KernelCore as kernelcore_evnt_max leaves it
    # (not in the repository): -DCOPLAND_TEST_KERNELCORE_EVNT=PATH, or the same environment variable at
    # configure time. Without it kct_real_ok reports Skipped and kct_real_twice is not registered.
    if(NOT COPLAND_TEST_KERNELCORE_EVNT AND DEFINED ENV{COPLAND_TEST_KERNELCORE_EVNT})
        set(COPLAND_TEST_KERNELCORE_EVNT "$ENV{COPLAND_TEST_KERNELCORE_EVNT}")
    endif()
    add_test(NAME unit_goldenpatch_rsrc_kct_patch_ok COMMAND test_goldenpatch_rsrc_guard --child kct_patch_ok)
    add_test(NAME unit_goldenpatch_rsrc_kct_branch_words COMMAND test_goldenpatch_rsrc_guard --child kct_branch_words)
    foreach(gp_ok kcp_patch_ok kcp_behaviour kcp_detects)
        add_test(NAME unit_goldenpatch_rsrc_${gp_ok} COMMAND test_goldenpatch_rsrc_guard --child ${gp_ok})
    endforeach()
    add_test(NAME unit_goldenpatch_rsrc_kcp_real_ok COMMAND test_goldenpatch_rsrc_guard --child kcp_real_ok)
    add_test(NAME unit_goldenpatch_rsrc_kct_real_ok COMMAND test_goldenpatch_rsrc_guard --child kct_real_ok)
    if(COPLAND_TEST_KERNELCORE_EVNT AND EXISTS "${COPLAND_TEST_KERNELCORE_EVNT}")
        set_tests_properties(unit_goldenpatch_rsrc_kct_real_ok PROPERTIES
                             ENVIRONMENT "COPLAND_TEST_KERNELCORE_EVNT=${COPLAND_TEST_KERNELCORE_EVNT}")
        set_tests_properties(unit_goldenpatch_rsrc_kcp_real_ok PROPERTIES
                             ENVIRONMENT "COPLAND_TEST_KERNELCORE_EVNT=${COPLAND_TEST_KERNELCORE_EVNT}")
        add_test(NAME unit_goldenpatch_rsrc_kct_real_twice COMMAND test_goldenpatch_rsrc_guard --child kct_real_twice)
        set_tests_properties(unit_goldenpatch_rsrc_kct_real_twice PROPERTIES WILL_FAIL TRUE
                             ENVIRONMENT "COPLAND_TEST_KERNELCORE_EVNT=${COPLAND_TEST_KERNELCORE_EVNT}")
    endif()
    add_test(NAME unit_goldenpatch_rsrc_chooser_patch_ok
             COMMAND test_goldenpatch_rsrc_guard --child chooser_patch_ok)
    add_test(NAME unit_goldenpatch_rsrc_aedm_patch_ok
             COMMAND test_goldenpatch_rsrc_guard --child aedm_patch_ok)
foreach(gp_ok fres_real_ok fsub_real_ok tharrow_patch_ok tharrow_exact_length tharrow_real_ok tharrow_v1_unregistered treelinks_patch_ok treelinks_tree lastclick_twice lastclick_patch_ok lastclick_glue lastclick_real_ok structres_patch_ok structres_real_ok rsrcren_patch_ok rsrcren_rules rsrcren_real_ok rsrcmap_patch_ok rsrcmap_rules rsrcmap_real_ok growfork_ok celllen_twice celllen_patch_ok celllen_real_ok finder_about_patch_ok coremenu_patch_ok menusdiv_patch_ok soundbundle_patch_ok menusshow_patch_ok mempurge_patch_ok mempurge_real_ok getdiraccess_patch_ok getdiraccess_real_ok ctb_image_ok ctb_pef_ok interfacelib_patch_ok draglib_patch_ok sysmenu_ok sysname_ok sysname_exact_end eofgrow_patch_ok eofgrow_real_ok exactlen_patch_ok exactlen_real_ok aenull_patch_ok aenull_real_ok mapbody_rules_ok mapbody_equiv_ok mapbody_patch_ok mapbody_real_ok fontdir_patch_ok fontdir_real_ok trapset_patch_ok trapset_real_ok sharedrec_patch_ok sharedrec_real_ok hwcfg_patch_ok hwcfg_real_ok aesign_patch_ok aesign_real_ok spell_patch_ok spell_real_ok ctxtype_patch_ok floatcls_patch_ok rejoin_patch_ok aeown_patch_ok ctxtype_real_ok floatcls_real_ok rejoin_real_ok aeown_real_ok privateif_patch_ok privateif_real_ok rdl_patch_ok rdl_real_ok f46_start_patch_ok f46_start_real_ok setsyncs_patch_ok setsyncs_real_ok itemtitle_patch_ok itemtitle_real_ok aeresend_patch_ok aeresend_real_ok synlock_patch_ok synlock_real_ok gxclip_patch_ok gxclip_cave gxclip_real_ok gxdepth_patch_ok gxdepth_real_ok nvdirect_patch_ok nvdirect_real_ok sfoutput_patch_ok sfoutput_real_ok sbvolume_real_ok asyncrec_patch_ok asyncrec_real_ok dispprefs_patch_ok dispprefs_real_ok qdtext_real_ok themebw_patch_ok themebw_zero_tail themebw_real_ok trial_patch_ok trial_counts trial_real_ok framerings_patch_ok framerings_real_ok cliprow_patch_ok cliprow_real_ok qd1632_patch_ok qd1632_real_ok shutfnd_real_ok sleepfnd_real_ok gcbat_patch_ok gcbat_real_ok alcnt_twice alcnt_patch_ok alcnt_real_ok complist_twice complist_patch_ok complist_real_ok sndshared_twice sndshared_patch_ok sndshared_routine sndshared_callback sndshared_real_ok sndrate_twice sndrate_patch_ok sndrate_route sndrate_real_ok hfsum_patch_ok hfsum_rules hfsum_real_ok aedml_patch_ok aedml_real_ok hfsgd_patch_ok hfsgd_marked_ok hfsgd_rules hfsgd_marked_rules hfsgd_real_ok indev_code indev_real_ok fsrr_real_ok hfsgc_stream hfsgc_mapped hfsgc_marked indev_return_real sbinput_real_ok fsub_open_flow apmenu_ok palunlock_patch_ok palunlock_branch_words compmoved_patch_ok compmoved_real_ok compinst_twice compinst_patch_ok stclose_patch_ok stclose_window_ok stclose_real_ok eppcsrv_rules adbsrv_rules eppcsrv_real_ok adbsrv_real_ok eppcsrv_strings eppcsrv_notify eppcsrv_sel1 adbsrv_group sfchk_patch_ok sfchk_rules sfchk_real_ok nvrq_patch_ok nvrq_accept nvrq_read_copy nvrq_queued nvrq_copy nvrq_nomem nvrq_real_ok dmq_patch_ok dmq_accept dmq_admin dmq_unit dmq_entry dmq_reply dmq_real_ok psrv_patch_ok psrv_rules psrv_real_ok fsd_patch_ok fsd_real_ok indevchk_patch_ok indevchk_rules indevchk_real_ok fmcchk_patch_ok fmcchk_rules fmcchk_real_ok hfsbnd_patch_ok hfsbnd_rules hfsbnd_real_ok about_ok about_ok_grow about_ok_table about_ok_table_three about_ok_three about_ok_eight ethpci_twice ethpci_patch_ok ethpci_real_ok otname_patch_ok otname_volume_ok)
        add_test(NAME unit_goldenpatch_rsrc_${gp_ok}
                 COMMAND test_goldenpatch_rsrc_guard --child ${gp_ok})
    endforeach()

    # A case whose local files are not there ends with 77: CTest reports it as Skipped, not as passed.
    get_property(gp_tests DIRECTORY PROPERTY TESTS)
    list(FILTER gp_tests INCLUDE REGEX "^unit_goldenpatch_rsrc_")
    set_tests_properties(${gp_tests} PROPERTIES SKIP_RETURN_CODE 77)

    # Moved-file CTest (Claude ruling 2026-12-14 17:05, moved-file requirement): relocate every
    # ported stage-4b+ target to fresh allocation blocks (copy, delete original, rename), run the
    # ported op chain, and compare each target's file-level content against the untouched run. A port
    # that replayed a delta or resolved targets by offset could never pass this; a catalog-driven port
    # does. Compiles stage4b.c/b2s_apply.c/golden_b2s.c/golden_prepatches.c directly (they only
    # depend on coplandhost) with the GOLDENPATCH_MOVED_TEST hook enabled. Needs the B2 source
    # asset (assets/ is .gitignore'd), so it is registered only when the asset exists at
    # configure time; the test itself is portable C99 (fixed-name staging, remove() cleanup —
    # no getpid/unlink since the portability batch, Claude 2026-12-15 08:50 item 3). The gossamer
    # pass applies the twelve winref prepatches pre-expansion (Claude 2026-12-14 gossamer-coverage
    # ruling), so the generated prepatch table golden_prepatches.c is compiled in here too. The
    # 256 MiB geometry temps are staged in a build-tree dir passed as argv[2] (on disk, never /tmp
    # — Claude ruling 2026-12-14 22:05), matching the hfs_expand/hfsinject_fixture staging-dir
    # convention.
    if(GP_QUICKTIME_LIB AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b2_outer_banks.img)
        add_executable(test_goldenpatch_moved_file
                     tests/unit/test_goldenpatch_moved_file.c
                     tools/host/goldenpatch/stage4b.c
                     tools/host/goldenpatch/euro_fonts.c
                     tools/host/goldenpatch/b2s_apply.c
                     tools/host/goldenpatch/golden_b2s.c
                     tools/host/goldenpatch/golden_prepatches.c
                     tools/host/goldenpatch/hfs_hcopy.c)
        # block_storage_server and the post-write file adds (ops 48-50) read the canonical PEFs and
        # one more tracked build input from the source tree.
        target_compile_definitions(test_goldenpatch_moved_file PRIVATE GOLDENPATCH_MOVED_TEST
            GOLDENPATCH_SOURCE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}"
            GOLDENPATCH_TEST_BSS_PEF="${CMAKE_CURRENT_SOURCE_DIR}/config/pef/canonical/BlockStorageServer.pef"
            GOLDENPATCH_TEST_VECTORS_PEF="${CMAKE_CURRENT_SOURCE_DIR}/config/pef/canonical/68kExceptionVectors.pef"
            GOLDENPATCH_TEST_GESTALT_PEF="${CMAKE_CURRENT_SOURCE_DIR}/config/pef/canonical/GestaltHardware.pef"
            GOLDENPATCH_TEST_SYSTEM_DIR="${CMAKE_CURRENT_SOURCE_DIR}/config/pef/canonical"
            GOLDENPATCH_TEST_QUICKTIME_LIB="${GP_QUICKTIME_LIB}")
        target_link_libraries(test_goldenpatch_moved_file PRIVATE coplandhost)
        target_include_directories(test_goldenpatch_moved_file PRIVATE "${RDL_GEN_DIR}")
        add_test(NAME unit_goldenpatch_moved_file
                 COMMAND test_goldenpatch_moved_file
                         ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b2_outer_banks.img
                         ${CMAKE_CURRENT_BINARY_DIR}/goldenpatch_moved_file)
    endif()

    # Non-ASCII --finder-menu-title refusal (Claude ruling 2026-12-14, moved-file gap list:
    # "must exit non-zero with your message. Add it as a CTest case (WILL_FAIL or an expect-fail
    # wrapper)"): expect-fail wrapper, because plain WILL_FAIL cannot tell the clean ch_die
    # (exit 1, buf.h) from a crash or an unrelated argument error — the wrapper requires the
    # non-zero exit AND the frozen "--finder-menu-title must be" refusal text. The title
    # "Pièdmont" is built inside the wrapper from octal printf escapes so the check is
    # locale-independent. goldenpatch refuses in golden-path validation before any image is
    # opened, so the B2 source asset is only a placeholder for the required --src; registered
    # only when it exists, and Linux-only because the expect-fail wrapper is a POSIX sh script
    # (no sh in the MSVC lane); a C spawn-wrapper port is a follow-up item.
    if(NOT WIN32 AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b2_outer_banks.img)
        add_test(NAME unit_goldenpatch_finder_title_reject
                 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/goldenpatch_finder_title_reject.sh
                         $<TARGET_FILE:goldenpatch>
                         ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b2_outer_banks.img)
    endif()

    # Emulator slot wrapper (tools/scripts/emu_slot.sh, parallel emulators 2026-12-21): slots, display
    # names, the memory gate and the systemd-run refusal, tested with a fake systemd-run and a fake
    # meminfo (no emulator); the real MemoryMax scope part skips itself, loudly, where systemd-run
    # --user --scope is unusable. POSIX sh, so Linux only; scratch files go to the source tree's build/.
    if(NOT WIN32)
        add_test(NAME unit_emu_slot COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_emu_slot.sh)
    endif()

    # Discord screenshot list (owner's rule 2026-12-22): tools/scripts/discord_post_screenshots.sh against a
    # throwaway git repository with made-up PNG files; no network (dry run, and a fake curl for the live
    # path). POSIX sh, so not on Windows; skips (exit 77) without git or jq.
    if(NOT WIN32)
        add_test(NAME unit_discord_picks COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_discord_picks.sh)
        set_tests_properties(unit_discord_picks PROPERTIES SKIP_RETURN_CODE 77)
    endif()

    # Disk image file sets (tools/scripts/hfs_sets.sh, ADR-0009 group F) on synthetic volumes; the
    # results are checked with hfscheck. POSIX sh and hfsutils: not on Windows, skips (77) without them.
    if(NOT WIN32)
        add_test(NAME unit_hfs_sets
                 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_hfs_sets.sh $<TARGET_FILE:hfscheck>)
        set_tests_properties(unit_hfs_sets PROPERTIES SKIP_RETURN_CODE 77)
        add_test(NAME unit_tool_guards
                 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_tool_guards.sh ${CMAKE_CURRENT_SOURCE_DIR})
    endif()

    # .partial-survival CTest (Claude 2026-12-15 08:50 item 4): goldenpatch stages its geometry
    # copy as <dst>.partial next to the output image and must remove it on every exit path. Two
    # cases since every op is ported (2026-12-15): (1) success on the real B2 asset (pm mode):
    # exit 0, 50 OP lines, output written, no .partial, FINAL = the pinned pm7500 golden hash (the
    # end-to-end Python equivalence check); (2) die after staging: a build-tree copy of the asset
    # with one ProcessServer byte flipped must die at that op's hash guard and leave neither
    # golden.img nor golden.img.partial, with at least one OP line (no vacuous pass). Needs the B2
    # source asset (assets/ is .gitignore'd), so it is registered only when the asset exists.
    # Portable C99 (_popen on Windows), and goldenpatch builds on Windows too.
    if(GP_QUICKTIME_LIB AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b2_outer_banks.img)
        add_executable(test_goldenpatch_partial_cleanup
                     tests/unit/test_goldenpatch_partial_cleanup.c)
        target_link_libraries(test_goldenpatch_partial_cleanup PRIVATE coplandhost)
        add_test(NAME unit_goldenpatch_partial_cleanup
                 COMMAND test_goldenpatch_partial_cleanup
                         $<TARGET_FILE:goldenpatch>
                         ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b2_outer_banks.img
                         ${CMAKE_CURRENT_BINARY_DIR}/goldenpatch_partial_cleanup
                         ${CMAKE_CURRENT_SOURCE_DIR}/config/pef/canonical
                         "${GP_QUICKTIME_LIB}")
    endif()

    # F-77: the committed PowerPC words are the ones of the committed sources (no cross compiler needed).
    add_test(NAME unit_goldenpatch_generated_header
             COMMAND ${CMAKE_COMMAND} -DDIR=${CMAKE_CURRENT_SOURCE_DIR}/tools/host/goldenpatch
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/check_generated_header.cmake)

    # F-76: HFSFileSystem's exchange code, interpreted, before and after hfsfs_exchange_drops_cache.
    # The input is the b2 image: the golden carries the repairs since batch 19.
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b2_outer_banks.img)
        add_executable(test_goldenpatch_hfs_exchange
                       tests/unit/test_goldenpatch_hfs_exchange.c
                       tools/host/goldenpatch/stage4b.c
                       tools/host/goldenpatch/euro_fonts.c
                       tools/host/goldenpatch/hfs_hcopy.c)
        target_compile_definitions(test_goldenpatch_hfs_exchange PRIVATE GOLDENPATCH_RSRC_TEST
            GOLDENPATCH_SOURCE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(test_goldenpatch_hfs_exchange PRIVATE coplandhost)
        target_include_directories(test_goldenpatch_hfs_exchange PRIVATE "${RDL_GEN_DIR}")
        add_test(NAME unit_goldenpatch_hfs_exchange
                 COMMAND test_goldenpatch_hfs_exchange
                         ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b2_outer_banks.img)
    endif()

    # The launch probe's program paths exist, with the expected types, on each golden image.
    add_executable(test_launch_probe_paths tests/unit/test_launch_probe_paths.c)
    target_link_libraries(test_launch_probe_paths PRIVATE coplandhost)
    foreach(probe_machine pm7500 gossamer pm7100)
        set(probe_image ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_${probe_machine}.img)
        # always registered: without its image the test reports Skipped (77)
        add_test(NAME unit_launch_probe_paths_${probe_machine}
                 COMMAND test_launch_probe_paths ${CMAKE_CURRENT_SOURCE_DIR}/tests/launch_probe/launch_probe.c
                         ${probe_image})
        set_tests_properties(unit_launch_probe_paths_${probe_machine} PROPERTIES SKIP_RETURN_CODE 77)
        if(NOT EXISTS ${probe_image})
            list(APPEND COPLAND_GOLDEN_SKIPPED unit_launch_probe_paths_${probe_machine})
        endif()
    endforeach()
    if(COPLAND_GOLDEN_SKIPPED)
        list(JOIN COPLAND_GOLDEN_SKIPPED ", " _copland_golden_skipped)
        message(STATUS "Tests that will report Skipped (their golden images are missing): ${_copland_golden_skipped}")
    endif()

    # Say which tests the checks above left out, so a smaller test count on a checkout without the
    # local images is not a silent surprise (code review RV-10; Claude, 2026-12-19). Keep this list in
    # step with the asset-gated blocks above.
    set(COPLAND_ASSET_GATED_SKIPPED "")
    if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img)
        list(APPEND COPLAND_ASSET_GATED_SKIPPED unit_enduserpatch unit_sha256_golden_match)
    endif()
    if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b2_outer_banks.img)
        list(APPEND COPLAND_ASSET_GATED_SKIPPED unit_goldenpatch_moved_file unit_goldenpatch_partial_cleanup
             unit_goldenpatch_hfs_exchange)
        if(NOT WIN32)
            list(APPEND COPLAND_ASSET_GATED_SKIPPED unit_goldenpatch_finder_title_reject)
        endif()
    endif()
    # The two golden-image tests also need D11E4's QuickTimeLib (above): name them when it is what is missing.
    if(NOT GP_QUICKTIME_LIB AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b2_outer_banks.img)
        message(STATUS "Tests not registered (D11E4's QuickTimeLib was not found; set -DCOPLAND_QUICKTIME_LIBRARY=PATH): "
                       "unit_goldenpatch_moved_file, unit_goldenpatch_partial_cleanup")
    endif()
    list(APPEND COPLAND_ASSET_GATED_SKIPPED ${COPLAND_HFSCHECK_SKIPPED})
    if(COPLAND_ASSET_GATED_SKIPPED)
        list(JOIN COPLAND_ASSET_GATED_SKIPPED ", " _copland_skipped)
        message(STATUS "Tests not registered (their local images in assets/disk-images/ are missing): ${_copland_skipped}")
    elseif(GP_QUICKTIME_LIB AND NOT COPLAND_GOLDEN_SKIPPED)
        message(STATUS "All asset-gated tests registered (local images present)")
    endif()

    # Per-site patch-table size guard (Claude ruling 2026-12-14, moved-file gap list): "fail the
    # build if any site's old or new bytes exceed ~4 KB; report the largest site." Walks the two
    # generated tables (ch_golden_b2s_ops[] unique-byte before/after specs and ch_golden_prepatches[]
    # winref expected/replacement specs), compiled in here, and checks every site's old/new byte
    # counts against a 4 KiB ceiling; a violation fails `make check`. Prints the largest site. No
    # asset needed; portable C99 (the tables and libcoplandhost are), so it builds on Windows too
    # (portability batch, Claude 2026-12-15 08:50 item 3).
    add_executable(test_goldenpatch_table_size
                 tests/unit/test_goldenpatch_table_size.c
                 tools/host/goldenpatch/golden_b2s.c
                 tools/host/goldenpatch/golden_prepatches.c)
    target_link_libraries(test_goldenpatch_table_size PRIVATE coplandhost)
    add_test(NAME unit_goldenpatch_table_size COMMAND test_goldenpatch_table_size)

    # TLLNub wire protocol, responder policy and notification decoders (port of
    # copland_stress_env, ADR-0009 Phase 3, B4 step 3 interim play mode): checksum vectors,
    # split-feed parsing, malformed-frame resync, buffer overflow, responder replies,
    # PrintfMsg/TaskHalted decoders — vectors generated from the frozen harness (ruling (c)).
    add_executable(test_tllnub tests/unit/test_tllnub.c)
    target_link_libraries(test_tllnub PRIVATE coplandhost)
    add_test(NAME unit_tllnub COMMAND test_tllnub)

    # awacs_plugin: volume and mute arithmetic of the AWACS / Screamer sound plug-in (header only).
    add_executable(test_awacs_codec tests/unit/test_awacs_codec.c)
    add_test(NAME unit_awacs_codec COMMAND test_awacs_codec)

    # Sound input: the plug-in's recording logic against a model of the input DMA, and the Sound Input
    # Manager core against a made-up system.
    add_executable(test_awacs_record tests/unit/test_awacs_record.c)
    target_include_directories(test_awacs_record PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    add_test(NAME unit_awacs_record COMMAND test_awacs_record)

    # amic_input: the Power Mac 7100's sound input against a model of the AMIC registers (header only).
    add_executable(test_amic_input tests/unit/test_amic_input.c)
    target_include_directories(test_amic_input PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    add_test(NAME unit_amic_input COMMAND test_amic_input)

    # pdm_input_patch: the weak call D11E4's 7100 sound plug-in gets; reads it from a D11E4 disk, else skipped.
    add_executable(test_pdm_input_patch tests/unit/test_pdm_input_patch.c tools/host/goldenpatch/pdm_input_patch.c)
    target_include_directories(test_pdm_input_patch PRIVATE tools/host/goldenpatch)
    target_link_libraries(test_pdm_input_patch PRIVATE coplandhost)
    add_test(NAME unit_pdm_input_patch
             COMMAND test_pdm_input_patch ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b2_outer_banks.img)
    set_tests_properties(unit_pdm_input_patch PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_sound_input_core tests/unit/test_sound_input_core.c
        source/copland/system/sound_input_core.c)
    target_include_directories(test_sound_input_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    add_test(NAME unit_sound_input_core COMMAND test_sound_input_core)
    # The library with its way to the plug-in (the source includes sound_input_copland.c).
    add_executable(test_sound_input_copland tests/unit/test_sound_input_copland.c
        source/copland/system/sound_input_core.c)
    target_include_directories(test_sound_input_copland PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    add_test(NAME unit_sound_input_copland COMMAND test_sound_input_copland)
    # The window of SndRecord and SndRecordToFile (sound_recorder.c, sound_recorder_mac.c).
    add_executable(test_sound_recorder tests/unit/test_sound_recorder.c
        source/copland/system/sound_recorder.c source/copland/system/sound_ima.c source/copland/system/sound_input_core.c)
    target_include_directories(test_sound_recorder PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    add_test(NAME unit_sound_recorder COMMAND test_sound_recorder)
    add_executable(test_sound_recorder_mac tests/unit/test_sound_recorder_mac.c
        source/copland/system/sound_recorder.c source/copland/system/sound_ima.c source/copland/system/sound_input_core.c)
    target_include_directories(test_sound_recorder_mac PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    add_test(NAME unit_sound_recorder_mac COMMAND test_sound_recorder_mac)
    add_executable(test_sound_ima tests/unit/test_sound_ima.c source/copland/system/sound_ima.c)
    target_include_directories(test_sound_ima PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/copland)
    add_test(NAME unit_sound_ima COMMAND test_sound_ima)
    # The required Apple events of our window programs (required_events.h). Asset-free.
    add_executable(test_required_events_host tests/unit/test_required_events_host.c)
    add_test(NAME unit_required_events_host COMMAND test_required_events_host)
    # The patchers' check that an installed program which takes high-level events answers them, on our own
    # committed program files; then mkcfmapp --require-quit-answer, as the Power Patcher calls it. Asset-free.
    add_executable(test_quit_guard tests/unit/test_quit_guard.c)
    target_link_libraries(test_quit_guard PRIVATE coplandhost)
    add_test(NAME unit_quit_guard COMMAND test_quit_guard ${CMAKE_CURRENT_SOURCE_DIR}/config/pef/canonical)
    add_test(NAME unit_mkcfmapp_quit_guard_accepts
             COMMAND mkcfmapp ${CMAKE_CURRENT_SOURCE_DIR}/config/pef/canonical/PowerDebugger.pef
                     --name "Power Debugger" --require-quit-answer
                     --out ${CMAKE_CURRENT_BINARY_DIR}/quit_guard_test/PowerDebugger.bin)
    add_test(NAME unit_mkcfmapp_quit_guard_refuses
             COMMAND mkcfmapp ${CMAKE_CURRENT_SOURCE_DIR}/config/pef/canonical/SleepHelper.pef
                     --name "Sleep Helper" --require-quit-answer
                     --out ${CMAKE_CURRENT_BINARY_DIR}/quit_guard_test/SleepHelper.bin)
    set_tests_properties(unit_mkcfmapp_quit_guard_refuses PROPERTIES
                         PASS_REGULAR_EXPRESSION "does not answer them")
    add_executable(test_power_debugger_host tests/unit/test_power_debugger_host.c)
    target_include_directories(test_power_debugger_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/source/copland/system)
    add_test(NAME unit_power_debugger_host COMMAND test_power_debugger_host)
    # ch_hcopy_grow_data_fork (goldenpatch: a data fork that outgrows its allocation) on a made-up volume.
    add_executable(test_hfs_grow_fork tests/unit/test_hfs_grow_fork.c tools/host/goldenpatch/hfs_hcopy.c)
    target_link_libraries(test_hfs_grow_fork PRIVATE coplandhost)
    foreach(gf_case one_extent from_two_extents from_three_extents block_boundary boundary_plus_one
            split_in_two split_in_three delete delete_deep delete_join)
        add_test(NAME unit_hfs_grow_fork_${gf_case} COMMAND test_hfs_grow_fork ${gf_case})
    endforeach()
    foreach(gf_die "full:the volume has no room" "fourth_extent:needs an extents-overflow record"
            "record_too_long:is not held by three extents"
            "delete_empties_leaf:would empty node")
        string(REPLACE ":" ";" gf_die "${gf_die}")
        list(GET gf_die 0 gf_case)
        list(GET gf_die 1 gf_text)
        add_test(NAME unit_hfs_grow_fork_${gf_case} COMMAND test_hfs_grow_fork ${gf_case})
        set_tests_properties(unit_hfs_grow_fork_${gf_case} PROPERTIES PASS_REGULAR_EXPRESSION "${gf_text}")
    endforeach()

    # pm7100disk (the Power Macintosh 7100 disk image): partition map, resource insertion, NVRAM block, early
    # pool layout, boot block and extents lookup on made-up data, good and damaged. Asset-free (Rule 17).
    add_executable(test_pm7100disk tests/unit/test_pm7100disk.c tools/host/pm7100disk/pm7100.c)
    target_link_libraries(test_pm7100disk PRIVATE coplandhost)
    add_test(NAME unit_pm7100disk COMMAND test_pm7100disk)

    # SoundFPI: the messages and kept settings of the sound family interface, against stand-ins.
    add_executable(test_sound_family_interface tests/unit/test_sound_family_interface.c
                   source/copland/system/sound_family_interface.c)
    target_include_directories(test_sound_family_interface PRIVATE include/copland)
    add_test(NAME unit_sound_family_interface COMMAND test_sound_family_interface)

    # cstd (ADR-0009 Phase 4, slices 3 and 4, 2026-12-23): the machine table and DingusPPC argv shared
    # with copland_play, and the CST report writers. Asset-free.
    add_executable(test_emumachine tests/unit/test_emumachine.c)
    target_link_libraries(test_emumachine PRIVATE coplandhost)
    add_test(NAME unit_emumachine COMMAND test_emumachine)
    add_executable(test_cstreport tests/unit/test_cstreport.c)
    target_link_libraries(test_cstreport PRIVATE coplandhost)
    add_test(NAME unit_cstreport COMMAND test_cstreport)

    add_executable(test_screen tests/unit/test_screen.c)
    target_link_libraries(test_screen PRIVATE coplandhost)
    add_test(NAME unit_screen COMMAND test_screen)

    # OF prompt-wait contract (2026-12-13 review of b9a4989): socketpair stubs
    # for the drain/prompt logic now in libcoplandhost — pattern after a delay,
    # pattern never sent, stop flag, peer EOF. No emulator needed.
    # Linux only: it links ofconsole (POSIX sockets), which the MSVC lane skips.
    if(NOT WIN32)
        add_executable(test_ofconsole_prompt tests/unit/test_ofconsole_prompt.c)
        target_link_libraries(test_ofconsole_prompt PRIVATE coplandhost)
        add_test(NAME unit_ofconsole_prompt COMMAND test_ofconsole_prompt)
        # shotarchive (ADR-0009 Phase 4, 2026-12-19): POSIX like ofconsole; test_screenshot_archive.py's cases.
        add_executable(test_shotarchive tests/unit/test_shotarchive.c)
        target_link_libraries(test_shotarchive PRIVATE coplandhost)
        add_test(NAME unit_shotarchive COMMAND test_shotarchive)
        # The two checks emuboot makes before it starts a run: the exact Xvfb match and the frame variable.
        add_executable(test_emuboot_seams tests/unit/test_emuboot_seams.c)
        target_link_libraries(test_emuboot_seams PRIVATE coplandhost)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux") # it reads /proc
            add_test(NAME unit_emuboot_seams COMMAND test_emuboot_seams ${CMAKE_CURRENT_BINARY_DIR}/emuboot_seams)
            # the session code against stand-ins for the emulator and Xvfb (also /proc)
            add_executable(test_session_code tests/unit/test_session_code.c)
            target_link_libraries(test_session_code PRIVATE coplandhost)
            add_test(NAME unit_session_code COMMAND test_session_code ${CMAKE_CURRENT_BINARY_DIR}/session_code)
            set_tests_properties(unit_session_code PROPERTIES TIMEOUT 120)
        endif()
        # cstd's files (run directory, disk retention) and whole runs of cstd against a fake emulator.
        add_executable(test_cstfiles tests/unit/test_cstfiles.c)
        target_link_libraries(test_cstfiles PRIVATE coplandhost)
        add_test(NAME unit_cstfiles COMMAND test_cstfiles ${CMAKE_CURRENT_BINARY_DIR}/cstfiles)
        add_executable(fake_dingus tests/unit/fake_dingus.c)
        target_link_libraries(fake_dingus PRIVATE coplandhost)
        find_program(COPLAND_HFORMAT hformat)
        # the CST-15 screen check against a window that draws the alert (its own Xvfb on :97)
        find_package(X11 QUIET)
        set(CSTD_FAKE_SCREEN "")
        if(X11_FOUND)
            add_executable(fake_screen tests/unit/fake_screen.c)
            target_include_directories(fake_screen PRIVATE ${X11_INCLUDE_DIR})
            target_link_libraries(fake_screen PRIVATE coplandhost ${X11_LIBRARIES})
            set(CSTD_FAKE_SCREEN $<TARGET_FILE:fake_screen>)
        endif()
        # Always registered: a case that lacks a tool (hfsutils, Xvfb, xdotool, ImageMagick) reports
        # Skipped (77), so it never just vanishes from the count.
        if(NOT COPLAND_HFORMAT)
            message(STATUS "Tests that will report Skipped (hformat of hfsutils is missing): cstd_*, cmprun_*")
        endif()
        foreach(cstd_case pass fail cst15 pdm retrans decline gossamer runner hang die noprompt signal usage alert alert_miss alert_far
                          capture
                          damage olddamage assertctx
                          wrongonly nodisk noresults)
            add_test(NAME cstd_${cstd_case}
                     COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_cstd.sh ${cstd_case}
                             $<TARGET_FILE:cstd> $<TARGET_FILE:fake_dingus>
                             ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/cstd_test
                             ${CSTD_FAKE_SCREEN})
            set_tests_properties(cstd_${cstd_case} PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
        endforeach()
        # the three alert cases share the display :97
        set_tests_properties(cstd_alert cstd_alert_miss cstd_alert_far PROPERTIES RESOURCE_LOCK cstd_x97)
        # whole runs of cmprun (the comparison harness) against the same fake emulator and window
        foreach(cmp_case usage pass keepall keepnone of105 halts noalert noprompt signal screen screen_bep screen_arrow
                         screen_drag screen_held screen_noseek damage olddamage noarchive thousands nopanel signal_late signal_last
                         baddisk gone unchanged notshown nodisk text)
            add_test(NAME cmprun_${cmp_case}
                     COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_cmprun.sh ${cmp_case}
                             $<TARGET_FILE:cmprun> $<TARGET_FILE:fake_dingus>
                             ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/cmprun_test
                             ${CSTD_FAKE_SCREEN})
            set_tests_properties(cmprun_${cmp_case} PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77
                                 RESOURCE_LOCK cmprun_x98)
        endforeach()
        # copland_play's sessions against the same fake emulator
        foreach(play_case signals killed second close noisy stopwait linked unreadable)
            add_test(NAME play_${play_case}
                     COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_copland_play.sh ${play_case}
                             $<TARGET_FILE:copland_play> $<TARGET_FILE:fake_dingus>
                             ${CMAKE_CURRENT_BINARY_DIR}/play_test)
            set_tests_properties(play_${play_case} PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
        endforeach()
        # cmprun's System 7.5.5 machines against made-up scripts, a made-up monitor socket and the window
        add_executable(fake_qmon tests/unit/fake_qmon.c)
        foreach(ref_case usage running bootfail bootchild68 bootchildppc signal ref68k refppc timeout ref68k_frozen refppc_frozen)
            add_test(NAME cmpref_${ref_case}
                     COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/test_cmpref.sh ${ref_case}
                             $<TARGET_FILE:cmprun> $<TARGET_FILE:fake_qmon>
                             ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/cmpref_test
                             ${CSTD_FAKE_SCREEN})
            set_tests_properties(cmpref_${ref_case} PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77
                                 RESOURCE_LOCK cmprun_x98)
        endforeach()
    else()
        message(STATUS "Not built or registered on Windows: unit_ofconsole_prompt, unit_shotarchive, "
                       "unit_emuboot_seams, unit_cstfiles, cstd_*, cmprun_*, cmpref_*, play_*")
    endif()
endif()

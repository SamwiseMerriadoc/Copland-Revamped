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
    add_test(NAME unit_local_diag_host COMMAND test_local_diag_host)

    add_executable(test_b2s_drivers_host
        tests/unit/test_b2s_drivers_host.c
    )
    target_link_libraries(test_b2s_drivers_host PRIVATE copland_b2s_drivers)
    add_test(NAME unit_b2s_drivers_host COMMAND test_b2s_drivers_host)

    add_executable(test_usb_storage_os_integration
        tests/unit/test_usb_storage_os_integration.c
    )
    target_link_libraries(test_usb_storage_os_integration PRIVATE
        copland_b2s_drivers
        copland_device_manager_server
        copland_local_diag
    )
    add_test(NAME integration_usb_storage_os COMMAND test_usb_storage_os_integration)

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

    # SHA-256 (FIPS 180-4) for the goldenpatch port (ADR-0009 Phase 3, Claude ruling 14:06 (a)):
    # known-answer vectors, plus a sha256sum-match check on the tracked pm7500 golden. assets/ is
    # .gitignore'd (local-only), so the golden-match test is registered only when the asset exists
    # at configure time; on this machine it runs against the tracked golden (aa291f15… = sha256sum,
    # verified 2026-12-13, build/logs/goldenpatch_repro_20261213.log).
    add_executable(test_sha256 tests/unit/test_sha256.c)
    target_link_libraries(test_sha256 PRIVATE coplandhost)
    add_test(NAME unit_sha256 COMMAND test_sha256)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img)
        add_test(NAME unit_sha256_golden_match
                 COMMAND test_sha256
                         ${CMAKE_CURRENT_SOURCE_DIR}/assets/disk-images/copland_b3_piedmont_256mb_pm7500.img
                         aa291f150bacd51ff208125bbeb12b3e0b7b060fd42dfc62f6d9d668133e01e7)
    endif()

    # TLLNub wire protocol, responder policy and notification decoders (port of
    # copland_stress_env, ADR-0009 Phase 3, B4 step 3 interim play mode): checksum vectors,
    # split-feed parsing, malformed-frame resync, buffer overflow, responder replies,
    # PrintfMsg/TaskHalted decoders — vectors generated from the frozen harness (ruling (c)).
    add_executable(test_tllnub tests/unit/test_tllnub.c)
    target_link_libraries(test_tllnub PRIVATE coplandhost)
    add_test(NAME unit_tllnub COMMAND test_tllnub)

    # OF prompt-wait contract (2026-12-13 review of b9a4989): socketpair stubs
    # for the drain/prompt logic now in libcoplandhost — pattern after a delay,
    # pattern never sent, stop flag, peer EOF. No emulator needed.
    # Linux only: it links ofconsole (POSIX sockets), which the MSVC lane skips.
    if(NOT WIN32)
        add_executable(test_ofconsole_prompt tests/unit/test_ofconsole_prompt.c)
        target_link_libraries(test_ofconsole_prompt PRIVATE coplandhost)
        add_test(NAME unit_ofconsole_prompt COMMAND test_ofconsole_prompt)
    endif()
endif()

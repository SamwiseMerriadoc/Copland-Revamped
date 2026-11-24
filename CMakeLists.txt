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

# Host-portable Copland BlockStorageServer & DeviceManagerServer libraries
add_library(copland_block_storage_server STATIC
    source/copland/drivers/block_storage_server.c
)
target_include_directories(copland_block_storage_server PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include/copland
)
target_compile_definitions(copland_block_storage_server PRIVATE
    TheFamilyDescription=BlockStorage_TheFamilyDescription
)

add_library(copland_device_manager_server STATIC
    source/copland/drivers/device_manager_server.c
)
target_include_directories(copland_device_manager_server PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include/copland
)
target_compile_definitions(copland_device_manager_server PRIVATE
    TheFamilyDescription=DeviceManager_TheFamilyDescription
)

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
        copland_block_storage_server
        copland_device_manager_server
        copland_local_diag
    )
    add_test(NAME integration_usb_storage_os COMMAND test_usb_storage_os_integration)
endif()

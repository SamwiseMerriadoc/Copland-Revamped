cmake_minimum_required(VERSION 3.16)
project(copland_os VERSION 0.2.5 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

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

if(COPLAND_BUILD_TESTS)
    enable_testing()
    add_executable(test_local_diag_host
        tests/unit/test_local_diag_host.c
    )
    target_link_libraries(test_local_diag_host PRIVATE copland_local_diag)
    add_test(NAME unit_local_diag_host COMMAND test_local_diag_host)
endif()

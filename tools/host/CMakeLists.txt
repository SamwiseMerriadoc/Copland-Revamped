# Host C99 tools on libcoplandhost (ADR-0009: Python deprecation, C99 host tooling).
add_library(coplandhost STATIC
    libcoplandhost/src/buf.c
    libcoplandhost/src/json.c
    libcoplandhost/src/elf32.c
    libcoplandhost/src/pef.c
    libcoplandhost/src/rsrc.c
    libcoplandhost/src/hfs.c
    libcoplandhost/src/hfs_write.c
    libcoplandhost/src/sha256.c
)
target_include_directories(coplandhost PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/libcoplandhost/include)
if(MSVC)
    target_compile_definitions(coplandhost PUBLIC _CRT_SECURE_NO_WARNINGS)
endif()

add_executable(elf2pef elf2pef/elf2pef.c)
target_link_libraries(elf2pef PRIVATE coplandhost)

add_executable(mkcfmapp mkcfmapp/mkcfmapp.c)
target_link_libraries(mkcfmapp PRIVATE coplandhost)

add_executable(pefdump pefdump/pefdump.c)
target_link_libraries(pefdump PRIVATE coplandhost)

# Host C99 tools on libcoplandhost (ADR-0009: Python deprecation, C99 host tooling).
# libcoplandhost is a portable, cross-platform library (the MSVC/MinGW matrix is why
# SHA-256 is embedded instead of OpenSSL); POSIX-only sources sit behind a guard below.
set(COPLANDHOST_SOURCES
    libcoplandhost/src/buf.c
    libcoplandhost/src/json.c
    libcoplandhost/src/elf32.c
    libcoplandhost/src/pef.c
    libcoplandhost/src/pef_linkage.c
    libcoplandhost/src/rsrc.c
    libcoplandhost/src/cfmapp.c
    libcoplandhost/src/hfs.c
    libcoplandhost/src/hfs_write.c
    libcoplandhost/src/hfs_expand.c
    libcoplandhost/src/hfs_check.c
    libcoplandhost/src/volcheck.c
    libcoplandhost/src/sha256.c
    # TLLNub wire protocol (ADR-0009 Phase 3, B4 step 3 interim play mode):
    # port of copland_stress_env's llnub_frame/parse/responder. Pure protocol logic — portable.
    libcoplandhost/src/tllnub.c
    # CST run classification and verdict (ADR-0009 Phase 4, first `cstd` slice, 2026-12-19): pure logic.
    libcoplandhost/src/cstverdict.c
    # `cstd` slices 3 and 4 (2026-12-23), all pure: the DingusPPC machine table and argv (shared with
    # copland_play), a JSON writer matching Python's json.dumps, and the CST's text handling and reports.
    libcoplandhost/src/emumachine.c
    libcoplandhost/src/jsonw.c
    libcoplandhost/src/csttext.c
    libcoplandhost/src/cstreport.c
    # slice 5, pure too: PNG/BMP, what the CST reads from the screen, and the nub's inspection requests.
    libcoplandhost/src/image.c
    libcoplandhost/src/screen.c
    # The comparison harness (ADR-0009 group E): its scenario file and its verdict. Pure.
    libcoplandhost/src/cmpscen.c
    libcoplandhost/src/cmpverdict.c
    libcoplandhost/src/nubinspect.c
)
# OF console paced send (same port) is POSIX-only (poll.h, BSD sockets, signals) and
# belongs to Linux-only play mode (owner requirement). It must not be compiled on
# Windows: C1083 on <poll.h> killed the MSVC lane (Claude, 2026-12-13 20:07).
if(NOT WIN32)
    list(APPEND COPLANDHOST_SOURCES libcoplandhost/src/ofconsole.c)
    # Screenshot archive (ADR-0009 Phase 4, second `cstd` slice, 2026-12-19): flock, realpath.
    list(APPEND COPLANDHOST_SOURCES libcoplandhost/src/shotarchive.c)
    # The emulator session shared by copland_play and cstd (spawn, socket, console, boot words), and the
    # CST run's files (run directory, results read-back, disk retention). bootwords.c stays where its
    # generator writes it.
    list(APPEND COPLANDHOST_SOURCES libcoplandhost/src/emusession.c copland_play/bootwords.c
         libcoplandhost/src/cstfiles.c libcoplandhost/src/emuboot.c
         # screenshots and the pointer (xdotool, ImageMagick import), shared by cstd and cmprun
         libcoplandhost/src/screenio.c)
endif()
add_library(coplandhost STATIC ${COPLANDHOST_SOURCES})
target_include_directories(coplandhost PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/libcoplandhost/include)
# hfs_name_order.h: the catalog order of HFS names, shared with the PC disk core (source/copland/pcdisk).
target_include_directories(coplandhost PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../include/copland)
target_include_directories(coplandhost PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}) # copland_play/bootwords.h
if(MSVC)
    target_compile_definitions(coplandhost PUBLIC _CRT_SECURE_NO_WARNINGS)
endif()

add_executable(elf2pef elf2pef/elf2pef.c)
target_link_libraries(elf2pef PRIVATE coplandhost)

add_executable(mkcfmapp mkcfmapp/mkcfmapp.c)
target_link_libraries(mkcfmapp PRIVATE coplandhost)

# mkicon: a 32 x 32 PAM or PNG picture to 'ICN#', 'icl4', 'icl8', 'ics#', 'ics4', 'ics8' resource data (placeholder
# panels' real art; --list makes tools/host/goldenpatch/panel_icons_data.h from contributed_icons/).
add_executable(mkicon mkicon/mkicon.c mkicon/icon_derive.c mkicon/png_read.c)
target_link_libraries(mkicon PRIVATE coplandhost)

# stub2h (68K toolchain Phase 2, B4): assembled 68K stub -> C header (standard C only, no library).
add_executable(stub2h ../mac68k/stub2h.c)
# It links no library, so it does not inherit coplandhost's define: without it MSVC's C4996 on
# fopen/sscanf/strcpy is an error under /WX (Windows lane, 2026-12-19).
if(MSVC)
    target_compile_definitions(stub2h PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# hfscheck: read-only HFS consistency check (play-mode disk check, 2026-12-21).
add_executable(hfscheck hfscheck/hfscheck.c)
target_link_libraries(hfscheck PRIVATE coplandhost)

add_executable(pefdump pefdump/pefdump.c)
target_link_libraries(pefdump PRIVATE coplandhost)

# wsscorpus (WSS step 0b, ADR-0012, 2026-12-20): the corpus manifest's checker. Hashes both forks of
# each program's local MacBinary copy (or of a bundled program on the golden, read-only) against
# tests/wss/corpus/manifest.tsv; `lint` checks the format alone (asset-free).
add_executable(wsscorpus wsscorpus/wsscorpus.c wsscorpus/links.c)
target_link_libraries(wsscorpus PRIVATE coplandhost)

# wssrsrc (WS-R, ADR-0012, 2026-12-20): writes the synthetic malformed resource files that the
# in-guest WS-R runner opens (tests/wss/wsr/), and judges a run's cst_report.json. Asset-free.
add_executable(wssrsrc wssrsrc/wssrsrc.c)
target_link_libraries(wssrsrc PRIVATE coplandhost)

# qtmovies (QuickTime check, 2026-12-23): writes the synthetic movies that the in-guest runner plays
# (tests/wss/qt/) and judges a run's cst_report.json. Asset-free.
add_executable(qtmovies qtmovies/qtmovies.c)
target_link_libraries(qtmovies PRIVATE coplandhost)

# shp2coast (Map control panel, 2026-12-24): a coastline shapefile to source/copland/system/map_coast_data.h.
# Standard C only, no library, so it needs its own MSVC define.
add_executable(shp2coast shp2coast/shp2coast.c)
if(MSVC)
    target_compile_definitions(shp2coast PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# themingstudio: recolours a theme's resource fork with the code of the program "Theming Studio"
# (source/copland/system/theme_recolor.h). Files only; no disk image.
add_executable(themingstudio themingstudio/themingstudio.c)
target_link_libraries(themingstudio PRIVATE coplandhost)

# ADR-0009 Phase 3 goldenpatch tool (golden-path build: all stages ported, stage 4b+
# installs included 2026-12-15; --json-report still refused. Claude review 2026-12-14
# 09:06). golden_prepatches.c
# and golden_b2s.c are generated by build/goldenpatch_src/extract_*.py (ruling (c));
# re-run the extractors, never hand-edit.
# Was Linux-only while it staged geometry scratch in /tmp and resolved paths with
# realpath(); both are gone (staging is now <dst>.partial next to the output image, path
# resolution is ch_abspath() — _fullpath on Windows), so the target builds on Windows
# too (portability batch, Claude 2026-12-15 08:50 item 3).
# F-38: the bounded resource decompressors are our own PowerPC code, built by `make pef` and tracked like the
# canonical PEFs (compiler versions give different bytes). goldenpatch carries them as a C array, made here.
get_filename_component(RDL_BLOB "${CMAKE_CURRENT_SOURCE_DIR}/../../config/pef/canonical/ResourceDecompressLimits.bin"
                       ABSOLUTE)
set(RDL_GEN_DIR "${CMAKE_BINARY_DIR}/gen" CACHE INTERNAL "generated headers")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${RDL_BLOB}")
file(READ "${RDL_BLOB}" rdl_hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," rdl_bytes "${rdl_hex}")
string(REGEX REPLACE "((0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],))"
       "\\1\n" rdl_bytes "${rdl_bytes}")
file(CONFIGURE OUTPUT "${RDL_GEN_DIR}/resource_decompress_limits_blob.h"
     CONTENT "/* generated from ResourceDecompressLimits.bin */\nstatic const unsigned char ch_rdl_blob[] = {\n@rdl_bytes@\n};\n"
     @ONLY)

add_executable(goldenpatch goldenpatch/goldenpatch.c goldenpatch/golden_prepatches.c
               goldenpatch/golden_b2s.c goldenpatch/b2s_apply.c goldenpatch/stage4b.c goldenpatch/euro_fonts.c
               goldenpatch/hfs_hcopy.c)
target_link_libraries(goldenpatch PRIVATE coplandhost)
target_include_directories(goldenpatch PRIVATE "${RDL_GEN_DIR}")
# Ops 48-50 read one tracked build input from the source tree, as the frozen tool does from its
# REPO_ROOT (copland-os/).
get_filename_component(GOLDENPATCH_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
target_compile_definitions(goldenpatch PRIVATE GOLDENPATCH_SOURCE_ROOT="${GOLDENPATCH_SOURCE_ROOT}")

# ADR-0009 Phase 3 hfsinject tool (port of tools/image-analysis/hfs_inject_pef.py, ruling Q3):
# non-destructive data-fork injection preserving the cfrg resource fork; fixture in
# tests/unit/test_hfsinject_fixture.c (CTest port of the hfs_inject_pef.py half of
# test_binary_tools_fixture.py).
add_executable(hfsinject hfsinject/hfsinject.c)
target_link_libraries(hfsinject PRIVATE coplandhost)

# End-user image stages (owner decision 2026-12-15, Study C option (b)): never part of the golden
# path; refuses to write under assets/disk-images.
add_executable(enduserpatch enduserpatch/enduserpatch.c)
target_link_libraries(enduserpatch PRIVATE coplandhost)

# pm7100disk: the Power Macintosh 7100/80 disk image from a pm7500 image and the user's own Mac OS 7.5.5
# disk. It adds the files with goldenpatch's hcopy equivalent, so it needs no hfsutils.
add_executable(pm7100disk pm7100disk/pm7100disk.c pm7100disk/pm7100.c goldenpatch/hfs_hcopy.c)
target_link_libraries(pm7100disk PRIVATE coplandhost)

# Interim developer play mode (ADR-0009 Phase 3, B4 step 3): boots a Copland
# golden in DingusPPC with the TLLNub responder built in. bootwords.c is
# generated by build/playmode_src/extract_bootwords.py from the frozen Python
# harness (ruling (c)); re-run the extractor, never hand-edit.
# Linux only (POSIX sockets); not built on Windows (Claude, 2026-12-13 20:07).
if(NOT WIN32)
    add_executable(copland_play copland_play/copland_play.c)
    target_link_libraries(copland_play PRIVATE coplandhost)
    # cstd (ADR-0009 Phase 4): the C99 Copland Stress Suite host, in place of run_cst.py once its
    # emulator gate passes.
    add_executable(cstd cstd/cstd.c cstd/alert.c)
    target_link_libraries(cstd PRIVATE coplandhost)
    # cmprun (ADR-0009 group E): the B3 comparison harness, in place of run_compare.py once its gate passes.
    add_executable(cmprun cmprun/cmprun.c cmprun/copland.c cmprun/disk.c cmprun/montage.c cmprun/ref.c)
    target_link_libraries(cmprun PRIVATE coplandhost)
endif()

# sdkindex: the export index of the developer kit and the call lists made from it. Read-only on images.
add_executable(sdkindex sdkindex/sdkindex.c)
target_link_libraries(sdkindex PRIVATE coplandhost)

# sdkbuild: the developer kit's build command with the kit check.
add_executable(sdkbuild sdkbuild/sdkbuild.c)
target_link_libraries(sdkbuild PRIVATE coplandhost)
add_dependencies(sdkbuild elf2pef mkcfmapp)

# sdkrules: calling rules worked out from the headers, with the PowerPC compiler's help.
add_executable(sdkrules sdkrules/sdkrules.c)
target_link_libraries(sdkrules PRIVATE coplandhost)

# sdkheaders: checked and converted copies of header files read from original discs.
add_executable(sdkheaders sdkheaders/sdkheaders.c)
target_link_libraries(sdkheaders PRIVATE coplandhost)

# mkpcdisk: small disk images with PC (MBR) partition tables, good and damaged, for the live tests of
# BSPCPar (B4 F4).
add_executable(mkpcdisk mkpcdisk/mkpcdisk.c)
target_link_libraries(mkpcdisk PRIVATE coplandhost)

# B4: reading PC disks and CDs, read only. The portable core (the guest plug-in compiles the same text) and
# pcvdump, which turns a FAT or ISO 9660 image into the synthesized HFS volume.
set(PCVOLUME_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../source/copland/pcdisk)
add_library(copland_pc_volume STATIC
    ${PCVOLUME_DIR}/pcv_fat.c
    ${PCVOLUME_DIR}/pcv_hfs.c
    ${PCVOLUME_DIR}/pcv_icons.c
    ${PCVOLUME_DIR}/pcv_iso.c
    ${PCVOLUME_DIR}/pcv_mem.c
    ${PCVOLUME_DIR}/pcv_names.c
    ${PCVOLUME_DIR}/pcv_tree.c
    ${PCVOLUME_DIR}/pcv_volume.c
)
target_include_directories(copland_pc_volume PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../../include/copland)
add_executable(pcvdump pcvdump/pcvdump.c)
target_link_libraries(pcvdump PRIVATE copland_pc_volume coplandhost) # coplandhost: ch_create_new

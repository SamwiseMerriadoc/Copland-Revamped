# SPDX-License-Identifier: GPL-2.0-or-later
# Power Patcher PROTOTYPE — standalone build (deliberately not part of the main CMake / make check).
#   make          CLI (power-patcher-cli)
#   make gui      GTK4 window (power-patcher), needs gtk4-devel (Fedora, RHEL) or libgtk-4-dev (Ubuntu);
#                 Mac OS X: gtk4 from Homebrew; Windows: the MSYS2 UCRT64 shell with its gtk4 package
#   make docs-zip release documentation ZIP from the current commit
REPO    := $(abspath ../..)
OUT     := $(REPO)/build/patcher-proto
DEPS    := $(OUT)/deps
LIBHFS  := $(DEPS)/hfsutils-3.2.6/libhfs
CC      ?= cc
WINDRES ?= windres
CFLAGS  ?= -O2 -g
# The commit (40 hex digits) the release is built from: the program downloads the patch files at
# that commit, because the helper programs beside it compile in the SHA-256 of those files. Empty
# (the default; a local build) = the newest commit. Never derived from git: a local commit may not
# exist on GitHub. The release workflows pass it: make GP_PATCH_COMMIT=<sha>
GP_PATCH_COMMIT ?=
# (a variable of its own, so that a CFLAGS given on the command line cannot drop it; make does not
# rebuild when only this value changes: remove the programs first)
PIN_DEF := -DGP_PATCH_COMMIT=\"$(GP_PATCH_COMMIT)\"
# libhfs's headers are for "hfs.h" only (-iquote): on a file system that ignores case (Mac OS X,
# Windows) its block.h would otherwise answer the system's own <Block.h>
CFLAGS  += -std=c99 -Wall -Wextra -Wno-unused-parameter -iquote $(LIBHFS)
# stage_info.h: the stage name, version and batch, one place for goldenpatch (Finder menu title, About window) and this program
CFLAGS  += -iquote $(REPO)/tools/host/goldenpatch
CORE    := gp_core.c gp_fetch.c gp_selfstart.c gp_sit.c sha256.c
HDRS    := gp_core.h gp_fetch.h gp_selfstart.h gp_sit.h sha256.h
# the beige G3's start script, built into the program as bytes (od and sed: no assembler, no Python)
GEN     := $(OUT)/gen
FS_H    := $(GEN)/gp_gossamer_fs.h
CFLAGS  += -iquote $(GEN)
HDRS    += $(FS_H)
# the 68K programs a built disk starts with. The built bytes are tracked (config/boot/selfstart);
# only `make selfstart` needs the assembler
M68K    ?= m68k-linux-gnu-
SS_SRC  := $(REPO)/source/boot/selfstart
SS_OUT  := $(REPO)/config/boot/selfstart
# the system-dependent parts: the program's file suffix, and what the window links besides GTK
EXE      :=
SYS_OBJ  :=
GUI_LIBS :=
GUI_WARN :=
ifeq ($(shell uname -s),Darwin)
GUI_LIBS := -framework CoreFoundation -lobjc
# GTK's headers name some types twice, which clang reports in C99 mode
GUI_WARN := -Wno-typedef-redefinition
else
CFLAGS   += -Wno-format-truncation
endif
ifeq ($(OS),Windows_NT)
# Windows (MSYS2 UCRT64): the Windows forms of the POSIX calls, 64-bit file offsets, the manifest
# as a resource; the window is started without a console
EXE      := .exe
CFLAGS   += -D_FILE_OFFSET_BITS=64
CORE     += gp_win.c
HDRS     += gp_win.h
SYS_OBJ  := gp_win_res.o
GUI_LIBS := -ldwmapi -mwindows
endif
# gp_fetch.c speaks HTTPS through GIO (glib2-devel; TLS from glib-networking at run time)
GIO_CFLAGS := $(shell pkg-config --cflags gio-2.0)
GIO_LIBS   := $(shell pkg-config --libs gio-2.0)
# helper programs a build runs; the release puts them beside the program (found there first)
HELPERS := goldenpatch enduserpatch mkcfmapp

.PHONY: all gui libhfs helpers docs-zip clean test selfstart
all: power-patcher-cli$(EXE)

$(FS_H): $(REPO)/tools/boot/gossamer_selfstart.fs
	mkdir -p $(GEN)
	{ echo 'static const unsigned char GOSSAMER_FS[] = {'; od -An -v -tu1 $< | sed 's/[0-9][0-9]*/&,/g'; \
	    echo '};'; } > $@.tmp
	mv $@.tmp $@

selfstart:
	mkdir -p $(OUT)/selfstart $(SS_OUT)
	$(M68K)as -m68020 -o $(OUT)/selfstart/loader.o $(SS_SRC)/loader.s
	$(M68K)ld -Ttext=0 -e _start -o $(OUT)/selfstart/loader.elf $(OUT)/selfstart/loader.o
	$(M68K)objcopy -O binary -j .text $(OUT)/selfstart/loader.elf $(SS_OUT)/SelfStartLoader.bin
	$(M68K)as -m68020 -o $(OUT)/selfstart/boot2.o $(SS_SRC)/boot2.s
	$(M68K)ld -Ttext=0 -e _start -o $(OUT)/selfstart/boot2.elf $(OUT)/selfstart/boot2.o
	$(M68K)objcopy -O binary -j .text $(OUT)/selfstart/boot2.elf $(SS_OUT)/SelfStartBoot2.bin

libhfs: $(LIBHFS)/libhfs.a
$(LIBHFS)/libhfs.a:
	sh ./fetch_libhfs.sh $(DEPS)

power-patcher-cli$(EXE): gp_cli.c $(CORE) $(HDRS) $(SYS_OBJ) $(LIBHFS)/libhfs.a
	$(CC) $(CFLAGS) $(PIN_DEF) $(GIO_CFLAGS) $(LDFLAGS) -o $@ gp_cli.c $(CORE) $(SYS_OBJ) $(LIBHFS)/libhfs.a $(GIO_LIBS)

# the StuffIt reader's own test: a small archive written in memory, no Copland files needed
test: gp_sit_test$(EXE) gp_selfstart_test$(EXE)
	./gp_sit_test$(EXE)
	./gp_selfstart_test$(EXE) $(REPO)
gp_sit_test$(EXE): gp_sit_test.c gp_sit.c gp_sit.h
	$(CC) $(CFLAGS) -o $@ gp_sit_test.c

gp_selfstart_test$(EXE): gp_selfstart_test.c gp_selfstart.c gp_selfstart.h sha256.c sha256.h $(FS_H)
	$(CC) $(CFLAGS) -o $@ gp_selfstart_test.c gp_selfstart.c sha256.c

gui: power-patcher$(EXE)
power-patcher$(EXE): gp_gtk.c $(CORE) $(HDRS) $(SYS_OBJ) $(LIBHFS)/libhfs.a
	$(CC) $(CFLAGS) $(PIN_DEF) -Wno-deprecated-declarations $(GUI_WARN) $(shell pkg-config --cflags gtk4) $(LDFLAGS) -o $@ gp_gtk.c $(CORE) \
	    $(SYS_OBJ) $(LIBHFS)/libhfs.a $(shell pkg-config --libs gtk4) $(GUI_LIBS)

gp_win_res.o: gp_win.rc gp_win.manifest
	$(WINDRES) gp_win.rc -o $@

# copy the two helper programs from the checkout's build (make build) next to the program
helpers:
	cp -p $(addprefix $(REPO)/build/Release/tools/host/,$(addsuffix $(EXE),$(HELPERS))) .

docs-zip:
	sh ./make_docs_zip.sh $(REPO) $(OUT)

clean:
	rm -f power-patcher-cli$(EXE) power-patcher$(EXE) $(addsuffix $(EXE),$(HELPERS)) gp_win_res.o gp_sit_test$(EXE) gp_selfstart_test$(EXE)
	rm -f $(FS_H)

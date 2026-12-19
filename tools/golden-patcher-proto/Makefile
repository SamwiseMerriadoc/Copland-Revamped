# SPDX-License-Identifier: GPL-2.0-or-later
# Golden Patcher PROTOTYPE — standalone build (deliberately not part of the main CMake / make check).
#   make          CLI (golden-patcher-cli)
#   make gui      GTK4 window (golden-patcher), needs gtk4-devel (Fedora, RHEL) or libgtk-4-dev (Ubuntu);
#                 Mac OS X: gtk4 from Homebrew; Windows: the MSYS2 UCRT64 shell with its gtk4 package
#   make docs-zip release documentation ZIP from the current commit
REPO    := $(abspath ../..)
OUT     := $(REPO)/build/patcher-proto
DEPS    := $(OUT)/deps
LIBHFS  := $(DEPS)/hfsutils-3.2.6/libhfs
CC      ?= cc
CFLAGS  ?= -O2 -g
# libhfs's headers are for "hfs.h" only (-iquote): on a file system that ignores case (Mac OS X,
# Windows) its block.h would otherwise answer the system's own <Block.h>
CFLAGS  += -std=c99 -Wall -Wextra -Wno-unused-parameter -iquote $(LIBHFS)
CORE    := gp_core.c gp_fetch.c sha256.c
HDRS    := gp_core.h gp_fetch.h sha256.h
# the system-dependent parts: the program's file suffix, and what the window links besides GTK
EXE      :=
GUI_LIBS :=
GUI_WARN :=
ifeq ($(shell uname -s),Darwin)
GUI_LIBS := -framework CoreFoundation
# GTK's headers name some types twice, which clang reports in C99 mode
GUI_WARN := -Wno-typedef-redefinition
else
CFLAGS   += -Wno-format-truncation
endif
ifeq ($(OS),Windows_NT)
EXE      := .exe
CORE     += gp_win.c
HDRS     += gp_win.h
GUI_LIBS := -ldwmapi -mwindows
endif
# gp_fetch.c speaks HTTPS through GIO (glib2-devel; TLS from glib-networking at run time)
GIO_CFLAGS := $(shell pkg-config --cflags gio-2.0)
GIO_LIBS   := $(shell pkg-config --libs gio-2.0)
# helper programs a build runs; the release puts them beside the program (found there first)
HELPERS := enduserpatch mkcfmapp

.PHONY: all gui libhfs helpers docs-zip clean
all: golden-patcher-cli$(EXE)

libhfs: $(LIBHFS)/libhfs.a
$(LIBHFS)/libhfs.a:
	sh ./fetch_libhfs.sh $(DEPS)

golden-patcher-cli$(EXE): gp_cli.c $(CORE) $(HDRS) $(LIBHFS)/libhfs.a
	$(CC) $(CFLAGS) $(GIO_CFLAGS) -o $@ gp_cli.c $(CORE) $(LIBHFS)/libhfs.a $(GIO_LIBS)

gui: golden-patcher$(EXE)
golden-patcher$(EXE): gp_gtk.c $(CORE) $(HDRS) $(LIBHFS)/libhfs.a
	$(CC) $(CFLAGS) -Wno-deprecated-declarations $(GUI_WARN) $(shell pkg-config --cflags gtk4) -o $@ gp_gtk.c $(CORE) \
	    $(LIBHFS)/libhfs.a $(shell pkg-config --libs gtk4) $(GUI_LIBS)

# copy the two helper programs from the checkout's build (make build) next to the program
helpers:
	cp -p $(addprefix $(REPO)/build/Release/tools/host/,$(addsuffix $(EXE),$(HELPERS))) .

docs-zip:
	sh ./make_docs_zip.sh $(REPO) $(OUT)

clean:
	rm -f golden-patcher-cli$(EXE) golden-patcher$(EXE) $(addsuffix $(EXE),$(HELPERS))

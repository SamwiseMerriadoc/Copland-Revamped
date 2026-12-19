# SPDX-License-Identifier: GPL-2.0-or-later
# Golden Patcher PROTOTYPE — standalone build (deliberately not part of the main CMake / make check).
#   make          CLI (golden-patcher-cli)
#   make gui      GTK4 window (golden-patcher), needs gtk4-devel (Fedora, RHEL) or libgtk-4-dev (Ubuntu)
#   make docs-zip release documentation ZIP from the current commit
REPO    := $(abspath ../..)
OUT     := $(REPO)/build/patcher-proto
DEPS    := $(OUT)/deps
LIBHFS  := $(DEPS)/hfsutils-3.2.6/libhfs
CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c99 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -I$(LIBHFS)
CORE    := gp_core.c gp_fetch.c sha256.c
HDRS    := gp_core.h gp_fetch.h sha256.h
# gp_fetch.c speaks HTTPS through GIO (glib2-devel; TLS from glib-networking at run time)
GIO_CFLAGS := $(shell pkg-config --cflags gio-2.0)
GIO_LIBS   := $(shell pkg-config --libs gio-2.0)
# helper programs a build runs; the release puts them beside the program (found there first)
HELPERS := enduserpatch mkcfmapp

.PHONY: all gui libhfs helpers docs-zip clean
all: golden-patcher-cli

libhfs: $(LIBHFS)/libhfs.a
$(LIBHFS)/libhfs.a:
	sh ./fetch_libhfs.sh $(DEPS)

golden-patcher-cli: gp_cli.c $(CORE) $(HDRS) $(LIBHFS)/libhfs.a
	$(CC) $(CFLAGS) $(GIO_CFLAGS) -o $@ gp_cli.c $(CORE) $(LIBHFS)/libhfs.a $(GIO_LIBS)

gui: golden-patcher
golden-patcher: gp_gtk.c $(CORE) $(HDRS) $(LIBHFS)/libhfs.a
	$(CC) $(CFLAGS) -Wno-deprecated-declarations $(shell pkg-config --cflags gtk4) -o $@ gp_gtk.c $(CORE) \
	    $(LIBHFS)/libhfs.a $(shell pkg-config --libs gtk4)

# copy the two helper programs from the checkout's build (make build) next to the program
helpers:
	cp -p $(addprefix $(REPO)/build/Release/tools/host/,$(HELPERS)) .

docs-zip:
	sh ./make_docs_zip.sh $(REPO) $(OUT)

clean:
	rm -f golden-patcher-cli golden-patcher $(HELPERS)

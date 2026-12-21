/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * gp_sit.h — the patcher's own reader for classic StuffIt archives ("SIT!" … "rLau"), enough for
 * the owner's "Copland D11E4.sit": stored forks (method 0) and StuffIt's "LZ+Huffman" (method 13).
 * It reads the whole archive from memory and checks every header and fork against the archive's
 * own CRC-16, so the patcher needs no outside unpacker on any system (owner decision 2026-12-19,
 * "Build our own reader").
 */
#ifndef GP_SIT_H
#define GP_SIT_H

#include <stddef.h>
#include <stdint.h>

/* One file or folder, in archive order (a folder before what it holds). */
typedef struct {
    const char *const *name; /* the path's components, Mac OS Roman, NUL-terminated */
    int depth;               /* number of components */
    int is_dir;
    /* files only: the forks, already checked; the callback may take a buffer (set it to NULL) */
    unsigned char *data, *rsrc;
    size_t data_len, rsrc_len;
    unsigned char finfo[16]; /* FInfo: type, creator, Finder flags; location and folder zero */
} gp_sit_entry;

/* Called once per entry; a nonzero return stops the reading, and gp_sit_read() returns it. */
typedef int (*gp_sit_cb)(void *ud, gp_sit_entry *e);

/* 0 when the whole archive was read and every CRC-16 matched; -1 with a reason in why (or the
 * callback's own nonzero value). */
int gp_sit_read(const unsigned char *p, size_t n, gp_sit_cb cb, void *ud, char *why, size_t whyn);

/* One Mac OS Roman name as UTF-8 (precomposed, as the Python mac_roman codec gives it); out must
 * hold 3 bytes per input byte plus one. Returns the UTF-8 length. */
size_t gp_macroman_to_utf8(const char *in, char *out, size_t outn);

/* Unicode code points of Mac OS Roman 0x80..0xFF. */
extern const uint16_t gp_macroman_hi[128];

#endif

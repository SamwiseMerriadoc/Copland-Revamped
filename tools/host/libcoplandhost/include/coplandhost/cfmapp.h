/*
 * cfmapp.h — the resource fork of a PowerPC program or library made from one PEF container: 'cfrg' 0 and,
 * for a program, 'SIZE' -1. Used by mkcfmapp (MacBinary files) and goldenpatch (files written on a disk).
 */
#ifndef COPLANDHOST_CFMAPP_H
#define COPLANDHOST_CFMAPP_H

#include <stdint.h>

#include "coplandhost/buf.h"

/* name: the 'cfrg' member name, 1..31 ASCII bytes. library: an import library, without 'SIZE'.
 * size_kb: preferred and minimum partition in KiB; size_flags: the 'SIZE' flags word. */
void ch_cfmapp_rsrc(const char *name, int library, uint32_t size_kb, uint16_t size_flags, ch_buf *rsrc);

#endif /* COPLANDHOST_CFMAPP_H */

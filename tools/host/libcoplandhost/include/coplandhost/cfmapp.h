/*
 * cfmapp.h — the resource fork of a PowerPC program or library made from one PEF container: 'cfrg' 0 and,
 * for a program, 'SIZE' -1. Used by mkcfmapp (MacBinary files) and goldenpatch (files written on a disk).
 */
#ifndef COPLANDHOST_CFMAPP_H
#define COPLANDHOST_CFMAPP_H

#include <stdint.h>

#include "coplandhost/buf.h"
#include "coplandhost/rsrc.h"

/* ch_cfmapp_rsrc's fork with n more resources after its own (mkcfmapp --resource). The caller sees to it
 * that no two have the same type and ID, 'cfrg' 0 and 'SIZE' -1 included. */
void ch_cfmapp_rsrc_with(const char *name, int library, uint32_t size_kb, uint16_t size_flags,
                         const ch_resource *extra, size_t n, ch_buf *rsrc);

/* name: the 'cfrg' member name, 1..31 ASCII bytes. library: an import library, without 'SIZE'.
 * size_kb: preferred and minimum partition in KiB; size_flags: the 'SIZE' flags word. */
void ch_cfmapp_rsrc(const char *name, int library, uint32_t size_kb, uint16_t size_flags, ch_buf *rsrc);

/* 0 when the program (data fork, resource fork) would never end at Shut Down: its 'SIZE' -1 says it takes
 * high-level events and it is not background only (which the Shut Down Helper does not ask), its data fork
 * is a PEF, and that does not import both AEInstallEventHandler and AEProcessAppleEvent. Else 1. It reads
 * the imports only: it cannot see whether every loop of the program passes the events on. */
int ch_cfmapp_answers_quit(const uint8_t *data, size_t data_len, const uint8_t *rsrc, size_t rsrc_len);

/* The 'srvr' 0 resource of a server in "Server Libraries" (Servers.h CreateServerDescriptor): create
 * options (1 reserves low memory, 2 privileged, 4 found by name, 8 started at start-up), the task's
 * name and options, its stack size in bytes (0: the default) and the server's name. */
typedef struct {
    uint32_t options;
    char task_name[4];
    uint32_t task_options;
    uint32_t stack_size;
    const char *server_name; /* 1..63 bytes */
} ch_server_info;

/* A server: an import library with 'cfrg' 0 and 'srvr' 0. */
void ch_cfmapp_server_rsrc(const char *name, const ch_server_info *server, ch_buf *rsrc);

#endif /* COPLANDHOST_CFMAPP_H */

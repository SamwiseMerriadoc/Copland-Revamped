/*
 * rsrc.h — libcoplandhost: classic Mac OS resource forks and MacBinary II (ADR-0009).
 * Mirrors tools/packaging/make_cfm_app.py resource_fork(), _crc_ccitt() and macbinary2().
 */
#ifndef COPLANDHOST_RSRC_H
#define COPLANDHOST_RSRC_H

#include "coplandhost/buf.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char type[4];
    int16_t id;
    const uint8_t *data;
    size_t len;
} ch_resource;

/* Resource fork holding the given resources (no names, attributes 0); types in first-seen order. */
void ch_rsrc_build(const ch_resource *res, size_t n, ch_buf *out);

/* CRC-16/XMODEM (CCITT polynomial 0x1021, initial value 0), as MacBinary II uses. */
uint16_t ch_crc_ccitt(const uint8_t *data, size_t len);

/* MacBinary II file: 128-byte header + data fork + resource fork, each padded to 128 bytes.
 * name: 1..31 bytes (stored as given); type/creator: 4 bytes each. Returns 0, or -1 on a bad name. */
int ch_macbinary2(const char *name, const char type[4], const char creator[4], const uint8_t *data, size_t dlen,
                  const uint8_t *rsrc, size_t rlen, ch_buf *out);

/* Reading a resource fork someone else wrote (WSS, ADR-0012; 2026-12-20). Every offset is checked
 * against len before it is used, so a malformed fork is reported, never read past.
 * ch_rsrc_get: resource (type, id) -> 1 with *data / *dlen set (pointing into fork), 0 when absent,
 * -1 when the fork is malformed. An empty fork (len 0) holds nothing: 0.
 * ch_rsrc_count: number of resources of a type (0 when absent), and their total data length in
 * *total (may be NULL); -1 when the fork is malformed. */
int ch_rsrc_get(const uint8_t *fork, size_t len, const char type[4], int16_t id, const uint8_t **data,
                size_t *dlen);
long ch_rsrc_count(const uint8_t *fork, size_t len, const char type[4], size_t *total);

#ifdef __cplusplus
}
#endif
#endif

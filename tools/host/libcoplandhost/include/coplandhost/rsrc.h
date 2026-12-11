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

#ifdef __cplusplus
}
#endif
#endif

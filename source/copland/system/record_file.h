/* ---------------------------------------------------------------------------------------------------
 * record_file.h: a small file of named records, shared by the InternetConfig library, the Internet
 * panel and the FontSync panel. Plain C99, no Toolbox types; the PowerPC programs and the host tests
 * compile the same text.
 *
 * Layout, big-endian: magic (4 bytes), version u16 (1), record count u16, seed u32; then the records,
 * one after the other: key length u8 (1..63), key bytes, attributes u16, data length u16, data.
 * The length of the file is exactly the sum of these parts; anything else is damaged.
 * Keys are compared without regard to the case of A to Z.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_RECORD_FILE_H
#define COPLAND_RECORD_FILE_H

#include <stddef.h>
#include <stdint.h>

enum {
    kRfHeaderBytes = 12,
    kRfVersion = 1,
    kRfMaxKey = 63,
    kRfMaxRecords = 0xFFFF,
    kRfMaxData = 0xFFFF,
    kRfRecordOverhead = 5 /* key length, attributes, data length */
};

/* What rf_check says of a file's bytes. */
enum {
    kRfOk,
    kRfNotOurs,      /* too short or another magic */
    kRfNewerVersion, /* ours, a version this code does not read */
    kRfDamaged       /* ours, but the records do not add up */
};

typedef struct {
    const uint8_t *key; /* key_len bytes, not ended by a NUL */
    int key_len;
    uint16_t attr;
    const uint8_t *data;
    int data_len;
} RfRecord;

static inline uint32_t rf_be16(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

static inline uint32_t rf_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static inline void rf_put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static inline void rf_put32(uint8_t *p, uint32_t v)
{
    rf_put16(p, v >> 16);
    rf_put16(p + 2, v);
}

static inline void rf_copy(uint8_t *out, const uint8_t *in, int n)
{
    for (int i = 0; i < n; i++)
        out[i] = in[i];
}

static inline int rf_count(const uint8_t *buf)
{
    return (int)rf_be16(buf + 6);
}

static inline uint32_t rf_seed(const uint8_t *buf)
{
    return rf_be32(buf + 8);
}

static inline void rf_set_seed(uint8_t *buf, uint32_t seed)
{
    rf_put32(buf + 8, seed);
}

/* Writes an empty file into buf; its length, or 0 if cap is too small. */
static inline int rf_init(uint8_t *buf, int cap, const char *magic, uint32_t seed)
{
    if (cap < kRfHeaderBytes)
        return 0;
    rf_copy(buf, (const uint8_t *)magic, 4);
    rf_put16(buf + 4, kRfVersion);
    rf_put16(buf + 6, 0);
    rf_set_seed(buf, seed);
    return kRfHeaderBytes;
}

/* The record at offset `at` of a buffer of len bytes: the offset after it, or -1 if it does not fit. */
static inline int rf_at(const uint8_t *buf, int len, int at, RfRecord *out)
{
    int key_len, data_len;
    if (at < 0 || at >= len)
        return -1;
    key_len = buf[at];
    if (key_len < 1 || key_len > kRfMaxKey || at + kRfRecordOverhead + key_len > len)
        return -1;
    data_len = (int)rf_be16(buf + at + 1 + key_len + 2);
    if (at + kRfRecordOverhead + key_len + data_len > len)
        return -1;
    if (out) {
        out->key = buf + at + 1;
        out->key_len = key_len;
        out->attr = (uint16_t)rf_be16(buf + at + 1 + key_len);
        out->data = buf + at + kRfRecordOverhead + key_len;
        out->data_len = data_len;
    }
    return at + kRfRecordOverhead + key_len + data_len;
}

static inline int rf_check(const uint8_t *buf, int len, const char *magic)
{
    int at = kRfHeaderBytes;
    if (len < kRfHeaderBytes || buf[0] != (uint8_t)magic[0] || buf[1] != (uint8_t)magic[1] ||
        buf[2] != (uint8_t)magic[2] || buf[3] != (uint8_t)magic[3])
        return kRfNotOurs;
    if (rf_be16(buf + 4) != kRfVersion)
        return kRfNewerVersion;
    for (int i = rf_count(buf); i > 0; i--) {
        at = rf_at(buf, len, at, 0);
        if (at < 0)
            return kRfDamaged;
    }
    return at == len ? kRfOk : kRfDamaged;
}

/* Record `index` (from 0) of a checked buffer. 1 if there is one; offset: where it starts. */
static inline int rf_get(const uint8_t *buf, int len, int index, RfRecord *out, int *offset)
{
    int at = kRfHeaderBytes;
    if (index < 0 || index >= rf_count(buf))
        return 0;
    while (index-- > 0) {
        at = rf_at(buf, len, at, 0);
        if (at < 0)
            return 0;
    }
    if (offset)
        *offset = at;
    return rf_at(buf, len, at, out) >= 0;
}

static inline int rf_lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

static inline int rf_same_key(const uint8_t *a, int na, const uint8_t *b, int nb)
{
    if (na != nb)
        return 0;
    for (int i = 0; i < na; i++)
        if (rf_lower(a[i]) != rf_lower(b[i]))
            return 0;
    return 1;
}

/* The index of the record with that key, or -1. */
static inline int rf_find(const uint8_t *buf, int len, const uint8_t *key, int key_len, RfRecord *out)
{
    int at = kRfHeaderBytes;
    for (int i = 0; i < rf_count(buf); i++) {
        RfRecord r;
        at = rf_at(buf, len, at, &r);
        if (at < 0)
            break;
        if (rf_same_key(r.key, r.key_len, key, key_len)) {
            if (out)
                *out = r;
            return i;
        }
    }
    return -1;
}

/* Removes record `index`; 1 if there was one. */
static inline int rf_remove(uint8_t *buf, int *len, int index)
{
    RfRecord r;
    int at, end;
    if (!rf_get(buf, *len, index, &r, &at))
        return 0;
    end = rf_at(buf, *len, at, 0);
    for (int i = end; i < *len; i++)
        buf[at + i - end] = buf[i];
    *len -= end - at;
    rf_put16(buf + 6, (uint32_t)rf_count(buf) - 1u);
    return 1;
}

/* Adds a record at the end, whether or not the key is there; 1 if there was room. */
static inline int rf_append(uint8_t *buf, int *len, int cap, const uint8_t *key, int key_len, uint16_t attr,
                            const uint8_t *data, int data_len)
{
    int need = kRfRecordOverhead + key_len + data_len, at = *len;
    if (at < kRfHeaderBytes || at > cap || key_len < 1 || key_len > kRfMaxKey || data_len < 0 || data_len > kRfMaxData ||
        need > cap - at || rf_count(buf) >= kRfMaxRecords)
        return 0;
    buf[at] = (uint8_t)key_len;
    rf_copy(buf + at + 1, key, key_len);
    rf_put16(buf + at + 1 + key_len, attr);
    rf_put16(buf + at + 3 + key_len, (uint32_t)data_len);
    rf_copy(buf + at + kRfRecordOverhead + key_len, data, data_len);
    *len = at + need;
    rf_put16(buf + 6, (uint32_t)rf_count(buf) + 1u);
    return 1;
}

/* Sets the record of that key (replacing it or adding one). 1 if there was room; else nothing changed.
 * `data` must not point into buf. */
static inline int rf_set(uint8_t *buf, int *len, int cap, const uint8_t *key, int key_len, uint16_t attr,
                         const uint8_t *data, int data_len)
{
    RfRecord old;
    int index = rf_find(buf, *len, key, key_len, &old);
    int freed = index < 0 ? 0 : kRfRecordOverhead + old.key_len + old.data_len;
    if (key_len < 1 || key_len > kRfMaxKey || data_len < 0 || data_len > kRfMaxData ||
        *len - freed + kRfRecordOverhead + key_len + data_len > cap)
        return 0;
    if (index >= 0)
        (void)rf_remove(buf, len, index);
    return rf_append(buf, len, cap, key, key_len, attr, data, data_len);
}

#endif /* COPLAND_RECORD_FILE_H */

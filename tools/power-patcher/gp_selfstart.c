/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * gp_selfstart.c — see gp_selfstart.h.
 */
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gp_selfstart.h"
#include "sha256.h"

#define BLK 512
#define LOADER_BLOCKS 2  /* the loader's partition */
#define DRIVER_BLOCKS 74 /* the 4.3 driver's partition, as Apple's disks have it */

static uint32_t be32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static void put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}
static void put16(unsigned char *p, uint16_t v)
{
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
}

size_t gp_ss_forth_text(const unsigned char *in, size_t n, unsigned char *out, int *has_load_base,
                        uint32_t *load_base)
{
    static const char BASE[] = "\\ load-base=";
    size_t i = 0, o = 0;
    int lines = 0;
    *has_load_base = 0;
    *load_base = 0;
    while (i < n) {
        size_t e = i, len;
        while (e < n && in[e] != '\n')
            e++;
        len = e - i;
        if (len && in[i + len - 1] == '\r')
            len--;
        if (len > sizeof BASE - 1 && memcmp(in + i, BASE, sizeof BASE - 1) == 0) {
            char num[24];
            size_t k = len - (sizeof BASE - 1);
            if (k >= sizeof num)
                k = sizeof num - 1;
            memcpy(num, in + i + sizeof BASE - 1, k);
            num[k] = 0;
            *has_load_base = 1;
            *load_base = (uint32_t)strtoul(num, NULL, 0);
        } else if (!(len >= 2 && in[i] == '\\' && in[i + 1] == ' ')) {
            if (lines++)
                out[o++] = '\r';
            memcpy(out + o, in + i, len);
            o += len;
        }
        i = e + 1;
    }
    return o;
}

int gp_ss_boot2(const unsigned char *code, size_t code_n, const gp_ss_set sets[2], unsigned char **out,
                size_t *outn, char *why, size_t whyn)
{
    size_t texts = 0, at = 2 * 32, total;
    unsigned char *b, *h, *t;
    int i, k;
    if (code_n & 1) {
        snprintf(why, whyn, "the start program has an odd length");
        return -1;
    }
    for (i = 0; i < 2; i++) {
        long nv = sets[i].nvramrc_len, bc = sets[i].boot_command_len;
        long need = (nv > 0 ? nv : 0) + (bc > 0 ? bc : 0);
        if (need > GP_SS_HEAP) {
            snprintf(why, whyn, "the start settings need %ld bytes, Open Firmware's settings memory has %d",
                     need, GP_SS_HEAP);
            return -1;
        }
        texts += (size_t)need;
    }
    total = code_n + at + texts + (texts & 1);
    if (!(b = calloc(1, total))) {
        snprintf(why, whyn, "not enough memory");
        return -1;
    }
    memcpy(b, code, code_n);
    h = b + code_n;
    t = h + at;
    texts = 0;
    for (i = 0; i < 2; i++, h += 32) {
        const gp_ss_set *s = &sets[i];
        put32(h, s->mask);
        put32(h + 4, s->value);
        put32(h + 8, s->has_load_base ? 1 : 0);
        put32(h + 12, s->has_load_base ? s->load_base : 0);
        for (k = 0; k < 2; k++) {
            const unsigned char *p = k ? s->boot_command : s->nvramrc;
            long len = k ? s->boot_command_len : s->nvramrc_len;
            put32(h + 16 + 8 * k, len < 0 ? 0 : (uint32_t)(at + texts));
            put32(h + 20 + 8 * k, (uint32_t)len);
            if (len > 0) {
                memcpy(t + texts, p, (size_t)len);
                texts += (size_t)len;
            }
        }
    }
    *out = b;
    *outn = total;
    return 0;
}

int gp_ss_check_code(const unsigned char *p, size_t n, const char *sha256, int local_files)
{
    char hex[65];
    sha256_hex(p, n, hex);
    if (strcmp(hex, sha256) == 0)
        return 0;
    return local_files ? 1 : -1;
}

uint16_t gp_ss_boot_checksum(const unsigned char *p, size_t n)
{
    uint32_t s = 0;
    size_t i;
    for (i = 0; i < n; i++) {
        s = (s + p[i]) & 0xFFFF;
        s = (s << 1 | s >> 15) & 0xFFFF;
    }
    return (uint16_t)(s ? s : 0xFFFF);
}

/* An Apple_Driver43 partition map entry; the caller sets the start and the number of entries. */
static void driver_entry(unsigned char e[BLK], uint32_t count, uint32_t status, const unsigned char *drv,
                         uint32_t bootsize)
{
    memset(e, 0, BLK);
    e[0] = 'P';
    e[1] = 'M';
    put32(e + 12, count);
    memcpy(e + 16, "Macintosh", 9);
    memcpy(e + 48, "Apple_Driver43", 14);
    put32(e + 84, count); /* pmDataCnt */
    put32(e + 88, status);
    put32(e + 96, bootsize);
    put32(e + 116, gp_ss_boot_checksum(drv, bootsize));
    memcpy(e + 120, "68000", 5);
}

int gp_ss_add_drivers(const char *img, const unsigned char *loader, size_t loader_n,
                      const unsigned char *mdvr, size_t mdvr_n, uint32_t *loader_at, uint32_t *mdvr_at,
                      char *why, size_t whyn)
{
    unsigned char hd[64 * BLK], ent[2][BLK], *part = NULL;
    uint32_t size = (uint32_t)((mdvr_n + BLK - 1) / BLK) * BLK, cur, start[2];
    FILE *f = NULL;
    int rc = -1, n = 0, i;
    off_t end;

    if (loader_n == 0 || loader_n > LOADER_BLOCKS * BLK || mdvr_n < 0x1A || size > DRIVER_BLOCKS * BLK ||
        be32(mdvr + 0x16) != 0) {
        snprintf(why, whyn, "the loader or the disk driver is not as expected");
        return -1;
    }
    if (!(part = calloc(1, (LOADER_BLOCKS + DRIVER_BLOCKS) * BLK))) {
        snprintf(why, whyn, "not enough memory");
        return -1;
    }
    memcpy(part, loader, loader_n);
    memcpy(part + LOADER_BLOCKS * BLK, mdvr, mdvr_n);
    put32(part + LOADER_BLOCKS * BLK + 0x16, size); /* as Drive Setup writes it */

    driver_entry(ent[0], LOADER_BLOCKS, 0x17F, part, (uint32_t)loader_n);
    driver_entry(ent[1], DRIVER_BLOCKS, 0x37F, part + LOADER_BLOCKS * BLK, size);
    put32(ent[1] + 136, 0x00010600); /* pmPad: what Drive Setup records for its own driver */
    put32(ent[1] + 144, 1);
    put16(ent[1] + 148, 7);
    ent[1][153] = 1;

    if (!(f = fopen(img, "r+b")) || fread(hd, 1, sizeof hd, f) != sizeof hd || hd[0] != 'E' || hd[1] != 'R' ||
        hd[2] != 2 || hd[3] != 0 || fseeko(f, 0, SEEK_END) != 0 || (end = ftello(f)) <= 0 || end % BLK) {
        snprintf(why, whyn, "cannot read the disk image, or it has no driver map");
        goto out;
    }
    cur = (uint32_t)(end / BLK);
    while (n < 63 && hd[(n + 1) * BLK] == 'P' && hd[(n + 1) * BLK + 1] == 'M') {
        if (strncmp((const char *)hd + (n + 1) * BLK + 48, "Apple_Driver43", 32) == 0) {
            snprintf(why, whyn, "the disk image already has a driver partition");
            goto out;
        }
        n++;
    }
    if (n == 0 || n > 61) {
        snprintf(why, whyn, "the partition map is not as expected");
        goto out;
    }
    start[0] = cur;
    start[1] = cur + LOADER_BLOCKS;
    cur += LOADER_BLOCKS + DRIVER_BLOCKS;
    if (fwrite(part, BLK, LOADER_BLOCKS + DRIVER_BLOCKS, f) != LOADER_BLOCKS + DRIVER_BLOCKS) {
        snprintf(why, whyn, "cannot write the driver partitions");
        goto out;
    }
    for (i = 0; i < 2; i++) {
        put32(ent[i] + 8, start[i]);
        memcpy(hd + (n + 1 + i) * BLK, ent[i], BLK);
    }
    for (i = 1; i <= n + 2; i++)
        put32(hd + i * BLK + 4, (uint32_t)(n + 2));
    /* block 0: size of the disk and the two drivers (first block, size in blocks, system type) */
    put32(hd + 4, cur);
    put16(hd + 16, 2);
    memset(hd + 18, 0, BLK - 18);
    put32(hd + 18, start[0]);
    put16(hd + 22, LOADER_BLOCKS);
    put16(hd + 24, 1); /* the type the ROM loads */
    put32(hd + 26, start[1]);
    put16(hd + 30, (uint16_t)(size / BLK));
    put16(hd + 32, 0xFFFF); /* the type our loader loads */
    if (fseeko(f, 0, SEEK_SET) != 0 || fwrite(hd, 1, sizeof hd, f) != sizeof hd) {
        snprintf(why, whyn, "cannot write the partition map");
        goto out;
    }
    if (loader_at)
        *loader_at = start[0];
    if (mdvr_at)
        *mdvr_at = start[1];
    rc = 0;
out:
    free(part);
    if (f && fclose(f) != 0 && rc == 0) {
        snprintf(why, whyn, "cannot write the disk image");
        rc = -1;
    }
    return rc;
}

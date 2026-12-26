/*
 * pc_partition.h: reads a PC (MBR) partition table. Read only: nothing here writes, and nothing that uses it
 * does (the partitioning plug-in BSPCPar imports no write call).
 *
 * Plain C99, no Toolbox types: BSPCPar and the host test compile the same text.
 *
 * A table is accepted only when everything in it makes sense; otherwise the disk is left as it is (certainty 0):
 *  - 0x55 0xAA at bytes 510 and 511 of sector 0, and each of the four status bytes 0x00 or 0x80;
 *  - at least one entry in use, none of type 0xEE (GPT: left for a later reader);
 *  - every entry in use starts at sector 1 or later, has a length, ends inside the disk and overlaps no other;
 *  - the disk does not look like an Apple one ("ER" or "LK" in sector 0, "PM" in sector 1, an HFS or HFS Plus
 *    volume header in sector 2), so that a disk with an Apple map or a bare Mac volume is never claimed.
 * Extended partitions are followed to at most PCP_MAX_DEPTH records, 28 logical partitions, and never back to a
 * record already read. A damaged record ends the chain: what was read before it stays.
 */
#ifndef COPLAND_PC_PARTITION_H
#define COPLAND_PC_PARTITION_H

#include <stdint.h>

enum {
    PCP_SECTOR = 512,
    PCP_MAX = 32,       /* partitions kept */
    PCP_MAX_LOGICAL = 28,
    PCP_MAX_DEPTH = 64, /* extended boot records read */
    PCP_CERTAINTY = 2   /* BSApplePar answers 4 for a valid Apple map */
};

typedef struct {
    uint32_t start; /* first sector on the disk */
    uint32_t len;   /* sectors */
    uint8_t type;   /* the type byte of its entry */
} PcpPart;

/* Reads one sector of the disk into buf (512 bytes); 0 = done. */
typedef int (*PcpRead)(void *ctx, uint32_t sector, uint8_t *buf);

static inline uint32_t pcp_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline int pcp_is_extended(uint8_t type)
{
    return type == 0x05 || type == 0x0F || type == 0x85;
}

static inline int pcp_signed(const uint8_t *sector)
{
    return sector[510] == 0x55 && sector[511] == 0xAA;
}

/* The name of a type byte, as the partition's type name (31 characters at most). */
static inline const char *pcp_type_name(uint8_t type)
{
    switch (type) {
    case 0x01: return "DOS_FAT_12";
    case 0x04: case 0x06: case 0x0E: case 0x14: case 0x16: case 0x1E: return "DOS_FAT_16";
    case 0x0B: case 0x0C: case 0x1B: case 0x1C: return "DOS_FAT_32";
    case 0x07: case 0x17: return "Windows_NTFS";
    case 0x82: return "Linux_swap";
    case 0x83: return "Linux";
    default: return "Unknown";
    }
}

/* [a, a+al) and [b, b+bl) overlap; no sum wraps (every caller has checked both ends against the disk). */
static inline int pcp_overlap(uint32_t a, uint32_t al, uint32_t b, uint32_t bl)
{
    return a < b + bl && b < a + al;
}

/* start >= 1, len >= 1 and start + len <= disk, without a sum that could wrap. */
static inline int pcp_inside(uint32_t start, uint32_t len, uint32_t disk)
{
    return start >= 1 && len >= 1 && start < disk && len <= disk - start;
}

static inline int pcp_add(PcpPart *parts, int *n, uint32_t start, uint32_t len, uint8_t type)
{
    int i;
    if (*n >= PCP_MAX)
        return 0;
    for (i = 0; i < *n; i++) {
        if (pcp_overlap(start, len, parts[i].start, parts[i].len))
            return 0;
    }
    parts[*n].start = start;
    parts[*n].len = len;
    parts[*n].type = type;
    (*n)++;
    return 1;
}

/* The logical partitions of the extended partition [base, base+size). sector: 512 bytes of work space. */
static inline void pcp_extended(PcpRead read, void *ctx, uint32_t base, uint32_t size, PcpPart *parts, int *n,
                                uint8_t *sector)
{
    uint32_t seen[PCP_MAX_DEPTH];
    uint32_t ebr = base;
    int depth, logical = 0, i;

    for (depth = 0; depth < PCP_MAX_DEPTH; depth++) {
        const uint8_t *first, *next;
        uint32_t rel, len, link;

        for (i = 0; i < depth; i++) {
            if (seen[i] == ebr)
                return; /* a chain that runs in a circle */
        }
        seen[depth] = ebr;
        if (read(ctx, ebr, sector) != 0 || !pcp_signed(sector))
            return;
        first = sector + 446;
        next = sector + 462;
        if (first[4] != 0 && !pcp_is_extended(first[4])) {
            rel = pcp_le32(first + 8);
            len = pcp_le32(first + 12);
            /* a logical partition starts behind its record and ends inside the extended partition */
            if (rel < 1 || rel >= size - (ebr - base) || len < 1 || len > size - (ebr - base) - rel)
                return;
            if (logical >= PCP_MAX_LOGICAL || !pcp_add(parts, n, ebr + rel, len, first[4]))
                return;
            logical++;
        }
        link = pcp_le32(next + 8);
        if (!pcp_is_extended(next[4]) || link < 1 || link >= size)
            return;
        ebr = base + link;
    }
}

/* 1 if sector 0, 1 or 2 show an Apple disk. */
static inline int pcp_apple_like(PcpRead read, void *ctx, uint32_t disk, uint8_t *sector)
{
    if (read(ctx, 0, sector) != 0)
        return 1;
    if ((sector[0] == 'E' && sector[1] == 'R') || (sector[0] == 'L' && sector[1] == 'K'))
        return 1;
    if (disk > 1) {
        if (read(ctx, 1, sector) != 0 || (sector[0] == 'P' && sector[1] == 'M'))
            return 1;
    }
    if (disk > 2) {
        if (read(ctx, 2, sector) != 0 || (sector[0] == 'B' && sector[1] == 'D') ||
            (sector[0] == 'H' && (sector[1] == '+' || sector[1] == 'X')))
            return 1;
    }
    return 0;
}

/* Reads the table of a disk of `disk` sectors. parts[PCP_MAX]; *count partitions; sector: 512 bytes of work
 * space. Returns PCP_CERTAINTY when the disk has a table that is accepted, else 0 (and *count 0). */
static inline int pcp_scan(PcpRead read, void *ctx, uint32_t disk, PcpPart *parts, int *count, uint8_t *sector)
{
    uint32_t start[4], len[4];
    uint8_t type[4];
    int i, j, used = 0;

    *count = 0;
    if (disk < 2 || pcp_apple_like(read, ctx, disk, sector) || read(ctx, 0, sector) != 0 || !pcp_signed(sector))
        return 0;
    for (i = 0; i < 4; i++) {
        const uint8_t *e = sector + 446 + 16 * i;
        if (e[0] != 0x00 && e[0] != 0x80)
            return 0;
        type[i] = e[4];
        start[i] = pcp_le32(e + 8);
        len[i] = pcp_le32(e + 12);
        if (type[i] == 0xEE)
            return 0;
        if (type[i] != 0) {
            if (!pcp_inside(start[i], len[i], disk))
                return 0;
            used++;
            for (j = 0; j < i; j++) {
                if (type[j] != 0 && pcp_overlap(start[i], len[i], start[j], len[j]))
                    return 0;
            }
        }
    }
    if (used == 0)
        return 0;
    for (i = 0; i < 4; i++) {
        if (type[i] != 0 && !pcp_is_extended(type[i]))
            (void)pcp_add(parts, count, start[i], len[i], type[i]);
    }
    for (i = 0; i < 4; i++) {
        if (pcp_is_extended(type[i]))
            pcp_extended(read, ctx, start[i], len[i], parts, count, sector);
    }
    return PCP_CERTAINTY;
}

#endif /* COPLAND_PC_PARTITION_H */

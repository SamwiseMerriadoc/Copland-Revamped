/*
 * pcdisk.h: builds small disk images with PC (MBR) partition tables, good and damaged, in memory. Used by
 * mkpcdisk (files for the live tests) and by the host test of BSPCPar/BSPCSubStore. Plain C99.
 * The partitions hold no file system: nothing mounts them.
 */
#ifndef COPLAND_PCDISK_H
#define COPLAND_PCDISK_H

#include <stdint.h>
#include <string.h>

enum { PCD_SECTOR = 512, PCD_SECTORS = 16384 }; /* 8 MB */

enum PcdKind {
    PCD_FAT,      /* one FAT32 primary */
    PCD_MIX,      /* FAT32 primary, extended partition with two logicals */
    PCD_FOUR,     /* four primaries */
    PCD_LOOP,     /* an extended chain that points back to itself */
    PCD_SELF,     /* the second record points back to the first */
    PCD_BEYOND,   /* an entry that ends past the end of the disk */
    PCD_WRAP,     /* an entry whose start + length wraps around 32 bits */
    PCD_OVERLAP,  /* two entries over the same sectors */
    PCD_GPT,      /* the protective entry of a GPT disk */
    PCD_BOOT_FAT, /* a FAT boot sector without a table */
    PCD_HYBRID,   /* an Apple map with a PC table in block 0 */
    PCD_HFS_BARE, /* a bare Mac volume that carries 0x55AA */
    PCD_EMPTY,    /* 0x55AA and four empty entries */
    PCD_BADLOG,   /* an extended partition with one good and one damaged logical */
    PCD_MAC,      /* one Mac (type 0xAF) partition that begins like an HFS volume */
    PCD_LONG,     /* a chain of 40 logicals: only the first 28 are kept */
    PCD_DEEP,     /* a chain of 70 records; the only logical, at its end, is not reached */
    PCD_KINDS
};

static const char *const pcd_names[PCD_KINDS] = {
    "fat", "mix", "four", "loop", "self", "beyond", "wrap", "overlap", "gpt", "bootfat", "hybrid", "hfsbare",
    "empty", "badlogical", "mac", "long", "deep"
};

static inline void pcd_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static inline uint8_t *pcd_at(uint8_t *img, uint32_t sector)
{
    return img + (size_t)sector * PCD_SECTOR;
}

/* Entry i of the table in sector `at`, with the signature. */
static inline void pcd_entry(uint8_t *img, uint32_t at, int i, uint8_t type, uint32_t start, uint32_t len)
{
    uint8_t *s = pcd_at(img, at), *e = s + 446 + 16 * i;

    e[4] = type;
    pcd_le32(e + 8, start);
    pcd_le32(e + 12, len);
    s[510] = 0x55;
    s[511] = 0xAA;
}

/* img: PCD_SECTORS * PCD_SECTOR bytes. */
static inline void pcd_build(uint8_t *img, enum PcdKind kind)
{
    memset(img, 0, (size_t)PCD_SECTORS * PCD_SECTOR);
    switch (kind) {
    case PCD_FAT:
        pcd_entry(img, 0, 0, 0x0C, 63, 8000);
        break;
    case PCD_MIX:
    case PCD_BADLOG:
    case PCD_LOOP:
    case PCD_SELF:
        pcd_entry(img, 0, 0, 0x0C, 63, 4000);
        pcd_entry(img, 0, 1, 0x05, 8192, 8000);
        pcd_entry(img, 8192, 0, 0x06, 63, 2000); /* logical 1 at 8255 */
        if (kind == PCD_LOOP) {
            pcd_entry(img, 8192, 1, 0x05, 0, 0); /* a link of 0: back to the first record */
        } else {
            pcd_entry(img, 8192, 1, 0x05, 4096, 3000);
            pcd_entry(img, 12288, 0, 0x83, 63, kind == PCD_BADLOG ? 100000u : 1500u);
            if (kind == PCD_SELF)
                pcd_entry(img, 12288, 1, 0x05, 4096, 3000); /* to itself */
        }
        break;
    case PCD_FOUR:
        pcd_entry(img, 0, 0, 0x01, 63, 1000);
        pcd_entry(img, 0, 1, 0x07, 1100, 1000);
        pcd_entry(img, 0, 2, 0x82, 2200, 1000);
        pcd_entry(img, 0, 3, 0x42, 3300, 1000);
        break;
    case PCD_BEYOND:
        pcd_entry(img, 0, 0, 0x0C, 63, 8000);
        pcd_entry(img, 0, 1, 0x0C, 9000, PCD_SECTORS);
        break;
    case PCD_WRAP:
        pcd_entry(img, 0, 0, 0x0C, 0xFFFFFF00u, 0x200u);
        break;
    case PCD_OVERLAP:
        pcd_entry(img, 0, 0, 0x0C, 63, 8000);
        pcd_entry(img, 0, 1, 0x06, 4000, 1000);
        break;
    case PCD_GPT:
        pcd_entry(img, 0, 0, 0xEE, 1, PCD_SECTORS - 1u);
        break;
    case PCD_BOOT_FAT: {
        static const uint8_t jump[3] = { 0xEB, 0x3C, 0x90 };
        memcpy(img, jump, 3);
        memcpy(img + 3, "MSDOS5.0", 8);
        memset(img + 446, 0xF6, 64); /* boot code where a table would be */
        img[510] = 0x55;
        img[511] = 0xAA;
        break;
    }
    case PCD_HYBRID:
        pcd_entry(img, 0, 0, 0x0C, 63, 8000);
        img[0] = 'E';
        img[1] = 'R';
        img[PCD_SECTOR] = 'P';
        img[PCD_SECTOR + 1] = 'M';
        break;
    case PCD_HFS_BARE:
        pcd_entry(img, 0, 0, 0x0C, 63, 8000);
        img[2 * PCD_SECTOR] = 'B';
        img[2 * PCD_SECTOR + 1] = 'D';
        break;
    case PCD_MAC:
        pcd_entry(img, 0, 0, 0xAF, 63, 8000);
        pcd_at(img, 65)[0] = 'B';
        pcd_at(img, 65)[1] = 'D';
        break;
    case PCD_LONG:
    case PCD_DEEP: {
        uint32_t n = kind == PCD_LONG ? 40u : 70u, k;
        pcd_entry(img, 0, 0, 0x0C, 63, 1000);
        pcd_entry(img, 0, 1, 0x0F, 2048, 14000);
        for (k = 0; k < n; k++) {
            uint32_t at = 2048u + k * 100u;
            if (kind == PCD_LONG || k == n - 1u)
                pcd_entry(img, at, 0, 0x0B, 1, 50);
            else
                pcd_entry(img, at, 0, 0, 0, 0);
            if (k + 1u < n)
                pcd_entry(img, at, 1, 0x05, (k + 1u) * 100u, 100);
        }
        break;
    }
    case PCD_EMPTY:
        img[510] = 0x55;
        img[511] = 0xAA;
        break;
    default:
        break;
    }
}

#endif /* COPLAND_PCDISK_H */

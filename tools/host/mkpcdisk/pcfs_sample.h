/*
 * pcfs_sample.h: the sample tree written by mkpcdisk and by the host tests (names that need every naming rule,
 * an AppleDouble partner, an empty file, a folder with enough files for several catalog levels), the images
 * made from it and the ways to damage them. Plain C99, no C library beyond memset, memcpy and strlen.
 */
#ifndef COPLAND_PCFS_SAMPLE_H
#define COPLAND_PCFS_SAMPLE_H

#include "pcfs_image.h"

enum { PFS_SAMPLE_MANY = 120, PFS_SAMPLE_BIG = 300000 };

typedef struct {
    pfs_item item[PFS_MAX_ITEMS];
    uint32_t n;
    char many[PFS_SAMPLE_MANY][16];
    uint8_t sidecar[26 + 24 + 32 + 700];
} pfs_tree;

static inline int pfs_add(pfs_tree *t, int parent, const char *name, uint32_t size, uint32_t flags)
{
    pfs_item *it = &t->item[t->n];

    it->parent = parent;
    it->name = name;
    it->size = size;
    it->seed = t->n + 1u;
    it->data = NULL;
    it->flags = flags;
    return (int)t->n++;
}

/* An AppleDouble file: Finder information (TEXT, MSWD) and a resource fork of 700 bytes (seed 200). */
static inline uint32_t pfs_appledouble(uint8_t *d)
{
    uint32_t i;

    memset(d, 0, 26 + 24 + 32 + 700);
    pfs_be32(d, 0x00051607u);
    pfs_be32(d + 4, 0x00020000u);
    pfs_be16(d + 24, 2);
    pfs_be32(d + 26, 9);
    pfs_be32(d + 30, 50);
    pfs_be32(d + 34, 32);
    pfs_be32(d + 38, 2);
    pfs_be32(d + 42, 82);
    pfs_be32(d + 46, 700);
    memcpy(d + 50, "TEXTMSWD", 8);
    for (i = 0; i < 700; i++)
        d[82 + i] = pfs_byte(200, i);
    return 26 + 24 + 32 + 700;
}

static inline void pfs_sample(pfs_tree *t)
{
    int sub, deep, many;
    uint32_t i;

    t->n = 0;
    pfs_add(t, -1, "HELLO.TXT", 1234, 0);
    pfs_add(t, -1, "readme.txt", 77, 0);
    pfs_add(t, -1, "A long file name for testing.jpeg", 5000, 0);
    pfs_add(t, -1, "\xC3\x9C" "ber Stra\xC3\x9F" "e.txt", 600, 0);          /* Uber Strasse, in Mac Roman */
    pfs_add(t, -1, "e\xCC\x81t\xCC\x81.txt", 10, 0);                        /* decomposed accents */
    pfs_add(t, -1, "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E.txt", 11, 0);      /* not in Mac Roman */
    pfs_add(t, -1, "The quarterly report of the year - draft one.txt", 12, 0);
    pfs_add(t, -1, "The quarterly report of the year - draft two.txt", 13, 0);
    pfs_add(t, -1, "a:b.txt", 14, 0);
    pfs_add(t, -1, "a-b.txt", 15, 0);                                       /* the same Mac name */
    pfs_add(t, -1, "empty.dat", 0, 0);
    pfs_add(t, -1, "big.bin", PFS_SAMPLE_BIG, 0);
    pfs_add(t, -1, "secret.txt", 100, PFS_F_HIDDEN);
    pfs_add(t, -1, "`grave", 16, 0);
    pfs_add(t, -1, "{brace", 17, 0);
    pfs_add(t, -1, "\xC3\x84pfel", 18, 0);
    i = (uint32_t)pfs_add(t, -1, "._HELLO.TXT", pfs_appledouble(t->sidecar), 0);
    t->item[i].data = t->sidecar;
    pfs_add(t, -1, "._readme.txt", 40, 0);                                  /* not AppleDouble: stays */
    pfs_add(t, -1, "._orphan", 41, 0);
    sub = pfs_add(t, -1, "Sub Folder", 0, PFS_F_DIR);
    pfs_add(t, sub, "inside.txt", 3000, 0);
    deep = pfs_add(t, sub, "Deeper", 0, PFS_F_DIR);
    deep = pfs_add(t, deep, "Deepest", 0, PFS_F_DIR);
    pfs_add(t, deep, "bottom.bin", 9000, 0);
    pfs_add(t, -1, "Empty Folder", 0, PFS_F_DIR);
    many = pfs_add(t, -1, "Many", 0, PFS_F_DIR);
    for (i = 0; i < PFS_SAMPLE_MANY; i++) {
        char *s = t->many[i];
        memcpy(s, "file000.dat", 12);
        s[4] = (char)('0' + i / 100u);
        s[5] = (char)('0' + i / 10u % 10u);
        s[6] = (char)('0' + i % 10u);
        pfs_add(t, many, s, 20u + i, 0);
    }
}

/* ---- the images ------------------------------------------------------------------------------------- */

enum pfs_kind { PFS_FAT12, PFS_FAT16, PFS_FAT32, PFS_ISO, PFS_JOLIET, PFS_JOLIET_MULTI, PFS_KINDS };

static const char *const pfs_kind_name[PFS_KINDS] = { "fat12", "fat16", "fat32", "iso", "joliet", "multiextent" };

enum { PFS_IMAGE_MAX = 36 * 1024 * 1024 };

/* img holds PFS_IMAGE_MAX bytes. Returns the image's size, 0 on failure. */
static inline uint32_t pfs_make(uint8_t *img, enum pfs_kind k, const pfs_tree *t, pfs_layout *l)
{
    pfs_fat_opt f = { 12, 4, 4000, 3, "SAMPLE12", 0 };
    pfs_iso_opt o = { 0, 0, "SAMPLEISO" };

    switch (k) {
    case PFS_FAT16:
        f.type = 16;
        f.spc = 2;
        f.sectors = 16384;
        f.label = "SAMPLE16";
        return pfs_build_fat(img, &f, t->item, t->n, l);
    case PFS_FAT32:
        f.type = 32;
        f.spc = 1;
        f.sectors = 68000;
        f.label = "SAMPLE32";
        return pfs_build_fat(img, &f, t->item, t->n, l);
    case PFS_FAT12:
        return pfs_build_fat(img, &f, t->item, t->n, l);
    case PFS_JOLIET:
        o.joliet = 1;
        o.label = "SampleCD";
        return pfs_build_iso(img, PFS_IMAGE_MAX, &o, t->item, t->n, l);
    case PFS_JOLIET_MULTI:
        o.joliet = 1;
        o.max_extent = 8192;
        o.label = "MultiCD";
        return pfs_build_iso(img, PFS_IMAGE_MAX, &o, t->item, t->n, l);
    default:
        return pfs_build_iso(img, PFS_IMAGE_MAX, &o, t->item, t->n, l);
    }
}

/* ---- damage ----------------------------------------------------------------------------------------- */

enum pfs_damage_kind {
    PFS_LOOP,      /* the chain of big.bin runs back into itself */
    PFS_SHORT,     /* the chain of big.bin ends after two clusters */
    PFS_LONG,      /* big.bin says 100 bytes and keeps its chain */
    PFS_SIZE,      /* a size far beyond the disk */
    PFS_CROSS,     /* two files with one chain */
    PFS_DIRLOOP,   /* a folder that contains the root (or itself) */
    PFS_OUTSIDE,   /* an entry that points outside the volume */
    PFS_DIRCHAIN,  /* a folder's chain that points to itself */
    PFS_LFNSUM,    /* a long name with a wrong checksum */
    PFS_BPB_BPS,   /* 0 bytes per sector */
    PFS_BPB_SPC,   /* 3 sectors per cluster */
    PFS_BPB_FATS,  /* no FAT */
    PFS_BPB_HUGE,  /* a volume of 4 G sectors */
    PFS_BPB_FATSZ, /* a FAT too small for the clusters */
    PFS_BPB_ROOT,  /* FAT32 root cluster outside, or a root folder larger than the disk */
    PFS_TRUNCATED, /* the image ends in the middle of the data */
    PFS_DAMAGE_KINDS
};

static const char *const pfs_damage_name[PFS_DAMAGE_KINDS] = {
    "loop", "shortchain", "longchain", "hugesize", "crosslink", "dirloop", "outside", "dirchain", "lfnsum",
    "bpb-bps", "bpb-spc", "bpb-fats", "bpb-huge", "bpb-fatsz", "bpb-root", "truncated"
};

static inline int pfs_find(const pfs_tree *t, const char *name)
{
    uint32_t i;

    for (i = 0; i < t->n; i++)
        if (strlen(t->item[i].name) == strlen(name) && memcmp(t->item[i].name, name, strlen(name)) == 0)
            return (int)i;
    return 0;
}

/* Damages a FAT image made by pfs_make; returns its (possibly smaller) size. */
static inline uint32_t pfs_damage_fat(uint8_t *img, enum pfs_damage_kind k, const pfs_tree *t, pfs_layout *l)
{
    int big = pfs_find(t, "big.bin"), sub = pfs_find(t, "Sub Folder"), lfn = pfs_find(t, "Empty Folder");
    pfs_fat f;
    uint32_t c, i;
    uint8_t *e = img + l->entry_offset[big];

    f.img = img;
    f.l = l;
    f.type = l->fat_type;
    f.stride = 1;
    f.pass = 0;
    f.next = 2;
    f.clus_bytes = l->spc * 512u;
    c = l->first_cluster[big];
    switch (k) {
    case PFS_LOOP:
        pfs_fat_set(&f, pfs_fat_get(&f, pfs_fat_get(&f, c)), c);
        break;
    case PFS_SHORT:
        pfs_fat_set(&f, pfs_fat_get(&f, c), 0x0FFFFFFFu);
        break;
    case PFS_LONG:
        pfs_le32(e + 28, 100);
        break;
    case PFS_SIZE:
        pfs_le32(e + 28, 0xFFFFFFF0u);
        e = img + l->entry_offset[pfs_find(t, "readme.txt")];
        pfs_le32(e + 28, 0x7FFFFFFFu);
        break;
    case PFS_CROSS:
        e = img + l->entry_offset[pfs_find(t, "HELLO.TXT")];
        pfs_le16(e + 26, c);
        pfs_le16(e + 20, l->fat_type == 32 ? c >> 16 : 0);
        break;
    case PFS_DIRLOOP: /* "Deeper" points back at "Sub Folder" */
        i = (uint32_t)pfs_find(t, "Deeper");
        e = img + l->entry_offset[i];
        pfs_le16(e + 26, l->first_cluster[sub]);
        pfs_le16(e + 20, 0);
        break;
    case PFS_OUTSIDE:
        pfs_le16(e + 26, 0xFFF0);
        pfs_le16(e + 20, 0x0FFF);
        break;
    case PFS_DIRCHAIN: /* the first cluster of "Many" is its own successor */
        i = (uint32_t)pfs_find(t, "Many");
        pfs_fat_set(&f, l->first_cluster[i], l->first_cluster[i]);
        break;
    case PFS_LFNSUM:
        e = img + l->entry_offset[lfn];
        e[-32 + 13] ^= 0x5A;
        break;
    case PFS_BPB_BPS:
        pfs_le16(img + 11, 0);
        break;
    case PFS_BPB_SPC:
        img[13] = 3;
        break;
    case PFS_BPB_FATS:
        img[16] = 0;
        break;
    case PFS_BPB_HUGE:
        pfs_le16(img + 19, 0);
        pfs_le32(img + 32, 0xFFFFFFFFu);
        break;
    case PFS_BPB_FATSZ:
        if (l->fat_type == 32)
            pfs_le32(img + 36, 1);
        else
            pfs_le16(img + 22, 1);
        break;
    case PFS_BPB_ROOT:
        if (l->fat_type == 32)
            pfs_le32(img + 44, 0x0FFFFFF0u);
        else
            pfs_le16(img + 17, 0xFFFF);
        break;
    case PFS_TRUNCATED:
        return l->data_offset + (l->bytes - l->data_offset) / 64u;
    default:
        break;
    }
    return l->bytes;
}

#endif /* COPLAND_PCFS_SAMPLE_H */

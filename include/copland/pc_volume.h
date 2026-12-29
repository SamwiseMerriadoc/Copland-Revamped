/*
 * pc_volume.h: reading PC disks and CDs, read only. The portable core (source/copland/pcdisk/) reads a FAT12,
 * FAT16, FAT32 or ISO 9660 (Joliet) volume through a "read blocks" callback and answers "read sector N" of a
 * synthesized, locked classic HFS volume that shows the same folders and files.
 *
 * There is no write entry point. Every value from the disk is treated as untrusted. Plain C99, no C library:
 * the same text is for the host tests and for a PowerPC plug-in.
 *
 * One volume is not reentrant: the caller serializes pcv_read and pcv_unmount.
 *
 * Limits of work on a hostile disk, counted in calls of read() with 512-byte blocks (N = max_items, F = the
 * sectors of one FAT that hold entries):
 *   pcv_mount   at most 3 + max(16384, 2N) directory sectors + 131072 + 4F FAT sectors + 4N + 64 for "._"
 *               files; for the default N = 20000 that is 251139 + 4F. A chain that would take more work than
 *               that is left unreadable and counted as damaged. No data of ordinary files is read.
 *   pcv_read    of `count` sectors at most 2^k + 5 count + 64. k is 5 for up to 2^20 clusters, and the smallest
 *               k with clusters / 2^k <= 32768 beyond. On FAT12 and FAT16 the whole table (at most 256
 *               sectors) stays cached once read.
 *
 * Not read: Rock Ridge (a disc without Joliet shows its plain ISO 9660 names); folders more than 64 levels
 * deep (shown empty and counted in too_deep).
 */
#ifndef COPLAND_PC_VOLUME_H
#define COPLAND_PC_VOLUME_H

#include <stdint.h>

enum {
    PCV_OK = 0,
    PCV_E_PARAM = -1,      /* a bad argument */
    PCV_E_IO = -2,         /* the source read failed, or a file's chain ends before its size */
    PCV_E_NOT_PC = -3,     /* no FAT and no ISO 9660 volume here (or a Mac volume: left to the Mac code) */
    PCV_E_UNSUPPORTED = -4, /* recognized, but a form that is not read (e.g. ISO block size other than 2048) */
    PCV_E_DAMAGED = -5,    /* the structure cannot be read safely */
    PCV_E_TOO_MANY = -6,   /* more files and folders than the limit: nothing is shown */
    PCV_E_TOO_LARGE = -7,  /* the contents do not fit one synthesized volume (1 TB) */
    PCV_E_MEMORY = -8      /* an allocation failed */
};

enum { PCV_KIND_NONE = 0, PCV_KIND_FAT12, PCV_KIND_FAT16, PCV_KIND_FAT32, PCV_KIND_ISO9660, PCV_KIND_JOLIET };

enum {
    PCV_SECTOR = 512,          /* sector size of the synthesized volume */
    PCV_DEFAULT_MAX_ITEMS = 20000, /* files + folders */
    PCV_HARD_MAX_ITEMS = 60000
};

/* The source. read() fills buf with `count` blocks starting at `block` and returns 0 on success. The core
 * never asks for a block at or beyond block_count. */
typedef struct {
    void *ctx;
    int (*read)(void *ctx, uint32_t block, uint32_t count, void *buf);
    uint32_t block_size;  /* 512, 1024, 2048 or 4096 */
    uint32_t block_count;
} pcv_device;

/* Memory. Allocations happen during pcv_mount only; pcv_read allocates nothing. free() gets every pointer
 * that alloc() returned before pcv_unmount returns (or before a failing pcv_mount returns). */
typedef struct {
    void *ctx;
    void *(*alloc)(void *ctx, uint32_t size);
    void (*free)(void *ctx, void *p);
} pcv_allocator;

typedef struct {
    uint32_t max_items;  /* 0: PCV_DEFAULT_MAX_ITEMS; at most PCV_HARD_MAX_ITEMS */
    uint32_t code_page;  /* of FAT short names: 437 (also 0) or 1252 */
    int32_t tz_minutes;  /* the Mac's offset from GMT, used for ISO dates when has_tz is not 0 */
    uint32_t has_tz;
} pcv_options;

typedef struct {
    uint32_t kind;          /* PCV_KIND_* */
    uint32_t sectors;       /* 512-byte sectors of the synthesized volume */
    uint32_t files, folders; /* shown; folders without the root */
    uint32_t skipped_large; /* files over 2 GB - 1, left out */
    uint32_t damaged;       /* entries left out or cut down because the disk is damaged */
    uint32_t too_deep;      /* folders more than 64 levels down, shown empty */
    uint32_t alloc_block;   /* bytes per allocation block of the synthesized volume */
    uint32_t catalog_nodes; /* 512-byte nodes of the synthesized catalog */
    uint32_t memory;        /* bytes held by the mounted volume */
    uint32_t memory_peak;   /* most bytes held at once during the mount */
    uint8_t name_len;
    uint8_t name[27];       /* Mac Roman */
} pcv_info;

typedef struct pcv_volume pcv_volume;

/* Which kind of volume begins at block 0: PCV_OK and *kind, or PCV_E_NOT_PC / PCV_E_IO. Cheap. */
int pcv_probe(const pcv_device *dev, const pcv_allocator *al, uint32_t *kind);
/* Reads the whole directory tree and lays out the synthesized volume. opt may be NULL. dev and al are copied. */
int pcv_mount(const pcv_device *dev, const pcv_allocator *al, const pcv_options *opt, pcv_volume **out);
/* Reads `count` sectors of the synthesized volume. On an error the buffer's contents are not defined. */
int pcv_read(pcv_volume *v, uint32_t sector, uint32_t count, void *buf);
void pcv_get_info(const pcv_volume *v, pcv_info *out);
void pcv_unmount(pcv_volume *v);

#endif /* COPLAND_PC_VOLUME_H */

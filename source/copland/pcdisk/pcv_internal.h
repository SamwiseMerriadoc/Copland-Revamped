/* pcv_internal.h: shared by the files of source/copland/pcdisk/. See include/copland/pc_volume.h. */
#ifndef COPLAND_PCV_INTERNAL_H
#define COPLAND_PCV_INTERNAL_H

#include <stddef.h>

#include "pc_volume.h"

enum {
    PCV_UNIT = 512,          /* the core's own block: everything on the source is addressed in these */
    PCV_MAX_DEPTH = 64,      /* folders inside folders */
    PCV_ISO_BLOCK = 2048,
    PCV_NAME16 = 260,        /* UTF-16 units of a source name */
    PCV_MAC_NAME = 31,
    PCV_VOL_NAME = 27,
    PCV_FAT_CACHE = 256,     /* FAT units cached when the whole table fits: every FAT12 and FAT16 */
    PCV_FAT_CACHE_32 = 64,   /* and when it does not (FAT32) */
    PCV_CK_SHIFT = 5,        /* a checkpoint every 32 clusters of a chain, or wider on very large volumes */
    PCV_CK_MOST = 65536,     /* checkpoint words held at most */
    PCV_FAT_READS = 131072,  /* FAT units the mount may read, and 4 times the table besides */
    PCV_CURSORS = 8,
    PCV_NO_DIR = 0x7FFFFFFF,
    PCV_FIRST_ID = 16,       /* catalog ID of node 0 */
    PCV_MAX_EXTENTS = 64,    /* of a multi-extent ISO file */
    PCV_ICON_FORK = 2670     /* bytes of the resource fork of the volume's icon (pcv_icons.c) */
};

#define PCV_MAX_FILE 0x7FFFFFFFu

enum {
    PCV_F_DIR = 1,
    PCV_F_HIDDEN = 2,
    PCV_F_DROP = 4,
    PCV_F_LOCKED = 8, /* a DOS read-only file */
    PCV_F_BAD = 16,   /* the data cannot be read: a chain that loops, or one that was not checked */
    PCV_F_COUNTED = 32, /* already counted as damaged */
    PCV_F_ICON = 64    /* the synthesized "Icon\r" file: its resource fork is v->icon */
};

/* A growing array in chunks: no large block of memory is needed, and nothing is copied when it grows. */
typedef struct {
    uint8_t **chunk;
    uint32_t chunks, cap; /* chunks in use, size of the pointer table */
    uint32_t n;           /* elements */
    uint32_t elem, shift; /* element size, log2 of the elements per chunk */
} pcv_vec;

/* One file or folder. 36 bytes. */
typedef struct {
    uint32_t src;   /* FAT: first cluster. ISO: first block of the data */
    uint32_t size;  /* data fork bytes; a folder of an ISO volume: the bytes of its directory */
    uint32_t mdate, cdate;
    uint32_t name;  /* offset in the name pool << 8 | length */
    uint32_t extra; /* file: index + 1 in `extras`, or 0. folder: its index in `dirs` */
    uint32_t id;    /* its catalog ID */
    uint32_t ck;    /* FAT: where its chain's checkpoints are (index + 1), or 0 */
    uint16_t al;    /* first allocation block of the file (data, then resource fork) */
    uint8_t flags, pad;
} pcv_node;

/* One folder; in the order of the catalog IDs once the walk is over. 24 bytes. */
typedef struct {
    uint32_t node;   /* its node; PCV_NO_DIR for the root */
    uint32_t first;  /* its first child; the children lie together, sorted by name */
    uint32_t count;
    uint32_t id, parent; /* catalog IDs */
    uint32_t seq;    /* during the walk the depth; then the number of its thread record */
} pcv_dir;

/* A set of numbers below 0xFFFFFFFF, mount only. */
typedef struct {
    uint32_t *t; /* number + 1; 0: free */
    uint32_t cap, n;
} pcv_set;

typedef struct {
    uint32_t lba, len; /* a 2048-byte block number and a length in bytes */
} pcv_ext;

/* A file's bytes on the source: a FAT chain from `first`, or for ISO one extent or a list of them. */
typedef struct {
    uint32_t first, size;
    const pcv_ext *ext;
    uint32_t n_ext;
    uint32_t ck;          /* FAT: checkpoints of the chain, as in pcv_node */
} pcv_stream;

/* What few files have: several extents, or a resource fork and Finder information from an AppleDouble file. */
typedef struct {
    pcv_ext *ext;       /* data fork, when in more than one extent */
    uint32_t n_ext;
    pcv_stream side;    /* the AppleDouble file */
    pcv_ext *side_ext;
    uint32_t rsrc_off, rsrc_len;
    uint8_t has_finder;
    uint8_t finder[32];
} pcv_extra;

/* One entry as a directory reader hands it over. */
typedef struct {
    const uint16_t *name; /* UTF-16 */
    uint32_t name_len;
    uint32_t first, size;
    uint32_t mdate, cdate;
    uint32_t flags;       /* PCV_F_DIR, PCV_F_HIDDEN, PCV_F_LOCKED */
    uint32_t pos;         /* where the entry is in its directory: FAT entry number, ISO byte offset */
    const pcv_ext *ext;   /* more than one extent */
    uint32_t n_ext;
} pcv_entry;

/* Per directory, while it is being read: the source names as hashes, to find "._" partners. */
typedef struct {
    uint32_t h1, h2;   /* of the name */
    uint32_t s1, s2;   /* of the name after "._"; 0,0: not an AppleDouble name */
} pcv_hash;

struct pcv_volume {
    pcv_device dev;
    pcv_allocator al;
    uint32_t units;          /* 512-byte units of the source */
    uint32_t mem, mem_peak;

    uint32_t kind, code_page, has_tz;
    int32_t tz_minutes;
    uint32_t max_items;
    uint32_t skipped_large, damaged, too_deep;
    uint32_t dir_budget;     /* units of directory data that may still be read */

    /* FAT */
    uint32_t fat_start, fat_units;        /* the FAT in use */
    uint32_t root_start, root_units;      /* FAT12/16 root directory */
    uint32_t data_start, clusters;        /* cluster 2 begins at data_start */
    uint32_t clus_units, clus_shift;      /* units per cluster, log2 of the bytes per cluster */
    uint32_t root_cluster;
    uint32_t fat_tag[PCV_FAT_CACHE];
    uint32_t fat_cached;                  /* units the cache holds */
    uint8_t *fat_cache;
    uint32_t ck_shift;
    pcv_vec ck;                           /* per chain: the count, then the cluster at 32, 64, ... */
    /* what is left of the limits: FAT units to read, chain steps of the files and of the "._" files at
     * mount, data reads for "._" files, chain steps of the pcv_read under way */
    uint32_t fat_left, walk_left, side_walk_left, probe_left, steps_left;
    uint32_t dir_limit;                   /* dir_budget at the start */
    struct { uint32_t first, index, cluster; } cur[PCV_CURSORS];
    uint32_t cur_next;

    /* ISO */
    uint32_t iso_blocks;     /* blocks of the volume that lie on the device */
    uint32_t root_lba, root_len;

    uint8_t *bounce;         /* one unit, for partial reads */
    uint8_t *devbounce;      /* one device block, when it is larger than a unit */
    uint32_t dirbuf_unit;
    uint8_t *dirbuf;         /* one ISO block */
    uint16_t *lfn;           /* PCV_NAME16 units */

    pcv_vec nodes, dirs, names, extras, leaves;

    /* mount only */
    pcv_vec hashes;
    pcv_set seen;            /* where directories begin (ISO) or what clusters they use (FAT) */
    pcv_set ids;             /* catalog IDs given out */
    uint32_t dir_key;        /* of the directory being read: FAT its ID, ISO its first block */
    uint32_t max_id;
    uint32_t dir_first;      /* first node of the directory being read */
    uint32_t dir_index, dir_depth;

    uint32_t root_mdate, root_cdate;
    uint8_t *icon;           /* PCV_ICON_FORK bytes */
    uint8_t name_len;
    uint8_t name[PCV_VOL_NAME];

    /* synthesized volume */
    uint32_t files;
    uint32_t spab, bm_secs, al_start, n_al, used_al, xt_al, ct_al, total_secs;
    uint32_t root_files, root_folders;
    uint32_t records, n_leaves, levels;     /* levels of index nodes */
    uint32_t level_start[8], level_count[8]; /* [0] the leaves */
    uint32_t ct_nodes, ct_maps, ct_used;
    uint32_t xt_nodes, xt_maps;
};

/* pcv_mem.c */
void pcv_zero(void *p, uint32_t n);
void pcv_copy(void *d, const void *s, uint32_t n);
void *pcv_alloc(pcv_volume *v, uint32_t n);
void pcv_free(pcv_volume *v, void *p, uint32_t n);
void pcv_vec_init(pcv_vec *a, uint32_t elem, uint32_t shift);
void *pcv_vec_at(const pcv_vec *a, uint32_t i);
void *pcv_vec_push(pcv_volume *v, pcv_vec *a);       /* a zeroed element, or NULL */
void pcv_vec_free(pcv_volume *v, pcv_vec *a);
int pcv_units_read(pcv_volume *v, uint32_t unit, uint32_t count, void *buf);
uint32_t pcv_le16(const uint8_t *p);
uint32_t pcv_le32(const uint8_t *p);
uint32_t pcv_be32(const uint8_t *p);
void pcv_put16(uint8_t *p, uint32_t x);
void pcv_put32(uint8_t *p, uint32_t x);

/* pcv_names.c */
/* Whether the n UTF-16 units are the ASCII text a (lower case there), upper or lower case here. */
int pcv_is_word(const uint16_t *s, uint32_t n, const char *a);
uint32_t pcv_mac_name(const uint16_t *src, uint32_t n, uint8_t *out, uint32_t max);
uint32_t pcv_suffix_name(const uint8_t *name, uint32_t len, const char *suffix, uint32_t n, uint8_t *out, uint32_t max);
uint16_t pcv_from_code_page(uint32_t code_page, uint8_t c);
uint32_t pcv_mac_date(uint32_t y, uint32_t mo, uint32_t d, uint32_t h, uint32_t mi, uint32_t s);
void pcv_type_creator(const uint8_t *name, uint32_t len, uint8_t *type4, uint8_t *creator4);

/* pcv_fat.c */
int pcv_fat_probe(pcv_volume *v, const uint8_t *boot);
int pcv_fat_mount(pcv_volume *v, const uint8_t *boot);
int pcv_fat_dir(pcv_volume *v, uint32_t first_cluster, int is_root);
int pcv_fat_stream(pcv_volume *v, const pcv_stream *s, uint32_t off, uint32_t len, uint8_t *out);
/* Walks the chain of a stream once: 1: it can be read (as far as it goes: *cut when it ends early) and *ck is
 * set; 0: it loops, or the walk is beyond *steps; <0: no memory. */
int pcv_fat_check(pcv_volume *v, uint32_t first, uint32_t size, uint32_t *steps, uint32_t *ck, int *cut);

/* pcv_iso.c */
int pcv_iso_probe(pcv_volume *v, const uint8_t *block16);
int pcv_iso_mount(pcv_volume *v);
int pcv_iso_dir(pcv_volume *v, uint32_t lba, uint32_t len);
int pcv_iso_stream(pcv_volume *v, const pcv_stream *s, uint32_t off, uint32_t len, uint8_t *out);

/* pcv_tree.c */
int pcv_add_entry(pcv_volume *v, const pcv_entry *e);
int pcv_visit(pcv_volume *v, uint32_t start); /* 1: new, 0: seen before, <0: error */
void pcv_set_free(pcv_volume *v, pcv_set *s);
int pcv_scan(pcv_volume *v);
int pcv_stream_read(pcv_volume *v, const pcv_stream *s, uint32_t off, uint32_t len, uint8_t *out);
pcv_node *pcv_node_at(const pcv_volume *v, uint32_t i);
pcv_dir *pcv_dir_at(const pcv_volume *v, uint32_t i);
const uint8_t *pcv_node_name(const pcv_volume *v, const pcv_node *n, uint32_t *len);

/* pcv_icons.c */
void pcv_icon_fork(int cd, uint8_t *out);

/* pcv_hfs.c */
int pcv_hfs_layout(pcv_volume *v);

#endif /* COPLAND_PCV_INTERNAL_H */

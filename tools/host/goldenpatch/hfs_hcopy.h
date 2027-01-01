/*
 * hfs_hcopy.h — goldenpatch: add one file to a classic HFS volume exactly as the frozen golden
 * patcher's _hcopy_macbinary_keep_dates() does (ADR-0009 Phase 3, ops 48-50).
 *
 * The frozen tool runs hfsutils 3.2.6 (`hmount IMG 1`, `hcopy -m FILE.bin FOLDER:`, `humount`) on
 * the output image and then restores the timestamps hfsutils takes from the clock. This module
 * reproduces the bytes that sequence leaves on the image without running hfsutils: the volume
 * bitmap allocation (clump-sized requests from the allocation pointer, trimmed on close), the fork
 * data written in place with no zero fill, the catalog B*-tree insert (including node splits), the
 * parent folder valence, and the MDB rewrite at unmount. It is an independent C implementation of
 * that observable behaviour (hfsutils is GPL; no hfsutils code is used).
 *
 * Paths the golden path never takes die (ch_die) rather than guess: an unmounted-dirty or locked
 * volume, B*-tree growth, extents-overflow records, B*-tree map nodes.
 */
#ifndef COPLANDHOST_GOLDEN_HFS_HCOPY_H
#define COPLANDHOST_GOLDEN_HFS_HCOPY_H

#include <stddef.h>
#include <stdint.h>

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"

typedef struct {
    uint32_t folder_id;      /* parent folder CNID (the sibling's parent) */
    const char *name;        /* new file name, Mac Roman bytes, 1-31 chars */
    const uint8_t *type;     /* 4 bytes */
    const uint8_t *creator;  /* 4 bytes */
    const uint8_t *data;     /* data fork */
    size_t data_len;
    const uint8_t *rsrc;     /* resource fork (may be NULL when rsrc_len is 0) */
    size_t rsrc_len;
    uint32_t cr_dat, md_dat; /* the MacBinary header dates hcopy stores on the file */
    uint16_t finder_flags;   /* fdFlags; 0 as hcopy leaves a program */
    const char *label;       /* the frozen error label (sibling path) */
} ch_hcopy_file;

/* Add f to the volume in *img (v parsed from the same bytes), then restore the folder dirMdDat and
 * the MDB drLsMod as the frozen tool does. Dies on any path the golden build never takes. */
void ch_hcopy_add_file(ch_buf *img, ch_hfs *v, const ch_hcopy_file *f);

/* Give the file ent a new data fork of len bytes that does not fit its allocation: new blocks, the old ones
 * freed, the catalog record in *ct (the catalog fork as read from *img) rewritten and written back. Dates and
 * the resource fork stay. Dies when the fork has an extents-overflow record or the volume is full. */
void ch_hcopy_grow_data_fork(ch_buf *img, ch_hfs *v, ch_buf *ct, const ch_hfs_file *ent, const uint8_t *data,
                             size_t len);

/* Remove the file ent: its blocks freed, its catalog record (and thread record, if it has one) taken out of *ct
 * (the catalog fork as read from *img), the folder's count and the MDB's counts lowered, *ct written back. The
 * folder's date and drLsMod stay. Dies when a fork has an extents-overflow record or a catalog node would become
 * empty. */
void ch_hcopy_delete_file(ch_buf *img, ch_hfs *v, ch_buf *ct, const ch_hfs_file *ent);

/* ch_hcopy_delete_file, with the catalog left as hfsutils leaves it when `hcopy` replaces a file: a leaf node
 * whose remaining records fit into its left sibling under the same parent is merged into it and freed (observed
 * behaviour; pm7100disk). goldenpatch uses ch_hcopy_delete_file. */
void ch_hcopy_delete_file_joining(ch_buf *img, ch_hfs *v, ch_buf *ct, const ch_hfs_file *ent);

/* Create the empty folder name (Mac Roman bytes) in folder parent_id, as ch_hcopy_add_file does a file
 * (the parent's dirMdDat and drLsMod are kept). Returns its CNID. */
uint32_t ch_hcopy_add_folder(ch_buf *img, ch_hfs *v, uint32_t parent_id, const char *name, uint32_t cr_dat,
                             uint32_t md_dat);

/* Catalog-fork offset of the data of the last folder record whose dirDirID is folder_id, scanning
 * as the frozen _folder_records(ct, folder_id)[-1] does (dirCrDat at +10, dirMdDat at +14). Dies
 * when there is none. */
size_t ch_hcopy_folder_record(const ch_buf *ct, uint32_t folder_id);

/* The CNID of the folder named name (Mac Roman bytes) in folder parent, as the frozen
 * _ensure_keepsake_folder's child() finds it over _parse_catalog_raw's folder table (the last record
 * of a CNID wins); 0 when there is none or more than one. */
uint32_t ch_hcopy_child_folder(const ch_buf *ct, uint32_t parent, const char *name);

/* 1 if folder parent holds a file or folder that HFS takes for name (Mac Roman bytes; case and the like do not
 * count), else 0. Reads the leaf chain of the catalog *ct. */
int ch_hcopy_has_child(const ch_buf *ct, uint32_t parent, const char *name);

/* How many files ch_hcopy_add_file has added for which ch_cfmapp_answers_quit (coplandhost/cfmapp.h) is 0;
 * each was named on stderr. */
unsigned ch_hcopy_quit_failures(void);

#endif /* COPLANDHOST_GOLDEN_HFS_HCOPY_H */

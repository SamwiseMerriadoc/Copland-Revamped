/*
 * pm7100.h — pm7100disk: the changes that make a pm7500 Copland disk image start on a Power Macintosh 7100/80
 * (NuBus, no Open Firmware). See README.md. Every function works on memory, checks every offset it takes from
 * the input, and returns NULL on success or a message naming what is wrong.
 */
#ifndef COPLANDHOST_PM7100_H
#define COPLANDHOST_PM7100_H

#include <stddef.h>
#include <stdint.h>

#include "coplandhost/buf.h"

#define PM7100_BLOCK 512u

/* Reads n bytes at byte offset off of the Mac OS 7.5.5 disk; 0 on success. */
typedef int (*pm7100_read_fn)(void *ctx, uint64_t off, void *dst, size_t n);

/* Append the Apple_Driver43 partitions of the 7.5.5 disk to *img, list them in the partition map and write
 * the driver descriptors of block 0. ref_head is the first head_len bytes of the 7.5.5 disk (64 blocks or
 * more). */
const char *pm7100_add_drivers(ch_buf *img, const uint8_t *ref_head, size_t head_len, pm7100_read_fn read,
                               void *ctx);

typedef struct {
    char type[4];
    int16_t id;
} pm7100_want;

/* *out = the resource fork fork[0..len) plus the wanted resources taken from src[0..src_len). A wanted
 * resource that the fork already holds is left as it is. Names and attributes are kept; the preload
 * attribute of an added resource is cleared. */
const char *pm7100_rsrc_add(const uint8_t *fork, size_t len, const uint8_t *src, size_t src_len,
                            const pm7100_want *want, size_t n_want, ch_buf *out);

/* Put the Mac OS Loader's own PDM boot settings ('ofpt' -15, -14 and 131) into its 'nvrm' 0, in place. */
const char *pm7100_set_nvram(uint8_t *fork, size_t len);

/* Give the kernel-resident pool's two early buffers krbb_mb and krp_mb MB: mag is the data fork of
 * MemAllocatorGlobals, ma that of MemAllocators. Both keep their size. */
const char *pm7100_early_pool(uint8_t *mag, size_t mag_len, uint8_t *ma, size_t ma_len, uint32_t krbb_mb,
                              uint32_t krp_mb);

/* Boot block +0x1B0 of the HFS partition, and pmBootSize of the Apple_MacOSPrep map entry. */
const char *pm7100_boot_fix(uint8_t *img, size_t len);

/* The extents record for (cnid, fork_type 0 data / 0xFF resource, first_block) in the extents B-tree
 * fork xt; ext gets three (start, count) pairs. */
const char *pm7100_find_extents(const uint8_t *xt, size_t len, uint32_t cnid, uint8_t fork_type,
                                uint16_t first_block, uint16_t ext[6]);

#endif

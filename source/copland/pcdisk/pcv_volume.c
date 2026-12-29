/* pcv_volume.c: probe, mount and unmount. See include/copland/pc_volume.h. */
#include "pcv_internal.h"
#include "pc_volume_probe.h"

static void release(pcv_volume *v)
{
    pcv_allocator al = v->al;
    uint32_t i;

    for (i = 0; i < v->extras.n; i++) {
        pcv_extra *x = (pcv_extra *)pcv_vec_at(&v->extras, i);
        pcv_free(v, x->ext, x->n_ext * (uint32_t)sizeof *x->ext);
    }
    pcv_vec_free(v, &v->nodes);
    pcv_vec_free(v, &v->dirs);
    pcv_vec_free(v, &v->names);
    pcv_vec_free(v, &v->extras);
    pcv_vec_free(v, &v->leaves);
    pcv_vec_free(v, &v->hashes);
    pcv_vec_free(v, &v->ck);
    pcv_set_free(v, &v->seen);
    pcv_set_free(v, &v->ids);
    pcv_free(v, v->fat_cache, v->fat_cached * PCV_UNIT);
    pcv_free(v, v->bounce, PCV_UNIT);
    pcv_free(v, v->devbounce, v->dev.block_size);
    pcv_free(v, v->dirbuf, PCV_ISO_BLOCK);
    pcv_free(v, v->lfn, PCV_NAME16 * 2u);
    pcv_free(v, v->icon, PCV_ICON_FORK);
    al.free(al.ctx, v);
}

/* A volume with its work buffers, not yet read. */
static int open_device(const pcv_device *dev, const pcv_allocator *al, pcv_volume **out)
{
    pcv_volume *v;
    uint32_t per;

    if (dev == NULL || al == NULL || dev->read == NULL || al->alloc == NULL || al->free == NULL ||
        (dev->block_size != 512u && dev->block_size != 1024u && dev->block_size != 2048u &&
         dev->block_size != 4096u))
        return PCV_E_PARAM;
    v = (pcv_volume *)al->alloc(al->ctx, (uint32_t)sizeof *v);
    if (v == NULL)
        return PCV_E_MEMORY;
    pcv_zero(v, (uint32_t)sizeof *v);
    v->dev.ctx = dev->ctx;
    v->dev.read = dev->read;
    v->dev.block_size = dev->block_size;
    v->dev.block_count = dev->block_count;
    v->al.ctx = al->ctx;
    v->al.alloc = al->alloc;
    v->al.free = al->free;
    v->mem = v->mem_peak = (uint32_t)sizeof *v;
    per = dev->block_size / PCV_UNIT;
    v->units = dev->block_count > 0xFFFFFFFFu / per ? 0xFFFFFFFFu / per * per : dev->block_count * per;
    v->code_page = 437;
    v->max_items = PCV_DEFAULT_MAX_ITEMS;
    v->dirbuf_unit = 0xFFFFFFFFu;
    pcv_vec_init(&v->nodes, (uint32_t)sizeof(pcv_node), 9);
    pcv_vec_init(&v->dirs, (uint32_t)sizeof(pcv_dir), 8);
    pcv_vec_init(&v->names, 1, 14);
    pcv_vec_init(&v->extras, (uint32_t)sizeof(pcv_extra), 4);
    pcv_vec_init(&v->leaves, 4, 10);
    pcv_vec_init(&v->hashes, (uint32_t)sizeof(pcv_hash), 9);
    pcv_vec_init(&v->ck, 4, 10);
    v->bounce = (uint8_t *)pcv_alloc(v, PCV_UNIT);
    v->devbounce = (uint8_t *)pcv_alloc(v, dev->block_size);
    v->dirbuf = (uint8_t *)pcv_alloc(v, PCV_ISO_BLOCK);
    v->lfn = (uint16_t *)pcv_alloc(v, PCV_NAME16 * 2u);
    if (v->bounce == NULL || v->devbounce == NULL || v->dirbuf == NULL || v->lfn == NULL) {
        release(v);
        return PCV_E_MEMORY;
    }
    *out = v;
    return PCV_OK;
}

/* Recognizes the volume: *kind is PCV_KIND_FAT16 for any FAT (the mount finds which), or ISO. */
static int recognize(pcv_volume *v, uint32_t *kind)
{
    uint8_t *b = v->dirbuf;

    if (v->units < 4u)
        return PCV_E_NOT_PC;
    if (pcv_units_read(v, 0, 4, b) != PCV_OK)
        return PCV_E_IO;
    if (b[0] == 'E' && b[1] == 'R') /* an Apple partition map */
        return PCV_E_NOT_PC;
    if (pcvp_hfs_header(b + 2 * PCV_UNIT))
        return PCV_E_NOT_PC;
    if (pcv_fat_probe(v, b)) {
        *kind = PCV_KIND_FAT16;
        return PCV_OK;
    }
    if (v->units >= 68u) {
        if (pcv_units_read(v, 64, 1, b) != PCV_OK)
            return PCV_E_IO;
        if (pcv_iso_probe(v, b)) {
            *kind = PCV_KIND_ISO9660;
            return PCV_OK;
        }
    }
    return PCV_E_NOT_PC;
}

int pcv_probe(const pcv_device *dev, const pcv_allocator *al, uint32_t *kind)
{
    pcv_volume *v;
    int r;

    if (kind == NULL)
        return PCV_E_PARAM;
    *kind = PCV_KIND_NONE;
    r = open_device(dev, al, &v);
    if (r != PCV_OK)
        return r;
    r = recognize(v, kind);
    release(v);
    return r;
}

int pcv_mount(const pcv_device *dev, const pcv_allocator *al, const pcv_options *opt, pcv_volume **out)
{
    pcv_volume *v;
    uint32_t kind = 0, i;
    int r;

    if (out == NULL)
        return PCV_E_PARAM;
    *out = NULL;
    if (opt != NULL && (opt->max_items > PCV_HARD_MAX_ITEMS ||
                        (opt->code_page != 0u && opt->code_page != 437u && opt->code_page != 1252u) ||
                        opt->tz_minutes < -14 * 60 || opt->tz_minutes > 14 * 60))
        return PCV_E_PARAM;
    r = open_device(dev, al, &v);
    if (r != PCV_OK)
        return r;
    if (opt != NULL) {
        if (opt->max_items != 0u)
            v->max_items = opt->max_items;
        if (opt->code_page != 0u)
            v->code_page = opt->code_page;
        v->has_tz = opt->has_tz;
        v->tz_minutes = opt->tz_minutes;
    }
    /* directory data that may be read in all: 1 KB for each item allowed, at least 8 MB */
    v->dir_budget = v->max_items * 2u > 16384u ? v->max_items * 2u : 16384u;
    v->dir_limit = v->dir_budget;
    v->probe_left = 4u * v->max_items + 64u;
    v->steps_left = 0xFFFFFFFFu;
    r = recognize(v, &kind);
    if (r == PCV_OK) {
        if (kind == PCV_KIND_ISO9660) {
            r = pcv_iso_mount(v);
        } else {
            if (pcv_units_read(v, 0, 1, v->bounce) != PCV_OK)
                r = PCV_E_IO;
            else
                r = pcv_fat_mount(v, v->bounce);
        }
    }
    if (r == PCV_OK)
        r = pcv_scan(v);
    if (r == PCV_OK) {
        if (v->name_len == 0u) { /* no label */
            const char *s = v->kind >= PCV_KIND_ISO9660 ? "PC CD" : "PC Disk";
            for (i = 0; s[i] != '\0'; i++)
                v->name[i] = (uint8_t)s[i];
            v->name_len = (uint8_t)i;
        }
        r = pcv_hfs_layout(v);
    }
    if (r != PCV_OK) {
        release(v);
        return r;
    }
    pcv_vec_free(v, &v->hashes);
    pcv_set_free(v, &v->seen);
    pcv_set_free(v, &v->ids);
    v->fat_left = 0xFFFFFFFFu; /* the limits above are of the mount */
    *out = v;
    return PCV_OK;
}

void pcv_get_info(const pcv_volume *v, pcv_info *out)
{
    uint32_t i;

    pcv_zero(out, (uint32_t)sizeof *out);
    out->kind = v->kind;
    out->sectors = v->total_secs;
    out->files = v->files - (v->icon != NULL ? 1u : 0u); /* the disk's own files */
    out->folders = v->dirs.n - 1u;
    out->skipped_large = v->skipped_large;
    out->damaged = v->damaged;
    out->too_deep = v->too_deep;
    out->alloc_block = v->spab * PCV_SECTOR;
    out->catalog_nodes = v->ct_nodes;
    out->memory = v->mem;
    out->memory_peak = v->mem_peak;
    out->name_len = v->name_len;
    for (i = 0; i < v->name_len; i++)
        out->name[i] = v->name[i];
}

void pcv_unmount(pcv_volume *v)
{
    if (v != NULL)
        release(v);
}

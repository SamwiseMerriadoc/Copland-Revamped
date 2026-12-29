/* pcv_fat.c: FAT12, FAT16 and FAT32 with long names. Every number from the disk is checked before use. */
#include "pcv_internal.h"
#include "pc_volume_probe.h"

static uint32_t log2_of(uint32_t x)
{
    uint32_t n = 0;

    while ((1u << n) < x)
        n++;
    return n;
}

/* Is the boot sector that of a FAT volume? */
int pcv_fat_probe(pcv_volume *v, const uint8_t *b)
{
    (void)v;
    return pcvp_fat_boot(b);
}

int pcv_fat_mount(pcv_volume *v, const uint8_t *b)
{
    uint32_t bps = pcv_le16(b + 11), spc = b[13], reserved = pcv_le16(b + 14), fats = b[16];
    uint32_t root_entries = pcv_le16(b + 17), total = pcv_le16(b + 19), fatsz = pcv_le16(b + 22);
    uint32_t root_secs, meta, clusters, per = bps / PCV_UNIT, need, i, active = 0;
    int fat32;

    if (total == 0u)
        total = pcv_le32(b + 32);
    fat32 = fatsz == 0u;
    if (fat32)
        fatsz = pcv_le32(b + 36);
    root_secs = (root_entries * 32u + bps - 1u) / bps;
    /* All positions below are in units and must fit 32 bits (volumes below 2 TB). */
    if (total >= 0xFFFFFFFFu / per || fatsz >= 0x10000000u / per)
        return PCV_E_DAMAGED;
    meta = reserved + fats * fatsz + root_secs;
    if (meta >= total)
        return PCV_E_DAMAGED;
    clusters = (total - meta) / spc;
    if (clusters == 0u)
        return PCV_E_DAMAGED;
    /* FAT32 by the form of the boot sector (mkfs.vfat and others make it with few clusters); FAT12 and FAT16
     * by the number of clusters */
    v->kind = fat32 ? PCV_KIND_FAT32 : clusters < 4085u ? PCV_KIND_FAT12 : PCV_KIND_FAT16;
    if ((!fat32 && clusters >= 65525u) || (fat32 && root_entries != 0u) || (!fat32 && root_entries == 0u))
        return PCV_E_DAMAGED;
    if (clusters > 0x0FFFFFF0u)
        return PCV_E_DAMAGED;
    /* the FAT must hold an entry for every cluster */
    need = v->kind == PCV_KIND_FAT12 ? ((clusters + 2u) * 3u + 1u) / 2u
                                     : (clusters + 2u) * (v->kind == PCV_KIND_FAT16 ? 2u : 4u);
    if ((need + bps - 1u) / bps > fatsz) /* in sectors: fatsz * bps may not fit 32 bits */
        return PCV_E_DAMAGED;
    if (fat32) {
        uint32_t flags = pcv_le16(b + 40);
        if (pcv_le16(b + 42) != 0u)
            return PCV_E_UNSUPPORTED;
        if ((flags & 0x80u) != 0u)
            active = flags & 15u;
        if (active >= fats)
            return PCV_E_DAMAGED;
        v->root_cluster = pcv_le32(b + 44);
        if (v->root_cluster < 2u || v->root_cluster >= clusters + 2u)
            return PCV_E_DAMAGED;
    }
    v->clusters = clusters;
    v->clus_units = spc * per;
    v->clus_shift = log2_of(spc) + log2_of(bps);
    v->fat_start = (reserved + active * fatsz) * per;
    v->fat_units = fatsz * per;
    v->root_start = (reserved + fats * fatsz) * per;
    v->root_units = root_secs * per;
    v->data_start = meta * per;
    /* A truncated image: what lies beyond its end reads as an error, but the FAT and root must be there. */
    if (v->fat_start + (need + PCV_UNIT - 1u) / PCV_UNIT > v->units)
        return PCV_E_DAMAGED;
    if (!fat32 && v->root_start + v->root_units > v->units)
        return PCV_E_DAMAGED;
    need = (need + PCV_UNIT - 1u) / PCV_UNIT; /* the units of the table that are used */
    v->fat_cached = need <= PCV_FAT_CACHE ? need : PCV_FAT_CACHE_32;
    v->fat_cache = (uint8_t *)pcv_alloc(v, v->fat_cached * PCV_UNIT);
    if (v->fat_cache == NULL)
        return PCV_E_MEMORY;
    v->fat_left = PCV_FAT_READS + 4u * need;
    v->walk_left = v->side_walk_left = 2u * clusters + 65536u;
    v->steps_left = 0xFFFFFFFFu;
    for (v->ck_shift = PCV_CK_SHIFT; (clusters >> v->ck_shift) > PCV_CK_MOST / 2u; v->ck_shift++)
        ;
    for (i = 0; i < PCV_FAT_CACHE; i++)
        v->fat_tag[i] = 0xFFFFFFFFu;
    /* The volume label of the boot sector; a label in the root directory replaces it. */
    {
        uint32_t at = fat32 ? 66u : 38u, n = 11;
        if (b[at] == 0x29) {
            const uint8_t *label = b + at + 5;
            while (n > 0u && (label[n - 1u] == ' ' || label[n - 1u] == 0))
                n--;
            for (i = 0; i < n; i++)
                v->lfn[i] = pcv_from_code_page(v->code_page, label[i]);
            if (n > 0u && !pcv_is_word(v->lfn, n, "no name")) /* what formatting writes for "no label" */
                v->name_len = (uint8_t)pcv_mac_name(v->lfn, n, v->name, PCV_VOL_NAME);
        }
        /* a creation date of its own for every disk, from the volume serial number (up to 2014): a date in
         * the label entry of the root folder replaces it */
        v->root_mdate = v->root_cdate = pcv_mac_date(1980, 1, 1, 0, 0, 0) +
                                        (b[at] == 0x29 ? pcv_le32(b + at + 1) & 0x3FFFFFFFu : 0u);
    }
    return PCV_OK;
}

static int fat_byte(pcv_volume *v, uint32_t off, uint32_t *out)
{
    uint32_t unit = v->fat_start + off / PCV_UNIT, slot = (off / PCV_UNIT) % v->fat_cached;
    uint8_t *c = v->fat_cache + slot * PCV_UNIT;

    if (off / PCV_UNIT >= v->fat_units)
        return PCV_E_DAMAGED;
    if (v->fat_tag[slot] != unit) {
        if (v->fat_left == 0u)
            return PCV_E_IO;
        v->fat_left--;
        v->fat_tag[slot] = 0xFFFFFFFFu;
        if (pcv_units_read(v, unit, 1, c) != PCV_OK)
            return PCV_E_IO;
        v->fat_tag[slot] = unit;
    }
    *out = c[off % PCV_UNIT];
    return PCV_OK;
}

/* The cluster after c. *next is 0 when the chain ends (end mark, bad cluster, free or out of range). */
static int fat_next(pcv_volume *v, uint32_t c, uint32_t *next)
{
    uint32_t off, i, n, value = 0, byte;
    int r;

    if (v->kind == PCV_KIND_FAT12) {
        off = c + c / 2u;
        n = 2;
    } else if (v->kind == PCV_KIND_FAT16) {
        off = c * 2u;
        n = 2;
    } else {
        off = c * 4u;
        n = 4;
    }
    for (i = 0; i < n; i++) {
        r = fat_byte(v, off + i, &byte);
        if (r != PCV_OK)
            return r;
        value |= byte << (8u * i);
    }
    if (v->kind == PCV_KIND_FAT12)
        value = (c & 1u) != 0u ? value >> 4 : value & 0x0FFFu;
    else if (v->kind == PCV_KIND_FAT32)
        value &= 0x0FFFFFFFu;
    *next = value >= 2u && value < v->clusters + 2u ? value : 0u;
    return PCV_OK;
}

static int cluster_ok(const pcv_volume *v, uint32_t c)
{
    return c >= 2u && c < v->clusters + 2u;
}

static uint32_t cluster_unit(const pcv_volume *v, uint32_t c)
{
    return v->data_start + (c - 2u) * v->clus_units;
}

/*
 * Cluster number `index` of a stream's chain: from the checkpoint or remembered place nearest before it. The
 * walk is at most `index` steps long, so a loop in the chain cannot keep it going; in pcv_read it also has
 * the limit of that call.
 */
static int chain_at(pcv_volume *v, const pcv_stream *s, uint32_t index, uint32_t *cluster)
{
    uint32_t i = 0, first = s->first, c = first, k, slot = PCV_CURSORS;
    int r;

    if (!cluster_ok(v, first) || index >= v->clusters)
        return PCV_E_IO;
    if (s->ck != 0u) {
        uint32_t count = *(const uint32_t *)pcv_vec_at(&v->ck, s->ck - 1u), j = index >> v->ck_shift;
        if (j > count)
            j = count;
        if (j > 0u) {
            i = j << v->ck_shift;
            c = *(const uint32_t *)pcv_vec_at(&v->ck, s->ck - 1u + j);
        }
    }
    for (k = 0; k < PCV_CURSORS; k++)
        if (v->cur[k].first == first && v->cur[k].index <= index && v->cur[k].index >= i) {
            i = v->cur[k].index;
            c = v->cur[k].cluster;
            slot = k;
        }
    for (; i < index; i++) {
        if (v->steps_left == 0u)
            return PCV_E_IO;
        v->steps_left--;
        r = fat_next(v, c, &c);
        if (r != PCV_OK)
            return r;
        if (c == 0u)
            return PCV_E_IO; /* the chain is shorter than the file */
    }
    if (slot == PCV_CURSORS) {
        slot = v->cur_next;
        v->cur_next = (v->cur_next + 1u) % PCV_CURSORS;
    }
    v->cur[slot].first = first;
    v->cur[slot].index = index;
    v->cur[slot].cluster = c;
    *cluster = c;
    return PCV_OK;
}

/*
 * The chain of `size` bytes from `first`, walked twice: once to note the checkpoints and the last cluster the
 * size needs, once to see whether that cluster came before. It did if and only if the chain runs into itself
 * within the length that would be read (a chain that loops repeats with its period from some place on).
 */
int pcv_fat_check(pcv_volume *v, uint32_t first, uint32_t size, uint32_t *steps, uint32_t *ck, int *cut)
{
    uint32_t clus_bytes = 1u << v->clus_shift, n, i, c, next, last, start = v->ck.n, held = 0;

    *ck = 0;
    *cut = 0;
    n = size / clus_bytes + (size % clus_bytes != 0u ? 1u : 0u);
    if (n <= 1u)
        return 1;
    if (!cluster_ok(v, first) || n > v->clusters || *steps / 2u < n)
        return 0;
    *steps -= 2u * n;
    if (((n - 1u) >> v->ck_shift) != 0u) {
        uint32_t *word;
        if (v->ck.n + 1u + ((n - 1u) >> v->ck_shift) > PCV_CK_MOST)
            return 0;
        word = (uint32_t *)pcv_vec_push(v, &v->ck); /* the count, set below */
        if (word == NULL)
            return PCV_E_MEMORY;
    }
    for (c = first, i = 1; i < n; i++) {
        if (fat_next(v, c, &next) != PCV_OK) {
            v->ck.n = start;
            return 0;
        }
        if (next == 0u) { /* it ends early: what is there can be read */
            *cut = 1;
            n = i;
            break;
        }
        c = next;
        if ((i & ((1u << v->ck_shift) - 1u)) == 0u) {
            uint32_t *word = (uint32_t *)pcv_vec_push(v, &v->ck);
            if (word == NULL)
                return PCV_E_MEMORY;
            *word = c;
            held++;
        }
    }
    last = c;
    for (c = first, i = 0; i + 1u < n; i++) {
        if (c == last || fat_next(v, c, &c) != PCV_OK || c == 0u) {
            v->ck.n = start;
            return 0;
        }
    }
    if (held != 0u) {
        *(uint32_t *)pcv_vec_at(&v->ck, start) = held;
        *ck = start + 1u;
    } else {
        v->ck.n = start;
    }
    return 1;
}

/* len bytes at off of a chain; off + len lies within the stream's size. */
int pcv_fat_stream(pcv_volume *v, const pcv_stream *s, uint32_t off, uint32_t len, uint8_t *out)
{
    uint32_t clus_bytes = 1u << v->clus_shift;

    while (len > 0u) {
        uint32_t index = off >> v->clus_shift, within = off & (clus_bytes - 1u), c, run = 1, n, unit;
        int r = chain_at(v, s, index, &c);

        if (r != PCV_OK)
            return r;
        /* clusters that follow one another become one read */
        while (run < 256u && ((run << v->clus_shift) - within) < len) {
            uint32_t next;
            r = chain_at(v, s, index + run, &next);
            if (r != PCV_OK || next != c + run)
                break;
            run++;
        }
        n = (run << v->clus_shift) - within;
        if (n > len)
            n = len;
        unit = cluster_unit(v, c) + within / PCV_UNIT;
        if ((within % PCV_UNIT) != 0u || n < PCV_UNIT) {
            uint32_t skip = within % PCV_UNIT;
            if (n > PCV_UNIT - skip)
                n = PCV_UNIT - skip;
            r = pcv_units_read(v, unit, 1, v->bounce);
            if (r != PCV_OK)
                return r;
            pcv_copy(out, v->bounce + skip, n);
        } else {
            n -= n % PCV_UNIT;
            r = pcv_units_read(v, unit, n / PCV_UNIT, out);
            if (r != PCV_OK)
                return r;
        }
        off += n;
        len -= n;
        out += n;
    }
    return PCV_OK;
}

/* ---- directories ------------------------------------------------------------------------------------ */

typedef struct {
    uint32_t want, have; /* long name entries expected next (0: none), units collected */
    uint8_t sum;
    int complete;
} lfn_state;

static uint8_t short_sum(const uint8_t *e)
{
    uint32_t i, s = 0;

    for (i = 0; i < 11u; i++)
        s = (((s & 1u) << 7) + (s >> 1) + e[i]) & 0xFFu;
    return (uint8_t)s;
}

static void lfn_entry(pcv_volume *v, lfn_state *l, const uint8_t *e)
{
    static const uint8_t at[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    uint32_t ord = e[0] & 0x3Fu, i, base;

    if (ord < 1u || ord > 20u) {
        l->want = 0;
        l->complete = 0;
        return;
    }
    if ((e[0] & 0x40u) != 0u) {
        l->want = ord;
        l->have = ord * 13u;
        l->sum = e[13];
    } else if (ord != l->want || e[13] != l->sum) {
        l->want = 0;
        l->complete = 0;
        return;
    }
    base = (ord - 1u) * 13u;
    for (i = 0; i < 13u; i++) {
        uint16_t u = (uint16_t)pcv_le16(e + at[i]);
        v->lfn[base + i] = u;
        if ((e[0] & 0x40u) != 0u && u == 0u && base + i < l->have)
            l->have = base + i;
    }
    l->want = ord - 1u;
    l->complete = ord == 1u;
}

/* The lower-case form of a letter of code page 437 or 1252, for the NT case bits. */
static uint16_t lower_of(uint16_t u)
{
    if ((u >= 'A' && u <= 'Z') || (u >= 0xC0u && u <= 0xDEu && u != 0xD7u))
        return (uint16_t)(u + 32u);
    if (u == 0x152u || u == 0x160u || u == 0x17Du)
        return (uint16_t)(u + 1u);
    if (u == 0x178u)
        return 0xFFu;
    return u;
}

/* The 8.3 name of an entry as UTF-16. */
static uint32_t short_name(const pcv_volume *v, const uint8_t *e, uint16_t *out)
{
    uint32_t i, n = 0, base = 8, ext = 3;

    while (base > 0u && e[base - 1u] == ' ')
        base--;
    while (ext > 0u && e[8u + ext - 1u] == ' ')
        ext--;
    for (i = 0; i < base; i++) {
        uint8_t c = i == 0u && e[0] == 0x05 ? (uint8_t)'\xE5' : e[i];
        out[n] = pcv_from_code_page(v->code_page, c);
        if ((e[12] & 0x08u) != 0u)
            out[n] = lower_of(out[n]);
        n++;
    }
    if (ext > 0u)
        out[n++] = '.';
    for (i = 0; i < ext; i++) {
        uint8_t c = e[8u + i];
        out[n] = pcv_from_code_page(v->code_page, c);
        if ((e[12] & 0x10u) != 0u)
            out[n] = lower_of(out[n]);
        n++;
    }
    return n;
}

static uint32_t fat_date(uint32_t date, uint32_t time)
{
    uint32_t t = pcv_mac_date(1980u + (date >> 9), (date >> 5) & 15u, date & 31u, time >> 11, (time >> 5) & 63u,
                              (time & 31u) * 2u);

    return t != 0u ? t : pcv_mac_date(1980, 1, 1, 0, 0, 0); /* no date, or not a date */
}

/* One 32-byte entry. 1: the directory ends here; 0: go on; <0: error. */
static int dir_entry(pcv_volume *v, lfn_state *l, const uint8_t *e, int is_root, uint32_t pos)
{
    uint16_t tmp[13];
    pcv_entry en;
    uint32_t attr = e[11], first, size, n;
    int r, long_ok;

    if (e[0] == 0x00)
        return 1;
    if (e[0] == 0xE5) {
        l->want = 0;
        l->complete = 0;
        return 0;
    }
    if ((attr & 0x3Fu) == 0x0Fu) {
        lfn_entry(v, l, e);
        return 0;
    }
    long_ok = l->complete && l->sum == short_sum(e) && l->have > 0u && l->have <= PCV_NAME16;
    l->want = 0;
    l->complete = 0;
    if ((attr & 0x08u) != 0u) { /* the volume label */
        if (is_root && (attr & 0x10u) == 0u) {
            uint32_t i;
            n = 11;
            while (n > 0u && (e[n - 1u] == ' ' || e[n - 1u] == 0))
                n--;
            for (i = 0; i < n; i++)
                tmp[i] = pcv_from_code_page(v->code_page, e[i]);
            if (n > 0u && !pcv_is_word(tmp, n, "no name")) {
                v->name_len = (uint8_t)pcv_mac_name(tmp, n, v->name, PCV_VOL_NAME);
                if (pcv_le16(e + 24) != 0u)
                    v->root_mdate = v->root_cdate = fat_date(pcv_le16(e + 24), pcv_le16(e + 22));
            }
        }
        return 0;
    }
    if (e[0] == '.') /* "." and "..": the parent is known from the walk, not from the disk */
        return 0;
    pcv_zero(&en, (uint32_t)sizeof en);
    if (long_ok) {
        en.name_len = l->have;
    } else {
        en.name_len = short_name(v, e, tmp);
        pcv_copy(v->lfn, tmp, en.name_len * 2u);
    }
    en.name = v->lfn;
    if (en.name_len == 0u) {
        v->damaged++;
        return 0;
    }
    first = pcv_le16(e + 26);
    if (v->kind == PCV_KIND_FAT32)
        first |= pcv_le16(e + 20) << 16;
    size = pcv_le32(e + 28);
    if ((attr & 0x10u) != 0u) {
        if (!cluster_ok(v, first)) {
            v->damaged++;
            return 0;
        }
        en.flags = PCV_F_DIR;
        size = 0;
    } else {
        uint32_t most = v->clusters >= (0xFFFFFFFFu >> v->clus_shift) ? 0xFFFFFFFFu : v->clusters << v->clus_shift;
        if (size != 0u && !cluster_ok(v, first)) {
            v->damaged++;
            en.flags |= PCV_F_COUNTED;
            size = 0;
        }
        if (size > most) { /* more than the whole disk holds */
            v->damaged++;
            en.flags |= PCV_F_COUNTED;
            size = most;
        }
        if (size > PCV_MAX_FILE) {
            v->skipped_large++;
            return 0;
        }
        if (size == 0u)
            first = 0;
        if ((attr & 0x01u) != 0u)
            en.flags |= PCV_F_LOCKED;
    }
    if ((attr & 0x06u) != 0u)
        en.flags |= PCV_F_HIDDEN;
    en.first = first;
    en.size = size;
    en.pos = pos;
    en.mdate = fat_date(pcv_le16(e + 24), pcv_le16(e + 22));
    en.cdate = pcv_le16(e + 16) != 0u ? fat_date(pcv_le16(e + 16), pcv_le16(e + 14)) : en.mdate;
    r = pcv_add_entry(v, &en);
    return r;
}

/* Reads one directory and hands its entries to pcv_add_entry. */
int pcv_fat_dir(pcv_volume *v, uint32_t first, int is_root)
{
    lfn_state l;
    uint32_t c = first, seen = 0, u;
    uint32_t units;
    int fixed = is_root && v->kind != PCV_KIND_FAT32, r;

    pcv_zero(&l, (uint32_t)sizeof l);
    units = fixed ? v->root_units : v->clus_units;
    for (;;) {
        uint32_t start;

        if (!fixed && !cluster_ok(v, c))
            return PCV_OK;
        start = fixed ? v->root_start : cluster_unit(v, c);
        for (u = 0; u < units; u++) {
            uint32_t i;
            if (v->dir_budget == 0u)
                return PCV_E_DAMAGED; /* far more directory than any sound disk of this size has */
            v->dir_budget--;
            if (pcv_units_read(v, start + u, 1, v->dirbuf) != PCV_OK) {
                v->damaged++; /* show what could be read */
                return PCV_OK;
            }
            for (i = 0; i < PCV_UNIT; i += 32u) {
                if (++seen > 65536u) { /* the most a FAT directory may have */
                    v->damaged++;
                    return PCV_OK;
                }
                r = dir_entry(v, &l, v->dirbuf + i, is_root, seen - 1u);
                if (r != 0)
                    return r > 0 ? PCV_OK : r;
            }
        }
        if (fixed)
            return PCV_OK;
        r = fat_next(v, c, &c);
        if (r != PCV_OK) {
            v->damaged++;
            return PCV_OK;
        }
        if (c != 0u) { /* a cluster of this or another folder: nothing is listed twice */
            r = pcv_visit(v, c);
            if (r < 0)
                return r;
            if (r == 0) {
                v->damaged++;
                return PCV_OK;
            }
        }
    }
}

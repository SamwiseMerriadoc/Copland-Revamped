/* pcv_iso.c: ISO 9660 with Joliet and files of several extents. Rock Ridge fields are ignored. */
#include "pcv_internal.h"
#include "pc_volume_probe.h"

enum {
    UNITS_PER_BLOCK = PCV_ISO_BLOCK / PCV_UNIT,
    WORK_BYTES = PCV_MAX_EXTENTS * 8 + 256 /* the extent list and a name */
};

/* a, b: a length byte and that many bytes. */
static int same_name(const uint8_t *a, const uint8_t *b)
{
    uint32_t i;

    for (i = 0; i <= a[0]; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}

int pcv_iso_probe(pcv_volume *v, const uint8_t *d)
{
    (void)v;
    return pcvp_iso(d);
}

static int read_block(pcv_volume *v, uint32_t lba)
{
    uint32_t unit = lba * UNITS_PER_BLOCK;

    if (v->dirbuf_unit == unit)
        return PCV_OK;
    v->dirbuf_unit = 0xFFFFFFFFu;
    if (pcv_units_read(v, unit, UNITS_PER_BLOCK, v->dirbuf) != PCV_OK)
        return PCV_E_IO;
    v->dirbuf_unit = unit;
    return PCV_OK;
}

/* Is [lba, lba + bytes) inside the volume? */
static int extent_ok(const pcv_volume *v, uint32_t lba, uint32_t bytes)
{
    uint32_t blocks = bytes / PCV_ISO_BLOCK + (bytes % PCV_ISO_BLOCK != 0u ? 1u : 0u);

    return lba < v->iso_blocks && blocks <= v->iso_blocks - lba;
}

static uint32_t iso_date(const pcv_volume *v, uint32_t y, uint32_t mo, uint32_t d, uint32_t h, uint32_t mi,
                         uint32_t s, uint8_t zone)
{
    uint32_t t = pcv_mac_date(y, mo, d, h, mi, s);
    int32_t quarters = zone < 128 ? (int32_t)zone : (int32_t)zone - 256, shift;

    if (t == 0u || t == 0xFFFFFFFFu || v->has_tz == 0u || quarters < -48 || quarters > 52)
        return t; /* the time as recorded */
    shift = (v->tz_minutes - quarters * 15) * 60;
    if (shift < 0)
        return t > (uint32_t)(0 - shift) ? t - (uint32_t)(0 - shift) : 0u;
    return t < 0xFFFFFFFFu - (uint32_t)shift ? t + (uint32_t)shift : 0xFFFFFFFFu;
}

static uint32_t two_digits(const uint8_t *p, uint32_t n)
{
    uint32_t i, x = 0;

    for (i = 0; i < n; i++) {
        if (p[i] < '0' || p[i] > '9')
            return 0;
        x = x * 10u + (uint32_t)(p[i] - '0');
    }
    return x;
}

static uint32_t lower_ascii(uint32_t c)
{
    return c >= 'A' && c <= 'Z' ? c + 32u : c;
}

int pcv_iso_mount(pcv_volume *v)
{
    uint32_t i, size = 0, joliet = 0, root_lba = 0, root_len = 0, device_blocks = v->units / UNITS_PER_BLOCK;
    uint16_t primary[32]; /* the label of the primary descriptor */
    uint32_t n_primary = 0, hash = 2166136261u;

    v->iso_blocks = device_blocks;
    for (i = 0; i < 16u && 16u + i < device_blocks; i++) {
        const uint8_t *d = v->dirbuf;
        uint32_t type, k, n = 0;

        if (read_block(v, 16u + i) != PCV_OK)
            return PCV_E_IO;
        if (!pcv_iso_probe(v, d))
            break;
        type = d[0];
        if (type == 255u)
            break;
        if (type == 1u && size == 0u) {
            if (pcv_le16(d + 128) != PCV_ISO_BLOCK)
                return PCV_E_UNSUPPORTED;
            size = pcv_le32(d + 80);
            for (k = 0; k < 32u && d[40u + k] != 0; k++)
                primary[k] = pcv_from_code_page(v->code_page, d[40u + k]);
            for (n_primary = k; n_primary > 0u && primary[n_primary - 1u] == ' '; n_primary--)
                ;
            if (pcv_is_word(primary, n_primary, "no name"))
                n_primary = 0;
            for (k = 0; k < 128u; k++) /* the volume and set names: tells undated discs apart */
                hash = (hash ^ d[40u + k]) * 16777619u;
            hash ^= size;
            if (root_lba == 0u || !joliet) {
                if (d[156] < 34)
                    return PCV_E_DAMAGED;
                root_lba = pcv_le32(d + 158) + d[157];
                root_len = pcv_le32(d + 166);
            }
            v->root_cdate = iso_date(v, two_digits(d + 813, 4), two_digits(d + 817, 2), two_digits(d + 819, 2),
                                     two_digits(d + 821, 2), two_digits(d + 823, 2), two_digits(d + 825, 2), d[829]);
            v->root_mdate = v->root_cdate;
        } else if (type == 2u && !joliet && d[88] == '%' && d[89] == '/' &&
                   (d[90] == '@' || d[90] == 'C' || d[90] == 'E')) {
            if (pcv_le16(d + 128) != PCV_ISO_BLOCK || d[156] < 34)
                continue;
            joliet = 1;
            root_lba = pcv_le32(d + 158) + d[157];
            root_len = pcv_le32(d + 166);
            for (k = 0; k < 16u; k++) {
                v->lfn[k] = (uint16_t)(((uint32_t)d[40u + 2u * k] << 8) | d[41u + 2u * k]);
                if (v->lfn[k] == 0u)
                    break;
            }
            n = k;
        }
        while (n > 0u && v->lfn[n - 1u] == ' ')
            n--;
        if (n > 0u && !pcv_is_word(v->lfn, n, "no name"))
            v->name_len = (uint8_t)pcv_mac_name(v->lfn, n, v->name, PCV_VOL_NAME);
    }
    /* The name: the primary label when there is no Joliet one, or when it goes on where that one (at most
     * 16 characters) stops. */
    if (n_primary > 0u) {
        uint32_t j = 0;
        if (joliet)
            while (j < 16u && j < n_primary && v->lfn[j] != 0u && lower_ascii(v->lfn[j]) == lower_ascii(primary[j]))
                j++;
        if (v->name_len == 0u || (j == 16u && n_primary > 16u))
            v->name_len = (uint8_t)pcv_mac_name(primary, n_primary, v->name, PCV_VOL_NAME);
    }
    if (v->root_cdate == 0u)
        v->root_mdate = v->root_cdate = pcv_mac_date(1980, 1, 1, 0, 0, 0) + ((hash ^ size) & 0x3FFFFFFFu);
    if (size == 0u || root_lba == 0u)
        return PCV_E_DAMAGED;
    if (size < v->iso_blocks)
        v->iso_blocks = size; /* a larger claim is a truncated image: the device is the limit */
    if (root_len == 0u || root_len > (16u << 20) || !extent_ok(v, root_lba, root_len))
        return PCV_E_DAMAGED;
    v->kind = joliet ? PCV_KIND_JOLIET : PCV_KIND_ISO9660;
    v->root_lba = root_lba;
    v->root_len = root_len;
    return PCV_OK;
}

int pcv_iso_stream(pcv_volume *v, const pcv_stream *s, uint32_t off, uint32_t len, uint8_t *out)
{
    uint32_t k = 0, base = 0;

    while (len > 0u) {
        uint32_t lba, bytes, within, n, unit;
        int r;

        if (s->n_ext != 0u) {
            while (k < s->n_ext && off - base >= s->ext[k].len)
                base += s->ext[k++].len;
            if (k >= s->n_ext)
                return PCV_E_IO;
            lba = s->ext[k].lba;
            bytes = s->ext[k].len;
        } else {
            lba = s->first;
            bytes = s->size;
        }
        within = off - base;
        if (within >= bytes || !extent_ok(v, lba, bytes))
            return PCV_E_IO;
        n = bytes - within < len ? bytes - within : len;
        unit = lba * UNITS_PER_BLOCK + within / PCV_UNIT;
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

/* The name of a record as UTF-16, without ";n" and, for plain ISO 9660, without a trailing dot. */
static uint32_t record_name(pcv_volume *v, const uint8_t *p, uint32_t n)
{
    uint32_t i, len = 0, k;

    if (v->kind == PCV_KIND_JOLIET) {
        if ((n & 1u) != 0u)
            return 0;
        for (i = 0; i + 1u < n && len < PCV_NAME16; i += 2u)
            v->lfn[len++] = (uint16_t)(((uint32_t)p[i] << 8) | p[i + 1u]);
    } else {
        for (i = 0; i < n && len < PCV_NAME16; i++)
            v->lfn[len++] = pcv_from_code_page(v->code_page, p[i]);
    }
    k = len; /* a version number: ';' and digits only, at the end */
    while (k > 0u && v->lfn[k - 1u] >= '0' && v->lfn[k - 1u] <= '9')
        k--;
    if (k < len && k > 1u && v->lfn[k - 1u] == ';')
        len = k - 1u;
    if (v->kind != PCV_KIND_JOLIET && len > 1u && v->lfn[len - 1u] == '.')
        len--;
    return len;
}

int pcv_iso_dir(pcv_volume *v, uint32_t dir_lba, uint32_t dir_len)
{
    pcv_ext *ext = NULL; /* of a file of several extents, gathered record by record */
    uint8_t *first_name; /* its name, which every one of its records must repeat (length, then bytes) */
    uint32_t n_ext = 0, total = 0, block, blocks, pending = 0, skip = 0;
    int result = PCV_OK;

    ext = (pcv_ext *)pcv_alloc(v, WORK_BYTES);
    if (ext == NULL)
        return PCV_E_MEMORY;
    first_name = (uint8_t *)(ext + PCV_MAX_EXTENTS);
    blocks = dir_len / PCV_ISO_BLOCK + (dir_len % PCV_ISO_BLOCK != 0u ? 1u : 0u);
    for (block = 0; block < blocks && result == PCV_OK; block++) {
        uint32_t at = 0;

        if (v->dir_budget < UNITS_PER_BLOCK) {
            result = PCV_E_DAMAGED;
            break;
        }
        v->dir_budget -= UNITS_PER_BLOCK;
        if (read_block(v, dir_lba + block) != PCV_OK) {
            v->damaged++;
            break;
        }
        while (at + 34u <= PCV_ISO_BLOCK && result == PCV_OK) {
            const uint8_t *r = v->dirbuf + at;
            uint32_t len = r[0], flags, lba, bytes, name_n, name_len;
            pcv_entry en;

            if (len == 0u)
                break; /* the rest of this block is unused */
            if (len < 34u || len > PCV_ISO_BLOCK - at || 33u + r[32] > len) {
                v->damaged++;
                break;
            }
            at += len;
            flags = r[25];
            name_n = r[32];
            if (name_n == 1u && r[33] <= 1u)
                continue; /* "." and ".." */
            lba = pcv_le32(r + 2) + r[1];
            bytes = pcv_le32(r + 10);
            if ((flags & 0x04u) != 0u)
                continue; /* an associated file */
            if (r[26] != 0 || r[27] != 0 || (bytes != 0u && !extent_ok(v, lba, bytes))) {
                v->damaged++; /* interleaved, or outside the volume */
                skip = (flags & 0x80u) != 0u;
                pending = 0;
                n_ext = 0;
                continue;
            }
            if (skip) { /* the rest of a file that already failed */
                skip = (flags & 0x80u) != 0u;
                continue;
            }
            if (pending && !same_name(first_name, r + 32)) {
                v->damaged++; /* the last extent of the file before never came */
                pending = 0;
            }
            if (!pending) {
                n_ext = 0;
                total = 0;
                pcv_copy(first_name, r + 32, 1u + name_n);
            }
            if ((flags & 0x80u) != 0u || pending) {
                if (n_ext >= PCV_MAX_EXTENTS) {
                    v->damaged++;
                    pending = 0;
                    skip = (flags & 0x80u) != 0u;
                    continue;
                }
                ext[n_ext].lba = lba;
                ext[n_ext].len = bytes;
                n_ext++;
                total = total > PCV_MAX_FILE || bytes > PCV_MAX_FILE - total ? 0x80000000u : total + bytes;
                pending = (flags & 0x80u) != 0u;
                if (pending)
                    continue;
            } else {
                total = bytes;
            }
            name_len = record_name(v, r + 33, name_n);
            if (name_len == 0u) {
                v->damaged++;
                continue;
            }
            pcv_zero(&en, (uint32_t)sizeof en);
            en.name = v->lfn;
            en.name_len = name_len;
            en.pos = block * PCV_ISO_BLOCK + at - len;
            en.first = n_ext != 0u ? ext[0].lba : lba;
            if ((flags & 0x02u) != 0u) {
                if (bytes == 0u || bytes > (16u << 20) || n_ext > 1u) {
                    v->damaged++;
                    continue;
                }
                en.flags = PCV_F_DIR;
                en.size = bytes;
            } else {
                if (total > PCV_MAX_FILE) {
                    v->skipped_large++;
                    continue;
                }
                en.size = total;
                if (n_ext > 1u) {
                    en.ext = ext;
                    en.n_ext = n_ext;
                }
                if (total == 0u)
                    en.first = 0;
            }
            if ((flags & 0x01u) != 0u)
                en.flags |= PCV_F_HIDDEN;
            en.mdate = iso_date(v, 1900u + r[18], r[19], r[20], r[21], r[22], r[23], r[24]);
            if (en.mdate == 0u)
                en.mdate = v->root_cdate; /* no date, or not a date: that of the disc */
            en.cdate = en.mdate;
            result = pcv_add_entry(v, &en);
        }
    }
    if (pending)
        v->damaged++; /* the last extent of a file never came */
    pcv_free(v, ext, WORK_BYTES);
    return result;
}

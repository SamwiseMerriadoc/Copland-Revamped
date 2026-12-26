/* ---------------------------------------------------------------------------------------------------
 * fontsync_logic.h: what the "FontSync" panel reads out of a font file and writes into a profile.
 *
 * A font file's resource fork is read here directly (not through the Resource Manager, which would hand
 * back the system's own open copy of a font in use): the map, the 'FOND' families and, of each 'sfnt',
 * only the tables that are needed. A reference describes one family: the kind of font, its glyphs, its
 * kerning, its names and its maker. Which of those go into the profile the five check boxes say.
 *
 * The profile is a record file (record_file.h, magic 'FSPf'): a record "FontSync options" (one byte, the
 * boxes) and one record for each family, its name the key. The layout is ours; it is not Apple's.
 *
 * Plain C99, no Toolbox types: the PowerPC program and the host test compile the same text.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_FONTSYNC_LOGIC_H
#define COPLAND_FONTSYNC_LOGIC_H

#include <stdint.h>

#include "record_file.h"

enum {
    kFsType = 1,
    kFsGlyphs = 2,
    kFsKerning = 4,
    kFsNames = 8,
    kFsFoundry = 16,
    kFsBoxes = 5,
    kFsDefaults = kFsType | kFsGlyphs | kFsKerning | kFsNames
};

enum {
    kFsHasTrueType = 1,
    kFsHasBitmap = 2
};

enum {
    kFsMaxFonts = 512,
    kFsMapBytes = 32768,        /* a resource map larger than this is not read */
    kFsMaxFile = 8 * 1024 * 1024, /* a resource fork larger than this is not read */
    kFsChunk = 1024,
    kFsMaxRef = 256,
    kFsProfileBytes = 160 * 1024
};

/* Reads n bytes at `at` of the fork into out; 1 if all of them were read. The includer defines it (no
 * pointer to a function is passed: a CFM function pointer is not a code address). */
static int fs_get(void *ctx, uint32_t at, uint8_t *out, uint32_t n);

typedef struct {
    void *ctx;
    uint32_t size;  /* the fork's length */
    uint32_t data_off;
    uint32_t map_len;
    uint32_t type_list; /* offsets in the map */
    uint32_t name_list;
    uint8_t map[kFsMapBytes];
} FsFork;

typedef struct {
    uint8_t kind;    /* kFsHasTrueType, kFsHasBitmap */
    uint16_t glyphs; /* of the TrueType font, else 0 */
    uint32_t glyph_hash;
    uint8_t kerning;
    uint32_t kern_hash;
    uint8_t family[64], style[64], foundry[64]; /* Pascal strings */
} FsRef;

static inline uint32_t fs_hash(uint32_t h, const uint8_t *p, uint32_t n) /* FNV-1a */
{
    for (uint32_t i = 0; i < n; i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

#define FS_HASH_START 2166136261u

static inline int fs_read(FsFork *f, uint32_t at, uint8_t *out, uint32_t n)
{
    return at <= f->size && n <= f->size - at && fs_get(f->ctx, at, out, n);
}

/* Reads the header and the map; 1 if the fork is a resource fork that can be read. */
static inline int fs_open(FsFork *f, void *ctx, uint32_t size)
{
    uint8_t h[16];
    uint32_t map_off;
    f->ctx = ctx;
    f->size = size;
    if (size > kFsMaxFile || !fs_read(f, 0, h, 16))
        return 0;
    f->data_off = rf_be32(h);
    map_off = rf_be32(h + 4);
    f->map_len = rf_be32(h + 12);
    if (f->map_len < 30 || f->map_len > kFsMapBytes || !fs_read(f, map_off, f->map, f->map_len))
        return 0;
    f->type_list = rf_be16(f->map + 24);
    f->name_list = rf_be16(f->map + 26);
    return f->type_list + 2 <= f->map_len;
}

/* The reference list of a type: its offset in the map, and *count. 0 if the fork has none. */
static inline uint32_t fs_refs(const FsFork *f, uint32_t type, int *count)
{
    int types = (int)((rf_be16(f->map + f->type_list) + 1u) & 0xFFFFu);
    *count = 0;
    for (int i = 0; i < types; i++) {
        uint32_t at = f->type_list + 2u + 8u * (uint32_t)i;
        if (at + 8 > f->map_len)
            break;
        if (rf_be32(f->map + at) == type) {
            uint32_t list = f->type_list + rf_be16(f->map + at + 6);
            int n = (int)rf_be16(f->map + at + 4) + 1;
            if (list + 12u * (uint32_t)n > f->map_len)
                return 0;
            *count = n;
            return list;
        }
    }
    return 0;
}

/* The data of the reference at map offset `ref`: where it starts in the fork, and its length. */
static inline int fs_data(FsFork *f, uint32_t ref, uint32_t *at, uint32_t *len)
{
    uint8_t h[4];
    uint32_t off = rf_be32(f->map + ref + 4) & 0xFFFFFFu;
    uint32_t start = f->data_off + off;
    if (!fs_read(f, start, h, 4))
        return 0;
    *len = rf_be32(h);
    *at = start + 4;
    return *at <= f->size && *len <= f->size - *at;
}

/* The resource's name as a Pascal string of at most 63 bytes; 0 if it has none. */
static inline int fs_res_name(const FsFork *f, uint32_t ref, uint8_t *out)
{
    uint32_t off = rf_be16(f->map + ref + 2), at;
    int n;
    out[0] = 0;
    if (off == 0xFFFF)
        return 0;
    at = f->name_list + off;
    if (at >= f->map_len)
        return 0;
    n = f->map[at];
    if (n > 63)
        n = 63;
    if (at + 1 + (uint32_t)n > f->map_len)
        return 0;
    out[0] = (uint8_t)n;
    rf_copy(out + 1, f->map + at + 1, n);
    return n != 0;
}

/* The reference of a resource ID in a list, or 0. */
static inline uint32_t fs_by_id(const FsFork *f, uint32_t list, int count, uint16_t id)
{
    for (int i = 0; i < count; i++)
        if (rf_be16(f->map + list + 12u * (uint32_t)i) == id)
            return list + 12u * (uint32_t)i;
    return 0;
}

/* Where table `tag` of the sfnt at [at, at + len) lies; 1 if there is one inside it. */
static inline int fs_table(FsFork *f, uint32_t at, uint32_t len, uint32_t tag, uint32_t *off, uint32_t *n)
{
    uint8_t h[16];
    int tables;
    if (len < 12 || !fs_read(f, at, h, 12))
        return 0;
    tables = (int)rf_be16(h + 4);
    for (int i = 0; i < tables && i < 128 && 12u + 16u * (uint32_t)(i + 1) <= len; i++) {
        if (!fs_read(f, at + 12u + 16u * (uint32_t)i, h, 16))
            return 0;
        if (rf_be32(h) == tag) {
            uint32_t o = rf_be32(h + 8), l = rf_be32(h + 12);
            if (o > len || l > len - o)
                return 0;
            *off = at + o;
            *n = l;
            return 1;
        }
    }
    return 0;
}

static inline uint32_t fs_hash_range(FsFork *f, uint32_t at, uint32_t len)
{
    uint8_t chunk[kFsChunk];
    uint32_t h = FS_HASH_START;
    while (len) {
        uint32_t n = len > kFsChunk ? (uint32_t)kFsChunk : len;
        if (!fs_read(f, at, chunk, n))
            break;
        h = fs_hash(h, chunk, n);
        at += n;
        len -= n;
    }
    return h;
}

/* Name `id` of an sfnt's 'name' table: a Macintosh (Roman) string if there is one, else a Windows one
 * whose characters all fit in a byte. */
static inline void fs_name(FsFork *f, uint32_t at, uint32_t len, int id, uint8_t *out)
{
    uint8_t h[12], text[126];
    int count, best = 0;
    uint32_t strings;
    out[0] = 0;
    if (len < 6 || !fs_read(f, at, h, 6))
        return;
    count = (int)rf_be16(h + 2);
    strings = rf_be16(h + 4);
    for (int i = 0; i < count && i < 256 && 6u + 12u * (uint32_t)(i + 1) <= len && best < 2; i++) {
        uint32_t platform, encoding, n, off;
        int rank, m, ok = 1;
        if (!fs_read(f, at + 6u + 12u * (uint32_t)i, h, 12))
            return;
        platform = rf_be16(h);
        encoding = rf_be16(h + 2);
        if ((int)rf_be16(h + 6) != id)
            continue;
        rank = platform == 1 && encoding == 0 ? 2 : platform == 3 ? 1 : 0;
        if (rank <= best)
            continue;
        n = rf_be16(h + 8);
        off = strings + rf_be16(h + 10);
        if (off > len || n > len - off)
            continue;
        if (n > (rank == 2 ? 63u : 126u))
            n = rank == 2 ? 63u : 126u;
        if (!fs_read(f, at + off, text, n))
            continue;
        m = 0;
        if (rank == 2) {
            for (uint32_t k = 0; k < n; k++)
                out[1 + m++] = text[k];
        } else {
            for (uint32_t k = 0; k + 1 < n && m < 63; k += 2) {
                if (text[k])
                    ok = 0;
                out[1 + m++] = text[k + 1];
            }
        }
        if (ok && m) {
            out[0] = (uint8_t)m;
            best = rank;
        }
    }
}

/* Fills ref from the sfnt at [at, at + len): glyphs, kerning, style, maker, and the family's name when
 * ref has none yet. */
static inline void fs_sfnt(FsFork *f, uint32_t at, uint32_t len, FsRef *ref)
{
    uint32_t off, n;
    ref->kind |= kFsHasTrueType;
    if (fs_table(f, at, len, 0x6D617870u /* 'maxp' */, &off, &n) && n >= 6) {
        uint8_t h[2];
        if (fs_read(f, off + 4, h, 2))
            ref->glyphs = (uint16_t)rf_be16(h);
    }
    if (fs_table(f, at, len, 0x636D6170u /* 'cmap' */, &off, &n))
        ref->glyph_hash = fs_hash_range(f, off, n);
    if (fs_table(f, at, len, 0x6B65726Eu /* 'kern' */, &off, &n)) {
        ref->kerning = 1;
        ref->kern_hash = fs_hash_range(f, off, n);
    }
    if (fs_table(f, at, len, 0x6E616D65u /* 'name' */, &off, &n)) {
        if (!ref->family[0])
            fs_name(f, off, n, 1, ref->family);
        fs_name(f, off, n, 2, ref->style);
        fs_name(f, off, n, 8, ref->foundry);
    }
}

static inline void fs_clear_ref(FsRef *ref)
{
    ref->kind = ref->kerning = 0;
    ref->glyphs = 0;
    ref->glyph_hash = ref->kern_hash = 0;
    ref->family[0] = ref->style[0] = ref->foundry[0] = 0;
}

/* How many families the fork has: one for each 'FOND', or, without any, one for each 'sfnt'. */
static inline int fs_families(const FsFork *f)
{
    int n;
    if (fs_refs(f, 0x464F4E44u /* 'FOND' */, &n))
        return n;
    (void)fs_refs(f, 0x73666E74u /* 'sfnt' */, &n);
    return n;
}

/* Family `index` (from 0). 1 if ref was filled. */
static inline int fs_family(FsFork *f, int index, FsRef *ref)
{
    int fonds, sfnts, entries;
    uint32_t fond_list = fs_refs(f, 0x464F4E44u, &fonds);
    uint32_t sfnt_list = fs_refs(f, 0x73666E74u, &sfnts);
    uint32_t at, len, sfnt_ref = 0;
    uint8_t head[54];
    fs_clear_ref(ref);
    if (!fond_list) {
        if (index < 0 || index >= sfnts || !fs_data(f, sfnt_list + 12u * (uint32_t)index, &at, &len))
            return 0;
        fs_sfnt(f, at, len, ref);
        if (!ref->family[0])
            (void)fs_res_name(f, sfnt_list + 12u * (uint32_t)index, ref->family);
        return ref->family[0] != 0;
    }
    if (index < 0 || index >= fonds)
        return 0;
    (void)fs_res_name(f, fond_list + 12u * (uint32_t)index, ref->family);
    if (!fs_data(f, fond_list + 12u * (uint32_t)index, &at, &len) || len < 54 || !fs_read(f, at, head, 54))
        return ref->family[0] != 0;
    /* the font association table follows the 52-byte header: count - 1, then size, style, ID */
    entries = (int)((rf_be16(head + 52) + 1u) & 0xFFFFu);
    for (int i = 0; i < entries && i < 512 && 54u + 6u * (uint32_t)(i + 1) <= len; i++) {
        uint8_t e[6];
        if (!fs_read(f, at + 54u + 6u * (uint32_t)i, e, 6))
            break;
        if (rf_be16(e) == 0) { /* size 0: an outline font */
            uint32_t r = fs_by_id(f, sfnt_list, sfnts, (uint16_t)rf_be16(e + 4));
            if (r && (!sfnt_ref || rf_be16(e + 2) == 0))
                sfnt_ref = r; /* the plain style's if there is one */
        } else {
            ref->kind |= kFsHasBitmap;
        }
    }
    {
        uint32_t kern = rf_be32(head + 16 + 4); /* ffKernOff, at 20 */
        if (kern && kern < len) {
            ref->kerning = 1;
            ref->kern_hash = fs_hash_range(f, at + kern, len - kern);
        }
    }
    if (sfnt_ref) {
        uint32_t sat, slen;
        if (fs_data(f, sfnt_ref, &sat, &slen))
            fs_sfnt(f, sat, slen, ref);
    }
    return ref->family[0] != 0;
}

/* The reference as bytes (at most kFsMaxRef), with the parts whose boxes are off left out. */
static inline int fs_flatten(const FsRef *ref, int options, uint8_t *out)
{
    int at = 0;
    out[at++] = 1; /* layout */
    out[at++] = (uint8_t)options;
    out[at++] = (uint8_t)((options & kFsType) ? ref->kind : 0);
    out[at++] = (uint8_t)((options & kFsKerning) ? ref->kerning : 0);
    rf_put16(out + at, (options & kFsGlyphs) ? ref->glyphs : 0u);
    at += 2;
    rf_put32(out + at, (options & kFsGlyphs) ? ref->glyph_hash : 0);
    at += 4;
    rf_put32(out + at, (options & kFsKerning) ? ref->kern_hash : 0);
    at += 4;
    {
        const uint8_t *s[3];
        int on[3];
        s[0] = ref->family;
        on[0] = options & kFsNames;
        s[1] = ref->style;
        on[1] = options & kFsNames;
        s[2] = ref->foundry;
        on[2] = options & kFsFoundry;
        for (int i = 0; i < 3; i++) {
            int n = on[i] ? s[i][0] : 0;
            out[at++] = (uint8_t)n;
            rf_copy(out + at, s[i] + 1, n);
            at += n;
        }
    }
    return at;
}

static inline int fs_profile_start(uint8_t *buf, int cap, int options)
{
    static const uint8_t key[] = "FontSync options";
    uint8_t v = (uint8_t)options;
    int len = rf_init(buf, cap, "FSPf", 1);
    if (!len || !rf_append(buf, &len, cap, key, 16, 0, &v, 1))
        return 0;
    return len;
}

/* Adds a family; 1 if there was room (and fewer than kFsMaxFonts). */
static inline int fs_profile_add(uint8_t *buf, int *len, int cap, const FsRef *ref, int options)
{
    uint8_t flat[kFsMaxRef];
    int n;
    if (rf_count(buf) - 1 >= kFsMaxFonts || !ref->family[0])
        return 0;
    n = fs_flatten(ref, options, flat);
    return rf_append(buf, len, cap, ref->family + 1, ref->family[0], 0, flat, n);
}

/* ---- the window ---- */
enum {
    kFyHeight = 236,
    kFyCheckLeft = 24,
    kFyCheckTop = 72, /* the first box's middle line */
    kFyCheckStep = 20,
    kFyButtonLeft = 276,
    kFyButtonTop = 178,
    kFyButtonRight = 406,
    kFyButtonBottom = 196,
    kFyMessageY = 218
};

static inline const char *fs_box_title(int i)
{
    static const char *const titles[kFsBoxes] = {"Font type", "Glyph information", "Kerning", "Font names",
                                                 "Font foundry"};
    return titles[i];
}

/* The check box at (h, v), or -1. */
static inline int fs_hit_box(int h, int v)
{
    for (int i = 0; i < kFsBoxes; i++) {
        int mid = kFyCheckTop + i * kFyCheckStep;
        if (h >= kFyCheckLeft && h < kFyCheckLeft + 160 && v >= mid - 8 && v < mid + 8)
            return i;
    }
    return -1;
}

static inline int fs_on_button(int h, int v)
{
    return h >= kFyButtonLeft && h < kFyButtonRight && v >= kFyButtonTop && v < kFyButtonBottom;
}

#endif /* COPLAND_FONTSYNC_LOGIC_H */

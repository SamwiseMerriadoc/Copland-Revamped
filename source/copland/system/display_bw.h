/* ---------------------------------------------------------------------------------------------------
 * Black & White on a display whose hardware has no 1-bit mode: 256 grays with a colour table of two
 * colours, set through the Color Manager. Shared by the "Sounds & Monitors" control panel and its
 * start-up program, so that both set the same table. VERIFIED on the Power Mac 7500 (run
 * 20261222_202011_bw2_pm7500): the table holds through Finder clicks, a new window and a switch of
 * programs, and setting the grays back works.
 *
 * With SM_HOST_TEST only the table logic is compiled.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_DISPLAY_BW_H
#define COPLAND_DISPLAY_BW_H

#include <stdint.h>

/* The panel's preferences file (a Pascal string): the start-up program reads its "bw=" line. */
#define DBW_PREFS_NAME "\x1D" "Sounds & Monitors Preferences"

/* Packed to 2 bytes, as the Toolbox lays these records out. MSVC (the host test) takes a pragma instead. */
#ifdef _MSC_VER
#define DBW_PACKED
#pragma pack(push, 2)
#else
#define DBW_PACKED __attribute__((packed, aligned(2)))
#endif

typedef struct DBW_PACKED {
    int16_t value;
    uint16_t red, green, blue;
} DBWSpec;

/* A ColorTable: size is the number of entries less one. */
typedef struct DBW_PACKED {
    uint32_t seed;
    uint16_t flags;
    int16_t size;
    DBWSpec table[1];
} DBWTable;

#ifdef _MSC_VER
#pragma pack(pop)
#endif

enum { kDBWEntries = 256 };

/* The two-colour value of a colour: white from half brightness up, black below. */
static inline uint16_t dbw_level(uint16_t red, uint16_t green, uint16_t blue)
{
    uint32_t level = ((uint32_t)red * 30u + (uint32_t)green * 59u + (uint32_t)blue * 11u) / 100u;
    return level >= 0x8000u ? 0xFFFFu : 0u;
}

/* 1 if every one of the n entries is black or white. */
static inline int dbw_only_two(const DBWSpec *t, int n)
{
    for (int i = 0; i < n; i++) {
        uint16_t v = t[i].red;
        if ((v != 0 && v != 0xFFFFu) || t[i].green != v || t[i].blue != v)
            return 0;
    }
    return n > 0;
}

static inline void dbw_make_two(const DBWSpec *from, DBWSpec *to, int n)
{
    for (int i = 0; i < n; i++) {
        uint16_t v = dbw_level(from[i].red, from[i].green, from[i].blue);
        to[i].value = (int16_t)i;
        to[i].red = to[i].green = to[i].blue = v;
    }
}

#ifndef SM_HOST_TEST
extern void SetEntries(int16_t start, int16_t count, DBWSpec *table);
extern void *GetGDevice(void);
extern void SetGDevice(void *device);
extern DBWTable **GetCTable(int16_t id);
extern void DisposeCTable(DBWTable **table);

/* GDevice: gdFlags at 20, gdPMap at 22. PixMap: pixelSize at 32, pmTable at 42. */
static inline const uint8_t *dbw_pixmap(void *gd)
{
    const uint8_t *device = *(const uint8_t *const *)gd;
    return **(const uint8_t *const *const *)(const void *)(device + 22);
}

static inline int dbw_bits(void *gd)
{
    return *(const int16_t *)(const void *)(dbw_pixmap(gd) + 32);
}

static inline int dbw_colour(void *gd)
{
    return *(const int16_t *)(const void *)(*(const uint8_t *const *)gd + 20) & 1;
}

static inline const DBWTable *dbw_table(void *gd)
{
    const DBWTable *const *h;
    __builtin_memcpy(&h, dbw_pixmap(gd) + 42, sizeof h);
    return h ? *h : 0;
}

static inline int dbw_count(const DBWTable *t)
{
    return t->size < 0 ? 0 : t->size >= kDBWEntries ? kDBWEntries : t->size + 1;
}

/* 1 if the display is at 8 bits and shows nothing but black and white. */
static inline int dbw_is_on(void *gd)
{
    const DBWTable *t = dbw_bits(gd) == 8 ? dbw_table(gd) : 0;
    return t && dbw_only_two(t->table, dbw_count(t));
}

static inline void dbw_set_entries(void *gd, DBWSpec *table, int n)
{
    void *old = GetGDevice();
    SetGDevice(gd);
    SetEntries(0, (int16_t)(n - 1), table);
    SetGDevice(old);
}

/* The table handed to SetEntries. Color Manager calls can move memory, so the entries of a resource's or
 * device's table are copied here first and never passed by a pointer into a relocatable block. */
static DBWSpec dbw_entries[kDBWEntries];

/* The display is at 256 grays: make it black and white. */
static inline void dbw_set_two(void *gd)
{
    const DBWTable *t = dbw_table(gd);
    if (!t)
        return;
    int n = dbw_count(t);
    dbw_make_two(t->table, dbw_entries, n);
    dbw_set_entries(gd, dbw_entries, n);
}

/* Put the standard table of 256 colours or grays back. */
static inline void dbw_set_standard(void *gd, int colour)
{
    DBWTable **h = GetCTable((int16_t)(colour ? 8 : 40));
    if (!h)
        return;
    int n = dbw_count(*h);
    for (int i = 0; i < n; i++) {
        volatile const DBWSpec *from = &(*h)->table[i]; /* volatile: keep GCC from calling memcpy */
        dbw_entries[i].value = from->value;
        dbw_entries[i].red = from->red;
        dbw_entries[i].green = from->green;
        dbw_entries[i].blue = from->blue;
    }
    DisposeCTable(h);
    dbw_set_entries(gd, dbw_entries, n);
}
#endif /* SM_HOST_TEST */
#endif

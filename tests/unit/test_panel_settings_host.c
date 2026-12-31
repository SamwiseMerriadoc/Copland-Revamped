/*
 * Host test of what the control panels call for their settings: time_zone.h, shutdown_state.h and
 * documents_folder.h, against a made-up location record and a made-up disk.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TIME_ZONE_SYSTEM
#include "../../source/copland/system/time_zone.h"

/* the types and constants the file headers ask for (settings_files.h) */
typedef int16_t OSErr;
typedef uint8_t Boolean;
typedef struct {
    int16_t vRefNum;
    int32_t dir;
    char name[40];
} FSSpec;
enum { noErr = 0, fnfErr = -43, dupFNErr = -48 };
enum { fsRdPerm = 1, fsRdWrPerm = 3 };
enum { kOnSystemDisk = -32768 };
#define FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define PK_FN static inline
#define SM_FN static inline
#include "../../source/copland/system/shutdown_state.h"
#include "../../source/copland/system/documents_folder.h"

static int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/* ---- the location record ---- */
static TzLocation g_loc;
static int g_refuse_write;

void ReadLocation(TzLocation *l)
{
    *l = g_loc;
}

void WriteLocation(const TzLocation *l)
{
    if (!g_refuse_write)
        g_loc = *l;
}

/* ---- the disk: items of two folders, the root (2) and Preferences (42) ---- */
enum { kItems = 8, kPrefsFolder = 42, kSize = 64 };

typedef struct {
    int used, folder;
    int32_t dir, len;
    char name[40], data[kSize];
} Item;

static Item items[kItems];
static int fail_write, flushes, open_files;
static int open_item;

static Item *find(int32_t dir, const char *name)
{
    for (int i = 0; i < kItems; i++)
        if (items[i].used && items[i].dir == dir && !strcmp(items[i].name, name))
            return &items[i];
    return 0;
}

static Item *make(int32_t dir, const char *name, int folder)
{
    for (int i = 0; i < kItems; i++)
        if (!items[i].used) {
            memset(&items[i], 0, sizeof items[i]);
            items[i].used = 1;
            items[i].folder = folder;
            items[i].dir = dir;
            memcpy(items[i].name, name, strlen(name) + 1);
            return &items[i];
        }
    return 0;
}

OSErr FindFolder(int16_t vRefNum, uint32_t type, Boolean create, int16_t *vref, int32_t *dir)
{
    (void)create;
    CHECK(vRefNum == kOnSystemDisk && type == FOURCC('p', 'r', 'e', 'f'));
    *vref = -1;
    *dir = kPrefsFolder;
    return noErr;
}

OSErr FSMakeFSSpec(int16_t vref, int32_t dir, const uint8_t *name, FSSpec *spec)
{
    memset(spec, 0, sizeof *spec);
    spec->vRefNum = vref;
    spec->dir = dir;
    memcpy(spec->name, name + 1, name[0]);
    return find(dir, spec->name) ? noErr : fnfErr;
}

OSErr FSpGetFInfo(const FSSpec *spec, void *info)
{
    Item *it = find(spec->dir, spec->name);
    memset(info, 0, 16);
    return it && !it->folder ? noErr : fnfErr;
}

OSErr FSpCreate(const FSSpec *spec, uint32_t creator, uint32_t type, int16_t script)
{
    (void)creator, (void)type, (void)script;
    if (find(spec->dir, spec->name))
        return dupFNErr;
    return make(spec->dir, spec->name, 0) ? noErr : -34;
}

OSErr FSpDirCreate(const FSSpec *spec, int16_t script, int32_t *made)
{
    (void)script;
    if (find(spec->dir, spec->name))
        return dupFNErr;
    *made = 77;
    return make(spec->dir, spec->name, 1) ? noErr : -34;
}

OSErr FSpDelete(const FSSpec *spec)
{
    Item *it = find(spec->dir, spec->name);
    if (!it)
        return fnfErr;
    it->used = 0;
    return noErr;
}

OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *ref)
{
    Item *it = find(spec->dir, spec->name);
    (void)permission;
    if (!it || it->folder)
        return fnfErr;
    open_item = (int)(it - items);
    *ref = 5;
    open_files++;
    return noErr;
}

OSErr FSRead(int16_t ref, int32_t *count, void *buffer)
{
    Item *it = &items[open_item];
    int32_t n = it->len < *count ? it->len : *count;
    OSErr err = n < *count ? -39 : noErr;
    (void)ref;
    memcpy(buffer, it->data, (size_t)n);
    *count = n;
    return err;
}

OSErr SetEOF(int16_t ref, int32_t eof)
{
    (void)ref;
    items[open_item].len = eof;
    return noErr;
}

OSErr FSWrite(int16_t ref, int32_t *count, const void *buffer)
{
    Item *it = &items[open_item];
    (void)ref;
    if (fail_write || *count > kSize)
        return -34;
    memcpy(it->data, buffer, (size_t)*count);
    it->len = *count;
    return noErr;
}

OSErr FSClose(int16_t ref)
{
    (void)ref;
    open_files--;
    return noErr;
}

OSErr FlushVol(const uint8_t *name, int16_t vref)
{
    (void)name, (void)vref;
    flushes++;
    return noErr;
}

static int holds(const char *file, const char *text)
{
    Item *it = find(kPrefsFolder, file);
    return it && it->len == (int32_t)strlen(text) && !memcmp(it->data, text, strlen(text));
}

/* ---- the tests ---- */
static void test_time_zone(void)
{
    char text[kTzTextBytes];
    CHECK(tz_offset(0x00FFFFFFu) == -1 && tz_offset(0x80FFB9B0u) == -18000 && tz_offset(0x00004D58u) == 19800);
    CHECK(tz_daylight(0x80FFB9B0u) && !tz_daylight(0x00FFB9B0u));
    CHECK(tz_with_offset(0x80000000u, -18000) == 0x80FFB9B0u);
    CHECK(tz_with_daylight(0x00FFB9B0u, 1) == 0x80FFB9B0u && tz_with_daylight(0x80FFB9B0u, 0) == 0x00FFB9B0u);
    CHECK(tz_offset_valid(0) && tz_offset_valid(kTzLowest) && tz_offset_valid(kTzHighest));
    CHECK(tz_offset_valid(20700) && !tz_offset_valid(100) && !tz_offset_valid(kTzHighest + 900) &&
          !tz_offset_valid(kTzLowest - 900));
    CHECK(tz_step(0, 1) == 1800 && tz_step(0, -1) == -1800 && tz_step(-18000, 1) == -16200);
    CHECK(tz_step(20700, 1) == 21600 && tz_step(20700, -1) == 19800); /* 05:45 */
    CHECK(tz_step(-12600 - 900, 1) == -12600 && tz_step(-12600 - 900, -1) == -14400);
    CHECK(tz_step(kTzHighest, 1) == kTzLowest && tz_step(kTzLowest, -1) == kTzHighest);
    int32_t up = kTzLowest, down = kTzHighest; /* the whole range once, each way */
    for (int i = 0; i < 52; i++) {
        up = tz_step(up, 1);
        down = tz_step(down, -1);
        CHECK(tz_offset_valid(up) && tz_offset_valid(down));
    }
    CHECK(up == kTzHighest && down == kTzLowest);
    tz_format(text, -1800);
    CHECK(strcmp(text, "GMT-00:30") == 0);
    tz_format(text, 19800);
    CHECK(!strcmp(text, "GMT+05:30"));
    tz_format(text, -28800);
    CHECK(!strcmp(text, "GMT-08:00"));
    tz_format(text, -30);
    CHECK(!strcmp(text, "GMT+00:00"));

    g_loc.latitude = 11;
    g_loc.longitude = -22;
    g_loc.delta = 0x80000000u;
    CHECK(tz_set_offset(-18000) && g_loc.delta == 0x80FFB9B0u && g_loc.latitude == 11 && g_loc.longitude == -22);
    CHECK(!tz_set_offset(100) && g_loc.delta == 0x80FFB9B0u);
    CHECK(tz_set_daylight(0) && g_loc.delta == 0x00FFB9B0u);
    g_refuse_write = 1;
    CHECK(!tz_set_offset(3600) && !tz_set_daylight(1) && g_loc.delta == 0x00FFB9B0u);
    g_refuse_write = 0;
}

static void test_shutdown_state(void)
{
    memset(items, 0, sizeof items);
    flushes = 0;
    CHECK(!shutdown_warning_is_on());
    CHECK(shutdown_warning_set(1) && shutdown_warning_is_on() && holds("Shut Down Warning Preferences", "warn=1\n"));
    CHECK(shutdown_warning_set(0) && !shutdown_warning_is_on());
    /* no state file yet: nothing is known */
    CHECK(!shutdown_session_begin() && holds("Shut Down State", "running=1\n"));
    CHECK(shutdown_session_begin()); /* the power was lost */
    shutdown_session_end();
    CHECK(holds("Shut Down State", "running=0\n") && !shutdown_session_begin());
    CHECK(flushes >= 6 && open_files == 0);
    fail_write = 1;
    CHECK(!shutdown_warning_set(1) && open_files == 0);
    fail_write = 0;
}

static void test_documents_folder(void)
{
    memset(items, 0, sizeof items);
    CHECK(!documents_folder_is_on() && documents_folder_set(0));
    CHECK(documents_folder_set(1) && documents_folder_is_on());
    CHECK(find(kRootFolderID, "Documents") && find(kRootFolderID, "Documents")->folder);
    CHECK(find(kPrefsFolder, "Documents Folder On") != 0);
    CHECK(documents_folder_set(1)); /* again: both are there */
    CHECK(documents_folder_set(0) && !documents_folder_is_on());
    CHECK(find(kRootFolderID, "Documents") != 0); /* the folder and what is in it stay */

    /* a file of the folder's name at the root: the setting cannot be turned on and does not show as on */
    memset(items, 0, sizeof items);
    CHECK(make(kRootFolderID, "Documents", 0) != 0);
    CHECK(!documents_folder_set(1) && !documents_folder_is_on());
    CHECK(find(kPrefsFolder, "Documents Folder On") == 0);
    CHECK(make(kPrefsFolder, "Documents Folder On", 0) != 0); /* left from before the file came */
    CHECK(!documents_folder_is_on());
    find(kRootFolderID, "Documents")->folder = 1;
    CHECK(documents_folder_is_on());
}

int main(void)
{
    test_time_zone();
    test_shutdown_state();
    test_documents_folder();
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}

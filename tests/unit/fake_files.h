/*
 * A made-up start disk for the host tests of the panels' services: the File Manager calls that the service
 * headers use, on folders and files with Finder information, and (when gProtects) the file system's rule of
 * the file "(Protected)". The test includes this file first, then the header under test.
 */
#ifndef COPLAND_TEST_FAKE_FILES_H
#define COPLAND_TEST_FAKE_FILES_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef int16_t OSErr;
typedef uint8_t Boolean;
typedef struct {
    int16_t vRefNum;
    int32_t dir;
    char name[64];
} FSSpec;
enum { noErr = 0, fnfErr = -43, dupFNErr = -48 };
enum { fsRdPerm = 1, fsRdWrPerm = 3 };
enum { kOnSystemDisk = -32768 };
#define FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define PK_FN static inline
#define SM_FN static inline

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

enum { kRoot = 2, kItems = 24, kData = 512, kVref = -1 };
typedef struct {
    int used, folder;
    int32_t id, parent, len;
    char name[64], data[kData];
    uint8_t info[16];
} Item;

static Item gDisk[kItems];
static int32_t gNextID;
static int gProtects, gFailSetInfo, gFlushes, gOpen;
static OSErr gRefusal; /* what a held item's delete answers */
static int32_t gSystem, gPrefs, gTemp, gExtensions; /* 0: there is no such folder */

static Item *item_in(int32_t parent, const char *name)
{
    for (int i = 0; i < kItems; i++)
        if (gDisk[i].used && gDisk[i].parent == parent && !strcmp(gDisk[i].name, name))
            return &gDisk[i];
    return 0;
}

static Item *add_item(int32_t parent, const char *name, int folder)
{
    for (int i = 0; i < kItems; i++)
        if (!gDisk[i].used) {
            memset(&gDisk[i], 0, sizeof gDisk[i]);
            gDisk[i].used = 1;
            gDisk[i].folder = folder;
            gDisk[i].parent = parent;
            gDisk[i].id = gNextID++;
            memcpy(gDisk[i].name, name, strlen(name) + 1);
            return &gDisk[i];
        }
    return 0;
}

static void fake_disk(void)
{
    memset(gDisk, 0, sizeof gDisk);
    gNextID = 16;
    gProtects = gFailSetInfo = gFlushes = gOpen = 0;
    /* The file system's status is permErr, 0xF500FFCA; on the machine the program gets wrPermErr, -61
     * (measured with the File Manager on all three machines, 2026-12-24), not permErr -54. */
    gRefusal = -61;
    gSystem = add_item(kRoot, "Mac OS Folder", 1)->id;
    gPrefs = add_item(gSystem, "Preferences", 1)->id;
    gExtensions = add_item(gSystem, "Extensions", 1)->id;
    gTemp = add_item(kRoot, "Temporary Items", 1)->id;
}

OSErr FindFolder(int16_t vRefNum, uint32_t type, Boolean create, int16_t *vref, int32_t *dir)
{
    (void)create;
    CHECK(vRefNum == kOnSystemDisk);
    *vref = kVref;
    *dir = type == FOURCC('m', 'a', 'c', 's') ? gSystem : type == FOURCC('p', 'r', 'e', 'f') ? gPrefs
           : type == FOURCC('t', 'e', 'm', 'p') ? gTemp : type == FOURCC('e', 'x', 't', 'n') ? gExtensions : 0;
    return *dir ? noErr : fnfErr;
}

/* A name, or a partial path ":Folder:Name" below dir. */
OSErr FSMakeFSSpec(int16_t vref, int32_t dir, const uint8_t *name, FSSpec *spec)
{
    char path[256], *at = path, *next;
    memset(spec, 0, sizeof *spec);
    memcpy(path, name + 1, name[0]);
    path[name[0]] = 0;
    CHECK(strlen(path) == name[0]); /* the length byte is right */
    if (*at == ':')
        at++;
    while ((next = strchr(at, ':')) != 0) {
        Item *folder;
        *next = 0;
        folder = item_in(dir, at);
        if (!folder || !folder->folder)
            return -120; /* dirNFErr */
        dir = folder->id;
        at = next + 1;
    }
    spec->vRefNum = vref;
    spec->dir = dir;
    memcpy(spec->name, at, strlen(at) + 1);
    return item_in(dir, at) ? noErr : fnfErr;
}

OSErr FSpCreate(const FSSpec *spec, uint32_t creator, uint32_t type, int16_t script)
{
    Item *it;
    (void)script;
    if (item_in(spec->dir, spec->name))
        return dupFNErr;
    it = add_item(spec->dir, spec->name, 0);
    if (!it)
        return -34;
    memcpy(it->info, &type, 4);
    memcpy(it->info + 4, &creator, 4);
    return noErr;
}

OSErr FSpDirCreate(const FSSpec *spec, int16_t script, int32_t *made)
{
    Item *it;
    (void)script;
    if (item_in(spec->dir, spec->name))
        return dupFNErr;
    it = add_item(spec->dir, spec->name, 1);
    if (!it)
        return -34;
    *made = it->id;
    return noErr;
}

/* The rule: an item, or a folder, is held when the folder it is in (or itself) has the marker. */
static int held(const Item *it)
{
    const Item *marker;
    uint32_t type = FOURCC('p', 'r', 'o', 't'), creator = FOURCC('k', 'r', 'n', 'l');
    int32_t dirs[2] = {it->parent, it->folder ? it->id : 0};
    if (!gProtects || !strcmp(it->name, "(Protected)"))
        return 0;
    for (int i = 0; i < 2; i++) {
        marker = dirs[i] ? item_in(dirs[i], "(Protected)") : 0;
        if (marker && !memcmp(marker->info, &type, 4) && !memcmp(marker->info + 4, &creator, 4))
            return 1;
    }
    return 0;
}

OSErr FSpDelete(const FSSpec *spec)
{
    Item *it = item_in(spec->dir, spec->name);
    if (!it)
        return fnfErr;
    if (held(it))
        return gRefusal;
    if (it->folder)
        for (int i = 0; i < kItems; i++)
            if (gDisk[i].used && gDisk[i].parent == it->id)
                return -47;
    it->used = 0;
    return noErr;
}

OSErr FSpGetFInfo(const FSSpec *spec, void *info)
{
    Item *it = item_in(spec->dir, spec->name);
    if (!it || it->folder)
        return fnfErr;
    memcpy(info, it->info, 16);
    return noErr;
}

OSErr FSpSetFInfo(const FSSpec *spec, const void *info)
{
    Item *it = item_in(spec->dir, spec->name);
    if (!it || gFailSetInfo)
        return fnfErr;
    memcpy(it->info, info, 16);
    return noErr;
}

static Item *gOpened;

OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *ref)
{
    (void)permission;
    gOpened = item_in(spec->dir, spec->name);
    if (!gOpened || gOpened->folder)
        return fnfErr;
    *ref = 5;
    gOpen++;
    return noErr;
}

OSErr FSRead(int16_t ref, int32_t *count, void *buffer)
{
    int32_t n = gOpened->len < *count ? gOpened->len : *count;
    OSErr err = n < *count ? -39 : noErr;
    (void)ref;
    memcpy(buffer, gOpened->data, (size_t)n);
    *count = n;
    return err;
}

OSErr SetEOF(int16_t ref, int32_t eof)
{
    (void)ref;
    gOpened->len = eof;
    return noErr;
}

OSErr FSWrite(int16_t ref, int32_t *count, const void *buffer)
{
    (void)ref;
    if (*count > kData)
        return -34;
    memcpy(gOpened->data, buffer, (size_t)*count);
    gOpened->len = *count;
    return noErr;
}

OSErr FSClose(int16_t ref)
{
    (void)ref;
    gOpen--;
    return noErr;
}

OSErr FlushVol(const uint8_t *name, int16_t vref)
{
    (void)name, (void)vref;
    gFlushes++;
    return noErr;
}

static inline int items_in(int32_t parent)
{
    int n = 0;
    for (int i = 0; i < kItems; i++)
        n += gDisk[i].used && gDisk[i].parent == parent;
    return n;
}

#endif /* COPLAND_TEST_FAKE_FILES_H */

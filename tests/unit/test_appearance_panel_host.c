/*
 * Host test of what "Appearance" decides and draws (source/copland/system/appearance_panel_logic.h):
 * which files are themes, their order, the marked one, the list and its scrolling, that the greyed parts
 * do not answer, the line about a restart, the two preferences files and their failures (on a fake
 * Toolbox), with what "Control Panels Startup" records there at a start, the disclaimer and the window.
 *
 * Not run by ctest:
 *   test_appearance_panel_host --mvg FONT_TTF OUT.mvg  an ImageMagick drawing of the window, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include "small_panel_preview.h"
#include "../../source/copland/system/appearance_panel_logic.h"

#define TYPE(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

static ApList gList;

static int add(const char *name, uint32_t type, int folder)
{
    return ap_add(&gList, (const uint8_t *)name, (int)strlen(name), type, folder);
}

static int place_is(int i, const char *name)
{
    const uint8_t *p = ap_name(&gList, i);
    return p[0] == strlen(name) && memcmp(p + 1, name, p[0]) == 0;
}

/* The two themes of the system, added in the other order. */
static void two_themes(void)
{
    ap_clear(&gList);
    CHECK(add("Z Theme", TYPE('t', 'h', 'm', 'e'), 0) == 1);
    CHECK(add("Default Theme", TYPE('t', 'h', 'm', 'e'), 0) == 1);
    ap_sort(&gList);
}

static void test_filter_order_and_cut(void)
{
    static const uint32_t others[] = {TYPE('T', 'E', 'X', 'T'), TYPE('T', 'H', 'M', 'E'), TYPE('t', 'h', 'm', ' '),
                                      TYPE('p', 'r', 'o', 'f'), 0};
    ap_clear(&gList);
    for (size_t i = 0; i < sizeof others / sizeof others[0]; i++)
        CHECK(add("not one", others[i], 0) == 0);
    CHECK(add("a folder", TYPE('t', 'h', 'm', 'e'), 1) == 0 && gList.count == 0);
    CHECK(add("wide", TYPE('t', 'h', 'm', 'e'), 0) == 1);
    CHECK(add("Basic", TYPE('t', 'h', 'm', 'e'), 0) == 1);
    CHECK(add("apple", TYPE('t', 'h', 'm', 'e'), 0) == 1);
    CHECK(add("zz a name of more than thirty-one bytes", TYPE('t', 'h', 'm', 'e'), 0) == 1);
    ap_sort(&gList);
    CHECK(gList.count == 4 && place_is(0, "apple") && place_is(1, "Basic") && place_is(2, "wide"));
    CHECK(ap_name(&gList, 3)[0] == kSpNameBytes && memcmp(ap_name(&gList, 3) + 1, "zz a name", 9) == 0);
    for (int i = gList.count; i < kApMaxThemes; i++)
        CHECK(add("x", TYPE('t', 'h', 'm', 'e'), 0) == 1);
    CHECK(kApMaxThemes == 16 && add("one more", TYPE('t', 'h', 'm', 'e'), 0) == 0 && gList.count == 16);
    /* a long name is cut to the row, and ends in an ellipsis */
    char words[kSpNameBytes + 1];
    sp_fit(words, (const uint8_t *)"\x0D" "Default Theme", 50);
    CHECK((int)strlen(words) * kCharWidth <= 50 && (unsigned char)words[strlen(words) - 1] == 0xC9);
}

/* 1 if the mark and the line under the list are as given for the 'sthm' file's name (NULL: no 'sthm'). */
static int marked(const uint8_t *file, const uint8_t *in_use, int row, int restart)
{
    uint8_t chosen[kSpNameBytes + 1];
    ap_theme_name(chosen, file);
    return ap_find(&gList, chosen) == row && ap_needs_restart(1, chosen, in_use) == restart;
}

static void test_mark_and_restart(void)
{
    static const uint8_t def[] = "\x0D" "Default Theme", z[] = "\x07" "Z Theme", lower[] = "\x07" "z theme";
    static const uint8_t none[] = "\x07" "Q Theme", empty[] = "";
    two_themes();
    CHECK(marked(z, def, 1, 1) && marked(z, z, 1, 0));
    CHECK(marked(lower, z, 1, 0));
    /* no 'sthm', or one that does not resolve: the default */
    CHECK(marked(0, def, 0, 0) && marked(empty, def, 0, 0) && marked(0, z, 0, 1));
    CHECK(marked(def, def, 0, 0));
    CHECK(marked(none, def, -1, 1)); /* a theme that is not listed has no row */
    CHECK(ap_is_default(def) && !ap_is_default(z) && !ap_is_default(empty));
    CHECK(ap_sum(&gList, 0, 0) != ap_sum(&gList, 1, 0) && ap_sum(&gList, -1, 0) != ap_sum(&gList, 0, 0));
    CHECK(ap_sum(&gList, 1, 0) != ap_sum(&gList, 1, 1));
    ap_clear(&gList);
    CHECK(ap_find(&gList, def) == -1);
}

/* ---- a fake Toolbox for appearance_panel_store.h: the two files ---- */
typedef int16_t OSErr;
typedef uint8_t Boolean;
typedef char **Handle;
typedef struct {
    int16_t vRefNum;
    int32_t parID;
    uint8_t name[64];
} FSSpec;
enum { noErr = 0, fnfErr = -43, dupFNErr = -48, fsRdPerm = 1, fsRdWrPerm = 3, kOnSystemDisk = -32768 };
#define FOURCC(a, b, c, d) TYPE(a, b, c, d)

static struct {
    /* the library's file and its 'sthm' */
    int lib_there, lib_locked, lib_unopenable, has_sthm, sthm_broken;
    uint8_t sthm[32];
    /* failures of single calls */
    int no_alias, add_fails, change_fails, resize_fails;
    int no_map; /* the library's file is there with an empty resource fork */
    /* the own file */
    int own_there, own_locked, own_unopenable, read_fails, write_fails, create_fails, writes;
    int no_folder, cur;
    char own[512];
    int32_t own_len;
    /* bookkeeping */
    int open, alias_live, writing;
    int new_has, changes;
    uint8_t new_sthm[32];
    int16_t res_error;
} gFs;
static uint8_t gTarget[32]; /* what the alias in hand stands for */
static char *gMaster = (char *)gTarget;      /* the new alias */
static char gResData[32];                    /* the stored resource, loaded */
static char *gResMaster = gResData;
static int32_t gResSize;

static int is_own(const uint8_t *name)
{
    return name[0] == 28;
}

static OSErr FindFolder(int16_t vref, uint32_t type, Boolean create, int16_t *found, int32_t *dir)
{
    (void)create;
    CHECK(vref == kOnSystemDisk && type == TYPE('p', 'r', 'e', 'f'));
    *found = -1;
    *dir = 9;
    return gFs.no_folder ? -35 : noErr;
}

static int ap_locked(const FSSpec *spec)
{
    return is_own(spec->name) && gFs.own_locked;
}

static OSErr FSpCreate(const FSSpec *spec, uint32_t creator, uint32_t type, int16_t script)
{
    (void)script;
    CHECK(is_own(spec->name) && creator == TYPE('t', 't', 'x', 't') && type == TYPE('T', 'E', 'X', 'T'));
    if (gFs.create_fails)
        return -34;
    if (gFs.own_there)
        return dupFNErr;
    gFs.own_there = 1;
    gFs.own_len = 0;
    return noErr;
}

static OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *ref)
{
    CHECK(is_own(spec->name));
    *ref = 7;
    return gFs.own_unopenable || (permission == fsRdWrPerm && gFs.own_locked) ? -54 : noErr;
}

static OSErr SetEOF(int16_t ref, int32_t end)
{
    (void)ref;
    gFs.own_len = end;
    return noErr;
}

static OSErr FSWrite(int16_t ref, int32_t *count, const void *buffer)
{
    (void)ref;
    gFs.writes++;
    if (gFs.write_fails) {
        *count = 0;
        return -34;
    }
    memcpy(gFs.own, buffer, (size_t)*count);
    gFs.own_len = *count;
    return noErr;
}

static OSErr FSRead(int16_t ref, int32_t *count, void *buffer)
{
    int32_t n = gFs.own_len < *count ? gFs.own_len : *count;
    OSErr err = gFs.read_fails ? -36 : n < *count ? -39 : noErr;
    (void)ref;
    memcpy(buffer, gFs.own, (size_t)n);
    *count = n;
    return err;
}

static OSErr FSClose(int16_t ref)
{
    (void)ref;
    return noErr;
}

static OSErr FlushVol(const uint8_t *volume, int16_t vref)
{
    (void)volume;
    (void)vref;
    return noErr;
}

static int16_t CurResFile(void)
{
    return (int16_t)gFs.cur;
}

static void UseResFile(int16_t ref)
{
    gFs.cur = ref;
}

static int16_t ResError(void)
{
    return gFs.res_error;
}

static void FSpCreateResFile(const FSSpec *spec, uint32_t creator, uint32_t type, int16_t script)
{
    (void)spec;
    (void)script;
    CHECK(creator == TYPE('a', 'p', 'r', 'm') && type == TYPE('p', 'r', 'e', 'f'));
    gFs.lib_there = 1;
    gFs.no_map = 0;
    gFs.res_error = 0;
}

static int16_t FSpOpenResFile(const FSSpec *spec, int8_t permission)
{
    (void)spec;
    if (gFs.lib_unopenable || gFs.no_map) {
        gFs.res_error = gFs.no_map ? -39 : -54;
        return -1;
    }
    gFs.open++;
    gFs.writing = permission == fsRdWrPerm;
    gFs.new_has = gFs.has_sthm;
    memcpy(gFs.new_sthm, gFs.sthm, 32);
    gFs.res_error = 0;
    return 5;
}

/* A locked file takes the calls and keeps its contents. */
static void CloseResFile(int16_t ref)
{
    (void)ref;
    gFs.open--;
    if (gFs.writing && !gFs.lib_locked) {
        gFs.has_sthm = gFs.new_has;
        memcpy(gFs.sthm, gFs.new_sthm, 32);
    }
    gFs.res_error = 0;
}

static Handle Get1Resource(uint32_t type, int16_t id)
{
    CHECK(type == TYPE('s', 't', 'h', 'm') && id == 0 && gFs.open == 1);
    gFs.res_error = gFs.new_has ? 0 : -192;
    if (!gFs.new_has)
        return NULL;
    memcpy(gResData, gFs.new_sthm, 32);
    gResSize = 32;
    return &gResMaster;
}

static int32_t GetHandleSize(Handle h)
{
    return h == &gResMaster ? gResSize : 32;
}

static void SetHandleSize(Handle h, int32_t size)
{
    CHECK(h == &gResMaster);
    if (!gFs.resize_fails)
        gResSize = size;
    else
        gResSize = size - 1;
}

static void ChangedResource(Handle h)
{
    CHECK(h == &gResMaster);
    gFs.changes++;
    gFs.res_error = gFs.change_fails ? -34 : 0;
    if (!gFs.change_fails)
        memcpy(gFs.new_sthm, gResData, 32);
}

static void RemoveResource(Handle h)
{
    (void)h;
    gFs.new_has = 0;
    gFs.res_error = 0;
}

static void AddResource(Handle h, uint32_t type, int16_t id, const uint8_t *name)
{
    (void)h;
    (void)type;
    (void)id;
    (void)name;
    gFs.res_error = gFs.add_fails ? -194 : 0;
    if (gFs.add_fails)
        return;
    gFs.new_has = 1;
    memcpy(gFs.new_sthm, gTarget, 32);
    gFs.alias_live--; /* now the file's */
}

static void DisposeHandle(Handle h)
{
    if (h == &gMaster)
        gFs.alias_live--;
}

static OSErr FSMakeFSSpec(int16_t vref, int32_t folder, const uint8_t *name, FSSpec *spec)
{
    (void)vref;
    (void)folder;
    memcpy(spec->name, name, (size_t)name[0] + 1);
    if (is_own(name))
        return gFs.own_there ? noErr : fnfErr;
    if (name[0] == 22) /* "Appearance Preferences" */
        return gFs.lib_there ? noErr : fnfErr;
    return noErr;
}

static OSErr NewAliasMinimal(const FSSpec *target, Handle *alias)
{
    if (gFs.no_alias)
        return -108;
    memcpy(gTarget, "junk", 4); /* the writer has to make it 0 */
    memcpy(gTarget + 4, target->name, 28);
    gFs.alias_live++;
    *alias = &gMaster;
    return noErr;
}

static OSErr FollowFinderAlias(const FSSpec *from, Handle alias, Boolean logon, FSSpec *target,
                               Boolean *changed)
{
    (void)from;
    CHECK(logon == 0);
    (void)alias;
    *changed = 0;
    if (gFs.sthm_broken)
        return fnfErr;
    memcpy(target->name, gFs.new_sthm + 4, 28);
    return noErr;
}

#define AP_FAKE_TOOLBOX
#include "../../source/copland/system/appearance_panel_store.h"

static const uint8_t kDef[] = "\x0D" "Default Theme", kZ[] = "\x07" "Z Theme", kOther[] = "\x07" "A Theme";

static int is(const uint8_t *name, const uint8_t *want)
{
    return name[0] == want[0] && memcmp(name, want, (size_t)name[0] + 1) == 0;
}

/* One start of the panel. */
typedef struct {
    uint8_t chosen[32], in_use[32];
    int read;
} Run;

static void start(Run *r)
{
    r->read = ap_read_chosen(r->chosen) == kApChoiceRead;
    ap_start_in_use(r->in_use);
    CHECK(gFs.open == 0);
}

static int pick(Run *r, const uint8_t *name)
{
    int failed = ap_write_chosen(1, 40, name);
    r->read = ap_read_chosen(r->chosen) == kApChoiceRead;
    CHECK(gFs.open == 0);
    return failed;
}

static int line(const Run *r)
{
    return ap_needs_restart(r->read, r->chosen, r->in_use);
}

static void set_record(const char *text)
{
    gFs.own_there = 1;
    gFs.own_len = (int32_t)strlen(text);
    memcpy(gFs.own, text, (size_t)gFs.own_len);
}

static int record_is(const char *text)
{
    return gFs.own_there && gFs.own_len == (int32_t)strlen(text) && memcmp(gFs.own, text, strlen(text)) == 0;
}

/* The library's file with "Z Theme" chosen, no record, resource file 2 current. */
static void z_chosen(void)
{
    memset(&gFs, 0, sizeof gFs);
    gFs.cur = 2;
    gFs.lib_there = gFs.has_sthm = 1;
    memcpy(gFs.sthm + 4, kZ, sizeof kZ - 1);
}

/* A start of the system, as "Control Panels Startup" sees it. */
static void system_start(void)
{
    gFs.writes = 0;
    ap_record_start();
    CHECK(gFs.open == 0 && gFs.cur == 2);
}

static void test_record_text(void)
{
    static const char *const bad[] = {"", "inuse=", "inuse=\n", "inuse=Z", "use=Z\n", "inuse=Z\nmore\n",
                                      "garbage\ninuse=Z\n", "inuse=a\tb\n", "clock=7\nticks=8\ninuse=Z\n",
                                      "inuse=abcdefghijklmnopqrstuvwxyz012345\n", "\x01\xFF\x80 garbage"};
    char buf[kApRecordBytes];
    uint8_t name[32] = {0};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        CHECK(ap_record_parse(bad[i], (int)strlen(bad[i]), name) == 0 && name[0] == 0);
    int n = ap_record_text(buf, kZ);
    CHECK(n == 14 && memcmp(buf, "inuse=Z Theme\n", 14) == 0);
    CHECK(ap_record_parse(buf, n, name) && is(name, kZ));
    CHECK(ap_record_parse("inuse=Z Theme\r", 14, name) && is(name, kZ));
    n = ap_record_text(buf, (const uint8_t *)"\x1F" "abcdefghijklmnopqrstuvwxyz01234");
    CHECK(n < kApRecordBytes && ap_record_parse(buf, n, name) && name[0] == 31);
    CHECK(ap_record_parse(buf, kApRecordBytes, name) == 0); /* oversized */
}

static void test_system_start(void)
{
    memset(&gFs, 0, sizeof gFs); /* no file of the library, no record */
    gFs.cur = 2;
    system_start();
    CHECK(gFs.writes == 1 && record_is("inuse=Default Theme\n") && !gFs.lib_there);
    z_chosen();
    system_start();
    CHECK(gFs.writes == 1 && record_is("inuse=Z Theme\n"));
    system_start(); /* unchanged */
    CHECK(gFs.writes == 0 && record_is("inuse=Z Theme\n"));
    gFs.has_sthm = 0; /* the file without the resource */
    system_start();
    CHECK(gFs.writes == 1 && record_is("inuse=Default Theme\n"));
    z_chosen();
    set_record("inuse=Z Theme\n");
    gFs.sthm_broken = 1; /* the theme file is missing: unknown, and the record then says nothing */
    system_start();
    CHECK(gFs.writes == 0 && gFs.own_there && gFs.own_len == 0);
    system_start(); /* and stays so, untouched */
    CHECK(gFs.writes == 0 && gFs.own_len == 0);
    static const char *const damaged[] = {"", "garbage", "inuse=Z The", "clock=1\nticks=2\ninuse=Z\n"};
    for (size_t i = 0; i < sizeof damaged / sizeof damaged[0]; i++) {
        z_chosen();
        set_record(damaged[i]);
        system_start();
        CHECK(gFs.writes == 1 && record_is("inuse=Z Theme\n"));
    }
    z_chosen(); /* oversized */
    gFs.own_there = 1;
    gFs.own_len = (int32_t)sizeof gFs.own;
    system_start();
    CHECK(record_is("inuse=Z Theme\n"));
    for (int i = 0; i < 6; i++) { /* what cannot be read or opened: nothing is written */
        z_chosen();
        set_record("inuse=Old\n");
        gFs.lib_unopenable = i == 0;
        gFs.own_unopenable = i == 1;
        gFs.read_fails = i == 2;
        gFs.no_folder = i == 3;
        gFs.own_locked = i == 4;
        gFs.create_fails = i == 5;
        system_start();
        CHECK(gFs.writes == 0 && record_is("inuse=Old\n"));
    }
    z_chosen(); /* the write fails: what is left says nothing */
    set_record("inuse=Old\n");
    gFs.write_fails = 1;
    system_start();
    CHECK(gFs.writes == 1 && gFs.own_len == 0);
}

/* The count of a start on trial, in the alias's first long word. */
static void test_trial(void)
{
    /* 0 is also what the panel of batch 20 stored (NewAliasMinimal). Anything but 0, 1 and 2 is not a count. */
    static const uint32_t counts[] = {0, 1, 2, 3, 0x00010000u, 0x7474686Du /* 'tthm' */, 0xFFFFFFFFu};
    Run r;
    for (size_t i = 0; i < sizeof counts / sizeof counts[0]; i++) {
        uint32_t n = counts[i];
        uint8_t stored[4]; /* assigned one by one: MSVC's C4204 */
        for (int k = 0; k < 4; k++)
            stored[k] = (uint8_t)(n >> (24 - 8 * k));
        z_chosen();
        memcpy(gFs.sthm, stored, 4);
        start(&r); /* 2: the default is what the start takes */
        CHECK(r.read && is(r.chosen, n == 2 ? kDef : kZ) && gFs.changes == 0);
        system_start();
        CHECK(record_is(n == 2 ? "inuse=Default Theme\n" : "inuse=Z Theme\n"));
        ap_confirm_start(); /* only a 1 is set back */
        CHECK(gFs.open == 0 && gFs.cur == 2 && gFs.changes == (n == 1));
        CHECK(memcmp(gFs.sthm, n == 1 ? (const uint8_t *)"\0\0\0\0" : stored, 4) == 0);
        CHECK(memcmp(gFs.sthm + 4, kZ, sizeof kZ - 1) == 0);
        /* choosing it again writes 0 */
        CHECK(pick(&r, kZ) == 0 && is(r.chosen, kZ) && memcmp(gFs.sthm, "\0\0\0\0", 4) == 0);
    }
    z_chosen(); /* a locked file keeps its 1; nothing else happens */
    gFs.sthm[3] = 1;
    gFs.lib_locked = 1;
    ap_confirm_start();
    CHECK(gFs.open == 0 && gFs.sthm[3] == 1);
    z_chosen(); /* no resource, no file, a file that does not open */
    gFs.has_sthm = 0;
    ap_confirm_start();
    CHECK(gFs.open == 0 && gFs.changes == 0 && !gFs.has_sthm);
    gFs.lib_there = 0;
    ap_confirm_start();
    CHECK(gFs.open == 0 && !gFs.lib_there);
    z_chosen();
    gFs.lib_unopenable = 1;
    ap_confirm_start();
    CHECK(gFs.open == 0 && gFs.changes == 0 && gFs.cur == 2);
}

static void test_line(void)
{
    Run r;
    z_chosen(); /* no record: no line */
    start(&r);
    CHECK(r.read && is(r.chosen, kZ) && r.in_use[0] == 0 && !line(&r));
    CHECK(pick(&r, kDef) == 0 && !line(&r) && !gFs.own_there); /* the panel writes no record */
    z_chosen();
    set_record("inuse=Default Theme\n");
    start(&r);
    CHECK(line(&r));
    z_chosen();
    set_record("inuse=Z Theme\n");
    start(&r);
    CHECK(!line(&r));
    CHECK(pick(&r, kDef) == 0 && !gFs.has_sthm && line(&r));
    start(&r); /* the panel opened anew */
    CHECK(line(&r));
    CHECK(pick(&r, kZ) == 0 && !line(&r) && gFs.alias_live == 0 && gFs.writes == 0);
    static const char *const damaged[] = {"", "garbage", "inuse=Z The", "inuse=\n"};
    for (size_t i = 0; i < sizeof damaged / sizeof damaged[0]; i++) {
        z_chosen();
        set_record(damaged[i]);
        start(&r);
        CHECK(r.in_use[0] == 0 && !line(&r));
    }
    for (int i = 0; i < 3; i++) { /* locked, cannot be opened, cannot be read */
        z_chosen();
        set_record("inuse=Default Theme\n");
        gFs.own_locked = i == 0;
        gFs.own_unopenable = i == 1;
        gFs.read_fails = i == 2;
        start(&r);
        CHECK(r.read && r.in_use[0] == 0 && !line(&r));
        CHECK(pick(&r, kZ) == 0 && !line(&r));
    }
    /* the first choice ever makes the library's file */
    memset(&gFs, 0, sizeof gFs);
    gFs.cur = 2;
    set_record("inuse=Default Theme\n");
    start(&r);
    CHECK(r.read && is(r.chosen, kDef) && !line(&r));
    CHECK(pick(&r, kZ) == 0 && gFs.lib_there && line(&r));
}

/* A panel opened before the record is there reads it at a later refresh, and then keeps what it read. */
static void test_keep_in_use(void)
{
    uint8_t in_use[32] = {0};
    z_chosen(); /* no record yet */
    ap_keep_in_use(in_use);
    CHECK(in_use[0] == 0);
    set_record("inuse=\n");
    ap_keep_in_use(in_use);
    CHECK(in_use[0] == 0);
    set_record("inuse=Z Theme\n");
    ap_keep_in_use(in_use);
    CHECK(is(in_use, kZ));
    set_record("inuse=Default Theme\n");
    ap_keep_in_use(in_use);
    CHECK(is(in_use, kZ) && gFs.open == 0);
}

static void test_library_file_failures(void)
{
    Run r;
    for (int i = 0; i < 2; i++) { /* cannot be opened; an alias that does not resolve */
        z_chosen();
        set_record("inuse=Z Theme\n");
        gFs.lib_unopenable = i == 0;
        gFs.sthm_broken = i == 1;
        start(&r);
        CHECK(!r.read && is(r.chosen, kDef) && !line(&r)); /* the default is marked, nothing is said */
    }
    for (int i = 0; i < 4; i++) { /* the choice cannot be written: it fails, and the file is as it was */
        z_chosen();
        gFs.has_sthm = 0;
        gFs.lib_locked = i == 0;
        gFs.lib_unopenable = i == 1;
        gFs.no_alias = i == 2;
        gFs.add_fails = i == 3;
        start(&r);
        CHECK(pick(&r, kZ) == 1 && gFs.open == 0 && !gFs.has_sthm);
    }
    for (int i = 0; i < 2; i++) { /* a stored choice stays if the new one cannot be stored */
        z_chosen();
        gFs.change_fails = i == 0;
        gFs.resize_fails = i == 1;
        start(&r);
        CHECK(pick(&r, kOther) == 1 && gFs.open == 0 && gFs.has_sthm && gFs.alias_live == 0);
        CHECK(memcmp(gFs.sthm + 4, kZ, sizeof kZ - 1) == 0);
    }
    z_chosen(); /* it is changed in place, not removed and added again */
    gFs.add_fails = 1;
    start(&r);
    CHECK(pick(&r, kOther) == 0 && gFs.has_sthm && gFs.alias_live == 0);
    CHECK(memcmp(gFs.sthm + 4, kOther, sizeof kOther - 1) == 0);
    memset(&gFs, 0, sizeof gFs); /* the file without a resource map gets one */
    gFs.cur = 2;
    gFs.lib_there = gFs.no_map = 1;
    start(&r);
    CHECK(pick(&r, kZ) == 0 && gFs.has_sthm && !gFs.no_map && gFs.open == 0 && gFs.alias_live == 0);
    z_chosen(); /* a locked file and the default */
    gFs.lib_locked = 1;
    start(&r);
    CHECK(pick(&r, kDef) == 1 && gFs.has_sthm && is(r.chosen, kZ));
}

static void test_rows_and_scroll(void)
{
    CHECK(kApVisible >= 4 && kApVisible <= 6);
    for (int i = 0; i < kApVisible; i++) {
        int top = kApListTop + 1 + i * kApRowHigh, bottom = top + kApRowHigh - 1;
        CHECK(ap_row_at(kApListLeft + 1, top, 0, kApMaxThemes) == i);
        CHECK(ap_row_at(kApBarLeft - 1, bottom, 0, kApMaxThemes) == i);
        CHECK(ap_row_at(100, top, 5, kApMaxThemes) == 5 + i);
    }
    CHECK(ap_row_at(100, kApListTop, 0, 9) == -1 && ap_row_at(100, kApListBottom - 1, 0, 9) == -1);
    CHECK(ap_row_at(kApListLeft, 80, 0, 9) == -1);
    CHECK(ap_row_at(kApBarLeft, 80, 0, 9) == -1);               /* the bar */
    CHECK(ap_row_at(kApBarLeft, 80, 0, 2) == 0);                /* no bar */
    CHECK(ap_row_at(100, kApListTop + 1 + 2 * kApRowHigh, 0, 2) == -1); /* an empty row */

    CHECK(ap_max_top(2) == 0 && ap_max_top(kApVisible) == 0 && ap_max_top(16) == 16 - kApVisible);
    CHECK(ap_clamp_top(-1, 16) == 0 && ap_clamp_top(99, 16) == 12 && ap_clamp_top(3, 2) == 0);
    CHECK(ap_thumb_offset(0, 16) == 0 && ap_thumb_offset(12, 16) == kApTravel && ap_thumb_offset(0, 2) == 0);
    for (int n = kApVisible + 1; n <= kApMaxThemes; n++)
        for (int top = 0; top <= ap_max_top(n); top++)
            CHECK(ap_top_at(ap_thumb_offset(top, n), n) == top);
    CHECK(ap_top_at(-50, 16) == 0 && ap_top_at(500, 16) == 12);

    int h = kApBarLeft + 3, thumb = kApTrackTop + ap_thumb_offset(6, 16);
    CHECK(ap_bar_part(h, kApListTop, 6, 16) == kApPartUp && ap_bar_part(h, kApListBottom - 1, 6, 16) == kApPartDown);
    CHECK(ap_bar_part(h, thumb - 1, 6, 16) == kApPartPageUp && ap_bar_part(h, thumb, 6, 16) == kApPartThumb);
    CHECK(ap_bar_part(h, thumb + kApThumb, 6, 16) == kApPartPageDown);
    CHECK(ap_bar_part(h, kApListTop, 0, 2) == kApPartNone && ap_bar_part(kApBarLeft - 1, 80, 0, 16) == kApPartNone);
    CHECK(ap_scrolled(kApPartUp, 0, 16) == 0 && ap_scrolled(kApPartDown, 0, 16) == 1);
    CHECK(ap_scrolled(kApPartPageDown, 11, 16) == 12 && ap_scrolled(kApPartPageUp, 5, 16) == 2);
}

/* Nothing outside the list's box answers: the greyed pop-ups and the button are inert. */
static void test_greyed(void)
{
    int rows = 0, bar = 0;
    for (int v = 0; v < kApHeight; v++)
        for (int h = 0; h < kSpWidth; h++) {
            if (h >= kApListLeft && h < kApListRight && v >= kApListTop && v < kApListBottom)
                continue;
            rows += ap_row_at(h, v, 0, kApMaxThemes) >= 0;
            bar += ap_bar_part(h, v, 0, kApMaxThemes) != kApPartNone;
        }
    CHECK(rows == 0 && bar == 0);
    CHECK(kApListBottom < kApColorTop);
}

static void test_text_and_window(void)
{
    static const char *const lines[kApBandLines] = {AP_DISCLAIMER};
    CHECK(kApBandLines == 1);
    CHECK(strcmp(AP_DISCLAIMER, "The greyed parts are nonfunctional placeholder prototypes.") == 0);
    check_disclaimer(lines, kApBandLines, "The greyed parts are nonfunctional placeholder prototypes.");
    two_themes();
    reset_drawn(kApHeight);
    ap_draw_window(&gList, 0, 0, 0);
    CHECK(gOutside == 0 && gDots == 0);
    CHECK(strcmp(gWords, "Appearance\nTheme\nDefault Theme\nZ Theme\nColors\nHighlight Color\nBlue\nFonts\n"
                         "Large System Font\nCharcoal\nSmall System Font\nGeneva\nDesktop\nSet Desktop\xC9\n"
                         "Sound\nSound track\nNone\n" AP_DISCLAIMER "\n") == 0);
    CHECK(strstr(gWords, AP_RESTART) == NULL);
    reset_drawn(kApHeight);
    ap_draw_window(&gList, 0, 1, 1);
    CHECK(gOutside == 0 && strstr(gWords, "Z Theme\n" AP_RESTART "\nColors\n") != NULL);
    /* on the face: the name, the note and the disclaimer; the list's rows are on white */
    CHECK(strcmp(gFaceWords, "Appearance\n" AP_RESTART "\n" AP_DISCLAIMER "\n") == 0 && gFaceBoxes == 0);
    CHECK(strcmp(AP_RESTART, "The new theme requires a restart.") == 0);
    CHECK((int)strlen(AP_RESTART) * kCharWidth <= (int)kApListRight - (int)kApListLeft);
    CHECK(kApNoteBase - 10 >= kApListBottom && kApNoteBase + 3 < kApThemeBottom);
    CHECK(kApHeight <= 400 && kApSoundTop + kApPopHigh < kApHeight - sp_band_height(kApBandLines));
    CHECK((int)strlen("Large System Font") * kCharWidth < (int)kApPopLeft - (int)kApListLeft);
    reset_drawn(kApHeight); /* a full list, scrolled, and none at all */
    for (int i = gList.count; i < kApMaxThemes; i++)
        CHECK(add("x", TYPE('t', 'h', 'm', 'e'), 0) == 1);
    ap_sort(&gList);
    ap_draw_window(&gList, ap_max_top(gList.count), -1, 1);
    CHECK(gOutside == 0);
    reset_drawn(kApHeight);
    ap_draw_window(NULL, 0, -1, 0);
    CHECK(gOutside == 0);
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--mvg") == 0) {
        if (!preview_open(argv[2], argv[3], kApHeight))
            return 1;
        two_themes();
        ap_draw_window(&gList, 0, 1, 1); /* "Z Theme" chosen while the default is in use */
        return fclose(gOut) == 0 ? 0 : 1;
    }
    test_filter_order_and_cut();
    test_mark_and_restart();
    test_record_text();
    test_system_start();
    test_trial();
    test_line();
    test_keep_in_use();
    test_library_file_failures();
    test_rows_and_scroll();
    test_greyed();
    test_text_and_window();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}

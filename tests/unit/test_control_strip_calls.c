/* The calls of the Control Strip library on a fake file system and resource file: what each one reads and
 * writes. Asset-free; GCC or Clang (the panel kit's Toolbox records are packed with attributes and its catalog
 * record's size is a 32-bit one, so the size check is switched off here). */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#undef _Static_assert
#define _Static_assert(c, m) extern int cs_size_checked_by_the_target
static uint32_t button_stamp(void);
#define CS_BUTTON_STAMP() button_stamp()
#include "../../source/copland/system/control_strip_library.c"

static int g_fails;
#define CHECK(c)                                               \
    do {                                                       \
        if (!(c)) {                                            \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            g_fails++;                                         \
        }                                                      \
    } while (0)

/* ---- the fake: one preferences file with a data fork and named resources ---- */
typedef struct {
    char *master;
    int32_t size;
} Block;
static uint8_t g_data[1024];
static int32_t g_data_len, g_pos;
static int g_exists, g_res_fork;
static struct {
    uint32_t type;
    uint8_t name[64];
    uint8_t bytes[64];
    int32_t len;
} g_res[8];
static int g_nres, g_cur = 0, g_error, g_menu_items;
static uint8_t g_text[40][24];
static int g_marked, g_windows, g_layers, g_waits, g_front_change;
static uint32_t g_ticks;
/* The mouse, one entry for each turn of the menu's loop; the last one stays. v, h: inside the menu. */
typedef struct {
    int down, v, h;
} Mouse;
static const Mouse *g_mouse;
static int g_mouse_n;
static int g_click_at; /* the look before which a whole click happens unseen; 0: none */

static uint32_t button_stamp(void)
{
    return g_click_at && g_waits >= g_click_at ? 200u : 100u;
}

static const Mouse *mouse_now(void)
{
    int i = g_waits ? g_waits - 1 : 0;
    return &g_mouse[i < g_mouse_n ? i : g_mouse_n - 1];
}

static Handle make_handle(const void *bytes, int32_t n)
{
    Block *b = (Block *)calloc(1, sizeof *b);
    b->master = (char *)malloc((size_t)n + 1);
    if (n)
        memcpy(b->master, bytes, (size_t)n);
    b->size = n;
    return &b->master;
}

int32_t GetHandleSize(Handle h) { return ((Block *)(void *)h)->size; }
void DisposeHandle(Handle h) { free(*h); free(h); }
OSErr HandToHand(Handle *h) { *h = make_handle(**h, GetHandleSize(*h)); return 0; }
OSErr FindFolder(int16_t v, uint32_t t, Boolean c, int16_t *vref, int32_t *dir)
{
    (void)v, (void)c;
    *vref = -1;
    *dir = t == 0x6D616373 ? 2 : 3;
    return 0;
}
OSErr PBGetCatInfoSync(CInfoPB *pb) { (void)pb; return -43; }
OSErr FSMakeFSSpec(int16_t v, int32_t dir, const uint8_t *name, FSSpec *spec)
{
    spec->vRefNum = v;
    spec->parID = dir;
    memcpy(spec->name, name, (size_t)name[0] + 1);
    return g_exists ? 0 : -43;
}
OSErr FSpCreate(const FSSpec *s, uint32_t c, uint32_t t, int16_t sc)
{
    (void)s, (void)c, (void)t, (void)sc;
    if (g_exists)
        return -48;
    g_exists = 1;
    return 0;
}
OSErr FSpOpenDF(const FSSpec *s, int8_t p, int16_t *ref)
{
    (void)s, (void)p;
    g_pos = 0;
    *ref = 1;
    return g_exists ? 0 : -43;
}
OSErr FSRead(int16_t ref, int32_t *count, void *buffer)
{
    int32_t n = *count > g_data_len - g_pos ? g_data_len - g_pos : *count;
    OSErr err = n < *count ? -39 : 0;
    (void)ref;
    memcpy(buffer, g_data + g_pos, (size_t)n);
    g_pos += n;
    *count = n;
    return err;
}
OSErr FSWrite(int16_t ref, int32_t *count, const void *buffer)
{
    (void)ref;
    memcpy(g_data + g_pos, buffer, (size_t)*count);
    g_pos += *count;
    g_data_len = g_pos;
    return 0;
}
OSErr SetEOF(int16_t ref, int32_t n) { (void)ref; g_data_len = n; g_pos = 0; return 0; }
OSErr FSClose(int16_t ref) { (void)ref; return 0; }
OSErr FlushVol(const uint8_t *n, int16_t v) { (void)n, (void)v; return 0; }
int16_t CurResFile(void) { return (int16_t)g_cur; }
void UseResFile(int16_t r) { g_cur = r; }
int16_t FSpOpenResFile(const FSSpec *s, int8_t p)
{
    (void)s, (void)p;
    if (!g_res_fork)
        return -1;
    g_cur = 5;
    return 5;
}
void FSpCreateResFile(const FSSpec *s, uint32_t c, uint32_t t, int16_t sc)
{
    (void)s, (void)c, (void)t, (void)sc;
    g_exists = g_res_fork = 1;
}
void CloseResFile(int16_t r) { (void)r; }
int16_t ResError(void) { return (int16_t)g_error; }
static int find_res(uint32_t type, const uint8_t *name)
{
    for (int i = 0; i < g_nres; i++)
        if (g_res[i].type == type && (!name || memcmp(g_res[i].name, name, (size_t)name[0] + 1) == 0))
            return i;
    return -1;
}
static Handle g_got[8];
Handle Get1NamedResource(uint32_t type, const uint8_t *name)
{
    int i = find_res(type, name);
    if (i < 0)
        return 0;
    return g_got[i] = make_handle(g_res[i].bytes, g_res[i].len);
}
Handle Get1Resource(uint32_t type, int16_t id) { (void)id; return type == FOURCC('i', 'c', 's', '#') ? make_handle("x", 1) : 0; }
void RemoveResource(Handle h)
{
    for (int i = 0; i < g_nres; i++)
        if (g_got[i] == h) {
            g_res[i] = g_res[--g_nres];
            return;
        }
}
void DetachResource(Handle h) { (void)h; }
void AddResource(Handle h, uint32_t type, int16_t id, const uint8_t *name)
{
    (void)id;
    g_res[g_nres].type = type;
    memcpy(g_res[g_nres].name, name, (size_t)name[0] + 1);
    memcpy(g_res[g_nres].bytes, *h, (size_t)GetHandleSize(h));
    g_res[g_nres].len = GetHandleSize(h);
    g_nres++;
}
void WriteResource(Handle h) { (void)h; }
int16_t Unique1ID(uint32_t t) { (void)t; return (int16_t)(128 + g_nres); }
static int g_icons;
OSErr NewIconSuite(Handle *s) { *s = make_handle("", 0); return 0; }
OSErr AddIconToSuite(Handle icon, Handle suite, uint32_t type) { (void)icon, (void)suite, (void)type; g_icons++; return 0; }
MenuRef NewMenu(int16_t id, const uint8_t *title)
{
    int16_t record[2] = {id, 0};
    (void)title;
    return make_handle(record, sizeof record);
}
void AppendMenu(MenuRef m, const uint8_t *d) { (void)m, (void)d; g_menu_items++; }
void SetMenuItemText(MenuRef m, int16_t i, const uint8_t *t) { (void)m; memcpy(g_text[i - 1], t, (size_t)t[0] + 1); }
void DisposeMenu(MenuRef m) { (void)m; }
int16_t CountMItems(MenuRef m) { (void)m; return (int16_t)g_menu_items; }
void GetMenuItemText(MenuRef m, int16_t i, uint8_t *t) { (void)m; memcpy(t, g_text[i - 1], (size_t)g_text[i - 1][0] + 1); }
void GetItemMark(MenuRef m, int16_t i, int16_t *mark) { (void)m; *mark = i == g_marked ? 0x12 : 0; }
void LocalToGlobal(uint32_t *p) { (void)p; }
void GlobalToLocal(uint32_t *p) { (void)p; }
int32_t NewLayerRef(int32_t b, uint32_t tag, int32_t s, int32_t r, int32_t f, void **layer)
{
    (void)b, (void)tag, (void)s, (void)r, (void)f;
    g_layers++;
    *layer = &g_layers;
    return 0;
}
void DisposeLayerRef(void *layer) { (void)layer; g_layers--; }
int32_t NewWindowRefIn(const Rect *b, int32_t p, int32_t h, int32_t r, int32_t s, int32_t behind, void *layer,
                       WindowRef *w)
{
    static uint8_t window;
    (void)b, (void)p, (void)h, (void)r, (void)s, (void)behind, (void)layer;
    g_windows++;
    *w = &window;
    return 0;
}
void DisposeWindow(WindowRef w) { (void)w; g_windows--; }
void ShowWindow(WindowRef w) { (void)w; }
void *GetWindowPort(WindowRef w) { return w; }
void GetPort(void **port) { *port = 0; }
void SetPort(void *port) { (void)port; }
void ***GetMainDevice(void) { return 0; }
OSErr GetFrontProcess(ProcessSerialNumber *psn)
{
    psn->hi = 0;
    psn->lo = g_front_change && g_waits >= g_front_change ? 2 : 1;
    return 0;
}
Boolean WaitNextEvent(uint16_t mask, EventRecord *ev, uint32_t sleep, void *rgn)
{
    (void)mask, (void)sleep, (void)rgn;
    g_waits++;
    g_ticks++;
    memset(ev, 0, sizeof *ev);
    return 0;
}
uint32_t TickCount(void) { return g_ticks; }
Boolean Button(void) { return (Boolean)mouse_now()->down; }
void GetMouse(Point *p)
{
    p->v = (int16_t)mouse_now()->v;
    p->h = (int16_t)mouse_now()->h;
}
void TextFont(int16_t f) { (void)f; }
void TextSize(int16_t s) { (void)s; }
int16_t StringWidth(const uint8_t *s) { return (int16_t)(7 * s[0]); }
void MoveTo(int16_t h, int16_t v) { (void)h, (void)v; }
void DrawString(const uint8_t *s) { (void)s; }
void RGBForeColor(const RGBColor *c) { (void)c; }
void ModalDialog(void *f, int16_t *hit) { (void)f; *hit = 1; }
static int g_painted, g_framed;
void PaintRect(const Rect *r) { (void)r; g_painted++; }
void FrameRect(const Rect *r) { (void)r; g_framed++; }

/* A menu of the items in g_text with the mouse doing what `script` says. */
static int popup(const Mouse *script, int n, int front_change)
{
    Rect r = {457, 32, 479, 68};
    int choice;
    g_mouse = script;
    g_mouse_n = n;
    g_waits = 0;
    g_front_change = front_change;
    choice = SBTrackPopupMenu(&r, NewMenu(1, (const uint8_t *)""));
    CHECK(g_windows == 0 && g_layers == 0);
    return choice;
}

int main(void)
{
    int16_t v = 0, mods = 0;
    uint8_t key = 0, str[256];
    Boolean b = 1;
    Handle h = 0;

    /* no file: the strip is hidden and the defaults hold */
    CHECK(!SBIsControlStripVisible());
    CHECK(SBGetControlStripFontID(&v) == 0 && v == 3);
    CHECK(SBGetControlStripFontSize(&v) == 0 && v == 9);
    CHECK(SBSafeToAccessStartupDisk());
    SBShowHideControlStrip(1);
    CHECK(SBIsControlStripVisible());
    CHECK(SBSetControlStripFontID(21) == 0 && SBSetControlStripFontSize(12) == 0);
    CHECK(SBGetControlStripFontID(&v) == 0 && v == 21);
    CHECK(SBGetControlStripFontSize(&v) == 0 && v == 12);
    CHECK(SBIsControlStripVisible()); /* one setting does not lose another */
    CHECK(SBSetControlStripFontSize(5) == -50 && SBSetControlStripFontID(-1) == -50);
    CHECK(SBSetShowHideHotKey(0x1100, 4) == 0 && SBEnableShowHideHotKey(1) == 0);
    CHECK(SBGetShowHideHotKey(&mods, &key) == 0 && mods == 0x1100 && key == 4);
    CHECK(SBIsShowHideHotKeyEnabled(&b) == 0 && b == 1);
    SBShowHideControlStrip(0);
    CHECK(!SBIsControlStripVisible());
    CHECK(cs_save_collapsed(1) == 0 && SBGetShowHideHotKey(&mods, &key) == 0 && mods == 0x1100 && key == 4);
    CHECK(SBGetControlStripFontID(&v) == 0 && v == 21);
    CHECK(SBGetShowHideHotKey(0, &key) == -50 && SBGetControlStripFontID(0) == -50);

    /* named preferences */
    {
        static const uint8_t name[] = "\x03" "abc";
        Handle mine = make_handle("hello", 5);
        CHECK(SBLoadPreferences(name, &h) == -192 && h == 0);
        CHECK(SBSavePreferences(name, mine) == 0);
        CHECK(SBLoadPreferences(name, &h) == 0 && GetHandleSize(h) == 5 && memcmp(*h, "hello", 5) == 0);
        CHECK(GetHandleSize(mine) == 5); /* the caller's handle stays the caller's */
        DisposeHandle(mine);
        mine = make_handle("bye", 3);
        CHECK(SBSavePreferences(name, mine) == 0 && g_nres == 1);
        CHECK(SBLoadPreferences(name, &h) == 0 && GetHandleSize(h) == 3);
        CHECK(SBSavePreferences(name, 0) == -50 && SBLoadPreferences(name, 0) == -50);
    }

    /* strings, icons, menus, bar graphs */
    {
        Handle list = make_handle("\0\1\2ok", 5);
        SBGetDetachedIndString(str, list, 1);
        CHECK(str[0] == 2 && memcmp(str + 1, "ok", 2) == 0);
        SBGetDetachedIndString(str, 0, 1);
        CHECK(str[0] == 0);
    }
    CHECK(SBGetDetachIconSuite(&h, 128, 0x700) == 0 && g_icons == 1 && h);
    CHECK(SBGetDetachIconSuite(&h, 128, 0x7) == -192 && h == 0);
    {
        Rect r = {457, 0, 479, 30};
        /* items are 16 high from 1: item i covers v = 16*(i-1)+1 .. 16*i */
        static const Mouse drag[] = {{1, -5, 8}, {1, 20, 8}, {0, 20, 8}};
        static const Mouse sticky[] = {{0, -5, 8}, {0, 20, 8}, {1, 36, 8}, {0, 36, 8}};
        static const Mouse outside[] = {{0, -5, 8}, {1, -40, 300}, {0, -40, 300}};
        static const Mouse idle[] = {{0, 20, 8}};
        static const Mouse stuck[] = {{0, -5, 8}, {1, 20, 8}};
        static const uint8_t dash[] = "\x01" "-";
        g_mouse = drag;
        g_mouse_n = 3;
        g_waits = 0;
        CHECK(SBTrackSlider(&r, 7, 3) == 6 && g_menu_items == 8); /* the second item from the top */
        CHECK(popup(drag, 3, 0) == 2);
        g_marked = 1;
        CHECK(popup(sticky, 4, 0) == 3);
        CHECK(popup(outside, 3, 0) == 0);
        CHECK(popup(idle, 1, 0) == 0 && g_waits == kCsPopupTicks); /* goes away by itself */
        CHECK(popup(stuck, 2, 0) == 0 && g_waits == kCsPopupTicks);
        CHECK(popup(idle, 1, 5) == 0 && g_waits == 5); /* another program came to the front */
        {
            static const Mouse beside[] = {{0, -5, 8}};
            g_click_at = 4; /* a click beside the menu, down and up between two looks */
            CHECK(popup(beside, 1, 0) == 0 && g_waits == 4);
            g_click_at = 0;
        }
        SetMenuItemText(0, 2, dash);
        CHECK(popup(drag, 3, 0) == 0); /* a separator is not chosen */
        g_menu_items = 0;
        CHECK(popup(drag, 3, 0) == 0 && g_waits == 0);
        CHECK(SBShowHelpString(&r, str) == 0);
    }
    CHECK(SBGetBarGraphWidth(7) == 20);
    g_painted = g_framed = 0;
    SBDrawBarGraph(3, 7, 1, 0x000A000Au);
    CHECK(g_painted == 3 && g_framed == 4);
    CHECK(SBOpenModuleResourceFile(FOURCC('n', 'o', 'n', 'e')) == -1);

    printf(g_fails ? "%d failures\n" : "all checks passed\n", g_fails);
    return g_fails != 0;
}

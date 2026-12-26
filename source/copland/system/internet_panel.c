/* ---------------------------------------------------------------------------------------------------
 * Internet -- a control panel for the Internet settings that programs share through the "InternetConfig"
 * library. Personal, e-mail, web and news fields, and the list of the stored keys. Passwords are greyed:
 * they are not stored until there is a Keychain. Nothing connects: there is no TCP/IP yet.
 *
 * The active set is "Internet Preferences" (read and written through the library); each set is also a
 * file of the same format in "Preferences:Internet Sets". Changes are written when another set is chosen,
 * when the window is left and when the panel quits.
 *
 * An ordinary program kept in "Control Panels". The family of "Energy" (panel_kit.h,
 * small_panel_program.h), with its own event loop because it takes typing.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "internet_panel_logic.h"
#include "small_panel_files.h"
#include "../../../include/copland/internet_config.h"

extern void SysBeep(int16_t duration);
extern OSErr DirCreate(int16_t vRefNum, int32_t parentDirID, const uint8_t *directoryName, int32_t *createdDirID);
extern void LocalToGlobal(uint32_t *point);
extern void DeleteMenu(int16_t id);
extern void DisposeMenu(MenuRef menu);
extern void SetMenuItemText(MenuRef menu, int16_t item, const uint8_t *text);
extern int32_t PopUpMenuSelect(MenuRef menu, int16_t top, int16_t left, int16_t popUpItem);
extern void ClipRect(const Rect *r);

#include "small_panel_program.h"

enum { kSetMenu = 200, kPopActive = 0, kPopEdit = 1, kShiftKey = 0x0200, kCommandKey = 0x0100 };

static const uint8_t kTitle[] = "\x08" "Internet";
static const uint8_t kDefaultSet[] = "\x0B" "My Settings";
static const uint8_t kSetsFolder[] = "\x0D" "Internet Sets";
static const char kIcMagic[] = "ICfg";
static const char kSetNameKey[] = "ICSetName";

static ICInstance g_ic;
static uint8_t g_set[kIpStore]; /* the edit set's records */
static int g_len;
static IpFields g_fields;
static uint8_t g_active[kIpMaxName + 1], g_edit[kIpMaxName + 1];
static int g_tab, g_focus, g_failed;
static int16_t g_volume;
static int32_t g_sets; /* the "Internet Sets" folder, 0: not there */
static int g_nsets;
static uint8_t g_names[kIpMaxSets][kIpMaxName + 1];

/* ---- names ---- */
static void name_copy(uint8_t *out, const uint8_t *in)
{
    int n = in[0] > kIpMaxName ? kIpMaxName : in[0];
    out[0] = (uint8_t)n;
    for (int i = 1; i <= n; i++)
        out[i] = in[i];
}

static int name_same(const uint8_t *a, const uint8_t *b)
{
    return rf_same_key(a + 1, a[0], b + 1, b[0]);
}

/* ---- the sets' files ---- */
static int find_sets_folder(int create)
{
    int16_t vref;
    int32_t prefs, made;
    if (FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), 1, &vref, &prefs) != noErr)
        return 0;
    g_volume = vref;
    g_sets = folder_in(vref, prefs, kSetsFolder);
    if (!g_sets && create && DirCreate(vref, prefs, kSetsFolder, &made) == noErr)
        g_sets = made;
    return g_sets != 0;
}

static void list_sets(void)
{
    CInfoPB pb;
    uint8_t name[64];
    g_nsets = 0;
    for (int i = 1; g_sets && g_nsets < kIpMaxSets && folder_item(g_volume, g_sets, i, &pb, name); i++)
        if (!(pb.ioFlAttrib & kDirAttribute) && !(finder_flags(&pb) & kFinderInvisible) && name[0] &&
            name[0] <= kIpMaxName)
            name_copy(g_names[g_nsets++], name);
}

/* The records of a set's file into buf; 0 if there is none or it is not one of ours. */
static int read_set(const uint8_t *name, uint8_t *buf, int *len)
{
    static FSSpec spec;
    int16_t ref;
    int32_t n = kIpStore;
    *len = rf_init(buf, kIpStore, kIcMagic, 0);
    if (!g_sets || FSMakeFSSpec(g_volume, g_sets, name, &spec) != noErr ||
        FSpOpenDF(&spec, fsRdPerm, &ref) != noErr)
        return 0;
    OSErr err = FSRead(ref, &n, buf);
    (void)FSClose(ref);
    if ((err != noErr && err != -39 /* eofErr */) || rf_check(buf, (int)n, kIcMagic) != kRfOk) {
        *len = rf_init(buf, kIpStore, kIcMagic, 0);
        return 0;
    }
    *len = (int)n;
    return 1;
}

static int write_set(const uint8_t *name, const uint8_t *buf, int len)
{
    static FSSpec spec;
    int16_t ref;
    int32_t n = len;
    if (!find_sets_folder(1))
        return 0;
    OSErr err = FSMakeFSSpec(g_volume, g_sets, name, &spec);
    if (err != noErr && err != fnfErr)
        return 0;
    err = FSpCreate(&spec, FOURCC('C', 'p', 'I', 'N'), FOURCC('p', 'r', 'e', 'f'), 0);
    if ((err != noErr && err != dupFNErr) || FSpOpenDF(&spec, fsRdWrPerm, &ref) != noErr)
        return 0;
    err = SetEOF(ref, 0);
    if (err == noErr)
        err = FSWrite(ref, &n, buf);
    OSErr shut = FSClose(ref);
    (void)FlushVol(0, spec.vRefNum);
    return err == noErr && shut == noErr;
}

/* ---- the active set: through the library ---- */
static void key_of(const RfRecord *r, uint8_t *key)
{
    key[0] = (uint8_t)r->key_len;
    rf_copy(key + 1, r->key, r->key_len);
}

/* Reads "Internet Preferences" into buf, without its set name, which goes into name. */
static int read_active(uint8_t *buf, int *len, uint8_t *name)
{
    static uint8_t value[kICMaxValue];
    uint8_t key[64];
    int32_t count = 0;
    *len = rf_init(buf, kIpStore, kIcMagic, 0);
    name[0] = 0;
    if (ICBegin(g_ic, icReadOnlyPerm) != noErr)
        return 0;
    (void)ICCountPref(g_ic, &count);
    for (int32_t i = 1; i <= count; i++) {
        int32_t attr = 0, size = sizeof value;
        if (ICGetIndPref(g_ic, i, key) != noErr || ICGetPref(g_ic, key, &attr, value, &size) != noErr)
            continue;
        if (rf_same_key(key + 1, key[0], (const uint8_t *)kSetNameKey, ip_cstr(kSetNameKey))) {
            int n = size > kIpMaxName ? kIpMaxName : (int)size;
            name[0] = (uint8_t)n;
            rf_copy(name + 1, value, n);
        } else {
            (void)rf_append(buf, len, kIpStore, key + 1, key[0], (uint16_t)attr, value, (int)size);
        }
    }
    (void)ICEnd(g_ic);
    return 1;
}

/* Sets one preference only if it differs, so that the seed counts changes. */
static int put_active(const uint8_t *key, int32_t attr, const uint8_t *data, int n)
{
    static uint8_t old[kICMaxValue];
    int32_t old_attr = 0, size = sizeof old;
    if (ICGetPref(g_ic, key, &old_attr, old, &size) == noErr && size == n && old_attr == attr) {
        int i = 0;
        while (i < n && old[i] == data[i])
            i++;
        if (i == n)
            return 1;
    }
    ICError err = ICSetPref(g_ic, key, attr, data, n);
    return err == noErr || err == icPermErr; /* locked or a password: left as it is */
}

/* Makes "Internet Preferences" hold these records and the set's name. */
static int write_active(const uint8_t *buf, int len, const uint8_t *name)
{
    static uint8_t drop[kIpStore];
    int drop_len, ok = 1;
    uint8_t key[64];
    int32_t count = 0;
    RfRecord r;
    if (ICBegin(g_ic, icReadWritePerm) != noErr)
        return 0;
    drop_len = rf_init(drop, kIpStore, kIcMagic, 0);
    (void)ICCountPref(g_ic, &count);
    for (int32_t i = 1; i <= count; i++)
        if (ICGetIndPref(g_ic, i, key) == noErr && rf_find(buf, len, key + 1, key[0], 0) < 0 &&
            !rf_same_key(key + 1, key[0], (const uint8_t *)kSetNameKey, ip_cstr(kSetNameKey)))
            (void)rf_append(drop, &drop_len, kIpStore, key + 1, key[0], 0, key, 0);
    for (int i = 0; rf_get(drop, drop_len, i, &r, 0); i++) {
        key_of(&r, key);
        (void)ICDeletePref(g_ic, key); /* a locked one stays */
    }
    for (int i = 0; rf_get(buf, len, i, &r, 0); i++) {
        key_of(&r, key);
        ok &= put_active(key, r.attr, r.data, r.data_len);
    }
    {
        static const uint8_t set_key[] = "\x09" "ICSetName";
        ok &= put_active(set_key, 0, name + 1, name[0]);
    }
    if (ICEnd(g_ic) != noErr)
        ok = 0;
    return ok;
}

/* ---- reading and saving ---- */
static int same_bytes(const uint8_t *a, const uint8_t *b, int n)
{
    for (int i = 0; i < n; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}

/* The active set from the library; its file in "Internet Sets" follows it; it becomes the edit set. */
static void reload(void)
{
    static uint8_t other[kIpStore];
    uint8_t name[kIpMaxName + 1];
    int other_len;
    if (!read_active(g_set, &g_len, name)) {
        g_failed = 1;
        return;
    }
    name_copy(g_active, name[0] ? name : kDefaultSet);
    if (!name[0] && !write_active(g_set, g_len, g_active))
        g_failed = 1;
    (void)find_sets_folder(1);
    if (!read_set(g_active, other, &other_len) || other_len != g_len ||
        !same_bytes(other + kRfHeaderBytes, g_set + kRfHeaderBytes, g_len - kRfHeaderBytes))
        if (!write_set(g_active, g_set, g_len))
            g_failed = 1;
    name_copy(g_edit, g_active);
    ip_load_fields(g_set, g_len, &g_fields);
    list_sets();
}

/* Writes what was typed. 0 if that failed: the fields stay as typed. */
static int save(void)
{
    static uint8_t next[kIpStore];
    int len = g_len, changed;
    rf_copy(next, g_set, g_len);
    changed = ip_store_fields(&g_fields, next, &len);
    if (changed == 0)
        return 1;
    g_failed = changed < 0 || !write_set(g_edit, next, len) ||
               (name_same(g_edit, g_active) && !write_active(next, len, g_active));
    if (g_failed) {
        SysBeep(1);
        return 0;
    }
    rf_copy(g_set, next, len);
    g_len = len;
    for (int i = 0; i < kIpFields; i++)
        g_fields.f[i].edited = 0;
    return 1;
}

static void edit_set(const uint8_t *name)
{
    name_copy(g_edit, name);
    if (name_same(g_edit, g_active)) {
        uint8_t stored[kIpMaxName + 1];
        (void)read_active(g_set, &g_len, stored);
    } else {
        (void)read_set(g_edit, g_set, &g_len);
    }
    ip_load_fields(g_set, g_len, &g_fields);
}

static void activate_set(const uint8_t *name)
{
    static uint8_t buf[kIpStore];
    int len;
    if (name_same(name, g_active) || !read_set(name, buf, &len) || !write_active(buf, len, name)) {
        if (!name_same(name, g_active))
            g_failed = 1;
        return;
    }
    name_copy(g_active, name);
    edit_set(g_active);
}

static void new_set(void)
{
    uint8_t name[kIpMaxName + 1];
    for (int n = 2; n <= kIpMaxSets + 1; n++) {
        int taken = 0;
        ip_new_name(name, n);
        for (int i = 0; i < g_nsets; i++)
            taken |= name_same(name, g_names[i]);
        if (taken)
            continue;
        if (!write_set(name, g_set, g_len)) { /* a copy of the edit set */
            g_failed = 1;
            SysBeep(1);
            return;
        }
        list_sets();
        edit_set(name);
        return;
    }
}

/* ---- drawing ---- */
static int ip_measure(const uint8_t *s, int n)
{
    uint8_t p[256];
    if (n > 255)
        n = 255;
    p[0] = (uint8_t)n;
    rf_copy(p + 1, s, n);
    return StringWidth(p);
}

static void draw_bytes(int h, int v, const uint8_t *s, int n)
{
    uint8_t p[256];
    if (n <= 0)
        return;
    if (n > 255)
        n = 255;
    p[0] = (uint8_t)n;
    rf_copy(p + 1, s, n);
    MoveTo((int16_t)h, (int16_t)v);
    DrawString(p);
}

static void field_box(int top, int left, int bottom, int right, int greyed)
{
    sp_set(greyed ? 0xEE : 0xFF);
    sp_box(top, left, bottom, right);
    if (greyed)
        sp_ink();
    else
        sp_set(0x55);
    sp_frame(top, left, bottom, right);
}

static void caret(int h, int top, int bottom)
{
    sp_set(0);
    sp_box(top, h, bottom, h + 1);
}

static void draw_field(int i)
{
    const IpField *f = &g_fields.f[i];
    int left, top, right, bottom, focus = i == g_focus;
    ip_box_of(i, &left, &top, &right, &bottom);
    field_box(top, left, bottom, right, 0);
    if (focus) {
        sp_set(0x55);
        sp_frame(top - 1, left - 1, bottom + 1, right + 1);
    }
    Rect clip = {(int16_t)(top + 1), (int16_t)(left + 2), (int16_t)(bottom - 1), (int16_t)(right - 2)};
    ClipRect(&clip);
    small_font(1);
    sp_set(0);
    if (i != kIpSignature) {
        int from = ip_scroll(f, right - left - 8);
        draw_bytes(left + 4, top + 12, f->text + from, f->len - from);
        if (focus)
            caret(left + 4 + ip_measure(f->text + from, f->caret - from), top + 3, bottom - 3);
    } else {
        static uint16_t starts[kIpLinesMax];
        int n = ip_wrap(f, right - left - 8, starts, kIpLinesMax);
        int line = ip_caret_line(starts, n, f->caret);
        int first = line >= kIpSigRows ? line - kIpSigRows + 1 : 0;
        for (int row = 0; row < kIpSigRows && first + row < n; row++) {
            int from = starts[first + row], to = first + row + 1 < n ? starts[first + row + 1] : f->len;
            int y = top + 2 + row * kIpSigLine;
            if (to > from && f->text[to - 1] == kIpKeyReturn)
                to--;
            draw_bytes(left + 4, y + 9, f->text + from, to - from);
            if (focus && first + row == line)
                caret(left + 4 + ip_measure(f->text + from, f->caret - from), y, y + kIpSigLine - 1);
        }
    }
    Rect all = {-32767, -32767, 32767, 32767};
    ClipRect(&all);
    small_font(0);
}

static void popup(int top, const uint8_t *name)
{
    sp_set(0xFF);
    sp_box(top + 1, kIpPopLeft + 1, top + kIpPopHigh - 1, kIpPopRight - 1);
    sp_set(0);
    sp_round(top, kIpPopLeft, top + kIpPopHigh, kIpPopRight);
    draw_bytes(kIpPopLeft + 8, top + 14, name + 1, name[0]);
    for (int i = 0; i < 4; i++)
        sp_box(top + 8 + i, kIpPopRight - 13 + i, top + 9 + i, kIpPopRight - 6 - i);
}

static void draw_tabs(void)
{
    static const char *const names[kIpTabs] = {"Personal", "E-mail", "Web", "News", "Advanced"};
    for (int i = 0; i < kIpTabs; i++) {
        int left = kIpTabLeft + i * kIpTabWide;
        sp_set(i == g_tab ? 0xFF : 0xCC);
        sp_box(kIpTabTop, left, kIpTabBottom, left + kIpTabWide);
        sp_set(0x55);
        sp_frame(kIpTabTop, left, kIpTabBottom, left + kIpTabWide);
        sp_set(0);
        sp_text(left + kIpTabWide / 2, kIpTabTop + 14, names[i], 1);
    }
}

static void label(int top, const char *s)
{
    sp_face_ink();
    sp_text(24, top + 13, s, 0);
}

static void draw_keys(void)
{
    int count = rf_count(g_set);
    label(kIpListTop, "Stored Keys:");
    field_box(kIpListTop, kIpFieldLeft, kIpSigBottom, kIpFieldRight, 0);
    small_font(1);
    sp_set(0);
    for (int row = 0; row < kIpListRows && row < count; row++) {
        RfRecord r;
        if (count > kIpListRows && row == kIpListRows - 1) {
            char more[24];
            int at = sm_put_dec(more, 0, (uint32_t)(count - row));
            at = sm_put(more, at, " more");
            more[at] = 0;
            sp_text(kIpFieldLeft + 6, kIpListTop + 13 + row * 15, more, 0);
        } else if (rf_get(g_set, g_len, row, &r, 0)) {
            draw_bytes(kIpFieldLeft + 6, kIpListTop + 13 + row * 15, r.key, r.key_len);
        }
    }
    small_font(0);
}

static const char *const kLabels[kIpFields] = {
    "Name:",          "E-mail Address:", "Organization:", "Signature:",    "Incoming Mail Server:",
    "User Name:",     "Outgoing Mail Server:", "Home Page:", "Search Page:", "News Server:",
};

/* our own envelope: a plain shape in palette colours, drawn, not stored */
static void draw_header(void)
{
    sp_set(0xFF);
    sp_box(14, 12, 36, 44);
    sp_set(0);
    sp_frame(14, 12, 36, 44);
    for (int i = 0; i < 16; i++) {
        sp_box(14 + i / 2 + 1, 13 + i, 15 + i / 2 + 1, 14 + i);
        sp_box(14 + i / 2 + 1, 42 - i, 15 + i / 2 + 1, 43 - i);
    }
    sp_face_ink();
    sp_text(52, 27, "Internet", 0);
    sp_ink();
    sp_box(43, 0, 44, kSpWidth);
    sp_set(0xFF);
    sp_box(44, 0, 45, kSpWidth);
}

static void sp_panel_draw(void)
{
    static const char *const lines[kIpBandLines] = {IP_DISCLAIMER_LINE1, IP_DISCLAIMER_LINE2,
                                                    IP_DISCLAIMER_LINE3};
    draw_header();
    label(kIpActiveTop, "Active Set:");
    popup(kIpActiveTop, g_active);
    label(kIpEditTop, "Edit Set:");
    popup(kIpEditTop, g_edit);
    draw_tabs();
    if (g_tab == kIpTabAdvanced) {
        draw_keys();
    } else {
        for (int i = 0; i < kIpFields; i++) {
            int left, top, right, bottom;
            if (ip_info(i)->tab != g_tab)
                continue;
            ip_box_of(i, &left, &top, &right, &bottom);
            label(top, kLabels[i]);
            draw_field(i);
        }
        if (g_tab == kIpTabMail) {
            int top = kIpFieldTop + 2 * kIpFieldStep;
            sp_ink();
            sp_text(24, top + 13, "Password:", 0);
            field_box(top, kIpFieldLeft, top + kIpFieldHigh, kIpFieldRight, 1);
        }
    }
    if (g_failed) {
        sp_face_ink();
        sp_text(kSpWidth / 2, kIpMessageY, "The settings could not be saved.", 1);
    }
    sp_band(lines, kIpBandLines, kIpHeight);
}

/* sp_run of small_panel_program.h is not used; these satisfy its declarations. */
static uint32_t sp_panel_state(void)
{
    return 0;
}

static void sp_panel_click(int h, int v)
{
    (void)h;
    (void)v;
}

/* The set pop-up: the sets, and "New Set" below those of the edit set. */
static void choose_set(int which)
{
    uint8_t *shown = which == kPopActive ? g_active : g_edit;
    MenuRef menu;
    int item = 1, top = which == kPopActive ? kIpActiveTop : kIpEditTop;
    if (!save())
        return;
    list_sets();
    menu = NewMenu(kSetMenu, (const uint8_t *)"\x01 ");
    if (!menu) {
        SysBeep(1);
        return;
    }
    for (int i = 0; i < g_nsets; i++) { /* the text is set apart: a name may hold menu meta-characters */
        AppendMenu(menu, (const uint8_t *)"\x01x");
        SetMenuItemText(menu, (int16_t)(i + 1), g_names[i]);
        if (name_same(g_names[i], shown))
            item = i + 1;
    }
    if (which == kPopEdit && g_nsets < kIpMaxSets) {
        AppendMenu(menu, (const uint8_t *)"\x02" "(-");
        AppendMenu(menu, (const uint8_t *)"\x07" "New Set");
    }
    InsertMenu(menu, -1);
    uint32_t corner = ((uint32_t)top << 16) | kIpPopLeft;
    LocalToGlobal(&corner);
    int32_t picked = PopUpMenuSelect(menu, (int16_t)(corner >> 16), (int16_t)corner, (int16_t)item);
    DeleteMenu(kSetMenu);
    DisposeMenu(menu);
    SetPort(g_window);
    int n = (int16_t)picked;
    if ((picked >> 16) == kSetMenu) {
        if (n >= 1 && n <= g_nsets) {
            if (which == kPopActive)
                activate_set(g_names[n - 1]);
            else
                edit_set(g_names[n - 1]);
        } else if (which == kPopEdit && n == g_nsets + 2) {
            new_set();
        }
    }
    redraw(kIpHeight);
}

static void set_tab(int tab)
{
    (void)save();
    g_tab = tab;
    g_focus = ip_first_field(tab);
    redraw(kIpHeight);
}

static void refocus(int to)
{
    int was = g_focus;
    g_focus = to;
    if (was >= 0 && was != to)
        draw_field(was);
    draw_field(to);
}

static void content_click(int h, int v)
{
    int pop = ip_hit_popup(h, v), tab = ip_hit_tab(h, v), f = ip_hit_field(g_tab, h, v);
    if (pop >= 0) {
        choose_set(pop);
    } else if (tab >= 0) {
        if (tab != g_tab)
            set_tab(tab);
    } else if (f >= 0) {
        IpField *fld = &g_fields.f[f];
        int left, top, right, bottom;
        ip_box_of(f, &left, &top, &right, &bottom);
        refocus(f);
        small_font(1);
        if (f != kIpSignature) {
            int from = ip_scroll(fld, right - left - 8);
            fld->caret = ip_click_at(fld->text, from, fld->len, h - left - 4);
        } else {
            static uint16_t starts[kIpLinesMax];
            int n = ip_wrap(fld, right - left - 8, starts, kIpLinesMax);
            int line = ip_caret_line(starts, n, fld->caret);
            int first = line >= kIpSigRows ? line - kIpSigRows + 1 : 0;
            int at = first + (v - top - 2) / kIpSigLine;
            if (at < 0)
                at = 0;
            if (at >= n)
                at = n - 1;
            fld->caret = ip_click_at(fld->text, starts[at], at + 1 < n ? starts[at + 1] : fld->len,
                                     h - left - 4);
        }
        small_font(0);
        draw_field(f);
    }
}

static void typed(int c, int shift)
{
    if (g_focus < 0 || g_tab == kIpTabAdvanced)
        return;
    if (ip_key(&g_fields.f[g_focus], c))
        draw_field(g_focus);
    else
        refocus(ip_next_field(g_focus, shift ? -1 : 1));
}

static void ip_event(EventRecord *ev)
{
    if (ev->what == 1) { /* mouseDown */
        WindowRef w = 0;
        int16_t part = FindWindow(ev->where, &w);
        if (part == 1) { /* inMenuBar */
            if ((MenuSelect(ev->where) >> 16) == kFileMenu)
                g_quit = 1;
            HiliteMenu(0);
        } else if (w != g_window) {
            return;
        } else if (part == 4) { /* inDrag */
            static const Rect limit = {-32000, -32000, 32000, 32000};
            DragWindow(w, ev->where, &limit);
        } else if (part == 6) { /* inGoAway */
            if (TrackGoAway(w, ev->where))
                g_quit = 1;
        } else if (part == 3) { /* inContent */
            if (FrontWindow() != w) {
                SelectWindow(w);
            } else {
                uint32_t where = ev->where;
                SetPort(g_window);
                small_font(0);
                face_back();
                GlobalToLocal(&where);
                content_click((int16_t)where, (int16_t)(where >> 16));
            }
        }
    } else if (ev->what == 3 || ev->what == 5) { /* keyDown, autoKey */
        if (ev->modifiers & kCommandKey) {
            if (ev->what == 3 && (MenuKey((uint8_t)ev->message) >> 16) == kFileMenu)
                g_quit = 1;
            HiliteMenu(0);
        } else {
            SetPort(g_window);
            face_back();
            typed((uint8_t)ev->message, (ev->modifiers & kShiftKey) != 0);
        }
    } else if (ev->what == kHighLevelEvent) {
        (void)AEProcessAppleEvent(ev);
    } else if (ev->what == 8 && (WindowRef)(uintptr_t)ev->message == g_window) { /* activateEvt */
        if (ev->modifiers & 1u) { /* another program may have written meanwhile */
            int pending = 0;
            for (int i = 0; i < kIpFields; i++)
                pending |= g_fields.f[i].edited;
            if (!pending) {
                reload();
                redraw(kIpHeight);
            }
        } else {
            (void)save();
            redraw(kIpHeight);
        }
    } else if (ev->what == 6 && (WindowRef)(uintptr_t)ev->message == g_window) { /* updateEvt */
        BeginUpdate(g_window);
        draw_window(kIpHeight);
        EndUpdate(g_window);
    }
}

void InternetPanelMain(void)
{
    InitGraf((uint8_t *)g_qd + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFF, 0);
    install_handler(FOURCC('o', 'a', 'p', 'p'), open_proc);
    install_handler(FOURCC('q', 'u', 'i', 't'), quit_proc);
    make_menus();
    g_gd = DMGetFirstScreenDevice(1);
    if (ICStart(&g_ic, FOURCC('C', 'p', 'I', 'N')) != noErr)
        return;
    reload();
    g_focus = ip_first_field(g_tab);

    Rect bounds = {kFirstTop, kFirstLeft, (int16_t)(kFirstTop + kIpHeight), kFirstLeft + kSpWidth};
    g_window = NewCWindow(0, &bounds, kTitle, 1, 4 /* noGrowDocProc */, (WindowRef)(intptr_t)-1, 1, 0);
    if (g_window) {
        redraw(kIpHeight);
        while (!g_quit) {
            EventRecord ev;
            if (WaitNextEvent(0xFFFF, &ev, 30, 0))
                ip_event(&ev);
        }
        (void)save();
        DisposeWindow(g_window);
    }
    (void)ICStop(g_ic);
}

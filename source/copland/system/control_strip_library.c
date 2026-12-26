/* ---------------------------------------------------------------------------------------------------
 * ControlStrip: the library of the 22 calls of D11E4's ControlStrip.h, in place of D11E4's placeholder
 * library of the same name, whose calls all stop in the debugger. 68K programs reach these through the
 * _AAF2 trap and ControlStripDIL, unchanged.
 *
 * The state is the file "Control Strip Preferences"; the resident helper reads it about once a second, so
 * a change is on the screen within a second. SBSavePreferences keeps each named handle as a resource
 * 'sprf' of that file (the project's choice; Apple's storage is not known).
 *
 * SBTrackPopupMenu draws and tracks the menu itself. D11E4's Menus skips the setup of its menu list and
 * menu windows for a program that is background only (INIT_Menus, processMode 0x400), and the modules run in
 * one: PopUpMenuSelect there stops the machine. Our menu reads the items of the caller's MenuRef; it has no
 * submenus, icons or item styles, gives way to other programs while it is open, and closes by itself after
 * 30 seconds or when another program comes to the front.
 *
 * What differs from Apple's Control Strip, as far as the project knows it: SBTrackSlider is a pop-up menu
 * of the values, SBShowHelpString shows nothing (the project's rule about help texts), the hot key is
 * stored and nothing acts on it, and the look of the bar graphs is our own.
 * --------------------------------------------------------------------------------------------------- */
#include "control_strip_mac.h"


/* Resources, Menus, Icons, Dialogs, QuickDraw (InterfaceLib) */
extern int16_t CurResFile(void);
extern void UseResFile(int16_t refNum);
extern int16_t FSpOpenResFile(const FSSpec *spec, int8_t permission);
extern void FSpCreateResFile(const FSSpec *spec, uint32_t creator, uint32_t fileType, int16_t scriptTag);
extern void CloseResFile(int16_t refNum);
extern int16_t ResError(void);
extern Handle Get1NamedResource(uint32_t type, const uint8_t *name);
extern Handle Get1Resource(uint32_t type, int16_t id);
extern void RemoveResource(Handle h);
extern void DetachResource(Handle h);
extern void AddResource(Handle h, uint32_t type, int16_t id, const uint8_t *name);
extern void WriteResource(Handle h);
extern int16_t Unique1ID(uint32_t type);
extern OSErr HandToHand(Handle *h);
extern void DisposeHandle(Handle h);
extern int32_t GetHandleSize(Handle h);
extern OSErr NewIconSuite(Handle *suite);
extern OSErr AddIconToSuite(Handle icon, Handle suite, uint32_t type);
extern int16_t CountMItems(MenuRef menu);
extern void GetMenuItemText(MenuRef menu, int16_t item, uint8_t *text);
extern void GetItemMark(MenuRef menu, int16_t item, int16_t *mark);
extern void DisposeMenu(MenuRef menu);
extern void LocalToGlobal(uint32_t *point);
extern void ModalDialog(void *filterProc, int16_t *itemHit);
extern void SetMenuItemText(MenuRef menu, int16_t item, const uint8_t *text);

/* Windows, Processes, events */
typedef struct {
    uint32_t hi, lo;
} ProcessSerialNumber;
extern int32_t NewLayerRef(int32_t behind, uint32_t tag, int32_t scope, int32_t refCon, int32_t flag, void **layer);
extern void DisposeLayerRef(void *layer);
extern int32_t NewWindowRefIn(const Rect *bounds, int32_t procID, int32_t handler, int32_t refCon,
                              int32_t spare1, int32_t behind, void *layer, WindowRef *window);
extern void ShowWindow(WindowRef window);
extern void *GetWindowPort(WindowRef window);
extern void GetPort(void **port);
extern Boolean Button(void);
extern OSErr GetFrontProcess(ProcessSerialNumber *psn);
extern void ***GetMainDevice(void);

enum { resNotFound = -192, paramErr = -50, kResPref = 0x73707266 /* 'sprf' */, kSliderMenuID = 236 };

/* ---- visibility ---- */
Boolean SBIsControlStripVisible(void)
{
    CsPrefs p;
    cs_load_prefs(&p);
    return (Boolean)(p.visible != 0);
}

void SBShowHideControlStrip(Boolean showIt)
{
    CsPrefs p;
    cs_load_prefs(&p);
    p.visible = showIt != 0;
    (void)cs_save_prefs(&p);
}

/* The startup volume is there on every machine of the project. */
Boolean SBSafeToAccessStartupDisk(void)
{
    return 1;
}

/* ---- modules' resources and preferences ---- */
int16_t SBOpenModuleResourceFile(uint32_t fileCreator)
{
    int16_t vref, ref = -1;
    int32_t folder = cs_modules_folder(&vref);
    CInfoPB pb;
    uint8_t name[64];
    if (!folder)
        return -1;
    for (int i = 1; i < 200 && folder_item(vref, folder, i, &pb, name); i++) {
        FSSpec spec;
        if ((pb.ioFlAttrib & kDirAttribute) || pb.fdType != FOURCC('s', 'd', 'e', 'v') ||
            pb.fdCreator != fileCreator || FSMakeFSSpec(vref, folder, name, &spec) != noErr)
            continue;
        ref = FSpOpenResFile(&spec, fsRdPerm);
        break;
    }
    return ref;
}

static int16_t open_prefs_resources(FSSpec *spec, Boolean create)
{
    int16_t ref;
    OSErr err = cs_prefs_spec((const uint8_t *)CS_PREFS_NAME, spec, create);
    if (err != noErr && err != fnfErr)
        return -1;
    ref = FSpOpenResFile(spec, create ? fsRdWrPerm : fsRdPerm);
    if (ref == -1 && create) {
        FSpCreateResFile(spec, FOURCC('t', 't', 'x', 't'), FOURCC('T', 'E', 'X', 'T'), 0);
        ref = FSpOpenResFile(spec, fsRdWrPerm);
    }
    return ref;
}

OSErr SBLoadPreferences(const uint8_t *name, Handle *preferences)
{
    FSSpec spec;
    int16_t old, ref;
    Handle h = 0;
    if (!name || !preferences)
        return paramErr;
    *preferences = 0;
    old = CurResFile();
    ref = open_prefs_resources(&spec, 0);
    if (ref != -1) {
        h = Get1NamedResource(kResPref, name);
        if (h) {
            DetachResource(h);
            *preferences = h;
        }
        CloseResFile(ref);
    }
    UseResFile(old);
    return h ? noErr : resNotFound;
}

OSErr SBSavePreferences(const uint8_t *name, Handle preferences)
{
    FSSpec spec;
    int16_t old, ref;
    Handle h, copy = preferences;
    OSErr err;
    if (!name || !name[0] || !preferences)
        return paramErr;
    err = HandToHand(&copy); /* the file keeps its own handle; the caller's stays the caller's */
    if (err != noErr)
        return err;
    old = CurResFile();
    ref = open_prefs_resources(&spec, 1);
    if (ref == -1) {
        err = ResError();
        DisposeHandle(copy);
        UseResFile(old);
        return err ? err : -1;
    }
    h = Get1NamedResource(kResPref, name);
    if (h) {
        RemoveResource(h);
        DisposeHandle(h);
    }
    AddResource(copy, kResPref, Unique1ID(kResPref), name);
    err = ResError();
    if (err == noErr) {
        WriteResource(copy);
        err = ResError();
    } else {
        DisposeHandle(copy);
    }
    CloseResFile(ref);
    UseResFile(old);
    (void)FlushVol(0, spec.vRefNum);
    return err;
}

void SBGetDetachedIndString(uint8_t *theString, Handle stringList, int16_t whichString)
{
    if (!theString)
        return;
    theString[0] = 0;
    if (stringList && *stringList)
        cs_list_string((const uint8_t *)*stringList, GetHandleSize(stringList), whichString, theString);
}

/* The icons of the current resource file, detached: the suite outlives the file. */
OSErr SBGetDetachIconSuite(Handle *theIconSuite, int16_t theResID, uint32_t selector)
{
    static const struct {
        uint32_t bit, type;
    } kinds[9] = {
        {0x00001u, FOURCC('I', 'C', 'N', '#')}, {0x00002u, FOURCC('i', 'c', 'l', '4')},
        {0x00004u, FOURCC('i', 'c', 'l', '8')}, {0x00100u, FOURCC('i', 'c', 's', '#')},
        {0x00200u, FOURCC('i', 'c', 's', '4')}, {0x00400u, FOURCC('i', 'c', 's', '8')},
        {0x10000u, FOURCC('i', 'c', 'm', '#')}, {0x20000u, FOURCC('i', 'c', 'm', '4')},
        {0x40000u, FOURCC('i', 'c', 'm', '8')}};
    Handle suite = 0;
    OSErr err;
    int found = 0;
    if (!theIconSuite)
        return paramErr;
    *theIconSuite = 0;
    err = NewIconSuite(&suite);
    if (err != noErr)
        return err;
    for (int i = 0; i < 9; i++) {
        Handle h;
        if (!(selector & kinds[i].bit))
            continue;
        h = Get1Resource(kinds[i].type, theResID);
        if (!h)
            continue;
        DetachResource(h);
        if (AddIconToSuite(h, suite, kinds[i].type) == noErr)
            found = 1;
        else
            DisposeHandle(h);
    }
    if (!found) {
        DisposeHandle(suite);
        return resNotFound;
    }
    *theIconSuite = suite;
    return noErr;
}

/* ---- interface elements ---- */
/* A line "-" is a separator and cannot be chosen. */
static int popup_chooses(MenuRef menu, int item)
{
    uint8_t text[256];
    if (item <= 0)
        return 0;
    text[0] = 0;
    GetMenuItemText(menu, (int16_t)item, text);
    return !(text[0] == 1 && text[1] == '-');
}

/* MBTicks, low memory 0x16E: the tick count of the last mouse button event. Not every input path need keep
 * it; cs_track_poll does nothing with a value that never moves. The host test supplies the value. */
#ifndef CS_BUTTON_STAMP
static uint32_t low_memory_button_stamp(void)
{
    volatile uintptr_t at = 0x16E;
    return *(volatile const uint32_t *)at;
}
#define CS_BUTTON_STAMP() low_memory_button_stamp()
#endif

static void popup_draw_item(MenuRef menu, int item, int wide, int high, int lit)
{
    static const uint8_t mark_text[2] = {1, 0x12 /* the check mark of the system font */};
    RGBColor black = {0, 0, 0}, white = {0xFFFF, 0xFFFF, 0xFFFF};
    uint8_t text[256];
    int16_t mark = 0;
    int top = 1 + (item - 1) * high, base = top + (high + 9) / 2;
    Rect r = {(int16_t)top, 1, (int16_t)(top + high), (int16_t)(wide - 1)};
    text[0] = 0;
    GetMenuItemText(menu, (int16_t)item, text);
    RGBForeColor(lit ? &black : &white);
    PaintRect(&r);
    RGBForeColor(lit ? &white : &black);
    if (text[0] == 1 && text[1] == '-') {
        Rect line = {(int16_t)(top + high / 2), 1, (int16_t)(top + high / 2 + 1), (int16_t)(wide - 1)};
        RGBForeColor(&black);
        PaintRect(&line);
        return;
    }
    GetItemMark(menu, (int16_t)item, &mark);
    if (mark) {
        MoveTo(4, (int16_t)base);
        DrawString(mark_text);
    }
    MoveTo(16, (int16_t)base);
    DrawString(text);
}

/* Opens the window, follows the mouse and returns the chosen item, or 0. Every turn of the loop waits in
 * WaitNextEvent, so the other programs and the pointer go on. */
static int popup_track(MenuRef menu, int top, int left)
{
    ProcessSerialNumber before = {0, 0}, now = {0, 0};
    CsRect screen = {0, 0, 480, 640}, r;
    CsTrack track = {0, 0, 0, 0, 0};
    void ***gd = GetMainDevice();
    void *layer = 0, *old = 0;
    WindowRef window = 0;
    Rect bounds;
    uint32_t start;
    int count = CountMItems(menu), wide = 0, high, lit = 0, choice = -1;

    if (count < 1)
        return 0;
    if (count > kCsPopupMaxItems)
        count = kCsPopupMaxItems;
    if (gd && *gd) { /* GDevice: gdRect at 34 */
        const int16_t *b = (const int16_t *)(const void *)((const uint8_t *)*gd + 34);
        screen.top = b[0], screen.left = b[1], screen.bottom = b[2], screen.right = b[3];
    }
    GetPort(&old);
    TextFont(0);
    TextSize(12);
    for (int i = 1; i <= count; i++) {
        uint8_t text[256];
        int w;
        text[0] = 0;
        GetMenuItemText(menu, (int16_t)i, text);
        w = StringWidth(text) + 32;
        if (w > wide)
            wide = w;
    }
    high = cs_popup_item_high(&screen, count);
    cs_popup_rect(&screen, top, left, wide, count, high, &r);
    bounds.top = r.top, bounds.left = r.left, bounds.bottom = r.bottom, bounds.right = r.right;
    if (NewLayerRef(-1, FOURCC('m', 'e', 'n', 'u'), 0, 0, 1, &layer) != 0 || !layer)
        return 0;
    if (NewWindowRefIn(&bounds, 2 /* plainDBox */, 0, 0, 0, -1, layer, &window) != 0 || !window) {
        DisposeLayerRef(layer);
        return 0;
    }
    ShowWindow(window);
    SetPort(GetWindowPort(window));
    TextFont(0);
    TextSize(12);
    {
        RGBColor black = {0, 0, 0};
        Rect frame = {0, 0, (int16_t)(r.bottom - r.top), (int16_t)wide};
        RGBForeColor(&black);
        FrameRect(&frame);
    }
    for (int i = 1; i <= count; i++)
        popup_draw_item(menu, i, wide, high, 0);

    (void)GetFrontProcess(&before);
    start = TickCount();
    track.was_down = Button() != 0; /* before the stamp: a release in between is then seen as one */
    track.stamp = CS_BUTTON_STAMP();
    while (choice < 0) {
        EventRecord ev;
        uint32_t where;
        Point at;
        int item, down, clicked = WaitNextEvent(1 << 1 /* mouse down */, &ev, 1, 0) && ev.what == 1;

        SetPort(GetWindowPort(window));
        down = Button() != 0;
        if (clicked && !down) { /* a click that was over before it was looked at */
            where = ev.where;
            GlobalToLocal(&where);
            item = cs_popup_item(wide, count, high, (int16_t)(where >> 16), (int16_t)where);
            choice = popup_chooses(menu, item) ? item : 0;
            break;
        }
        GetMouse(&at);
        item = cs_popup_item(wide, count, high, at.v, at.h);
        if (!popup_chooses(menu, item))
            item = 0;
        if (item != lit) {
            if (lit)
                popup_draw_item(menu, lit, wide, high, 0);
            if (item)
                popup_draw_item(menu, item, wide, high, 1);
            lit = item;
        }
        choice = cs_track_poll(&track, down, CS_BUTTON_STAMP(), item);
        if (choice < 0 && ((uint32_t)(TickCount() - start) >= (uint32_t)kCsPopupTicks ||
                           (GetFrontProcess(&now) == noErr && (now.hi != before.hi || now.lo != before.lo))))
            choice = 0;
    }
    DisposeWindow(window);
    DisposeLayerRef(layer);
    SetPort(old);
    return choice;
}

/* moduleRect is in the current port; the menu comes up above its top left corner. */
int16_t SBTrackPopupMenu(const Rect *moduleRect, MenuRef theMenu)
{
    uint32_t at;
    if (!moduleRect || !theMenu)
        return 0;
    at = ((uint32_t)(uint16_t)moduleRect->top << 16) | (uint16_t)moduleRect->left;
    LocalToGlobal(&at);
    return (int16_t)popup_track(theMenu, (int16_t)(at >> 16), (int16_t)at);
}

int16_t SBTrackSlider(const Rect *moduleRect, int16_t ticksOnSlider, int16_t initialValue)
{
    static const uint8_t title[] = "\x01" "s";
    MenuRef menu;
    int16_t item, ticks = ticksOnSlider > 32 ? 32 : ticksOnSlider;
    if (!moduleRect || ticks < 1)
        return initialValue;
    menu = NewMenu(kSliderMenuID, title);
    if (!menu)
        return initialValue;
    for (int16_t i = 0; i <= ticks; i++) { /* the top item is the highest value */
        int v = ticks - i;
        uint8_t text[4];
        int n = 0;
        if (v >= 10)
            text[++n] = (uint8_t)('0' + v / 10);
        text[++n] = (uint8_t)('0' + v % 10);
        text[0] = (uint8_t)n;
        AppendMenu(menu, (const uint8_t *)"\x01" " ");
        SetMenuItemText(menu, (int16_t)(i + 1), text);
    }
    item = SBTrackPopupMenu(moduleRect, menu);
    DisposeMenu(menu);
    return item ? (int16_t)(ticks + 1 - item) : initialValue;
}

OSErr SBShowHelpString(const Rect *moduleRect, uint8_t *helpString)
{
    (void)moduleRect;
    (void)helpString;
    return noErr;
}

int16_t SBGetBarGraphWidth(int16_t barCount)
{
    return (int16_t)cs_bar_width(barCount);
}

/* barGraphTopLeft is a Point in one register: the vertical coordinate in the high half. direction: -1 the
 * bars grow to the left, 0 all the same height, 1 they grow to the right. */
void SBDrawBarGraph(int16_t level, int16_t barCount, int16_t direction, uint32_t barGraphTopLeft)
{
    int top = (int16_t)(barGraphTopLeft >> 16), left = (int16_t)barGraphTopLeft;
    for (int i = 0; i < barCount && i < 64; i++) {
        int high = 10, from = i;
        Rect r;
        if (direction < 0)
            from = barCount - 1 - i;
        if (direction)
            high = 3 + (7 * from + 1) / (barCount > 1 ? barCount - 1 : 1);
        r.left = (int16_t)(left + 3 * i);
        r.right = (int16_t)(r.left + 2);
        r.bottom = (int16_t)(top + 10);
        r.top = (int16_t)(r.bottom - high);
        if ((direction < 0 ? from : i) < level)
            PaintRect(&r);
        else
            FrameRect(&r);
    }
}

void SBModalDialogInContext(void *filterProc, int16_t *itemHit)
{
    ModalDialog(filterProc, itemHit);
}

/* ---- font, size and hot key ---- */
OSErr SBGetControlStripFontID(int16_t *fontID)
{
    CsPrefs p;
    if (!fontID)
        return paramErr;
    cs_load_prefs(&p);
    *fontID = (int16_t)p.font;
    return noErr;
}

OSErr SBSetControlStripFontID(int16_t fontID)
{
    CsPrefs p;
    if (fontID < 0)
        return paramErr;
    cs_load_prefs(&p);
    p.font = fontID;
    return cs_save_prefs(&p);
}

OSErr SBGetControlStripFontSize(int16_t *fontSize)
{
    CsPrefs p;
    if (!fontSize)
        return paramErr;
    cs_load_prefs(&p);
    *fontSize = (int16_t)p.size;
    return noErr;
}

OSErr SBSetControlStripFontSize(int16_t fontSize)
{
    CsPrefs p;
    if (fontSize < 6 || fontSize > 24)
        return paramErr;
    cs_load_prefs(&p);
    p.size = fontSize;
    return cs_save_prefs(&p);
}

OSErr SBGetShowHideHotKey(int16_t *modifiers, uint8_t *keyCode)
{
    CsPrefs p;
    if (!modifiers || !keyCode)
        return paramErr;
    cs_load_prefs(&p);
    *modifiers = (int16_t)p.hotmod;
    *keyCode = (uint8_t)p.hotcode;
    return noErr;
}

OSErr SBSetShowHideHotKey(int16_t modifiers, uint8_t keyCode)
{
    CsPrefs p;
    if (modifiers < 0 || keyCode > 127)
        return paramErr;
    cs_load_prefs(&p);
    p.hotmod = modifiers;
    p.hotcode = keyCode;
    return cs_save_prefs(&p);
}

OSErr SBIsShowHideHotKeyEnabled(Boolean *enabled)
{
    CsPrefs p;
    if (!enabled)
        return paramErr;
    cs_load_prefs(&p);
    *enabled = (Boolean)(p.hotkeyon != 0);
    return noErr;
}

OSErr SBEnableShowHideHotKey(Boolean enabled)
{
    CsPrefs p;
    cs_load_prefs(&p);
    p.hotkeyon = enabled != 0;
    return cs_save_prefs(&p);
}

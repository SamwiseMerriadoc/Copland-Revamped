/* ---------------------------------------------------------------------------------------------------
 * OpenCarbon (proof of concept) -- a clean-room Carbon compatibility library for Copland D11E4.
 *
 * Name: the library is OpenCarbon (owner decision 2026-12-23); until then it was called CarbonLib (proof
 * of concept). Its code fragment name, in the 'cfrg' resource, stays "CarbonLib", because Carbon programs
 * import a fragment of that name and the Code Fragment Manager looks a library up by it. Likewise the Open
 * Transport part keeps the fragment name "Apple;Carbon;Networking". Only the Mac file names, sources and
 * build outputs carry the OpenCarbon name.
 *
 * Owner decision 2026-12-18: Carbon support is a long-term roadmap item (now GM-3, after GM-2, both in the
 * planned release 2.0 "Williams": owner, 2026-12-23); this proof of concept is written and tested now.
 * Target: the two Carbon programs in the owner's "PPC Testers"
 * archive, StuffIt Expander 6 and DropStuff 6, which today stop at launch with "Can't load CarbonLib"
 * (CFM error -2804), and the Carbon fragments of the StuffIt Engine both of them load (Mac OS 9.2.1
 * CD, "Aladdin System Folder:Extensions"): 28 fragments, StuffItEngineLibCarbon and SitEng*.
 *
 * How it is built. On Mac OS 8.6-9 Apple's CarbonLib was a library layered over the classic Toolbox;
 * OpenCarbon is the same idea, and the same construction as D11E4's own InterfaceLib, whose 2,477
 * exports are all re-exports (PEF section -3) of the Dialogs, Windows, Controls, Files... libraries
 * (VERIFIED with pefdump, 2026-12-18). So:
 *   - 381 Carbon names that a D11E4 library already exports under the same name are re-exported
 *     (manifest config/pef/opencarbon.json, key "reexports"): no code here, no calling-convention glue;
 *   - this file implements the rest: the two the test programs import as required
 *     (GetDialogItemAsControl, StandardAlert) and the optional ones (accessors, callback wrappers,
 *     menu enabling, theme drawing state, the top resource file). Optional imports are not safe to
 *     leave unresolved: both test programs call NewIOCompletionUPP without checking it, and an
 *     unresolved import is a null transition vector (first test, 2026-12-18: illegal instruction at
 *     *(0), r12 = 0, return address matching that call in each program). So every CarbonLib name the
 *     programs import is provided; the Carbon areas this proof of concept does not implement (Carbon
 *     Printing, Navigation Services, Internet Config, Unicode conversion, custom list and control
 *     definitions, menu command IDs) answer "not available" (unimpErr, -4; NavServicesCanRun false).
 *     Open Transport is a separate library, fragment "Apple;Carbon;Networking" (opencarbon_networking.c).
 *   - Carbon programs do not call InitGraf/InitFonts/InitWindows/InitMenus/TEInit/InitDialogs (they
 *     are not part of Carbon); OpenCarbon's initialization routine does it for each program that loads
 *     it, with QuickDraw globals in this library's per-process data.
 *
 * Clean room: structure offsets are the classic layouts documented in Inside Macintosh (GrafPort,
 * DialogRecord, ControlRecord, Region, AEDesc, EventRecord, QDGlobals, DITL); Carbon signatures are the
 * public Carbon API. No Apple code or header is used. Exported functions take register arguments only
 * (elf2pef's CFM entry thunk); NewDialog's ninth argument goes through "import_stack_words".
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

typedef int16_t OSErr;
typedef int32_t OSStatus;
typedef uint8_t Boolean;
typedef char **Handle;
typedef void *Ptr;
typedef uint8_t *GrafPtr;          /* classic GrafPort / CGrafPort: byte offsets below */
typedef uint8_t *DialogRef;
typedef uint8_t *WindowRef;
typedef Handle ControlRef;
typedef Handle MenuRef;
typedef Handle RgnHandle;
typedef void *UniversalProcPtr;
typedef const uint8_t *ConstStr255Param;

typedef struct {
    int16_t top, left, bottom, right;
} Rect;

typedef struct {
    uint16_t red, green, blue;
} RGBColor;

enum { noErr = 0, unimpErr = -4, paramErr = -50, memFullErr = -108, resFNotFound = -193 };

/* ---- D11E4 imports (InterfaceLib unless the manifest says otherwise) ---- */
extern void InitGraf(void *thePortField);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
extern void FlushEvents(uint16_t whichMask, uint16_t stopMask);
extern void GetPort(GrafPtr *port);
extern void SetPort(GrafPtr port);
extern void CopyRgn(RgnHandle src, RgnHandle dst);
extern void GetForeColor(RGBColor *c);
extern void GetBackColor(RGBColor *c);
extern void RGBForeColor(const RGBColor *c);
extern void RGBBackColor(const RGBColor *c);
extern void GetPenState(void *pnState);
extern void SetPenState(const void *pnState);
extern void PenNormal(void);
extern void TextFont(int16_t font);
extern void TextFace(int16_t face);
extern void TextMode(int16_t mode);
extern void TextSize(int16_t size);
extern Boolean EventAvail(uint16_t mask, void *event);
extern int32_t GetHandleSize(Handle h);
extern Handle NewHandle(int32_t size);
extern Ptr NewPtrClear(int32_t size);
extern void DisposePtr(Ptr p);
extern void EnableItem(MenuRef menu, int16_t item);
extern void DisableItem(MenuRef menu, int16_t item);
extern void GetDialogItem(DialogRef d, int16_t item, int16_t *type, Handle *h, Rect *box);
extern DialogRef NewDialog(void *storage, const Rect *bounds, ConstStr255Param title, Boolean visible,
                           int16_t procID, WindowRef behind, Boolean goAway, int32_t refCon, Handle items);
extern OSErr SetDialogDefaultItem(DialogRef d, int16_t item);
extern OSErr SetDialogCancelItem(DialogRef d, int16_t item);
extern void ModalDialog(UniversalProcPtr filter, int16_t *itemHit);
extern void DisposeDialog(DialogRef d);
extern UniversalProcPtr NewRoutineDescriptor(void *proc, uint32_t procInfo, uint8_t isa);
extern void DisposeRoutineDescriptor(UniversalProcPtr upp);
extern WindowRef GetDialogWindow(DialogRef d);                 /* Dialogs */
extern GrafPtr GetWindowPort(WindowRef w);                     /* Windows */
extern OSErr GetControlData(ControlRef c, int16_t part, uint32_t tag, int32_t size, void *buf,
                            int32_t *actual);                  /* Controls */
extern Handle LMGetTopMapHndl(void);
extern void HiliteControl(ControlRef c, int16_t hilite);
extern Boolean EmptyRgn(RgnHandle rgn);
extern void IUDatePString(int32_t dateTime, int32_t longFlag, uint8_t *result, Handle intlHandle);
extern void IUTimePString(int32_t dateTime, Boolean wantSeconds, uint8_t *result, Handle intlHandle);
extern int32_t CallUniversalProc(UniversalProcPtr upp, uint32_t procInfo, ...);
extern OSErr NewGestaltValue(uint32_t selector, int32_t value);        /* Gestalt */
extern OSErr ReplaceGestaltValue(uint32_t selector, int32_t value);    /* Gestalt */

/* ---- small helpers (no library calls: the fragment imports no C library) ---- */
static int16_t rd16(const uint8_t *p) { return (int16_t)((p[0] << 8) | p[1]); }
static uint32_t rd32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static void wr16(uint8_t *p, int16_t v)
{
    p[0] = (uint8_t)((uint16_t)v >> 8);
    p[1] = (uint8_t)v;
}
static void copy_bytes(uint8_t *dst, const uint8_t *src, uint32_t n)
{
    for (volatile uint32_t i = 0; i < n; i++)      /* volatile: keep GCC from calling memcpy */
        dst[i] = src[i];
}

/* ===================================================================================================
 * Initialization: QuickDraw globals (QDGlobals, mac68k layout: privates 76, randSeed 4, screenBits 14,
 * arrow 68, five patterns 40, thePort 4 = 206 bytes; thePort at 202) and the Toolbox managers.
 * =================================================================================================== */
static uint32_t g_qd[52];                    /* 208 bytes, word aligned */
#define QD_BYTES ((uint8_t *)g_qd)
#define QD_THEPORT_FIELD (QD_BYTES + 202)
#define QD_SCREEN_BOUNDS (QD_BYTES + 80 + 6)

OSErr OpenCarbonInit(const void *initBlock)
{
    (void)initBlock;
    InitGraf(QD_THEPORT_FIELD);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFF, 0);
    /* gestaltCarbonVersion 'cbon' (BCD). Both test programs read it and stop below 0x0104 with "requires
     * CarbonLib 1.0.4 or later" (StuffIt Expander code+0x1A78: Gestalt('cbon'), cmpwi 0x104; VERIFIED
     * 2026-12-18). 0x0104 is that minimum: it does not mean all of CarbonLib 1.0.4 is implemented. */
    if (NewGestaltValue(0x63626F6Eu, 0x0104) != noErr)
        (void)ReplaceGestaltValue(0x63626F6Eu, 0x0104);
    return noErr;
}

/* ===================================================================================================
 * Required by the test programs
 * =================================================================================================== */

/* Dialog item types: ctrlItem (4) + btnCtrl/chkCtrl/radCtrl/resCtrl (0..3); itemDisable is 0x80. */
OSErr GetDialogItemAsControl(DialogRef d, int16_t item, ControlRef *outControl)
{
    int16_t type = 0;
    Handle h = 0;
    Rect box;
    if (!outControl)
        return paramErr;
    GetDialogItem(d, item, &type, &h, &box);
    type &= 0x7F;
    if (type >= 4 && type <= 7 && h) {
        *outControl = (ControlRef)h;
        return noErr;
    }
    *outControl = 0;
    return paramErr;   /* Carbon's own "item is not a control" code is not used here: UNKNOWN */
}

/* AlertStdAlertParamRec (mac68k): movable 0, helpButton 1, filterProc 2, defaultText 6, cancelText 10,
 * otherText 14, defaultButton 18, cancelButton 20, position 22. Text pointer -1 = the standard word. */
static const uint8_t kOK[] = {2, 'O', 'K'};
static const uint8_t kCancel[] = {6, 'C', 'a', 'n', 'c', 'e', 'l'};
static const uint8_t kDontSave[] = {10, 'D', 'o', 'n', '\'', 't', ' ', 'S', 'a', 'v', 'e'};
static const uint8_t kEmpty[] = {0};

/* Append one DITL item; returns the new length. Item: placeholder 4, rect 8, type 1, data (length-
 * prefixed, padded to even). */
static uint32_t ditl_item(uint8_t *buf, uint32_t at, int16_t t, int16_t l, int16_t b, int16_t r, uint8_t type,
                          const uint8_t *data, uint8_t len)
{
    uint8_t *p = buf + at;
    for (int k = 0; k < 4; k++)
        p[k] = 0;
    wr16(p + 4, t), wr16(p + 6, l), wr16(p + 8, b), wr16(p + 10, r);
    p[12] = type;
    p[13] = len;
    copy_bytes(p + 14, data, len);
    uint32_t n = 14u + len;
    if (n & 1u)
        p[n++] = 0;
    return at + n;
}

static const uint8_t *button_text(const uint8_t *param, int off, const uint8_t *standard)
{
    if (!param)
        return off == 6 ? standard : 0;
    uint32_t p = rd32(param + off);
    if (p == 0xFFFFFFFFu)
        return standard;
    return (const uint8_t *)(uintptr_t)p;
}

OSErr StandardAlert(int16_t alertType, ConstStr255Param error, ConstStr255Param explanation, const uint8_t *param,
                    int16_t *outItemHit)
{
    const uint8_t *txt[3] = {button_text(param, 6, kOK), button_text(param, 10, kCancel),
                             button_text(param, 14, kDontSave)};
    int16_t def = param ? rd16(param + 18) : 1, cancel = param ? rd16(param + 20) : 0;
    Boolean movable = param ? param[0] : 0;
    UniversalProcPtr filter = param ? (UniversalProcPtr)(uintptr_t)rd32(param + 2) : 0;
    if (!error)
        error = kEmpty;
    const int16_t W = 400, textL = alertType >= 0 && alertType <= 2 ? 74 : 20;
    int16_t y = 10;
    static uint8_t ditl[2 + 6 * (14 + 256)];
    uint32_t at = 2;
    int16_t errB = (int16_t)(y + 48), expB = explanation && explanation[0] ? (int16_t)(errB + 70) : errB;
    int16_t bt = (int16_t)(expB + 12), H = (int16_t)(bt + 20 + 14);
    /* items 1..3: default/cancel/other buttons (an absent one is placed outside the window) */
    int16_t right = (int16_t)(W - 20);
    for (int k = 0; k < 3; k++) {
        if (txt[k]) {
            int16_t l = k == 2 ? 20 : (int16_t)(right - 72);
            at = ditl_item(ditl, at, bt, l, (int16_t)(bt + 20), (int16_t)(l + 72), 4, txt[k] + 1, txt[k][0]);
            if (k != 2)
                right = (int16_t)(right - 72 - 12);
        } else {
            at = ditl_item(ditl, at, -200, -200, -180, -128, 4 | 0x80, kEmpty, 0);
        }
    }
    at = ditl_item(ditl, at, y, textL, errB, (int16_t)(W - 20), 8 | 0x80, error + 1, error[0]);
    uint8_t n = 4;
    if (explanation && explanation[0]) {
        at = ditl_item(ditl, at, (int16_t)(errB + 4), textL, expB, (int16_t)(W - 20), 8 | 0x80, explanation + 1,
                       explanation[0]);
        n++;
    }
    if (alertType >= 0 && alertType <= 2) {                    /* system icons: stop 0, note 1, caution 2 */
        uint8_t id[2] = {0, (uint8_t)alertType};
        at = ditl_item(ditl, at, 10, 20, 42, 52, 32 | 0x80, id, 2);
        n++;
    }
    wr16(ditl, (int16_t)(n - 1));
    Handle items = NewHandle((int32_t)at);
    if (!items)
        return memFullErr;
    copy_bytes((uint8_t *)*items, ditl, at);

    int16_t sl = rd16(QD_SCREEN_BOUNDS + 2), st = rd16(QD_SCREEN_BOUNDS), sr = rd16(QD_SCREEN_BOUNDS + 6),
            sb = rd16(QD_SCREEN_BOUNDS + 4);
    if (sr - sl < W || sb - st < H)
        sl = 0, st = 0, sr = 640, sb = 480;
    Rect bounds;
    bounds.left = (int16_t)(sl + (sr - sl - W) / 2);
    bounds.top = (int16_t)(st + (sb - st - H) / 3);
    bounds.right = (int16_t)(bounds.left + W);
    bounds.bottom = (int16_t)(bounds.top + H);
    DialogRef d = NewDialog(0, &bounds, kEmpty, 1, movable ? 5 : 1, (WindowRef)(intptr_t)-1, 0, 0, items);
    if (!d)
        return memFullErr;
    if (def >= 1 && def <= 3)
        SetDialogDefaultItem(d, def);
    if (cancel >= 1 && cancel <= 3)
        SetDialogCancelItem(d, cancel);
    int16_t hit = 0;
    do {
        ModalDialog(filter, &hit);
    } while (hit < 1 || hit > 3 || !txt[hit - 1]);
    DisposeDialog(d);
    if (outItemHit)
        *outItemHit = hit;
    return noErr;
}

/* ===================================================================================================
 * Optional (weak) imports of the test programs: accessors over the classic structures
 * GrafPort/CGrafPort: portRect 16, visRgn 24, pnLoc..: txFont 68, txFace 70, txMode 72, txSize 74,
 * spExtra 76; CGrafPort has portPixMap at 2 and portVersion (top bits 0xC000) at 6.
 * =================================================================================================== */
static void get_rect(const uint8_t *p, Rect *r)
{
    r->top = rd16(p), r->left = rd16(p + 2), r->bottom = rd16(p + 4), r->right = rd16(p + 6);
}

Rect *GetPortBounds(GrafPtr port, Rect *r)
{
    get_rect(port + 16, r);
    return r;
}

RgnHandle GetPortVisibleRegion(GrafPtr port, RgnHandle rgn)
{
    CopyRgn((RgnHandle)(uintptr_t)rd32(port + 24), rgn);
    return rgn;
}

int16_t GetPortTextFont(GrafPtr port) { return rd16(port + 68); }
uint8_t GetPortTextFace(GrafPtr port) { return port[70]; }
int16_t GetPortTextMode(GrafPtr port) { return rd16(port + 72); }
int16_t GetPortTextSize(GrafPtr port) { return rd16(port + 74); }
int32_t GetPortSpExtra(GrafPtr port) { return (int32_t)rd32(port + 76); }

Handle GetPortPixMap(GrafPtr port)
{
    return (rd16(port + 6) & 0xC000) == 0xC000 ? (Handle)(uintptr_t)rd32(port + 2) : 0;
}

/* For CopyBits: &port->portBits, which QuickDraw reads as a PixMap handle in a colour port. */
const void *GetPortBitMapForCopyBits(GrafPtr port) { return port + 2; }

void QDFlushPortBuffer(GrafPtr port, RgnHandle region) { (void)port, (void)region; }

/* Region: rgnSize 0, rgnBBox 2. */
Rect *GetRegionBounds(RgnHandle rgn, Rect *r)
{
    get_rect((const uint8_t *)*rgn + 2, r);
    return r;
}

void SetPortWindowPort(WindowRef w) { SetPort(GetWindowPort(w)); }
GrafPtr GetDialogPort(DialogRef d) { return GetWindowPort(GetDialogWindow(d)); }

/* DialogRecord: WindowRecord (156 bytes), items 156, textH 160. */
Handle GetDialogTextEditHandle(DialogRef d) { return (Handle)(uintptr_t)rd32(d + 160); }

/* ControlRecord: contrlRect 8, contrlData 28. */
Rect *GetControlBounds(ControlRef c, Rect *r)
{
    get_rect((const uint8_t *)*c + 8, r);
    return r;
}

MenuRef GetControlPopupMenuHandle(ControlRef c)
{
    MenuRef m = 0;
    int32_t actual = 0;
    if (GetControlData(c, 0, 0x6D68616Eu /* 'mhan' */, 4, &m, &actual) == noErr && m)
        return m;
    Handle data = (Handle)(uintptr_t)rd32((const uint8_t *)*c + 28);   /* popup CDEF private data */
    return data && *data ? (MenuRef)(uintptr_t)rd32((const uint8_t *)*data) : 0;
}

void EnableMenuItem(MenuRef menu, uint16_t item) { EnableItem(menu, (int16_t)item); }
void DisableMenuItem(MenuRef menu, uint16_t item) { DisableItem(menu, (int16_t)item); }

/* EventRecord: what 0, message 2, when 6, where 10, modifiers 14. Modifier keys only (no button). */
uint32_t GetCurrentKeyModifiers(void)
{
    uint8_t ev[16];
    (void)EventAvail(0, ev);
    return (uint32_t)(uint16_t)rd16(ev + 14) & 0xFF00u;
}

/* AEDesc: descriptorType 0, dataHandle 4. */
int32_t AEGetDescDataSize(const uint8_t *desc)
{
    Handle h = (Handle)(uintptr_t)rd32(desc + 4);
    return h ? GetHandleSize(h) : 0;
}

/* Theme drawing state: the current port's colours, pen and text settings. */
typedef struct {
    RGBColor fore, back;
    uint8_t pen[18];                          /* PenState: pnLoc 4, pnSize 4, pnMode 2, pnPat 8 */
    int16_t font, face, mode, size;
} ThemeState;

OSStatus GetThemeDrawingState(ThemeState **outState)
{
    ThemeState *s = (ThemeState *)NewPtrClear((int32_t)sizeof *s);
    GrafPtr port = 0;
    if (!s)
        return memFullErr;
    GetPort(&port);
    GetForeColor(&s->fore);
    GetBackColor(&s->back);
    GetPenState(s->pen);
    s->font = rd16(port + 68), s->face = port[70], s->mode = rd16(port + 72), s->size = rd16(port + 74);
    *outState = s;
    return noErr;
}

OSStatus SetThemeDrawingState(ThemeState *s, Boolean disposeNow)
{
    if (!s)
        return paramErr;
    RGBForeColor(&s->fore);
    RGBBackColor(&s->back);
    SetPenState(s->pen);
    TextFont(s->font), TextFace(s->face), TextMode(s->mode), TextSize(s->size);
    if (disposeNow)
        DisposePtr(s);
    return noErr;
}

OSStatus NormalizeThemeDrawingState(void)
{
    static const RGBColor black = {0, 0, 0}, white = {0xFFFF, 0xFFFF, 0xFFFF};
    PenNormal();
    RGBForeColor(&black);
    RGBBackColor(&white);
    return noErr;
}

/* ===================================================================================================
 * Callback wrappers (routine descriptors). Mixed Mode procInfo: calling convention in bits 0-3
 * (Pascal 0, C 1), result size code in bits 4-5, then 2 bits per stack parameter from bit 6; size
 * codes: 1 = 1 byte, 2 = 2 bytes, 3 = 4 bytes. Each value is derived from the callback's public
 * signature. Register-based callbacks (timer, I/O completion) are not provided.
 * =================================================================================================== */
#define PI_RESULT(sz) ((uint32_t)(sz) << 4)
#define PI_PARAM(n, sz) ((uint32_t)(sz) << (6 + 2 * ((n) - 1)))
enum { kPowerPCISA = 1 };

/* Boolean (DialogRef, EventRecord *, DialogItemIndex *) */
UniversalProcPtr NewModalFilterUPP(void *p)
{
    return NewRoutineDescriptor(p, PI_RESULT(1) | PI_PARAM(1, 3) | PI_PARAM(2, 3) | PI_PARAM(3, 3), kPowerPCISA);
}
/* void (DialogRef, DialogItemIndex) */
UniversalProcPtr NewUserItemUPP(void *p)
{
    return NewRoutineDescriptor(p, PI_PARAM(1, 3) | PI_PARAM(2, 2), kPowerPCISA);
}
/* OSErr (const AppleEvent *, AppleEvent *, long) */
UniversalProcPtr NewAEEventHandlerUPP(void *p)
{
    return NewRoutineDescriptor(p, PI_RESULT(2) | PI_PARAM(1, 3) | PI_PARAM(2, 3) | PI_PARAM(3, 3), kPowerPCISA);
}
/* SInt32 (SInt16 varCode, ControlRef, ControlDefProcMessage (SInt16), SInt32 param) */
UniversalProcPtr NewControlDefUPP(void *p)
{
    return NewRoutineDescriptor(p, PI_RESULT(3) | PI_PARAM(1, 2) | PI_PARAM(2, 3) | PI_PARAM(3, 2) | PI_PARAM(4, 3),
                                kPowerPCISA);
}
/* void (SInt16 msg, Boolean sel, Rect *, Cell (4 bytes), SInt16 off, SInt16 len, ListHandle) */
UniversalProcPtr NewListDefUPP(void *p)
{
    return NewRoutineDescriptor(p, PI_PARAM(1, 2) | PI_PARAM(2, 1) | PI_PARAM(3, 3) | PI_PARAM(4, 3) | PI_PARAM(5, 2) |
                                       PI_PARAM(6, 2) | PI_PARAM(7, 3),
                                kPowerPCISA);
}
/* Thread Manager callbacks are plain procedure pointers on PowerPC (the classic "TPP" types): D11E4's
 * Threads library calls them as transition vectors. A routine descriptor here made StuffIt Expander
 * jump to 0xAAFE0700, the descriptor's first word (second test, 2026-12-18). So these return the
 * pointer unchanged. */
void *NewThreadEntryUPP(void *p) { return p; }
void *NewThreadSwitchUPP(void *p) { return p; }
/* Boolean (AEDesc *, void *info, void *callBackUD, NavFilterModes (SInt16)) */
UniversalProcPtr NewNavObjectFilterUPP(void *p)
{
    return NewRoutineDescriptor(p, PI_RESULT(1) | PI_PARAM(1, 3) | PI_PARAM(2, 3) | PI_PARAM(3, 3) | PI_PARAM(4, 2),
                                kPowerPCISA);
}

/* OSStatus (const Rect *, SInt16 value, Boolean visible, SInt16 max, SInt16 min, SInt16 procID,
 * SInt32 refCon, ConstStr255Param title, Collection) */
UniversalProcPtr NewControlCNTLToCollectionUPP(void *p)
{
    return NewRoutineDescriptor(p, PI_RESULT(3) | PI_PARAM(1, 3) | PI_PARAM(2, 2) | PI_PARAM(3, 1) | PI_PARAM(4, 2) |
                                       PI_PARAM(5, 2) | PI_PARAM(6, 2) | PI_PARAM(7, 3) | PI_PARAM(8, 3) | PI_PARAM(9, 3),
                                kPowerPCISA);
}

/* Register-based callbacks: convention 2 (kRegisterBased); from bit 11, 5 bits per register
 * parameter: size code (2 bits) then register (3 bits: D0..D3 = 0..3, A0..A3 = 4..7). */
#define PI_REG_PARAM(n, reg, sz) ((((uint32_t)(sz)) | ((uint32_t)(reg) << 2)) << (11 + 5 * ((n) - 1)))
/* I/O completion: ParmBlkPtr in A0 */
UniversalProcPtr NewIOCompletionUPP(void *p) { return NewRoutineDescriptor(p, 2u | PI_REG_PARAM(1, 4, 3), kPowerPCISA); }
/* Time Manager task: TMTaskPtr in A1 */
UniversalProcPtr NewTimerUPP(void *p) { return NewRoutineDescriptor(p, 2u | PI_REG_PARAM(1, 5, 3), kPowerPCISA); }

void DisposeTimerUPP(UniversalProcPtr u) { DisposeRoutineDescriptor(u); }
void DisposeModalFilterUPP(UniversalProcPtr u) { DisposeRoutineDescriptor(u); }
void DisposeUserItemUPP(UniversalProcPtr u) { DisposeRoutineDescriptor(u); }
void DisposeNavObjectFilterUPP(UniversalProcPtr u) { DisposeRoutineDescriptor(u); }

/* ===================================================================================================
 * Resource Manager: the resource map's file reference number is at offset 20 (16-byte header copy,
 * next-map handle, refNum).
 * =================================================================================================== */
OSErr GetTopResourceFile(int16_t *refNum)
{
    Handle top = LMGetTopMapHndl();
    if (!top || !*top) {
        *refNum = -1;
        return resFNotFound;
    }
    *refNum = rd16((const uint8_t *)*top + 20);
    return noErr;
}

/* ===================================================================================================
 * Not implemented in this proof of concept: each answers "not available" so a program that calls
 * one without checking gets an error instead of a null transition vector. None reads its arguments,
 * so the ones with more than eight (Unicode conversion) need no stack-argument bridging.
 * =================================================================================================== */
void EnableMenuCommand(MenuRef menu, uint32_t command) { (void)menu, (void)command; }   /* no command IDs */
void DisableMenuCommand(MenuRef menu, uint32_t command) { (void)menu, (void)command; }

OSStatus CreateCustomList(void) { return unimpErr; }
OSStatus RegisterControlDefinition(void) { return unimpErr; }
OSStatus ConvertFromTextToUnicode(void) { return unimpErr; }
OSStatus ConvertFromUnicodeToText(void) { return unimpErr; }

/* Navigation Services: absent, so programs keep the Standard File dialogs. */
Boolean NavServicesCanRun(void) { return 0; }
uint32_t NavLibraryVersion(void) { return 0; }
OSStatus NavLoad(void) { return unimpErr; }
OSStatus NavChooseFile(void) { return unimpErr; }
OSStatus NavChooseFolder(void) { return unimpErr; }
OSStatus NavChooseObject(void) { return unimpErr; }
OSStatus NavPutFile(void) { return unimpErr; }
OSStatus NavCompleteSave(void) { return unimpErr; }
OSStatus NavDisposeReply(void) { return unimpErr; }
OSStatus NavGetDefaultDialogOptions(void) { return unimpErr; }

/* Internet Config: ICStart reports no instance. */
OSStatus ICStart(uint32_t *inst, uint32_t creator)
{
    (void)creator;
    if (inst)
        *inst = 0;
    return unimpErr;
}
OSStatus ICStop(uint32_t inst) { (void)inst; return noErr; }
OSStatus ICGetPref(void) { return unimpErr; }
OSStatus ICSetPref(void) { return unimpErr; }
OSStatus ICLaunchURL(void) { return unimpErr; }
OSStatus ICMapFilename(void) { return unimpErr; }
OSStatus ICCountMapEntries(void) { return unimpErr; }
OSStatus ICGetIndMapEntry(void) { return unimpErr; }
OSStatus ICAddMapEntry(void) { return unimpErr; }
OSStatus ICSetMapEntry(void) { return unimpErr; }
OSStatus ICDeleteMapEntry(void) { return unimpErr; }

/* Carbon Printing Manager: printing is not available. */
OSStatus PMBegin(void) { return unimpErr; }
OSStatus PMEnd(void) { return unimpErr; }
OSStatus PMNewPageFormat(void **out) { if (out) *out = 0; return unimpErr; }
OSStatus PMNewPrintSettings(void **out) { if (out) *out = 0; return unimpErr; }
OSStatus PMDefaultPageFormat(void) { return unimpErr; }
OSStatus PMDefaultPrintSettings(void) { return unimpErr; }
OSStatus PMValidatePageFormat(void) { return unimpErr; }
OSStatus PMValidatePrintSettings(void) { return unimpErr; }
OSStatus PMDisposePageFormat(void) { return unimpErr; }
OSStatus PMDisposePrintSettings(void) { return unimpErr; }
OSStatus PMPrintDialog(void) { return unimpErr; }
OSStatus PMBeginDocument(void) { return unimpErr; }
OSStatus PMEndDocument(void) { return unimpErr; }
OSStatus PMBeginPage(void) { return unimpErr; }
OSStatus PMEndPage(void) { return unimpErr; }
OSStatus PMGetAdjustedPageRect(void) { return unimpErr; }

/* ===================================================================================================
 * Added for the StuffIt Engine's Carbon fragments (third iteration, 2026-12-18)
 * =================================================================================================== */

/* Mac OS 8 Control Manager calls, on the classic control record (contrlHilite at 17; 255 = inactive).
 * There is no embedding hierarchy, so there is no root control and no keyboard focus to move. */
OSErr ActivateControl(ControlRef c) { HiliteControl(c, 0); return noErr; }
OSErr DeactivateControl(ControlRef c) { HiliteControl(c, 255); return noErr; }
Boolean IsControlActive(ControlRef c) { return ((const uint8_t *)*c)[17] != 255; }
OSErr GetRootControl(WindowRef w, ControlRef *out) { (void)w; if (out) *out = 0; return unimpErr; }
OSErr IdleControls(WindowRef w) { (void)w; return noErr; }
int16_t HandleControlKey(ControlRef c, int16_t key, int16_t ch, uint16_t mods)
{
    (void)c, (void)key, (void)ch, (void)mods;
    return 0;                                     /* kControlNoPart */
}
OSErr SetKeyboardFocus(WindowRef w, ControlRef c, int16_t part) { (void)w, (void)c, (void)part; return noErr; }
OSErr GetControlDataSize(ControlRef c, int16_t part, uint32_t tag, int32_t *size)
{
    (void)c, (void)part, (void)tag;
    if (size)
        *size = 0;
    return unimpErr;
}

/* Appearance theme colours: this proof of concept draws every theme brush white. */
OSStatus SetThemeBackground(int16_t brush, int16_t depth, Boolean isColor)
{
    static const RGBColor white = {0xFFFF, 0xFFFF, 0xFFFF};
    (void)brush, (void)depth, (void)isColor;
    RGBBackColor(&white);
    return noErr;
}
OSStatus GetThemeBrushAsColor(int16_t brush, int16_t depth, Boolean isColor, RGBColor *out)
{
    (void)brush, (void)depth, (void)isColor;
    out->red = out->green = out->blue = 0xFFFF;
    return noErr;
}

/* Window and dialog odds and ends. WindowRecord: updateRgn at 122. QDGlobals: randSeed at 76. */
Boolean IsWindowUpdatePending(WindowRef w) { return !EmptyRgn((RgnHandle)(uintptr_t)rd32(w + 122)); }
void SetPortDialogPort(DialogRef d) { SetPort(GetDialogPort(d)); }
void SetQDGlobalsRandomSeed(int32_t seed)
{
    QD_BYTES[76] = (uint8_t)((uint32_t)seed >> 24), QD_BYTES[77] = (uint8_t)((uint32_t)seed >> 16);
    QD_BYTES[78] = (uint8_t)((uint32_t)seed >> 8), QD_BYTES[79] = (uint8_t)seed;
}
Boolean CheckEventQueueForUserCancel(void) { return 0; }

/* Text Utilities: the Carbon names of IUDatePString / IUTimePString. */
void DateString(int32_t dateTime, int32_t longFlag, uint8_t *result, Handle intl) { IUDatePString(dateTime, longFlag, result, intl); }
void TimeString(int32_t dateTime, Boolean wantSeconds, uint8_t *result, Handle intl) { IUTimePString(dateTime, wantSeconds, result, intl); }

/* Boolean (DialogRef, EventRecord *, DialogItemIndex *), as NewModalFilterUPP */
Boolean InvokeModalFilterUPP(DialogRef d, void *event, int16_t *item, UniversalProcPtr upp)
{
    return (Boolean)CallUniversalProc(upp, PI_RESULT(1) | PI_PARAM(1, 3) | PI_PARAM(2, 3) | PI_PARAM(3, 3), d, event,
                                      item);
}

/* void (NavEventCallbackMessage, NavCBRecPtr, void *) */
UniversalProcPtr NewNavEventUPP(void *p)
{
    return NewRoutineDescriptor(p, PI_PARAM(1, 3) | PI_PARAM(2, 3) | PI_PARAM(3, 3), kPowerPCISA);
}
void DisposeNavEventUPP(UniversalProcPtr u) { DisposeRoutineDescriptor(u); }
void DisposeThreadEntryUPP(void *p) { (void)p; }          /* NewThreadEntryUPP allocates nothing */

/* Core Foundation: the Engine uses CFBundle only to reach Mac OS X frameworks. Here no bundle is ever
 * found; a constant string is its C string. */
void *CFAllocatorGetDefault(void) { return 0; }
const void *__CFStringMakeConstantString(const char *s) { return s; }
void *CFURLCreateWithFileSystemPath(void) { return 0; }
void *CFBundleCreate(void) { return 0; }
void *CFBundleGetFunctionPointerForName(void) { return 0; }
void CFRelease(const void *cf) { (void)cf; }

/* HFS Plus FSRef calls (roadmap GM-2, release 2.0 "Williams"), the Carbon Scrap Manager and more Internet
 * Config: not available. */
OSErr FSpMakeFSRef(void) { return unimpErr; }
OSErr FSGetCatalogInfo(void) { return unimpErr; }
OSErr FSSetCatalogInfo(void) { return unimpErr; }
OSStatus GetCurrentScrap(void **scrap) { if (scrap) *scrap = 0; return unimpErr; }
OSStatus GetScrapFlavorFlags(void) { return unimpErr; }
OSStatus GetScrapFlavorData(void) { return unimpErr; }
OSStatus ICBegin(void) { return unimpErr; }
OSStatus ICEnd(void) { return unimpErr; }
OSStatus ICFindPrefHandle(void) { return unimpErr; }
OSStatus ICMapEntriesTypeCreator(void) { return unimpErr; }

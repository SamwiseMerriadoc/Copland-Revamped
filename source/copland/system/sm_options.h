/* sm_options.h — a card maker's own options ("Options..." on the Monitor page), part of sounds_monitors.c.
 *
 * The maker's file holds, beside its 'card' resource and under the same number, 'mntr' (68K code), 'DITL' (its
 * dialog items) and any 'CNTL' those name. The code is one Pascal function:
 *
 *   function(message, item, numItems: integer; value: longint; dialog; var event; screen: integer; screens;
 *            var screensChanged: boolean): longint
 *
 * Messages: 12 code loaded (no dialog yet), 1 set up, 10/11 with or without the advanced controls, 4 a click in
 * one of its items (item - numItems counts from 1), 5 idle, 6 update, 9 a key, 2 OK, 3 Cancel. A result of 1 to
 * 255 is a failure; anything else is kept and handed back with the next message. Taken from D11E4's Monitors
 * control panel (MonitorsCP.ppc, DoExtension and its callers) and the message names in the D11E4 header
 * Devices.h. `screens` is that panel's own table (44 bytes for each monitor, the GDevice at 8); only those
 * fields are known and filled here.
 */
#ifndef SM_OPTIONS_H
#define SM_OPTIONS_H

/* CallUniversalProc (panel_kit.h) gets 11 arguments here: 3 of them go on the stack. */
enum { kCardProcInfo = 0x00FBFAB0, kOwnItems = 3, kScreenRecord = 44 };

extern void ShowWindow(WindowRef w);
extern Boolean IsDialogEvent(const EventRecord *ev);
extern Boolean DialogSelect(const EventRecord *ev, DialogRef *d, int16_t *item);

static struct {
    UniversalProcPtr code;
    DialogRef dialog;
    int32_t value;
    int16_t screen;
    Boolean changed;
    EventRecord ev;
    uint8_t screens[4 * kScreenRecord];
} g_maker;

/* 0, or the maker's failure number. */
static int ask_maker(int message, int item)
{
    if (g_maker.dialog)
        SetPort(g_maker.dialog);
    int32_t value = CallUniversalProc(g_maker.code, kCardProcInfo, message, item, kOwnItems, g_maker.value,
                                      g_maker.dialog, &g_maker.ev, g_maker.screen, g_maker.screens, &g_maker.changed);
    if (sx_card_failed(value))
        return (int)value;
    g_maker.value = value;
    return 0;
}

/* Our own three items (OK, Cancel, the card's name) with the maker's below, moved down by `height`. */
static DialogRef maker_dialog(const uint8_t *theirs, int32_t theirs_size, int height)
{
    static uint8_t own[128], all[1024];
    Ditl d;
    SxDitl used;
    for (volatile uint32_t k = 0; k < sizeof d; k++)
        ((uint8_t *)&d)[k] = 0;
    d.at = 2;
    (void)add_item(&d, kButton, 10, 270, 30, 330, "OK", 2);
    (void)add_item(&d, kButton, 38, 270, 58, 330, "Cancel", 6);
    (void)add_label(&d, 12, 10, 250, (const char *)g_card + 1, g_card[0] > 40 ? 40 : g_card[0]);
    for (volatile uint32_t k = 0; k < d.at; k++)
        own[k] = d.buf[k];
    wr16(own, d.count - 1);
    int32_t n = sx_ditl_append(own, (int32_t)d.at, theirs, theirs_size, height, all, (int32_t)sizeof all, &used);
    if (n < 0)
        return 0;
    /* a control from a 'CNTL' resource takes its place from that resource: move it down too */
    for (int32_t at = 2; at >= 0 && at < theirs_size; at = sx_ditl_next(theirs, theirs_size, at)) {
        if ((theirs[at + 12] & 0x7F) == 7 /* resCtrl */ && theirs[at + 13] == 2) {
            Handle c = Get1Resource(FOURCC('C', 'N', 'T', 'L'), (int16_t)sx_rd16(theirs + at + 14));
            if (c && GetHandleSize(c) >= 8) {
                uint8_t *r = (uint8_t *)*c;
                int top = sx_rd16(r) + height, bottom = sx_rd16(r + 4) + height;
                wr16(r, top), wr16(r + 4, bottom);
            }
        }
    }
    int width = used.right + 10 > 340 ? used.right + 10 : 340;
    int tall = used.bottom + 10 > height ? used.bottom + 10 : height;
    if (width > 620 || tall > 420)
        return 0;
    Handle items = NewHandle(n);
    if (!items)
        return 0;
    for (volatile int32_t k = 0; k < n; k++)
        (*items)[k] = (char)all[k];
    Rect bounds = {60, (int16_t)(320 - width / 2), (int16_t)(60 + tall), (int16_t)(320 - width / 2 + width)};
    return NewDialog(0, &bounds, kTitle, 0, 1 /* dBoxProc */, (WindowRef)(intptr_t)-1, 0, 0, items);
}

/* The dialog's events until OK or Cancel: 2 or 3, or minus the maker's failure number. */
static int maker_loop(void)
{
    for (;;) {
        EventRecord ev;
        DialogRef hit_dialog = 0;
        int16_t item = 0;
        int failed, end = 0;
        if (!WaitNextEvent(0xFFFF, &ev, 6, 0))
            ev.what = 0;
        if (ev.what == kHighLevelEvent) { /* a quit is only noted: the sheet stays until it is answered */
            (void)AEProcessAppleEvent(&ev);
            continue;
        }
        g_maker.ev = ev;
        if ((failed = ask_maker(5 /* nulMsg */, 0)) != 0)
            return -failed;
        if (ev.what == 3 || ev.what == 5) {
            uint8_t c = (uint8_t)ev.message;
            if (c == 13 || c == 3)
                end = 2;
            else if (c == 27 || ((ev.modifiers & 0x0100u) && c == '.'))
                end = 3;
            else if ((failed = ask_maker(9 /* keyEvtMsg */, 0)) != 0)
                return -failed;
        } else if (ev.what == 1) {
            WindowRef w = 0;
            (void)FindWindow(ev.where, &w);
            if (w != (WindowRef)g_maker.dialog) {
                SysBeep(1);
                continue;
            }
        } else if (ev.what == 6 && (WindowRef)(uintptr_t)ev.message != (WindowRef)g_maker.dialog) {
            handle(&ev); /* our window behind it */
            continue;
        }
        if (!end && ev.what && IsDialogEvent(&ev) && DialogSelect(&ev, &hit_dialog, &item) &&
            hit_dialog == g_maker.dialog) {
            if (item == 1)
                end = 2;
            else if (item == 2)
                end = 3;
            else if (item > kOwnItems && (failed = ask_maker(4 /* hitMsg */, item)) != 0)
                return -failed;
        }
        if (ev.what == 6 && (failed = ask_maker(6 /* updateMsg */, 0)) != 0)
            return -failed;
        if (end)
            return end;
    }
}

/* Open the maker's file, run its dialog, close the file. What went wrong is left in g_card_error. */
static void run_options(void)
{
    FSSpec spec;
    int16_t old = CurResFile(), ref;
    int failed = 0;
    g_card_error = 0;
    g_card_error_number = 0;
    if (!g_card_options || FSMakeFSSpec(g_card_vref, g_card_dir, g_card_file_name, &spec) != noErr)
        return;
    ref = FSpOpenResFile(&spec, fsRdPerm);
    if (ref == -1) {
        g_card_error = "Options: file unreadable.";
        return;
    }
    Handle code = Get1Resource(FOURCC('m', 'n', 't', 'r'), g_card_base);
    Handle list = Get1Resource(FOURCC('D', 'I', 'T', 'L'), g_card_base);
    for (volatile uint32_t k = 0; k < sizeof g_maker; k++)
        ((uint8_t *)&g_maker)[k] = 0;
    if (!code || !list) {
        g_card_error = "Options: file unreadable.";
    } else {
        HLock(code);
        HLock(list);
        g_maker.code = (UniversalProcPtr)(void *)*code; /* 68K code: Mixed Mode takes a bare address as 68K */
        g_maker.screen = (int16_t)((g_monitors > 1 ? g_sel : 0) + 1);
        for (int i = 0; i < (g_monitors > 4 ? 4 : g_monitors < 1 ? 1 : g_monitors); i++) {
            GDHandle gd = g_monitors > 1 ? mon_device(i) : g_gd;
            __builtin_memcpy(g_maker.screens + i * kScreenRecord + 8, &gd, sizeof gd);
        }
        failed = ask_maker(12 /* startupMsg */, 0);
        if (!failed) {
            g_maker.dialog = maker_dialog((const uint8_t *)*list, GetHandleSize(list), 68);
            if (!g_maker.dialog)
                g_card_error = "Options: too big to show.";
        }
        if (g_maker.dialog) {
            (void)SetDialogDefaultItem(g_maker.dialog, 1);
            failed = ask_maker(1 /* initMsg */, 0);
            if (!failed)
                failed = ask_maker(11 /* normalMsg */, 0);
            if (!failed) {
                ShowWindow((WindowRef)g_maker.dialog);
                int end = maker_loop();
                failed = end < 0 ? -end : ask_maker(end == 2 ? 2 /* okMsg */ : 3 /* cancelMsg */, 0);
            }
            DisposeDialog(g_maker.dialog);
            g_maker.dialog = 0;
        }
        if (failed) {
            g_card_error = "Options failed: error";
            g_card_error_number = failed;
        }
    }
    CloseResFile(ref);
    UseResFile(old);
    SetPort(g_window);
    face_back();
    if (g_maker.changed) { /* the options changed a screen: read the monitor, its modes and its card again */
        const char *error = g_card_error;
        int number = g_card_error_number;
        g_card_read = 0;
        g_displays_stale = 1;
        watch_displays();
        g_card_error = error;
        g_card_error_number = number;
    }
    redraw();
}

#endif

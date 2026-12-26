/* ---------------------------------------------------------------------------------------------------
 * sm_input.h: "Sound Input" on the "Sound" page of "Sounds & Monitors": the device, its source, the level
 * and "Hear the input". Sound Input Manager calls; what the device or its driver does not offer is greyed
 * and said. The device is open, and records into a small buffer for the level, only while the Sound page is
 * shown and the panel is in front, so that another program can record.
 *
 * Part of sounds_monitors.c (its types, globals and drawing).
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_SM_INPUT_H
#define COPLAND_SM_INPUT_H

typedef struct PACK68K {
    int32_t inRefNum;
    uint32_t count, milliseconds, bufferLength;
    uint8_t *bufferPtr;
    void *completionRoutine, *interruptRoutine;
    int32_t userLong;
    int16_t error;
    int32_t unused1;
} SPB;
_Static_assert(sizeof(SPB) == 38, "SPB");

extern OSErr GetCurrentProcess(uint32_t *serial);
extern OSErr GetFrontProcess(uint32_t *serial);
extern OSErr SameProcess(const uint32_t *a, const uint32_t *b, Boolean *same);
extern OSErr SPBGetIndexedDevice(int16_t index, uint8_t *name, Handle *icon);
extern OSErr SPBOpenDevice(const uint8_t *name, int16_t permission, int32_t *ref);
extern OSErr SPBCloseDevice(int32_t ref);
extern OSErr SPBRecord(SPB *block, Boolean async);
extern OSErr SPBStopRecording(int32_t ref);
extern OSErr SPBGetRecordingStatus(int32_t ref, int16_t *status, int16_t *meter, uint32_t *totalBytes,
                                   uint32_t *bytes, uint32_t *totalMs, uint32_t *ms);
extern OSErr SPBGetDeviceInfo(int32_t ref, uint32_t selector, void *data);
extern OSErr SPBSetDeviceInfo(int32_t ref, uint32_t selector, const void *data);

enum { kSourceMenu = 202, kInBuffer = 65536, kMeterLeft = 288, kMeterTop = 207, kMaxSources = 8 };
static const Rect kSourcePopup = {175, 232, 195, 418}, kThruBox = {227, 232, 245, 414};

static int g_in_probed, g_in_present, g_in_meters, g_in_hears, g_in_refused;
static int32_t g_in_ref; /* 0: closed */
static uint8_t g_in_name[256];
static int g_nsources, g_source, g_saved_source, g_thru_on, g_lit;
static ControlRef g_source_popup, g_thru;
static SPB g_spb;
static SxPeak g_peak;
static char *g_in_buffer;

static void input_record(void)
{
    g_spb.inRefNum = g_in_ref;
    g_spb.count = kInBuffer;
    g_spb.milliseconds = 0;
    g_spb.bufferLength = kInBuffer;
    g_spb.bufferPtr = (uint8_t *)g_in_buffer;
    g_spb.completionRoutine = 0;
    g_spb.interruptRoutine = 0;
    g_spb.error = 0;
    if (SPBRecord(&g_spb, 1) != noErr)
        g_in_meters = 0;
}

static void input_close(void)
{
    int16_t off = 0;
    if (!g_in_ref)
        return;
    (void)SPBStopRecording(g_in_ref);
    if (g_thru_on)
        (void)SPBSetDeviceInfo(g_in_ref, FOURCC('p', 'l', 't', 'h'), &off); /* not heard while out of sight */
    (void)SPBCloseDevice(g_in_ref);
    g_in_ref = 0;
    g_lit = 0;
    g_peak.lit = 0;
}

static int input_open(void)
{
    int16_t on = 1;
    if (g_in_ref)
        return 1;
    if (SPBOpenDevice((const uint8_t *)"", 1 /* siWritePermission */, &g_in_ref) != noErr) {
        g_in_ref = 0;
        return 0;
    }
    if (g_saved_source > 0 && g_saved_source <= g_nsources) {
        int16_t source = (int16_t)g_saved_source;
        (void)SPBSetDeviceInfo(g_in_ref, FOURCC('s', 'o', 'u', 'r'), &source);
    }
    if (g_thru_on)
        (void)SPBSetDeviceInfo(g_in_ref, FOURCC('p', 'l', 't', 'h'), &on);
    g_in_meters = SPBSetDeviceInfo(g_in_ref, FOURCC('l', 'm', 'e', 't'), &on) == noErr;
    if (g_in_meters && !g_in_buffer)
        g_in_buffer = NewPtr(kInBuffer);
    g_in_meters = g_in_meters && g_in_buffer;
    if (g_in_meters)
        input_record();
    return 1;
}

/* Before the controls are made: is there a device, and what does it offer. A device that another program holds
 * is asked again when the "Sound" page is shown (g_in_probed stays 0). */
static void input_probe(void)
{
    Handle icon = 0, names = 0;
    int16_t value = 0;
    g_in_name[0] = 0;
    g_in_present = SPBGetIndexedDevice(1, g_in_name, &icon) == noErr;
    if (icon)
        DisposeHandle(icon);
    if (!g_in_present) {
        g_in_probed = 1;
        return;
    }
    if (SPBOpenDevice((const uint8_t *)"", 1, &g_in_ref) != noErr) {
        g_in_ref = 0;
        g_in_refused = 1;
        return;
    }
    g_in_probed = 1;
    g_in_refused = 0;
    g_in_hears = SPBGetDeviceInfo(g_in_ref, FOURCC('p', 'l', 't', 'h'), &value) == noErr;
    g_in_meters = SPBSetDeviceInfo(g_in_ref, FOURCC('l', 'm', 'e', 't'), &value) == noErr;
    if (SPBGetDeviceInfo(g_in_ref, FOURCC('s', 'o', 'u', 'r'), &value) == noErr)
        g_source = value;
    if (SPBGetDeviceInfo(g_in_ref, FOURCC('s', 'n', 'a', 'm'), &names) == noErr && names) {
        HLock(names); /* the menu calls below allocate; the handle is disposed of afterwards */
        const uint8_t *list = (const uint8_t *)*names;
        int32_t size = GetHandleSize(names);
        MenuRef menu = NewMenu(kSourceMenu, (const uint8_t *)"\x06" "Source");
        for (int i = 1; i <= kMaxSources; i++) {
            int at = sx_list_item(list, size, i);
            if (at < 0)
                break;
            AppendMenu(menu, (const uint8_t *)"\x01" "x");
            SetMenuItemText(menu, (int16_t)i, list + at);
            g_nsources = i;
        }
        DisposeHandle(names);
        if (g_nsources)
            InsertMenu(menu, -1);
        else
            DisposeMenu(menu);
    }
    (void)SPBCloseDevice(g_in_ref);
    g_in_ref = 0;
}

static void make_input_controls(void)
{
    input_probe();
    if (!g_in_probed)
        return;
    if (g_nsources)
        g_source_popup = NewControl(g_window, &kSourcePopup, (const uint8_t *)"\x07" "Source:", 0, 0, kSourceMenu, 54,
                                    kPopupProc, 0);
    if (g_source_popup && g_source > 0 && g_source <= g_nsources)
        SetControlValue(g_source_popup,
                        (int16_t)(g_saved_source > 0 && g_saved_source <= g_nsources ? g_saved_source : g_source));
    g_thru = NewControl(g_window, &kThruBox, (const uint8_t *)"\x0E" "Hear the input", 0, 0, 0, 1, kCheckProc, 0);
    if (g_thru && !g_in_hears)
        HiliteControl(g_thru, 255);
}

static void draw_segments(int from, int to)
{
    for (int i = from; i < to; i++) {
        int left = kMeterLeft + 8 * i;
        grey(g_mono ? 0 : 0x88);
        frame(kMeterTop, left, kMeterTop + 11, left + 6);
        if (i < g_lit) {
            if (g_mono)
                grey(0);
            else if (i < 9)
                fore(0, 153, 0);
            else if (i < 12)
                fore(204, 153, 0);
            else
                fore(204, 0, 0);
        } else {
            grey(0xBB);
        }
        box(kMeterTop + 1, left + 1, kMeterTop + 10, left + 5);
    }
}

static void draw_meter(void)
{
    draw_segments(0, kSxMeterSegments);
}

static void draw_input(void)
{
    group(220, 165, 422, 257, "Sound Input");
    if (!g_in_present) {
        greyed(232, 186, "No sound input on this");
        greyed(232, 202, "computer.");
        return;
    }
    if (g_in_refused) {
        greyed(232, 186, "The input is in use by");
        greyed(232, 202, "another program.");
        return;
    }
    if (!g_nsources)
        greyed(232, 189, "Source: not offered.");
    if (g_in_meters) {
        face_ink();
        text(232, 217, "Level:", 0);
        draw_meter();
    } else {
        greyed(232, 217, "Level: not offered.");
    }
    small_font(1);
    face_ink();
    MoveTo(232, 254);
    DrawString(g_in_name);
    small_font(0);
}

/* 0: the input could not be opened, and the pop-up has to go back to what it showed. */
static int choose_source(int i)
{
    int16_t source = (int16_t)i;
    int was_open = g_in_ref != 0;
    if (i < 1 || i > g_nsources || !input_open())
        return 0;
    if (SPBSetDeviceInfo(g_in_ref, FOURCC('s', 'o', 'u', 'r'), &source) == noErr)
        g_source = g_saved_source = i;
    else
        SysBeep(1);
    SetControlValue(g_source_popup, (int16_t)g_source);
    if (!was_open)
        input_close();
    return 1;
}

static void toggle_thru(void)
{
    int16_t on = (int16_t)!g_thru_on;
    if (!input_open())
        return;
    if (SPBSetDeviceInfo(g_in_ref, FOURCC('p', 'l', 't', 'h'), &on) == noErr)
        g_thru_on = on;
    else
        SysBeep(1);
    SetControlValue(g_thru, (int16_t)g_thru_on);
}

/* 1 while this program is the one in front. (A program's own front window stays its front window when another
 * program comes forward, so the window alone does not say.) */
static int in_front(void)
{
    uint32_t mine[2], front[2];
    Boolean same = 0;
    if (GetCurrentProcess(mine) != noErr || GetFrontProcess(front) != noErr || SameProcess(mine, front, &same) != noErr)
        return 1;
    return same;
}

/* From the event loop. wanted: the Sound page is shown and the panel is in front. Returns 1 while the meter
 * runs (the loop then comes round more often). */
static int input_idle(int wanted)
{
    int16_t status = 0, level = 0;
    uint32_t total = 0, bytes = 0, total_ms = 0, ms = 0;
    int lit;
    if (!g_in_present || g_in_refused)
        return 0;
    if (!wanted) {
        input_close();
        return 0;
    }
    if (!g_in_ref && !input_open()) {
        g_in_refused = 1; /* tried again when the page is shown again */
        redraw();
        return 0;
    }
    if (!g_in_meters)
        return 0;
    if (SPBGetRecordingStatus(g_in_ref, &status, &level, &total, &bytes, &total_ms, &ms) != noErr)
        return 0;
    lit = sx_meter(level);
    if (status <= 0) { /* the buffer is full: again from the start */
        input_record();
        lit = -1; /* SoundInput answers level 0 for a recording that has ended: no reading */
    }
    lit = sx_peak(&g_peak, lit, TickCount());
    if (lit != g_lit) {
        int low = lit < g_lit ? lit : g_lit, high = lit < g_lit ? g_lit : lit;
        g_lit = lit;
        SetPort(g_window);
        draw_segments(low, high); /* only the bars that change, so that nothing blinks */
    }
    return 1;
}

#endif

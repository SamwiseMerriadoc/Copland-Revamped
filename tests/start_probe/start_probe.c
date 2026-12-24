/*
 * start_probe.c: a test program for the Start library (source/copland/system/start_library.c). It calls every
 * Start Manager and location call the way a program does (through InterfaceLib), writes each result to
 * "Start Probe Results" at the root of the startup disk, changes each setting and puts it back. It writes to
 * the parameter RAM and to NVRAM: run it in the emulator, on copies. The lines expected on each machine are
 * in RUNLIST.txt. The last line but one says whether all the bytes are as they were.
 * It does nothing if the results file already has something in it.
 */
#include <stdarg.h>
#include <stdint.h>

#include "start_manager.h"

typedef int16_t OSErr;
typedef struct {
    int16_t vRefNum;
    int32_t parID;
    uint8_t name[64];
} FSSpec;
typedef struct {
    uint16_t what;
    uint32_t message, when;
    int16_t v, h;
    uint16_t modifiers;
} EventRecord;
typedef struct {
    uint8_t byte[12];
} Location; /* MachineLocation: latitude, longitude, daylight byte and GMT offset */

extern OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *name, FSSpec *spec);
extern OSErr FSpCreate(const FSSpec *spec, uint32_t creator, uint32_t type, int16_t script);
extern OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr FSWrite(int16_t refNum, int32_t *count, const void *buffer);
extern OSErr GetEOF(int16_t refNum, int32_t *eof);
extern OSErr SetFPos(int16_t refNum, int16_t mode, int32_t offset);
extern OSErr FSClose(int16_t refNum);
extern OSErr FlushVol(const uint8_t *name, int16_t vRefNum);
extern void ExitToShell(void);
extern void InitGraf(void *globalPtr);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
extern uint32_t TickCount(void);
extern uint8_t WaitNextEvent(uint16_t mask, EventRecord *event, uint32_t sleep, void *region);
extern void ReadLocation(Location *location);
extern void WriteLocation(const Location *location);
extern int32_t NVRAMAccessSync(uint32_t offset, void *buffer, uint32_t count, uint32_t command);

static FSSpec gLog;

/* %s string, %d signed, %x a byte as two hex digits */
static void say(const char *format, ...)
{
    static const char hex[] = "0123456789abcdef";
    char line[320];
    int32_t n = 0;
    int16_t ref;
    va_list ap;
    va_start(ap, format);
    for (const char *p = format; *p && n < 300; p++) {
        if (*p != '%') {
            line[n++] = *p;
            continue;
        }
        p++;
        if (*p == 's') {
            const char *s = va_arg(ap, const char *);
            while (*s && n < 300)
                line[n++] = *s++;
        } else if (*p == 'd') {
            int32_t v = va_arg(ap, int32_t);
            uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
            char digits[12];
            int k = 0;
            if (v < 0)
                line[n++] = '-';
            do {
                digits[k++] = (char)('0' + u % 10u);
                u /= 10u;
            } while (u);
            while (k)
                line[n++] = digits[--k];
        } else {
            uint32_t u = va_arg(ap, uint32_t);
            line[n++] = hex[(u >> 4) & 15u];
            line[n++] = hex[u & 15u];
        }
    }
    va_end(ap);
    line[n++] = '\r';
    if (FSpOpenDF(&gLog, 3, &ref) != 0)
        return;
    (void)SetFPos(ref, 2, 0);
    (void)FSWrite(ref, &n, line);
    (void)FSClose(ref);
    (void)FlushVol(0, gLog.vRefNum);
}

static void say_bytes(const char *label, const uint8_t *bytes, int count)
{
    char text[64];
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < count && i < 31; i++) {
        text[2 * i] = hex[bytes[i] >> 4];
        text[2 * i + 1] = hex[bytes[i] & 15];
    }
    text[2 * (count < 31 ? count : 31)] = 0;
    say("SP %s=%s status=%d", label, text, (int32_t)StartStatus());
}

/* The parameter RAM as the NVRAM family gives it (read only). */
/* Reads the four places into all[23] as well. */
static void raw(const char *when, uint8_t *all)
{
    static const struct {
        uint8_t offset, count;
        const char *name;
    } part[] = {{0x01, 1, "01"}, {0x0C, 4, "0c"}, {0x76, 6, "76..7b"}, {0xE4, 12, "e4..ef"}};
    for (int i = 0; i < 4; i++) {
        uint8_t bytes[12] = {0};
        char text[32];
        static const char hex[] = "0123456789abcdef";
        int32_t err;
        say("SP > NVRAMAccessSync(pram %s)", part[i].name);
        err = NVRAMAccessSync(part[i].offset, bytes, part[i].count, 2);
        for (int k = 0; k < part[i].count; k++)
            *all++ = bytes[k];
        for (int k = 0; k < part[i].count; k++) {
            text[2 * k] = hex[bytes[k] >> 4];
            text[2 * k + 1] = hex[bytes[k] & 15];
        }
        text[2 * part[i].count] = 0;
        say("SP %s pram %s=%s err=%d", when, part[i].name, text, err);
    }
}

static void startup(const char *label)
{
    StartDevice device;
    say("SP > GetDefaultStartup");
    GetDefaultStartup(&device);
    say_bytes(label, device.byte, 4);
}

static void os_default(const char *label)
{
    StartOS os;
    say("SP > GetOSDefault");
    GetOSDefault(&os);
    say_bytes(label, &os.reserved, 2);
}

static void timeout(const char *label)
{
    int16_t count = -1;
    say("SP > GetTimeout");
    GetTimeout(&count);
    say("SP %s=%d status=%d", label, (int32_t)count, (int32_t)StartStatus());
}

static void location(const char *label, Location *out)
{
    say("SP > ReadLocation");
    ReadLocation(out);
    say_bytes(label, out->byte, 12);
}

static void set_location(const Location *place)
{
    say("SP > WriteLocation");
    WriteLocation(place);
}

static void set_timeout(int16_t count)
{
    say("SP > SetTimeout(%d)", (int32_t)count);
    SetTimeout(count);
    say("SP SetTimeout status=%d", (int32_t)StartStatus());
}

static void set_startup(const StartDevice *device)
{
    say("SP > SetDefaultStartup");
    SetDefaultStartup(device);
    say("SP SetDefaultStartup status=%d", (int32_t)StartStatus());
}

static void set_os(const StartOS *os)
{
    say("SP > SetOSDefault");
    SetOSDefault(os);
    say("SP SetOSDefault status=%d", (int32_t)StartStatus());
}

/* Part 1: everything that goes through the parameter RAM. */
static void parameter_ram(void)
{
    static const Location test = {{0x1C, 0x71, 0xC7, 0x1C, 0xCB, 0x60, 0xB6, 0x0B, 0x00, 0xFF, 0xB9, 0xB0}};
    StartDevice device, scsi = {{0x00, 0x00, 0xFF, 0xDF}};
    StartOS os, other = {0, 2};
    Location place, read;
    int16_t count = 0;
    uint8_t before[23], after[23];
    int same = 1;

    raw("before", before);
    startup("GetDefaultStartup");
    os_default("GetOSDefault");
    timeout("GetTimeout");
    location("ReadLocation", &place);

    say("SP > GetTimeout");
    GetTimeout(&count);
    set_timeout(count == 5 ? 6 : 5);
    timeout("GetTimeout");
    set_timeout(count);
    timeout("GetTimeout");

    say("SP > GetDefaultStartup");
    GetDefaultStartup(&device);
    if (device.byte[2] == 0xFF && device.byte[3] == 0xDF)
        scsi.byte[3] = 0xDE;
    set_startup(&scsi);
    startup("GetDefaultStartup");
    set_startup(&device);
    startup("GetDefaultStartup");

    say("SP > GetOSDefault");
    GetOSDefault(&os);
    if (os.osType == 2)
        other.osType = 1;
    set_os(&other);
    os_default("GetOSDefault");
    set_os(&os);
    os_default("GetOSDefault");

    set_location(&test);
    location("ReadLocation", &read);
    set_location(&place);
    location("ReadLocation", &read);
    raw("after", after);
    for (int i = 0; i < 23; i++)
        if (before[i] != after[i])
            same = 0;
    say("SP restored=%s", same ? "yes" : "NO");
}

static void pump(uint32_t ticks)
{
    EventRecord event;
    uint32_t end = TickCount() + ticks;
    while (TickCount() < end)
        (void)WaitNextEvent(0xFFFF, &event, 6, 0);
}

void StartProbeMain(void)
{
    static uint32_t qd[64];
    static const uint8_t name[] = "\x13" "Start Probe Results";
    int32_t eof = 0;
    int16_t ref;
    OSErr err = FSMakeFSSpec(0, 2, name, &gLog);

    if (err == -43)
        err = FSpCreate(&gLog, 0x74747874 /* ttxt */, 0x54455854 /* TEXT */, 0);
    if (err != 0 || FSpOpenDF(&gLog, 3, &ref) != 0)
        ExitToShell();
    if (GetEOF(ref, &eof) != 0)
        eof = 0;
    (void)FSClose(ref);
    if (eof)
        ExitToShell();
    say("SP BEGIN");
    InitGraf(&qd[63]);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    pump(300);
    parameter_ram();
    say("SP END");
    ExitToShell();
}

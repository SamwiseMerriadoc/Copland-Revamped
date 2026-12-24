/*
 * disk_probe.c: with two disks, does choosing another start-up disk start from it? A test program for the
 * emulator only: it changes the default startup device and leaves it changed. It writes to "Disk Probe
 * Results" at the root of the disk it was started from: the record it finds, and every mounted volume with its
 * drive and driver reference numbers. If the record is 00000000 it sets it to 0000 followed by the driver
 * reference number of the first other volume on a drive. tests/start_probe/RUNLIST.txt says how it is run.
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

extern OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *name, FSSpec *spec);
extern OSErr FSpCreate(const FSSpec *spec, uint32_t creator, uint32_t type, int16_t script);
extern OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr FSWrite(int16_t refNum, int32_t *count, const void *buffer);
extern OSErr SetFPos(int16_t refNum, int16_t mode, int32_t offset);
extern OSErr FSClose(int16_t refNum);
extern OSErr FlushVol(const uint8_t *name, int16_t vRefNum);
extern OSErr PBHGetVInfoSync(void *block);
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

static FSSpec gLog;

/* %s string, %d signed, %x a byte as two hex digits */
static void say(const char *format, ...)
{
    static const char hex[] = "0123456789abcdef";
    char line[200];
    int32_t n = 0;
    int16_t ref;
    va_list ap;
    va_start(ap, format);
    for (const char *p = format; *p && n < 180; p++) {
        if (*p != '%') {
            line[n++] = *p;
            continue;
        }
        p++;
        if (*p == 's') {
            const char *s = va_arg(ap, const char *);
            while (*s && n < 180)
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

static void say_record(const char *label)
{
    StartDevice d;
    GetDefaultStartup(&d);
    say("DP %s=%x%x%x%x status=%d", label, d.byte[0], d.byte[1], d.byte[2], d.byte[3], (int32_t)StartStatus());
}

/* HVolumeParam of Files.h (two-byte alignment), as bytes. index 0: the default volume. */
static union {
    uint8_t byte[122];
    uint32_t align;
} gBlock;
static uint8_t gName[64];

static int16_t field16(int at)
{
    return (int16_t)(gBlock.byte[at] << 8 | gBlock.byte[at + 1]);
}

static OSErr volume(int16_t index)
{
    for (int i = 0; i < 122; i++)
        gBlock.byte[i] = 0;
    gName[0] = 0;
    for (int i = 0; i < 4; i++) /* ioNamePtr, at 18 */
        gBlock.byte[18 + i] = (uint8_t)((uint32_t)gName >> (24 - 8 * i));
    gBlock.byte[28] = (uint8_t)(index >> 8);
    gBlock.byte[29] = (uint8_t)index;
    return PBHGetVInfoSync(gBlock.byte);
}

static void run(void)
{
    StartDevice device, target = {{0, 0, 0, 0}};
    int16_t own;
    OSErr err;
    int found = 0;

    say_record("record");
    if (StartStatus() != 0)
        return;
    GetDefaultStartup(&device);
    err = volume(0);
    own = field16(22);
    say("DP default volume err=%d vref=%d", (int32_t)err, (int32_t)own);
    for (int16_t index = 1; index <= 6; index++) {
        int16_t vref, drive, driver;
        char name[32];
        int n;
        err = volume(index);
        if (err != 0)
            break;
        vref = field16(22);
        drive = field16(66);
        driver = field16(68);
        n = gName[0] < 31 ? gName[0] : 31;
        for (int i = 0; i < n; i++)
            name[i] = (char)gName[1 + i];
        name[n] = 0;
        say("DP volume %d vref=%d drive=%d driver=%d fsid=%d name=%s%s", (int32_t)index, (int32_t)vref,
            (int32_t)drive, (int32_t)driver, (int32_t)field16(70), name, vref == own ? " (default)" : "");
        if (!found && vref != own && drive > 0 && driver < 0) {
            found = 1;
            target.byte[2] = (uint8_t)((uint16_t)driver >> 8);
            target.byte[3] = (uint8_t)driver;
        }
    }
    if (device.byte[0] | device.byte[1] | device.byte[2] | device.byte[3]) {
        say("DP the record is set already: left as it is");
    } else if (!found) {
        say("DP no other volume on a drive: nothing written");
    } else {
        SetDefaultStartup(&target);
        say("DP SetDefaultStartup status=%d", (int32_t)StartStatus());
        say_record("now");
    }
}

static void pump(uint32_t ticks)
{
    EventRecord event;
    uint32_t end = TickCount() + ticks;
    while (TickCount() < end)
        (void)WaitNextEvent(0xFFFF, &event, 6, 0);
}

void DiskProbeMain(void)
{
    static uint32_t qd[64];
    static const uint8_t name[] = "\x12" "Disk Probe Results";
    OSErr err = FSMakeFSSpec(0, 2, name, &gLog);

    if (err == -43)
        err = FSpCreate(&gLog, 0x74747874 /* ttxt */, 0x54455854 /* TEXT */, 0);
    if (err != 0)
        ExitToShell();
    say("DP BEGIN");
    InitGraf(&qd[63]);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    pump(600); /* let the other disk mount */
    run();
    say("DP END");
    ExitToShell();
}

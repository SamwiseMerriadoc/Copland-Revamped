/*
 * disk_probe.c: with two disks, does choosing another start-up disk start from it? A test program for the
 * emulator only: it changes the machine's choice and leaves it changed. At each start it appends to "Disk Probe
 * Results" at the root of the disk it was started from: whether a choice can be made here, the attached disks
 * (with the one the system says it was started from), the record, and then chooses the other disk. Run on the
 * second disk it chooses the first one back. tests/start_probe/RUNLIST.txt says how it is run.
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

static void run(void)
{
    static StartDisk disks[8];
    StartDevice target = {{0, 0, 0xFF, 0xDF}};
    int count, other = -1;

    say("DP can choose status=%d", (int32_t)StartCanChoose());
    count = StartListDisks(disks, 8);
    say("DP disks=%d", (int32_t)count);
    for (int i = 0; i < count; i++) {
        say("DP disk bus=%d id=%d unit=%d booted=%d path=%s", (int32_t)disks[i].bus, (int32_t)disks[i].target,
            (int32_t)disks[i].unit, (int32_t)disks[i].booted, disks[i].path);
        if (other < 0 && !disks[i].booted && disks[i].path[0])
            other = i;
    }
    say_record("record");
    if (other < 0) {
        say("DP no other disk to choose: nothing written");
        return;
    }
    target.byte[3] = (uint8_t)(0xDF - disks[other].target);
    say("DP choosing id=%d", (int32_t)disks[other].target);
    SetDefaultStartup(&target);
    say("DP SetDefaultStartup status=%d", (int32_t)StartStatus());
    say_record("now");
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

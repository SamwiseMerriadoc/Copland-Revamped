/*
 * USBPrinterTest: a test program for USBPrinterLib, not part of the system, and the pattern for a program that
 * prints. Run from Startup Items it waits for a printer, sends it one job, waits for it to leave (or for the
 * next minute to pass) and starts again. A job is JOB_BYTES bytes, each known from its place, so what arrives
 * can be compared. Every step is a line in ":USBPrinter Results" on the startup volume.
 *
 * The printer's calls wait, so they run in a task of their own. The program itself stays with
 * WaitNextEvent, where the File Manager may be called: it writes the lines the task leaves in a ring.
 */
#include <stddef.h>
#include <stdint.h>

#include "usb_d11e4.h"
#include "usb_printer.h"

typedef int16_t OSErr;
typedef struct __attribute__((packed, aligned(2))) { int16_t vRefNum; int32_t parID; uint8_t name[64]; } FSSpec;
typedef struct { uint8_t raw[16]; } EventRecord;

extern OSErr FSMakeFSSpec(int16_t, int32_t, const uint8_t *, FSSpec *);
extern OSErr FSpCreate(const FSSpec *, uint32_t, uint32_t, int16_t);
extern OSErr FSpOpenDF(const FSSpec *, int8_t, int16_t *);
extern OSErr FSWrite(int16_t, int32_t *, const void *);
extern OSErr SetFPos(int16_t, int16_t, int32_t);
extern OSErr FSClose(int16_t);
extern OSErr FlushVol(const uint8_t *, int16_t);
extern void InitGraf(void *);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *);
extern void InitCursor(void);
extern void ExitToShell(void);
extern uint8_t WaitNextEvent(uint16_t mask, EventRecord *event, uint32_t sleep, void *mouse);

#define JOBS       40u
#define GONE_MAX   200u     /* opens answered GONE that do not use up a job, over the whole run */
#define JOB_BYTES  1000003u
#define PIECE      16384u
#define RING       8192u
#define TASK_STACK 0x4000u

void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *p = d;
    const unsigned char *q = s;
    while (n--)
        *p++ = *q++;
    return d;
}

static char ring[RING];                     /* written by the task, read by the program */
static volatile uint32_t ring_in, ring_out, finished;

static void put(char c)
{
    if (ring_in - ring_out < RING) {
        ring[ring_in % RING] = c;
        ring_in = ring_in + 1u;             /* after the character */
    }
}

static void text(const char *s)
{
    while (*s != '\0')
        put(*s++);
}

static void number(const char *before, int32_t v)
{
    char t[12];
    uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    int k = 0;

    text(before);
    if (v < 0)
        put('-');
    do {
        t[k++] = (char)('0' + u % 10u);
        u /= 10u;
    } while (u != 0u);
    while (k > 0)
        put(t[--k]);
}

static USBPrinter printer;
static uint8_t piece[PIECE];

static int32_t print_job(uint32_t job, USBDeviceID id)   /* what the open answered */
{
    char name[128];
    uint32_t sent = 0u, status = 0u, last = 0xFFFFFFFFu, waits = 0u, n, i, done;
    int32_t result = USBPrinterOpen(id, &printer);

    number("JOB ", (int32_t)job);
    number(" open=", result);
    if (result != (int32_t)USB_OK) {
        put('\r');
        return result;
    }
    number(" id=", USBPrinterGetDeviceID(&printer, name, sizeof name));
    text(" \"");
    text(name);
    number("\" status=", USBPrinterGetStatus(&printer, &status));
    number("/", (int32_t)status);
    put('\r');
    while (sent < JOB_BYTES) {
        n = JOB_BYTES - sent < PIECE ? JOB_BYTES - sent : PIECE;
        for (i = 0u; i < n; i++)
            piece[i] = (uint8_t)((sent + i) * 7u + ((sent + i) >> 8) + job * 13u);
        result = USBPrinterWrite(&printer, piece, n, 2000u, &done);
        sent += done;
        if (result == (int32_t)USB_ERR_TIMEOUT) {
            result = USBPrinterGetStatus(&printer, &status);
            if (status != last) {           /* a real program would show this to its user */
                number("  waiting at ", (int32_t)sent);
                number(" status=", result);
                number("/", (int32_t)status);
                put('\r');
                last = status;
            }
            if (result == (int32_t)USB_OK && ++waits < 300u)
                continue;
            if (result == (int32_t)USB_OK)
                result = (int32_t)USB_ERR_TIMEOUT;
        }
        if (result != (int32_t)USB_OK)
            break;
    }
    number("  end result=", result);
    number(" sent=", (int32_t)sent);
    number(" reset=", USBPrinterReset(&printer));
    number(" close=", USBPrinterClose(&printer));
    put('\r');
    return (int32_t)USB_OK;
}

static void test_task(void *unused)
{
    USBDeviceID id = 0u, now;
    uint32_t job, count = 0u, i, gone = 0u;
    int32_t result = USBPrinterFind(&id, 1u, &count);

    (void)unused;
    number("BEGIN find=", result);
    number(" count=", (int32_t)count);
    put('\r');
    for (job = 1u; job <= JOBS && result >= 0; job++) {
        while (count == 0u) {
            (void)DelayFor(200);
            (void)USBPrinterFind(&id, 1u, &count);
        }
        if (print_job(job, id) == (int32_t)USB_ERR_GONE && gone < GONE_MAX) {
            gone++;
            job--;                          /* the printer left before the open: the same job again */
        }
        for (i = 0u; i < 1200u && count != 0u; i++) {  /* until this printer has left */
            (void)DelayFor(200);
            now = 0u;
            (void)USBPrinterFind(&now, 1u, &count);
            if (now != id) {
                id = now;                   /* a printer plugged in again has a new id */
                break;
            }
        }
    }
    text("END\r");
    finished = 1u;
}

/* Writable and not static, so that the loader makes a transition vector of it. */
void (*usb_printer_test_task)(void *) = test_task;

static FSSpec log_file;

static void write_lines(void)
{
    static char line[RING];
    uint32_t in = ring_in, n = 0u;
    int32_t length;
    int16_t ref;

    while (ring_out + n != in) {
        line[n] = ring[(ring_out + n) % RING];
        n++;
    }
    if (n == 0u || FSpOpenDF(&log_file, 3, &ref) != 0)
        return;
    length = (int32_t)n;
    (void)SetFPos(ref, 2, 0);
    (void)FSWrite(ref, &length, line);
    (void)FSClose(ref);
    (void)FlushVol(0, log_file.vRefNum);
    ring_out = ring_out + n;
}

void USBPrinterTest_Main(void)
{
    static uint32_t quickdraw[64];
    static const uint8_t name[] = "\022USBPrinter Results";  /* 022: the 18 characters */
    EventRecord event;
    uint32_t task;
    OSErr err;

    InitGraf(&quickdraw[63]);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    err = FSMakeFSSpec(0, 2, name, &log_file);
    if (err != -43 ||                       /* there already: a second start does nothing */
        FSpCreate(&log_file, 0x74747874u /* ttxt */, 0x54455854u /* TEXT */, 0) != 0)
        ExitToShell();
    if (CreateTask(OSTYPE('U', 'P', 'r', 't'), CurrentKernelProcessID(),
                   (const void *)(uintptr_t)usb_printer_test_task, NULL, NULL, TASK_STACK, NULL, 0u, &task) != 0) {
        text("no task\r");
        finished = 1u;
    }
    while (finished == 0u || ring_out != ring_in) {
        (void)WaitNextEvent(0xFFFFu, &event, 15u, 0);
        write_lines();
    }
    ExitToShell();
}

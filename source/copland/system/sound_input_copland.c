/*
 * sound_input_copland.c - Copland's side of the sound input library "SoundInput": the Sound Input Manager's
 * calls under their published names, and what sound_input_core.c needs from the system. Freestanding C99.
 *
 * HOW PROGRAMS REACH IT (goldenpatch operation sound_input_install)
 * D11E4's calls are exported by SoundBundle (PowerPC programs arrive there through InterfaceLib, 68K programs
 * through IntermediateLibsBundle). SoundBundle imports one data symbol, "SoundInputTable", weakly from this
 * library, so the system's Code Fragment Manager loads it with SoundBundle, once for each program, and each
 * of the 22 shells jumps through the table. Without the library the slot is 0 and the shells answer by
 * themselves. The library's data is the program's own (one data section per process); what is shared by the
 * whole system (who has the input, the ring) is the driver's (awacs_record_message.h).
 *
 * The way to the driver: SoundFamilyRecord (SoundFPI), one message for each request (sound_input_driver.h).
 *
 * CALLBACKS. A recording moves on when samples are taken from the driver, which every call does. For a program
 * that only waits, the library uses what SoundBundle's playback callbacks and the Time Manager use: the
 * program's cooperative interrupt queue (Processes), which preempts the program even while it spins. The
 * driver posts there when samples are waiting (sound_input_driver.h); the handler takes them, which runs the
 * interrupt and completion routines, with the program's 68K registers saved around each (as
 * SoundCooperativeTaskWrapper does). While the program itself is inside one of these calls the handler only
 * makes a note, and the call catches up on its way out.
 *
 * WHAT OUTLIVES WHAT. A message may still be on the queue when the library is closed: the queue's owner reads
 * the handler's type out of the block the message points at, and the queue needs its reserved blocks to hold
 * the message. So that block is in the system heap and is never freed (8 bytes for each program that records),
 * and the blocks are never given back: the kernel frees them when it deletes the queue.
 *
 * A PROGRAM THAT ENDS. The library closes what is open in its termination routine (SoundInput_Term). The core
 * also remembers each reference's program by its serial number and asks GetProcessInformation before it touches
 * anything of that program's (sound_input_core.h). Each launched program is a kernel process of its own, and the
 * serial number's first word is that process's ID (ProcessServer), so this is a second line of defence: the
 * queue and the driver's owner check already end with the process. A kernel ID is not given out again while
 * the machine is up: a freed one comes back with a higher generation number.
 */
#include <stddef.h>
#include <stdint.h>

#include "sound_family.h"
#include "sound_input_core.h"
#include "sound_recorder.h"

typedef int16_t OSErr;

extern void *NewPtrClear(int32_t bytes);
extern void DisposePtr(void *pointer);
extern void *NewPtrSysClear(int32_t bytes);
extern uint8_t **NewHandle(int32_t bytes);
extern int32_t GetHandleSize(uint8_t **handle);
extern OSErr FSWrite(int16_t file, int32_t *count, const void *buffer);
extern OSErr PBWriteAsync(void *block);
/* Kernel. 8: "is this the program's cooperative task", the question PBWriteSync itself asks (PBWriteAsync asks
 * 0x18: that task or the cooperative interrupt's). */
extern uint8_t IsCurrentExecutionSafe(uint32_t levels);
extern OSErr GetFPos(int16_t file, int32_t *position);
extern int32_t CallUniversalProc(void *routine, uint32_t procInfo, ...);
extern int32_t DelayFor(int32_t duration); /* Kernel: a positive duration is milliseconds */
extern OSErr GetCurrentProcess(SIProgram *program);
extern OSErr GetProcessInformation(const SIProgram *program, void *information);
extern uint32_t CurrentTaskID(void);
extern OSErr Gestalt(uint32_t selector, int32_t *response);        /* Gestalt */
extern OSErr SetGestaltValue(uint32_t selector, int32_t value);    /* Gestalt */
/* Processes and MixedMode, as SoundBundle calls them. */
typedef void (*SIEntry)(void);
typedef void (*SIHandler)(void *refcon, uint32_t events);
extern int32_t GetCooperativeInterruptType(uint32_t name, uint8_t *type);
extern int32_t CreateCooperativeInterruptType(uint32_t name, uint8_t *type);
extern int32_t RegisterCooperativeInterruptHandler(SIHandler handler, uint8_t type);
extern int32_t UnregisterCooperativeInterruptHandler(SIHandler handler, uint8_t type);
extern uint32_t GetCooperativeInterruptQID(void);
/* OneTimeNames (D11E4): a table of names shared by every program. 1: the name is in it; if not and 'add' is
 * set, it is put in. */
extern uint8_t HasBeenInitialized(uint32_t name, uint8_t add);
extern uint32_t CurrentKernelProcessID(void);          /* Kernel */
extern uint32_t TickCount(void);                       /* InterfaceLib */
extern int32_t AdjustKernelQueueSIHLimit(uint32_t queue, int32_t amount, uint32_t *limit); /* Kernel */
extern void GetEmulatorRegisterMultiple(uint32_t mask, uint32_t *registers);
extern void SetEmulatorRegisterMultiple(uint32_t mask, const uint32_t *registers);

#define SI_INTERRUPT_NAME 0x73696E70u /* 'sinp' */
#define SI_ALL_REGISTERS  0xFFFFFFFFu /* D0-D7, A0-A7, CCR */
#define SI_REGISTER_WORDS 17
/* Blocks set aside on the program's queue for the driver's messages: one is on its way at most, and one more
 * after a new registration. */
#define SI_QUEUE_BLOCKS   2

/* MixedMode procedure descriptions. HYPOTHESIS: worked out from the published macros, not yet run.
 * Completion: Pascal, one 4-byte argument. Interrupt: 68K registers A0 (SPB), A1 (data), D0.W (peak), D1 (bytes). */
#define SI_PROC_COMPLETION 0x000000C0u
#define SI_PROC_INTERRUPT  (2u | (19u << 11) | (23u << 16) | (2u << 21) | (7u << 26))

static SICore s_core;
static SIFileBlock s_block[SI_MAX_REFS]; /* one write at a time for each reference */

/* The offsets the File Manager reads. Only where pointers have the target's size; MSVC never sees this. */
#if defined(__powerpc__) && !defined(__powerpc64__)
typedef char si_block_result[offsetof(SIFileBlock, result) == 16 ? 1 : -1];
typedef char si_block_refnum[offsetof(SIFileBlock, refnum) == 24 ? 1 : -1];
typedef char si_block_buffer[offsetof(SIFileBlock, buffer) == 32 ? 1 : -1];
typedef char si_block_request[offsetof(SIFileBlock, request) == 36 ? 1 : -1];
typedef char si_block_actual[offsetof(SIFileBlock, actual) == 40 ? 1 : -1];
typedef char si_block_mode[offsetof(SIFileBlock, pos_mode) == 44 ? 1 : -1];
typedef char si_block_size[sizeof(SIFileBlock) == 80 ? 1 : -1];
#endif
static int s_ready;
#define REPLY_BYTES ((uint32_t)sizeof(SoundRecordReply) + SOUND_RECORD_DATA_BYTES)
static uint32_t *s_reply; /* made at the first recording: most programs never record */
static uint32_t s_program; /* the program's kernel process, for every request (sound_input_driver.h) */

/* What a message points at and Processes hands to the handler; it reads the type from the byte at +5. */
typedef struct {
    uint32_t self;
    uint16_t type, zero;
} SIMessage;
static SIMessage *s_message; /* in the system heap, never freed (see the top) */
static int s_registered;
static uint32_t s_queue;        /* the queue the blocks are set aside on, for as long as it exists; 0: none */
/* Messages that have arrived (only the handler counts) and how many of them the driver has been told about. */
static volatile uint32_t s_arrived;
static uint32_t s_told;
/* The handler's task may be another than the program's, so neither is in the core while the other is: a call
 * raises s_busy and then waits for s_servicing to be clear; the handler sets s_servicing and then looks at
 * s_busy, and if the program is inside, leaves a note instead. Calls made from a routine the handler runs are
 * on the handler's own task and are not counted. */
static volatile int s_busy;            /* calls of this library the program is inside */
static volatile int s_deferred;        /* samples came while it was */
static volatile uint32_t s_servicing;  /* the handler's task while it is in the core, 0: it is not */

/* ---- what the core needs ---------------------------------------------------------------------------------- */
void *si_host_alloc(void *context, uint32_t bytes)
{
    (void)context;
    return NewPtrClear((int32_t)bytes); /* the program's memory: gone with the program */
}

void si_host_release(void *context, void *memory)
{
    (void)context;
    DisposePtr(memory);
}

void *si_host_new_handle(void *context, const void *data, uint32_t bytes)
{
    uint8_t **handle = NewHandle((int32_t)bytes);
    const uint8_t *from = data;
    uint32_t i;

    (void)context;
    if (handle != 0) {
        for (i = 0; i < bytes; i++) {
            (*handle)[i] = from[i];
        }
    }
    return handle;
}

/* What the family or the plug-in answers that is not one of the Sound Manager's errors (38 from a plug-in
 * that does not know the request, a failed send) is "the input device does not work". */
static int32_t device_error(int32_t err)
{
    return err == 0 || (err <= siNoSoundInHardware && err >= siUnknownQuality) || err == memFullErr ||
           err == paramErr ? err : siInputDeviceErr;
}

static int reply_buffer(void)
{
    if (s_reply == 0) {
        s_reply = (uint32_t *)NewPtrClear((int32_t)REPLY_BYTES);
    }
    return s_reply != 0;
}

static void notify_me(void);

#ifdef SI_TRACE /* test disks only: what comes back from the driver, and whether the clock moves */
extern void DebugStr(const uint8_t *message);
static uint32_t s_reads;

static void trace_read(int32_t err, uint32_t got)
{
    static const char digit[] = "0123456789ABCDEF";
    uint32_t value[4], i, j;
    static uint8_t text[64] = "\0SoundInput: read n e g t";
    uint8_t *at;

    s_reads++;
    if (s_reads > 3u && (s_reads & 15u) != 0 && err == 0) {
        return;
    }
    value[0] = s_reads;
    value[1] = (uint32_t)err;
    value[2] = got;
    value[3] = TickCount();
    at = text + 17;
    for (i = 0; i < 4u; i++) {
        *at++ = ' ';
        for (j = 0; j < 8u; j++) {
            *at++ = (uint8_t)digit[(value[i] >> (28u - 4u * j)) & 15u];
        }
    }
    text[0] = (uint8_t)(at - text - 1);
    DebugStr(text);
}
#endif

int32_t si_host_driver(void *context, int device, uint32_t selector, void *parameter, uint32_t size)
{
    uint32_t words[SOUND_RECORD_WORDS - 2u] = { 0, 0, 0, 0, 0 };
    uint32_t room = REPLY_BYTES, i;
    const SoundRecordReply *head;
    const uint8_t *data;
    int32_t err;

    (void)context;
    (void)device;
    (void)size;
    if (selector == SOUND_RECORD_READ) {
        SoundRecordRead *read = parameter;
        uint32_t arrived = s_arrived;

        words[0] = read->capacity;
        words[1] = arrived != s_told;
        words[SOUND_RECORD_PROGRAM - 2u] = s_program;
        if (!reply_buffer()) {
            return memFullErr;
        }
        head = (const SoundRecordReply *)(const void *)s_reply;
        data = (const uint8_t *)(const void *)(s_reply + sizeof(SoundRecordReply) / 4u);
        err = SoundFamilyRecord(selector, words, s_reply, &room);
#ifdef SI_TRACE
        trace_read(err, err == 0 ? head->got : 0);
#endif
        if (err != 0) {
            return device_error(err);
        }
        s_told = arrived;
        if (room < sizeof *head || head->got > read->capacity || head->got > room - sizeof *head) {
            return siInputDeviceErr;
        }
        for (i = 0; i < head->got; i++) {
            read->buffer[i] = data[i];
        }
        read->got = head->got;
        read->dropped = head->dropped;
        read->stalls = head->stalls;
        return 0;
    }
    if (selector == SOUND_RECORD_OPEN && s_servicing != CurrentTaskID()) {
        s_program = CurrentKernelProcessID(); /* on the program's own task, not on the handler's */
    }
    words[SOUND_RECORD_PROGRAM - 2u] = s_program;
    if (selector == SOUND_RECORD_START) {
        const SoundRecordStart *start = parameter;

        words[0] = start->rate;
        words[1] = start->levels.source;
        words[2] = start->levels.gain_left | (start->levels.gain_right << 16);
        words[3] = start->levels.thru;
    } else if (selector == SOUND_RECORD_LEVELS) {
        const SoundRecordLevels *levels = parameter;

        words[0] = levels->source;
        words[1] = levels->gain_left | (levels->gain_right << 16);
        words[2] = levels->thru;
    }
    err = SoundFamilyRecord(selector, words, 0, 0);
    if (err == 0 && selector == SOUND_RECORD_START) {
        notify_me();
    }
    return device_error(err);
}

void si_host_completion(void *context, SICompletionUPP routine, SPB *spb)
{
    uint32_t registers[SI_REGISTER_WORDS];

    (void)context;
    GetEmulatorRegisterMultiple(SI_ALL_REGISTERS, registers);
    (void)CallUniversalProc(routine, SI_PROC_COMPLETION, spb);
    SetEmulatorRegisterMultiple(SI_ALL_REGISTERS, registers);
}

void si_host_interrupt(void *context, SIInterruptUPP routine, SPB *spb, void *data, int16_t peak,
                       uint32_t bytes)
{
    uint32_t registers[SI_REGISTER_WORDS];

    (void)context;
    GetEmulatorRegisterMultiple(SI_ALL_REGISTERS, registers);
    (void)CallUniversalProc(routine, SI_PROC_INTERRUPT, spb, data, (int32_t)peak, bytes);
    SetEmulatorRegisterMultiple(SI_ALL_REGISTERS, registers);
}

/* PBWriteAsync, never FSWrite: this runs on the cooperative interrupt task too, where Devices allows only the
 * asynchronous call. Without a completion routine the File Manager's server puts the result into the block
 * itself, so looking at the block is enough and nothing of ours is ever called back. */
int32_t si_host_write_begin(void *context, int slot, int16_t file, const void *data, uint32_t bytes)
{
    SIFileBlock *block = &s_block[slot];
    volatile uint8_t *at = (volatile uint8_t *)block;
    uint32_t i;
    int16_t err;

    (void)context;
    if (block->result > 0) {
        return SI_OVERFLOW_ERR; /* never touch a block that is under way (the core does not pick such a slot) */
    }
    for (i = 0; i < (uint32_t)sizeof *block; i++) {
        at[i] = 0; /* volatile: no call to memset */
    }
    block->refnum = file;
    block->buffer = data;
    block->request = (int32_t)bytes;
    err = PBWriteAsync(block);
    if (err != 0 && block->result > 0) {
        block->result = err; /* not taken, so nothing will ever end it: the slot must not stay busy */
    }
    return err;
}

int si_host_write_busy(void *context, int slot)
{
    (void)context;
    return s_block[slot].result > 0;
}

int32_t si_host_write_state(void *context, int slot, uint32_t *written)
{
    const SIFileBlock *block = &s_block[slot];
    int16_t result = block->result;

    (void)context;
    if (result > 0) {
        return 1;
    }
    *written = block->actual > 0 ? (uint32_t)block->actual : 0u;
    return result;
}

void si_host_wait(void *context)
{
    (void)context;
    (void)DelayFor(1);
}

int si_host_own_task(void *context)
{
    (void)context;
    return IsCurrentExecutionSafe(8u) != 0;
}

uint32_t si_host_file_position(void *context, int16_t file)
{
    int32_t position = 0;

    (void)context;
    return GetFPos(file, &position) == 0 && position > 0 ? (uint32_t)position : 0u;
}

/* Between two looks of a synchronous recording: let others run. It is never given up: like the input DMA of
 * the hardware, it ends when the data is there. */
int si_host_idle(void *context)
{
    (void)context;
    (void)DelayFor(10);
    return 0;
}

uint32_t si_host_ticks(void *context)
{
    (void)context;
    return TickCount();
}

int si_host_program(void *context, SIProgram *program)
{
    (void)context;
    return GetCurrentProcess(program) == 0;
}

/* Any error counts as "gone": what cannot be confirmed is not called. */
int si_host_runs(void *context, const SIProgram *program)
{
    uint32_t information[15]; /* ProcessInfoRec, 60 bytes: its length, then no name and no file wanted */
    volatile uint32_t *at = information;
    int i;

    (void)context;
    for (i = 0; i < 15; i++) {
        at[i] = 0; /* volatile: no call to memset */
    }
    at[0] = (uint32_t)sizeof information;
    return GetProcessInformation(program, information) == 0;
}

void si_host_lost(void *context)
{
    (void)context;
    s_reply = 0; /* it was in that program's memory */
}

static SICore *core(void)
{
    static const uint8_t name[] = "\010Built-in"; /* the name 7.5.5 gives this machine's input */

    if (!s_ready) {
        s_ready = 1;
        si_init(&s_core, 0);
        if (SoundFamilyRecord(SOUND_RECORD_PROBE, 0, 0, 0) == 0) {
            (void)si_add_device(&s_core, name, 0);
        }
    }
    return &s_core;
}

/* ---- the cooperative interrupt ----------------------------------------------------------------------------- */
/* Run by Processes in this program, on the program's cooperative interrupt task. */
void SoundInputInterrupt(void *refcon, uint32_t events)
{
    (void)refcon;
    (void)events;
    s_arrived++;
    if (s_servicing == CurrentTaskID()) {
        s_deferred = 1; /* from inside one of the program's routines that the handler is running */
        return;
    }
    s_servicing = CurrentTaskID();
    do {
        if (s_busy != 0) {
            s_deferred = 1; /* the call does it on its way out */
            break;
        }
        s_deferred = 0;
        si_pump_background(core());
    } while (s_deferred);
    s_servicing = 0;
}

/* The handler as a transition vector, from the data section: the address of a function cannot be made in
 * the code (elf2pef takes no half-word relocations). It is only handed to the system:
 * C must never call through it, because the pointer holds a CFM transition vector and the compiler would jump
 * to it as if it were code. */
static volatile SIHandler s_handler = SoundInputInterrupt;

/* After each start of a recording: the handler once for each program, then tell the driver where it is. If
 * any of this fails, the program's own calls still move the recording on. */
static void notify_me(void)
{
    uint32_t words[SOUND_RECORD_WORDS - 2u] = { 0, 0, 0, 0, 0 };
    uint8_t type = 0;
    uint32_t arrived;

    if (!reply_buffer()) { /* the handler must not have to allocate */
        return;
    }
    if (s_message == 0) {
        s_message = (SIMessage *)NewPtrSysClear((int32_t)sizeof *s_message);
        if (s_message == 0) {
            return;
        }
        s_message->self = (uint32_t)(uintptr_t)s_message;
    }
    if (!s_registered) {
        /* One type for all programs. Asking 'Processes' for a type that is not there yet, or making one that
         * is, stops in its debugger (Interrupt.c 323 and PreemptiveSPI.c 271, or Interrupt.c 292), so
         * whether it is there is kept in OneTimeNames, as D11E4's sound library does for its own. */
        if ((!HasBeenInitialized(SI_INTERRUPT_NAME, 0) ||
             GetCooperativeInterruptType(SI_INTERRUPT_NAME, &type) != 0) &&
            CreateCooperativeInterruptType(SI_INTERRUPT_NAME, &type) != 0) {
            return;
        }
        (void)HasBeenInitialized(SI_INTERRUPT_NAME, 1);
        s_message->type = type;
        if (RegisterCooperativeInterruptHandler(s_handler, type) != 0) {
            return;
        }
        s_registered = 1;
        s_told = s_arrived - 1u; /* a message of an earlier registration would never be counted */
    }
    if (s_queue == 0) {
        uint32_t queue = GetCooperativeInterruptQID();

        /* without the blocks no address is sent: no callbacks is better than a stop in the debugger */
        if (AdjustKernelQueueSIHLimit(queue, SI_QUEUE_BLOCKS, 0) != 0) {
            return;
        }
        s_queue = queue;
    }
    arrived = s_arrived;
    words[0] = s_queue;
    words[1] = (uint32_t)(uintptr_t)s_message;
    words[2] = CurrentTaskID();
    words[3] = arrived != s_told;
    words[SOUND_RECORD_PROGRAM - 2u] = s_program;
    if (SoundFamilyRecord(SOUND_RECORD_NOTIFY, words, 0, 0) == 0) {
        s_told = arrived;
    }
}

/* ---- the calls -------------------------------------------------------------------------------------------- */
static SICore *enter(void)
{
    uint32_t handler = s_servicing;

    if (handler == 0 || handler != CurrentTaskID()) {
        s_busy++;
        while (s_servicing != 0) {
            (void)DelayFor(1); /* the handler is in the core and finishes first */
        }
    }
    return core();
}

/* What the handler left for the program is done by the call itself, before it stops being counted. */
static OSErr leave(OSErr err)
{
    uint32_t handler = s_servicing;

    if (handler != 0 && handler == CurrentTaskID()) {
        return err;
    }
    for (;;) {
        while (s_busy == 1 && s_deferred) {
            s_deferred = 0;
            si_pump(core());
        }
        s_busy--;
        if (s_busy != 0 || !s_deferred) {
            return err;
        }
        s_busy++; /* a note was left between the two looks */
    }
}

typedef struct {
    uint8_t major, minor_and_bug, stage, revision;
} SINumVersion;

SINumVersion SPBVersion(void)
{
    uint32_t v = si_version(core());
    SINumVersion n;

    n.major = (uint8_t)(v >> 24);
    n.minor_and_bug = (uint8_t)(v >> 16);
    n.stage = (uint8_t)(v >> 8);
    n.revision = (uint8_t)v;
    return n;
}

/* Exported by D11E4 beside SPBVersion; the value in a register (HYPOTHESIS). */
uint32_t SPBVersionTrap(void)
{
    return si_version(core());
}

OSErr SPBSignInDevice(int16_t deviceRefNum, const uint8_t *deviceName)
{
    return leave(si_sign_in(enter(), deviceRefNum, deviceName));
}

OSErr SPBSignOutDevice(int16_t deviceRefNum)
{
    return leave(si_sign_out(enter(), deviceRefNum));
}

OSErr SPBGetIndexedDevice(int16_t count, uint8_t *deviceName, void **deviceIconHandle)
{
    return leave(si_get_indexed(enter(), count, deviceName, deviceIconHandle));
}

/* One argument each, from the registers D11E4's shells keep (HYPOTHESIS for the types). */
OSErr SPBGetDefaultDevice(uint8_t *deviceName)
{
    return leave(si_get_default(enter(), deviceName));
}

OSErr SPBSetDefaultDevice(const uint8_t *deviceName)
{
    return leave(si_set_default(enter(), deviceName));
}

OSErr SPBOpenDevice(const uint8_t *deviceName, int16_t permission, int32_t *inRefNum)
{
    return leave(si_open(enter(), deviceName, permission, inRefNum));
}

OSErr SPBCloseDevice(int32_t inRefNum)
{
    return leave(si_close(enter(), inRefNum));
}

OSErr SPBRecord(SPB *inParamPtr, uint8_t asynchFlag)
{
    return leave(si_record(enter(), inParamPtr, asynchFlag));
}

OSErr SPBRecordToFile(int16_t fRefNum, SPB *inParamPtr, uint8_t asynchFlag)
{
    return leave(si_record_to_file(enter(), fRefNum, inParamPtr, asynchFlag));
}

/* The recording window's own two (sound_input_core.h: si_record_ring); no program reaches them. */
OSErr SoundInputRecordRing(SPB *inParamPtr)
{
    return leave(si_record_ring(enter(), inParamPtr));
}

OSErr SoundInputTakeRing(int32_t inRefNum, uint32_t bytes)
{
    return leave(si_ring_take(enter(), inRefNum, bytes));
}

OSErr SPBPauseRecording(int32_t inRefNum)
{
    return leave(si_pause(enter(), inRefNum));
}

OSErr SPBResumeRecording(int32_t inRefNum)
{
    return leave(si_resume(enter(), inRefNum));
}

OSErr SPBStopRecording(int32_t inRefNum)
{
    return leave(si_stop(enter(), inRefNum));
}

OSErr SPBGetRecordingStatus(int32_t inRefNum, int16_t *recordingStatus, int16_t *meterLevel,
                            uint32_t *totalSamplesToRecord, uint32_t *numberOfSamplesRecorded,
                            uint32_t *totalMsecsToRecord, uint32_t *numberOfMsecsRecorded)
{
    return leave(si_status(enter(), inRefNum, recordingStatus, meterLevel, totalSamplesToRecord, numberOfSamplesRecorded,
                     totalMsecsToRecord, numberOfMsecsRecorded));
}

OSErr SPBGetDeviceInfo(int32_t inRefNum, uint32_t infoType, void *infoData)
{
    return leave(si_get_info(enter(), inRefNum, infoType, infoData));
}

OSErr SPBSetDeviceInfo(int32_t inRefNum, uint32_t infoType, const void *infoData)
{
    return leave(si_set_info(enter(), inRefNum, infoType, infoData));
}

OSErr SPBMillisecondsToBytes(int32_t inRefNum, int32_t *milliseconds)
{
    return leave(si_ms_to_bytes(enter(), inRefNum, milliseconds));
}

OSErr SPBBytesToMilliseconds(int32_t inRefNum, int32_t *byteCount)
{
    return leave(si_bytes_to_ms(enter(), inRefNum, byteCount));
}

/* The recording window (sound_recorder.h). Not between enter() and leave(): the window stays up for as long as
 * the user likes and makes the calls above itself. 'corner' is a Point: four bytes by value, one register. */
OSErr SndRecord(void *filterProc, uint32_t corner, uint32_t quality, void *sndHandle)
{
    return sr_mac_record(filterProc, corner, quality, (void ***)sndHandle);
}

OSErr SndRecordToFile(void *filterProc, uint32_t corner, uint32_t quality, int16_t fRefNum)
{
    return sr_mac_record_to_file(filterProc, corner, quality, fRefNum);
}

/* SoundBundle has a routine of its own for this one; it is here for the library's own use. */
OSErr SetupSndHeader(uint8_t **sndHandle, int16_t numChannels, uint32_t sampleRate, int16_t sampleSize,
                     uint32_t compressionType, int16_t baseNote, uint32_t numBytes, int16_t *headerLen)
{
    if (sndHandle == 0) {
        return paramErr;
    }
    return si_snd_header(*sndHandle, (uint32_t)GetHandleSize(sndHandle), numChannels, sampleRate, sampleSize,
                         compressionType, baseNote, numBytes, headerLen);
}

/* A shell in D11E4's SoundBundle, like the SPB calls. */
OSErr SetupAIFFHeader(int16_t fRefNum, int16_t numChannels, uint32_t sampleRate, int16_t sampleSize,
                      uint32_t compressionType, uint32_t numBytes, uint32_t numFrames)
{
    uint8_t header[SI_AIFF_HEADER_BYTES];
    int32_t count = SI_AIFF_HEADER_BYTES;
    OSErr err = si_aiff_header(header, numChannels, sampleRate, sampleSize, compressionType, numBytes, numFrames);

    return err != noErr ? err : FSWrite(fRefNum, &count, header);
}

/* For whatever comes to run the recordings. */
void SoundInputIdle(void)
{
    si_pump(enter());
    (void)leave(noErr);
}

/* The library's termination routine: the program ends, or SoundBundle is unloaded. */
void SoundInput_Term(void)
{
    if (s_ready) {
        si_close_all(enter()); /* calls none of the program's routines */
        s_busy--;
        s_deferred = 0;
    }
    /* After 'clos' the driver posts nothing more. What is already queued finds no handler; its block and the
     * queue's reserved blocks stay (see the top). */
    if (s_registered) {
        (void)UnregisterCooperativeInterruptHandler(s_handler, (uint8_t)s_message->type);
        s_registered = 0;
    }
    if (s_reply != 0) {
        DisposePtr(s_reply);
        s_reply = 0;
    }
}

/* SoundBundle sets Gestalt 'snd ' to a constant that names no sound input, and programs ask it before they offer
 * to record (SimpleText 1.3 enables "Record..." only with gestaltHasSoundInputDevice). SoundBundle's init routine
 * calls this once, after it has started the sound output. Where the driver finds an input, the bits this library
 * makes true are added: built-in input (4), input device (5), stereo input (8). System 7.5.5 sets all three on the
 * Power Mac 7500. "Play and record" (6) and "line level input" (9), which it sets too, are not shown to work here.
 * Without an input nothing is changed. */
#define SI_SOUND_SELECTOR 0x736E6420u /* 'snd ' */
#define SI_INPUT_ATTRIBUTES ((1 << 4) | (1 << 5) | (1 << 8))

void SoundInputAnnounce(void)
{
    int32_t attributes;

    if (SoundFamilyRecord(SOUND_RECORD_PROBE, 0, 0, 0) != 0 || Gestalt(SI_SOUND_SELECTOR, &attributes) != noErr) {
        return;
    }
    (void)SetGestaltValue(SI_SOUND_SELECTOR, attributes | SI_INPUT_ATTRIBUTES);
}

/* What SoundBundle imports. The order is SoundBundle's (goldenpatch operation sound_input_install); add at
 * the end only. */
#define SI_ENTRY(name) (SIEntry)name

struct {
    uint32_t count;
    SIEntry entry[23];
} SoundInputTable = {
    23,
    {
        SI_ENTRY(SPBSignInDevice), SI_ENTRY(SPBSignOutDevice), SI_ENTRY(SPBGetIndexedDevice),
        SI_ENTRY(SPBOpenDevice), SI_ENTRY(SPBCloseDevice), SI_ENTRY(SPBRecord), SI_ENTRY(SPBRecordToFile),
        SI_ENTRY(SPBPauseRecording), SI_ENTRY(SPBResumeRecording), SI_ENTRY(SPBStopRecording),
        SI_ENTRY(SPBGetRecordingStatus), SI_ENTRY(SPBGetDeviceInfo), SI_ENTRY(SPBSetDeviceInfo),
        SI_ENTRY(SPBMillisecondsToBytes), SI_ENTRY(SPBBytesToMilliseconds), SI_ENTRY(SPBGetDefaultDevice),
        SI_ENTRY(SPBSetDefaultDevice), SI_ENTRY(SPBVersion), SI_ENTRY(SPBVersionTrap), SI_ENTRY(SndRecord),
        SI_ENTRY(SndRecordToFile), SI_ENTRY(SetupAIFFHeader), SI_ENTRY(SoundInputAnnounce),
    }
};

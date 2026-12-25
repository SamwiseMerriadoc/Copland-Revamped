/*
 * test_sound_input_copland.c - the library as SoundBundle sees it (sound_input_copland.c), with the real way
 * to the driver: SoundFamilyRecord is faked by the plug-in's message handling (awacs_record_message.h) in
 * front of a made-up input that records its own frame numbers.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* kernel32 has functions of these two names: the library's calls and the stand-ins get names of their own */
#define GetCurrentProcess SIT_GetCurrentProcess
#define GetProcessInformation SIT_GetProcessInformation
#include "../../source/copland/system/sound_input_copland.c"
#include "awacs_record_message.h"

/* The recording window is its own unit (test_sound_recorder.c); here only the way to it is looked at. */
static struct {
    void *filter, *handle;
    uint32_t corner, quality;
    int16_t file;
    int calls, busy; /* calls of the library counted as inside when the window was entered */
} g_window;

int16_t sr_mac_record(void *filter, uint32_t corner, uint32_t quality, void ***sndHandle)
{
    g_window.filter = filter;
    g_window.corner = corner;
    g_window.quality = quality;
    g_window.handle = sndHandle;
    g_window.busy = s_busy;
    g_window.calls++;
    return -128;
}

int16_t sr_mac_record_to_file(void *filter, uint32_t corner, uint32_t quality, int16_t fRefNum)
{
    g_window.filter = filter;
    g_window.corner = corner;
    g_window.quality = quality;
    g_window.file = fRefNum;
    g_window.busy = s_busy;
    g_window.calls++;
    return -51;
}

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            fprintf(stderr, "line %d: %s\n", __LINE__, #c);                  \
            g_bad = 1;                                                       \
        }                                                                    \
    } while (0)

static int g_bad;
static int g_saved_routine; /* stands for a program's interrupt routine */
static struct {
    int32_t probe;  /* 0: there is an input; 38: a plug-in that does not know the requests */
    uint32_t owner, requests, next, ready, completions, live;
    int open, running;
    uint32_t rate;
    uint32_t notices;            /* 'ntfy' requests */
    uint32_t seen;               /* requests that said a message has arrived */
    int32_t blocks;              /* set aside on the queue */
    int refuse_blocks;
    SoundRecordNotify notify;
    uint32_t notify_queue_at_driver;
    uint32_t registered, unregistered, types, restores;
    uint32_t named; /* OneTimeNames */
    void (*handler)(void *, uint32_t);
    int interrupt_in_completion; /* post again from inside a completion routine */
    uint8_t file[1 << 17];
    uint32_t file_bytes;
    SIFileBlock *write;          /* the asynchronous write under way */
    uint32_t file_writes, completed_at; /* file_bytes when the completion routine ran */
    uint32_t program;            /* the serial number of the program that is running */
    uint32_t dead;               /* this one no longer runs */
    int die_on_read;             /* the program ends while the library waits for the driver */
    int die_in_interrupt;        /* and here, inside its own interrupt routine */
    uint32_t interrupts, stops, closes;
    int handler_leaves;          /* looks until a handler on another task is out of the library */
    uint32_t task;               /* the task that runs: 33 the program's, 44 the handler's */
    uint32_t ticks;
    int silent;                  /* the input delivers nothing */
    int handler_cannot_send;     /* every request from the handler's task fails */
    int interrupt_in_read;       /* the message arrives while the program waits for the driver */
    int server_gone;             /* the family server stops answering at the first 'read' */
    int16_t write_refused;       /* PBWriteAsync answers this */
    int refused_looks_busy;      /* and has marked the block as under way before */
    int16_t write_ends_with;     /* the server's result for a write, with write_takes bytes of it */
    int32_t write_takes;
    int write_held;              /* the server does nothing */
    int not_own_task;            /* a routine of the program's that is not on its own task */
    int interrupt_in_wait;       /* a message arrives while the library waits for a write */
    uint32_t handler_requests;   /* requests to the driver sent from the handler's task */
} g;

#define PROGRAM_TASK 33u
#define HANDLER_TASK 44u
#define PROGRAM_PROCESS 100u
#define HANDLER_PROCESS 200u /* the handler's task need not send as the program's process */

void *NewPtrClear(int32_t bytes)
{
    g.live++;
    return calloc(1, (size_t)bytes);
}

static void *g_system[64]; /* system heap blocks: they outlive the program */
static uint32_t g_systems, g_system_disposed;

void *NewPtrSysClear(int32_t bytes)
{
    g_system[g_systems] = calloc(1, (size_t)bytes);
    return g_system[g_systems++];
}

void DisposePtr(void *pointer)
{
    uint32_t i;

    for (i = 0; i < g_systems; i++) {
        if (g_system[i] == pointer) {
            g_system_disposed++; /* not freed: a test must be able to look */
            return;
        }
    }
    g.live--;
    free(pointer);
}

static uint8_t *g_master[64];
static uint32_t g_handle_bytes[64], g_handles;

uint8_t **NewHandle(int32_t bytes)
{
    g_master[g_handles] = malloc((size_t)bytes);
    g_handle_bytes[g_handles] = (uint32_t)bytes;
    return &g_master[g_handles++];
}

int32_t GetHandleSize(uint8_t **handle)
{
    return (int32_t)g_handle_bytes[handle - g_master];
}

/* A synchronous file call: on the program's own task only (Devices: PBWriteSync asserts on any other). */
OSErr FSWrite(int16_t file, int32_t *count, const void *buffer)
{
    CHECK(g.task != HANDLER_TASK && g.write == 0);
    CHECK(file == 5 && g.file_bytes + (uint32_t)*count <= sizeof g.file);
    memcpy(g.file + g.file_bytes, buffer, (size_t)*count);
    g.file_bytes += (uint32_t)*count;
    return 0;
}

/* The asynchronous write: allowed on both tasks; the File Manager's server does it later. */
OSErr PBWriteAsync(void *block)
{
    SIFileBlock *b = block;

    CHECK(g.write == 0 && b->refnum == 5 && b->pos_mode == 0 && b->request > 0);
    if (g.write_refused != 0) {
        if (g.refused_looks_busy) {
            b->result = 1;
        }
        return g.write_refused;
    }
    b->result = 1;
    g.write = b;
    g.file_writes++;
    return 0;
}

static void server(void)
{
    SIFileBlock *b = g.write;

    if (b != 0 && !g.write_held) {
        int32_t n = g.write_ends_with != 0 ? g.write_takes : b->request;

        CHECK(g.file_bytes + (uint32_t)n <= sizeof g.file);
        memcpy(g.file + g.file_bytes, b->buffer, (size_t)n);
        g.file_bytes += (uint32_t)n;
        b->actual = n;
        b->result = g.write_ends_with;
        g.write = 0;
    }
}

uint8_t IsCurrentExecutionSafe(uint32_t levels)
{
    CHECK(levels == 8u);
    return (uint8_t)(g.task != HANDLER_TASK && !g.not_own_task);
}

OSErr GetFPos(int16_t file, int32_t *position)
{
    CHECK(g.task != HANDLER_TASK && file == 5);
    *position = (int32_t)g.file_bytes;
    return 0;
}

OSErr GetCurrentProcess(SIProgram *program)
{
    program->high = g.program;
    program->low = 0;
    return 0;
}

OSErr GetProcessInformation(const SIProgram *program, void *information)
{
    CHECK(*(const uint32_t *)information == 60);
    return (OSErr)(program->high == g.dead ? -600 : 0);
}

int32_t CallUniversalProc(void *routine, uint32_t procInfo, ...)
{
    if (procInfo == SI_PROC_INTERRUPT) {
        CHECK(routine == (void *)&g_saved_routine);
        g.interrupts++;
        if (g.die_in_interrupt) {
            g.dead = g.program;
        }
        return 0;
    }
    CHECK(routine == (void *)&g && procInfo == SI_PROC_COMPLETION);
    g.completed_at = g.file_bytes;
    g.completions++;
    if (g.interrupt_in_completion) {
        g.handler(s_message, 0); /* the library is busy or in its handler: it must not start over */
    }
    return 0;
}

uint32_t CurrentTaskID(void)
{
    return g.task;
}

uint32_t CurrentKernelProcessID(void)
{
    return g.task == HANDLER_TASK ? HANDLER_PROCESS : PROGRAM_PROCESS;
}

uint32_t TickCount(void)
{
    return g.ticks;
}

uint8_t HasBeenInitialized(uint32_t name, uint8_t add)
{
    uint8_t was = (uint8_t)g.named;

    CHECK(name == 0x73696E70u);
    if (add != 0) {
        g.named = 1;
    }
    return was;
}

int32_t GetCooperativeInterruptType(uint32_t name, uint8_t *type)
{
    CHECK(name == 0x73696E70u && g.named && g.types != 0); /* asked only for a type that is there */
    *type = 9;
    return g.types != 0 ? 0 : -2;
}

int32_t CreateCooperativeInterruptType(uint32_t name, uint8_t *type)
{
    CHECK(name == 0x73696E70u && g.types == 0);
    g.types++;
    *type = 9;
    return 0;
}

int32_t RegisterCooperativeInterruptHandler(SIHandler handler, uint8_t type)
{
    CHECK(type == 9 && handler == s_handler);
    g.registered++;
    g.handler = SoundInputInterrupt;
    return 0;
}

int32_t UnregisterCooperativeInterruptHandler(SIHandler handler, uint8_t type)
{
    CHECK(type == 9 && handler == s_handler);
    CHECK(g.server_gone != 0 || (!g.open && g.notify_queue_at_driver == 0)); /* the driver has forgotten the address before */
    g.handler = 0;
    g.unregistered++;
    return 0;
}

uint32_t GetCooperativeInterruptQID(void)
{
    return 77;
}

int32_t AdjustKernelQueueSIHLimit(uint32_t queue, int32_t amount, uint32_t *limit)
{
    CHECK(queue == 77 && limit == 0);
    if (g.refuse_blocks) {
        return -108;
    }
    g.blocks += amount;
    return 0;
}

static uint32_t g_saved;

void GetEmulatorRegisterMultiple(uint32_t mask, uint32_t *registers)
{
    int i;

    CHECK(mask == 0xFFFFFFFFu);
    for (i = 0; i < SI_REGISTER_WORDS; i++) {
        registers[i] = 1000u + (uint32_t)i;
    }
    g_saved++;
}

void SetEmulatorRegisterMultiple(uint32_t mask, const uint32_t *registers)
{
    CHECK(mask == 0xFFFFFFFFu && registers[0] == 1000u && registers[SI_REGISTER_WORDS - 1] == 1016u);
    g.restores++;
}

int32_t DelayFor(int32_t duration)
{
    CHECK(duration > 0);
    if (g.handler_leaves != 0 && --g.handler_leaves == 0) {
        s_servicing = 0;
    }
    g.ticks++;
    if (g.interrupt_in_wait && g.write != 0 && g.handler != 0 && g.task == PROGRAM_TASK) {
        uint32_t before = g.handler_requests;

        /* the program is inside a call of the library: the handler leaves a note and stays out of the core */
        g.interrupt_in_wait = 0;
        g.task = HANDLER_TASK;
        g.handler(s_message, 0);
        g.task = PROGRAM_TASK;
        CHECK(s_deferred == 1 && s_servicing == 0 && g.handler_requests == before);
    }
    server();
    g.ready += g.silent ? 0u : 1024u; /* frames the DMA has delivered meanwhile */
    return 0;
}

static int32_t rec_msg_request(uint32_t selector, void *parameter, uint32_t size)
{
    SoundRecordRead *read;
    uint32_t n;

    (void)size;
    switch (selector) {
    case SOUND_RECORD_PROBE:
        return g.probe;
    case SOUND_RECORD_OPEN:
        g.open = 1;
        return g.probe;
    case SOUND_RECORD_CLOSE:
        g.closes++;
        g.notify_queue_at_driver = 0;
        g.open = g.running = 0;
        return 0;
    case SOUND_RECORD_START:
        g.running = 1;
        g.rate = ((const SoundRecordStart *)parameter)->rate;
        g.next = g.ready = 0;
        return 0;
    case SOUND_RECORD_STOP:
        g.stops++;
        g.running = 0;
        return 0;
    case SOUND_RECORD_NOTIFY:
        g.notices++;
        g.notify = *(const SoundRecordNotify *)parameter;
        g.notify_queue_at_driver = g.notify.queue;
        g.seen += g.notify.seen;
        return 0;
    case SOUND_RECORD_READ:
        if (g.die_on_read) {
            g.dead = g.program;
        }
        read = parameter;
        g.seen += read->seen;
        for (n = 0; n + 4u <= read->capacity && g.ready != 0; n += 4u, g.ready--, g.next++) {
            read->buffer[n] = 0;
            read->buffer[n + 1u] = (uint8_t)(g.next >> 8);
            read->buffer[n + 2u] = (uint8_t)g.next;
            read->buffer[n + 3u] = 0x77;
        }
        read->got = n;
        return 0;
    default:
        return 0;
    }
}

static int rec_msg_alive(uint32_t process)
{
    (void)process;
    return 1;
}

/* Gestalt: one selector, the sound attributes SoundBundle set. */
static int32_t g_attributes;
static int g_gestalt_fails, g_gestalt_sets;

int16_t Gestalt(uint32_t selector, int32_t *response)
{
    CHECK(selector == 0x736E6420u);
    *response = g_attributes;
    return (int16_t)(g_gestalt_fails ? -5551 : 0);
}

int16_t SetGestaltValue(uint32_t selector, int32_t value)
{
    CHECK(selector == 0x736E6420u);
    g_attributes = value;
    g_gestalt_sets++;
    return 0;
}

int32_t SoundFamilyRecord(uint32_t request, const uint32_t *parameters, void *reply, uint32_t *replySize)
{
    uint32_t message[SOUND_RECORD_WORDS] = { SOUND_RECORD_MESSAGE, 0, 0, 0, 0, 0, 0 };
    uint32_t size = 0;
    int32_t err;

    g.requests++;
    g.handler_requests += g.task == HANDLER_TASK;
    if (g.server_gone != 0 && (request == SOUND_RECORD_READ || g.server_gone == 2)) {
        g.server_gone = 2;
        return -2415; /* the wait ran out */
    }
    if (g.handler_cannot_send && g.task == HANDLER_TASK) {
        return -2410;
    }
    if (g.interrupt_in_read && request == SOUND_RECORD_READ && g.task == PROGRAM_TASK && g.handler != 0) {
        g.interrupt_in_read = 0;
        g.task = HANDLER_TASK;
        g.handler(s_message, 0);
        g.task = PROGRAM_TASK;
    }
    if (g.probe != 0) {
        return g.probe;
    }
    message[1] = request;
    if (parameters != 0) {
        memcpy(&message[2], parameters, 5u * 4u);
    }
    err = rec_message(&g.owner, message, CurrentKernelProcessID(), reply, replySize != 0 ? *replySize : 0, &size);
    if (replySize != 0) {
        *replySize = size;
    }
    return err;
}

static void fresh(int32_t probe)
{
    memset(&g, 0, sizeof g);
    memset(&s_core, 0, sizeof s_core);
    memset(s_block, 0, sizeof s_block);
    s_ready = 0;
    s_registered = 0;
    s_busy = s_deferred = 0;
    s_servicing = 0;
    s_queue = 0;
    s_message = 0;
    s_arrived = s_told = 0;
    s_program = 0;
    s_reply = 0; /* a new program: what the last one had is not its */
    g.task = PROGRAM_TASK;
    g_saved = 0;
    g.probe = probe;
    g.program = 1000;
}

/* The message arrives: the handler runs on its own task. */
static void arrive(void)
{
    uint32_t task = g.task;

    g.task = HANDLER_TASK;
    g.handler(s_message, 0);
    g.task = task;
}

/* SPBRecordToFile, asynchronous, and a program that then runs nothing but its event loop: only the driver's
 * messages move the recording on. No synchronous file call may happen there, the file holds what was recorded,
 * in order, and the completion routine comes after the last byte. */
static void test_file_from_the_interrupt(void)
{
    SPB spb;
    int32_t ref = 0;
    uint32_t i, rounds;

    fresh(0);
    CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &ref) == noErr);
    memset(&spb, 0, sizeof spb);
    spb.inRefNum = ref;
    spb.count = 40000;
    spb.completionRoutine = (void *)&g;
    CHECK(SPBRecordToFile(5, &spb, 1) == noErr);
    for (rounds = 0; rounds < 500u && g.completions == 0; rounds++) {
        g.ready += 512u;
        arrive();
        server();
    }
    CHECK(g.completions == 1 && spb.error == noErr && spb.count == 40000);
    CHECK(g.file_bytes == 40000 && g.completed_at == 40000 && g.write == 0 && g.file_writes >= 2);
    /* the made-up input counts its frames; 16-bit stereo comes out as it went in */
    for (i = 0; i < 40000u / 4u; i++) {
        if (g.file[4u * i + 1u] != (uint8_t)(i >> 8) || g.file[4u * i + 2u] != (uint8_t)i) {
            break;
        }
    }
    CHECK(i == 40000u / 4u);
    CHECK(SPBCloseDevice(ref) == noErr);

    /* Stop from the program returns with every byte written */
    fresh(0);
    CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &ref) == noErr);
    spb.inRefNum = ref;
    spb.count = 0;
    CHECK(SPBRecordToFile(5, &spb, 1) == noErr);
    g.ready += 512u;
    arrive();
    CHECK(SPBStopRecording(ref) == noErr);
    CHECK(g.completions == 1 && spb.count != 0 && g.file_bytes == spb.count && g.write == 0);
    CHECK(SPBCloseDevice(ref) == noErr);
}

static void record_to_file(SPB *spb, int32_t *ref, uint32_t count)
{
    fresh(0);
    CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, ref) == noErr);
    memset(spb, 0, sizeof *spb);
    spb->inRefNum = *ref;
    spb->count = count;
    spb->completionRoutine = (void *)&g;
    CHECK(SPBRecordToFile(5, spb, 1) == noErr);
}

static void run_until_done(void)
{
    uint32_t rounds;

    for (rounds = 0; rounds < 500u && g.completions == 0; rounds++) {
        g.ready += 512u;
        arrive();
        server();
    }
}

/* What the File Manager can answer, and the calls that must not wait. */
static void test_file_answers(void)
{
    SPB spb;
    int32_t ref = 0, other = 0;
    uint32_t waits_from;

    record_to_file(&spb, &ref, 0); /* the write is refused at once */
    g.write_refused = -51;
    run_until_done();
    CHECK(g.completions == 1 && spb.error == -51 && spb.count == 0 && g.file_bytes == 0);
    CHECK(SPBCloseDevice(ref) == noErr);

    record_to_file(&spb, &ref, 0); /* it ends short, with an error */
    g.write_ends_with = -34;
    g.write_takes = 1000;
    run_until_done();
    CHECK(g.completions == 1 && spb.error == -34 && spb.count == 1000 && g.file_bytes == 1000);
    CHECK(SPBCloseDevice(ref) == noErr);

    record_to_file(&spb, &ref, 0); /* Stop from a routine that is not on the program's task: not waited for */
    g.write_held = 1;
    g.ready += 512u;
    arrive();
    g.ready += 1024u;
    arrive();
    CHECK(g.write != 0 && g.write->result == 1);
    server();
    CHECK(g.write != 0 && g.completions == 0); /* still under way */
    g.not_own_task = 1;
    waits_from = g.ticks;
    CHECK(SPBStopRecording(ref) == noErr && g.completions == 0 && g.ticks == waits_from && g.write != 0);
    g.not_own_task = 0;
    g.write_held = 0;
    run_until_done();
    CHECK(g.completions == 1 && g.file_bytes == spb.count && g.write == 0);
    CHECK(SPBCloseDevice(ref) == noErr);

    record_to_file(&spb, &ref, 0); /* a message while the program waits for the disk inside Stop */
    g.ready += 512u;
    arrive();
    g.ready += 1024u;
    arrive();
    CHECK(g.write != 0);
    g.interrupt_in_wait = 1;
    CHECK(SPBStopRecording(ref) == noErr);
    CHECK(!g.interrupt_in_wait && s_deferred == 0 && s_busy == 0); /* the note was worked off on the way out */
    CHECK(g.completions == 1 && g.file_bytes == spb.count && g.write == 0);
    CHECK(SPBCloseDevice(ref) == noErr);

    /* the program dies with a write under way: its block is left alone, and the next open takes another */
    record_to_file(&spb, &ref, 0);
    g.write_held = 1;
    g.ready += 512u;
    arrive();
    g.ready += 1024u;
    arrive();
    CHECK(g.write == &s_block[0] && s_block[0].result == 1);
    g.dead = g.program;
    g.program++;
    CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &other) == noErr);
    CHECK((other & 0xFF) == 2 && s_block[0].result == 1 && s_block[0].request > 0);
    CHECK(SPBCloseDevice(other) == noErr);
    g.write_held = 0;
    server();
    CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &other) == noErr && (other & 0xFF) == 1);
    CHECK(SPBCloseDevice(other) == noErr);

    /* refused with the block left marked as under way: the slot is free again, and records */
    record_to_file(&spb, &ref, 0);
    g.write_refused = -51;
    g.refused_looks_busy = 1;
    run_until_done();
    CHECK(g.completions == 1 && spb.error == -51 && g.write == 0 && s_block[0].result == -51);
    CHECK(SPBCloseDevice(ref) == noErr);
    record_to_file(&spb, &ref, 2000);
    CHECK((ref & 0xFF) == 1);
    run_until_done();
    CHECK(g.completions == 1 && spb.error == noErr && g.file_bytes == 2000);
    CHECK(SPBCloseDevice(ref) == noErr);
}

static void test_table(void)
{
    static const SIEntry order[22] = {
        SI_ENTRY(SPBSignInDevice), SI_ENTRY(SPBSignOutDevice), SI_ENTRY(SPBGetIndexedDevice),
        SI_ENTRY(SPBOpenDevice), SI_ENTRY(SPBCloseDevice), SI_ENTRY(SPBRecord), SI_ENTRY(SPBRecordToFile),
        SI_ENTRY(SPBPauseRecording), SI_ENTRY(SPBResumeRecording), SI_ENTRY(SPBStopRecording),
        SI_ENTRY(SPBGetRecordingStatus), SI_ENTRY(SPBGetDeviceInfo), SI_ENTRY(SPBSetDeviceInfo),
        SI_ENTRY(SPBMillisecondsToBytes), SI_ENTRY(SPBBytesToMilliseconds), SI_ENTRY(SPBGetDefaultDevice),
        SI_ENTRY(SPBSetDefaultDevice), SI_ENTRY(SPBVersion), SI_ENTRY(SPBVersionTrap), SI_ENTRY(SndRecord),
        SI_ENTRY(SndRecordToFile), SI_ENTRY(SetupAIFFHeader) };
    int i;

    CHECK(SoundInputTable.count == 23);
    for (i = 0; i < 22; i++) {
        CHECK(SoundInputTable.entry[i] == order[i]);
    }
}

static void test_record(void)
{
    static uint8_t buffer[20000];
    SPB spb;
    int32_t ref = 0;
    uint32_t i;
    void *icon = 0;
    uint8_t name[64];
    int16_t status = 0;

    fresh(0);
    CHECK(SPBGetIndexedDevice(1, name, &icon) == noErr && memcmp(name, "\010Built-in", 9) == 0 && icon != 0);
    CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &ref) == noErr && g.open && g.owner == PROGRAM_PROCESS);
    memset(&spb, 0, sizeof spb);
    spb.inRefNum = ref;
    spb.bufferPtr = buffer;
    spb.bufferLength = sizeof buffer;
    CHECK(SPBRecord(&spb, 0) == noErr && spb.count == sizeof buffer && g.rate == 0x56220000u);
    for (i = 0; i < sizeof buffer; i += 4) {
        CHECK(buffer[i + 1] == (uint8_t)((i / 4) >> 8) && buffer[i + 2] == (uint8_t)(i / 4) && buffer[i + 3] == 0x77);
    }
    CHECK(!g.running && g.completions == 0);
    spb.completionRoutine = (void *)&g;
    spb.count = 0;
    spb.milliseconds = 0;  /* the last recording filled it in */
    CHECK(SPBRecord(&spb, 1) == noErr && g.running);
    g.ready = 512;
    CHECK(SPBGetRecordingStatus(ref, &status, 0, 0, 0, 0, 0) == noErr && status == 1);
    g.ready = 100000;
    SoundInputIdle();
    CHECK(g.completions == 1 && spb.error == noErr && spb.count == sizeof buffer);
    spb.count = 4000;
    spb.milliseconds = 0;
    CHECK(SPBRecordToFile(5, &spb, 1) == noErr);
    g.ready = 5000;
    SoundInputIdle();
    CHECK(g.file_bytes == 4000 && g.completions == 2);
    CHECK(SetupAIFFHeader(5, 2, 0x56220000u, 16, siNoCompression, 0, 0) == noErr && g.file_bytes == 4054);
    /* the program ends with the device open and recording */
    CHECK(SPBRecord(&spb, 1) == noErr);
    SoundInput_Term();
    CHECK(!g.open && !g.running && g.owner == 0 && g.live == 0 && g.completions == 2);
    free(*(uint8_t **)icon);
}

/* A program that only waits: nothing of the library is called after SPBRecord; the handler does it all. */
static void test_waiting_program(void)
{
    static uint8_t buffer[8000];
    SPB spb;
    int32_t ref = 0;
    void *icon = 0;
    uint8_t name[64];
    uint32_t live, arrived;

    fresh(0);
    CHECK(SPBGetIndexedDevice(1, name, &icon) == noErr);
    CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &ref) == noErr);
    CHECK(g.registered == 0 && g.notices == 0);
    memset(&spb, 0, sizeof spb);
    spb.inRefNum = ref;
    spb.bufferPtr = buffer;
    spb.bufferLength = sizeof buffer;
    spb.completionRoutine = (void *)&g;
    CHECK(SPBRecord(&spb, 1) == noErr);
    CHECK(g.registered == 1 && g.types == 1 && g.notices == 1);
    CHECK(g.blocks == 2 && g.seen == 1); /* a new registration: nothing of an earlier one is waited for */
    CHECK(g.notify.queue == 77 && g.notify.p1 == (uint32_t)(uintptr_t)s_message && g.notify.p2 == 33);
    CHECK(s_message->type == 9);
    live = g.live;
    g.ready = 512;
    arrive();
    CHECK(g.completions == 0 && g.seen == 2); /* told once that it arrived, however many reads follow */
    g.ready = 100000;
    g.interrupt_in_completion = 1;
    arrive();
    CHECK(g.completions == 1 && spb.error == noErr && spb.count == sizeof buffer);
    CHECK(g.restores == 1 && g_saved == 1 && s_busy == 0 && !s_deferred);
    CHECK(g.live == live); /* nothing is allocated at interrupt time */
    g.interrupt_in_completion = 0;

    /* samples that come while the program is inside a call wait until it leaves */
    spb.count = 0;
    spb.milliseconds = 0;
    CHECK(SPBRecord(&spb, 1) == noErr && g.registered == 1 && g.notices == 2 && g.blocks == 2);
    s_busy = 1;
    g.ready = 100000;
    arrive();
    CHECK(s_deferred && g.completions == 1 && s_servicing == 0);
    s_busy = 0;
    arrived = s_arrived;
    (void)enter();
    CHECK(leave(noErr) == noErr);
    CHECK(!s_deferred && g.completions == 2 && s_busy == 0);
    CHECK(s_arrived == arrived && s_told == s_arrived); /* catching up is not a message */

    /* a handler on another task is in the core: the call waits for it */
    s_servicing = 44;
    g.handler_leaves = 3;
    (void)enter();
    CHECK(g.handler_leaves == 0 && s_servicing == 0 && s_busy == 1);
    CHECK(leave(noErr) == noErr && s_busy == 0);
    /* a call from a routine the handler runs is on its task: not counted, not made to wait, no catching up */
    s_servicing = 33;
    s_deferred = 1;
    (void)enter();
    CHECK(s_busy == 0);
    CHECK(leave(noErr) == noErr && s_deferred && s_busy == 0);
    s_servicing = 0;
    s_deferred = 0;

    SoundInput_Term();
    CHECK(g.unregistered == 1 && !g.open && g.blocks == 2); /* the queue keeps them */
    free(*(uint8_t **)icon);

    /* no blocks: no address is given, so no message can find the queue without one */
    fresh(0);
    g.refuse_blocks = 1;
    CHECK(SPBGetIndexedDevice(1, name, &icon) == noErr);
    CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &ref) == noErr);
    spb.inRefNum = ref;
    spb.count = 0;
    spb.milliseconds = 0;
    CHECK(SPBRecord(&spb, 1) == noErr && g.notices == 0 && g.blocks == 0);
    SoundInput_Term();
    free(*(uint8_t **)icon);
}

/* A recording left under way by a program that is gone: before the handler runs, while the handler waits for
 * the driver, inside the program's own interrupt routine, and with nothing to move. Nothing of the program is
 * written or called afterwards, and the input is free. */
static void test_gone_program(void)
{
    static uint8_t buffer[8000], untouched[8000];
    SPB spb, before;
    int32_t ref = 0, second = 0;
    void *icon = 0;
    uint8_t name[64];
    int moment;

    for (moment = 0; moment < 5; moment++) {
        fresh(0);
        CHECK(SPBGetIndexedDevice(1, name, &icon) == noErr);
        CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &ref) == noErr);
        memset(&spb, 0, sizeof spb);
        memset(buffer, 0xEE, sizeof buffer);
        memset(untouched, 0xEE, sizeof untouched);
        spb.inRefNum = ref;
        spb.bufferPtr = buffer;
        spb.bufferLength = moment == 4 ? 4000u : (uint32_t)sizeof buffer; /* 4: the chunk it ends in is the last */
        spb.completionRoutine = (void *)&g;
        spb.interruptRoutine = (void *)&g_saved_routine;
        CHECK(SPBRecord(&spb, 1) == noErr && g.running);
        before = spb;
        g.program = 2000; /* another program is on the processor when the handler runs */
        if (moment == 0) {
            g.dead = 1000;
        } else if (moment == 1) {
            g.die_on_read = 1;
            g.program = 1000;
        } else if (moment == 2 || moment == 4) {
            g.die_in_interrupt = 1;
            g.program = 1000;
        }
        g.ready = moment == 3 ? 0 : 100000; /* 3: gone, and nothing to move */
        if (moment == 3) {
            g.dead = 1000;
        }
        arrive();
        CHECK(!g.open && !g.running && g.owner == 0 && g.stops == 1 && g.closes == 1);
        CHECK(g.completions == 0 && memcmp(&spb, &before, sizeof spb) == 0);
        if (moment == 2 || moment == 4) {
            CHECK(g.interrupts == 1); /* the one during which it ended */
        } else {
            CHECK(g.interrupts == 0 && memcmp(buffer, untouched, sizeof buffer) == 0);
        }
        CHECK(!s_core.ref[0].used && s_reply == 0);
        g.die_on_read = g.die_in_interrupt = 0;
        g.program = 2000;
        CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &second) == noErr && g.open && second != ref);
        CHECK(SPBCloseDevice(second) == noErr);
        SoundInput_Term();
        free(*(uint8_t **)icon);
    }

    /* left open and idle: the next program's 'open' cleans up first */
    fresh(0);
    CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &ref) == noErr);
    g.program = 2000;
    CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &second) == permErr); /* the first still runs */
    g.dead = 1000;
    CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &second) == noErr && g.closes == 1);
    SoundInput_Term();
}

/* The queue's owner taking a message off the queue: it reads the type from the block the message points at,
 * and calls the handler registered for it. 0: there is none. */
static int deliver(const void *block)
{
    CHECK(((const SIMessage *)block)->type == 9);
    if (g.handler == 0) {
        return 0;
    }
    g.task = HANDLER_TASK;
    g.handler((void *)(uintptr_t)block, 0);
    g.task = PROGRAM_TASK;
    return 1;
}

/* The library is closed with a message on the queue: delivered before that, or after. */
static void test_close_with_message(void)
{
    static uint8_t buffer[8000];
    const void *message;
    SPB spb;
    int32_t ref = 0;
    int after;

    for (after = 0; after < 2; after++) {
        fresh(0);
        g_system_disposed = 0;
        CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &ref) == noErr);
        memset(&spb, 0, sizeof spb);
        spb.inRefNum = ref;
        spb.bufferPtr = buffer;
        spb.bufferLength = sizeof buffer;
        CHECK(SPBRecord(&spb, 1) == noErr);
        message = (const void *)s_message; /* p1 holds only its low 32 bits on a 64-bit host */
        CHECK(g.notify.p1 == (uint32_t)(uintptr_t)message);
        CHECK(g_systems != 0 && message == g_system[g_systems - 1u]); /* not in the library's own data */
        g.ready = 512;
        if (!after) {
            CHECK(deliver(message) == 1);
            SoundInput_Term();
        } else {
            SoundInput_Term();
            CHECK(deliver(message) == 0);
        }
        CHECK(g_system_disposed == 0 && g.blocks == 2 && g.unregistered == 1 && !g.open);
        /* opened and recording again in the same program: nothing is made twice */
        CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &ref) == noErr);
        spb.inRefNum = ref;
        spb.count = 0;
        spb.milliseconds = 0;
        CHECK(SPBRecord(&spb, 1) == noErr && g.blocks == 2 && g.registered == 2);
        CHECK(g.notify.p1 == (uint32_t)(uintptr_t)message);
        SoundInput_Term();
    }
}

/* RecTest's calls, in its order (build/rec_work/test/gen_rec.py), with the message arriving on the handler's
 * task between them. */
#define ONE_SECOND 88200u

static void rec_spb(SPB *spb, int32_t ref, uint8_t *buffer)
{
    memset(spb, 0, sizeof *spb);
    spb->inRefNum = ref;
    spb->count = ONE_SECOND;
    spb->bufferLength = ONE_SECOND;
    spb->bufferPtr = buffer;
    spb->completionRoutine = (void *)&g;
}

/* One tick: the DMA delivers, and the driver's message comes when there is something to say. */
static void tick(void)
{
    g.ticks++;
    if (g.running && !g.silent) {
        g.ready += 368;
    }
    if (g.handler != 0 && g.notify_queue_at_driver != 0 && g.running && g.ticks % 3u == 0) {
        arrive();
    }
}

static void wait_for_completion(uint32_t before)
{
    int i;

    for (i = 0; i < 300 && g.completions == before; i++) {
        tick();
    }
}

static void rectest(int silent, int handler_cannot_send)
{
    static uint8_t buffer[ONE_SECOND];
    SPB spb;
    int32_t ref = 0, value = 1000;
    void *icon = 0;
    uint8_t name[64];
    int16_t status = 0, expected = (int16_t)(silent ? siInputDeviceErr : noErr);
    int16_t two = 2, sixteen = 16;
    uint32_t rate = 0x56220000u, i, done;

    fresh(0);
    g.silent = silent;
    g.handler_cannot_send = handler_cannot_send;
    CHECK(SPBGetIndexedDevice(1, name, &icon) == noErr);
    CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &ref) == noErr);
    CHECK(SPBSetDeviceInfo(ref, siNumberChannels, &two) == noErr);
    CHECK(SPBSetDeviceInfo(ref, siSampleSize, &sixteen) == noErr);
    CHECK(SPBSetDeviceInfo(ref, siSampleRate, &rate) == noErr);
    CHECK(SPBMillisecondsToBytes(ref, &value) == noErr && value == (int32_t)ONE_SECOND);

    /* synchronous */
    rec_spb(&spb, ref, buffer);
    spb.completionRoutine = 0;
    CHECK(SPBRecord(&spb, 0) == expected && spb.error == expected);
    CHECK(spb.count == (silent ? 0u : ONE_SECOND) && !g.running);

    /* asynchronous, the program only waits */
    rec_spb(&spb, ref, buffer);
    CHECK(SPBRecord(&spb, 1) == noErr && spb.error == 1);
    CHECK(SPBGetRecordingStatus(ref, &status, 0, 0, 0, 0, 0) == noErr && status == 1);
    CHECK(SPBPauseRecording(ref) == noErr);
    CHECK(SPBGetRecordingStatus(ref, &status, 0, 0, 0, 0, 0) == noErr && status == 1);
    CHECK(SPBResumeRecording(ref) == noErr);
    done = g.completions;
    wait_for_completion(done);
    if (handler_cannot_send) {
        /* the handler's requests all fail: it ends the recording once nothing has come for too long, its STOP
         * does not arrive either, and the program's next call sends it again */
        CHECK(g.completions == done + 1u && spb.error == siInputDeviceErr && g.running);
        CHECK(SPBStopRecording(ref) == noErr && spb.error == siInputDeviceErr);
    } else {
        /* a silent input without a driver task in this fake: the look at 3 s still ends it */
        CHECK(g.completions == done + 1u && spb.error == expected && spb.count == (silent ? 0u : ONE_SECOND));
        CHECK(SPBStopRecording(ref) == noErr && spb.error == expected);
    }
    CHECK(!g.running);

    /* asynchronous, the program asks for the status */
    rec_spb(&spb, ref, buffer);
    done = g.completions;
    CHECK(SPBRecord(&spb, 1) == noErr);
    CHECK(SPBPauseRecording(ref) == noErr && SPBResumeRecording(ref) == noErr);
    for (i = 0; i < 600; i++) {
        tick();
        CHECK(SPBGetRecordingStatus(ref, &status, 0, 0, 0, 0, 0) == noErr);
        if (status != 1) {
            break;
        }
        g.interrupt_in_read = i == 5; /* and once while a call is inside */
    }
    CHECK(status == expected && spb.error == expected && g.completions == done + 1u);
    CHECK(spb.count == (silent ? 0u : ONE_SECOND) && !g.running);

    /* stop in the middle */
    rec_spb(&spb, ref, buffer);
    done = g.completions;
    CHECK(SPBRecord(&spb, 1) == noErr);
    CHECK(SPBGetRecordingStatus(ref, &status, 0, 0, 0, 0, 0) == noErr && status == 1);
    CHECK(SPBStopRecording(ref) == noErr && spb.error == abortErr && spb.count < ONE_SECOND);
    CHECK(g.completions == done + 1u && !g.running);

    /* close while the program waits, then again */
    rec_spb(&spb, ref, buffer);
    CHECK(SPBRecord(&spb, 1) == noErr);
    CHECK(SPBCloseDevice(ref) == noErr && spb.error == abortErr && !g.running && !g.open && g.owner == 0);
    CHECK(SPBCloseDevice(ref) == siBadRefNum);
    CHECK(SPBOpenDevice(0, siWritePermission, &ref) == noErr && g.owner == PROGRAM_PROCESS);
    CHECK(SPBCloseDevice(ref) == noErr);
    CHECK(s_busy == 0 && s_servicing == 0);
    SoundInput_Term();
    free(*(uint8_t **)icon);
}

static void test_rectest_order(void)
{
    rectest(0, 0);
    rectest(1, 0);
    rectest(0, 1);
}

/* The family server no longer answers (each wait runs out): every call comes back. */
static void test_server_gone(void)
{
    static uint8_t buffer[8000];
    SPB spb;
    int32_t ref = 0;
    int16_t status = 0;

    fresh(0);
    CHECK(SPBOpenDevice((const uint8_t *)"", siWritePermission, &ref) == noErr);
    memset(&spb, 0, sizeof spb);
    spb.inRefNum = ref;
    spb.bufferPtr = buffer;
    spb.bufferLength = sizeof buffer;
    g.server_gone = 1;
    CHECK(SPBRecord(&spb, 0) == siInputDeviceErr && spb.error == siInputDeviceErr && spb.count == 0);
    CHECK(SPBRecord(&spb, 1) == siInputDeviceErr);
    CHECK(SPBGetRecordingStatus(ref, &status, 0, 0, 0, 0, 0) == noErr && status == siInputDeviceErr);
    CHECK(SPBStopRecording(ref) == noErr && SPBCloseDevice(ref) == noErr && s_busy == 0);
    SoundInput_Term();
}

static void test_without_input(void)
{
    int32_t ref = 7;
    SINumVersion v;

    fresh(38);
    CHECK(SPBOpenDevice(0, siWritePermission, &ref) == SI_R1_OPEN_NO_DEVICE && ref == 7);
    CHECK(SPBGetIndexedDevice(1, 0, 0) == siBadSoundInDevice);
    CHECK(SPBCloseDevice(1) == siBadRefNum);
    v = SPBVersion();
    CHECK(v.major == 1 && v.minor_and_bug == 4 && v.stage == 0x80 && v.revision == 0);
    CHECK(SPBVersionTrap() == 0x01048000u);
    CHECK(g.requests == 1); /* the question is asked once */
    SoundInput_Term();
    CHECK(g.requests == 1);
}

/* SndRecord and SndRecordToFile go to the window with what the program gave, and the library does not count the
 * program as being inside one of its calls while the window is up. */
static void test_window_calls(void)
{
    int filter, handle;

    fresh(0);
    memset(&g_window, 0, sizeof g_window);
    CHECK(SndRecord(&filter, 0x00320032u, 0x62657374u, &handle) == -128);
    CHECK(g_window.calls == 1 && g_window.filter == &filter && g_window.handle == &handle);
    CHECK(g_window.corner == 0x00320032u && g_window.quality == 0x62657374u && g_window.busy == 0);
    CHECK(SndRecordToFile(0, 0x00640046u, 0x63642020u, 7) == -51);
    CHECK(g_window.calls == 2 && g_window.filter == 0 && g_window.file == 7 && g_window.busy == 0);
    CHECK(g_window.corner == 0x00640046u && g_window.quality == 0x63642020u && s_busy == 0);
}

/* SoundBundle's 0x1C8F gets the input's three bits where the driver finds an input, and only there. */
static void test_announce(void)
{
    fresh(0);
    g_attributes = 0x1C8F;
    g_gestalt_sets = g_gestalt_fails = 0;
    SoundInputAnnounce();
    CHECK(g_gestalt_sets == 1 && g_attributes == 0x1DBF && !s_ready); /* nothing kept by the question */
    SoundInput_Term();
    fresh(38); /* no input: the pm7100 */
    g_attributes = 0x1C8F;
    SoundInputAnnounce();
    CHECK(g_gestalt_sets == 1 && g_attributes == 0x1C8F);
    SoundInput_Term();
    fresh(0);
    g_gestalt_fails = 1;
    SoundInputAnnounce();
    CHECK(g_gestalt_sets == 1);
    g_gestalt_fails = 0;
    SoundInput_Term();
}

int main(void)
{
    test_announce();
    test_window_calls();
    test_table();
    test_file_from_the_interrupt();
    test_record();
    test_waiting_program();
    test_gone_program();
    test_close_with_message();
    test_rectest_order();
    test_server_gone();
    test_without_input();
    test_file_answers(); /* last: it leaves system heap blocks behind that the tests above count */
    return g_bad;
}

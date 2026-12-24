/*
 * awacs_pdm_input.c - the library "AwacsPDMInput": sound input for the Power Mac 7100, beside D11E4's
 * "AwacsPlugIn". Apple's plug-in stays the one the sound family loads, and its output code is not changed.
 * tools/host/goldenpatch/pdm_input_patch.c gives it a WEAK import of the one routine below and calls it from
 * three places: the end of SoundPlugInInit, the start and the end of SoundPlugInSetInfo. Without this library
 * the slot stays 0, the calls are skipped and the plug-in behaves as before.
 *
 * The registers are amic_input.h's, the recorder and the messages the ones of the 7500 / G3 plug-in. Nothing
 * here has run on a machine; DingusPPC has no AMIC input.
 */
#include <stdint.h>

#include "amic_input.h"
#include "awacs_record_message.h"
#include "awacs_record_task.h"

typedef int32_t OSStatus;

typedef struct {
    uint32_t w[4];
} RegEntryID;

extern void DebugStr(const uint8_t *message);
extern OSStatus RegistryPropertyGet(const void *entry, const char *name, void *value, uint32_t *size);
extern uint8_t *PoolAllocateResident(uint32_t bytes, uint32_t clear);
extern void PoolDeallocate(uint8_t *memory);
extern OSStatus InstallInterruptFunctions(uint32_t set, uint32_t member, void *refCon, void *handler,
                                          void *enabler, void *disabler);
extern OSStatus GetKernelProcessInformation(uint32_t process, uint32_t version, uint32_t *information);
extern void BlockMoveDataUncached(const void *source, void *destination, uint32_t length);
extern void SynchronizeIO(void);

int32_t AwacsPDMInput(uint32_t what, uint32_t a, uint32_t b, uint32_t c, uint32_t toc, uint32_t result);

/* the calls (pdm_input_patch.c) */
enum { kAfterInit = 0, kBeforeSetInfo = 1, kAfterSetInfo = 2 };

static struct {
    volatile uint8_t *registers;
    uint32_t toc;           /* of D11E4's plug-in */
    int ready;
    uint32_t owner;         /* the kernel process that has the input open, or 0 */
} s;
static AwacsRecorder s_rec;
static uint32_t s_reply[(sizeof(SoundRecordReply) + SOUND_RECORD_DATA_BYTES) / 4u];

static const struct { uint8_t n; char text[48]; } msg_setup = { 36, "AwacsPDMInput: input not set up here" };
#ifdef AWACS_PDM_TRACE /* test disks only: says that the plug-in found the library */
static const struct { uint8_t n; char text[32]; } msg_trace = { 27, "AwacsPDMInput: input set up" };
/* where a start or the first look stops, if one does */
static const struct { uint8_t n; char text[32]; } msg_start = { 20, "AwacsPDMInput: start" };
static const struct { uint8_t n; char text[32]; } msg_started = { 22, "AwacsPDMInput: started" };
static const struct { uint8_t n; char text[32]; } msg_read = { 25, "AwacsPDMInput: first read" };
static const struct { uint8_t n; char text[32]; } msg_notify = { 21, "AwacsPDMInput: notify" };
static int s_read_traced;
#define PDM_TRACE(m) DebugStr(&(m).n)

static uint32_t s_answers;

/* What goes back for a 'read': count, result, the sender's room, the size of the reply. */
static void trace_answer(int32_t err, const uint32_t *control)
{
    static const char digit[] = "0123456789ABCDEF";
    uint32_t value[4], i, j;
    static uint8_t text[64] = "\0AwacsPDMInput: answer";
    uint8_t *at;

    s_answers++;
    if (s_answers > 3u && (s_answers & 15u) != 0 && err == 0) {
        return;
    }
    value[0] = s_answers;
    value[1] = (uint32_t)err;
    value[2] = control[10];
    value[3] = control[27];
    at = text + 22;
    for (i = 0; i < 4u; i++) {
        *at++ = ' ';
        for (j = 0; j < 8u; j++) {
            *at++ = (uint8_t)digit[(value[i] >> (28u - 4u * j)) & 15u];
        }
    }
    text[0] = (uint8_t)(at - text - 1);
    DebugStr(text);
}
#else
#define PDM_TRACE(m) ((void)0)
#endif

/* ---- amic_input.h's way to the machine ------------------------------------------------------------- */
static uint32_t amic_hw_read(uint32_t offset)
{
    return s.registers[offset];
}

static void amic_hw_write(uint32_t offset, uint32_t value)
{
    s.registers[offset] = (uint8_t)value;
    SynchronizeIO();
}

/*
 * The sources are enabled in the AMIC itself: bits 3 and 2 of +0x14, which amic_input.h writes when a
 * recording starts and stops. Nothing is asked of the interrupt services here.
 *
 * NEVER CALL THE BOARD'S OWN ENABLER OR DISABLER ON THIS MACHINE. D11E4's PDM motherboard gives the AMIC
 * sources "disable" = DisableInterrupts(), which raises the PROCESSOR'S interrupt mask and leaves it
 * raised ("enable" is RestoreInterrupts). Calling it from the sound family's task broke that task's
 * ReplyToMessage and ReceiveMessageSync, the server left its loop and no program's wait ended. D11E4's own
 * sound plug-in installs its own pair instead, and so does this library (set_up).
 */
static void amic_hw_interrupt(int on)
{
    if (!on) {
        amic_hw_write(AMIC_IN_DMA, 0); /* a 0 in bits 7, 6 clears no flag */
    }
}

/* D11E4's plug-in keeps the codec's registers as it last wrote them; the pointer to them is 16 bytes below
 * its TOC, and register 1 is the second halfword (read from its MuteSpeaker). */
static uint32_t amic_hw_output_register(void)
{
    const uint16_t *shadow = *(const uint16_t *const *)(uintptr_t)(s.toc - 16u);

    return shadow[1];
}

static uint8_t *rec_hw_alloc(uint32_t bytes)
{
    return PoolAllocateResident(bytes, 1);
}

static void rec_hw_free(uint8_t *memory)
{
    PoolDeallocate(memory);
}

static void rec_hw_copy(const uint8_t *from, uint8_t *to, uint32_t bytes)
{
    BlockMoveDataUncached(from, to, bytes);
}

static void rec_hw_barrier(void)
{
    SynchronizeIO();
}

/* ---- interrupt ------------------------------------------------------------------------------------- */
static int32_t InputISR(uint32_t set, uint32_t member, void *refCon, uint32_t count)
{
    (void)set;
    (void)member;
    (void)refCon;
    (void)count;
    amic_input_isr();
    return 0;
}

/* Our enabler and disabler of one source; refCon is its enable bit in +0x14. Flags are written back as 0,
 * which leaves them.
 *
 * WHICH BIT GOES WITH WHICH BUFFER IS NOT PROVEN for the input register: 0x04 with buffer 0 (flag 0x40),
 * 0x08 with buffer 1 (flag 0x80) is taken by symmetry from the OUTPUT register +0x18, where D11E4's
 * AwacsPlugIn pairs them so (SoundOutEnableInterrupts, SoundOutISR) and DingusPPC's model does too.
 * A recording does not depend on it: amic_input.h enables both bits at once. */
static void InputEnable(uint32_t set, uint32_t member, void *refCon)
{
    (void)set;
    (void)member;
    amic_hw_write(AMIC_IN_DMA, (amic_hw_read(AMIC_IN_DMA) & AMIC_ENABLES) | (uint32_t)(uintptr_t)refCon);
}

static int32_t InputDisable(uint32_t set, uint32_t member, void *refCon)
{
    uint32_t enables = amic_hw_read(AMIC_IN_DMA) & AMIC_ENABLES, bit = (uint32_t)(uintptr_t)refCon;

    (void)set;
    (void)member;
    amic_hw_write(AMIC_IN_DMA, enables & ~bit);
    return (enables & bit) != 0; /* InterruptSourceState: was it enabled */
}

/* in data, so that the pointers are transition vectors */
static void *volatile s_isr = (void *)InputISR;
static void *volatile s_enable = (void *)InputEnable;
static void *volatile s_disable = (void *)InputDisable;

/* ---- messages -------------------------------------------------------------------------------------- */
static void write_levels(const SoundRecordLevels *levels)
{
    amic_input_levels(levels->source, levels->gain_left, levels->gain_right);
    rec_set_thru(&s_rec, levels->thru != 0);
}

static int32_t rec_msg_request(uint32_t selector, void *parameter, uint32_t size)
{
    if (!s.ready) {
        return REC_MSG_DEVICE;
    }
    switch (selector) {
    case SOUND_RECORD_PROBE:
        return 0;
    case SOUND_RECORD_OPEN:
        return amic_input_open() ? 0 : -108;
    case SOUND_RECORD_CLOSE:
        amic_input_close();
        return 0;
    case SOUND_RECORD_START: {
        const SoundRecordStart *start = parameter;

        if (start == 0 || size < sizeof(SoundRecordStart)) {
            return REC_MSG_PARAM;
        }
        if (s_rec.ring == 0) {
            return REC_MSG_DEVICE;
        }
        if (s_rec.running) {
            return AMIC_BUSY;
        }
        PDM_TRACE(msg_start);
#ifdef AWACS_PDM_SLOW /* test disks only: answers 'start' after the sender's 2 s wait has ended */
        {
            uint32_t value = 0;

            (void)WaitForEvents(s_wake_group, 5000, 0x80000000u, REC_TASK_ANY_CLEAR, &value);
        }
#endif
#ifdef AWACS_PDM_NO_HW /* test disks only: the messages and the task, no register touched */
        return 0;
#endif
        write_levels(&start->levels); /* Apple sends register 0 before it starts */
        {
            int32_t started = amic_input_start(start->rate);

            PDM_TRACE(msg_started);
#ifdef AWACS_PDM_TRACE
            s_read_traced = 0;
#endif
            return started;
        }
    }
    case SOUND_RECORD_STOP:
        amic_input_stop();
        return 0;
    case SOUND_RECORD_READ: {
        SoundRecordRead *read = parameter;

        if (read == 0 || size < sizeof(SoundRecordRead)) {
            return REC_MSG_PARAM;
        }
#ifdef AWACS_PDM_TRACE
        if (!s_read_traced) {
            s_read_traced = 1;
            PDM_TRACE(msg_read);
        }
#endif
        read->got = rec_read(&s_rec, read->buffer, read->capacity);
        if (read->seen != 0) {
            rec_notify_seen(&s_rec);
        }
        read->dropped = s_rec.dropped;
        read->stalls = s_rec.stalls;
        return s_rec.ring != 0 ? 0 : REC_MSG_DEVICE;
    }
    case SOUND_RECORD_NOTIFY: {
        const SoundRecordNotify *notify = parameter;

        if (notify == 0 || size < sizeof(SoundRecordNotify)) {
            return REC_MSG_PARAM;
        }
        PDM_TRACE(msg_notify);
        if (notify->seen != 0) {
            rec_notify_seen(&s_rec);
        }
        if (notify->queue != 0 && !s_wake_ready) {
            return -108; /* no task to post with: the program's own calls still move the recording on */
        }
        rec_set_notify(&s_rec, notify->queue, notify->p1, notify->p2);
        return 0;
    }
    case SOUND_RECORD_LEVELS:
        if (parameter == 0 || size < sizeof(SoundRecordLevels)) {
            return REC_MSG_PARAM;
        }
        write_levels(parameter);
        return 0;
    default:
        return -231; /* siUnknownInfoType */
    }
}

static int rec_msg_alive(uint32_t process)
{
    uint32_t information[8]; /* KernelProcessInformation, version 1 */

    return GetKernelProcessInformation(process, 1, information) == 0;
}

/* ---- set-up ---------------------------------------------------------------------------------------- */
static void set_up(const RegEntryID *entry)
{
    uint32_t address[5], ist[18], size = sizeof address, i, at;

    if (RegistryPropertyGet(entry, "AAPL,address", address, &size) != 0) {
        return;
    }
    size = sizeof ist;
    if (RegistryPropertyGet(entry, "driver-ist", ist, &size) != 0) {
        return;
    }
    s.registers = (volatile uint8_t *)(uintptr_t)address[0];
    for (i = 0; i < 2u; i++) {
        at = i == 0 ? 2u : 0u; /* entry 1 is buffer 0, entry 0 is buffer 1 */
        if (InstallInterruptFunctions(ist[at], ist[at + 1u], (void *)(uintptr_t)(i == 0 ? 0x04u : 0x08u),
                                      s_isr, s_enable, s_disable) != 0) {
            return;
        }
    }
    amic_input_init(&s_rec, (uint8_t *)(uintptr_t)address[1], (uint8_t *)(uintptr_t)address[2]);
    s.ready = 1;
}

/*
 * what 0: after SoundPlugInInit; a = the registry entry.
 * what 1: before SoundPlugInSetInfo; a = selector, b = info, c = third argument. Returns 0 to let D11E4's
 *         code run, or the result it is to return instead.
 * what 2: after it; result = what D11E4's code returns. Returns the result to give back.
 * toc: D11E4's plug-in's.
 */
int32_t AwacsPDMInput(uint32_t what, uint32_t a, uint32_t b, uint32_t c, uint32_t toc, uint32_t result)
{
    const uint32_t *word = (const uint32_t *)(uintptr_t)b;
    int32_t err;

    s.toc = toc;
    if (what == kAfterInit) {
        set_up((const RegEntryID *)(uintptr_t)a);
        if (!s.ready) {
            DebugStr(&msg_setup.n);
        }
#ifdef AWACS_PDM_TRACE
        if (s.ready) {
            DebugStr(&msg_trace.n);
        }
#endif
        return 0;
    }
    if (what == kBeforeSetInfo) {
        /* one clock: the output may not change the rate under a recording */
        if (a == 0x73726174u /* 'srat' */ && s.ready && word != 0 && !amic_output_rate_allowed(word[0])) {
            return AMIC_BAD_RATE;
        }
        return 0;
    }
    if (word != 0 && c != 0 && rec_msg_is_request(a, word)) {
        err = rec_task_deliver(&s_rec, &s.owner, word - 2, (uint32_t *)(uintptr_t)c, s_reply);
#ifdef AWACS_PDM_TRACE
        if (a == SOUND_RECORD_READ) {
            trace_answer(err, (const uint32_t *)(uintptr_t)c);
        }
#endif
    } else {
        err = (int32_t)result;
    }
    /* D11E4's code may have written register 1 without our bits; and this is where the speaker is looked at
     * again while play through is on */
    if (s.ready && s_rec.thru) {
        amic_write_mutes();
    }
    return err;
}

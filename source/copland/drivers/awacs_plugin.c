/* ---------------------------------------------------------------------------------------------------
 * awacs_plugin.c - sound plug-in for the AWACS / Screamer codec behind Grand Central and Heathrow
 * (Power Mac 7500, Beige G3). Replaces D11E4's "AwacsGCPlugIn": the same five exports and the same driver
 * description, so the sound family finds and calls it as before. Freestanding C99.
 *
 * Initialisation, data output and the three interrupt handlers behave as D11E4's (buffers, DMA channels,
 * interrupt sets, call order). DEVIATION from D11E4:
 *   - D11E4 never writes the codec's mute and volume registers, so the Beige G3, whose firmware leaves
 *     both outputs muted, is silent. Here Init unmutes and sets both outputs to attenuation 2 (-3 dB),
 *     which is what D11E4's Power Mac 7100 driver writes for full volume;
 *   - SoundPlugInSetInfo (a debugger stop in D11E4) answers the selectors that D11E4's Power Mac 7100
 *     driver answers (and 'crat', see there), and SoundPlugInGetInfo returns the kept volume and mute;
 *   - a failed initialisation step is reported and ends the initialisation with its error;
 *   - SoundPlugInPlayData refuses more bytes than one buffer holds (paramErr);
 *   - SoundPlugInSetInfo also takes the sound input requests (sound_input_driver.h) and records through the
 *     input DMA channel. D11E4 opens the channel and installs its handler but never records; the handler is
 *     a debugger stop there.
 * Byte and halfword selectors read the first byte or halfword at the pointer, like the 7100 driver.
 * ------------------------------------------------------------------------------------------------- */
#include <stddef.h>
#include <stdint.h>

#include "awacs_codec.h"
#include "awacs_record.h"
#include "awacs_record_message.h"
#include "awacs_record_task.h"
#include "sound_input_driver.h"

typedef int32_t OSStatus;

/* ---- D11E4 libraries ------------------------------------------------------------------------------ */
typedef struct {
    uint32_t w[4];
} RegEntryID;

typedef struct {
    uint32_t set, member;
} InterruptMember;

typedef struct {   /* IOPreparationTable, the fields D11E4's plug-in fills */
    uint32_t options, state, preparationID, addressSpace, granularity, firstPrepared, lengthPrepared,
             mappingEntryCount, logicalMapping, physicalMapping, rangeBase, rangeLength;
} IOPreparation;

extern void DebugStr(const uint8_t *message);
extern OSStatus RegistryPropertyGet(const void *entry, const char *name, void *value, uint32_t *size);
/* 'commands' receives the address of the channel's command list, 'physical' its physical address; both may be 0 */
extern OSStatus OpenDBDMAChannel(uint32_t registers, uint32_t *channel, uint32_t entries, uint32_t *commands,
                                 uint32_t *physical);
extern void SetBufferedDBDMAPhysicalAddress(uint32_t channel, uint32_t input, uint32_t physical, uint32_t length);
extern uint8_t *PoolAllocateResident(uint32_t bytes, uint32_t clear);
extern void PoolDeallocate(uint8_t *memory);
extern void EnableBufferedDMABuffer(uint32_t channel, uint32_t index);
extern void StopDBDMA(uint32_t channel);
extern OSStatus InstallInterruptFunctions(uint32_t set, uint32_t member, void *refCon, void *handler,
                                          void *enabler, void *disabler);
extern OSStatus GetInterruptFunctions(uint32_t set, uint32_t member, void **refCon, void **handler,
                                      void **enabler, void **disabler);
extern uint32_t CurrentKernelProcessID(void);
extern uint32_t CurrentAddressSpaceID(void);
extern OSStatus GetKernelProcessInformation(uint32_t process, uint32_t version, uint32_t *information);
/* the last two arguments are passed on the stack (manifest import_stack_words) */
extern OSStatus CreateArea(uint32_t process, uint32_t a2, uint32_t a3, uint32_t length, uint32_t a5, uint32_t a6,
                           uint32_t a7, uint32_t options, uint32_t *base, uint32_t *area);
extern OSStatus PrepareMemoryForIO(IOPreparation *table);
extern void BlockMoveDataUncached(const void *source, void *destination, uint32_t length);
extern void BlockZeroUncached(void *destination, uint32_t length);
extern void SynchronizeIO(void);
extern OSStatus SoundFamilyDataPlayed(void *refCon);

enum {
    kBadRate = -225,     /* siInvalidSampleRate */
    kBadSize = -226,     /* siInvalidSampleSize */
    kBadChannels = -201, /* notEnoughHardware */
    kParamErr = -50,
    kMemFull = -108,
    kBusy = -227,        /* siDeviceBusyErr */
    kBadDevice = -230,   /* siInputDeviceErr */
    kUnknownInfo = -231, /* siUnknownInfoType */
    kBufferBytes = AWACS_PLAY_BYTES,
    kSampleRate22 = 0x56220000u >> 16,
};

/* ---- state ---------------------------------------------------------------------------------------- */
static volatile uint32_t *s_codec;       /* +0 sound control, +4 words = codec control (both little-endian) */
static uint32_t s_control_shadow;
static RegEntryID s_entry;
static void *s_refCon;
static uint32_t s_address[5];
static uint32_t s_out_channel, s_in_channel, s_area;
static uint8_t *s_out_buffer[2], *s_in_buffer[2];
static uint32_t s_out_physical[2], s_in_physical[2];
static IOPreparation s_io;
static InterruptMember s_out_int, s_in_int, s_dev_int;
static void *s_handler[3], *s_enabler[3], *s_disabler[3];
static int32_t s_pending, s_played, s_queued;
static uint32_t s_index;

static uint32_t s_hp_volume = 0x01000100u, s_spk_volume = 0x01000100u;
static uint32_t s_hp_mute, s_spk_mute;
static uint32_t s_rate = 0x56220000u;
static uint32_t s_info;
static AwacsRecorder s_rec;
static uint32_t s_in_commands;
static uint32_t s_rate_before; /* the output's rate, put back when recording ends */
static uint32_t s_rec_owner;   /* the kernel process that has the input open, or 0 */
static uint32_t s_rec_reply[(sizeof(SoundRecordReply) + SOUND_RECORD_DATA_BYTES) / 4u];

/* ---- messages (Pascal strings) -------------------------------------------------------------------- */
#define PSTR(name, text)                                                                                     \
    static const struct { uint8_t n; char s[sizeof(text)]; } name = { sizeof(text) - 1u, text }
#define REPORT(name) DebugStr(&name.n)
PSTR(msg_address, "AwacsGC plug-in: no AAPL,address");
PSTR(msg_dma, "AwacsGC plug-in: DBDMA channel not opened");
PSTR(msg_buffers, "AwacsGC plug-in: DMA buffers not allocated");
PSTR(msg_interrupts, "AwacsGC plug-in: interrupt handlers not installed");
PSTR(msg_overrun, "AwacsGC plug-in: more than two output buffers queued");
PSTR(msg_played, "AwacsGC plug-in: SoundFamilyDataPlayed failed");
PSTR(msg_dev, "AwacsGC plug-in: unexpected codec interrupt");

/* ---- call through a transition vector (the enabler and disabler come from the interrupt services) -- */
extern void awacs_call(uint32_t set, uint32_t member, void *refCon, const void *tvector);
__asm__("\t.section \".text\"\n"
        "\t.align 2\n"
        "\t.globl awacs_call\n"
        "\t.type awacs_call,@function\n"
        "awacs_call:\n"
        "\tstwu 1,-64(1)\n"
        "\tmflr 0\n"
        "\tstw 0,60(1)\n"
        "\tstw 2,20(1)\n"
        "\tlwz 0,0(6)\n"
        "\tmtctr 0\n"
        "\tlwz 2,4(6)\n"
        "\tbctrl\n"
        "\tlwz 2,20(1)\n"
        "\tlwz 0,60(1)\n"
        "\tmtlr 0\n"
        "\taddi 1,1,64\n"
        "\tblr\n"
        "\t.size awacs_call,.-awacs_call\n");

/* ---- registers ------------------------------------------------------------------------------------ */
static uint32_t swap32(uint32_t v)
{
    return (v >> 24) | ((v >> 8) & 0xFF00u) | ((v << 8) & 0xFF0000u) | (v << 24);
}

static void write_control(uint32_t value)
{
    s_codec[0] = value;
    SynchronizeIO();
    s_control_shadow = value;
}

/* The constants below are big-endian words as stored; the register is little-endian. */
static OSStatus set_sample_rate(uint32_t rate)
{
    static const uint16_t rates[8] = { 44100, 29400, 22050, 17640, 14700, 11025, 8820, 7350 };
    uint32_t i;

    for (i = 0; i < 8u; i++) {
        if (rate == (uint32_t)rates[i] << 16) {
            write_control((s_codec[0] & ~0x001F0000u) | (i << 16));
            s_rate = rate;
            return 0;
        }
    }
    return kParamErr;
}

/* One codec register. Bit 24 of the codec control register is set while a command is on its way; the wait
 * is bounded, so a codec that does not answer costs a few milliseconds and never stops the machine. */
static void write_codec(uint32_t reg, uint32_t value)
{
    volatile uint32_t *codec = s_codec + 4;
    uint32_t i;

    for (i = 0; i < 20000u && (swap32(*codec) & 0x01000000u) != 0; i++) {
        SynchronizeIO();
    }
    *codec = swap32((reg << 12) | (value & 0xFFFu));
    SynchronizeIO();
}

/* Register 1: the mutes, and play through (kept by the recorder). */
static void write_mutes(void)
{
    uint32_t r = awacs_mute_register(s_hp_volume, s_spk_volume, (int)s_hp_mute, (int)s_spk_mute);

    if (s_rec.thru) {
        r |= AWACS_LOOP_THROUGH;
    }
    if (awacs_feedback_mute(AWACS_FEEDBACK_DBDMA, s_rec.thru, 0)) {
        r |= AWACS_MUTE_SPEAKER;
    }
    write_codec(1, r);
}

static void write_volumes(void)
{
    write_codec(2, awacs_volume_register(s_hp_volume));
    write_codec(4, awacs_volume_register(s_spk_volume));
    write_mutes();
}

static void rec_hw_thru(void)
{
    write_mutes();
}

/* ---- interrupt handlers --------------------------------------------------------------------------- */
static void disable(int which, const InterruptMember *m)
{
    awacs_call(m->set, m->member, 0, s_disabler[which]);
}

static int32_t SoundOutISR(uint32_t set, uint32_t member, void *refCon, uint32_t count)
{
    (void)set;
    (void)member;
    (void)refCon;
    (void)count;
    s_pending--;
    s_played++;
    if (SoundFamilyDataPlayed(s_refCon) != 0) {
        REPORT(msg_played);
    }
    if (s_pending == 0) {
        s_index = 0;
        disable(0, &s_out_int);
        StopDBDMA(s_out_channel);
    }
    return 0;
}

/* The recording logic's way to the machine (awacs_record.h). */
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

static void rec_hw_program(uint32_t physical, uint32_t bytes)
{
    SetBufferedDBDMAPhysicalAddress(s_in_channel, 1, physical, bytes);
}

static void rec_hw_enable(uint32_t index)
{
    EnableBufferedDMABuffer(s_in_channel, index);
}

static void rec_hw_stop(void)
{
    StopDBDMA(s_in_channel);
}

static void rec_hw_interrupt(int on)
{
    awacs_call(s_in_int.set, s_in_int.member, 0, on ? s_enabler[1] : s_disabler[1]);
}

/* A late interrupt after a stop finds nothing to do. */
static int32_t SoundInISR(uint32_t set, uint32_t member, void *refCon, uint32_t count)
{
    (void)set;
    (void)member;
    (void)refCon;
    (void)count;
    rec_isr(&s_rec);
    return 0;
}

static int32_t AwacsISR(uint32_t set, uint32_t member, void *refCon, uint32_t count)
{
    (void)set;
    (void)member;
    (void)refCon;
    (void)count;
    REPORT(msg_dev);
    return 0;
}

/* in data, so that each pointer is a transition vector */
static void *volatile s_isr[3] = { (void *)SoundOutISR, (void *)SoundInISR, (void *)AwacsISR };

/* ---- initialisation ------------------------------------------------------------------------------- */
static OSStatus allocate_buffers(void)
{
    uint32_t base = 0, logical[4], physical[4];
    OSStatus err;

    err = CreateArea(CurrentKernelProcessID(), 0, 0, 4u * kBufferBytes, 0, 2, 1, 0x32, &base, &s_area);
    if (err != 0) {
        return err;
    }
    s_io.options = 2;
    s_io.addressSpace = CurrentAddressSpaceID();
    s_io.granularity = 0;
    s_io.firstPrepared = 0;
    s_io.mappingEntryCount = 4;
    s_io.logicalMapping = (uint32_t)(uintptr_t)logical;
    s_io.physicalMapping = (uint32_t)(uintptr_t)physical;
    s_io.rangeBase = base;
    s_io.rangeLength = 4u * kBufferBytes;
    err = PrepareMemoryForIO(&s_io);
    if (err != 0) {
        return err;
    }
    __asm__ volatile("" : : "r"(logical), "r"(physical) : "memory");   /* filled by the call */
    s_out_buffer[0] = (uint8_t *)(uintptr_t)logical[0];
    s_out_physical[0] = physical[0];
    s_out_buffer[1] = (uint8_t *)(uintptr_t)logical[1];
    s_out_physical[1] = physical[1];
    s_in_buffer[0] = (uint8_t *)(uintptr_t)logical[2];
    s_in_physical[0] = physical[2];
    s_in_buffer[1] = (uint8_t *)(uintptr_t)logical[3];
    s_in_physical[1] = physical[3];
    return 0;
}

static OSStatus install_handler(int which, InterruptMember *m, const uint32_t *ist)
{
    void *refCon = 0;
    OSStatus err;

    m->set = ist[0];
    m->member = ist[1];
    err = InstallInterruptFunctions(m->set, m->member, 0, s_isr[which], 0, 0);
    if (err != 0) {
        return err;
    }
    return GetInterruptFunctions(m->set, m->member, &refCon, &s_handler[which], &s_enabler[which],
                                 &s_disabler[which]);
}

static OSStatus install_handlers(const void *entry)
{
    uint32_t ist[18];
    uint32_t size = sizeof ist;
    OSStatus err;

    err = RegistryPropertyGet(entry, "driver-ist", ist, &size);
    if (err == 0) {
        err = install_handler(0, &s_out_int, &ist[2]);   /* output DMA */
    }
    if (err == 0) {
        err = install_handler(1, &s_in_int, &ist[4]);    /* input DMA */
    }
    if (err == 0) {
        err = install_handler(2, &s_dev_int, &ist[0]);   /* the codec */
    }
    return err;
}

OSStatus SoundPlugInInit(const RegEntryID *entry, uint32_t *bufferFrames, void *refCon)
{
    uint32_t size = sizeof s_address;
    OSStatus err;
    int i;

    for (i = 0; i < 4; i++) {
        s_entry.w[i] = entry->w[i];
    }
    s_refCon = refCon;
    err = RegistryPropertyGet(entry, "AAPL,address", s_address, &size);
    if (err != 0) {
        REPORT(msg_address);
        return err;
    }
    err = OpenDBDMAChannel(s_address[2], &s_in_channel, 10, &s_in_commands, 0);
    if (err == 0) {
        err = OpenDBDMAChannel(s_address[1], &s_out_channel, 10, 0, 0);
    }
    if (err != 0) {
        REPORT(msg_dma);
        return err;
    }
    err = allocate_buffers();
    if (err != 0) {
        REPORT(msg_buffers);
        return err;
    }
    SetBufferedDBDMAPhysicalAddress(s_out_channel, 0, s_out_physical[0], 2u * kBufferBytes);
    s_rec.buffer[0] = s_in_buffer[0];
    s_rec.buffer[1] = s_in_buffer[1];
    s_rec.physical[0] = s_in_physical[0];
    s_rec.physical[1] = s_in_physical[1];
    s_rec.commands = (uint8_t *)(uintptr_t)s_in_commands;
    err = install_handlers(entry);
    if (err != 0) {
        REPORT(msg_interrupts);
        return err;
    }
    *bufferFrames = 0x400;
    s_codec = (volatile uint32_t *)(uintptr_t)s_address[0];
    write_control((s_codec[0] & ~0xF0180000u) | 0x10000000u);   /* output subframe */
    (void)set_sample_rate(0x56220000u);
    disable(0, &s_out_int);
    disable(1, &s_in_int);
    disable(2, &s_dev_int);
    write_codec(2, AWACS_START_REGISTER);
    write_codec(4, AWACS_START_REGISTER);
    write_codec(1, 0);
    return 0;
}

/* ---- data ------------------------------------------------------------------------------------------ */
OSStatus SoundPlugInPlayData(const void *data, uint32_t bytes)
{
    uint8_t *buffer;

    /* The sound family passes on the size its sender names, and the buffer is one DMA buffer: refused before
     * anything is touched (D11E4's plug-in does not look). */
    if (!awacs_play_fits(bytes)) {
        return kParamErr;
    }
    disable(0, &s_out_int);
    buffer = s_out_buffer[s_index];
    BlockMoveDataUncached(data, buffer, bytes);
    if (bytes < kBufferBytes) {
        BlockZeroUncached(buffer + bytes, kBufferBytes - bytes);
    }
    s_pending++;
    if (s_pending > 2) {
        REPORT(msg_overrun);
    }
    EnableBufferedDMABuffer(s_out_channel, s_index);
    s_queued++;
    s_index = 1u - s_index;
    awacs_call(s_out_int.set, s_out_int.member, 0, s_enabler[0]);
    return 0;
}

/* ---- recording ------------------------------------------------------------------------------------ */
static void write_levels(const SoundRecordLevels *levels)
{
    write_codec(0, awacs_input_register(levels->source, levels->gain_left, levels->gain_right));
    rec_set_thru(&s_rec, levels->thru != 0);
}

/* The codec has one clock: while sound is being played, only its rate can be recorded. */
static OSStatus record_start(const SoundRecordStart *start)
{
    uint32_t before = s_rate;

    if (s_rec.ring == 0) {
        return kBadDevice;
    }
    if (s_rec.running) {
        return kBusy;
    }
    if (s_pending != 0 && start->rate != s_rate) {
        return kBadRate;
    }
    if (set_sample_rate(start->rate) != 0) {
        return kBadRate;
    }
    s_rate_before = before;
    /* input subframe 1, as the output side uses (HYPOTHESIS for the input) */
    write_control((s_codec[0] & ~0x0F000000u) | 0x01000000u);
    write_levels(&start->levels);
    if (!rec_start(&s_rec)) {
        (void)set_sample_rate(before);
        return kBadDevice;
    }
    return 0;
}

static void record_stop(void)
{
    if (s_rec.running) {
        rec_stop(&s_rec);
        if (s_pending == 0) {
            (void)set_sample_rate(s_rate_before);
        }
    }
}

static int32_t rec_msg_request(uint32_t selector, void *parameter, uint32_t size)
{
    if (s_codec == 0 || s_rec.commands == 0) {
        return kBadDevice; /* Init did not finish */
    }
    switch (selector) {
    case SOUND_RECORD_PROBE:
        return 0;
    case SOUND_RECORD_OPEN:
        return rec_open(&s_rec) ? 0 : kMemFull;
    case SOUND_RECORD_CLOSE:
        record_stop();
        rec_close(&s_rec);
        return 0;
    case SOUND_RECORD_START:
        if (parameter == 0 || size < sizeof(SoundRecordStart)) {
            return kParamErr;
        }
        return record_start(parameter);
    case SOUND_RECORD_STOP:
        record_stop();
        return 0;
    case SOUND_RECORD_READ: {
        SoundRecordRead *read = parameter;

        if (read == 0 || size < sizeof(SoundRecordRead)) {
            return kParamErr;
        }
        read->got = rec_read(&s_rec, read->buffer, read->capacity);
        if (read->seen != 0) {
            rec_notify_seen(&s_rec); /* after the read: what it took posts nothing */
        }
        read->dropped = s_rec.dropped;
        read->stalls = s_rec.stalls;
        return s_rec.ring != 0 ? 0 : kBadDevice;
    }
    case SOUND_RECORD_NOTIFY: {
        const SoundRecordNotify *notify = parameter;

        if (notify == 0 || size < sizeof(SoundRecordNotify)) {
            return kParamErr;
        }
        if (notify->seen != 0) {
            rec_notify_seen(&s_rec);
        }
        if (notify->queue != 0 && !s_wake_ready) {
            return kMemFull; /* no task to post with: the program's own calls still move the recording on */
        }
        rec_set_notify(&s_rec, notify->queue, notify->p1, notify->p2);
        return 0;
    }
    case SOUND_RECORD_LEVELS:
        if (parameter == 0 || size < sizeof(SoundRecordLevels)) {
            return kParamErr;
        }
        write_levels(parameter);
        return 0;
    default:
        return kUnknownInfo;
    }
}

static int rec_msg_alive(uint32_t process)
{
    uint32_t information[8]; /* KernelProcessInformation, version 1 */

    return GetKernelProcessInformation(process, 1, information) == 0;
}

/* ---- settings -------------------------------------------------------------------------------------- */
OSStatus SoundPlugInSetInfo(uint32_t selector, const void *info, uint32_t size)
{
    const uint32_t *word = info;
    const uint8_t *byte = info;
    const int16_t *half = info;

    if (word != 0 && size != 0 && rec_msg_is_request(selector, word)) {
        /* size carries the control block for these (sound_family_output_info) */
        return rec_task_deliver(&s_rec, &s_rec_owner, word - 2, (uint32_t *)(uintptr_t)size, s_rec_reply);
    }
    switch (selector) {
    case 0x68766F6Cu: /* 'hvol' */
        s_hp_volume = s_spk_volume = *word;
        break;
    case 0x73766F6Cu: /* 'svol' */
        s_spk_volume = *word;
        break;
    case 0x70766F6Cu: /* 'pvol' */
        s_hp_volume = *word;
        break;
    case 0x686D7574u: /* 'hmut' */
        s_hp_mute = s_spk_mute = *byte != 0;
        break;
    case 0x736D7574u: /* 'smut' */
        s_spk_mute = *byte != 0;
        break;
    case 0x706D7574u: /* 'pmut' */
        s_hp_mute = *byte != 0;
        break;
    case 0x73726174u: /* 'srat' */
    case 0x63726174u: /* 'crat': as 'srat', and only this plug-in knows it. D11E4's Power Mac 7100 driver takes
                       * 'srat' without changing the chip's rate, so SoundBundle asks with 'crat'. */
        if (*word != 0x56220000u && *word != 0xAC440000u) {
            return kBadRate;
        }
        if (s_rec.running) {
            if (*word != s_rate) {
                return kBadRate; /* one clock for both directions */
            }
            s_rate_before = *word;
            return 0;
        }
        return set_sample_rate(*word);
    case 0x6368616Eu: /* 'chan' */
        return *half == 2 ? 0 : kBadChannels;
    case 0x7373697Au: /* 'ssiz' */
        return *half == 16 ? 0 : kBadSize;
    default:
        return kUnknownInfo;
    }
    if (s_codec != 0) {
        write_volumes();
    }
    return 0;
}

/* *info receives the address of the kept value, *size its length in bytes. */
OSStatus SoundPlugInGetInfo(uint32_t selector, const void **info, uint32_t *size)
{
    switch (selector) {
    case 0x68766F6Cu: /* 'hvol' */
    case 0x73766F6Cu: /* 'svol' */
        s_info = s_spk_volume;
        break;
    case 0x70766F6Cu: /* 'pvol' */
        s_info = s_hp_volume;
        break;
    case 0x686D7574u: /* 'hmut' */
        s_info = s_hp_mute && s_spk_mute;
        break;
    case 0x736D7574u: /* 'smut' */
        s_info = s_spk_mute;
        break;
    case 0x706D7574u: /* 'pmut' */
        s_info = s_hp_mute;
        break;
    case 0x73726174u: /* 'srat' */
        s_info = s_rate;
        break;
    default:
        return kUnknownInfo;
    }
    *info = &s_info;
    *size = sizeof s_info;
    return 0;
}

/* ---- driver description ---------------------------------------------------------------------------- */
typedef struct {
    uint32_t signature, version;
    struct { uint8_t name[32]; uint32_t version; } type;
    struct { uint32_t options; uint8_t name[32]; uint32_t reserved[8]; } runtime;
    struct { uint32_t count; struct { uint32_t category, type, version; } service; } services;
} DriverDescription;

const DriverDescription TheDriverDescription = {
    0x70646573u, 0,                                                   /* 'pdes' */
    { { 9, 'a', 'w', 'a', 'c', 's', 'g', 'r', 'c', '-' }, 0x01000000u },
    { 4, { 0 }, { 0 } },
    { 1, { 0x736F6E64u, 0x67656E72u, 0 } },                          /* 'sond' 'genr' */
};

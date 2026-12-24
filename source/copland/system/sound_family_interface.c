/* ---------------------------------------------------------------------------------------------------
 * sound_family_interface.c - the library "SoundFPI": how programs and the Sound Manager's output component
 * reach the sound family. Replaces D11E4's library; freestanding C99, also compiled for the host by the
 * unit test.
 *
 * The five output calls send the same messages as D11E4's and report a failed send in the debugger.
 *
 * DEVIATION from D11E4 (which has no way to set anything): SoundFamilySetOutputInfo sends message
 * word 0 = 1, word 1 = selector, word 2 = value to the family's "SoundOutObjectID"; the family hands it to
 * the sound plug-in (goldenpatch operation sound_family_output_info). Volume and mute are then kept as
 * properties "output-volume" and "output-mute" of the sound family's registry entry, so that every program
 * reads the same values. The plug-in's mute is on while the user's mute is set or the volume is zero on
 * both sides; the user's mute is kept apart from that, so volume zero and back does not cancel it.
 * ------------------------------------------------------------------------------------------------- */
#include <stddef.h>
#include <stdint.h>

#include "sound_family.h"
#include "sound_input_driver.h"

typedef struct {
    uint32_t w[4];
} RegEntryID;

extern void DebugStr(const uint8_t *message);
extern int32_t SendMessageSync(uint32_t object, uint32_t type, const void *message, uint32_t size, void *reply,
                               uint32_t *replySize, uint32_t options, int32_t timeout);
extern int32_t RegLookupEntry(const void *registry, const RegEntryID *start, const char *path, RegEntryID *entry);
extern int32_t RegGetProperty(const void *registry, const RegEntryID *entry, const char *name, uint32_t options,
                              void *value, uint32_t *size);
extern int32_t RegistryPropertyGet(const RegEntryID *entry, const char *name, void *value, uint32_t *size);
extern int32_t RegistryPropertySet(const RegEntryID *entry, const char *name, const void *value, uint32_t size);
extern int32_t RegistryPropertyCreate(const RegEntryID *entry, const char *name, const void *value,
                                      uint32_t size);

enum {
    kParamErr = -50,
    kUnknownInfo = -231,     /* siUnknownInfoType */
    kNoSoundOutput = -2419,  /* what D11E4's library returns when the sound family is not there */
    kOpenMessage = 256,
    kControlMessage = 1,
    kSetInfoCode = 1,
    kCloseCode = 3,
    kStartCode = 4,
    kStopCode = 5,
    kWriteCode = 6,
    kWords = 7,
};
#define kForever 0x7FFFFFFF
/* A recording request is answered at once. The wait still ends, so that a program gets out when the family
 * server no longer answers: seen on the emulated 7100, where the server leaves its loop ("ReceiveMessageSync
 * failed") during a recording. */
#define kRecordWait 2000 /* ms */

static RegEntryID s_family;
static uint32_t s_object;

#define PSTR(name, text)                                                                                     \
    static const struct { uint8_t n; char s[sizeof(text)]; } name = { sizeof(text) - 1u, text }
PSTR(msg_send, "SoundFPI: a message to the sound family failed");

static const char kVolumeName[] = "output-volume";
static const char kMuteName[] = "output-mute";

static int32_t find_family(void)
{
    uint32_t size = sizeof s_object;
    int32_t err;

    err = RegLookupEntry(0, 0, ":Families:family-tree:sound-family", &s_family);
    if (err == 0) {
        err = RegGetProperty(0, &s_family, "SoundOutObjectID", 0, &s_object, &size);
    }
    return err;
}

static int ready(void)
{
    return s_object != 0 || find_family() == 0;
}

int32_t SoundFPI_Init(const void *initBlock)
{
    (void)initBlock;
    (void)find_family();
    return 0;
}

static int32_t report(int32_t err)
{
    if (err != 0) {
        DebugStr(&msg_send.n);
    }
    return err;
}

static void clear(uint32_t *message)
{
    int i;

    for (i = 0; i < kWords; i++) {
        ((volatile uint32_t *)message)[i] = 0;   /* volatile: no call to memset */
    }
}

int32_t SoundFamilyOpenOutput(const uint32_t *parameters, uint32_t *output)
{
    uint32_t message[kWords], size = sizeof *output;
    int i;

    if (output == 0) {
        return kParamErr;
    }
    if (!ready()) {
        return kNoSoundOutput;
    }
    clear(message);
    for (i = 1; i < kWords; i++) {
        message[i] = parameters[i - 1];
    }
    return report(SendMessageSync(s_object, kOpenMessage, message, sizeof message, output, &size, 0, kForever));
}

static int32_t control(uint32_t output, uint32_t code, uint32_t a, uint32_t b)
{
    uint32_t message[kWords];

    clear(message);
    message[0] = code;
    message[1] = a;
    message[2] = b;
    return report(SendMessageSync(output, kControlMessage, message, sizeof message, 0, 0, 0, kForever));
}

int32_t SoundFamilyCloseOutput(uint32_t output) { return control(output, kCloseCode, 0, 0); }
int32_t SoundFamilyStartOutput(uint32_t output) { return control(output, kStartCode, 0, 0); }
int32_t SoundFamilyStopOutput(uint32_t output) { return control(output, kStopCode, 0, 0); }
int32_t SoundFamilyWriteOutput(uint32_t output, uint32_t a, uint32_t b) { return control(output, kWriteCode, a, b); }

/* ---- the output settings --------------------------------------------------------------------------- */

/* The plug-ins read a mute as the first byte and a channel count or sample size as the first halfword at
 * the value's address (big-endian). */
static uint32_t wire_value(uint32_t selector, uint32_t value)
{
    switch (selector) {
    case SOUND_SEL_MUTE:
    case SOUND_SEL_SPEAKER_MUTE:
    case SOUND_SEL_PHONE_MUTE:
        return (uint32_t)(value != 0) << 24;
    case SOUND_SEL_CHANNELS:
    case SOUND_SEL_SAMPLE_SIZE:
        return value << 16;
    default:
        return value;
    }
}

static int32_t send_setting(uint32_t selector, uint32_t value)
{
    uint32_t message[kWords];

    clear(message);
    message[0] = kSetInfoCode;
    message[1] = selector;
    message[2] = wire_value(selector, value);
    return SendMessageSync(s_object, kOpenMessage, message, sizeof message, 0, 0, 0, kForever);
}

static uint32_t kept(const char *name, uint32_t otherwise)
{
    uint32_t value = 0, size = sizeof value;

    if (RegistryPropertyGet(&s_family, name, &value, &size) != 0 || size != sizeof value) {
        return otherwise;
    }
    return value;
}

static int32_t keep(const char *name, uint32_t value)
{
    uint32_t old = 0, size = sizeof old;

    if (RegistryPropertyGet(&s_family, name, &old, &size) == 0) {
        return RegistryPropertySet(&s_family, name, &value, sizeof value);
    }
    return RegistryPropertyCreate(&s_family, name, &value, sizeof value);
}

int32_t SoundFamilySetOutputInfo(uint32_t selector, uint32_t value)
{
    uint32_t muted, volume;
    int32_t err;

    if (!ready()) {
        return kNoSoundOutput;
    }
    switch (selector) {
    case SOUND_SEL_VOLUME:
        err = send_setting(selector, value);
        if (err == 0) {
            err = keep(kVolumeName, value);
        }
        if (err == 0) {
            err = send_setting(SOUND_SEL_MUTE, kept(kMuteName, 0) != 0 || value == 0);
        }
        return err;
    case SOUND_SEL_MUTE:
        muted = value != 0;
        volume = kept(kVolumeName, SOUND_FULL_VOLUME);
        err = send_setting(selector, muted || volume == 0);
        if (err == 0) {
            err = keep(kMuteName, muted);
        }
        return err;
    default:
        return send_setting(selector, value);
    }
}

/* ---- sound input (sound_input_driver.h) ------------------------------------------------------------ */

/* One request to the sound plug-in, through the family's task. parameters: the request's five words, or 0.
 * reply, replySize: room for what comes back ('read'), or 0, 0. The result is the plug-in's, or the send's;
 * nothing is reported in the debugger, since "no input here" is an ordinary answer. It waits kRecordWait at
 * most. */
int32_t SoundFamilyRecord(uint32_t request, const uint32_t *parameters, void *reply, uint32_t *replySize)
{
    uint32_t message[kWords];
    int i;

    if (!ready()) {
        return kNoSoundOutput;
    }
    clear(message);
    message[0] = SOUND_RECORD_MESSAGE;
    message[1] = request;
    for (i = 2; i < kWords && parameters != 0; i++) {
        message[i] = parameters[i - 2];
    }
    return SendMessageSync(s_object, kOpenMessage, message, sizeof message, reply, replySize, 0, kRecordWait);
}

int32_t SoundFamilyGetOutputInfo(uint32_t selector, uint32_t *value)
{
    if (value == 0) {
        return kParamErr;
    }
    if (selector != SOUND_SEL_VOLUME && selector != SOUND_SEL_MUTE) {
        return kUnknownInfo;
    }
    *value = selector == SOUND_SEL_VOLUME ? SOUND_FULL_VOLUME : 0;
    if (!ready()) {
        return kNoSoundOutput;
    }
    *value = kept(selector == SOUND_SEL_VOLUME ? kVolumeName : kMuteName, *value);
    return 0;
}
